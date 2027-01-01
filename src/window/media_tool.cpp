// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "window/media_tool.h"

#include "window/about_window.h"
#include "window/key_names.h"

#include <RmlUi/Core.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <map>
#include <memory>
#include <stdexcept>
#include <utility>

namespace vitrine::frontend {

namespace {

using View = host::MediaDesk::View;

struct RowView {
  int index = 0;
  Rml::String name, size, about, date;
  bool folder = false, selected = false, cursor = false, wrong = false;
};
struct ChoiceView {
  int index = 0;
  Rml::String label, note;
  bool selected = false;
};
struct TabView {
  int index = 0;
  Rml::String label, path;
  bool selected = false, other = false, changed = false;
};
struct PaneView {
  int index = 0;
  bool active = false, empty = false, can_change = false, tape = false, blocks = false;
  Rml::String title, what, facts, problem, folder, status;
  int more = 0;
  Rml::Vector<ChoiceView> volumes;
  Rml::Vector<RowView> rows;
};
struct CopyView {
  Rml::String name, becomes, lost;
  bool refused = false;
};

struct TrackView {
  int index = 0;
  Rml::String name, sectors; // the sectors as RML, each in its place
  bool selected = false;
};
struct ByteRowView {
  int at = 0;
  Rml::String place, hex, text;
};
struct CompareRowView {
  int index = 0;
  Rml::String name, about, first, second, result;
  bool opens = false;
};

// A track's sectors, each a box where it is; one that goes round the end is in two pieces.
Rml::String sectors_rml(const media::MapTrack& track, int selected) {
  Rml::String out;
  for (std::size_t i = 0; i < track.sectors.size(); ++i) {
    const auto& s = track.sectors[i];
    const auto* const kind = !s.id_ok || !s.data_ok ? "bad"
                             : !s.has_data          ? "none"
                             : s.weak               ? "weak"
                             : s.deleted            ? "deleted"
                                                    : "good";
    const auto box = [&](double from, double length) {
      out += Rml::CreateString("<div class=\"mt-sector %s%s\" style=\"left: %.2f%%; width: %.2f%%;\"/>", kind,
                               static_cast<int>(i) == selected ? " picked" : "", from * 100, length * 100);
    };
    const double length = std::max(s.length, 0.004); // an ID alone is still to be seen
    box(s.start, std::min(length, 1 - s.start));
    if (s.start + length > 1) {
      box(0, s.start + length - 1);
    }
  }
  return out;
}

// Text to put in RML as it is. Two braces would start an expression, and one that makes no sense loses all the text.
Rml::String plain_rml(const Rml::String& text) {
  Rml::String out;
  for (const char c : Rml::StringUtilities::EncodeRml(text)) {
    if (c == '{' || c == '}') {
      out += c == '{' ? "&#123;" : "&#125;";
    } else {
      out += c;
    }
  }
  return out;
}

// A row's bytes, those that stand out in a span of their own. The spaces are ones that don't break: RmlUi leaves out a
// piece of text with nothing but ordinary ones, and the row would move.
void byte_row(ByteRowView& to, const host::BytePage::Row& row) {
  using Mark = host::BytePage::Mark;
  static constexpr const char* kSpace = "\xC2\xA0";
  static constexpr std::array<const char*, 5> kClass = {"", "picked", "cursor", "changed", "changed cursor"};
  for (std::size_t i = 0; i < static_cast<std::size_t>(row.count); ++i) {
    const auto mark = row.marks[i];
    const auto c = static_cast<char>(row.bytes[i]);
    const auto text = row.bytes[i] < 0x20 || row.bytes[i] >= 0x7F ? Rml::String("·")
                      : c == ' '                                  ? Rml::String(kSpace)
                                                                  : plain_rml(Rml::String(1, c));
    const auto hex = Rml::CreateString("%02X", static_cast<unsigned>(row.bytes[i]));
    const auto gap = i == 7 ? Rml::String(kSpace) + kSpace : Rml::String(kSpace);
    if (mark == Mark::None) {
      to.hex += hex + gap;
      to.text += text;
    } else {
      const auto open = Rml::String("<span class=\"") + kClass[static_cast<std::size_t>(mark)] + "\">";
      to.hex += open + hex + "</span>" + gap;
      to.text += open + text + "</span>";
    }
  }
  for (auto i = static_cast<std::size_t>(row.count); i < host::BytePage::kWide; ++i) {
    to.hex += i == 7 ? "    " : "   ";
  }
}

// The pictures the window's elements may show, by their key.
std::map<Rml::String, std::shared_ptr<const media::Picture>>& shown_pictures() {
  static std::map<Rml::String, std::shared_ptr<const media::Picture>> shared;
  return shared;
}

// <mediapicture key="...">: a picture as large as fits, in the machine's proportions. The pixels stay sharp: it is
// enlarged by whole numbers first, and only what is left is smoothed.
class PictureElement final : public Rml::Element {
public:
  explicit PictureElement(const Rml::String& tag) : Rml::Element(tag) {}

private:
  void OnAttributeChange(const Rml::ElementAttributes& changed) override {
    Rml::Element::OnAttributeChange(changed);
    if (changed.find("key") != changed.end()) {
      const auto it = shown_pictures().find(GetAttribute<Rml::String>("key", ""));
      picture_ = it == shown_pictures().end() ? nullptr : it->second;
      texture_.Release();
      geometry_.Release();
    }
  }
  void OnResize() override { geometry_.Release(); }

