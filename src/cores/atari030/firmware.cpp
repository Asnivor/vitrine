// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atari030/firmware.h"

#include "cores/shared/atari_tos_names.h"
#include "emu/midi_module.h"

#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace vitrine::cores::atari030 {
namespace {
constexpr std::string_view kEmuTos = "emutos";

struct Dump {
  std::string_view version;
  std::string_view language;
  const char* hash;
  const char* file;
};

// Checked against MAME's atarist.cpp, ROM_START(tt030) and its regional sets.
constexpr Dump kDumps[] = {
    {"306", "us", "b15948786278e1f2abc4effbb6d40786620acbe8", "tos306.bin"},
    {"306", "uk", "6325bdfd83f1b4d3afddb2b470a19428ca79478b", "tos306uk.bin"},
    {"306", "de", "80af04499d1c3b8551fc4d72142ff02c2182e64a", "tos306de.bin"},
    {"306", "fr", "6bb19874e1e97dba17215d4f84b992c224a81b95", "tos306fr.bin"},
    {"306", "pl", "d122b8ceb202b52754ff0d442b1c81f8b4de3436", "tos306pl.bin"},
    // EmuTOS 1.4, free and with Vitrine: its 512K image is for the TT and the Falcon
    {kEmuTos, "us", "7d28ee58f00854954073198983572e6921b87a21", "etos512us.img"},
    {kEmuTos, "uk", "56217918c60079059ea569d1d79d9dea69216d74", "etos512uk.img"},
    {kEmuTos, "de", "0a65f49d98896ad3e769be5f038a8d3086c00316", "etos512de.img"},
    {kEmuTos, "fr", "44a1444ccd2d4920af2e142dc28a36b02a424bda", "etos512fr.img"},
    {kEmuTos, "se", "bd8c4d3d166bdaaba44b87f5594d7faedac10776", "etos512se.img"},
    {kEmuTos, "sg", "de5da1564eca64152f7703bfdba48af79e1798af", "etos512sg.img"},
    {kEmuTos, "es", "09f42f4d584de9f49ad065fbcbeab5ca8d1990b1", "etos512es.img"},
    {kEmuTos, "nl", "ddc6014792d6be4f764be5c484430195b9635dcb", "etos512nl.img"},
    {kEmuTos, "it", "9826a04979c1d36407383b4b97714d636d663acd", "etos512it.img"},
};

struct Language {
  const char* id;
  const char* name;
  std::uint8_t number; // TOS's (EmuTOS include/ctrycodes.h)
};
constexpr Language kLanguages[] = {
    {"us", "English (US)", 0}, {"uk", "English (UK)", 3}, {"de", "German", 1},  {"fr", "French", 2},
    {"se", "Swedish", 6},      {"sg", "Swiss German", 8}, {"es", "Spanish", 4}, {"nl", "Dutch", 14},
    {"it", "Italian", 5},      {"pl", "Polish", 17},
};

std::optional<std::vector<std::uint8_t>> find(const emu::CoreCreateParams& params, std::string_view version,
                                              std::string_view language) {
  for (const auto& dump : kDumps) {
    if (dump.version == version && dump.language == language) {
      auto rom = params.firmware(std::string("atari030.") + dump.file);
      if (rom && rom->size() == kRomSize) {
        return rom;
      }
    }
  }
  return std::nullopt;
}
} // namespace

void add_shared_files(std::vector<emu::FirmwareRequirement>& files) {
  // the ST's own: these keyboards have the same processor and program
  files.push_back({"atarist.keyboard",
                   "Atari ST keyboard",
                   false,
                   {{"1102f20d38f333234041c13687d82528b7cde2e1", 4096, "keyboard.u1"}}});
  for (const auto& dump : kDumps) {
    if (dump.version == kEmuTos) {
      files.push_back({std::string("atari030.") + dump.file,
                       tos_name(dump.version, dump.language, kRomSize),
                       false,
                       {{dump.hash, kRomSize, dump.file}}});
    }
  }
}

std::span<const emu::FirmwareRequirement> firmware_files() {
  static const auto kFiles = [] {
    std::vector<emu::FirmwareRequirement> files;
    add_shared_files(files);
    for (const auto& dump : kDumps) {
      if (dump.version != kEmuTos) {
        files.push_back({std::string("atari030.") + dump.file,
                         tos_name(dump.version, dump.language, kRomSize),
                         false,
                         {{dump.hash, kRomSize, dump.file}}});
      }
    }
    return emu::with_midi_module_firmware(std::move(files));
  }();
  return kFiles;
}

std::vector<std::uint8_t> load_emutos(const emu::CoreCreateParams& params) {
  if (!params.firmware) {
    return {};
  }
  auto rom = find(params, kEmuTos, params.sync_settings.get_string("language"));
  if (!rom) {
    rom = find(params, kEmuTos, "us");
    if (rom && params.message) {
      params.message("EmuTOS has no version in this language: the English one runs.");
    }
  }
  return std::move(rom).value_or(std::vector<std::uint8_t>{});
}

std::vector<std::uint8_t> load_rom(const emu::CoreCreateParams& params) {
  if (params.firmware) {
    const auto& version = params.sync_settings.get_string("rom");
    if (version != kEmuTos) {
      if (auto rom = find(params, version, params.sync_settings.get_string("language"))) {
        return std::move(*rom);
      }
    }
    if (auto rom = load_emutos(params); !rom.empty()) {
      if (version != kEmuTos && params.message) {
        params.message("Atari's TOS isn't here in this language: EmuTOS runs in its place.");
      }
      return rom;
    }
  }
  throw std::runtime_error("The selected Atari TOS ROM is unavailable. Check the version and language.");
}

void add_languages(emu::SettingsSchema& schema) {
  std::vector<emu::SettingOption> options;
  for (const auto& language : kLanguages) {
    options.push_back({language.id, language.name});
  }
  schema.add_enum("language", "Language", "Choose a regional TOS image.", "us", std::move(options));
}

std::uint8_t language_number(std::string_view language) {
  for (const auto& entry : kLanguages) {
    if (language == entry.id) {
      return entry.number;
    }
  }
  return 0;
}

} // namespace vitrine::cores::atari030
