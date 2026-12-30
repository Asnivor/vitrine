// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "emu/midi_module.h"

namespace vitrine::emu {

namespace {

constexpr const char* kModule = "midi_module";
constexpr const char* kVolume = "midi_volume";

} // namespace

void add_midi_module_settings(SettingsSchema& schema, const std::vector<std::string>& models) {
  constexpr int kDefaultVolume = 80;
  const auto here = [&] {
    if (!models.empty()) {
      schema.for_models(models);
    }
  };
  schema.add_enum(kModule, "MIDI sound module",
                  "What plays the machine's MIDI out: a Roland MT-32, which most games of the time wrote for, or a "
                  "CM-32L, which adds sound effects that some later games use. Both need their ROMs. Choose the "
                  "MT-32, CM-32L or LAPC-I in the game as well.",
                  "MT32", {{"None", "None"}, {"MT32", "Roland MT-32"}, {"CM32L", "Roland CM-32L"}});
  here();
  schema.add_int(kVolume, "MIDI volume", "How loud the sound module is.", kDefaultVolume, 0, 100);
  here();
}

std::optional<MidiModuleChoice> midi_module_choice(const SettingsValues& settings) {
  if (settings.schema().find(kModule) == nullptr) {
    return std::nullopt;
  }
  const auto& name = settings.get_string(kModule);
  return MidiModuleChoice{name == "MT32"    ? MidiModule::Mt32
                          : name == "CM32L" ? MidiModule::Cm32l
                                            : MidiModule::None,
                          static_cast<int>(settings.get_int(kVolume))};
}

std::vector<FirmwareRequirement> with_midi_module_firmware(std::vector<FirmwareRequirement> files) {
  using Status = KnownDump::Status;
  const std::vector<FirmwareRequirement> modules{
      {"midi.mt32_control",
       "Roland MT-32 program ROM",
       false,
       {{"b083518fffb7f66b03c23b7eb4f868e62dc5a987", 0x10000, "1.07", Status::Ideal},
        {"a553481f4e2794c10cfe597fef154eef0d8257de", 0x10000, "1.06", Status::Acceptable},
        {"e17a3a6d265bf1fa150312061134293d2b58288c", 0x10000, "1.05", Status::Acceptable},
        {"5a5cb5a77d7d55ee69657c2f870416daed52dea7", 0x10000, "1.04", Status::Acceptable},
        {"7b8c2a5ddb42fd0732e2f22b3340dcf5360edf92", 0x10000, "Blue Ridge", Status::Acceptable},
        {"5837064c9df4741a55f7c4d8787ac158dff2d3ce", 0x20000, "2.03", Status::Acceptable},
        {"2c16432b6c73dd2a3947cba950a0f4c19d6180eb", 0x20000, "2.04", Status::Acceptable},
        {"2869cf4c235d671668cfcb62415e2ce8323ad4ed", 0x20000, "2.06", Status::Acceptable},
        {"47b52adefedaec475c925e54340e37673c11707c", 0x20000, "2.07", Status::Acceptable}}},
      {"midi.mt32_pcm",
       "Roland MT-32 sample ROM",
       false,
       {{"f6b1eebc4b2d200ec6d3d21d51325d5b48c60252", 0x80000, "MT-32", Status::Ideal}}},
      {"midi.cm32l_control",
       "Roland CM-32L program ROM",
       false,
       {{"a439fbb390da38cada95a7cbb1d6ca199cd66ef8", 0x10000, "1.02", Status::Ideal},
        {"73683d585cd6948cc19547942ca0e14a0319456d", 0x10000, "1.00", Status::Acceptable}}},
      {"midi.cm32l_pcm",
       "Roland CM-32L sample ROM",
       false,
       {{"289cc298ad532b702461bfc738009d9ebe8025ea", 0x100000, "CM-32L", Status::Ideal}}},
  };
  files.insert(files.end(), modules.begin(), modules.end());
  return files;
}

MidiModuleRoms midi_module_roms(MidiModule module) {
  return module == MidiModule::Cm32l ? MidiModuleRoms{"midi.cm32l_control", "midi.cm32l_pcm"}
                                     : MidiModuleRoms{"midi.mt32_control", "midi.mt32_pcm"};
}

} // namespace vitrine::emu
