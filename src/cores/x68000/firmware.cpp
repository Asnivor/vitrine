// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/x68000/firmware.h"

#include "emu/midi_module.h"

#include <stdexcept>
#include <string>

namespace vitrine::cores::x68000 {
namespace {

std::vector<std::uint8_t> load(const emu::CoreCreateParams& params, const char* id, std::size_t size) {
  if (params.firmware) {
    if (auto bytes = params.firmware(id); bytes && bytes->size() == size) {
      return std::move(*bytes);
    }
  }
  for (const emu::FirmwareRequirement& file : firmware_files()) {
    if (file.id == id) {
      throw std::runtime_error("The X68000 needs its " + std::string(file.description) + ".");
    }
  }
  throw std::runtime_error("The X68000's ROMs are missing.");
}

} // namespace

Model model_from(std::string_view name) {
  return name == "super" ? Model::Super : name == "xvi" ? Model::Xvi : name == "x68030" ? Model::X68030 : Model::X68000;
}

std::span<const emu::FirmwareRequirement> firmware_files() {
  // The hashes are MAME's (src/mame/sharp/x68k.cpp).
  static const auto kFiles = emu::with_midi_module_firmware({
      {"x68000.characters",
       "character generator ROM (cgrom.dat)",
       true,
       {{"8d72c5b4d63bb14c5dbdac495244d659aa1498b6", 786432, "cgrom.dat"}}},
      {"x68000.ipl",
       "IPL ROM 1.0 (iplrom.dat)",
       true,
       {{"0ed038ed2133b9f78c6e37256807424e0d927560", 131072, "iplrom.dat"}}},
      {"x68000.ipl-scsi",
       "SUPER's and XVI's IPL ROM 1.1 (iplromxv.dat)",
       false,
       {{"e33cdcdb69cd257b0b211ef46e7a8b144637db57", 131072, "iplromxv.dat"}}},
      {"x68000.scsi-super",
       "SUPER's SCSI ROM (scsiinsu.bin)",
       false,
       {{"15a17798839a3f7f361119205aebc301c2df5967", 8192, "scsiinsu.bin"}}},
      {"x68000.scsi-xvi",
       "XVI's SCSI ROM (scsiinco.bin)",
       false,
       {{"101a9bba8ea4bb90965c144bcfd7182f889ab958", 8192, "scsiinco.bin"}}},
      {"x68000.ipl-x68030",
       "X68030's IPL ROM 1.3 (iplrom30.dat)",
       false,
       {{"239e9124568c862c31d9ec0605e32373ea74b86a", 131072, "iplrom30.dat"}}},
      // The lower half of the machine's ROM, read from an X68030 and an X68030 Compact, which agree. MAME's
      // scsiinrom.dat isn't a dump: an emulator made it.
      {"x68000.rom-x68030",
       "X68030's SCSI and Human68k ROM (rom30.dat)",
       false,
       {{"80419ca72ff027fab29f0760f38b05905dd2fcae", 131072, "rom30.dat"}}},
  });
  return kFiles;
}

RomSet load_roms(Model model, const emu::CoreCreateParams& params) {
  RomSet roms;
  roms.characters = load(params, "x68000.characters", 786432);
  if (model == Model::X68030) {
    roms.ipl = load(params, "x68000.ipl-x68030", 131072);
    roms.scsi = load(params, "x68000.rom-x68030", 131072);
    return roms;
  }
  // 1.1 (January 1991) came with the SCSI machines: its default static RAM starts from their SCSI ROM, and 1.0's can't.
  roms.ipl = load(params, model == Model::X68000 ? "x68000.ipl" : "x68000.ipl-scsi", 131072);
  if (model != Model::X68000) {
    roms.scsi = load(params, model == Model::Xvi ? "x68000.scsi-xvi" : "x68000.scsi-super", 8192);
  }
  return roms;
}

} // namespace vitrine::cores::x68000
