// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/timeline_strip.h"

#include <RmlUi/Core.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::frontend {

namespace {

using Position = host::Timeline::Position;
using Leg = host::Timeline::Route::Leg;

// A picture's narrowest place on the strip, in dp.
constexpr float kCellWidth = 118.0f;

// The pictures the strip's elements may ask for, by their key ("take:frame").
using Pictures = std::map<std::string, std::shared_ptr<const host::TimelinePicture>>;
Pictures& pictures() {
  static Pictures shared;
  return shared;
}

// <timelinepicture key="...">: one of the timeline's pictures, as large as fits and in proportion.
class PictureElement final : public Rml::Element {
public:
  explicit PictureElement(const Rml::String& tag) : Rml::Element(tag) {}

private:
  void OnAttributeChange(const Rml::ElementAttributes& changed) override {
    Rml::Element::OnAttributeChange(changed);
    if (changed.find("key") != changed.end()) {
      const auto it = pictures().find(GetAttribute<Rml::String>("key", ""));
      picture_ = it == pictures().end() ? nullptr : it->second;
      texture_.Release();
      geometry_.Release();
    }
  }
  void OnResize() override { geometry_.Release(); }

  void OnRender() override {
    auto* manager = GetRenderManager();
    if (!picture_ || picture_->width <= 0 || manager == nullptr) {
      return;
    }
    if (!texture_) {
      texture_ = manager->MakeCallbackTexture([picture = picture_](const Rml::CallbackTextureInterface& out) {
        std::vector<Rml::byte> rgba;
        rgba.reserve(picture->pixels.size() * 4);
        for (const auto p : picture->pixels) {
          rgba.push_back(static_cast<Rml::byte>((p >> 11) * 255 / 31));
          rgba.push_back(static_cast<Rml::byte>(((p >> 5) & 63) * 255 / 63));
          rgba.push_back(static_cast<Rml::byte>((p & 31) * 255 / 31));
          rgba.push_back(255);
        }
        return out.GenerateTexture(rgba, {picture->width, picture->height});
      });
    }
    if (!geometry_) {
      const auto room = GetBox().GetSize(Rml::BoxArea::Content);
      const float scale =
          std::min(room.x / static_cast<float>(picture_->width), room.y / static_cast<float>(picture_->height));
      const Rml::Vector2f size(static_cast<float>(picture_->width) * scale,
                               static_cast<float>(picture_->height) * scale);
      Rml::Mesh mesh;
      Rml::MeshUtilities::GenerateQuad(mesh, (room - size) * 0.5f, size, Rml::ColourbPremultiplied(255, 255), {0, 0},
                                       {1, 1});
      geometry_ = manager->MakeGeometry(std::move(mesh));
    }
    geometry_.Render(GetAbsoluteOffset(Rml::BoxArea::Content), texture_);
  }

  std::shared_ptr<const host::TimelinePicture> picture_;
  Rml::CallbackTexture texture_;
  Rml::Geometry geometry_;
};

struct TakeView {
  int index = 0;
  bool current = false;
  Rml::String label;
  Rml::String title;
};
struct CellView {
  int index = 0;
  bool current = false;
  Rml::String key;
  Rml::String time;
};
struct MarkView {
  bool branch = false;
  Rml::String left;
  Rml::String title;
};

std::string percent(double part) { return std::format("{:.2f}%", std::clamp(part, 0.0, 1.0) * 100.0); }

std::string clock_text(double seconds) {
  const auto s = static_cast<long long>(seconds);
  return s >= 3600 ? std::format("{}:{:02}:{:02}", s / 3600, s / 60 % 60, s % 60)
                   : std::format("{}:{:02}", s / 60, s % 60);
}

} // namespace

struct TimelineStrip::Impl {
  Rml::Context* context = nullptr;
  Rml::ElementDocument* document = nullptr;
  Rml::DataModelHandle model;
  Callbacks callbacks;

  const host::Timeline* timeline = nullptr; // only during show()'s loop and the clicks that follow it
  double rate = 50.0;
  std::size_t shown_take = 0;   // the path shown leads to this take's end
  std::optional<Position> seen; // the machine's place when last shown
  std::size_t seen_takes = 0;
  int cells = 0;
  std::vector<Leg> path;
  std::vector<std::uint64_t> offsets; // of each leg, in frames from the path's start
  std::uint64_t total = 1;
  std::uint64_t head = 0; // offset
  std::optional<Position> start, end;
  std::vector<Position> cell_positions;

