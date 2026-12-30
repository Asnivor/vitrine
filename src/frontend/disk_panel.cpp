// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/disk_panel.h"

#include <RmlUi/Core.h>

#include <stdexcept>

namespace vitrine::frontend {

namespace {

struct CellView {
  int index = 0;  // into the report's tracks
  Rml::String state;  // "usual", "odd", "deleted", "damaged", "weak", "missing", "blank"
  bool head = false;
  bool selected = false;
};

struct RowView {
  Rml::String label;  // "Side 0"
  Rml::Vector<CellView> cells;
};

struct QueueView {
  int index = 0;
  Rml::String label;
  Rml::String title;
  bool in = false;
};

struct FileView {
  Rml::String name;
  Rml::String size;
  Rml::String detail;
  bool hidden = false;
};

struct SectorView {
  Rml::String id;     // "C1"
  Rml::String chrn;   // "0 0 C1 2"
  Rml::String size;   // "512"
  Rml::String flags;  // "deleted, CRC error"
  bool bad = false;
};

Rml::String hex(int v) { return Rml::CreateString("%02X", v); }

// What a track holds, as one word for its cell's colour (the worst thing on it wins).
Rml::String track_state(const emu::DiskInfo::Track& t) {
  if (!t.present) {
    return "missing";
  }
  if (t.sectors.empty()) {
    return "blank";
  }
  bool deleted = false;
  bool damaged = false;
  bool weak = false;
  for (const auto& s : t.sectors) {
    deleted = deleted || s.deleted;
    damaged = damaged || s.id_crc_error || s.data_crc_error || s.no_data;
    weak = weak || s.weak;
  }
  return weak ? "weak" : damaged ? "damaged" : deleted ? "deleted" : t.unusual ? "odd" : "usual";
}

} // namespace

struct DiskPanel::Impl {
  Rml::ElementDocument* document = nullptr;
  Rml::DataModelHandle model;
  Callbacks callbacks;

  bool has_disk = false;
  bool reading = false;
  Rml::String placement = "right";
  Rml::String offset = "0px";
  Rml::String name, summary, protection, filesystem, free_text;
  bool boot = false;
  Rml::Vector<QueueView> queue;
  std::vector<DiskPanel::QueueEntry> queue_source;
  Rml::Vector<QueueView> drives;  // (QueueView's fields fit: index, label, title, in = shown)
  std::vector<std::string> drive_names;
  int drive_shown = -1;
  Rml::Vector<FileView> files;
  Rml::Vector<RowView> rows;
  Rml::String track_title;
  Rml::Vector<SectorView> sectors;
  Rml::String head_text;
  bool motor = false;

  std::optional<emu::DiskInfo::Report> report;
  int selected = -1;
  int head = -1;

