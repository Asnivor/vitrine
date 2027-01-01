// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/settings.h"

#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::host {

// How a recording is filmed again (docs/re-shoot.md): the size of the video and what the picture is seen on. Drawing it
// is frontend::FilmedPicture's, which needs a graphics card but no window.
struct FilmLook {
  bool filmed = true; // false: the machine's own picture, untouched, as a video dump writes it
  int width = 1920;
  int height = 1080;
  std::string monitor = "machine"; // the machine's own TV or monitor round the picture, or "none"
  std::string fit = "picture";     // as View > Bezel fit: picture, chin or case
  std::string style = "crt";       // sharp, rounded or crt
  bool tube_mask = true;           // the tube's phosphor mask, in the crt style
  bool integer_scaling = false;
  bool crop = false; // without a monitor: leave the machine's borders out, as far as nothing is displayed there

  friend bool operator==(const FilmLook&, const FilmLook&) = default;
};

[[nodiscard]] const emu::SettingsSchema& film_schema();
[[nodiscard]] FilmLook film_look(const emu::SettingsValues& values);

// The looks Vitrine comes with.
struct FilmPreset {
  std::string_view id;
  std::string_view name;
  std::string_view description;
  FilmLook look;
};
[[nodiscard]] std::span<const FilmPreset> film_presets();
[[nodiscard]] const FilmPreset* find_film_preset(std::string_view id);
// A preset's look as settings, for changing some of them.
[[nodiscard]] emu::SettingsValues film_values(const FilmLook& look);

// A JSON file of named looks. Reading keeps schema defaults for missing options and reports
// unknown option keys. Saving keeps the names already in the file.
void save_film_look(const std::filesystem::path& path, std::string_view name, const emu::SettingsValues& values);
void save_film_look(const std::filesystem::path& path, std::string_view name, const FilmLook& look);
[[nodiscard]] emu::SettingsValues load_film_look(const std::filesystem::path& path, std::string_view name,
                                                 std::vector<std::string>* unknown_keys = nullptr);
// Saved values are applied over the base preset, then hand-written assignments win.
[[nodiscard]] emu::SettingsValues merge_film_values(const emu::SettingsValues& base, const emu::SettingsValues* saved,
                                                    std::span<const std::string> assignments);

} // namespace vitrine::host
