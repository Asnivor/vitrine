// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/timeline/timeline.h"

#include <zstd.h>

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

namespace vitrine::host {

namespace {

// How much of a state is compressed each frame: a megabyte takes a millisecond or two.
constexpr std::size_t kCompressPerFrame = 1024 * 1024;

} // namespace

TimelinePicture make_timeline_picture(const emu::VideoView& video) {
  TimelinePicture out;
  if (video.pixels == nullptr || video.width <= 0 || video.height <= 0) {
    return out;
  }
  // The shape it is shown in, not the buffer's.
  const int shown_width = video.virtual_width > 0 ? video.virtual_width : video.width;
  const int shown_height = video.virtual_height > 0 ? video.virtual_height : video.height;
  out.width = TimelinePicture::kMaxWidth;
  out.height = static_cast<int>(static_cast<std::int64_t>(out.width) * shown_height / shown_width);
  if (out.height > TimelinePicture::kMaxHeight) {
    out.height = TimelinePicture::kMaxHeight;
    out.width = static_cast<int>(static_cast<std::int64_t>(out.height) * shown_width / shown_height);
  }
  out.width = std::max(out.width, 1);
  out.height = std::max(out.height, 1);
  out.pixels.reserve(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height));
  // Each small pixel is the mean of up to 4 x 4 samples of the part of the picture it covers.
  constexpr int kSamples = 4;
  for (int y = 0; y < out.height; ++y) {
    for (int x = 0; x < out.width; ++x) {
      std::uint32_t red = 0;
      std::uint32_t green = 0;
      std::uint32_t blue = 0;
      for (int sy = 0; sy < kSamples; ++sy) {
        const auto row = video.row((y * kSamples + sy) * video.height / (out.height * kSamples));
        for (int sx = 0; sx < kSamples; ++sx) {
          const std::uint32_t p =
              row[static_cast<std::size_t>((x * kSamples + sx) * video.width / (out.width * kSamples))];
          red += (p >> 16) & 0xFF;
          green += (p >> 8) & 0xFF;
          blue += p & 0xFF;
        }
      }
      constexpr std::uint32_t kCount = kSamples * kSamples;
      out.pixels.push_back(static_cast<std::uint16_t>(((red / kCount) >> 3) << 11 | ((green / kCount) >> 2) << 5 |
                                                      ((blue / kCount) >> 3)));
    }
  }
  return out;
}

// A checkpoint's state on its way to being compressed, a piece each frame.
struct Timeline::Compressor {
  Compressor() : context(ZSTD_createCCtx()) {
    if (context == nullptr) {
      throw std::bad_alloc();
    }
  }
  ~Compressor() { ZSTD_freeCCtx(context); }
  Compressor(const Compressor&) = delete;
  Compressor& operator=(const Compressor&) = delete;

  void start(std::size_t for_take, std::size_t for_checkpoint) {
    take = for_take;
    checkpoint = for_checkpoint;
    done = 0;
    active = true;
    ZSTD_CCtx_reset(context, ZSTD_reset_session_only);
    ZSTD_CCtx_setParameter(context, ZSTD_c_compressionLevel, 1);
    ZSTD_CCtx_setPledgedSrcSize(context, raw.size());
    packed.resize(ZSTD_compressBound(raw.size()));
    out = {packed.data(), packed.size(), 0};
  }

  // True once all of it is done.
  bool step(std::size_t bytes) {
    const std::size_t piece = std::min(bytes, raw.size() - done);
    const bool last = done + piece == raw.size();
    ZSTD_inBuffer in{raw.data() + done, piece, 0};
    for (;;) {
      const std::size_t left = ZSTD_compressStream2(context, &out, &in, last ? ZSTD_e_end : ZSTD_e_continue);
      if (ZSTD_isError(left) != 0) {
        throw std::runtime_error(std::string("zstd compression failed: ") + ZSTD_getErrorName(left));
      }
      if (last ? left == 0 : in.pos == in.size) {
        break;
      }
    }
    done += piece;
    return last;
  }

