// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/apple2gs/firmware.h"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace vitrine::cores::apple2gs {

namespace {

struct Rom {
  const char* id;
  const char* file;
  const char* description;
  const char* sha1;
  std::size_t size;
};

constexpr Rom kRom00 = {"apple2gs.rom00", "342-0077-a", "Apple IIGS ROM 00", "ff0c245dd0732ec4413a934fd80efc2defd8a8e3",
                        0x20000};
constexpr Rom kRom01 = {"apple2gs.rom01", "342-0077-b", "Apple IIGS ROM 01", "e4fc7560b69d062cb2da5b1ffbe11cd1ca03cc37",
                        0x20000};
constexpr Rom kRom03Low = {"apple2gs.rom03.fc", "341-0728", "Apple IIGS ROM 03, banks $FC-$FD",
                           "c0f4704233ead14cb8e1e8a68fbd7063c56afd27", 0x20000};
constexpr Rom kRom03High = {"apple2gs.rom03.fe", "341-0748", "Apple IIGS ROM 03, banks $FE-$FF",
                            "c70576869deec92ca82c78438b1d5c686eac7480", 0x20000};
constexpr Rom kKeyboard01 = {"apple2gs.adb01", "341s0345.bin", "Apple IIGS ADB microcontroller (ROM 00 and 01)",
                             "97e421f5247c00a0ca34cd08b6209df573101480", 0xC00};
constexpr Rom kKeyboard03 = {"apple2gs.adb03", "341s0632-2.bin", "Apple IIGS ADB microcontroller (ROM 03)",
                             "141d18c36a617ab9dce668445440d34354be0672", 0x1000};
constexpr Rom kCharacters = {"apple2gs.characters", "344s0047.bin", "Mega II characters, eight languages",
                             "5a5a77c8ec45632aea1a57cd9c9257f7f6e44668", 0x4000};
constexpr Rom kCharactersUs = {"apple2gs.characters.us", "apple2gs.chr", "Mega II characters, US only",
                               "34e2443e2ef960a36c047a09ed5a93f471797f89", 0x1000};

std::vector<std::uint8_t> load(const emu::CoreCreateParams& params, const Rom& rom, bool needed = true) {
  auto bytes = params.firmware ? params.firmware(rom.id) : std::nullopt;
  if (bytes && bytes->size() == rom.size) {
    return std::move(*bytes);
  }
  if (needed) {
    throw std::runtime_error(std::string("The Apple IIGS needs ") + rom.file + " (" + rom.description +
                             ") in the firmware manager.");
  }
  return {};
}

} // namespace

std::span<const emu::FirmwareRequirement> firmware_requirements() {
  static const auto requirements = [] {
    std::vector<emu::FirmwareRequirement> list;
    for (const Rom& rom :
         {kRom00, kRom01, kRom03Low, kRom03High, kKeyboard01, kKeyboard03, kCharacters, kCharactersUs}) {
      list.push_back({rom.id, rom.description, false, {{rom.sha1, rom.size, rom.file}}});
    }
    return list;
  }();
  return requirements;
}

std::vector<std::uint8_t> system_rom(Model model, std::span<const std::vector<std::uint8_t>> files) {
  std::vector<std::uint8_t> rom(0x40000, 0xFF);
  if (model != Model::Rom03) {
    std::ranges::copy(files[0], rom.begin() + 0x20000);
    return rom;
  }
  std::ranges::copy(files[0], rom.begin());
  // The second chip's address line 16 is wired the other way round: its first half is bank $FF.
  std::copy_n(files[1].begin(), 0x10000, rom.begin() + 0x30000);
  std::copy_n(files[1].begin() + 0x10000, 0x10000, rom.begin() + 0x20000);
  return rom;
}

std::vector<std::uint8_t> character_sets(std::vector<std::uint8_t> file) {
  if (file.size() == kCharactersUs.size) { // the primary set comes first, and the alternate has every character of it
    file.erase(file.begin(), file.begin() + 0x800);
  }
  if (file[0xA0 * 8] != 0) { // a space with its dots set: the file has them dark
    for (auto& row : file) {
      row ^= 0x7F;
    }
  }
  return file;
}

Roms load_roms(const emu::CoreCreateParams& params, Model model) {
  Roms roms;
  std::vector<std::vector<std::uint8_t>> files;
  if (model == Model::Rom03) {
    files.push_back(load(params, kRom03Low));
    files.push_back(load(params, kRom03High));
  } else {
    files.push_back(load(params, model == Model::Rom00 ? kRom00 : kRom01));
  }
  roms.system = system_rom(model, files);
  roms.keyboard = load(params, model == Model::Rom03 ? kKeyboard03 : kKeyboard01);
  auto characters = load(params, kCharacters, false);
  if (characters.empty()) {
    characters = load(params, kCharactersUs);
  }
  roms.characters = character_sets(std::move(characters));
  return roms;
}

} // namespace vitrine::cores::apple2gs
