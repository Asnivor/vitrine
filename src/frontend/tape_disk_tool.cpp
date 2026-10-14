// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/tape_disk_tool.h"

#include <RmlUi/Core.h>

#include <stdexcept>

namespace vitrine::frontend {

namespace {

struct FileView {
  Rml::String tape_name, disk_name, type, size;
  bool bad = false;
};

struct LineView {
  Rml::String text;
};

Rml::String image_path(const std::filesystem::path& path) {
  if (path.empty()) {
    return {};
  }
  const auto u = path.generic_u8string();
  Rml::String s(u.begin(), u.end());
  return s.starts_with('/') ? "/" + s : s;
}

} // namespace

struct TapeDiskTool::Impl {
  Rml::ElementDocument* document = nullptr;
  Rml::DataModelHandle model;
  Callbacks callbacks;
  Rml::String tape, screen, route;
  bool can_make = false;
  bool has_drive = false;
  bool can_capture = false;
  bool multiload = false;
  Rml::String drive;
  Rml::Vector<LineView> notes;
  Rml::Vector<FileView> files;
  Rml::Vector<LineView> listing;
};

TapeDiskTool::TapeDiskTool(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks)
    : impl_(std::make_unique<Impl>()) {
  auto& s = *impl_;
  s.callbacks = std::move(callbacks);
  Rml::DataModelConstructor ctor = context->CreateDataModel("tapedisk");
  if (!ctor) {
    throw std::runtime_error("could not create the tape-to-disk data model");
  }
  if (auto f = ctor.RegisterStruct<FileView>()) {
    f.RegisterMember("tape_name", &FileView::tape_name);
    f.RegisterMember("disk_name", &FileView::disk_name);
    f.RegisterMember("type", &FileView::type);
    f.RegisterMember("size", &FileView::size);
    f.RegisterMember("bad", &FileView::bad);
  }
  ctor.RegisterArray<Rml::Vector<FileView>>();
  if (auto l = ctor.RegisterStruct<LineView>()) {
    l.RegisterMember("text", &LineView::text);
  }
  ctor.RegisterArray<Rml::Vector<LineView>>();
  ctor.Bind("tape", &s.tape);
  ctor.Bind("screen", &s.screen);
  ctor.Bind("route", &s.route);
  ctor.Bind("can_make", &s.can_make);
  ctor.Bind("has_drive", &s.has_drive);
  ctor.Bind("can_capture", &s.can_capture);
  ctor.Bind("multiload", &s.multiload);
  ctor.Bind("drive", &s.drive);
  ctor.Bind("notes", &s.notes);
  ctor.Bind("files", &s.files);
  ctor.Bind("listing", &s.listing);
  using Args = const Rml::VariantList&;
  ctor.BindEventCallback("save", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (s.callbacks.save) {
      s.callbacks.save(!args.empty() && args[0].Get<bool>());
    }
  });
  ctor.BindEventCallback("capture", [&s](Rml::DataModelHandle, Rml::Event&, Args) {
    if (s.callbacks.capture) {
      s.callbacks.capture();
    }
  });
  ctor.BindEventCallback("capture_loading", [&s](Rml::DataModelHandle, Rml::Event&, Args) {
    if (s.callbacks.capture_loading) {
      s.callbacks.capture_loading();
    }
  });
  ctor.BindEventCallback("toggle_drive", [&s](Rml::DataModelHandle, Rml::Event&, Args) {
    if (s.callbacks.toggle_drive) {
      s.callbacks.toggle_drive();
    }
  });
  ctor.BindEventCallback("close", [this](Rml::DataModelHandle, Rml::Event&, Args) { close(); });
  s.model = ctor.GetModelHandle();
  const auto path = (ui_dir / "tapedisk.rml").string();
  s.document = context->LoadDocument(path);
  if (s.document == nullptr) {
    throw std::runtime_error("could not load UI document " + path);
  }
}

TapeDiskTool::~TapeDiskTool() = default;

void TapeDiskTool::open(const View& view) {
  auto& s = *impl_;
  s.tape = view.tape;
  s.screen = image_path(view.screen);
  s.route = view.route;
  s.can_make = view.can_make;
  s.has_drive = view.has_drive;
  s.can_capture = view.can_capture;
  s.multiload = view.multiload;
  s.drive = view.drive;
  s.notes.clear();
  for (const auto& n : view.notes) {
    s.notes.push_back({n});
  }
  s.files.clear();
  for (const auto& f : view.files) {
    s.files.push_back({f.tape_name.empty() ? Rml::String("(no name)") : Rml::String(f.tape_name), f.disk_name, f.type,
                       f.size, f.bad});
  }
  s.listing.clear();
  for (const auto& l : view.listing) {
    s.listing.push_back({l});
  }
  s.model.DirtyAllVariables();
  s.document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
  s.document->PullToFront();
}

void TapeDiskTool::close() {
  auto& s = *impl_;
  if (s.document->IsVisible()) {
    s.document->Hide();
    if (s.callbacks.close) {
      s.callbacks.close();
    }
  }
}

void TapeDiskTool::close_quietly() {
  if (impl_->document->IsVisible()) {
    impl_->document->Hide();
  }
}

bool TapeDiskTool::is_open() const { return impl_->document->IsVisible(); }

void TapeDiskTool::raise() { impl_->document->PullToFront(); }

} // namespace vitrine::frontend
