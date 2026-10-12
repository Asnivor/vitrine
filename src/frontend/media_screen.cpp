// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/media_screen.h"

#include <RmlUi/Core.h>

#include <stdexcept>

namespace vitrine::frontend {

namespace {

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
  s.model = ctor.GetModelHandle();

  const auto path = (ui_dir / "media.rml").string();
  s.document = context->LoadDocument(path);
  if (s.document == nullptr) {
    throw std::runtime_error("could not load UI document " + path);
  }
}

MediaScreen::~MediaScreen() = default;

void MediaScreen::open(std::vector<Slot> slots) {
  auto& s = *impl_;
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