  void OnRender() override {
    auto* manager = GetRenderManager();
    if (picture_ == nullptr || manager == nullptr) {
      return;
    }
    if (!texture_) {
      texture_ = manager->MakeCallbackTexture([picture = picture_](const Rml::CallbackTextureInterface& out) {
        const int width = picture->width, height = picture->height;
        const int times = std::clamp(2048 / std::max({width, height, 1}), 1, 4),
                  down = std::max({width, height}) / 4096 + 1;
        const Rml::Vector2i size(std::max(1, width / down) * times, std::max(1, height / down) * times);
        std::vector<Rml::byte> rgba(static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y) * 4);
        std::size_t at = 0;
        for (int y = 0; y < size.y; ++y) {
          for (int x = 0; x < size.x; ++x) {
            const auto from = static_cast<std::size_t>(y / times * down) * static_cast<std::size_t>(width) +
                              static_cast<std::size_t>(x / times * down);
            const auto c = picture->rgba[from];
            const auto alpha = c >> 24;
            for (int shift = 0; shift < 24; shift += 8) { // premultiplied
              rgba[at++] = static_cast<Rml::byte>((c >> shift & 0xFF) * alpha / 255);
            }
            rgba[at++] = static_cast<Rml::byte>(alpha);
          }
        }
        return out.GenerateTexture(rgba, size);
      });
    }
    if (!geometry_) {
      const auto room = GetBox().GetSize(Rml::BoxArea::Content);
      const float width = static_cast<float>(picture_->width) * static_cast<float>(picture_->shape);
      const auto height = static_cast<float>(picture_->height);
      const float scale = std::min(room.x / width, room.y / height);
      const Rml::Vector2f size(width * scale, height * scale);
      Rml::Mesh mesh;
      Rml::MeshUtilities::GenerateQuad(mesh, (room - size) * 0.5F, size, Rml::ColourbPremultiplied(255, 255), {0, 0},
                                       {1, 1});
      geometry_ = manager->MakeGeometry(std::move(mesh));
    }
    geometry_.Render(GetAbsoluteOffset(Rml::BoxArea::Content), texture_);
  }

  std::shared_ptr<const media::Picture> picture_;
  Rml::CallbackTexture texture_;
  Rml::Geometry geometry_;
};

// The key an element asks for a picture by: a new one for each picture, as an element looks only when it changes.
Rml::String picture_key(Rml::String& key, std::shared_ptr<const media::Picture>& held,
                        const std::shared_ptr<const media::Picture>& picture) {
  if (picture != held) {
    static int last = 0;
    shown_pictures().erase(key);
    held = picture;
    key = picture == nullptr ? Rml::String() : "p" + std::to_string(++last);
    if (picture != nullptr) {
      shown_pictures()[key] = picture;
    }
  }
  return key;
}

void choices(Rml::Vector<ChoiceView>& to, const std::vector<host::MediaDesk::Choice>& from) {
  to.clear();
  for (const auto& c : from) {
    to.push_back({static_cast<int>(to.size()), c.label, c.note, c.selected});
  }
}

} // namespace

struct MediaTool::Impl {
  explicit Impl(host::MediaDesk& to_show) : desk(to_show) {}

  host::MediaDesk& desk;
  Rml::Context* context = nullptr;
  Rml::ElementDocument* document = nullptr;
  Rml::DataModelHandle model;
  bool skip_click = false;
  int follow = 0; // loops until the row with the cursor is scrolled into view: it has to be laid out first

