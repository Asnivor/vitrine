// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/falcon030/firmware.h"

#include "cores/atari030/firmware.h"
#include "cores/shared/atari_tos_names.h"
#include "emu/midi_module.h"

#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace vitrine::cores::falcon030 {
namespace {
struct Dump {
  std::string_view version;
  const char* hash;
  const char* file;
};

// Checked against MAME's atarist.cpp, ROM_START(falcon30). Every language is in each of them.
constexpr Dump kDumps[] = {
    {"400", "aed6e21226544a5b5ea4eaa0fad4d4c31767cbe9", "tos400.bin"},
    {"401", "7157f6a8aff275cfbb5ea6aa8e788dda8a977e56", "tos401.bin"},
    {"402", "75de588f6bbc630fa9c814f738195da23b972cc6", "tos402.bin"},
    {"404", "27dcdb31b0951af99023b2fb8c370d8447ba6ebc", "tos404.bin"},
};
} // namespace

std::span<const emu::FirmwareRequirement> firmware_files() {
  static const auto kFiles = [] {
    std::vector<emu::FirmwareRequirement> files;
    atari030::add_shared_files(files);
    for (const auto& dump : kDumps) {
      files.push_back({std::string("falcon030.") + dump.file,
                       tos_name(dump.version, {}, atari030::kRomSize),
                       false,
                       {{dump.hash, atari030::kRomSize, dump.file}}});
    }
    return emu::with_midi_module_firmware(std::move(files));
  }();
  return kFiles;
}

std::vector<std::uint8_t> load_rom(const emu::CoreCreateParams& params) {
  if (params.firmware) {
    const auto& version = params.sync_settings.get_string("rom");
    for (const auto& dump : kDumps) {
      if (dump.version == version) {
        auto rom = params.firmware(std::string("falcon030.") + dump.file);
        if (rom && rom->size() == atari030::kRomSize) {
          return std::move(*rom);
        }
      }
    }
    if (auto rom = atari030::load_emutos(params); !rom.empty()) {
      if (version != "emutos" && params.message) {
        params.message("Atari's TOS isn't here: EmuTOS runs in its place.");
      }
      return rom;
    }
  }
  throw std::runtime_error("The selected Atari TOS ROM is unavailable. Check the version.");
}

} // namespace vitrine::cores::falcon030
