// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/states_screen.h"

#include <RmlUi/Core.h>

#include <stdexcept>

namespace vitrine::frontend {

namespace {

struct SlotView {
  int number = 0;
  bool filled = false;
  bool current = false;
  Rml::String thumbnail;
  Rml::String detail;
};

} // namespace

struct StatesScreen::Impl {
  Rml::Context* context = nullptr;
  Rml::ElementDocument* document = nullptr;
  Rml::DataModelHandle model;
  Callbacks callbacks;
  Mode mode = Mode::Save;
  Rml::String title;
  Rml::String hint;
  Rml::Vector<SlotView> slots;
};

StatesScreen::StatesScreen(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks)
    : impl_(std::make_unique<Impl>()) {
  auto& s = *impl_;
  s.context = context;
  s.callbacks = std::move(callbacks);

  Rml::DataModelConstructor ctor = context->CreateDataModel("states");
  if (!ctor) {
    throw std::runtime_error("could not create the states data model");
  }
  if (auto slot = ctor.RegisterStruct<SlotView>()) {
    slot.RegisterMember("number", &SlotView::number);
    slot.RegisterMember("filled", &SlotView::filled);
    slot.RegisterMember("current", &SlotView::current);
    slot.RegisterMember("thumbnail", &SlotView::thumbnail);
    slot.RegisterMember("detail", &SlotView::detail);
  }
  ctor.RegisterArray<Rml::Vector<SlotView>>();
  ctor.Bind("slots", &s.slots);
  ctor.Bind("title", &s.title);
  ctor.Bind("hint", &s.hint);
  ctor.BindEventCallback("pick", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& args) {
    if (!args.empty()) {
      s.callbacks.pick(s.mode, args[0].Get<int>());
    }
  });
  ctor.BindEventCallback("back", [&s](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) {
    s.callbacks.close();
  });
  s.model = ctor.GetModelHandle();

  const auto path = (ui_dir / "states.rml").string();
  s.document = context->LoadDocument(path);
  if (s.document == nullptr) {
    throw std::runtime_error("could not load UI document " + path);
  }
}

StatesScreen::~StatesScreen() = default;

void StatesScreen::open(Mode mode, std::vector<Slot> slots, int current_slot) {
  auto& s = *impl_;
  s.mode = mode;
  s.title = mode == Mode::Save ? "Save state" : "Load state";
  s.hint = mode == Mode::Save ? "Choose a slot to save to. An existing state in it is kept as a backup."
                              : "Choose a state to load.";
  s.slots.clear();
  for (const auto& slot : slots) {
    if (!slot.thumbnail.empty()) {
      // The file may have been rewritten since RmlUi last loaded it.
      Rml::ReleaseTexture(slot.thumbnail);
    }
    s.slots.push_back({slot.number, slot.filled, slot.number == current_slot, slot.thumbnail, slot.detail});
  }
  s.model.DirtyAllVariables();
  s.document->Show(Rml::ModalFlag::None);  // not modal: the menu bar stays clickable
}

void StatesScreen::close() { impl_->document->Hide(); }

bool StatesScreen::is_open() const { return impl_->document->IsVisible(); }

Rml::ElementDocument* StatesScreen::document() const { return impl_->document; }

} // namespace vitrine::frontend
