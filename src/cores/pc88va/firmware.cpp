// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pc88va/firmware.h"

#include <stdexcept>
#include <string>

namespace vitrine::cores::pc88va {
namespace {

constexpr std::size_t kLowBank = 0x10000;
constexpr std::size_t kLowBanks = 16;

// Empty if it isn't there.
std::vector<std::uint8_t> find(const emu::CoreCreateParams& params, std::string_view id, std::size_t size) {
  if (params.firmware) {
    if (auto bytes = params.firmware(id); bytes && bytes->size() == size) {
      return std::move(*bytes);
    }
  }
  return {};
}

std::vector<std::uint8_t> load(const emu::CoreCreateParams& params, std::string_view id, std::size_t size) {
  std::vector<std::uint8_t> bytes = find(params, id, size);
  if (bytes.empty()) {
    for (const emu::FirmwareRequirement& file : firmware_files()) {
      if (file.id == id) {
        throw std::runtime_error("The PC-88VA needs its " + file.description + ".");
      }
    }
    throw std::runtime_error("The PC-88VA's ROMs are missing.");
  }
  return bytes;
}

} // namespace

std::span<const emu::FirmwareRequirement> firmware_files() {
  // The hashes are MAME's (pc88va.cpp).
  static const std::vector<emu::FirmwareRequirement> kFiles{
      {"pc88va.va2.rom00",
       "PC-88VA2's ROM 0 (varom00_va2.rom)",
       true,
       {{"bcaea28c58816602ca1e8290f534360f1ca03fe8", 524288, "varom00_va2.rom"}}},
      {"pc88va.va2.rom08",
       "PC-88VA2's ROM 0, upper banks (varom08_va2.rom)",
       true,
       {{"47e5f89f8b0ce18ff8d5d7b7aef8ca0a2a8e3345", 131072, "varom08_va2.rom"}}},
      {"pc88va.va2.rom1",
       "PC-88VA2's ROM 1 (varom1_va2.rom)",
       true,
       {{"dd4f4521bfbb068f15ab3bcdb8d47c7d82b9d1d4", 131072, "varom1_va2.rom"}}},
      {"pc88va.va2.font",
       "PC-88VA2's characters (vafont_va2.rom)",
       true,
       {{"a0227d1fbc2da5db4b46d8d2c7e7a9ac2d91379f", 327680, "vafont_va2.rom"}}},
      {"pc88va.va2.dictionary",
       "PC-88VA2's dictionary (vadic_va2.rom)",
       true,
       {{"3665db538598abb45d9dfe636423e6728a812b12", 524288, "vadic_va2.rom"}}},
      {"pc88va.va.rom00",
       "PC-88VA's ROM 0 (varom00.rom)",
       false,
       {{"1266ba969959ff25433ecc900a2caced26ef1a9e", 524288, "varom00.rom"}}},
      {"pc88va.va.rom08",
       "PC-88VA's ROM 0, upper banks (varom08.rom)",
       false,
       {{"7e6591cd465cbb35d6d3446c5a83b46d30fafe95", 131072, "varom08.rom"}}},
      {"pc88va.va.rom1",
       "PC-88VA's ROM 1 (varom1.rom)",
       false,
       {{"54536dc03238b4668c8bb76337efade001ec7826", 131072, "varom1.rom"}}},
      {"pc88va.va.font",
       "PC-88VA's characters (vafont.rom)",
       false,
       {{"196b3d5b7407cb4f286ffe5c1e34ebb1f6905a8c", 327680, "vafont.rom"}}},
      {"pc88va.va.dictionary",
       "PC-88VA's dictionary (vadic.rom)",
       false,
       {{"5ba1f3578d0aaacdaf7194a80e6d520c81ae55fb", 524288, "vadic.rom"}}},
      // The machine's own, vasubsys.rom, has not been found: its hash is from MAME's list. The PC-8801MA's, whose unit is
      // the same, stands in for it (Disks adds the one command that it lacks).
      {"pc88va.disk_unit",
       "Disk unit ROM (vasubsys.rom, or the PC-8801MA's pc80s31k_ma_disk.rom)",
       true,
       {{"a9375aa480f85e1422a0e1385acb0ea170c5c2e0", 8192, "vasubsys.rom"},
        {"79e9c0786a14142f7a83690bf41fb4f60c5c1004", 8192, "pc80s31k_ma_disk.rom"}}},
      {"pc88va.rhythm",
       "YM2608's rhythm ROM (ym2608_ym2608_adpcm_rom.bin)",
       false,
       {{"50b6c3e288eaa12ad275d4f323267bb72b0445df", 8192, "ym2608_ym2608_adpcm_rom.bin"}}},
  };
  return kFiles;
}

RomSet load_roms(std::string_view model, const emu::CoreCreateParams& params) {
  const std::string prefix = "pc88va." + std::string(model) + ".";
  RomSet roms;
  roms.low = load(params, prefix + "rom00", 0x80000);
  const auto upper = load(params, prefix + "rom08", 0x20000);
  roms.low.insert(roms.low.end(), upper.begin(), upper.end());
  roms.low.resize(kLowBank * kLowBanks, 0xFF);
  roms.high = load(params, prefix + "rom1", 0x20000);
  roms.font = load(params, prefix + "font", 0x50000);
  roms.dictionary = load(params, prefix + "dictionary", 0x80000);
  roms.disk_unit = load(params, "pc88va.disk_unit", 0x2000);
  roms.rhythm = find(params, "pc88va.rhythm", 0x2000);
  return roms;
}

} // namespace vitrine::cores::pc88va