  ZSTD_CCtx* context;
  std::vector<std::byte> raw;
  std::vector<std::byte> packed;
  ZSTD_outBuffer out{};
  std::size_t done = 0;
  std::size_t take = 0;
  std::size_t checkpoint = 0;
  bool active = false;
};

Timeline::Timeline(TimelineConfig config) : config_(config), compressor_(std::make_unique<Compressor>()) {}

Timeline::~Timeline() = default;

// ---- being recorded ----

void Timeline::begin_take(Take take) {
  cursor_ = {takes_.size(), take.start};
  takes_.push_back(std::move(take));
  inputs_.emplace_back();
  last_input_.reset();
}

void Timeline::anchor(const Machine& machine, std::optional<Position> parent) {
  Take take;
  take.parent = parent;
  take.start = take.end = machine.frame;
  take.anchored = true;
  take.power_on = machine.power_on;
  take.media_before = machine.media();
  begin_take(std::move(take));
  elsewhere_ = false;
  disturbed_ = false;
  checkpoint(machine);
}

void Timeline::checkpoint(const Machine& machine) {
  finish_compressing();
  auto& take = takes_[cursor_.take];
  take.checkpoints.push_back({machine.frame, {}, {}});
  compressor_->raw.clear();
  machine.save(compressor_->raw);
  compressor_->start(cursor_.take, take.checkpoints.size() - 1);
  picture_due_ = true;
  disturbed_since_checkpoint_ = false;
}

void Timeline::before_frame(const Machine& machine) {
  if (takes_.empty() || elsewhere_) {
    anchor(machine, std::nullopt);
  } else if (machine.frame != cursor_.frame) {
    anchor(machine, cursor_); // its counters were reset, as a movie began
  } else if (disturbed_) {
    const auto& take = takes_[cursor_.take];
    if (take.exact && (!take.anchored || cursor_.frame - take.start >= config_.checkpoint_frames)) {
      anchor(machine, cursor_);
    } else {
      // often: an anchor for each time would be a state every frame
      takes_[cursor_.take].exact = false;
      disturbed_since_checkpoint_ = true;
      disturbed_ = false;
    }
  }
  if (cursor_.frame < takes_[cursor_.take].end) {
    if (takes_[cursor_.take].exact) {
      Take take;
      take.parent = cursor_;
      take.start = take.end = cursor_.frame;
      begin_take(std::move(take));
    } else {
      anchor(machine, cursor_); // the frames up to here can't be replayed
    }
  }
  const auto& take = takes_[cursor_.take];
  const bool due = take.checkpoints.empty()
                       ? cursor_.frame - take.start >= config_.shortest_take
                       : cursor_.frame - take.checkpoints.back().frame >= config_.checkpoint_frames;
  if (due) {
    if (!take.exact && !disturbed_since_checkpoint_) {
      anchor(machine, cursor_); // left alone since the last one: from here it can be replayed again
    } else {
      checkpoint(machine);
    }
  }
  compress_some(kCompressPerFrame);
}

void Timeline::after_frame(const emu::InputFrame& input, const emu::VideoView& video) {
  if (takes_.empty()) {
    return;
  }
  auto& take = takes_[cursor_.take];
  if (!last_input_ || !(*last_input_ == input)) {
    auto& store = inputs_[cursor_.take];
    store.starts.push_back(cursor_.frame);
    for (std::size_t b = 0; b < input.button_count(); b += 32) {
      std::uint32_t word = 0;
      for (std::size_t i = b; i < std::min(b + 32, input.button_count()); ++i) {
        word |= static_cast<std::uint32_t>(input.pressed(i)) << (i - b);
      }
      store.words.push_back(word);
    }
    for (std::size_t a = 0; a < input.axis_count(); ++a) {
      store.words.push_back(static_cast<std::uint32_t>(input.axis(a)));
    }
    last_input_ = input;
  }
  take.end = ++cursor_.frame;
  if (picture_due_ && video.pixels != nullptr && !take.checkpoints.empty()) {
    take.checkpoints.back().picture = make_timeline_picture(video);
    picture_due_ = false;
  }
}

