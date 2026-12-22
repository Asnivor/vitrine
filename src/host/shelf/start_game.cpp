// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/shelf/start_game.h"

#include "emu/core.h"
#include "emu/services.h"
#include "host/config.h"
#include "host/core_settings.h"
#include "host/media/media_files.h"
#include "host/session.h"

#include <stdexcept>

namespace vitrine::host {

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

} // namespace vitrine::host
