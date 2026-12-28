// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The layout and the numbers are those of VICE's documentation (vice/doc, "The CRT cartridge image format").

#include "devices/storage/cartridge/cbm_crt/cbm_crt.h"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

namespace vitrine::devices {

namespace {

using View = std::span<const std::uint8_t>;

constexpr std::size_t kHeader = 0x40;
constexpr std::size_t kPacket = 0x10;

constexpr std::array<std::pair<std::string_view, std::string_view>, 5> kMarks{{{"C64 CARTRIDGE   ", "C64"},
                                                                               {"C128 CARTRIDGE  ", "C128"},
                                                                               {"CBM2 CARTRIDGE  ", "CBM2"},
                                                                               {"VIC20 CARTRIDGE ", "VIC20"},
                                                                               {"C264 CARTRIDGE  ", "C264"}}};

constexpr auto kC64 = std::to_array<std::string_view>({
    "Normal",
    "Action Replay",
    "KCS Power Cartridge",
    "Final Cartridge III",
    "Simons' BASIC",
    "Ocean",
    "Expert Cartridge",
    "Fun Play / Power Play",
    "Super Games",
    "Atomic Power",
    "Epyx FastLoad",
    "Westermann Learning",
    "Rex Utility",
    "Final Cartridge I",
    "Magic Formel",
    "C64 Game System / System 3",
    "Warp Speed",
    "Dinamic",
    "Zaxxon",
    "Magic Desk / Domark / HES Australia",
    "Super Snapshot 5",
    "Comal-80",
    "Structured BASIC",
    "Ross",
    "Dela EP64",
    "Dela EP7x8",
    "Dela EP256",
    "Rex EP256",
    "Mikro Assembler",
    "Final Cartridge Plus",
    "Action Replay 4",
    "Stardos",
    "EasyFlash",
    "EasyFlash Xbank",
    "Capture",
    "Action Replay 3",
    "Retro Replay",
    "MMC64",
    "MMC Replay",
    "IDE64",
    "Super Snapshot 4",
    "IEEE-488",
    "Game Killer",
    "Prophet64",
    "EXOS",
    "Freeze Frame",
    "Freeze Machine",
    "Snapshot64",
    "Super Explode 5",
    "Magic Voice",
    "Action Replay 2",
    "MACH 5",
    "Diashow-Maker",
    "Pagefox",
    "Kingsoft",
    "Silverrock 128K",
    "Formel 64",
    "RGCD",
    "RR-Net MK3",
    "EasyCalc",
    "GMod2",
    "MAX BASIC",
    "GMod3",
    "ZIPP-CODE 48",
    "Blackbox V8",
    "Blackbox V3",
    "Blackbox V4",
    "REX RAM-Floppy",
    "BIS-Plus",
    "SD-BOX",
    "MultiMAX",
});
constexpr auto kVic20 = std::to_array<std::string_view>({
    "ROM",
    "Mega-Cart",
    "Behr Bonz",
    "Vic Flash Plugin",
    "UltiMem",
    "Final Expansion 3",
    "Rabbit Tape",
    "Super Expander",
    "Mikro Assembler",
    "Write Now",
});

std::size_t be32(View d, std::size_t at) {
  return static_cast<std::size_t>(d[at]) << 24 | static_cast<std::size_t>(d[at + 1]) << 16 |
         static_cast<std::size_t>(d[at + 2]) << 8 | d[at + 3];
}
std::uint16_t be16(View d, std::size_t at) { return static_cast<std::uint16_t>(d[at] << 8 | d[at + 1]); }

bool has(View d, std::size_t at, std::string_view text) {
  return d.size() >= at + text.size() &&
         std::equal(text.begin(), text.end(), d.begin() + static_cast<std::ptrdiff_t>(at),
                    [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; });
}

} // namespace

bool is_crt(View image, std::string_view machine) {
  return image.size() >= kHeader && std::ranges::any_of(kMarks, [&](const auto& mark) {
           return (machine.empty() || machine == mark.second) && has(image, 0, mark.first);
         });
}

CrtFile read_crt(View image) {
  if (image.size() < kHeader) {
    throw std::runtime_error("the CRT cartridge heading is cut short");
  }
  CrtFile crt;
  const auto mark = std::ranges::find_if(kMarks, [&](const auto& entry) { return has(image, 0, entry.first); });
  if (mark == kMarks.end()) {
    throw std::runtime_error("the CRT cartridge heading is missing");
  }
  crt.machine = mark->second;
  crt.header = std::max(be32(image, 0x10), kHeader);
  crt.type = be16(image, 0x16);
  crt.exrom = image[0x18] == 0;
  crt.game = image[0x19] == 0;
  crt.name.assign(reinterpret_cast<const char*>(image.data() + 0x20), 32);
  crt.name.erase(std::ranges::find(crt.name, '\0'), crt.name.end());
  for (std::size_t at = crt.header; at + kPacket <= image.size() && has(image, at, "CHIP");) {
    const auto length = be32(image, at + 4);
    const std::size_t size = be16(image, at + 14);
    if (length < kPacket || at + kPacket + size > image.size()) {
      crt.cut_short = true;
      break;
    }
    crt.chips.push_back(
        {be16(image, at + 8), be16(image, at + 10), be16(image, at + 12), image.subspan(at + kPacket, size)});
    at += length;
  }
  return crt;
}

std::string_view crt_type_name(std::string_view machine, int type) {
  const auto names = machine == "C64"     ? std::span<const std::string_view>(kC64)
                     : machine == "VIC20" ? std::span<const std::string_view>(kVic20)
                                          : std::span<const std::string_view>();
  return type >= 0 && static_cast<std::size_t>(type) < names.size() ? names[static_cast<std::size_t>(type)]
                                                                    : std::string_view();
}

} // namespace vitrine::devices
