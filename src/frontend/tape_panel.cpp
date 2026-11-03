// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/tape_panel.h"

#include <RmlUi/Core.h>

#include <cmath>
#include <stdexcept>

namespace vitrine::frontend {

namespace {

struct FieldView {
  Rml::String name;
  Rml::String value;
};

struct BlockView {
  int index = 0;
  Rml::String title;
  Rml::String meta;  // "Standard speed data · 1.2 s"
  bool current = false;
  bool screen = false;
  bool bad = false;  // a checksum that fails
  Rml::Vector<FieldView> fields;
};

struct ProgramView {
  int first = 0;
  Rml::String name;
  Rml::String start;  // "1:05"
  bool current = false;
  Rml::Vector<BlockView> blocks;
};

Rml::String clock(double seconds) {
  const int s = static_cast<int>(std::max(seconds, 0.0));
  return Rml::CreateString("%d:%02d", s / 60, s % 60);
}

Rml::String seconds_text(double seconds) {
  return seconds < 10.0 ? Rml::CreateString("%.1f s", seconds) : clock(seconds);
}

} // namespace

namespace {

struct QueueView {
  int index = 0;
  Rml::String label, title;
  bool in = false;
};

} // namespace

struct TapePanel::Impl {
  Rml::ElementDocument* document = nullptr;
  Rml::DataModelHandle model;
  Callbacks callbacks;

  Rml::String name;
  Rml::String loader;  // empty: none recognised
  Rml::String status;
  Rml::String time;
  Rml::String placement = "right";
  bool playing = false;
  bool recording = false;
  bool can_record = false;
  bool has_tape = false;
  float progress = 0;  // 0..1
  Rml::String progress_width;
  Rml::Vector<ProgramView> programs;
  Rml::Vector<QueueView> queue;
  std::vector<TapePanel::QueueEntry> queue_source;
  bool can_make_disk = true;

  std::vector<emu::TapeDeckStatus::Block> blocks;  // as last set
  int current = -1;
};

TapePanel::TapePanel(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks)
    : impl_(std::make_unique<Impl>()) {
  auto& s = *impl_;
  s.callbacks = std::move(callbacks);
  Rml::DataModelConstructor ctor = context->CreateDataModel("tape");
  if (!ctor) {
    throw std::runtime_error("could not create the tape data model");
  }
  if (auto f = ctor.RegisterStruct<FieldView>()) {
    f.RegisterMember("name", &FieldView::name);
    f.RegisterMember("value", &FieldView::value);
  }
  ctor.RegisterArray<Rml::Vector<FieldView>>();
  if (auto b = ctor.RegisterStruct<BlockView>()) {
    b.RegisterMember("index", &BlockView::index);
    b.RegisterMember("title", &BlockView::title);
    b.RegisterMember("meta", &BlockView::meta);
    b.RegisterMember("current", &BlockView::current);
    b.RegisterMember("screen", &BlockView::screen);
    b.RegisterMember("bad", &BlockView::bad);
    b.RegisterMember("fields", &BlockView::fields);
  }
  ctor.RegisterArray<Rml::Vector<BlockView>>();
  if (auto p = ctor.RegisterStruct<ProgramView>()) {
    p.RegisterMember("first", &ProgramView::first);
    p.RegisterMember("name", &ProgramView::name);
    p.RegisterMember("start", &ProgramView::start);
    p.RegisterMember("current", &ProgramView::current);
    p.RegisterMember("blocks", &ProgramView::blocks);
  }
  ctor.RegisterArray<Rml::Vector<ProgramView>>();
  ctor.Bind("programs", &s.programs);
  if (auto q = ctor.RegisterStruct<QueueView>()) {
    q.RegisterMember("index", &QueueView::index);
    q.RegisterMember("label", &QueueView::label);
    q.RegisterMember("title", &QueueView::title);
    q.RegisterMember("in", &QueueView::in);
  }
  ctor.RegisterArray<Rml::Vector<QueueView>>();
  ctor.Bind("queue", &s.queue);
  ctor.Bind("can_make_disk", &s.can_make_disk);
  ctor.Bind("name", &s.name);
  ctor.Bind("loader", &s.loader);
  ctor.Bind("status", &s.status);
  ctor.Bind("time", &s.time);
  ctor.Bind("placement", &s.placement);
  ctor.Bind("playing", &s.playing);
  ctor.Bind("recording", &s.recording);
  ctor.Bind("can_record", &s.can_record);
  ctor.Bind("has_tape", &s.has_tape);
  ctor.Bind("progress_width", &s.progress_width);
  using Args = const Rml::VariantList&;
  ctor.BindEventCallback("seek", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (!args.empty() && s.callbacks.seek) {
      s.callbacks.seek(args[0].Get<int>());
    }
  });
  ctor.BindEventCallback("transport", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (!args.empty() && s.callbacks.transport) {
      s.callbacks.transport(args[0].Get<Rml::String>());
    }
  });
  ctor.BindEventCallback("make_disk", [&s](Rml::DataModelHandle, Rml::Event&, Args) {
    if (s.callbacks.make_disk) {
      s.callbacks.make_disk();
    }
  });
  ctor.BindEventCallback("reset", [&s](Rml::DataModelHandle, Rml::Event&, Args) {
    if (s.callbacks.reset) {
      s.callbacks.reset();
    }
  });
  ctor.BindEventCallback("insert", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (!args.empty() && s.callbacks.insert) {
      s.callbacks.insert(args[0].Get<int>());
    }
  });
  ctor.BindEventCallback("close", [&s](Rml::DataModelHandle, Rml::Event&, Args) {
    if (s.callbacks.close) {
      s.callbacks.close();
    }
  });
  s.model = ctor.GetModelHandle();
  const auto path = (ui_dir / "tape.rml").string();
  s.document = context->LoadDocument(path);
  if (s.document == nullptr) {
    throw std::runtime_error("could not load UI document " + path);
  }
}

