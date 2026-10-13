// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/media_screen.h"

#include <RmlUi/Core.h>

#include <stdexcept>

namespace vitrine::frontend {

namespace {

struct BlockView {
  Rml::String text;
  bool current = false;
};

struct SlotView {
  int index = 0;
  Rml::String label;
  Rml::String inserted;
  Rml::String formats;
  bool filled = false;
};

} // namespace

struct MediaScreen::Impl {
  Rml::ElementDocument* document = nullptr;
  Rml::DataModelHandle model;
  Callbacks callbacks;
  Rml::Vector<SlotView> slots;
  bool tape_present = false;
  bool tape_playing = false;
  Rml::String tape_status;
  Rml::Vector<BlockView> blocks;
};

MediaScreen::MediaScreen(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks)
    : impl_(std::make_unique<Impl>()) {
  auto& s = *impl_;
  s.callbacks = std::move(callbacks);
  Rml::DataModelConstructor ctor = context->CreateDataModel("media");
  if (!ctor) {
    throw std::runtime_error("could not create the media data model");
  }
  if (auto slot = ctor.RegisterStruct<SlotView>()) {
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
  ctor.Bind("tape_status", &s.tape_status);
  using Args = const Rml::VariantList&;
  ctor.BindEventCallback("insert", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (!args.empty()) {
      s.callbacks.insert(args[0].Get<int>());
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
  s.tape_status = tape.status;
  s.blocks.clear();
  for (std::size_t i = 0; i < tape.blocks.size(); ++i) {
    s.blocks.push_back({std::to_string(i + 1) + ".  " + tape.blocks[i], static_cast<int>(i) == tape.current});
  }
  s.slots.clear();
  int i = 0;
  for (auto& slot : slots) {
    const bool filled = !slot.inserted.empty();
    s.slots.push_back({i++, slot.label, filled ? slot.inserted : Rml::String("Empty"), slot.formats, filled});
  }
  s.model.DirtyAllVariables();
  if (!s.document->IsVisible()) {
    s.document->Show(Rml::ModalFlag::Modal);
  }
}

void MediaScreen::close() { impl_->document->Hide(); }

bool MediaScreen::is_open() const { return impl_->document->IsVisible(); }

} // namespace vitrine::frontend