  Rml::String page, selected, selected_about, note, label, undo, redo, naming, copy_title, question;
  std::unique_ptr<AboutWindow> about; // Place::Alone
  bool alone = false, split = false, converted = false, labelled = false, can_convert = false, busy = false;
  bool changed = false, can_copy = false;
  // of the pane that has the keyboard
  bool can_change = false, tape = false, blocks = false, folders = false, any_rows = false;
  int picked = 0;
  Rml::Vector<TabView> tabs;
  Rml::Vector<PaneView> panes;
  Rml::Vector<ChoiceView> formats, blanks, recent, answers, settings;
  Rml::String run, pass;
  bool has_settings = false;
  Rml::Vector<CopyView> copy;
  Rml::Vector<Rml::String> preview, losses;
  // the closer look
  bool map_round = false;
  Rml::String disk_key, disk_back_key;
  std::shared_ptr<const media::Picture> disk_front, disk_back;
  bool can_map = false, can_compare = false, map_sides = false, map_has_bytes = false, compare_inside = false;
  Rml::String map_about, map_legend, map_selected, bytes_title, bytes_where, bytes_problem, looked_for, compare_first,
      compare_second, compare_about;
  Rml::Vector<TrackView> tracks, tracks_back; // the second side's
  Rml::Vector<Rml::String> map_facts, byte_facts;
  Rml::Vector<ByteRowView> byte_rows;
  Rml::Vector<ChoiceView> found;
  Rml::Vector<CompareRowView> compared;
  // checking, whole folders, new hard disks
  bool can_check = false, can_format = false, can_repair = false, report_copies = false, work_converts = false,
       work_loss = false, divisible = false;
  Rml::String report_title, report_about, partitions = "rest";
  Rml::Vector<CompareRowView> report;
  Rml::Vector<ChoiceView> works, sizes;
  int report_more = 0;
  void show_jobs(const View& v);
  float byte_place = 0;
  int waiting = 0, compare_more = 0;
  int rows_said = 0;
  void show_closer(const View& v);
  void count_rows();
  // a tape's sound
  bool can_hear = false, playing = false, can_play = false, zoomed = false;
  Rml::String wave_title, wave_about, wave_stretch, wave_rml, wave_parts_rml;
  Rml::Vector<ChoiceView> wave_list;
  float wave_cursor = -1, wave_played = -1;
  int wave_more = 0;
  void show_wave(const View& v);
  // a file as what it is
  Rml::String show_title, show_about, show_problem, show_more, show_text, show_key, thumb_key;
  std::shared_ptr<const media::Picture> show_picture, thumbnail;
  Rml::Vector<ChoiceView> show_ways;
  bool show_sound = false, show_tune = false, show_playing = false;
  void show_file(const View& v);

  void register_types(Rml::DataModelConstructor& ctor);
  void bind(Rml::DataModelConstructor& ctor);
  void show(const View& v);
};

void MediaTool::Impl::register_types(Rml::DataModelConstructor& ctor) {
  if (auto r = ctor.RegisterStruct<RowView>()) {
    r.RegisterMember("index", &RowView::index);
    r.RegisterMember("name", &RowView::name);
    r.RegisterMember("size", &RowView::size);
    r.RegisterMember("about", &RowView::about);
    r.RegisterMember("date", &RowView::date);
    r.RegisterMember("folder", &RowView::folder);
    r.RegisterMember("selected", &RowView::selected);
    r.RegisterMember("cursor", &RowView::cursor);
    r.RegisterMember("wrong", &RowView::wrong);
  }
  ctor.RegisterArray<Rml::Vector<RowView>>();
  if (auto c = ctor.RegisterStruct<ChoiceView>()) {
    c.RegisterMember("index", &ChoiceView::index);
    c.RegisterMember("label", &ChoiceView::label);
    c.RegisterMember("note", &ChoiceView::note);
    c.RegisterMember("selected", &ChoiceView::selected);
  }
  ctor.RegisterArray<Rml::Vector<ChoiceView>>();
  if (auto t = ctor.RegisterStruct<TabView>()) {
    t.RegisterMember("index", &TabView::index);
    t.RegisterMember("label", &TabView::label);
    t.RegisterMember("path", &TabView::path);
    t.RegisterMember("selected", &TabView::selected);
    t.RegisterMember("other", &TabView::other);
    t.RegisterMember("changed", &TabView::changed);
  }
  ctor.RegisterArray<Rml::Vector<TabView>>();
  if (auto p = ctor.RegisterStruct<PaneView>()) {
    p.RegisterMember("index", &PaneView::index);
    p.RegisterMember("active", &PaneView::active);
    p.RegisterMember("empty", &PaneView::empty);
    p.RegisterMember("can_change", &PaneView::can_change);
    p.RegisterMember("tape", &PaneView::tape);
    p.RegisterMember("blocks", &PaneView::blocks);
    p.RegisterMember("title", &PaneView::title);
    p.RegisterMember("what", &PaneView::what);
    p.RegisterMember("facts", &PaneView::facts);
    p.RegisterMember("problem", &PaneView::problem);
    p.RegisterMember("folder", &PaneView::folder);
    p.RegisterMember("status", &PaneView::status);
    p.RegisterMember("more", &PaneView::more);
    p.RegisterMember("volumes", &PaneView::volumes);
    p.RegisterMember("rows", &PaneView::rows);
  }
  ctor.RegisterArray<Rml::Vector<PaneView>>();
  if (auto c = ctor.RegisterStruct<CopyView>()) {
    c.RegisterMember("name", &CopyView::name);
    c.RegisterMember("becomes", &CopyView::becomes);
    c.RegisterMember("lost", &CopyView::lost);
    c.RegisterMember("refused", &CopyView::refused);
  }
  ctor.RegisterArray<Rml::Vector<CopyView>>();
  if (auto t = ctor.RegisterStruct<TrackView>()) {
    t.RegisterMember("index", &TrackView::index);
    t.RegisterMember("name", &TrackView::name);
    t.RegisterMember("sectors", &TrackView::sectors);
    t.RegisterMember("selected", &TrackView::selected);
  }
  ctor.RegisterArray<Rml::Vector<TrackView>>();
  if (auto r = ctor.RegisterStruct<ByteRowView>()) {
    r.RegisterMember("at", &ByteRowView::at);
    r.RegisterMember("place", &ByteRowView::place);
    r.RegisterMember("hex", &ByteRowView::hex);
    r.RegisterMember("text", &ByteRowView::text);
  }
  ctor.RegisterArray<Rml::Vector<ByteRowView>>();
  if (auto r = ctor.RegisterStruct<CompareRowView>()) {
    r.RegisterMember("index", &CompareRowView::index);
    r.RegisterMember("name", &CompareRowView::name);
    r.RegisterMember("about", &CompareRowView::about);
    r.RegisterMember("first", &CompareRowView::first);
    r.RegisterMember("second", &CompareRowView::second);
    r.RegisterMember("result", &CompareRowView::result);
    r.RegisterMember("opens", &CompareRowView::opens);
  }
  ctor.RegisterArray<Rml::Vector<CompareRowView>>();
  ctor.RegisterArray<Rml::Vector<Rml::String>>();
}

