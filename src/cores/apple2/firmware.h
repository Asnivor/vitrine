// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <algorithm>
#include <array>
#include <stdexcept>

namespace vitrine::cores::apple2 {

enum class Model { II, Plus, IIe, Enhanced, IIc };
inline Model model(std::string_view key) {
  if (key == "II")
    return Model::II;
  if (key == "II+")
    return Model::Plus;
  if (key == "IIe")
    return Model::IIe;
  if (key == "IIc")
    return Model::IIc;
  return Model::Enhanced;
}

struct Rom {
  const char* id;
  const char* file;
  const char* sha1;
  std::size_t size;
};

inline constexpr Rom kInteger[] = {
    {"integer_e0", "apple2_341-0001-00.e0", "bf32195efcb34b694c893c2d342321ec3a24b98f", 2048},
    {"integer_e8", "apple2_341-0002-00.e8", "9767d92d04fc65c626223f25564cca31f5248980", 2048},
    {"integer_f0", "apple2_341-0003-00.f0", "f268022da555e4c809ca1ae9e5d2f00b388ff61c", 2048},
    {"monitor", "apple2_341-0004-00.f8", "52a18bd578a4694420009cad7a7a5779a8c00226", 2048},
};
inline constexpr Rom kApplesoft[] = {
    {"applesoft_d0", "apple2_apple2jp_341-0011.d0", "0287ebcef2c1ce11dc71be15a99d2d7e0e128b1e", 2048},
    {"applesoft_d8", "apple2_apple2jp_341-0012.d8", "a75ce5aab6401355bf1ab01b04e4946a424879b5", 2048},
    {"applesoft_e0", "apple2_apple2jp_341-0013.e0", "8d82a1da63224859bd619005fab62c4714b25dd7", 2048},
    {"applesoft_e8", "apple2_apple2jp_341-0014.e8", "37501be96d36d041667c15d63e0c1eff2f7dd4e9", 2048},
    {"applesoft_f0", "apple2_apple2jp_341-0015.f0", "e6bf91ed28464f42b807f798fc6422e5948bf581", 2048},
    {"autostart", "apple2_341-0020-00.f8", "a28852ff997b4790e53d8d0352112c4b1a395098", 2048},
};
inline constexpr Rom kIIe[] = {
    {"iie_cd", "apple2e_342-0135-b.64", "523838c19c79f481fa02df56856da1ec3816d16e", 8192},
    {"iie_ef", "apple2e_342-0134-a.64", "8895a4b703f2184b673078f411f4089889b61c54", 8192},
};
inline constexpr Rom kEnhanced[] = {
    {"enhanced_cd", "apple2e_apple2ee_342-0304-a.e10", "3aecc56a26134df51e65e17f33ae80c1f1ac93e6", 8192},
    {"enhanced_ef", "apple2e_apple2ee_342-0303-a.e8", "afb09bb96038232dc757d40c0605623cae38088e", 8192},
};
inline constexpr Rom kIIc[] = {
    {"iic_255", "apple2c_a2c.128", "1a9b8aca5e32bb702ddb7791daddd60a89655729", 16384},
    {"iic_0", "apple2c_apple2c0_3420033a.256", "10767e96cc17bad0970afda3a4146564e6272ba1", 32768},
    {"iic_3", "apple2c_apple2c3_342-0445-a.256", "5338d9baa7ae202457b6500fde5883dbdc86e5d3", 32768},
    {"iic_4", "apple2c_apple2c4_3410445b.256", "015061597c4cda7755aeb88b735994ffd2f235ca", 32768},
};
inline constexpr Rom kCharacter[] = {
    {"character", "apple2_a2.chr", "f9d312f128c9557d9d6ac03bfad6c3ddf83e5659", 2048},
    {"iie_character", "apple2e_342-0133-a.chr", "7060de104046736529c1e8a687a0dd7b84f8c51b", 4096},
    {"enhanced_character", "apple2e_apple2ee_342-0265-a.chr", "b2b5d87f52693817fc747df087a4aa1ddcdb1f10", 4096},
};
inline constexpr Rom kKeyboard[] = {
    {"iie_keyboard", "apple2e_342-0132-c.e12", "12a2e718f5f4acd69b6c33a45a4a940b1440a481", 2048},
    {"enhanced_keyboard", "apple2e_apple2ee_341-0132-d.e12", "8e14e85c645187504ec9d162b3ea614a0c421d32", 2048},
};
inline constexpr Rom kAid{"programmers_aid", "apple2_341-0016-00.d0", "c9a81d704dc2f0c3416c20f9c4ab71fedda937ed", 2048};
inline constexpr Rom kDisk{"disk2", "a2diskii_341-0027-a.p5", "d4181c9f046aafc3fb326b381baac809d9e38d16", 256};
inline constexpr Rom kSequencer{"disk2_sequencer", "a2diskii_341-0028-a.rom",
                                "e5c38009b679757b410809bc09a85008ab83212b", 256};

inline std::string firmware_id(const Rom& rom) { return std::string("apple2.") + rom.id; }

inline std::vector<std::uint8_t> load(const emu::CoreCreateParams& params, const Rom& rom, bool needed = true) {
  auto bytes = params.firmware ? params.firmware(firmware_id(rom)) : std::nullopt;
  if (bytes && bytes->size() == rom.size) {
    return std::move(*bytes);
  }
  if (needed) {
    throw std::runtime_error(std::string("Apple II requires ") + rom.file + " in the firmware manager.");
  }
  return {};
}

struct Firmware {
  std::vector<std::uint8_t> system, character, disk, sequencer;

