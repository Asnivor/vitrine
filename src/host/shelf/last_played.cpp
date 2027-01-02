// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/shelf/last_played.h"

#include "host/config.h"
#include "host/core_settings.h"

#include <exception>
#include <string_view>
#include <system_error>

namespace vitrine::host {

namespace {

constexpr const char* kCore = "launcher/continue/core";
constexpr const char* kTitle = "launcher/continue/title";
constexpr const char* kSettings = "launcher/continue/settings";
constexpr const char* kGame = "launcher/continue/game";
constexpr const char* kMedia = "launcher/continue/media"; // "slot|file", a line for each

std::string utf8(const std::filesystem::path& path) {
  const auto text = path.u8string();
  return {text.begin(), text.end()};
}

} // namespace

void keep_last_played(Config& config, const LastPlayed& last) {
  config.set_string(kCore, last.core);
  config.set_string(kTitle, last.title);
  config.set_string(kSettings, last.sync_settings);
  config.set_bool(kGame, last.game);
  std::vector<std::string> lines;
  for (const auto& [slot, files] : last.media) {
    for (const auto& file : files) {
      lines.push_back(slot + "|" + utf8(file));
    }
  }
  config.set_string_list(kMedia, lines);
}

std::optional<LastPlayed> last_played(const Config& config, const emu::CoreFactory* (*find)(std::string_view)) {
  LastPlayed last{.core = config.get_string(kCore, ""),
                  .title = config.get_string(kTitle, ""),
                  .sync_settings = config.get_string(kSettings, ""),
                  .game = config.get_bool(kGame, false),
                  .media = {}};
  if (last.core.empty() || find(last.core) == nullptr) {
    return std::nullopt;
  }
  for (const auto& line : config.get_string_list(kMedia)) {
    const auto bar = line.find('|');
    if (bar == std::string::npos) {
      return std::nullopt;
    }
    const auto slot = line.substr(0, bar);
    const std::filesystem::path file(std::u8string(line.begin() + static_cast<std::ptrdiff_t>(bar) + 1, line.end()));
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) {
      return std::nullopt;
    }
    if (last.media.empty() || last.media.back().first != slot) {
      last.media.emplace_back(slot, std::vector<std::filesystem::path>{});
    }
    last.media.back().second.push_back(file);
  }
  return last.media.empty() ? std::nullopt : std::optional(std::move(last));
}

emu::SettingsValues settings_of(const LastPlayed& last, const emu::CoreFactory& factory) {
  try {
    return emu::SettingsValues::from_json(factory.sync_schema(), last.sync_settings);
  } catch (const std::exception&) {
    return emu::SettingsValues(factory.sync_schema()); // kept by a version whose settings were different
  }
}

std::string machine_label(const emu::CoreFactory& factory, const emu::SettingsValues& sync) {
  if (const auto* field = model_field(factory)) {
    const auto value = sync.get_string(field->key);
    for (const auto& option : field->options) {
      if (option.value == value) {
        return option.label;
      }
    }
  }
  return factory.info().system;
}

} // namespace vitrine::host