  void select(int index) {
    selected = index;
    sectors.clear();
    track_title.clear();
    if (report && index >= 0 && static_cast<std::size_t>(index) < report->tracks.size()) {
      const auto& t = report->tracks[static_cast<std::size_t>(index)];
      track_title = Rml::CreateString("Track %d, side %d: ", t.cylinder, t.side) +
                    (!t.present ? Rml::String("not in the image")
                     : t.sectors.empty() ? Rml::String("unformatted")
                                         : Rml::CreateString("%zu sectors", t.sectors.size()));
      for (const auto& s : t.sectors) {
        Rml::String flags;
        const auto add = [&](const char* f) { flags += (flags.empty() ? "" : ", ") + Rml::String(f); };
        if (s.deleted) add("deleted");
        if (s.id_crc_error) add("ID CRC error");
        if (s.data_crc_error) add("data CRC error");
        if (s.no_data) add("no data");
        if (s.weak) add("weak");
        sectors.push_back({hex(s.r), Rml::CreateString("%d %d %s %d", s.c, s.h, hex(s.r).c_str(), s.n),
                           Rml::CreateString("%d", s.bytes), flags,
                           s.id_crc_error || s.data_crc_error || s.no_data || s.weak});
      }
    }
    for (auto& row : rows) {
      for (auto& c : row.cells) {
        c.selected = c.index == selected;
      }
    }
    model.DirtyVariable("rows");
    model.DirtyVariable("sectors");
    model.DirtyVariable("track_title");
  }
};

DiskPanel::DiskPanel(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks)
    : impl_(std::make_unique<Impl>()) {
  auto& s = *impl_;
  s.callbacks = std::move(callbacks);
  Rml::DataModelConstructor ctor = context->CreateDataModel("disk");
  if (!ctor) {
    throw std::runtime_error("could not create the disk data model");
  }
  if (auto c = ctor.RegisterStruct<CellView>()) {
    c.RegisterMember("index", &CellView::index);
    c.RegisterMember("state", &CellView::state);
    c.RegisterMember("head", &CellView::head);
    c.RegisterMember("selected", &CellView::selected);
  }
  ctor.RegisterArray<Rml::Vector<CellView>>();
  if (auto r = ctor.RegisterStruct<RowView>()) {
    r.RegisterMember("label", &RowView::label);
    r.RegisterMember("cells", &RowView::cells);
  }
  ctor.RegisterArray<Rml::Vector<RowView>>();
  if (auto q = ctor.RegisterStruct<QueueView>()) {
    q.RegisterMember("index", &QueueView::index);
    q.RegisterMember("label", &QueueView::label);
    q.RegisterMember("title", &QueueView::title);
    q.RegisterMember("in", &QueueView::in);
  }
  ctor.RegisterArray<Rml::Vector<QueueView>>();
  if (auto f = ctor.RegisterStruct<FileView>()) {
    f.RegisterMember("name", &FileView::name);
    f.RegisterMember("size", &FileView::size);
    f.RegisterMember("detail", &FileView::detail);
    f.RegisterMember("hidden", &FileView::hidden);
  }
  ctor.RegisterArray<Rml::Vector<FileView>>();
  if (auto sv = ctor.RegisterStruct<SectorView>()) {
    sv.RegisterMember("id", &SectorView::id);
    sv.RegisterMember("chrn", &SectorView::chrn);
    sv.RegisterMember("size", &SectorView::size);
    sv.RegisterMember("flags", &SectorView::flags);
    sv.RegisterMember("bad", &SectorView::bad);
  }
  ctor.RegisterArray<Rml::Vector<SectorView>>();
  ctor.Bind("has_disk", &s.has_disk);
  ctor.Bind("reading", &s.reading);
  ctor.Bind("placement", &s.placement);
  ctor.Bind("offset", &s.offset);
  ctor.Bind("name", &s.name);
  ctor.Bind("summary", &s.summary);
  ctor.Bind("protection", &s.protection);
  ctor.Bind("filesystem", &s.filesystem);
  ctor.Bind("free_text", &s.free_text);
  ctor.Bind("boot", &s.boot);
  ctor.Bind("files", &s.files);
  ctor.Bind("queue", &s.queue);
  ctor.Bind("drives", &s.drives);
  ctor.Bind("rows", &s.rows);
  ctor.Bind("track_title", &s.track_title);
  ctor.Bind("sectors", &s.sectors);
  ctor.Bind("head_text", &s.head_text);
  ctor.Bind("motor", &s.motor);
  using Args = const Rml::VariantList&;
  ctor.BindEventCallback("pick", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (!args.empty()) {
      s.select(args[0].Get<int>());
    }
  });
  ctor.BindEventCallback("insert", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (!args.empty() && s.callbacks.insert) {
      s.callbacks.insert(args[0].Get<int>());
    }
  });
  ctor.BindEventCallback("drive", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (!args.empty() && s.callbacks.show_drive) {
      s.callbacks.show_drive(args[0].Get<int>());
    }
  });
  ctor.BindEventCallback("reset", [&s](Rml::DataModelHandle, Rml::Event&, Args) {
    if (s.callbacks.reset) {
      s.callbacks.reset();
    }
  });
  ctor.BindEventCallback("close", [&s](Rml::DataModelHandle, Rml::Event&, Args) {
    if (s.callbacks.close) {
      s.callbacks.close();
    }
  });
  s.model = ctor.GetModelHandle();
  const auto path = (ui_dir / "disk.rml").string();
  s.document = context->LoadDocument(path);
  if (s.document == nullptr) {
    throw std::runtime_error("could not load UI document " + path);
  }
}

DiskPanel::~DiskPanel() = default;