void MediaTool::Impl::bind(Rml::DataModelConstructor& ctor) {
  ctor.Bind("page", &page);
  ctor.Bind("alone", &alone);
  ctor.Bind("split", &split);
  ctor.Bind("tabs", &tabs);
  ctor.Bind("panes", &panes);
  ctor.Bind("recent", &recent);
  ctor.Bind("selected", &selected);
  ctor.Bind("selected_about", &selected_about);
  ctor.Bind("preview", &preview);
  ctor.Bind("formats", &formats);
  ctor.Bind("losses", &losses);
  ctor.Bind("converted", &converted);
  ctor.Bind("blanks", &blanks);
  ctor.Bind("labelled", &labelled);
  ctor.Bind("settings", &settings);
  ctor.Bind("has_settings", &has_settings);
  ctor.Bind("run", &run);
  ctor.Bind("pass", &pass);
  ctor.Bind("label", &label);
  ctor.Bind("note", &note);
  ctor.Bind("can_convert", &can_convert);
  ctor.Bind("busy", &busy);
  ctor.Bind("changed", &changed);
  ctor.Bind("undo", &undo);
  ctor.Bind("redo", &redo);
  ctor.Bind("naming", &naming);
  ctor.Bind("copy_title", &copy_title);
  ctor.Bind("copy", &copy);
  ctor.Bind("can_copy", &can_copy);
  ctor.Bind("question", &question);
  ctor.Bind("answers", &answers);
  ctor.Bind("can_change", &can_change);
  ctor.Bind("tape", &tape);
  ctor.Bind("blocks", &blocks);
  ctor.Bind("folders", &folders);
  ctor.Bind("any_rows", &any_rows);
  ctor.Bind("picked", &picked);
  ctor.Bind("show_title", &show_title);
  ctor.Bind("show_about", &show_about);
  ctor.Bind("show_problem", &show_problem);
  ctor.Bind("show_more", &show_more);
  ctor.Bind("show_text", &show_text);
  ctor.Bind("show_key", &show_key);
  ctor.Bind("thumb_key", &thumb_key);
  ctor.Bind("show_ways", &show_ways);
  ctor.Bind("show_sound", &show_sound);
  ctor.Bind("show_tune", &show_tune);
  ctor.Bind("show_playing", &show_playing);
  ctor.Bind("can_hear", &can_hear);
  ctor.Bind("playing", &playing);
  ctor.Bind("can_play", &can_play);
  ctor.Bind("zoomed", &zoomed);
  ctor.Bind("wave_title", &wave_title);
  ctor.Bind("wave_about", &wave_about);
  ctor.Bind("wave_stretch", &wave_stretch);
  ctor.Bind("wave_rml", &wave_rml);
  ctor.Bind("wave_parts_rml", &wave_parts_rml);
  ctor.Bind("wave_list", &wave_list);
  ctor.Bind("wave_cursor", &wave_cursor);
  ctor.Bind("wave_played", &wave_played);
  ctor.Bind("wave_more", &wave_more);
  ctor.Bind("can_map", &can_map);
  ctor.Bind("can_compare", &can_compare);
  ctor.Bind("map_sides", &map_sides);
  ctor.Bind("map_round", &map_round);
  ctor.Bind("disk_key", &disk_key);
  ctor.Bind("disk_back_key", &disk_back_key);
  ctor.Bind("map_has_bytes", &map_has_bytes);
  ctor.Bind("map_about", &map_about);
  ctor.Bind("map_legend", &map_legend);
  ctor.Bind("map_selected", &map_selected);
  ctor.Bind("map_facts", &map_facts);
  ctor.Bind("tracks", &tracks);
  ctor.Bind("tracks_back", &tracks_back);
  ctor.Bind("bytes_title", &bytes_title);
  ctor.Bind("bytes_where", &bytes_where);
  ctor.Bind("bytes_problem", &bytes_problem);
  ctor.Bind("byte_facts", &byte_facts);
  ctor.Bind("byte_rows", &byte_rows);
  ctor.Bind("byte_place", &byte_place);
  ctor.Bind("waiting", &waiting);
  ctor.Bind("looked_for", &looked_for);
  ctor.Bind("found", &found);
  ctor.Bind("compare_first", &compare_first);
  ctor.Bind("compare_second", &compare_second);
  ctor.Bind("compare_about", &compare_about);
  ctor.Bind("compare_inside", &compare_inside);
  ctor.Bind("compare_more", &compare_more);
  ctor.Bind("compared", &compared);
  ctor.Bind("can_check", &can_check);
  ctor.Bind("can_format", &can_format);
  ctor.Bind("can_repair", &can_repair);
  ctor.Bind("report_copies", &report_copies);
  ctor.BindEventCallback("copy_line", [this](Rml::DataModelHandle handle, Rml::Event&, const Rml::VariantList& args) {
    if (report_copies && !args.empty()) {
      const auto text = args[0].Get<Rml::String>();
      Rml::GetSystemInterface()->SetClipboardText(text);
      note = "Copied " + text;
      handle.DirtyVariable("note");
    }
  });
  ctor.Bind("work_converts", &work_converts);
  ctor.Bind("work_loss", &work_loss);
  ctor.Bind("divisible", &divisible);
  ctor.Bind("report_title", &report_title);
  ctor.Bind("report_about", &report_about);
  ctor.Bind("report", &report);
  ctor.Bind("report_more", &report_more);
  ctor.Bind("works", &works);
  ctor.Bind("sizes", &sizes);
  ctor.Bind("partitions", &partitions);
}

