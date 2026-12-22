// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/reshoot_tool.h"

#include <RmlUi/Core.h>

#include <stdexcept>
#include <utility>

namespace vitrine::frontend {

namespace {

struct LookView {
  Rml::String name, description, size, picture;
  bool chosen = false;
  bool shown = false;
};

struct JobView {
  Rml::String name, state, width;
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

struct ReshootTool::Impl {
  Rml::ElementDocument* document = nullptr;
  Rml::DataModelHandle model;
  Callbacks callbacks;
  Rml::String movie, details, time, picture, note;
  bool seeking = false, tall = false, can_make = false, making = false;
  Rml::Vector<LookView> looks;
  Rml::Vector<JobView> jobs;
};

ReshootTool::ReshootTool(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks)
    : impl_(std::make_unique<Impl>()) {
  auto& s = *impl_;
  s.callbacks = std::move(callbacks);
  Rml::DataModelConstructor ctor = context->CreateDataModel("reshoot");
  if (!ctor) {
    throw std::runtime_error("could not create the re-shoot data model");
  }
  if (auto l = ctor.RegisterStruct<LookView>()) {
    l.RegisterMember("name", &LookView::name);
    l.RegisterMember("description", &LookView::description);
    l.RegisterMember("size", &LookView::size);
    l.RegisterMember("picture", &LookView::picture);
    l.RegisterMember("chosen", &LookView::chosen);
    l.RegisterMember("shown", &LookView::shown);
  }
  ctor.RegisterArray<Rml::Vector<LookView>>();
  if (auto j = ctor.RegisterStruct<JobView>()) {
    j.RegisterMember("name", &JobView::name);
    j.RegisterMember("state", &JobView::state);
    j.RegisterMember("width", &JobView::width);
  }
  ctor.RegisterArray<Rml::Vector<JobView>>();
  ctor.Bind("movie", &s.movie);
  ctor.Bind("details", &s.details);
  ctor.Bind("time", &s.time);
  ctor.Bind("picture", &s.picture);
  ctor.Bind("note", &s.note);
  ctor.Bind("seeking", &s.seeking);
  ctor.Bind("tall", &s.tall);
  ctor.Bind("can_make", &s.can_make);
  ctor.Bind("making", &s.making);
  ctor.Bind("looks", &s.looks);
  ctor.Bind("jobs", &s.jobs);
  using Args = const Rml::VariantList&;
  const auto plain = [&ctor](const char* name, const std::function<void()>& callback) {
    ctor.BindEventCallback(name, [&callback](Rml::DataModelHandle, Rml::Event&, Args) {
      if (callback) {
        callback();
      }
    });
  };
  plain("choose_movie", s.callbacks.choose_movie);
  plain("make", s.callbacks.make);
  plain("cancel", s.callbacks.cancel);
  plain("open_folder", s.callbacks.open_folder);
  ctor.BindEventCallback("toggle", [&s](Rml::DataModelHandle, Rml::Event& event, Args args) {
    event.StopPropagation(); // (the card behind the tick shows its look)
    if (s.callbacks.toggle && !args.empty()) {
      s.callbacks.toggle(static_cast<std::size_t>(args[0].Get<int>()));
    }
  });
  ctor.BindEventCallback("show", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (s.callbacks.show && !args.empty()) {
      s.callbacks.show(static_cast<std::size_t>(args[0].Get<int>()));
    }
  });
  ctor.BindEventCallback("move", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (s.callbacks.move && !args.empty()) {
      s.callbacks.move(args[0].Get<int>());
    }
  });
  ctor.BindEventCallback("close", [this](Rml::DataModelHandle, Rml::Event&, Args) { close(); });
  s.model = ctor.GetModelHandle();
  const auto path = (ui_dir / "reshoot.rml").string();
  s.document = context->LoadDocument(path);
  if (s.document == nullptr) {
    throw std::runtime_error("could not load UI document " + path);
  }
}

ReshootTool::~ReshootTool() = default;

void ReshootTool::set_view(const View& view) {
  auto& s = *impl_;
  s.movie = view.movie;
  s.details = view.details;
  s.time = view.time;
  s.picture = image_path(view.picture);
  s.note = view.note;
  s.seeking = view.seeking;
  s.tall = view.tall;
  s.can_make = view.can_make;
  s.making = view.making;
  s.looks.clear();
  for (const auto& l : view.looks) {
    s.looks.push_back({l.name, l.description, l.size, image_path(l.picture), l.chosen, l.shown});
  }
  s.jobs.clear();
  for (const auto& j : view.jobs) {
    s.jobs.push_back({j.name, j.state, std::to_string(j.percent) + "%"});
  }
  s.model.DirtyAllVariables();
}

void ReshootTool::open() {
  impl_->document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
  impl_->document->PullToFront();
}

void ReshootTool::close() {
  auto& s = *impl_;
  if (s.document->IsVisible()) {
    s.document->Hide();
    if (s.callbacks.close) {
      s.callbacks.close();
    }
  }
}

bool ReshootTool::is_open() const { return impl_->document->IsVisible(); }

void ReshootTool::raise() { impl_->document->PullToFront(); }

} // namespace vitrine::frontend