  Firmware(const emu::CoreCreateParams& params, Model model) : system(0x4000, 0xff) {
    const auto install = [&](std::span<const Rom> chips, std::size_t offset) {
      for (const auto& chip : chips) {
        const auto part = load(params, chip);
        std::copy(part.begin(), part.end(), system.begin() + static_cast<std::ptrdiff_t>(offset));
        offset += part.size();
      }
    };
    switch (model) {
    case Model::II:
      install(kInteger, 0x2000);
      if (params.sync_settings.get_bool("programmers_aid")) {
        install(std::span(&kAid, 1), 0x1000);
      }
      break;
    case Model::Plus:
      install(kApplesoft, 0x1000);
      break;
    case Model::IIe:
      install(kIIe, 0);
      break;
    case Model::Enhanced:
      install(kEnhanced, 0);
      break;
    case Model::IIc: {
      const auto& rev = params.sync_settings.get_string("iic_rom");
      system = load(params, kIIc[rev == "255" ? 0 : rev == "0" ? 1 : rev == "3" ? 2 : 3]);
      break;
    }
    }
    character = load(params, kCharacter[model < Model::IIe ? 0 : model == Model::IIe ? 1 : 2]);
    if (model < Model::IIe) {
      // The II/II+'s character generator (a2.chr) holds each row with its leftmost dot in bit 6; the IIe's video
      // ROMs with it in bit 0, which the video draws first. The seven dots are turned round to match.
      for (auto& row : character) {
        std::uint8_t turned = 0;
        for (int bit = 0; bit < 7; ++bit) {
          turned = static_cast<std::uint8_t>(turned | (((row >> bit) & 1) << (6 - bit)));
        }
        row = static_cast<std::uint8_t>((row & 0x80) | turned);
      }
    }
    if (model != Model::IIc) {
      disk = load(params, kDisk, false);
      if (disk.empty() && params.message) {
        params.message("Disk II boot PROM is missing. Slot 6 firmware is unavailable.");
      }
      sequencer = load(params, kSequencer, false);
      if (sequencer.empty() && params.message) {
        params.message("Disk II sequencer PROM is missing. Disk timing is approximate.");
      }
    }
  }
};

} // namespace vitrine::cores::apple2
