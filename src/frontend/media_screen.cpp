// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/media_screen.h"

#include <RmlUi/Core.h>

#include <map>
#include <stdexcept>
#include <utility>

namespace vitrine::frontend {

namespace {

struct BlockView {
  Rml::String text;
  bool current = false;
};

struct EntryView {
  int slot = 0;
  int index = 0;
  Rml::String name;
  bool current = false;
};

struct RecentView {
  int slot = 0;
  int index = 0;
  Rml::String name;    // the file's name
  Rml::String folder;  // the folder it is in
};

struct SumView {
  Rml::String name;
  Rml::String value;
  bool file = false;
};

struct SlotView {
  int index = 0;
  Rml::String label;
  Rml::String inserted;
  Rml::String formats;
  bool filled = false;
  Rml::Vector<EntryView> queue;
  bool has_queue = false;  // the queue is listed: more than one medium, or one ejected
  bool queues = true;
  Rml::Vector<RecentView> recent;
  bool has_recent = false;
  bool show_recent = false;  // the list is open (the Recent button)
  bool card = false;
  bool protectable = false;  // the inserted medium has a write-protect tab
  bool write_protected = false;
  bool runnable = false;
  Rml::Vector<SumView> sums;
  Rml::String sums_note;
};

Rml::String utf8(const std::filesystem::path& p) {
  const auto s = p.u8string();
  return {s.begin(), s.end()};
}

// A recent entry's name: the file's; for a set, what its names share ("Hits 5 (Disk") cut back to a
// clean end, with how many files - or the first name and how many more if they share little.
Rml::String recent_name(const std::vector<std::filesystem::path>& entry) {
  const auto first = utf8(entry.front().filename());
  if (entry.size() == 1) {
    return first;
  }
  auto common = first;
  for (const auto& p : entry) {
    const auto name = utf8(p.filename());
    std::size_t n = 0;
    while (n < common.size() && n < name.size() && common[n] == name[n]) {
      ++n;
    }
    common.resize(n);
  }
  while (!common.empty() && Rml::String(" ([-_.,").find(common.back()) != Rml::String::npos) {
    common.pop_back();
  }
  const auto count = std::to_string(entry.size());
  return common.size() >= 4 ? common + "  ·  " + count + " files"
                            : first + "  +" + std::to_string(entry.size() - 1) + " more";
}

} // namespace

struct MediaScreen::Impl {
  Rml::ElementDocument* document = nullptr;
  Rml::DataModelHandle model;
  Callbacks callbacks;
  Rml::Vector<SlotView> slots;
  bool tape_present = false;
  bool tape_playing = false;
  bool tape_recording = false;
  bool tape_can_record = false;
  bool tape_loaded = false;
  Rml::String tape_status;
  Rml::Vector<BlockView> blocks;
  int recent_open = -1;  // the slot whose Recent dropdown is open, if any
};

MediaScreen::MediaScreen(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks)
    : impl_(std::make_unique<Impl>()) {
  auto& s = *impl_;
  s.callbacks = std::move(callbacks);
  Rml::DataModelConstructor ctor = context->CreateDataModel("media");
  if (!ctor) {
    throw std::runtime_error("could not create the media data model");
  }
  if (auto entry = ctor.RegisterStruct<EntryView>()) {
    entry.RegisterMember("slot", &EntryView::slot);
    entry.RegisterMember("index", &EntryView::index);
    entry.RegisterMember("name", &EntryView::name);
    entry.RegisterMember("current", &EntryView::current);
  }
  ctor.RegisterArray<Rml::Vector<EntryView>>();
  if (auto recent = ctor.RegisterStruct<RecentView>()) {
    recent.RegisterMember("slot", &RecentView::slot);
    recent.RegisterMember("index", &RecentView::index);
    recent.RegisterMember("name", &RecentView::name);
    recent.RegisterMember("folder", &RecentView::folder);
  }
  ctor.RegisterArray<Rml::Vector<RecentView>>();
  if (auto sum = ctor.RegisterStruct<SumView>()) {
    sum.RegisterMember("name", &SumView::name);
    sum.RegisterMember("value", &SumView::value);
    sum.RegisterMember("file", &SumView::file);
  }
  ctor.RegisterArray<Rml::Vector<SumView>>();
  if (auto slot = ctor.RegisterStruct<SlotView>()) {
    slot.RegisterMember("recent", &SlotView::recent);
    slot.RegisterMember("sums", &SlotView::sums);
    slot.RegisterMember("sums_note", &SlotView::sums_note);
    slot.RegisterMember("has_recent", &SlotView::has_recent);
    slot.RegisterMember("show_recent", &SlotView::show_recent);
    slot.RegisterMember("card", &SlotView::card);
    slot.RegisterMember("protectable", &SlotView::protectable);
    slot.RegisterMember("write_protected", &SlotView::write_protected);
    slot.RegisterMember("runnable", &SlotView::runnable);
    slot.RegisterMember("queue", &SlotView::queue);
    slot.RegisterMember("has_queue", &SlotView::has_queue);
    slot.RegisterMember("queues", &SlotView::queues);
    slot.RegisterMember("index", &SlotView::index);
    slot.RegisterMember("label", &SlotView::label);
    slot.RegisterMember("inserted", &SlotView::inserted);
    slot.RegisterMember("formats", &SlotView::formats);
    slot.RegisterMember("filled", &SlotView::filled);
  }
  ctor.RegisterArray<Rml::Vector<SlotView>>();
  ctor.Bind("slots", &s.slots);
  if (auto block = ctor.RegisterStruct<BlockView>()) {
    block.RegisterMember("text", &BlockView::text);
    block.RegisterMember("current", &BlockView::current);
  }
  ctor.RegisterArray<Rml::Vector<BlockView>>();
  ctor.Bind("blocks", &s.blocks);
  ctor.Bind("tape_present", &s.tape_present);
  ctor.Bind("tape_playing", &s.tape_playing);
  ctor.Bind("tape_recording", &s.tape_recording);
  ctor.Bind("tape_can_record", &s.tape_can_record);
  ctor.Bind("tape_loaded", &s.tape_loaded);
  ctor.Bind("tape_status", &s.tape_status);
  using Args = const Rml::VariantList&;
  ctor.BindEventCallback("insert", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (!args.empty()) {
      s.callbacks.insert(args[0].Get<int>());
    }
  });
  ctor.BindEventCallback("add", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (!args.empty()) {
      s.callbacks.add(args[0].Get<int>());
    }
  });
  ctor.BindEventCallback("select", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (args.size() >= 2) {
      s.callbacks.select(args[0].Get<int>(), args[1].Get<int>());
    }
  });
  ctor.BindEventCallback("remove", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (args.size() >= 2) {
      s.callbacks.remove(args[0].Get<int>(), args[1].Get<int>());
    }
  });
  ctor.BindEventCallback("toggle_recent", [&s](Rml::DataModelHandle model, Rml::Event&, Args args) {
    if (args.empty()) {
      return;
    }
    const int slot = args[0].Get<int>();
    if (slot < 0 || static_cast<std::size_t>(slot) >= s.slots.size()) {
      return;
    }
    // one dropdown at a time: the button opens its own, or closes it
    s.recent_open = s.recent_open == slot ? -1 : slot;
    for (auto& view : s.slots) {
      view.show_recent = view.has_recent && view.index == s.recent_open;
    }
    model.DirtyVariable("slots");
  });
  ctor.BindEventCallback("recent", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (args.size() >= 2) {
      s.recent_open = -1;  // chosen: the dropdown closes
      s.callbacks.recent(args[0].Get<int>(), args[1].Get<int>());
    }
  });
  ctor.BindEventCallback("forget", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (args.size() >= 2) {
      s.callbacks.forget(args[0].Get<int>(), args[1].Get<int>());
    }
  });
  ctor.BindEventCallback("run", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (!args.empty() && s.callbacks.run) {
      s.callbacks.run(args[0].Get<int>());
    }
  });
  ctor.BindEventCallback("checksums", [&s](Rml::DataModelHandle model, Rml::Event&, Args args) {
    const int slot = args.empty() ? -1 : args[0].Get<int>();
    if (slot < 0 || static_cast<std::size_t>(slot) >= s.slots.size()) {
      return;
    }
    auto& view = s.slots[static_cast<std::size_t>(slot)];
    if (!view.sums.empty()) { // shown: the button hides them
      view.sums.clear();
      view.sums_note.clear();
      model.DirtyVariable("slots");
    } else {
      s.callbacks.checksums(slot);
    }
  });
  ctor.BindEventCallback("copy_sum", [&s](Rml::DataModelHandle model, Rml::Event&, Args args) {
    if (args.size() < 2 || args[1].Get<Rml::String>().empty()) {
      return;
    }
    Rml::GetSystemInterface()->SetClipboardText(args[1].Get<Rml::String>());
    if (const auto slot = args[0].Get<std::size_t>(); slot < s.slots.size()) {
      s.slots[slot].sums_note = "Copied.";
      model.DirtyVariable("slots");
    }
  });
  ctor.BindEventCallback("new_card", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (!args.empty() && s.callbacks.new_card) {
      s.callbacks.new_card(args[0].Get<int>());
    }
  });
  ctor.BindEventCallback("copy_card", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (!args.empty() && s.callbacks.copy_card) {
      s.callbacks.copy_card(args[0].Get<int>());
    }
  });
  ctor.BindEventCallback("protect", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (!args.empty() && s.callbacks.protect) {
      s.callbacks.protect(args[0].Get<int>());
    }
  });
  ctor.BindEventCallback("eject", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (!args.empty()) {
      s.callbacks.eject(args[0].Get<int>());
    }
  });
  ctor.BindEventCallback("back", [&s](Rml::DataModelHandle, Rml::Event&, Args) { s.callbacks.close(); });
  ctor.BindEventCallback("tape", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (!args.empty()) {
      s.callbacks.tape(args[0].Get<Rml::String>());
    }
  });
  s.model = ctor.GetModelHandle();

  const auto path = (ui_dir / "media.rml").string();
  s.document = context->LoadDocument(path);
  if (s.document == nullptr) {
    throw std::runtime_error("could not load UI document " + path);
  }
}

