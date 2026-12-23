// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/firmware.h"

#include <optional>
#include <stdexcept>
#include <string>

namespace vitrine::cores::ibmpc {
namespace {

struct Part {
  std::uint32_t address;
  const char* id;
};

std::optional<std::vector<std::uint8_t>> find(const emu::CoreCreateParams& params, std::string_view id) {
  return params.firmware ? params.firmware(id) : std::nullopt;
}

std::vector<std::uint8_t> load(const emu::CoreCreateParams& params, std::string_view id) {
  if (auto bytes = find(params, id)) {
    return std::move(*bytes);
  }
  for (const emu::FirmwareRequirement& file : firmware_files()) {
    if (file.id == id) {
      throw std::runtime_error("The PC needs its " + file.description + ".");
    }
  }
  throw std::runtime_error("The PC's ROMs are missing.");
}

std::vector<Part> system_roms(Model model, const emu::SettingsValues& settings) {
  if (model == Model::kXt5160) {
    if (settings.get_string("bios_5160") == "1982") {
      return {{0xF0000, "ibmpc.5160-basic-1982"}, {0xF8000, "ibmpc.5160-bios-1982"}};
    }
    return {{0xF0000, "ibmpc.5160-basic-1986"}, {0xF8000, "ibmpc.5160-bios-1986"}};
  }
  const std::string& date = settings.get_string("bios_5150");
  std::vector<Part> parts;
  if (date == "1982") {
    parts = {{0xF6000, "ibmpc.5150-basic11-f6"},
             {0xF8000, "ibmpc.5150-basic11-f8"},
             {0xFA000, "ibmpc.5150-basic11-fa"},
             {0xFC000, "ibmpc.5150-basic11-fc"},
             {0xFE000, "ibmpc.5150-bios-1982"}};
  } else {
    parts = {{0xF6000, "ibmpc.5150-basic10-f6"},
             {0xF8000, "ibmpc.5150-basic10-f8"},
             {0xFA000, "ibmpc.5150-basic10-fa"},
             {0xFC000, "ibmpc.5150-basic10-fc"},
             {0xFE000, date == "1981-04" ? "ibmpc.5150-bios-1981-04" : "ibmpc.5150-bios-1981-10"}};
  }
  return parts;
}

} // namespace

Model model_from(std::string_view name) { return name == "5160" ? Model::kXt5160 : Model::kPc5150; }

std::span<const emu::FirmwareRequirement> firmware_files() {
  // The hashes are MAME's (src/mame/pc/ibmpc.cpp and src/devices/bus/isa).
  static const std::vector<emu::FirmwareRequirement> kFiles{
      {"ibmpc.characters",
       "display adapters' character generator (5788005)",
       true,
       {{"c2a8b10808bf51a3c123ba3eb1e9dd608231916f", 8192, "5788005.u33"}}},
      {"ibmpc.5150-bios-1982",
       "PC BIOS of 27 October 1982 (1501476)",
       true,
       {{"40fce6a94dda4328a8b608c7ae2f39d1dc688af4", 8192, "1501476.u33"}}},
      {"ibmpc.5150-basic11-f6",
       "PC BASIC C1.1, first ROM (5000019)",
       true,
       {{"64769b7a8b60ffeefa04e4afbec778069a2840c9", 8192, "5000019.u29"}}},
      {"ibmpc.5150-basic11-f8",
       "PC BASIC C1.1, second ROM (5000021)",
       true,
       {{"082ae803994048e225150f771794ca305f73d731", 8192, "5000021.u30"}}},
      {"ibmpc.5150-basic11-fa",
       "PC BASIC C1.1, third ROM (5000022)",
       true,
       {{"c9e0529470edf04da093bb8c8ae2536c688c1a74", 8192, "5000022.u31"}}},
      {"ibmpc.5150-basic11-fc",
       "PC BASIC C1.1, fourth ROM (5000023)",
       true,
       {{"5134dd64721cbf093d059ee5d3fd09c7f86604c7", 8192, "5000023.u32"}}},
      {"ibmpc.5150-bios-1981-10",
       "PC BIOS of 19 October 1981 (5700671)",
       false,
       {{"bdb06f846c4768f39eeff7e16b6dbff8cd2117d2", 8192, "5700671.u33"}}},
      {"ibmpc.5150-bios-1981-04",
       "PC BIOS of 24 April 1981 (5700051)",
       false,
       {{"f046058faa016ad13aed5a082a45b21dea43d346", 8192, "5700051.u33"}}},
      {"ibmpc.5150-basic10-f6",
       "PC BASIC C1.0, first ROM (5700019)",
       false,
       {{"7a5db95370194c73b7921f2d69267268c69d2511", 8192, "5700019.u29"}}},
      {"ibmpc.5150-basic10-f8",
       "PC BASIC C1.0, second ROM (5700027)",
       false,
       {{"ca2f126ba69c1613b7b5a4137d8d8cf1db36a8e6", 8192, "5700027.u30"}}},
      {"ibmpc.5150-basic10-fa",
       "PC BASIC C1.0, third ROM (5700035)",
       false,
       {{"89af8138185938c3da3386f97d3b0549a51de5ef", 8192, "5700035.u31"}}},
      {"ibmpc.5150-basic10-fc",
       "PC BASIC C1.0, fourth ROM (5700043)",
       false,
       {{"22fe58bc853ffd393d5e2f98defda7456924b04f", 8192, "5700043.u32"}}},
      {"ibmpc.5160-bios-1982",
       "XT BIOS of 8 November 1982, with part of BASIC (1501512)",
       false,
       {{"6bac726d8d033491d52507278aa388ec04cf8b7e", 32768, "1501512.u18"}}},
      {"ibmpc.5160-basic-1982",
       "XT BASIC of 1982 (5000027)",
       false,
       {{"2aa781a698a21c332398d9bc8503d4f580df0a05", 32768, "5000027.u19"}}},
      {"ibmpc.5160-bios-1986",
       "XT BIOS of 9 May 1986, with part of BASIC (62X0890)",
       false,
       {{"daa61762d3afdd7262e34edf1a3d2df9a05bcebb", 32768, "62x0890.u18"}}},
      {"ibmpc.5160-basic-1986",
       "XT BASIC of 1986 (68X4370)",
       false,
       {{"045e27a70407d89b7956ecae4d275bd2f6b0f8e2", 32768, "68x4370.u19"}}},
      {"ibmpc.fixed-disk-wd",
       "Western Digital WD1002A-WX1's Super BIOS",
       false,
       {{"601d7ceab282394ebab50763c267e915a6a2166a", 8192, "wdbios.rom"}}},
  };
  return kFiles;
}

RomSet load_roms(Model model, const emu::CoreCreateParams& params) {
  RomSet roms;
  roms.characters = load(params, "ibmpc.characters");
  for (const Part& part : system_roms(model, params.sync_settings)) {
    roms.images.push_back({part.address, load(params, part.id)});
  }
  if (params.sync_settings.get_string("hard_disk") == "wd1002") {
    roms.images.push_back({0xC8000, load(params, "ibmpc.fixed-disk-wd")});
  }
  return roms;
}

} // namespace vitrine::cores::ibmpc
