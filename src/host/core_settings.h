// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "host/config.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::host {

// The sync setting that picks a core's model: by convention an enum named "machine" or "model".
// nullptr for a core without models.
[[nodiscard]] const emu::SettingField* model_field(const emu::CoreFactory& factory);

// Gives each of the core's per-model sync settings the current model's default (the model's own,
// else the schema's), except those named in `keep` (e.g. given on a command line).
void apply_model_defaults(const emu::CoreFactory& factory, emu::SettingsValues& sync,
                          const std::vector<std::string>& keep = {});

// A core's saved sync settings ("cores/<id>/sync"), with the model's own values of its per-model
// settings ("cores/<id>/models/<model>/sync"), or the model's defaults where it has none yet.
// `model` picks another model than the saved one.
[[nodiscard]] emu::SettingsValues load_sync_settings(const Config& config, const emu::CoreFactory& factory,
                                                     std::vector<std::string>* problems = nullptr,
                                                     std::optional<std::string_view> model = {});

// Saves them: the per-model settings under their model, the rest for the core. When the model has
// changed, a per-model setting left at the previous model's value isn't taken as a choice for the new
// one, which keeps its own. Only the model, and what differs from its defaults, are written.
void save_sync_settings(Config& config, const emu::CoreFactory& factory, const emu::SettingsValues& sync);

// A model's parts, put together from the core's rows (emu::ModelParts; `models` is then the model). Empty strings for a
// core without any.
[[nodiscard]] emu::ModelParts model_parts(const emu::CoreFactory& factory, std::string_view model);
// "Zilog Z80A, 3.5 MHz  ·  Ferranti ULA  ·  beeper  ·  48K  ·  cassette", or empty.
[[nodiscard]] std::string parts_text(const emu::ModelParts& parts);

// Puts every sync setting the model can't have (or an option it can't take) back to the model's default, else the
// schema's, else the first option it can take, so the values always describe a machine that can exist. Returns the
// keys it changed.
std::vector<std::string> fit_to_model(const emu::CoreFactory& factory, emu::SettingsValues& sync);

// The preset these values are, if any (its values all match, and the model's other per-model settings are at their
// defaults).
[[nodiscard]] std::optional<std::string> matching_preset(const emu::CoreFactory& factory,
                                                         const emu::SettingsValues& sync);

// Sets a preset's values (its model's defaults first). False for an unknown id.
bool apply_preset(const emu::CoreFactory& factory, emu::SettingsValues& sync, std::string_view id);

} // namespace vitrine::host