  Rml::String time, length, note, range_left, range_width, head_left, preview_left, preview_key;
  bool has_start = false, has_range = false, dragging = false;
  std::vector<TakeView> takes;
  std::vector<CellView> pictures_shown;
  std::vector<MarkView> marks;

  [[nodiscard]] double seconds(std::uint64_t frames) const { return static_cast<double>(frames) / rate; }

  [[nodiscard]] std::optional<std::uint64_t> offset_of(Position p) const {
    for (std::size_t i = path.size(); i-- > 0;) {
      if (path[i].take == p.take && p.frame >= path[i].from && p.frame <= path[i].to) {
        return offsets[i] + (p.frame - path[i].from);
      }
    }
    return std::nullopt;
  }

  [[nodiscard]] Position at(std::uint64_t offset) const {
    std::size_t i = 0;
    while (i + 1 < path.size() && offset > offsets[i] + (path[i].to - path[i].from)) {
      ++i;
    }
    return {path[i].take, std::min(path[i].from + (offset - offsets[i]), path[i].to)};
  }

  // The last picture taken at or before a moment (or the first there is).
  [[nodiscard]] const host::Timeline::Checkpoint* picture_near(std::uint64_t offset, Position& where) const {
    const host::Timeline::Checkpoint* best = nullptr;
    for (std::size_t i = 0; i < path.size(); ++i) {
      for (const auto& c : timeline->takes()[path[i].take].checkpoints) {
        if (c.frame < path[i].from || c.frame > path[i].to || c.picture.width == 0) {
          continue;
        }
        if (best != nullptr && offsets[i] + (c.frame - path[i].from) > offset) {
          return best;
        }
        best = &c;
        where = {path[i].take, c.frame};
      }
    }
    return best;
  }

  std::string keep_picture(const host::Timeline::Checkpoint& c, Position where) {
    auto key = std::format("{}:{}", where.take, where.frame);
    auto& kept = pictures()[key];
    if (!kept || kept->pixels != c.picture.pixels) {
      kept = std::make_shared<const host::TimelinePicture>(c.picture);
    }
    return key;
  }

  void lay_out() {
    const auto& all = timeline->takes();
    path = timeline->path_to({shown_take, all[shown_take].end});
    offsets.clear();
    std::uint64_t sum = 0;
    for (const auto& leg : path) {
      offsets.push_back(sum);
      sum += leg.to - leg.from;
    }
    total = std::max<std::uint64_t>(sum, 1);

    marks.clear();
    for (std::size_t i = 0; i < path.size(); ++i) {
      for (const auto& e : all[path[i].take].events) {
        if (e.frame >= path[i].from && e.frame <= path[i].to && !e.name.empty()) {
          marks.push_back(
              {false, percent(static_cast<double>(offsets[i] + (e.frame - path[i].from)) / static_cast<double>(total)),
               e.name});
        }
      }
    }
    for (std::size_t t = 0; t < all.size(); ++t) {
      if (const auto off = all[t].parent ? offset_of(*all[t].parent) : std::nullopt) {
        marks.push_back({true, percent(static_cast<double>(*off) / static_cast<double>(total)),
                         std::format("Take {} begins", t + 1)});
      }
    }

    pictures().clear();
    pictures_shown.clear();
    cell_positions.clear();
    std::optional<Position> last;
    for (int i = 0; i < cells; ++i) {
      Position where;
      const auto* c =
          picture_near(total * static_cast<std::uint64_t>(2 * i + 1) / static_cast<std::uint64_t>(2 * cells), where);
      if (c == nullptr || last == where) {
        continue; // a short session has fewer pictures than there is room for
      }
      last = where;
      pictures_shown.push_back({static_cast<int>(cell_positions.size()), false, keep_picture(*c, where),
                                clock_text(seconds(offset_of(where).value_or(0)))});
      cell_positions.push_back(where);
    }

    takes.clear();
    for (std::size_t t = 0; t < all.size(); ++t) {
      takes.push_back(
          {static_cast<int>(t), t == shown_take, std::format("Take {}", t + 1),
           clock_text(seconds(all[t].end - all[t].start)) + (all[t].exact ? "" : ", only at its pictures")});
    }
    constexpr std::size_t kMostTakes = 6; // the latest, and the one shown
    while (takes.size() > kMostTakes) {
      takes.erase(takes.begin() + (takes.front().current ? 1 : 0));
    }
  }

