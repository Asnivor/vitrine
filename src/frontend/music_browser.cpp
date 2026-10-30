// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/music_browser.h"

#include <RmlUi/Core.h>

#include <stdexcept>

namespace vitrine::frontend {

namespace {

struct TuneView {
  int index = 0;
  Rml::String title, detail;
  bool exportable = false;
  bool selected = false;
};

} // namespace

struct MusicBrowser::Impl {
  Rml::ElementDocument* document = nullptr;
  Rml::DataModelHandle model;
  Callbacks callbacks;
  Rml::String media, status, folder, save_as;
  bool scanning = false;
  bool can_play = false;
  bool any_selected = false;
  Rml::Vector<TuneView> tunes;
};

MusicBrowser::MusicBrowser(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks)
    : impl_(std::make_unique<Impl>()) {
  auto& s = *impl_;
  s.callbacks = std::move(callbacks);
  Rml::DataModelConstructor ctor = context->CreateDataModel("music");
  if (!ctor) {
    throw std::runtime_error("could not create the music data model");
  }
  if (auto t = ctor.RegisterStruct<TuneView>()) {
    t.RegisterMember("index", &TuneView::index);
    t.RegisterMember("title", &TuneView::title);
    t.RegisterMember("detail", &TuneView::detail);
    t.RegisterMember("exportable", &TuneView::exportable);
    t.RegisterMember("selected", &TuneView::selected);
  }
  ctor.RegisterArray<Rml::Vector<TuneView>>();
  ctor.Bind("media", &s.media);
  ctor.Bind("status", &s.status);
  ctor.Bind("folder", &s.folder);
  ctor.Bind("save_as", &s.save_as);
  ctor.Bind("scanning", &s.scanning);
  ctor.Bind("can_play", &s.can_play);
  ctor.Bind("any_selected", &s.any_selected);
  ctor.Bind("tunes", &s.tunes);
  using Args = const Rml::VariantList&;
  auto index_of = [](Args args) { return args.empty() ? -1 : args[0].Get<int>(); };
  ctor.BindEventCallback("stop", [&s](Rml::DataModelHandle, Rml::Event&, Args) {
    if (s.callbacks.stop) {
      s.callbacks.stop();
    }
  });
  ctor.BindEventCallback("play", [&s, index_of](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (s.callbacks.play) {
      s.callbacks.play(index_of(args));
    }
  });
  ctor.BindEventCallback("toggle", [&s, index_of](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (s.callbacks.toggle) {
      s.callbacks.toggle(index_of(args));
    }
  });
  ctor.BindEventCallback("save_ay", [&s](Rml::DataModelHandle, Rml::Event&, Args) {
    if (s.callbacks.save_ay) {
      s.callbacks.save_ay();
    }
  });
  ctor.BindEventCallback("open_in_player", [&s](Rml::DataModelHandle, Rml::Event&, Args) {
    if (s.callbacks.open_in_player) {
      s.callbacks.open_in_player();
    }
  });
  ctor.BindEventCallback("render", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (s.callbacks.render) {
      s.callbacks.render(args.empty() ? std::string("wav") : args[0].Get<Rml::String>());
    }
  });
  ctor.BindEventCallback("open_folder", [&s](Rml::DataModelHandle, Rml::Event&, Args) {
    if (s.callbacks.open_folder) {
      s.callbacks.open_folder();
    }
  });
  ctor.BindEventCallback("close", [this](Rml::DataModelHandle, Rml::Event&, Args) { close(); });
  s.model = ctor.GetModelHandle();
  const auto path = (ui_dir / "music.rml").string();
  s.document = context->LoadDocument(path);
  if (s.document == nullptr) {
    throw std::runtime_error("could not load UI document " + path);
  }
}

MusicBrowser::~MusicBrowser() = default;

void MusicBrowser::show(const View& view) {
  auto& s = *impl_;
  s.media = view.media;
  s.status = view.status;
  s.folder = view.folder;
  s.save_as = view.save_as;
  s.scanning = view.scanning;
  s.can_play = view.can_play;
  s.tunes.clear();
  s.any_selected = false;
  for (std::size_t i = 0; i < view.tunes.size(); ++i) {
    const auto& t = view.tunes[i];
    s.tunes.push_back({static_cast<int>(i), t.title, t.detail, t.exportable, t.selected});
    s.any_selected = s.any_selected || t.selected;
  }
  s.model.DirtyAllVariables();
  if (!s.document->IsVisible()) {
    s.document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
  }
  s.document->PullToFront();
}

void MusicBrowser::close() {
  auto& s = *impl_;
  if (s.document->IsVisible()) {
    s.document->Hide();
    if (s.callbacks.close) {
      s.callbacks.close();
    }
  }
}

bool MusicBrowser::is_open() const { return impl_->document->IsVisible(); }

} // namespace vitrine::frontend
