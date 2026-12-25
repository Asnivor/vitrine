// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <algorithm>
#include <array>
#include <stdexcept>

namespace vitrine::cores::apple2 {

// In order: the Pravetz 82 and 8M are II+ machines, so everything before the IIe is one.
// The Laser 128s, compatible with the IIc, come after it.
enum class Model { II, Plus, Pravetz82, Pravetz8M, IIe, Enhanced, IIc, Laser128, Laser128Ex, Laser128Ex2 };
inline bool is_laser(Model model) { return model >= Model::Laser128; }
// Made as the IIc is, with its ports and a disk drive built in, and no cassette.
inline bool is_compact(Model model) { return model >= Model::IIc; }
inline bool is_pravetz(Model model) { return model == Model::Pravetz82 || model == Model::Pravetz8M; }
inline Model model(std::string_view key) {
  if (key == "II")
    return Model::II;
  if (key == "II+")
    return Model::Plus;
  if (key == "Pravetz82")
    return Model::Pravetz82;
  if (key == "Pravetz8M")
    return Model::Pravetz8M;
  if (key == "IIe")
    return Model::IIe;
  if (key == "IIc")
    return Model::IIc;
  if (key == "Laser128")
    return Model::Laser128;
  if (key == "Laser128EX")
    return Model::Laser128Ex;
  if (key == "Laser128EX2")
    return Model::Laser128Ex2;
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
// The Pravetz 82 and 8M have Applesoft's first four chips unchanged but for one on the 8M, and their own last two:
// the banner in Cyrillic, codes &E0-&FF let through from the keyboard, and the 8M's cassette routines moved to &F5CB
// to make room for its handling of the Cyrillic letters.
inline constexpr Rom kPravetz[] = {
    {"pravetz_f0", "apple2_prav82_pravetz82.f0", "ce6e42e6c9a6c98e92522af7a6090cd04c56c778", 2048},
    {"pravetz82_f8", "apple2_prav82_pravetz82.f8", "db30bedec98305e31a14acb9e2a92be1c4853807", 2048},
    {"pravetz8m_d8", "apple2_prav8m_pravetz8m.d8", "f7b1457b48fe6974c4de7e976df3a8fca6b7b661", 2048},
    {"pravetz8m_f8", "apple2_prav8m_pravetz8m.f8", "f6c0817ce37d2e2c43f482c339acaede0a73359b", 2048},
};
inline constexpr Rom kPravetzCharacter[] = {
    {"pravetz82_character", "pravetz82_chr.bin", "b2074675d1890b5d1f0a14ed1758665f190ea3c7", 2048},
    {"pravetz8m_character", "pravetz8m_chr.bin", "4db7544e049bc7aeab4b4da2f8ef9fbeb3ceff24", 8192},
};
// The later Pravetz 8C's character generator, whose Cyrillic letters stand in when the machine's own is missing.
inline constexpr Rom kPravetz8cCharacter{"pravetz8c_character", "apple2e_prav8c_charrom.d20",
                                         "934603a441c631bd841ea0d2ff39525474461e47", 8192};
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
// VTech's 32K: the system's 16K, then the ports'. The first five are of the first hardware, which hasn't the memory
// expansion and has its keyboard's encoder in place of the 8048.
struct LaserRom {
  const char* key;
  Model model;
  bool first;
  Rom rom;
};
inline constexpr std::size_t kLaserRomSize = 0x8000;
inline constexpr LaserRom kLaser[] = {
    {"860801", Model::Laser128, true,
     {"laser128_860801", "laser 128 860801.bin", "ec163bb6e7e07cb256e0ed0f8d148cf85313e9f9", kLaserRomSize}},
    {"860915", Model::Laser128, true,
     {"laser128_860915", "laser 128 860915.bin", "8fae95776c3d8a581c621cd258e118b8dfdb0cfd", kLaserRomSize}},
    {"2.9", Model::Laser128, true,
     {"laser128_29", "laser 128 v2.9 870203.bin", "d7be7ba05725111354e4bdbaaef620a2a8ea65f7", kLaserRomSize}},
    {"3.0", Model::Laser128, true,
     {"laser128_30", "laser 128 v3.0 870320.bin", "087e992548c2e9849d4262a0eb505548f846c7f5", kLaserRomSize}},
    {"3.3", Model::Laser128, true,
     {"laser128_33", "laser 128 v3.3 871212.bin", "4e7195b941c51ba83d5ef16e1f78e3f62bccd8cd", kLaserRomSize}},
    {"4.1", Model::Laser128, false,
     {"laser128_41", "laser 128 v4.1 870724.bin", "f6dba711f0d727f1d13b0256f10ba62bde6d7f5b", kLaserRomSize}},
    {"4.2", Model::Laser128, false,
     {"laser128_42", "laser 128 v4.2 870917.bin", "cbd2f45c923725bfd57f8548e65cc80b13bc18da", kLaserRomSize}},
    {"4.3", Model::Laser128, false,
     {"laser128_43", "laser 128 v4.3 871222.bin", "3232f7036a68b996fd4126d5e19e855c4d5c64df", kLaserRomSize}},
    {"4.5", Model::Laser128Ex, false,
     {"laser128ex_45", "laser 128ex v4.5 880301.bin", "8bd5f82a501b1cf9d988c7207da81e514ca254b0", kLaserRomSize}},
    {"6.0", Model::Laser128Ex, false,
     {"laser128ex_60", "laser 128ex v6.0 890214.bin", "64063485fc7bb8c169a84536aad10b5e3cb775a8", kLaserRomSize}},
    {"6.1", Model::Laser128Ex2, false,
     {"laser128ex2_61", "laser 128ex2 rom version 6.1.bin", "125754c1bd777d4c510f5239b96178c6f2e3236b",
      kLaserRomSize}},
};
inline constexpr Rom kLaserCharacter{"laser128_character", "laser 128 video rom vt27-0706-0.bin",
                                     "693a0a66191465825b8f7b5e746b463f3000e9cc", 8192};
inline constexpr Rom kLaserKeyboard{"laser128_keyboard", "p8048ah-1114_27-0703-00-00.bin",
                                    "db6e59e3414b535f32d1a719273f6cc9859c05fd", 1024};
// The one chosen, or the model's latest.
inline const LaserRom& laser_rom(Model model, std::string_view key) {
  const LaserRom* latest = nullptr;
  for (const auto& rom : kLaser) {
    if (rom.model == model) {
      latest = &rom;
      if (key == rom.key) {
        break;
      }
    }
  }
  return *latest;
}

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

// The II's character generator (a2.chr) holds each row with its leftmost dot in bit 6; the IIe's video ROMs with it in
// bit 0, which the video draws first. The seven dots are turned round to match.
inline void turn_rows(std::span<std::uint8_t> character) {
  for (auto& row : character) {
    std::uint8_t turned = 0;
    for (int bit = 0; bit < 7; ++bit) {
      turned = static_cast<std::uint8_t>(turned | (((row >> bit) & 1) << (6 - bit)));
    }
    row = static_cast<std::uint8_t>((row & 0x80) | turned);
  }
}

// A character set for a Pravetz whose own ROM is missing: the II's characters for all 256 codes, with the 8C's Cyrillic
// capitals at &E0-&FF in the order of KOI-7. The 82 has Yu, Sha, Shcha and Che at &C0, &DB, &DD and &DE and the signs
// they displace 32 codes up, as AppleWin's character set and key codes for that model have them.
inline std::vector<std::uint8_t> pravetz_character_set(Model model, std::span<const std::uint8_t> latin,
                                                       std::span<const std::uint8_t> cyrillic) {
  std::vector<std::uint8_t> set(256 * 8);
  for (std::size_t code = 0; code < 256; ++code) {
    const std::size_t low = code & 0x1F;
    const bool swapped = model == Model::Pravetz82 && (low == 0 || low == 0x1B || low == 0x1D || low == 0x1E);
    const bool letter = !cyrillic.empty() && code >= 0xC0 && (code >= 0xE0) != swapped;
    for (std::size_t row = 0; row < 8; ++row) {
      // (the 8C's glyphs are in the IIe's form: dark dots set)
      set[code * 8 + row] = letter ? static_cast<std::uint8_t>(~cyrillic[(code | 0xE0) * 8 + row] & 0x7F)
                                   : latin[(low | (code >= 0xC0 ? 0 : code & 0x20)) * 8 + row];
    }
  }
  return set;
}

struct Firmware {
  std::vector<std::uint8_t> system, character, disk, sequencer, keyboard;
  bool first_laser = false;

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
    case Model::Pravetz82:
    case Model::Pravetz8M:
      install(kApplesoft, 0x1000);
      install(std::span(kPravetz).first(1), 0x3000);
      if (model == Model::Pravetz82) {
        install(std::span(kPravetz).subspan(1, 1), 0x3800);
      } else {
        install(std::span(kPravetz).subspan(2, 1), 0x1800);
        install(std::span(kPravetz).subspan(3, 1), 0x3800);
      }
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
    case Model::Laser128:
    case Model::Laser128Ex:
    case Model::Laser128Ex2:
      load_laser(params, model);
      return;
    }
    character = load(params, kCharacter[model < Model::IIe ? 0 : model == Model::IIe ? 1 : 2]);
    if (model < Model::IIe) {
      turn_rows(character);
    }
    if (is_pravetz(model)) {
      auto own = load(params, kPravetzCharacter[model == Model::Pravetz82 ? 0 : 1], false);
      if (own.empty()) {
        const auto later = load(params, kPravetz8cCharacter, false);
        if (params.message) {
          params.message(later.empty() ? "The Pravetz character ROM is missing. Cyrillic letters show as Latin."
                                       : "The Pravetz character ROM is missing. The Pravetz 8C's letters stand in.");
        }
        character = pravetz_character_set(model, character, later);
      } else {
        turn_rows(own);
        character = std::move(own);
      }
    }
    if (!is_compact(model)) {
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

private:
  void load_laser(const emu::CoreCreateParams& params, Model model) {
    const auto& chosen = laser_rom(model, params.sync_settings.get_string("laser_rom"));
    system = load(params, chosen.rom);
    first_laser = chosen.first;
    // Two character sets, French and then American, with the lit dots set where Apple's ROM has them clear.
    const auto sets = load(params, kLaserCharacter);
    constexpr std::size_t kSetSize = 0x800;
    const bool french = params.sync_settings.get_string("laser_characters") == "French";
    const auto set = std::span(sets).subspan(french ? 0 : kSetSize, kSetSize);
    character.resize(kSetSize);
    std::ranges::transform(set, character.begin(), [](std::uint8_t row) { return static_cast<std::uint8_t>(~row); });
    if (!first_laser) {
      keyboard = load(params, kLaserKeyboard, false);
      if (keyboard.empty() && params.message) {
        params.message("The Laser 128's keyboard ROM is missing. The Apple IIe's keyboard stands in.");
      }
    }
  }
};

} // namespace vitrine::cores::apple2