void MediaTool::Impl::show_file(const View& v) {
  const auto& s = v.show;
  show_title = s.title;
  show_about = s.about;
  show_problem = s.problem;
  show_more = s.more;
  show_sound = s.sound;
  show_tune = s.tune;
  show_playing = s.playing;
  choices(show_ways, s.ways);
  show_text.clear();
  for (const auto& line : s.lines) {
    show_text += "<div class=\"mt-line\">" + plain_rml(line) + "</div>";
  }
  show_key = picture_key(show_key, show_picture, s.picture);
  thumb_key = picture_key(thumb_key, thumbnail, v.thumbnail);
}

void MediaTool::Impl::show_wave(const View& v) {
  const auto& w = v.wave;
  can_hear = v.can_hear;
  playing = w.playing;
  can_play = w.can_play;
  zoomed = w.zoomed;
  wave_title = w.title;
  wave_about = w.about;
  wave_stretch = w.stretch;
  wave_more = w.more;
  wave_cursor = static_cast<float>(w.cursor * 100);
  wave_played = static_cast<float>(w.played * 100);
  choices(wave_list, w.list);
  wave_rml.clear();
  const double each = w.peaks.empty() ? 0 : 100.0 / static_cast<double>(w.peaks.size());
  for (std::size_t i = 0; i < w.peaks.size(); ++i) {
    const auto& p = w.peaks[i];
    const double top = 50 - 46.0 * p.high, height = std::max(0.8, 46.0 * (p.high - p.low));
    wave_rml += Rml::CreateString("<div style=\"left: %.3f%%; width: %.3f%%; top: %.1f%%; height: %.1f%%;\"/>",
                                  static_cast<double>(i) * each, each * 1.05, top, height);
  }
  wave_parts_rml.clear();
  for (const auto& p : w.parts) {
    wave_parts_rml +=
        Rml::CreateString("<div class=\"%s%s%s\" style=\"left: %.3f%%; width: %.3f%%;\">", p.data ? "data" : "pulses",
                          p.wrong ? " wrong" : "", p.selected ? " picked" : "", p.left * 100, p.width * 100) +
        plain_rml(p.label) + "</div>";
  }
}

void MediaTool::Impl::show_closer(const View& v) {
  can_map = v.can_map;
  can_compare = v.can_compare;
  map_about = v.map.about;
  map_round = v.map.round;
  disk_key = picture_key(disk_key, disk_front, v.map.sides[0]);
  disk_back_key = picture_key(disk_back_key, disk_back, v.map.sides[1]);
  map_legend = v.map.legend;
  map_selected = v.map.selected;
  map_has_bytes = v.map.has_bytes;
  map_facts.assign(v.map.facts.begin(), v.map.facts.end());
  tracks.clear();
  tracks_back.clear();
  map_sides = false;
  for (std::size_t i = 0; i < v.map.tracks.size(); ++i) {
    const auto& t = v.map.tracks[i];
    const bool picked_track = static_cast<int>(i) == v.map.track;
    auto& to = t.side == 0 ? tracks : tracks_back;
    map_sides = map_sides || t.side != 0;
    const bool half = t.number != static_cast<int>(t.number);
    to.push_back({static_cast<int>(i), Rml::CreateString(half ? "%.1f" : "%.0f", t.number),
                  sectors_rml(t, picked_track ? v.map.sector : -1), picked_track});
  }
  bytes_title = v.bytes.title;
  bytes_where = v.bytes.where;
  bytes_problem = v.bytes.problem;
  byte_facts.assign(v.bytes.facts.begin(), v.bytes.facts.end());
  byte_rows.clear();
  for (const auto& r : v.bytes.rows) {
    ByteRowView row;
    row.at = static_cast<int>(byte_rows.size());
    row.place = Rml::CreateString("%08llX", static_cast<unsigned long long>(r.at));
    byte_row(row, r);
    byte_rows.push_back(std::move(row));
  }
  byte_place = static_cast<float>(v.bytes.place * 100);
  waiting = v.bytes.waiting;
  looked_for = v.bytes.looked_for;
  choices(found, v.bytes.found);
  compare_first = v.compare.first;
  compare_second = v.compare.second;
  compare_about = v.compare.about;
  compare_inside = v.compare.inside;
  compare_more = v.compare.more;
  compared.clear();
  for (const auto& c : v.compare.lines) {
    compared.push_back({static_cast<int>(compared.size()), c.name, c.about, c.first, c.second, c.result, c.opens});
  }
}