MediaScreen::~MediaScreen() = default;

void MediaScreen::open(std::vector<Slot> slots, Tape tape) {
  auto& s = *impl_;
  s.tape_present = tape.present;
  s.tape_playing = tape.playing;
  s.tape_recording = tape.recording;
  s.tape_can_record = tape.can_record;
  s.tape_loaded = tape.loaded;
  s.tape_status = tape.status;
  s.blocks.clear();
  for (std::size_t i = 0; i < tape.blocks.size(); ++i) {
    s.blocks.push_back({std::to_string(i + 1) + ".  " + tape.blocks[i], static_cast<int>(i) == tape.current});
  }
  if (!s.document->IsVisible()) {
    s.recent_open = -1;  // the screen opens with every dropdown closed
  }
  const auto before = std::exchange(s.slots, {});
  int i = 0;
  for (auto& slot : slots) {
    const bool filled = !slot.inserted.empty();
    // The queue is listed when it holds more than the medium shown: an ejected medium stays in it (eject
    // selects nothing), and a hidden one would turn up again beside the next one inserted.
    const bool list = slot.queue.size() > 1 || (!filled && !slot.queue.empty());
    const Rml::String without = slot.card ? "The machine's own" : slot.queue.empty() ? "Empty" : "Ejected";
    SlotView view{i,     slot.label, filled ? slot.inserted : without, slot.formats, filled, {}, list, slot.queues, {},
                  false, false};
    for (std::size_t e = 0; e < slot.queue.size(); ++e) {
      view.queue.push_back({i, static_cast<int>(e), std::to_string(e + 1) + ".  " + slot.queue[e],
                            static_cast<int>(e) == slot.current});
    }
    for (std::size_t e = 0; e < slot.recent.size(); ++e) {
      const auto& entry = slot.recent[e];
      view.recent.push_back({i, static_cast<int>(e), recent_name(entry), utf8(entry.front().parent_path().filename())});
    }
    view.has_recent = !view.recent.empty();
    view.show_recent = view.has_recent && i == s.recent_open;
    view.card = slot.card;
    view.protectable = slot.write_protected.has_value();
    view.write_protected = slot.write_protected.value_or(false);
    view.runnable = filled && slot.runnable;
    if (const auto n = static_cast<std::size_t>(i);
        n < before.size() && filled && before[n].inserted == view.inserted) {
      view.sums = before[n].sums;
      view.sums_note = before[n].sums_note;
    }
    s.slots.push_back(std::move(view));
    ++i;
  }
  s.model.DirtyAllVariables();
  if (!s.document->IsVisible()) {
    s.document->Show(Rml::ModalFlag::None);  // not modal: the menu bar stays clickable
  }
}

void MediaScreen::close() { impl_->document->Hide(); }

void MediaScreen::show_sums(int slot, std::vector<std::pair<std::string, std::string>> lines, std::string note) {
  auto& s = *impl_;
  if (slot < 0 || static_cast<std::size_t>(slot) >= s.slots.size()) {
    return;
  }
  auto& view = s.slots[static_cast<std::size_t>(slot)];
  view.sums.clear();
  for (auto& [name, value] : lines) {
    const bool file = value.empty();
    view.sums.push_back(file ? SumView{"", std::move(name), true} : SumView{std::move(name), std::move(value), false});
  }
  view.sums_note = std::move(note);
  s.model.DirtyVariable("slots");
}

void MediaScreen::open_recent(int slot) {
  auto& s = *impl_;
  s.recent_open = slot;
  for (auto& view : s.slots) {
    view.show_recent = view.has_recent && view.index == s.recent_open;
  }
  s.model.DirtyVariable("slots");
}

bool MediaScreen::is_open() const { return impl_->document->IsVisible(); }

Rml::ElementDocument* MediaScreen::document() const { return impl_->document; }

} // namespace vitrine::frontend