void Timeline::media_changed(const Machine& machine, MediaEvent event) {
  if (takes_.empty() || elsewhere_ || disturbed_ || machine.frame != cursor_.frame) {
    return; // the state the next frame starts from will have it
  }
  if (cursor_.frame < takes_[cursor_.take].end) {
    if (!takes_[cursor_.take].exact) {
      disturbed_ = true;
      return;
    }
    Take take;
    take.parent = cursor_;
    take.start = take.end = cursor_.frame;
    begin_take(std::move(take));
  }
  event.frame = cursor_.frame;
  takes_[cursor_.take].events.push_back(std::move(event));
}

void Timeline::leave_for(Position position) {
  const auto old = cursor_.take;
  cursor_ = position;
  last_input_.reset();
  picture_due_ = false;
  disturbed_ = false;
  elsewhere_ = false;
  if (position.take != old && old + 1 == takes_.size() && old != 0 &&
      takes_[old].end - takes_[old].start < config_.shortest_take &&
      std::ranges::none_of(saved_, [&](const Saved& s) { return s.position.take == old; })) {
    drop_last_take();
  }
}

void Timeline::drop_last_take() {
  if (compressor_->active && compressor_->take + 1 == takes_.size()) {
    compressor_->active = false;
  }
  for (const auto& c : takes_.back().checkpoints) {
    state_bytes_ -= c.state.size();
  }
  takes_.pop_back();
  inputs_.pop_back();
}

void Timeline::moved_back(std::uint64_t frame) {
  if (takes_.empty() || elsewhere_) {
    return;
  }
  Position position{cursor_.take, frame};
  while (frame < takes_[position.take].start) {
    const auto& take = takes_[position.take];
    if (!take.parent || take.parent->frame != take.start) {
      state_from_elsewhere();
      return;
    }
    position.take = take.parent->take;
  }
  leave_for(position);
}

void Timeline::moved_to(Position position) { leave_for(position); }

void Timeline::state_from_elsewhere() {
  elsewhere_ = true;
  picture_due_ = false;
}

void Timeline::state_saved(std::uint64_t hash) {
  if (takes_.empty() || elsewhere_ || disturbed_) {
    return;
  }
  const auto events = static_cast<std::size_t>(std::ranges::count_if(
      takes_[cursor_.take].events, [&](const MediaEvent& e) { return e.frame <= cursor_.frame; }));
  std::erase_if(saved_, [&](const Saved& s) { return s.hash == hash; });
  saved_.push_back({hash, cursor_, events});
}

std::optional<Timeline::Position> Timeline::find_state(std::uint64_t hash) const {
  const auto it = std::ranges::find(saved_, hash, &Saved::hash);
  if (it == saved_.end()) {
    return std::nullopt;
  }
  // A disk put in at the same moment, after the state was saved, is not in the state.
  const auto events = static_cast<std::size_t>(std::ranges::count_if(
      takes_[it->position.take].events, [&](const MediaEvent& e) { return e.frame <= it->position.frame; }));
  return events == it->events ? std::optional(it->position) : std::nullopt;
}

// ---- keeping the states small ----

void Timeline::compress_some(std::size_t bytes) {
  auto& c = *compressor_;
  if (!c.active || !c.step(bytes)) {
    return;
  }
  c.active = false;
  auto& state = takes_[c.take].checkpoints[c.checkpoint].state;
  state.assign(c.packed.begin(), c.packed.begin() + static_cast<std::ptrdiff_t>(c.out.pos));
  state_bytes_ += state.size();
  thin_out();
}

void Timeline::finish_compressing() { compress_some(std::numeric_limits<std::size_t>::max()); }

void Timeline::thin_out() {
  while (state_bytes_ > config_.state_bytes) {
    // The state whose loss leaves the shortest stretch without one.
    std::vector<std::byte>* least = nullptr;
    std::uint64_t least_gap = std::numeric_limits<std::uint64_t>::max();
    for (std::size_t t = 0; t < takes_.size(); ++t) {
      auto& take = takes_[t];
      std::uint64_t previous = take.start;
      for (std::size_t i = 0; i < take.checkpoints.size(); ++i) {
        auto& here = take.checkpoints[i];
        if (here.state.empty()) {
          continue;
        }
        const bool kept = (take.anchored && i == 0) || (t == cursor_.take && i + 1 == take.checkpoints.size());
        if (!kept) {
          std::uint64_t next = take.end;
          for (std::size_t n = i + 1; n < take.checkpoints.size(); ++n) {
            if (!take.checkpoints[n].state.empty()) {
              next = take.checkpoints[n].frame;
              break;
            }
          }
          if (next - previous < least_gap) {
            least_gap = next - previous;
            least = &here.state;
          }
        }
        previous = here.frame;
      }
    }
    if (least == nullptr) {
      return;
    }
    state_bytes_ -= least->size();
    *least = {};
  }
}

