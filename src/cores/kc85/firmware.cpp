// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/kc85/firmware.h"

#include <array>
#include <vector>

namespace vitrine::cores::kc85 {

std::span<const emu::FirmwareRequirement> firmware() {
  static const std::vector<emu::FirmwareRequirement> kFirmware = {
      {"kc85.caos22",
       "CAOS 2.2 (KC 85/2, E000 page)",
       false,
       {{"568dd59bfad4c604ba36bc05b094fc598a642f85", 8192, "kc85_2_caos__e0.852"}}},
      {"kc85.hc900",
       "HC 900 CAOS (KC 85/2, E000 page)",
       false,
       {{"242a777788c774c5f764313361b1e0a65139ab32", 8192, "kc85_2_hc900.852"}}},
      {"kc85.caos31",
       "CAOS 3.1 (KC 85/3, E000 page)",
       false,
       {{"efd002fc9146116936e6e6be0366d2afca33c1ab", 8192, "kc85_3_caos__e0.853"}}},
      {"kc85.caos33",
       "CAOS 3.3 (KC 85/3, E000 page)",
       false,
       {{"20447d27c9aa41a1c7a3d6ad0699edb06a207aa6", 8192, "kc85_3_caos33.853"}}},
      {"kc85.caos34",
       "CAOS 3.4 (KC 85/3, E000 page)",
       false,
       {{"ee9f8e7427b9225ae2cecbcfb625d629ab6a601d", 8192, "kc85_3_caos34.853"}}},
      {"kc85.pi88ge",
       "OS PI/88 yellow/blue (KC 85/3, E000 page)",
       false,
       {{"b8373a44e4553197e3dd23008168d5214b878837", 8192, "kc85_3_pi88_ge.853"}}},
      {"kc85.pi88sw",
       "OS PI/88 black/white (KC 85/3, E000 page)",
       false,
       {{"9b5c068f10ff34bc3253f5b51abad51c8da9dd5d", 8192, "kc85_3_pi88_sw.853"}}},
      {"kc85.pi88ws",
       "OS PI/88 white/blue (KC 85/3, E000 page)",
       false,
       {{"b8b6f606b76bce9fb7fcd61a14120e5e026b6b6e", 8192, "kc85_3_pi88_ws.853"}}},
      {"kc85.basic",
       "BASIC ROM (KC 85/3 and KC 85/4, C000 page)",
       false,
       {{"c2e3af55c79e049e811607364f88c703b0285e2e", 8192, "kc85_3_basic_c0.853 / kc85_4_basic_c0.854"}}},
      {"kc85.caos42c",
       "CAOS 4.2 (KC 85/4, C000 page)",
       false,
       {{"774fc2496a59b77c7c392eb5aa46420e7722797e", 4096, "kc85_4_caos__c0.854"}}},
      {"kc85.caos42e",
       "CAOS 4.2 (KC 85/4, E000 page)",
       false,
       {{"4300f7ff813c1fb2d5c928dbbf1c9e1fe52a9577", 8192, "kc85_4_caos__e0.854"}}},
      {"kc85.caos41c",
       "CAOS 4.1 (KC 85/4, C000 page)",
       false,
       {{"acd998e3d9e8f592cd884aafc8ac4d291e40e097", 4096, "kc85_4_caos41c.854"}}},
      {"kc85.caos41e",
       "CAOS 4.1 (KC 85/4, E000 page)",
       false,
       {{"e19819fb477dcb742a13729a9bf5943d63abe863", 8192, "kc85_4_caos41e.854"}}},
      {"kc85.basic855",
       "BASIC ROM (KC 85/5, 32K, four banks)",
       false,
       {{"be2c68a5b461014c57e33a127c3ffb32b0ff2346", 32768, "kc85_5_basic_c0.855"}}},
      {"kc85.caos44c",
       "CAOS 4.4 (KC 85/5, C000 page)",
       false,
       {{"2cf8023ee71ca50b92f9f151b7519f59727d1c79", 8192, "kc85_5_caos__c0.855"}}},
      {"kc85.caos44e",
       "CAOS 4.4 (KC 85/5, E000 page)",
       false,
       {{"53ba4394d96e287ff8af01322af1e9879d4e77c4", 8192, "kc85_5_caos__e0.855"}}},
      {"kc85.caos43c",
       "CAOS 4.3 (KC 85/5, C000 page)",
       false,
       {{"5342be5104206d15e7471b094c7749a8a3d708ad", 8192, "kc85_5_caos43c.855"}}},
      {"kc85.caos43e",
       "CAOS 4.3 (KC 85/5, E000 page)",
       false,
       {{"521ac2fbded4148220f8af2d5a5ab99634364079", 8192, "kc85_5_caos43e.855"}}},
      {"kc85.d004",
       "D004 floppy disk interface ROM (d004v20.bin)",
       false,
       {{"66f476de78fb474d9ac61c6eaffce3354fd66776", 8192, "kc_d004_d004v20.bin"}}},
  };
  return kFirmware;
}

std::string_view default_bios(std::string_view model) {
  if (model == "kc85_2") {
    return "caos22";
  }
  if (model == "kc85_4") {
    return "caos42";
  }
  if (model == "kc85_5") {
    return "caos44";
  }
  return "caos31";
}

RomSet rom_set(std::string_view model, std::string_view bios) {
  if (bios.empty() || bios == "auto") {
    bios = default_bios(model);
  }
  RomSet set;
  if (model == "kc85_2") {
    if (bios == "hc900") {
      set.caos_e = "kc85.hc900";
    } else {
      set.caos_e = "kc85.caos22";
    }
    return set;
  }
  if (model == "kc85_3") {
    set.basic = "kc85.basic";
    if (bios == "caos33") {
      set.caos_e = "kc85.caos33";
    } else if (bios == "caos34") {
      set.caos_e = "kc85.caos34";
    } else if (bios == "pi88ge") {
      set.caos_e = "kc85.pi88ge";
    } else if (bios == "pi88sw") {
      set.caos_e = "kc85.pi88sw";
    } else if (bios == "pi88ws") {
      set.caos_e = "kc85.pi88ws";
    } else {
      set.caos_e = "kc85.caos31";
    }
    return set;
  }
  if (model == "kc85_4") {
    set.basic = "kc85.basic";
    if (bios == "caos41") {
      set.caos_c = "kc85.caos41c";
      set.caos_e = "kc85.caos41e";
    } else {
      set.caos_c = "kc85.caos42c";
      set.caos_e = "kc85.caos42e";
    }
    return set;
  }
  // KC 85/5
  set.basic = "kc85.basic855";
  if (bios == "caos43") {
    set.caos_c = "kc85.caos43c";
    set.caos_e = "kc85.caos43e";
  } else {
    set.caos_c = "kc85.caos44c";
    set.caos_e = "kc85.caos44e";
  }
  return set;
}

} // namespace vitrine::cores::kc85
