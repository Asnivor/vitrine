// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/shelf/start_game.h"

#include "emu/core.h"
#include "emu/services.h"
#include "host/config.h"
#include "host/core_settings.h"
#include "host/media/media_files.h"
#include "host/session.h"
#include "host/typing/loading.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::host {

namespace {

enum class Takes { Yes, No, NoMachine };

Takes takes_game(const emu::CoreFactory& factory, const emu::SettingsValues& sync, const SessionOptions& options,
                 std::span<const std::filesystem::path> files) {
  auto answer = Takes::NoMachine; // (its firmware is missing)
  try {
    Session session(factory, sync, emu::SettingsValues(factory.settings_schema()), options);
    answer = Takes::No;
    (void)insert_game(session, files.first(1));
    return Takes::Yes;
  } catch (const emu::MediaNeedsConfig&) {
    return Takes::Yes; // the core names the preset itself, and the user is asked
  } catch (const std::exception&) {
    return answer;
  }
}

// What a kind of file wants, where the first machine that takes it wouldn't start it.
struct Suits {
  std::string_view core, extension;
  std::vector<std::pair<std::string_view, emu::SettingValue>> settings;
  std::string_view label;
};

const std::vector<Suits>& suits() {
  static const std::vector<Suits> kSuits{
      {"vtech", ".dsk", {{"disk", true}, {"memexp", std::string("16K")}}, "Disk controller, and 16K more memory for its DOS"},
      // the 56K model shows only its own disks; this one starts those as well
      {"microbee", ".dsk", {{"model", std::string("mbee128")}}, "Microbee 128K"},
  };
  return kSuits;
}

} // namespace

std::optional<FittedGame> fit_game(const emu::CoreFactory& factory, const emu::SettingsValues& sync,
                                   const SessionOptions& options, std::span<const std::filesystem::path> files) {
  if (files.empty() || takes_game(factory, sync, options, files) != Takes::No) {
    return std::nullopt;
  }
  for (const auto& s : suits()) {
    auto extension = files.front().extension().string();
    std::ranges::transform(extension, extension.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; });
    if (s.core != factory.info().id || s.extension != extension) {
      continue;
    }
    auto changed = sync;
    for (const auto& [key, value] : s.settings) {
      changed.set(key, value);
    }
    if (takes_game(factory, changed, options, files) == Takes::Yes) {
      return FittedGame{std::move(changed), std::string(s.label)};
    }
  }
  const auto* models = model_field(factory);
  const auto model = models != nullptr ? sync.get_string(models->key) : std::string{};
  for (const auto& field : factory.sync_schema().fields()) {
    if (&field == models || !field.available_on(model)) {
      continue;
    }
    std::vector<std::pair<emu::SettingValue, std::string>> values;
    if (field.type == emu::SettingType::Bool) {
      const bool on = !sync.get_bool(field.key);
      values.emplace_back(on, on ? "on" : "off");
    } else if (field.type == emu::SettingType::Enum) {
      for (const auto& option : field.options) {
        if (option.value != sync.get_string(field.key) && field.option_available(option.value, model)) {
          values.emplace_back(option.value, option.label);
        }
      }
    }
    for (auto& [value, label] : values) {
      auto changed = sync;
      changed.set(field.key, std::move(value));
      if (takes_game(factory, changed, options, files) == Takes::Yes) {
        return FittedGame{std::move(changed), field.label + ": " + label};
      }
    }
  }
  for (const auto& preset : factory.presets()) {
    auto changed = sync;
    if (apply_preset(factory, changed, preset.id) && takes_game(factory, changed, options, files) == Takes::Yes) {
      return FittedGame{std::move(changed), preset.label};
    }
  }
  return std::nullopt;
}

emu::SettingsValues game_settings(const Config& config, const emu::CoreFactory& factory,
                                  const Recognised::Machine& machine, const std::optional<ShelfChoice>& choice) {
  if (choice && choice->core == factory.info().id) {
    try {
      return emu::SettingsValues::from_json(factory.sync_schema(), choice->sync_settings);
    } catch (const std::exception&) {
      // chosen with a version whose settings were different: as if never chosen
    }
  }
  auto sync = load_sync_settings(config, factory);
  if (!machine.preset.empty()) {
    apply_preset(factory, sync, machine.preset);
  }
  return sync;
}

MediaSetResult insert_game(Session& session, std::span<const std::filesystem::path> files) {
  const auto* bay = session.core().service<emu::MediaBay>();
  const auto slot = bay != nullptr && !files.empty() ? media_slot_for(files.front(), *bay) : std::nullopt;
  if (!slot) {
    throw std::runtime_error("this machine has nowhere to put " +
                             (files.empty() ? "it" : files.front().filename().string()));
  }
  return load_media_set(session, *slot, files, false);
}

std::string game_loading(Session& session, std::span<const std::filesystem::path> files) {
  const auto* bay = session.core().service<emu::MediaBay>();
  const auto slot = bay != nullptr && !files.empty() ? media_slot_for(files.front(), *bay) : std::nullopt;
  if (!slot) {
    return {};
  }
  try {
    const auto read = read_media_files(files.front(), *bay, *slot);
    return read.empty() ? std::string{}
                        : loading_script(session.factory(), session.sync_settings(), read.front().name, read.front().data);
  } catch (const std::exception&) {
    return {}; // inserting it said why
  }
}

} // namespace vitrine::host