// As many rows of bytes as there is room for.
void MediaTool::Impl::count_rows() {
  auto* area = document->GetElementById("bytes-area");
  auto* row = document->QuerySelector(".mt-byte-row");
  if (page != "bytes" || area == nullptr || row == nullptr || row->GetOffsetHeight() <= 0) {
    return;
  }
  const auto rows = static_cast<int>(area->GetClientHeight() / row->GetOffsetHeight());
  if (rows > 0 && rows != rows_said) {
    rows_said = rows;
    desk.act("byte_rows", rows);
  }
}

MediaTool::MediaTool(Rml::Context* context, const std::filesystem::path& ui_dir, host::MediaDesk& desk, Place place)
    : impl_(std::make_unique<Impl>(desk)) {
  auto& s = *impl_;
  s.context = context;
  s.alone = place == Place::Alone;
  static Rml::ElementInstancerGeneric<PictureElement> pictures;
  Rml::Factory::RegisterElementInstancer("mediapicture", &pictures);
  auto ctor = context->CreateDataModel("mediatool");
  if (!ctor) {
    throw std::runtime_error("could not create the media tool's data model");
  }
  s.register_types(ctor);
  s.bind(ctor);
  const auto number = [](const Rml::VariantList& args, std::size_t n, int otherwise) {
    return args.size() > n ? args[n].Get<int>() : otherwise;
  };
  // act(action, which, pane)
  if (s.alone) {
    s.about = std::make_unique<AboutWindow>(context, ui_dir, "Vitrine Media");
  }
  ctor.BindEventCallback("about", [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) { open_about(); });
  ctor.BindEventCallback("act", [&s, number](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList& args) {
    if (args.empty()) {
      return;
    }
    const auto kind = event.GetId();
    if (kind == Rml::EventId::Mousedown || kind == Rml::EventId::Dblclick) {
      s.skip_click = kind == Rml::EventId::Dblclick;
    }
    s.desk.set_typed(s.label);
    s.desk.set_partitions(s.partitions);
    s.desk.act(args[0].Get<Rml::String>(), number(args, 1, 0), number(args, 2, -1));
    if (kind != Rml::EventId::Mousedown) { // that has to go on, or nothing could be dragged
      event.StopPropagation();             // a row is in a pane, which has a use for it too
    }
  });
  // a row clicked: with Ctrl one more, with Shift all from the last one
  ctor.BindEventCallback("pick", [&s, number](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList& args) {
    event.StopPropagation();
    if (std::exchange(s.skip_click, false)) {
      return; // it ends a double click, and the row under it is another by now
    }
    const bool more = event.GetParameter<int>("ctrl_key", 0) != 0 || event.GetParameter<int>("meta_key", 0) != 0;
    const bool to = event.GetParameter<int>("shift_key", 0) != 0;
    s.desk.act(more ? "row_add" : to ? "row_to" : "row", number(args, 0, 0), number(args, 1, -1));
  });
  // something dragged comes over a row or a tab, or goes on
  ctor.BindEventCallback("over", [](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList& args) {
    if (!args.empty() && event.GetTargetElement() == event.GetCurrentElement()) { // not of what is in it
      event.GetCurrentElement()->SetClass("drop", args[0].Get<bool>());
    }
  });
  // a place on a track clicked: map_at(track). The sector there, or the nearest before it.
  ctor.BindEventCallback("map_at", [&s, number](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList& args) {
    event.StopPropagation();
    auto* strip = event.GetCurrentElement();
    const auto width = strip->GetClientWidth();
    const auto track = static_cast<std::size_t>(number(args, 0, 0));
    const auto& all = s.desk.view().map.tracks;
    if (width <= 0 || track >= all.size()) {
      return;
    }
    const double at = (event.GetParameter<float>("mouse_x", 0) - strip->GetAbsoluteLeft()) / width;
    int best = -1;
    double nearest = 2;
    for (std::size_t i = 0; i < all[track].sectors.size(); ++i) {
      double before = at - all[track].sectors[i].start;
      before += before < 0 ? 1 : 0; // the track is round
      if (before < nearest) {
        nearest = before;
        best = static_cast<int>(i);
      }
    }
    s.desk.act("map_track", static_cast<int>(track));
    if (best >= 0) {
      s.desk.act("map_sector", best);
    }
  });
  // the round drawing clicked: disk_at(side)
  ctor.BindEventCallback("disk_at", [&s, number](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList& args) {
    event.StopPropagation();
    auto* area = event.GetCurrentElement();
    const auto width = area->GetClientWidth(), height = area->GetClientHeight();
    const auto size = std::min(width, height); // it is in the middle, as large as fits
    if (size <= 0) {
      return;
    }
    const double x = (event.GetParameter<float>("mouse_x", 0) - area->GetAbsoluteLeft() - (width - size) / 2) / size;
    const double y = (event.GetParameter<float>("mouse_y", 0) - area->GetAbsoluteTop() - (height - size) / 2) / size;
    media::DiskMap map;
    map.tracks = s.desk.view().map.tracks;
    for (const auto& t : map.tracks) {
      map.cylinders = std::max(map.cylinders, t.cylinder + 1);
    }
    const auto place = media::disk_place(map, number(args, 0, 0), x, y);
    if (place.track >= 0) {
      s.desk.act("map_track", place.track);
    }
    if (place.sector >= 0) {
      s.desk.act("map_sector", place.sector);
    }
  });
  // a byte clicked: byte_at(row, whether in the text). With Shift all from the last one.
  ctor.BindEventCallback(
      "byte_at", [&s, number](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList& args) {
        const auto row = static_cast<std::size_t>(number(args, 0, 0));
        const auto& rows = s.desk.view().bytes.rows;
        auto* cell = event.GetCurrentElement();
        const auto width = cell->GetClientWidth();
        if (width <= 0 || row >= rows.size()) {
          return;
        }
        const bool text = number(args, 1, 0) != 0;
        const double part = (event.GetParameter<float>("mouse_x", 0) - cell->GetAbsoluteLeft()) / width;
        constexpr double kHexWide = 3 * 16 + 1; // characters, with the gap in the middle
        double letter = part * (text ? 16 : kHexWide);
        letter = text ? letter : (letter >= 24.5 ? letter - 1 : letter) / 3;
        const int column = std::clamp(static_cast<int>(letter), 0, std::max(0, rows[row].count - 1));
        const bool to = event.GetParameter<int>("shift_key", 0) != 0;
        s.desk.act(to ? "byte_to" : "byte", static_cast<int>(row * host::BytePage::kWide) + column);
      });
  ctor.BindEventCallback("wave_at", [&s](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList&) {
    auto* wave = event.GetCurrentElement();
    if (wave->GetClientWidth() > 0) {
      const auto part = (event.GetParameter<float>("mouse_x", 0) - wave->GetAbsoluteLeft()) / wave->GetClientWidth();
      s.desk.act("wave_at", static_cast<int>(part * 1000));
    }
  });
  ctor.BindEventCallback("wave_wheel", [&s](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList&) {
    s.desk.act(event.GetParameter<float>("wheel_delta_y", 0) < 0 ? "wave_in" : "wave_out");
    event.StopPropagation();
  });
  ctor.BindEventCallback("byte_wheel", [&s](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList&) {
    const auto by = event.GetParameter<float>("wheel_delta_y", 0);
    const int rows = std::max(1, static_cast<int>(std::abs(by) * 3));
    s.desk.act(by < 0 ? "byte_up" : "byte_down", rows);
    event.StopPropagation();
  });
  ctor.BindEventCallback("byte_place", [&s](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList&) {
    auto* bar = event.GetCurrentElement();
    if (bar->GetClientHeight() > 0) {
      const auto part = (event.GetParameter<float>("mouse_y", 0) - bar->GetAbsoluteTop()) / bar->GetClientHeight();
      s.desk.act("byte_place", static_cast<int>(part * 1000));
    }
  });
  ctor.BindEventCallback("close", [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) {
    if (!impl_->alone) {
      close();
    }
  });
  s.model = ctor.GetModelHandle();
  const auto path = (ui_dir / "mediatool.rml").string();
  s.document = context->LoadDocument(path);
  if (s.document == nullptr) {
    throw std::runtime_error("could not load UI document " + path);
  }
  s.document->SetClass("alone", s.alone);
}