TapePanel::~TapePanel() = default;

void TapePanel::set_tape(const std::string& name, const std::vector<emu::TapeDeckStatus::Block>& blocks,
                         const std::string& loader) {
  auto& s = *impl_;
  const Rml::String shown = loader.rfind("None", 0) == 0 ? Rml::String() : Rml::String(loader);
  const bool same = name == s.name && shown == s.loader && blocks.size() == s.blocks.size() &&
                    std::equal(blocks.begin(), blocks.end(), s.blocks.begin(),
                               [](const auto& a, const auto& b) { return a.title == b.title && a.type == b.type; });
  if (same) {
    return;
  }
  s.name = name;
  s.loader = shown;
  s.blocks = blocks;
  s.has_tape = !blocks.empty();
  s.programs.clear();
  for (std::size_t i = 0; i < blocks.size(); ++i) {
    const auto& b = blocks[i];
    if (s.programs.empty() || b.starts_program) {
      ProgramView p;
      p.first = static_cast<int>(i);
      p.name = b.program_name.empty() ? Rml::String("Start of tape") : Rml::String(b.program_name);
      p.start = clock(b.start_seconds);
      s.programs.push_back(std::move(p));
    }
    BlockView v;
    v.index = static_cast<int>(i);
    v.title = b.title;
    v.meta = b.type + "  ·  " + seconds_text(b.length_seconds);
    if (b.screen) {
      v.meta += "  ·  loading screen";
    }
    v.screen = b.screen;
    v.bad = b.checksum_ok && !*b.checksum_ok;
    if (v.bad) {
      v.meta += "  ·  bad checksum";
    }
    for (const auto& [k, value] : b.fields) {
      v.fields.push_back({k, value});
    }
    s.programs.back().blocks.push_back(std::move(v));
  }
  s.current = -2;  // the next set_position marks the current one
  s.model.DirtyAllVariables();
}

void TapePanel::set_position(int block, bool playing, double seconds, double length_seconds, bool recording,
                             bool can_record) {
  auto& s = *impl_;
  const auto status = !s.has_tape ? Rml::String("No tape in")
                      : recording ? Rml::String("Recording")
                      : playing   ? Rml::String("Playing")
                                  : Rml::String("Stopped");
  if (recording != s.recording || can_record != s.can_record) {
    s.recording = recording;
    s.can_record = can_record;
    s.model.DirtyVariable("recording");
    s.model.DirtyVariable("can_record");
  }
  const auto time = clock(seconds) + " / " + clock(length_seconds);
  const auto width = Rml::CreateString("%.1f%%", length_seconds > 0 ? 100.0 * seconds / length_seconds : 0.0);
  if (status != s.status || time != s.time || playing != s.playing || width != s.progress_width) {
    s.status = status;
    s.time = time;
    s.playing = playing;
    s.progress_width = width;
    s.model.DirtyVariable("status");
    s.model.DirtyVariable("time");
    s.model.DirtyVariable("playing");
    s.model.DirtyVariable("progress_width");
  }
  if (block != s.current) {
    s.current = block;
    for (auto& p : s.programs) {
      p.current = false;
      for (auto& b : p.blocks) {
        b.current = b.index == block;
        p.current = p.current || b.current;
      }
    }
    s.model.DirtyVariable("programs");
  }
}

void TapePanel::show(Placement placement) {
  auto& s = *impl_;
  const Rml::String p = placement == Placement::Left ? "left" : placement == Placement::Right ? "right" : "floating";
  if (p != s.placement) {
    s.placement = p;
    s.model.DirtyVariable("placement");
  }
  if (!s.document->IsVisible()) {
    s.document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);  // the keyboard stays the machine's
  }
}

void TapePanel::hide() { impl_->document->Hide(); }

bool TapePanel::visible() const { return impl_->document->IsVisible(); }

Rml::Element* TapePanel::window() const { return impl_->document->GetElementById("tape-window"); }

void TapePanel::raise() { impl_->document->PullToFront(); }

void TapePanel::set_queue(const std::vector<QueueEntry>& queue) {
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

void TapePanel::set_can_make_disk(bool can) {
  auto& s = *impl_;
  if (s.can_make_disk != can) {
    s.can_make_disk = can;
    s.model.DirtyVariable("can_make_disk");
  }
}

} // namespace vitrine::frontend
