// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/now_playing.h"

#include <RmlUi/Core.h>

#include <stdexcept>

namespace vitrine::frontend {

namespace {

struct ItemView {
  int index = 0;
  Rml::String name;
  bool current = false;
};

struct ChannelView {
  int index = 0;
  Rml::String name, level;
  bool muted = false;
  bool changed = false;
  bool can_mute = true;
};

} // namespace

struct NowPlaying::Impl {
  Rml::ElementDocument* document = nullptr;
  Rml::DataModelHandle model;
  Callbacks callbacks;
  Rml::String title, author, misc, file, position, time, progress_width;
  bool empty = true;
  bool playing = false;
  bool has_playlist = false;
  Rml::Vector<ItemView> songs;
  Rml::Vector<ItemView> playlist;
  Rml::Vector<ChannelView> channels;
  Rml::Vector<ChannelView> reverb;
  bool reverb_on = false;
};

NowPlaying::NowPlaying(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks)
    : impl_(std::make_unique<Impl>()) {
  auto& s = *impl_;
  s.callbacks = std::move(callbacks);
  Rml::DataModelConstructor ctor = context->CreateDataModel("nowplaying");
  if (!ctor) {
    throw std::runtime_error("could not create the now-playing data model");
  }
  if (auto t = ctor.RegisterStruct<ItemView>()) {
    t.RegisterMember("index", &ItemView::index);
    t.RegisterMember("name", &ItemView::name);
    t.RegisterMember("current", &ItemView::current);
  }
  ctor.RegisterArray<Rml::Vector<ItemView>>();
  if (auto t = ctor.RegisterStruct<ChannelView>()) {
    t.RegisterMember("index", &ChannelView::index);
    t.RegisterMember("name", &ChannelView::name);
    t.RegisterMember("level", &ChannelView::level);
    t.RegisterMember("muted", &ChannelView::muted);
    t.RegisterMember("changed", &ChannelView::changed);
    t.RegisterMember("can_mute", &ChannelView::can_mute);
  }
  ctor.RegisterArray<Rml::Vector<ChannelView>>();
  ctor.Bind("channels", &s.channels);
  ctor.Bind("reverb", &s.reverb);
  ctor.Bind("reverb_on", &s.reverb_on);
  ctor.Bind("title", &s.title);
  ctor.Bind("author", &s.author);
  ctor.Bind("misc", &s.misc);
  ctor.Bind("file", &s.file);
  ctor.Bind("position", &s.position);
  ctor.Bind("time", &s.time);
  ctor.Bind("progress_width", &s.progress_width);
  ctor.Bind("empty", &s.empty);
  ctor.Bind("playing", &s.playing);
  ctor.Bind("has_playlist", &s.has_playlist);
  ctor.Bind("songs", &s.songs);
  ctor.Bind("playlist", &s.playlist);
  using Args = const Rml::VariantList&;
  auto simple = [&ctor, &s](const char* name, std::function<void()> Callbacks::* member) {
    ctor.BindEventCallback(name, [&s, member](Rml::DataModelHandle, Rml::Event&, Args) {
      if (s.callbacks.*member) {
        (s.callbacks.*member)();
      }
    });
  };
  auto indexed = [&ctor, &s](const char* name, std::function<void(int)> Callbacks::* member) {
    ctor.BindEventCallback(name, [&s, member](Rml::DataModelHandle, Rml::Event&, Args args) {
      if (s.callbacks.*member) {
        (s.callbacks.*member)(args.empty() ? -1 : args[0].Get<int>());
      }
    });
  };
  indexed("play", &Callbacks::play);
  simple("previous", &Callbacks::previous);
  simple("next", &Callbacks::next);
  simple("restart", &Callbacks::restart);
  simple("toggle_pause", &Callbacks::toggle_pause);
  simple("save_as", &Callbacks::save_as);
  simple("export_song", &Callbacks::export_song);
  indexed("add_to_playlist", &Callbacks::add_to_playlist);
  simple("playlist_play", &Callbacks::playlist_play);
  indexed("playlist_remove", &Callbacks::playlist_remove);
  indexed("playlist_up", &Callbacks::playlist_up);
  simple("playlist_save", &Callbacks::playlist_save);
  simple("playlist_export", &Callbacks::playlist_export);
  simple("playlist_clear", &Callbacks::playlist_clear);
  simple("find_music", &Callbacks::find_music);
  indexed("toggle_mute", &Callbacks::toggle_mute);
  indexed("reset_level", &Callbacks::reset_level);
  ctor.BindEventCallback("change_level", [&s](Rml::DataModelHandle, Rml::Event&, Args args) {
    if (s.callbacks.change_level && args.size() >= 2) {
      s.callbacks.change_level(args[0].Get<int>(), args[1].Get<int>());
    }
  });
  s.model = ctor.GetModelHandle();
  const auto path = (ui_dir / "nowplaying.rml").string();
  s.document = context->LoadDocument(path);
  if (s.document == nullptr) {
    throw std::runtime_error("could not load UI document " + path);
  }
}

NowPlaying::~NowPlaying() = default;

void NowPlaying::show(const View& view) {
  auto& s = *impl_;
  s.title = view.title;
  s.author = view.author;
  s.misc = view.misc;
  s.file = view.file;
  s.position = view.position;
  s.time = view.time;
  s.progress_width = std::to_string(static_cast<int>(view.progress * 100)) + "%";
  s.empty = view.empty;
  s.playing = view.playing;
  s.songs.clear();
  for (std::size_t i = 0; i < view.songs.size(); ++i) {
    s.songs.push_back({static_cast<int>(i), view.songs[i], static_cast<int>(i) == view.current});
  }
  s.playlist.clear();
  for (std::size_t i = 0; i < view.playlist.size(); ++i) {
    s.playlist.push_back({static_cast<int>(i), view.playlist[i], false});
  }
  s.has_playlist = !view.playlist.empty();
  const auto rows = [](const std::vector<Channel>& from, Rml::Vector<ChannelView>& to) {
    to.clear();
    for (const auto& c : from) {
      to.push_back({c.id, c.name, std::to_string(c.level) + "%", c.muted, c.changed, c.can_mute});
    }
  };
  rows(view.channels, s.channels);
  rows(view.reverb, s.reverb);
  s.reverb_on = view.reverb_on;
  s.model.DirtyAllVariables();
  if (!s.document->IsVisible()) {
    s.document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
  }
}

void NowPlaying::hide() {
  if (impl_->document->IsVisible()) {
    impl_->document->Hide();
  }
}

bool NowPlaying::is_open() const { return impl_->document->IsVisible(); }

} // namespace vitrine::frontend