MediaTool::~MediaTool() = default;

void MediaTool::Impl::show_jobs(const View& v) {
  can_check = v.can_check;
  can_format = v.can_format;
  can_repair = v.report.can_repair;
  report_copies = v.report.copies;
  work_converts = v.work_converts;
  work_loss = v.work_loss;
  divisible = v.divisible;
  report_title = v.report.title;
  report_about = v.report.about;
  report_more = v.report.more;
  report.clear();
  for (const auto& line : v.report.lines) {
    report.push_back({static_cast<int>(report.size()), line.name, line.about, "", "", line.result, false});
  }
  choices(works, v.works);
  choices(sizes, v.sizes);
}

void MediaTool::Impl::show(const View& v) {
  using Page = host::MediaDesk::Page;
  page = v.page == Page::Files     ? "files"
         : v.page == Page::Convert ? "convert"
         : v.page == Page::Create  ? "create"
         : v.page == Page::Map     ? "map"
         : v.page == Page::Bytes   ? "bytes"
         : v.page == Page::Compare ? "compare"
         : v.page == Page::Wave    ? "wave"
         : v.page == Page::Show    ? "show"
         : v.page == Page::Report  ? "report"
         : v.page == Page::Folder  ? "folder"
                                   : "settings";
  show_closer(v);
  show_wave(v);
  show_file(v);
  show_jobs(v);
  selected = v.selected;
  selected_about = v.selected_about;
  note = v.note;
  converted = v.converted;
  labelled = v.labelled;
  can_convert = v.can_convert;
  busy = v.busy;
  changed = v.changed;
  undo = v.undo;
  redo = v.redo;
  naming = v.naming;
  copy_title = v.copy_title;
  can_copy = v.can_copy;
  question = v.question;
  split = v.panes.size() > 1;
  if (v.typed) {
    label = *v.typed;
  }
  if (v.parts) {
    partitions = *v.parts;
  }
  tabs.clear();
  for (const auto& t : v.tabs) {
    tabs.push_back({static_cast<int>(tabs.size()), t.label, t.path, t.selected, t.other, t.changed});
  }
  panes.clear();
  for (const auto& p : v.panes) {
    PaneView out;
    out.index = static_cast<int>(panes.size());
    out.active = p.active;
    out.empty = p.empty;
    out.can_change = p.can_change;
    out.tape = p.tape;
    out.blocks = p.blocks;
    out.title = p.title;
    out.what = p.what;
    out.facts = p.facts;
    out.problem = p.problem;
    out.folder = p.folder;
    out.status = p.status;
    out.more = p.more;
    choices(out.volumes, p.volumes);
    for (const auto& r : p.rows) {
      out.rows.push_back({static_cast<int>(out.rows.size()), r.name, r.size, r.about, r.date, r.folder, r.selected,
                          r.cursor, r.wrong});
    }
    if (p.active) {
      can_change = p.can_change;
      tape = p.tape;
      blocks = p.blocks;
      folders = p.folders;
      any_rows = !p.rows.empty();
      picked = p.picked;
    }
    panes.push_back(std::move(out));
  }
  choices(recent, v.recent);
  choices(formats, v.formats);
  choices(blanks, v.blanks);
  choices(settings, v.settings);
  has_settings = v.has_settings;
  run = v.run;
  pass = v.pass;
  answers.clear();
  for (const auto& a : v.answers) {
    answers.push_back({static_cast<int>(answers.size()), a, "", answers.empty()});
  }
  copy.clear();
  for (const auto& c : v.copy) {
    copy.push_back({c.name, c.becomes, c.lost, c.refused});
  }
  preview.assign(v.preview.begin(), v.preview.end());
  losses.assign(v.losses.begin(), v.losses.end());
  model.DirtyAllVariables();
}

