// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/session.h"

#include "common/hash.h"
#include "common/sha1.h"
#include "common/version.h"
#include "host/debug/debugger.h"
#include "host/media/media_files.h"
#include "host/state/codec.h"
#include "host/state/savestate_file.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <stdexcept>
#include <system_error>

namespace vitrine::host {

namespace {

std::filesystem::path from_utf8(std::string_view s) {
  return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

std::string to_utf8(const std::filesystem::path& p) {
  const auto u = p.u8string();
  return {u.begin(), u.end()};
}

} // namespace

MediaResolver file_media_resolver(std::filesystem::path movie_dir) {
  return [movie_dir = std::move(movie_dir)](const MediaEvent& e) -> std::optional<std::vector<std::uint8_t>> {
    // Where it was; else a file of the same name beside the movie (an archive entry keeps its
    // "|entry" part).
    if (auto image = read_media_path(e.path)) {
      return image;
    }
    const auto bar = e.path.find('|');
    const std::string file = e.path.substr(0, bar);
    const std::string entry = bar == std::string::npos ? std::string() : e.path.substr(bar);
    const auto name = file.empty() ? from_utf8(e.name) : from_utf8(file).filename();
    return read_media_path(to_utf8(movie_dir / name) + entry);
  };
}

namespace {

constexpr std::uint16_t kSessionStateVersion = 1;

// A medium for a core that takes its bytes. A hard disk of more than this is no such medium.
std::vector<std::uint8_t> read_whole(const std::filesystem::path& path, const std::string& name) {
  constexpr std::uintmax_t kMost = std::uintmax_t{2} << 30;
  std::error_code error;
  const auto size = std::filesystem::file_size(path, error);
  if (!error && size > kMost) {
    throw std::runtime_error("\"" + name + "\" is too large for this slot");
  }
  std::vector<std::uint8_t> bytes(error ? 0 : static_cast<std::size_t>(size));
  std::ifstream file(path, std::ios::binary);
  if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) {
    throw std::runtime_error("\"" + name + "\" could not be read");
  }
  return bytes;
}

} // namespace

Session::Session(const emu::CoreFactory& factory, emu::SettingsValues sync_settings, emu::SettingsValues settings,
                 SessionOptions options)
    : factory_(&factory), sync_settings_(std::move(sync_settings)), settings_(std::move(settings)) {
  if (&sync_settings_.schema() != &factory.sync_schema() || &settings_.schema() != &factory.settings_schema()) {
    throw std::invalid_argument("settings were not made from this core's schemas");
  }
  const emu::CoreCreateParams params{sync_settings_, settings_, options.deterministic, options.firmware, options.message};
  options_ = std::move(options);
  image_changes_.set_policy(options_.image_changes);
  core_ = factory.create(params);
  core_->put_settings(settings_); // a core may not have looked at those it was made with
  choose_midi_module();
}

emu::FrameResult Session::run_frame(const emu::InputFrame& input, emu::RunFlags flags) {
  settle_debugger();
  if (before_frame_) {
    before_frame_();
  }
  if (rewinder_ && !rewind_suspended_ && !replaying_) {
    const auto frame = core_->counters().frame;
    if (rewinder_->should_capture(frame)) {
      const auto started = std::chrono::steady_clock::now();
      capture_buffer_.clear();
      auto ar = emu::StateArchive::writer(capture_buffer_);
      sync_with_header(ar);
      rewinder_->capture(frame, capture_buffer_);
      // how long that took, so rewind captures less often where a state is large (see note_capture_cost)
      const Rational rate = core_->refresh_rate();
      rewinder_->note_capture_cost(std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count(),
                                   static_cast<double>(rate.den) / static_cast<double>(rate.num));
    }
  }
  const emu::InputFrame* in = &input;
  if (movie_) {
    const auto frame = core_->counters().frame;
    if (frame == 0 && skip_media_at_frame0_) {
      skip_media_at_frame0_ = false;
    } else {
      for (const auto& event : movie_->media_due(frame)) {
        apply_media_event(event);
      }
    }
    in = &movie_->input_for_frame(frame, input);
  }
  if (timeline_ && !replaying_) {
    timeline_->before_frame(timeline_machine());
  }
  if (debugger_ != nullptr) {
    debugger_->before_frame(*in, flags);
  }
  const auto result = core_->run_frame(*in, flags);
  last_lagged_ = result.lagged;
  mixed_.reset();
  // a system's own input recording (an RZX) being made: the frame's share of it
  if (auto* rec = core_->service<emu::InputRecording>(); rec != nullptr && rec->recording()) {
    rec->collect_recorded_frame();
  }
  if (timeline_ && !replaying_) {
    timeline_->after_frame(*in, flags.render_video ? core_->video() : emu::VideoView{});
  }
  if (movie_ && movie_->after_frame(core_->counters().frame)) {
    movie_ended_ = true;
  }
  if (const bool rewound = std::exchange(rewound_, false); !rewound && !replaying_) {
    if (printer_sink_) {
      if (const auto* p = core_->service<emu::Printer>(); p != nullptr && !p->printed().empty()) {
        printer_sink_(p->printed());
      }
    }
    if (printer_dots_sink_) {
      if (const auto* p = core_->service<emu::Printer>(); p != nullptr && !p->printed_dots().empty()) {
        printer_dots_sink_(p->dot_width(), p->printed_dots());
      }
    }
    if (printer_text_sink_) {
      if (const auto* p = core_->service<emu::Printer>(); p != nullptr && !p->printed_text().empty()) {
        printer_text_sink_(p->printed_text());
      }
    }
    if (printer_picture_sink_) {
      if (const auto* p = core_->service<emu::Printer>(); p != nullptr && p->printed_picture().pixels != nullptr) {
        printer_picture_sink_(p->printed_picture());
      }
    }
    if (midi_sink_) {
      if (const auto* m = core_->service<emu::MidiOut>(); m != nullptr && !m->midi_sent().empty()) {
        midi_sink_(m->midi_sent());
      }
    }
    play_midi_module();
  }
  // Last: the debugger may leave the core held part-way through this frame (at a breakpoint).
  if (debugger_ != nullptr) {
    debugger_->after_frame();
  }
  return result;
}

const emu::VideoView* Session::look_ahead(const emu::InputFrame& input, int frames) {
  if (frames <= 0 || replaying_ || debugger_ != nullptr || (movie_ && movie_->mode() == MovieMode::Play)) {
    return nullptr;
  }
  if (const auto* recording = core_->service<emu::InputRecording>(); recording != nullptr && (recording->recording() || recording->playback().playing)) {
    return nullptr;
  }
  look_buffer_.clear();
  auto keep = emu::StateArchive::writer(look_buffer_);
  core_->sync_state(keep);
  for (int i = 0; i < frames; ++i) {
    (void)core_->run_frame(input, {.render_video = i == frames - 1, .render_audio = false});
  }
  const auto seen = core_->video();
  look_pixels_.resize(static_cast<std::size_t>(seen.width) * static_cast<std::size_t>(seen.height));
  for (int y = 0; y < seen.height; ++y) {
    std::ranges::copy(seen.row(y), look_pixels_.begin() + static_cast<std::ptrdiff_t>(y) * seen.width);
  }
  look_picture_ = seen;
  look_picture_.pixels = look_pixels_.data();
  look_picture_.pitch = seen.width;
  auto back = emu::StateArchive::reader(look_buffer_);
  core_->sync_state(back);
  return &look_picture_;
}

FrameDigest Session::digest() const { return {hash_video(core_->video()), hash_audio(core_->audio()), last_lagged_}; }

void Session::put_settings(emu::SettingsValues settings) {
  if (&settings.schema() != &factory_->settings_schema()) {
    throw std::invalid_argument("settings were not made from this core's schema");
  }
  settings_ = std::move(settings);
  core_->put_settings(settings_);
  choose_midi_module();
}

void Session::choose_midi_module() {
  const auto choice = emu::midi_module_choice(settings_).value_or(emu::MidiModuleChoice{});
  if (choice.module != midi_choice_.module) {
    midi_module_.reset();
    midi_module_tried_ = false;
  }
  midi_choice_ = choice;
  if (midi_module_) {
    midi_module_->set_volume(choice.volume);
  }
}

void Session::play_midi_module() {
  if (midi_choice_.module == emu::MidiModule::None) {
    return;
  }
  const auto* out = core_->service<emu::MidiOut>();
  if (out == nullptr) {
    return;
  }
  const auto sent = out->midi_sent();
  if (!midi_module_ && !midi_module_tried_ && !sent.empty()) {
    midi_module_tried_ = true;
    const auto roms = emu::midi_module_roms(midi_choice_.module);
    const auto rom = [&](std::string_view id) {
      return options_.firmware ? options_.firmware(id) : std::optional<std::vector<std::uint8_t>>{};
    };
    if (const auto control = rom(roms.control), pcm = rom(roms.pcm); control && pcm) {
      midi_module_ = RolandModule::open(*control, *pcm, [this](std::string_view text) {
        if (options_.message) {
          options_.message(std::format("On the sound module's display: {}", text));
        }
      });
    }
    if (midi_module_) {
      midi_module_->set_volume(midi_choice_.volume);
    } else if (options_.message) {
      options_.message("The machine is sending MIDI, but the sound module's ROMs are missing: see Firmware.");
    }
  }
  if (midi_module_) {
    const Rational rate = core_->refresh_rate();
    mixed_ =
        midi_module_->play(sent, core_->audio(), static_cast<std::size_t>(emu::kAudioSampleRate * rate.den / rate.num));
  }
}

std::vector<std::byte> Session::save_state() {
  auto out = write_state();
  if (timeline_) {
    timeline_->state_saved(fnv1a64(out));
  }
  return out;
}

std::vector<std::byte> Session::write_state() {
  settle_debugger();
  std::vector<std::byte> out;
  auto ar = emu::StateArchive::writer(out);
  sync_with_header(ar);
  return out;
}

void Session::sync_with_header(emu::StateArchive& ar) {
  std::string core_id = factory_->info().id;
  std::string sync_json = sync_settings_.to_json();
  ar.section("session", kSessionStateVersion, [&] {
    ar.sync("core", core_id);
    ar.sync("sync_settings", sync_json);
    ar.sync("last_lagged", last_lagged_);
  });
  if (ar.is_reading()) {
    if (core_id != factory_->info().id) {
      throw emu::StateError(std::format("this state is for core '{}', not '{}'", core_id, factory_->info().id));
    }
    if (sync_json != sync_settings_.to_json()) {
      throw emu::StateError("this state was saved with different sync settings (" + sync_json + ")");
    }
  }
  core_->sync_state(ar);
}

void Session::load_state(std::span<const std::byte> state) {
  save_image_changes(true);
  save_ram_goes_back();
  // other games' saves stay as they are; with a movie the state is what it recorded
  auto* const memory = movie_ ? nullptr : core_->service<emu::SaveRam>();
  const auto others = memory != nullptr ? memory->elsewhere() : std::vector<std::uint8_t>{};
  load_state_keep_rewind(state);
  const bool as_saved = memory == nullptr || !memory->put_elsewhere(others);
  follow_loaded_images(true);
  if (rewinder_) {
    rewinder_->clear();
  }
  if (timeline_) {
    // one saved earlier in this session is a place on the timeline; any other begins a new one
    if (const auto place = timeline_->find_state(fnv1a64(state)); place && as_saved) {
      timeline_->moved_to(*place);
    } else {
      timeline_->state_from_elsewhere();
    }
  }
}

void Session::enable_rewind(const RewindConfig& config) { rewinder_ = std::make_unique<Rewinder>(config); }

void Session::save_image_changes(bool now) {
  const auto* bay = core_->service<emu::MediaBay>();
  if (bay == nullptr || !keeps_image_changes()) {
    return;
  }
  for (std::size_t slot = 0; slot < bay->slots().size(); ++slot) {
    image_changes_.save(*bay, slot, now, options_.message);
  }
}

void Session::write_images() { image_changes_.write_images(options_.message); }

std::optional<ImageChangesKeeper::Medium> Session::file_medium(std::size_t slot) const {
  const auto* medium = current_media(slot);
  if (medium == nullptr || !medium->sha1.starts_with(kSampledMediaPrefix)) {
    return std::nullopt;
  }
  return ImageChangesKeeper::Medium{static_cast<std::size_t>(medium - media_.data()), from_utf8(medium->path)};
}

void Session::follow_loaded_images(bool keep_previous) {
  const auto* bay = core_->service<emu::MediaBay>();
  if (bay == nullptr || !keeps_image_changes()) {
    return;
  }
  for (std::size_t slot = 0; slot < bay->slots().size(); ++slot) {
    image_changes_.state_loaded(*bay, slot, file_medium(slot), keep_previous);
  }
}

std::vector<Session::WrittenMedium> Session::written_media() const {
  std::vector<WrittenMedium> out;
  const auto* bay = core_->service<emu::MediaBay>();
  if (bay == nullptr) {
    return out;
  }
  for (std::size_t slot = 0; slot < queue_sources_.size(); ++slot) {
    const auto& sources = queue_sources_[slot];
    for (std::size_t i = 0; i < sources.size(); ++i) {
      if (std::ranges::count(sources, sources[i]) != 1 || sources[i] >= media_.size()) {
        continue;
      }
      if (auto w = bay->written(slot, i)) {
        const auto& m = media_[sources[i]];
        out.push_back({slot, i, m.name, m.path, std::move(w->extension), std::move(w->image), w->converted, std::move(w->note)});
      }
    }
  }
  return out;
}

emu::MediaBay& Session::media_bay() {
  auto* bay = core_->service<emu::MediaBay>();
  if (bay == nullptr) {
    throw std::runtime_error("this machine has no media slots");
  }
  return *bay;
}

void Session::do_media(MediaEvent event, std::vector<std::uint8_t> image) {
  settle_debugger();
  auto& bay = media_bay();
  if (event.slot >= bay.slots().size()) {
    throw std::out_of_range("no such media slot");
  }
  using A = MediaEvent::Action;
  // A large image's changes are saved before it goes out, and put back as it goes in (below).
  const bool was_in = bay.current(event.slot).has_value();
  const bool moves = event.action != A::Seek && event.action != A::WriteProtect;
  if (moves && keeps_image_changes()) {
    image_changes_.save(bay, event.slot, true, options_.message);
  }
  const auto selected = [&]() -> std::optional<std::size_t> {
    return event.index >= 0 ? std::optional<std::size_t>(static_cast<std::size_t>(event.index)) : std::nullopt;
  };
  switch (event.action) {
  case A::Insert:
  case A::Add: {
    if (event.sha1.empty()) {
      event.sha1 = sha1_hex(std::as_bytes(std::span(image)));
    }
    std::size_t index = 0;
    if (event.sha1.starts_with(kSampledMediaPrefix)) {
      // read by the core from its file (add_media_file), or whole where it can't do that, as with most CDs
      const auto added =
          bay.add_file(event.slot, from_utf8(event.path), event.name, fnv1a64(std::as_bytes(std::span(event.sha1))));
      index = added ? *added : bay.add(event.slot, read_whole(from_utf8(event.path), event.name), event.name);
    } else {
      index = bay.add(event.slot, image, event.name);
    }
    if (event.action == A::Insert) {
      bay.select(event.slot, index);
    }
    queue_sources_.resize(bay.slots().size());
    auto& sources = queue_sources_[event.slot];
    sources.resize(bay.queue(event.slot).size(), media_.size());  // one file may be several entries
    media_.push_back({event.slot, event.name, event.path, event.sha1, std::move(image)});
    break;
  }
  case A::Eject: bay.select(event.slot, std::nullopt); break;
  case A::Select: bay.select(event.slot, selected()); break;
  case A::Seek:
    if (event.index >= 0) {
      bay.seek(event.slot, static_cast<std::size_t>(event.index));
    }
    break;
  case A::WriteProtect: bay.set_write_protected(event.slot, event.index > 0); break;
  case A::Remove:
    if (event.index >= 0) {
      bay.remove(event.slot, static_cast<std::size_t>(event.index));
      if (event.slot < queue_sources_.size() && static_cast<std::size_t>(event.index) < queue_sources_[event.slot].size()) {
        auto& sources = queue_sources_[event.slot];
        sources.erase(sources.begin() + event.index);
      }
    }
    break;
  }
  const bool went_in = event.action == A::Insert || event.action == A::Select || (event.action == A::Add && !was_in);
  if (moves && !keeps_image_changes()) {
    image_changes_.forget(event.slot);
  } else if (went_in) {
    image_changes_.inserted(bay, event.slot, file_medium(event.slot), options_.message);
  } else if (!bay.current(event.slot)) {
    image_changes_.forget(event.slot);
  }
  event.frame = 0;
  if (event.action != A::Seek) {
    media_history_.push_back(event);
  }
  if (timeline_ && !replaying_) {
    timeline_->media_changed(timeline_machine(), event);
  }
  if (movie_) {
    event.frame = core_->counters().frame;
    movie_->record_media(std::move(event));
  }
}

void Session::insert_media(std::size_t slot, std::vector<std::uint8_t> image, std::string name, std::string path) {
  do_media({0, MediaEvent::Action::Insert, slot, {}, std::move(name), std::move(path)}, std::move(image));
}

void Session::eject_media(std::size_t slot) { do_media({0, MediaEvent::Action::Eject, slot, {}, {}, {}}, {}); }

std::size_t Session::add_media(std::size_t slot, std::vector<std::uint8_t> image, std::string name, std::string path) {
  const auto before = media_bay().queue(slot).size();
  do_media({0, MediaEvent::Action::Add, slot, {}, std::move(name), std::move(path)}, std::move(image));
  return before;
}

std::size_t Session::add_media_file(std::size_t slot, const std::filesystem::path& path, std::string name) {
  const auto identity = sampled_sha1(path);
  if (!identity) {
    throw std::runtime_error("\"" + name + "\" could not be read");
  }
  const auto before = media_bay().queue(slot).size();
  do_media(
      {0, MediaEvent::Action::Add, slot, std::string(kSampledMediaPrefix) + *identity, std::move(name), to_utf8(path)},
      {});
  return before;
}

void Session::insert_media_file(std::size_t slot, const std::filesystem::path& path, std::string name) {
  select_media(slot, add_media_file(slot, path, std::move(name)));
}

void Session::insert_media(std::size_t slot, MediaFile file) {
  if (file.streamed) {
    insert_media_file(slot, from_utf8(file.path), std::move(file.name));
  } else {
    insert_media(slot, std::move(file.data), std::move(file.name), std::move(file.path));
  }
}

std::size_t Session::add_media(std::size_t slot, MediaFile file) {
  return file.streamed ? add_media_file(slot, from_utf8(file.path), std::move(file.name))
                       : add_media(slot, std::move(file.data), std::move(file.name), std::move(file.path));
}

void Session::select_media(std::size_t slot, std::optional<std::size_t> index) {
  MediaEvent e{0, MediaEvent::Action::Select, slot, {}, {}, {}};
  e.index = index ? static_cast<int>(*index) : -1;
  do_media(std::move(e), {});
}

void Session::seek_media(std::size_t slot, std::size_t position) {
  MediaEvent e{0, MediaEvent::Action::Seek, slot, {}, {}, {}};
  e.index = static_cast<int>(position);
  do_media(std::move(e), {});
}

void Session::set_write_protected(std::size_t slot, bool on) {
  MediaEvent e{0, MediaEvent::Action::WriteProtect, slot, {}, {}, {}};
  e.index = on ? 1 : 0;
  do_media(std::move(e), {});
}

void Session::remove_media(std::size_t slot, std::size_t index) {
  MediaEvent e{0, MediaEvent::Action::Remove, slot, {}, {}, {}};
  e.index = static_cast<int>(index);
  do_media(std::move(e), {});
}

void Session::replay_media(const std::vector<MediaEvent>& history, const std::vector<InsertedMedia>& media) {
  settle_debugger();
  for (const auto& e : history) {
    std::vector<std::uint8_t> image;
    if (e.action == MediaEvent::Action::Insert || e.action == MediaEvent::Action::Add) {
      const auto it = std::ranges::find_if(media, [&](const InsertedMedia& m) { return m.sha1 == e.sha1; });
      if (it == media.end()) {
        continue;
      }
      image = it->image;
    }
    do_media(e, std::move(image));
  }
}

// Empties every slot's queue (before a movie plays its own media in).
void Session::clear_media() {
  if (auto* bay = core_->service<emu::MediaBay>()) {
    for (std::size_t slot = 0; slot < bay->slots().size(); ++slot) {
      for (auto n = bay->queue(slot).size(); n > 0; --n) {
        bay->remove(slot, n - 1);
      }
    }
  }
  media_.clear();
  media_history_.clear();
  queue_sources_.clear();
}

const InsertedMedia* Session::current_media(std::size_t slot) const {
  const auto* bay = core_->service<emu::MediaBay>();
  if (bay == nullptr || slot >= queue_sources_.size()) {
    return nullptr;
  }
  const auto in = bay->current(slot);
  if (!in || *in >= queue_sources_[slot].size() || queue_sources_[slot][*in] >= media_.size()) {
    return nullptr;
  }
  return &media_[queue_sources_[slot][*in]];
}

void Session::reconcile_media() {
  auto* bay = core_->service<emu::MediaBay>();
  if (bay == nullptr) {
    return;
  }
  bool shrunk = false;
  for (std::size_t slot = 0; slot < queue_sources_.size(); ++slot) {
    const auto n = bay->queue(slot).size();
    if (queue_sources_[slot].size() > n) {
      queue_sources_[slot].resize(n);
      shrunk = true;
    }
  }
  if (!shrunk) {
    return;
  }
  // The history becomes the queues as they now stand: each source added once, then what is in.
  media_history_.clear();
  for (std::size_t slot = 0; slot < queue_sources_.size(); ++slot) {
    std::optional<std::size_t> last;
    for (const auto source : queue_sources_[slot]) {
      if (source != last) {
        const auto& m = media_[source];
        media_history_.push_back({0, MediaEvent::Action::Add, slot, m.sha1, m.name, m.path});
        last = source;
      }
    }
    MediaEvent select{0, MediaEvent::Action::Select, slot, {}, {}, {}};
    const auto in = bay->current(slot);
    select.index = in ? static_cast<int>(*in) : -1;
    media_history_.push_back(select);
  }
}

void Session::apply_media_event(const MediaEvent& event) {
  std::vector<std::uint8_t> image;
  if (event.action == MediaEvent::Action::Insert || event.action == MediaEvent::Action::Add) {
    const auto it = std::ranges::find_if(movie_media_, [&](const auto& m) { return m.first == event.sha1; });
    if (it == movie_media_.end()) {
      return;
    }
    image = it->second;
  }
  do_media(event, std::move(image));
}

std::optional<std::vector<std::uint8_t>> Session::save_ram() const {
  const auto* s = core_->service<emu::SaveRam>();
  return s != nullptr ? std::optional(s->save_ram()) : std::nullopt;
}

std::string Session::save_ram_name() const {
  const auto* s = core_->service<emu::SaveRam>();
  return s != nullptr ? s->save_ram_name() : std::string();
}

void Session::load_save_ram(std::span<const std::uint8_t> data) {
  settle_debugger();
  if (auto* s = core_->service<emu::SaveRam>()) {
    s->load_save_ram(data);
    save_ram_is_default_ = save_ram_is_default_ && data.empty();
    machine_changed();
  }
}

void Session::keep_save_ram_in(std::filesystem::path file) {
  save_ram_file_.emplace(std::move(file));
  if (const auto held = save_ram_file_->read()) {
    load_save_ram(*held);
  }
}

void Session::update_save_ram(bool now) {
  const auto* s = core_->service<emu::SaveRam>();
  if (!save_ram_file_ || s == nullptr || !save_ram_is_users_) {
    return;
  }
  settle_debugger();
  if (const auto ram = s->save_ram(); !ram.empty()) { // none: a VIC-20 that never had a Mega-Cart in
    save_ram_file_->keep(ram, now);
  }
}

void Session::save_ram_goes_back() {
  ++times_gone_back_;
  if (!save_ram_file_ || save_ram_file_->went_back()) {
    return;
  }
  try {
    update_save_ram(true);
  } catch (const std::exception& e) {
    if (options_.message) {
      options_.message(e.what());
    }
  }
  save_ram_file_->going_back();
}

// A movie from power-on: the machine's own defaults, not this user's settings.
void Session::save_ram_to_defaults() {
  if (auto* s = core_->service<emu::SaveRam>()) {
    s->load_save_ram({});
    save_ram_is_users_ = false;
    machine_changed();
  }
}

Movie Session::new_movie(std::string author) const {
  Movie movie;
  movie.set_header("MovieVersion", std::string(Movie::kMovieVersion));
  movie.set_header("emuVersion", std::string("Vitrine ") + version::full());
  movie.set_header("OriginalEmuVersion", std::string("Vitrine ") + version::full());
  movie.set_header("Platform", factory_->info().system_id);
  movie.set_header("Core", "Vitrine." + factory_->info().id);
  movie.set_header("GameName", media_.empty() ? std::string("NoMedia") : media_.front().name);
  movie.set_header("Author", std::move(author));
  movie.set_rerecords(0);
  movie.sync_settings = sync_settings_.to_json();
  return movie;
}

void Session::start_recording(std::string author) {
  settle_debugger();
  Movie movie = new_movie(std::move(author));
  // the queues as they stand: every change so far, at frame 0
  for (const auto& e : media_history_) {
    movie.media.push_back(e);
  }
  // Changes to a large image from before the movie are in no medium it names, but a state holds them: so it starts from
  // one, and plays the same whatever is written to the image's changes file afterwards.
  bool images_changed = false;
  if (const auto* bay = core_->service<emu::MediaBay>()) {
    for (std::size_t slot = 0; slot < bay->slots().size(); ++slot) {
      images_changed = images_changed || bay->file_writes(slot).value_or(0) != 0;
    }
  }
  if (core_->counters().frame != 0 || images_changed) {
    core_->reset_counters();
    movie.set_header("StartsFromSavestate", "True");
    movie.anchor_state = write_state();
  } else {
    save_ram_to_defaults();
  }
  if (rewinder_) {
    rewinder_->clear();
  }
  movie_.emplace(std::move(movie), controller(), factory_->info().system_id, MovieMode::Record);
  movie_ended_ = false;
}

std::optional<std::string> Session::mark_chapter() {
  if (!movie_ || movie_->mode() != MovieMode::Record) {
    return std::nullopt;
  }
  auto& chapters = movie_->movie().chapters;
  const auto frame = core().counters().frame;
  std::erase_if(chapters, [&](const Chapter& c) { return c.frame > frame; }); // wound back: what follows is gone
  return chapters[add_chapter(chapters, frame)].title;
}

void Session::start_playback(Movie movie, const MediaResolver& resolver) {
  settle_debugger();
  if (movie.header("Core") != "Vitrine." + factory_->info().id) {
    throw std::runtime_error("this movie is for " + movie.header("Core") + ", not this machine");
  }
  if (movie.sync_settings != sync_settings_.to_json()) {
    throw std::runtime_error("this movie was recorded with different machine settings");
  }
  // Resolve every medium first, so playback never stops halfway for a missing tape.
  movie_media_.clear();
  for (const auto& e : movie.media) {
    if (e.action != MediaEvent::Action::Insert && e.action != MediaEvent::Action::Add) {
      continue;
    }
    if (e.sha1.starts_with(kSampledMediaPrefix)) {
      // read from its file as the movie plays (add_media_file): only where it was recorded
      const auto identity = sampled_sha1(from_utf8(e.path));
      if (!identity) {
        throw std::runtime_error("the movie needs \"" + e.name + "\", which could not be found");
      }
      if (std::string(kSampledMediaPrefix) + *identity != e.sha1) {
        throw std::runtime_error("\"" + e.name + "\" is not the same file the movie was recorded with");
      }
      movie_media_.emplace_back(e.sha1, std::vector<std::uint8_t>{});
      continue;
    }
    auto image = resolver ? resolver(e) : std::nullopt;
    if (image && e.path.ends_with("|*")) {  // a medium the core merged from an archive's files
      image = merge_archive(*image, e.path.substr(0, e.path.size() - 2), media_bay(), e.slot);
    } else if (image && e.path.ends_with("|+")) {  // ...or from its file's fellows in their folder
      const auto file = e.path.substr(0, e.path.size() - 2);
      image = merge_siblings(std::filesystem::path(std::u8string(file.begin(), file.end())), media_bay(), e.slot);
    }
    if (!image) {
      throw std::runtime_error("the movie needs \"" + e.name + "\", which could not be found");
    }
    if (sha1_hex(std::as_bytes(std::span(*image))) != e.sha1) {
      throw std::runtime_error("\"" + e.name + "\" is not the same file the movie was recorded with");
    }
    movie_media_.emplace_back(e.sha1, *image);
  }
  save_image_changes(true);
  save_ram_goes_back();
  movie_.reset();
  image_changes_.forget_all();
  media_are_users_ = false;
  clear_media(); // the movie brings its own
  skip_media_at_frame0_ = false;
  movie_.emplace(std::move(movie), controller(), factory_->info().system_id, MovieMode::Play);
  // Frame-0 media goes in before an anchor state loads (states check which media is inserted).
  if (movie_->movie().anchor_state) {
    for (const auto& event : movie_->media_due(0)) {
      apply_media_event(event);
    }
    load_state_keep_rewind(*movie_->movie().anchor_state);
    save_ram_is_users_ = false; // they are the saved games of whoever recorded it
    // The anchor already has them in, at their recorded positions: don't insert them again.
    skip_media_at_frame0_ = true;
  } else {
    save_ram_to_defaults();
  }
  if (rewinder_) {
    rewinder_->clear();
  }
  if (timeline_) {
    timeline_->state_from_elsewhere();
  }
  movie_ended_ = false;
}

bool Session::rewind_step() {
  settle_debugger();
  if (debugger_ != nullptr) {
    debugger_->forget_stop();
  }
  if (!rewinder_) {
    return false;
  }
  const auto current = core_->counters().frame;
  if (current < 2) {
    return false;
  }
  const auto state = rewinder_->newest_before(current - 1);
  if (state.empty()) {
    return false;
  }
  save_ram_goes_back();
  load_state_keep_rewind(state);
  follow_loaded_images(false);
  if (timeline_) {
    timeline_->moved_back(core_->counters().frame);
  }
  rewound_ = true;
  return true;
}

bool Session::has_printer() const { return core_->service<emu::Printer>() != nullptr; }

bool Session::prints_pictures() const {
  const auto* p = core_->service<emu::Printer>();
  return p != nullptr && p->prints_pictures();
}

int Session::printer_dot_width() const {
  const auto* p = core_->service<emu::Printer>();
  return p != nullptr ? p->dot_width() : 0;
}
bool Session::has_midi_out() const { return core_->service<emu::MidiOut>() != nullptr; }

void Session::load_state_keep_rewind(std::span<const std::byte> state) {
  settle_debugger();
  if (debugger_ != nullptr) {
    debugger_->forget_stop();
  }
  // A failed load can leave a core half-written (and the header check runs after last_lagged_ is
  // read), so keep a known-good copy and restore it on any failure.
  const auto backup = write_state();
  try {
    auto ar = emu::StateArchive::reader(state);
    sync_with_header(ar);
    ar.finish();
  } catch (...) {
    auto restore = emu::StateArchive::reader(backup);
    sync_with_header(restore);
    throw;
  }
  mixed_.reset();
  reconcile_media();
  if (midi_module_) {
    midi_module_->silence();
  }
}

// ---- the timeline ----

void Session::enable_timeline(const TimelineConfig& config) { timeline_.emplace(config); }

Timeline::Machine Session::timeline_machine() {
  Timeline::Machine machine;
  machine.frame = core_->counters().frame;
  // A machine fresh from the factory plays the same anywhere; one with the user's battery-backed memory or a hard disk
  // changed on an earlier day needs its state.
  machine.power_on = machine.frame == 0 && save_ram_is_default_;
  if (const auto* bay = core_->service<emu::MediaBay>(); bay != nullptr && machine.power_on) {
    for (std::size_t slot = 0; slot < bay->slots().size(); ++slot) {
      machine.power_on = machine.power_on && bay->file_writes(slot).value_or(0) == 0;
    }
  }
  machine.save = [this](std::vector<std::byte>& out) {
    auto ar = emu::StateArchive::writer(out);
    sync_with_header(ar);
  };
  machine.media = [this]() -> const std::vector<MediaEvent>& { return media_history_; };
  return machine;
}

void Session::follow(const Timeline& timeline, const Timeline::Route& route, const std::vector<InsertedMedia>& media) {
  const auto state = zstd_decompress(*route.state);
  try {
    load_state_keep_rewind(state);
  } catch (const emu::StateError&) {
    // What was in the slots then has gone since: fill them again as they were.
    const std::vector<InsertedMedia> held = media;
    clear_media();
    replay_media(route.media, held);
    load_state_keep_rewind(state);
  }
  const auto make_changes = [&](const Timeline::Take& take, std::uint64_t frame) {
    for (const auto& event : take.events) {
      if (event.frame != frame) {
        continue;
      }
      std::vector<std::uint8_t> image;
      if (event.action == MediaEvent::Action::Insert || event.action == MediaEvent::Action::Add) {
        const auto it = std::ranges::find(media, event.sha1, &InsertedMedia::sha1);
        if (it == media.end()) {
          throw std::runtime_error("\"" + event.name + "\" is no longer at hand");
        }
        image = it->image;
      }
      do_media(event, std::move(image));
    }
  };
  for (std::size_t i = 0; i < route.legs.size(); ++i) {
    const auto& leg = route.legs[i];
    const auto& take = timeline.takes()[leg.take];
    if (!leg.events_at_from_done) {
      make_changes(take, leg.from);
    }
    for (auto frame = leg.from; frame < leg.to; ++frame) {
      const bool last = frame + 1 == leg.to && i + 1 == route.legs.size();
      run_frame(timeline.input_at({leg.take, frame}, controller()), {.render_video = last, .render_audio = false});
      make_changes(take, frame + 1);
    }
  }
}

void Session::go_to(Timeline::Position position) {
  if (!timeline_) {
    throw std::runtime_error("this session keeps no timeline");
  }
  if (movie_) {
    throw std::runtime_error("stop the movie first");
  }
  const auto route = timeline_->route_to(position);
  if (!route) {
    throw std::runtime_error("that moment is not on the timeline");
  }
  save_image_changes(true);
  save_ram_goes_back();
  const auto backup = write_state();
  const auto backup_history = media_history_;
  auto media = media_;  // (loading an earlier moment may empty the slots)
  replaying_ = true;
  const auto before_frame = std::exchange(before_frame_, {});
  const auto put_back = [&] {
    before_frame_ = before_frame;
    replaying_ = false;
  };
  try {
    follow(*timeline_, *route, media);
  } catch (...) {
    clear_media();
    replay_media(backup_history, media);
    load_state_keep_rewind(backup);
    put_back();
    throw;
  }
  put_back();
  // Everything there ever was stays at hand: another take may need it.
  for (auto& m : media) {
    if (std::ranges::find(media_, m.sha1, &InsertedMedia::sha1) == media_.end()) {
      media_.push_back(std::move(m));
    }
  }
  follow_loaded_images(true);
  if (rewinder_) {
    rewinder_->clear();
  }
  timeline_->moved_to(route->target);
}

Movie Session::timeline_movie(Timeline::Position to, std::optional<Timeline::Position> from, std::string author) {
  if (!timeline_) {
    throw std::runtime_error("this session keeps no timeline");
  }
  const auto& takes = timeline_->takes();
  auto legs = timeline_->path_to(to);
  if (legs.empty()) {
    throw std::runtime_error("that moment is not on the timeline");
  }
  // only what runs without a break: from the last take that begins with a state of its own
  const auto anchor = timeline_->anchor_of(to.take);
  while (legs.front().take != anchor) {
    legs.erase(legs.begin());
  }
  if (from) {
    while (!legs.empty() && legs.front().take != from->take) {
      legs.erase(legs.begin());
    }
    if (legs.empty() || from->frame < legs.front().from || from->frame > legs.front().to) {
      throw std::runtime_error("the machine was changed from outside between those two moments");
    }
    legs.front().from = from->frame;
  }
  if (std::ranges::any_of(legs, [&](const auto& leg) { return !takes[leg.take].exact; })) {
    throw std::runtime_error("this stretch can't be played again exactly: something kept changing the machine's memory");
  }

  Movie movie = new_movie(std::move(author));
  const Timeline::Position start{legs.front().take, legs.front().from};
  const auto& first = takes[start.take];
  if (first.power_on && start.frame == first.start) {
    movie.media = first.media_before;
  } else {
    auto options = options_;
    options.image_changes = {};
    options.message = {};
    Session other(*factory_, sync_settings_, settings_, options);
    auto route = timeline_->route_to(start);
    other.replay_media(route->media, media_);
    other.replaying_ = true;
    other.follow(*timeline_, *route, media_);
    other.core_->reset_counters();
    movie.media = other.media_history_;
    movie.set_header("StartsFromSavestate", "True");
    movie.anchor_state = other.write_state();
  }
  for (auto& e : movie.media) {
    e.frame = 0;
  }
  const InputLogCodec codec(controller(), factory_->info().system_id);
  movie.log_key = codec.log_key();
  for (std::size_t i = 0; i < legs.size(); ++i) {
    const auto& leg = legs[i];
    const auto base = static_cast<std::uint64_t>(movie.frames.size());
    for (const auto& e : takes[leg.take].events) {
      // a cut start's own changes are in its state already
      const bool in_state = i == 0 && from && e.frame <= leg.from;
      if (e.frame < leg.from || e.frame > leg.to || in_state) {
        continue;
      }
      auto event = e;
      event.frame = base + (e.frame - leg.from);
      movie.media.push_back(std::move(event));
    }
    for (auto frame = leg.from; frame < leg.to; ++frame) {
      movie.frames.push_back(codec.encode(timeline_->input_at({leg.take, frame}, controller())));
    }
  }
  return movie;
}

std::string Session::dump_state_text() {
  settle_debugger();
  std::string out;
  auto ar = emu::StateArchive::text(out);
  sync_with_header(ar);
  return out;
}

Session::~Session() = default;

Debugger& Session::debugger() {
  if (debugger_ == nullptr) {
    own_debugger_ = std::make_unique<Debugger>(*this);  // (it registers itself)
  }
  return *debugger_;
}

void Session::settle_debugger() {
  if (debugger_ != nullptr) {
    debugger_->settle();
  }
}

} // namespace vitrine::host