  void place_head() {
    const double part = static_cast<double>(head) / static_cast<double>(total);
    head_left = percent(part);
    time = clock_text(seconds(head));
    length = clock_text(seconds(total));
    for (std::size_t i = 0; i < pictures_shown.size(); ++i) {
      const auto off = offset_of(cell_positions[i]).value_or(0);
      const auto next = i + 1 < pictures_shown.size() ? offset_of(cell_positions[i + 1]).value_or(total) : total + 1;
      pictures_shown[i].current = head >= off && head < next;
    }
    const auto from = start ? offset_of(*start) : std::nullopt;
    const auto to = end ? offset_of(*end) : std::nullopt;
    has_start = from.has_value();
    has_range = from && to && *to > *from;
    if (from) {
      const auto until = has_range ? *to : std::max(head, *from);
      range_left = percent(static_cast<double>(*from) / static_cast<double>(total));
      range_width = percent(static_cast<double>(until - *from) / static_cast<double>(total));
      note = std::format("{} chosen", clock_text(seconds(until - *from)));
    } else {
      note = seen && total > 1 && head < total ? "What came after stays, as a take of its own, when you play on" : "";
    }
    if (dragging) {
      preview_left = percent(part);
      Position where;
      if (const auto* c = picture_near(head, where)) {
        preview_key = keep_picture(*c, where);
      }
    }
    model.DirtyAllVariables();
  }

  [[nodiscard]] std::uint64_t offset_at(float mouse_x) const {
    auto* bar = document->GetElementById("tl-bar");
    const float width = std::max(bar->GetBox().GetSize().x, 1.0f);
    const double part = std::clamp((mouse_x - bar->GetAbsoluteLeft()) / width, 0.0f, 1.0f);
    return static_cast<std::uint64_t>(std::llround(part * static_cast<double>(total)));
  }

  void move_to(std::uint64_t offset) {
    head = std::min(offset, total);
    dragging = true;
    place_head();
  }

  [[nodiscard]] std::pair<std::optional<Position>, Position> chosen() const {
    if (has_range) {
      return {start, *end};
    }
    return {has_start ? start : std::nullopt, at(has_start ? std::max(head, *offset_of(*start)) : total)};
  }
};