void MediaTool::open() {
  auto& s = *impl_;
  if (!s.document->IsVisible()) {
    s.document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
  }
  s.document->PullToFront();
  s.desk.show_again();
}

void MediaTool::close() {
  if (impl_->document->IsVisible()) {
    impl_->document->Hide();
    impl_->desk.act("stop_sound");
  }
}

void MediaTool::open_about(const std::string& page) {
  if (impl_->about != nullptr) {
    impl_->about->open(page);
  }
}

void MediaTool::raise() { impl_->document->PullToFront(); }

bool MediaTool::is_open() const { return impl_->document->IsVisible(); }

void MediaTool::update() {
  auto& s = *impl_;
  if (s.desk.update() && is_open()) {
    const bool asked = !s.naming.empty();
    s.show(s.desk.view());
    if (!s.naming.empty() && !asked) {
      s.follow = 2; // the name's field takes the keyboard once it shows
    }
  }
  if (is_open()) {
    s.count_rows();
  }
  if (s.follow > 0 && --s.follow == 0) {
    if (!s.naming.empty()) {
      if (auto* field = s.document->GetElementById("name-field")) {
        field->Focus();
      }
    } else if (auto* row = s.document->QuerySelector(s.page == "map"      ? ".mt-track.selected"
                                                     : s.page == "create" ? ".mt-blanks .mt-row.selected"
                                                                          : ".mt-pane.active .mt-row.cursor")) {
      row->ScrollIntoView(Rml::ScrollIntoViewOptions(Rml::ScrollAlignment::Nearest));
    }
  }
}

bool MediaTool::key(const SDL_KeyboardEvent& key) {
  auto& s = *impl_;
  if (s.about != nullptr && s.about->is_open()) { // it covers the desk, whose keys wait
    if (key.key == SDLK_ESCAPE) {
      s.about->close();
    }
    return true;
  }
  const auto name = key_name(key);
  const auto* focus = s.context->GetFocusElement();
  const bool typing = focus != nullptr && focus->GetTagName() == "input" && focus->IsVisible(true);
  if (typing && name != "Return" && name != "Escape") {
    return false;
  }
  s.desk.set_typed(s.label);
  s.desk.set_partitions(s.partitions);
  const bool known = s.desk.key(name);
  if (known) {
    s.follow = 2;
  }
  return known;
}

} // namespace vitrine::frontend
