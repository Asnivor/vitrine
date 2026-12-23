// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "window/desk_dialogs.h"

#include <utility>

namespace vitrine::frontend {

host::MediaDesk::Dialogs desk_dialogs(FileDialogs& dialogs, std::function<void()> keep_config,
                                      std::function<void()> close) {
  host::MediaDesk::Dialogs out;
  out.open = [&dialogs](const std::filesystem::path& start, std::function<void(host::MediaDesk::Paths)> chosen) {
    dialogs.open_many({{"Every file", "*"}}, start, std::move(chosen));
  };
  out.save = [&dialogs](const std::string& kind, const std::string& extension, const std::filesystem::path& start,
                        std::function<void(std::filesystem::path)> chosen) {
    dialogs.save({{kind, extension}}, start, std::move(chosen));
  };
  out.folder = [&dialogs](const std::filesystem::path& start, std::function<void(std::filesystem::path)> chosen) {
    dialogs.open_folder(start, std::move(chosen));
  };
  out.keep_config = std::move(keep_config);
  out.close = std::move(close);
  return out;
}

void add_sound(host::MediaDesk::Around& around, SoundPlayer& player) {
  around.play = [&player](const std::vector<std::int16_t>& samples, int channels, int rate) {
    player.play(samples, channels, rate);
  };
  around.stop_playing = [&player] { player.stop(); };
  around.played = [&player] { return player.played(); };
}

} // namespace vitrine::frontend