void DiskPanel::set_disk(const std::optional<emu::DiskInfo::Report>& report, bool reading) {
  auto& s = *impl_;
  if (reading != s.reading) {
    s.reading = reading;
    s.model.DirtyVariable("reading");
  }
  const bool same = report.has_value() == s.report.has_value() &&
                    (!report || (report->name == s.report->name && report->tracks.size() == s.report->tracks.size() &&
                                 report->protection == s.report->protection && report->layout == s.report->layout &&
                                 report->files.size() == s.report->files.size()));
  if (same) {
    return;
  }
  s.report = report;
  s.has_disk = report.has_value();
  s.files.clear();
  s.rows.clear();
  s.head = -1;
  if (report) {
    s.name = report->name;
    s.summary = report->layout; // a hard disk's or a CD's size
    if (report->cylinders > 0) {
      s.summary =
          Rml::CreateString("%d cylinders, %d side%s", report->cylinders, report->sides, report->sides == 1 ? "" : "s");
      if (!report->layout.empty()) {
        s.summary += "  ·  " + report->layout;
      }
    }
    s.protection = report->protection;
    s.filesystem = report->filesystem.empty() ? Rml::String("No catalogue recognised") : Rml::String(report->filesystem);
    if (!report->label.empty()) {
      s.filesystem += "  ·  " + report->label;
    }
    s.boot = report->boot_sector;
    s.free_text =
        report->free_bytes < 0 ? Rml::String() : Rml::String(std::to_string(report->free_bytes / 1024) + "K free");
    for (const auto& f : report->files) {
      s.files.push_back({f.name, Rml::String(std::to_string(f.size)), f.detail, f.hidden});
    }
    for (int side = 0; !report->tracks.empty() && side < std::max(report->sides, 1); ++side) {
      RowView row;
      row.label = Rml::CreateString("Side %d", side);
      for (std::size_t i = 0; i < report->tracks.size(); ++i) {
        const auto& t = report->tracks[i];
        if (t.side == side) {
          row.cells.push_back({static_cast<int>(i), track_state(t), false, false});
        }
      }
      s.rows.push_back(std::move(row));
    }
  }
  s.model.DirtyAllVariables();
  s.select(-1);
}

void DiskPanel::set_live(const std::optional<emu::DiskInfo::Live>& now) {
  auto& s = *impl_;
  const auto live = now.value_or(emu::DiskInfo::Live{-1, false});
  Rml::String text;
  if (live.cylinder >= 0) {
    text = Rml::CreateString("Head on track %d", live.cylinder) + (live.motor ? "  ·  motor on" : "");
  } else if (now) {
    text = live.motor ? "Motor on" : "Motor off";
  }
  if (text != s.head_text || live.motor != s.motor) {
    s.head_text = text;
    s.motor = live.motor;
    s.model.DirtyVariable("head_text");
    s.model.DirtyVariable("motor");
  }
  if (live.cylinder != s.head) {
    s.head = live.cylinder;
    for (auto& row : s.rows) {
      for (auto& c : row.cells) {
        c.head = s.report && c.index >= 0 && static_cast<std::size_t>(c.index) < s.report->tracks.size() &&
                 s.report->tracks[static_cast<std::size_t>(c.index)].cylinder == live.cylinder;
      }
    }
    s.model.DirtyVariable("rows");
  }
}

void DiskPanel::set_queue(const std::vector<QueueEntry>& queue) {
  auto& s = *impl_;
  const bool same = queue.size() == s.queue_source.size() &&
                    std::equal(queue.begin(), queue.end(), s.queue_source.begin(), [](const auto& a, const auto& b) {
                      return a.label == b.label && a.title == b.title && a.in == b.in;
                    });
  if (same) {
    return;
  }
  s.queue_source = queue;
  s.queue.clear();
  for (std::size_t i = 0; i < queue.size(); ++i) {
    s.queue.push_back({static_cast<int>(i), queue[i].label, queue[i].title, queue[i].in});
  }
  s.model.DirtyVariable("queue");
}

void DiskPanel::set_drives(const std::vector<std::string>& names, int shown) {
  auto& s = *impl_;
  if (names == s.drive_names && shown == s.drive_shown) {
    return;
  }
  s.drive_names = names;
  s.drive_shown = shown;
  s.drives.clear();
  for (std::size_t i = 0; i < names.size(); ++i) {
    s.drives.push_back({static_cast<int>(i), names[i], names[i], static_cast<int>(i) == shown});
  }
  s.model.DirtyVariable("drives");
}

void DiskPanel::show(Placement placement, float offset_px) {
  auto& s = *impl_;
  if (const auto o = Rml::CreateString("%.1fpx", offset_px); o != s.offset) {
    s.offset = o;
    s.model.DirtyVariable("offset");
  }
  const Rml::String p = placement == Placement::Left ? "left" : placement == Placement::Right ? "right" : "floating";
  if (p != s.placement) {
    s.placement = p;
    s.model.DirtyVariable("placement");
  }
  if (!s.document->IsVisible()) {
    s.document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
  }
}

void DiskPanel::hide() { impl_->document->Hide(); }

bool DiskPanel::visible() const { return impl_->document->IsVisible(); }

Rml::Element* DiskPanel::window() const { return impl_->document->GetElementById("disk-window"); }

void DiskPanel::raise() { impl_->document->PullToFront(); }

} // namespace vitrine::frontend
