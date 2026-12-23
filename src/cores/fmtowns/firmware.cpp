// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/fmtowns/firmware.h"

#include <stdexcept>
#include <string>

namespace vitrine::cores::fmtowns {
namespace {

constexpr std::size_t kSystemBytes = 0x40000;
constexpr std::size_t kDosBytes = 0x80000;
constexpr std::size_t kDictionaryBytes = 0x80000;
constexpr std::size_t kFontBytes = 0x40000;
constexpr std::size_t kMartyBytes = 0x200000;

std::vector<std::uint8_t> load(const emu::CoreCreateParams& params, const std::string& id, std::size_t size) {
  if (params.firmware) {
    if (auto bytes = params.firmware(id); bytes && bytes->size() == size) {
      return std::move(*bytes);
    }
  }
  for (const emu::FirmwareRequirement& file : firmware_files()) {
    if (file.id == id) {
      throw std::runtime_error("The FM Towns needs its " + std::string(file.description) + ".");
    }
  }
  throw std::runtime_error("The FM Towns' ROMs are missing.");
}

std::vector<std::uint8_t> part(const std::vector<std::uint8_t>& rom, std::size_t first, std::size_t count) {
  const auto start = rom.begin() + static_cast<std::ptrdiff_t>(first);
  return {start, start + static_cast<std::ptrdiff_t>(count)};
}

// The console's two mask ROMs, as they are laid out (MAME src/mame/fujitsu/fmtowns.cpp).
RomSet load_marty(const emu::CoreCreateParams& params) {
  const auto first = load(params, "fmtowns.marty-1", kMartyBytes);
  const auto second = load(params, "fmtowns.marty-2", kMartyBytes);
  RomSet roms;
  roms.dos = part(first, 0, kDosBytes);
  roms.marty = part(first, kDosBytes, kMartyBytes - kDosBytes);
  const auto last = part(second, 0, 0x80000);
  roms.marty.insert(roms.marty.end(), last.begin(), last.end());
  roms.font20 = part(second, 0x80000, 0x80000);
  roms.dictionary = part(second, 0x100000, kDictionaryBytes);
  roms.font = part(second, 0x180000, kFontBytes);
  roms.system = part(second, 0x1C0000, kSystemBytes);
  return roms;
}

} // namespace

std::span<const emu::FirmwareRequirement> firmware_files() {
  // The hashes are MAME's (src/mame/fujitsu/fmtowns.cpp).
  static const std::vector<emu::FirmwareRequirement> kFiles{
      {"fmtowns.system",
       "model 1 and 2 system ROM (fmt_sys.rom)",
       true,
       {{"15d9cc705f3534fe97a2386e4d4848a1602cc534", kSystemBytes, "fmt_sys.rom"}}},
      {"fmtowns.dos",
       "model 1, 2 and HR DOS ROM (fmt_dos.rom)",
       true,
       {{"57fd146478226f7f215caf63154c763a6d52165e", kDosBytes, "fmt_dos.rom"}}},
      {"fmtowns.dictionary",
       "model 1 and 2 dictionary ROM (fmt_dic.rom)",
       true,
       {{"3959c4c6be540252cabea06847bcd408f1911cfb", kDictionaryBytes, "fmt_dic.rom"}}},
      {"fmtowns.font",
       "model 1 and 2 font ROM (fmt_fnt.rom)",
       true,
       {{"fa5f7a18060afa35678dcbdc3589a1455aba26dc", kFontBytes, "fmt_fnt.rom"}}},
      {"fmtowns.system-ux",
       "UX system ROM (fmt_sys_a.rom)",
       false,
       {{"be21404098b23465d24c4201a81c96ac01aff7ab", kSystemBytes, "fmt_sys_a.rom"}}},
      {"fmtowns.dos-ux",
       "UX DOS ROM (fmt_dos_a.rom)",
       false,
       {{"a7e97b25ff72b14121146137db8b45d6c66af2ae", kDosBytes, "fmt_dos_a.rom"}}},
      {"fmtowns.dictionary-2",
       "UX and HR dictionary ROM (fmt_dic.rom)",
       false,
       {{"7564020dba71deee27184824b84dbbbb7c72aa4e", kDictionaryBytes, "fmt_dic.rom"}}},
      {"fmtowns.font-2",
       "UX and HR font ROM (fmt_fnt.rom)",
       false,
       {{"a216482ea3162f348fcf77fea78e0b2e4288091a", kFontBytes, "fmt_fnt.rom"}}},
      {"fmtowns.system-hr",
       "HR system ROM (fmthr_sys.rom)",
       false,
       {{"a4ebf2e247a8e15a5f1ff003b657bbe3a67203d8", kSystemBytes, "fmthr_sys.rom"}}},
      {"fmtowns.marty-1",
       "Marty ROM 1 (mrom.m36)",
       false,
       {{"5721c5f9657c570638352fa9acac57fa8d0b94bd", kMartyBytes, "mrom.m36"}}},
      {"fmtowns.marty-2",
       "Marty ROM 2 (mrom.m37)",
       false,
       {{"e273b5fa618373bdf7536495cd53c8aac1cce9a5", kMartyBytes, "mrom.m37"}}},
  };
  return kFiles;
}

RomSet load_roms(const Model& model, const emu::CoreCreateParams& params) {
  if (model.marty) {
    return load_marty(params);
  }
  RomSet roms;
  if (model.name == "ux") {
    roms.system = load(params, "fmtowns.system-ux", kSystemBytes);
    roms.dos = load(params, "fmtowns.dos-ux", kDosBytes);
  } else if (model.name == "hr") {
    roms.system = load(params, "fmtowns.system-hr", kSystemBytes);
    roms.dos = load(params, "fmtowns.dos", kDosBytes);
  } else {
    roms.system = load(params, "fmtowns.system", kSystemBytes);
    roms.dos = load(params, "fmtowns.dos", kDosBytes);
    roms.dictionary = load(params, "fmtowns.dictionary", kDictionaryBytes);
    roms.font = load(params, "fmtowns.font", kFontBytes);
    return roms;
  }
  roms.dictionary = load(params, "fmtowns.dictionary-2", kDictionaryBytes);
  roms.font = load(params, "fmtowns.font-2", kFontBytes);
  return roms;
}

} // namespace vitrine::cores::fmtowns