TimelineStrip::TimelineStrip(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks)
    : impl_(std::make_unique<Impl>()) {
  auto& s = *impl_;
  s.context = context;
  s.callbacks = std::move(callbacks);

  static Rml::ElementInstancerGeneric<PictureElement> instancer;
  Rml::Factory::RegisterElementInstancer("timelinepicture", &instancer);

  auto ctor = context->CreateDataModel("timeline");
  if (!ctor) {
    throw std::runtime_error("could not create the timeline data model");
  }
  if (auto take = ctor.RegisterStruct<TakeView>()) {
    take.RegisterMember("index", &TakeView::index);
    take.RegisterMember("current", &TakeView::current);
    take.RegisterMember("label", &TakeView::label);
    take.RegisterMember("title", &TakeView::title);
  }
  if (auto cell = ctor.RegisterStruct<CellView>()) {
    cell.RegisterMember("index", &CellView::index);
    cell.RegisterMember("current", &CellView::current);
    cell.RegisterMember("key", &CellView::key);
    cell.RegisterMember("time", &CellView::time);
  }
  if (auto mark = ctor.RegisterStruct<MarkView>()) {
    mark.RegisterMember("branch", &MarkView::branch);
    mark.RegisterMember("left", &MarkView::left);
    mark.RegisterMember("title", &MarkView::title);
  }
  ctor.RegisterArray<std::vector<TakeView>>();
  ctor.RegisterArray<std::vector<CellView>>();
  ctor.RegisterArray<std::vector<MarkView>>();
  ctor.Bind("takes", &s.takes);
  ctor.Bind("pictures", &s.pictures_shown);
  ctor.Bind("marks", &s.marks);
  ctor.Bind("time", &s.time);
  ctor.Bind("length", &s.length);
  ctor.Bind("note", &s.note);
  ctor.Bind("has_start", &s.has_start);
  ctor.Bind("has_range", &s.has_range);
  ctor.Bind("range_left", &s.range_left);
  ctor.Bind("range_width", &s.range_width);
  ctor.Bind("head_left", &s.head_left);
  ctor.Bind("dragging", &s.dragging);
  ctor.Bind("preview_left", &s.preview_left);
  ctor.Bind("preview_key", &s.preview_key);

  const auto bind = [&](const char* name, std::function<void(const Rml::VariantList&)> action) {
    ctor.BindEventCallback(
        name, [&s, action = std::move(action)](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
          if (s.timeline != nullptr && !s.path.empty()) {
            action(args);
          }
        });
  };
  bind("take", [&s](const Rml::VariantList& args) {
    s.shown_take = args.at(0).Get<std::size_t>();
    s.callbacks.go_to({s.shown_take, s.timeline->takes().at(s.shown_take).end});
  });
  bind("picture",
       [&s](const Rml::VariantList& args) { s.callbacks.go_to(s.cell_positions.at(args.at(0).Get<std::size_t>())); });
  // A drag shows the pictures; the machine goes there when it is let go.
  bind("press", [&s](const Rml::VariantList& args) { s.move_to(s.offset_at(args.at(0).Get<float>())); });
  bind("drag", [&s](const Rml::VariantList& args) { s.move_to(s.offset_at(args.at(0).Get<float>())); });
  bind("release", [&s](const Rml::VariantList&) {
    if (std::exchange(s.dragging, false)) {
      s.place_head();
      s.callbacks.go_to(s.at(s.head));
    }
  });
  bind("mark_start", [&s](const Rml::VariantList&) {
    s.start = s.at(s.head);
    s.end.reset();
    s.place_head();
  });
  bind("mark_end", [&s](const Rml::VariantList&) {
    s.end = s.at(s.head);
    s.place_head();
  });
  bind("clear_marks", [&s](const Rml::VariantList&) {
    s.start.reset();
    s.end.reset();
    s.place_head();
  });
  bind("save_movie", [&s](const Rml::VariantList&) {
    const auto [from, to] = s.chosen();
    s.callbacks.save_movie(from, to);
  });
  bind("save_video", [&s](const Rml::VariantList&) {
    const auto [from, to] = s.chosen();
    s.callbacks.save_video(from, to);
  });
  bind("play", [&s](const Rml::VariantList&) { s.callbacks.play(); });
  bind("close", [&s](const Rml::VariantList&) { s.callbacks.close(); });
  s.model = ctor.GetModelHandle();

  const auto path = (ui_dir / "timeline.rml").string();
  s.document = context->LoadDocument(path);
  if (s.document == nullptr) {
    throw std::runtime_error("could not load UI document " + path);
  }
}

TimelineStrip::~TimelineStrip() { pictures().clear(); }

void TimelineStrip::show(const host::Timeline& timeline, Rational frame_rate) {
  auto& s = *impl_;
  if (timeline.empty()) {
    hide();
    return;
  }
  const bool opening = !visible();
  s.timeline = &timeline;
  s.rate = frame_rate.num > 0 ? static_cast<double>(frame_rate.num) / static_cast<double>(frame_rate.den) : 50.0;
  const float dp = std::max(s.context->GetDensityIndependentPixelRatio(), 0.5f);
  const int cells =
      std::clamp(static_cast<int>(static_cast<float>(s.context->GetDimensions().x) / dp / kCellWidth), 3, 24);
  const auto now = timeline.now();
  if (opening || s.seen != now || s.cells != cells || s.seen_takes != timeline.takes().size()) {
    s.seen = now;
    s.cells = cells;
    s.seen_takes = timeline.takes().size();
    // what is shown stays while the machine is somewhere on it; playing on shows the new take
    if (opening || s.shown_take >= s.seen_takes || !s.offset_of(now)) {
      s.shown_take = now.take;
    }
    s.lay_out();
    if (!s.dragging) {
      s.head = s.offset_of(now).value_or(s.total);
    }
    s.place_head();
  }
  if (opening) {
    s.document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
  }
}

void TimelineStrip::hide() {
  auto& s = *impl_;
  s.timeline = nullptr;
  s.dragging = false;
  if (s.document->IsVisible()) {
    s.document->Hide();
  }
}

bool TimelineStrip::visible() const { return impl_->document->IsVisible(); }

void TimelineStrip::raise() { impl_->document->PullToFront(); }

void TimelineStrip::reset() {
  hide();
  auto& s = *impl_;
  s.shown_take = 0;
  s.seen.reset();
  s.path.clear();
  s.start.reset();
  s.end.reset();
}

} // namespace vitrine::frontend
