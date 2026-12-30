// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"
#include "emu/settings.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::emu {

// A sound module on a machine's MIDI OUT socket (MidiOut), which the host plays (host/midi/roland_module.h). A core
// with a socket offers the choice among its own settings; none of it is the machine's, so states and movies don't have
// it.
enum class MidiModule { None, Mt32, Cm32l };

// The settings: which module, and how loud it is.
void add_midi_module_settings(SettingsSchema& schema, const std::vector<std::string>& models = {});

struct MidiModuleChoice {
  MidiModule module = MidiModule::None;
  int volume = 0; // in percent
};
// Nothing for a machine without the settings.
[[nodiscard]] std::optional<MidiModuleChoice> midi_module_choice(const SettingsValues& settings);

// A core's firmware with the modules' ROMs after it, all optional.
[[nodiscard]] std::vector<FirmwareRequirement> with_midi_module_firmware(std::vector<FirmwareRequirement> files);
struct MidiModuleRoms {
  std::string_view control, pcm; // the firmware ids
};
[[nodiscard]] MidiModuleRoms midi_module_roms(MidiModule module);

} // namespace vitrine::emu