// ---- being looked at ----

std::vector<Timeline::Route::Leg> Timeline::path_to(Position position) const {
  std::vector<Route::Leg> path;
  if (position.take >= takes_.size()) {
    return path;
  }
  for (std::optional<Position> at = position; at; at = takes_[at->take].parent) {
    path.push_back({at->take, takes_[at->take].start, at->frame, false});
  }
  std::ranges::reverse(path);
  return path;
}

std::size_t Timeline::anchor_of(std::size_t take) const {
  while (!takes_.at(take).anchored) {
    take = takes_[take].parent->take;
  }
  return take;
}

emu::InputFrame Timeline::input_at(Position position, const emu::ControllerDefinition& def) const {
  emu::InputFrame out(def);
  const auto& store = inputs_.at(position.take);
  const auto after = std::ranges::upper_bound(store.starts, position.frame);
  if (after == store.starts.begin()) {
    return out;
  }
  const std::size_t stride = store.words.size() / store.starts.size();
  const auto* words = store.words.data() + static_cast<std::size_t>(after - store.starts.begin() - 1) * stride;
  for (std::size_t b = 0; b < out.button_count(); ++b) {
    out.set_pressed(b, ((words[b / 32] >> (b % 32)) & 1u) != 0);
  }
  const std::size_t axes = (out.button_count() + 31) / 32;
  for (std::size_t a = 0; a < out.axis_count(); ++a) {
    out.set_axis(a, static_cast<std::int32_t>(words[axes + a]));
  }
  return out;
}

std::vector<MediaEvent> Timeline::media_at(Position position) const {
  std::vector<MediaEvent> out;
  for (const auto& leg : path_to(position)) {
    const auto& take = takes_[leg.take];
    if (take.anchored) {
      out = take.media_before;
    }
    for (const auto& e : take.events) {
      if (e.frame <= leg.to && e.action != MediaEvent::Action::Seek) {
        out.push_back(e);
      }
    }
  }
  return out;
}

std::optional<Timeline::Route> Timeline::route_to(Position position) {
  if (position.take >= takes_.size() || position.frame < takes_[position.take].start ||
      position.frame > takes_[position.take].end) {
    return std::nullopt;
  }
  finish_compressing();
  Route route;
  route.target = position;
  const auto state_in = [&](const Take& take, std::uint64_t frame, bool at_too) -> const Checkpoint* {
    for (auto it = take.checkpoints.rbegin(); it != take.checkpoints.rend(); ++it) {
      if (!it->state.empty() && (it->frame < frame || (at_too && it->frame == frame))) {
        return &*it;
      }
    }
    return nullptr;
  };
  if (!takes_[position.take].exact) {
    const auto* c = state_in(takes_[position.take], position.frame, true);
    route.target = route.state_at = {position.take, c->frame};
    route.state = &c->state;
    route.media = media_at(route.state_at);
    return route;
  }
  for (Position at = position;;) {
    const auto& take = takes_[at.take];
    const auto* c = state_in(take, at.frame, false);
    if (c == nullptr && take.anchored) {
      c = &take.checkpoints.front();
    }
    if (c != nullptr) {
      route.legs.push_back({at.take, c->frame, at.frame, true});
      route.state_at = {at.take, c->frame};
      route.state = &c->state;
      break;
    }
    route.legs.push_back({at.take, take.start, at.frame, false});
    at = *take.parent;
  }
  std::ranges::reverse(route.legs);
  route.media = media_at(route.state_at);
  return route;
}

} // namespace vitrine::host
