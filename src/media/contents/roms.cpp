// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/contents/roms.h"

#include "common/sha1.h"
#include "devices/storage/cartridge/cpc/cpc_cartridge.h"
#include "media/contents/parts.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace vitrine::media {
namespace {

using View = std::span<const std::uint8_t>;

std::uint32_t word(View d, std::size_t at) { return static_cast<std::uint32_t>(d[at] | d[at + 1] << 8); }

bool has(View d, std::size_t at, std::initializer_list<int> bytes) {
  return d.size() >= at + bytes.size() &&
         std::equal(bytes.begin(), bytes.end(), d.begin() + static_cast<std::ptrdiff_t>(at),
                    [](int a, std::uint8_t b) { return a == b; });
}

// Text up to a zero, or `most` bytes.
std::string text_at(View d, std::size_t at, std::size_t most) {
  const auto part = d.subspan(std::min(at, d.size())).first(std::min(most, d.size() - std::min(at, d.size())));
  return tape_text(part.first(static_cast<std::size_t>(std::ranges::find(part, std::uint8_t{0}) - part.begin())));
}

// Where an MSX cartridge's heading is: at the start, or in the second 16K of a 32K or 48K one that starts at &0000.
std::optional<std::size_t> msx_heading(View d) {
  for (const std::size_t at : {std::size_t{0}, std::size_t{0x4000}}) {
    if (d.size() < at + 0x2000 || !has(d, at, {'A', 'B'})) {
      continue;
    }
    const auto start = word(d, at + 2), statement = word(d, at + 4), device = word(d, at + 6), basic = word(d, at + 8);
    const auto fits = [](std::uint32_t a) { return a == 0 || a >= 0x4000; };
    if ((start | statement | device | basic) != 0 && fits(statement) && fits(device) && fits(basic)) {
      return at;
    }
  }
  return std::nullopt;
}

std::uint32_t crc32(View data) {
  std::uint32_t crc = ~0u;
  for (const auto b : data) {
    crc ^= b;
    for (int i = 0; i < 8; ++i) {
      crc = (crc & 1) != 0 ? crc >> 1 ^ 0xEDB88320u : crc >> 1;
    }
  }
  return ~crc;
}

// The slots that take a plain ROM, by its name and its size.
struct Slot {
  std::string_view machine, extensions;
  std::size_t least, most; // in bytes
  std::size_t step;        // it is a whole number of these
};
constexpr std::size_t K = 1024;
constexpr auto kSlots = std::to_array<Slot>({
    {"ColecoVision, Adam, Bit 90", "col rom bin", 1, 32 * K, 1},
    {"Amstrad CPC", "rom", 256, 16 * K, 1},
    {"Amstrad Plus and GX4000", "bin", 16 * K, 512 * K, 16 * K},
    {"Aquarius", "bin rom", 4 * K, 16 * K, 4 * K},
    {"Atari 2600", "a26 bin rom", 1, 512 * K, 1},
    {"Atari 8-bit", "rom bin", 2 * K, 1024 * K, 2 * K},
    {"Atari ST", "rom bin", 1, 128 * K, 1},
    {"BBC Micro", "rom bin", 1, 16 * K, 1},
    {"C128 (function ROM)", "f128", 32 * K, 32 * K, 1},
    {"C16, Plus/4", "bin rom", 1, 32 * K, 1},
    {"C64, C128", "bin rom", 8 * K, 16 * K, 8 * K},
    {"Channel F", "bin rom chf", 1, 256 * K, 1},
    {"CreatiVision, Laser 2001", "bin rom cv", 4 * K, 32 * K, 2 * K},
    {"Dragon, Color Computer", "rom ccc dgn bin", 1, 16 * K + 16, 1},
    {"Electron", "rom bin", 1, 32 * K, 1},
    {"Enterprise", "rom bin", 1, 16 * K, 1},
    {"EXL 100", "rom bin", 1, 32 * K, 1},
    {"KC 85", "bin rom", 1, 64 * K, 1},
    {"MSX", "rom mx1 mx2 bin", 1, 16 * K* K, 1},
    {"Memotech MTX", "rom bin", 8 * K, 2048 * K, 8 * K},
    {"Orion-128 (ROM disk)", "bin rom", 1, 1024 * K, 1},
    {"P2000T", "bin rom", 1, 16 * K, 1},
    {"PC-6001", "rom bin", 1, 16 * K, 1},
    {"PV-2000", "bin rom col", 1, 16 * K, 1},
    {"QL", "rom bin", 1, 16 * K, 1},
    {"SC-3000, SG-1000", "rom bin sg", 1, 512 * K, 1},
    {"Sorcerer", "bin rom", 8 * K, 8 * K, 1},
    {"Sord M5", "bin rom", 1, 20 * K, 1},
    {"Studio II", "bin rom st2", 1, 64 * K, 1},
    {"Super Vision 8000", "bin rom", 1, 4 * K, 1},
    {"SV-318, SV-328", "rom bin", 1, 64 * K, 1},
    {"TVC", "crt bin", 8 * K, 16 * K, 8 * K},
    {"Thomson MO", "m5 bin rom", 1, 64 * K, 1},
    {"Thomson TO", "m7 bin rom", 1, 64 * K, 1},
    {"VIC-20", "bin rom a0 b0 20 40 60 70", 2 * K, 32 * K, 2 * K},
    {"X1", "bin rom", 1, 16 * K* K, 1},
    {"Z1013", "rom bin", 1, 11 * K, 1},
    {"ZX Spectrum (Interface 2)", "rom bin", 8 * K, 16 * K, 8 * K},
});

std::string takers(std::string_view name, std::size_t size) {
  const auto dot = name.rfind('.');
  const auto extension = dot == std::string_view::npos ? std::string() : upper(name.substr(dot + 1));
  std::string out;
  for (const auto& s : kSlots) {
    const auto words = " " + upper(s.extensions) + " ";
    if (size >= s.least && size <= s.most && size % s.step == 0 &&
        words.find(" " + extension + " ") != std::string::npos) {
      out += (out.empty() ? "" : ", ") + std::string(s.machine);
    }
  }
  return out;
}

void add_acorn(View d, std::vector<Fact>& facts) {
  const std::size_t copyright = d[7];
  facts.push_back({"title", text_at(d, 9, copyright - 9)});
  const auto after =
      9 + static_cast<std::size_t>(std::ranges::find(d.subspan(9), std::uint8_t{0}) - d.subspan(9).begin());
  facts.push_back({"version", after < copyright ? text_at(d, after + 1, copyright - after - 1) : std::to_string(d[8])});
  facts.push_back({"copyright", text_at(d, copyright + 1, 64)});
  facts.push_back({"type", (d[6] & 0x40) != 0 ? "language" : "service"});
}

// "PRESENTS/THE GAME/1983": the second line of the ColecoVision's title screen first, then the first.
void add_coleco(View d, std::vector<Fact>& facts) {
  if (d.size() > 32 * K && !has(d, 0, {0xAA, 0x55})) {
    d = d.last(16 * K); // a MegaCart
  }
  if (!has(d, 0, {0xAA, 0x55})) {
    return; // it starts without a title screen
  }
  const auto text = d.subspan(0x24, std::min<std::size_t>(d.size() - 0x24, 80));
  std::string line;
  std::vector<std::string> lines;
  for (const auto b : text) {
    if (b == '/') {
      lines.push_back(std::exchange(line, {}));
      if (lines.size() == 2) {
        break;
      }
    } else {
      line += b >= 0x20 && b < 0x7F ? static_cast<char>(b) : b == 0x1D ? '(' : ' ';
    }
  }
  if (lines.size() == 2) {
    facts.push_back({"title", lines[1] + " / " + lines[0]});
  }
}

} // namespace

bool is_msx_rom(View d) { return msx_heading(d).has_value(); }

// At its start or, where it is more than the machine shows at once, at the start of its last 16K or 32K.
bool is_coleco_rom(View d) {
  const auto starts = [&](std::size_t at) {
    return (has(d, at, {0xAA, 0x55}) || has(d, at, {0x55, 0xAA})) && word(d, at + 10) >= 0x8000;
  };
  if (d.size() < 0x100 || d.size() > 4096 * K) {
    return false;
  }
  return starts(0) || (d.size() > 32 * K && (starts(d.size() - 16 * K) || starts(d.size() - 32 * K)));
}

bool is_cbm_rom(View d) {
  const std::size_t skip = d.size() % 0x400 == 2 ? 2 : 0; // its address first
  return d.size() <= 32 * K + 2 &&
         (has(d, skip + 4, {0xC3, 0xC2, 0xCD, 0x38, 0x30}) || has(d, skip + 4, {0x41, 0x30, 0xC3, 0xC2, 0xCD}));
}

bool is_acorn_rom(View d) {
  return d.size() >= 0x100 && d.size() <= 32 * K && d[7] >= 9 && has(d, d[7], {0, '(', 'C', ')'}) && (d[6] & 0x80) != 0;
}

bool is_ql_rom(View d) { return d.size() >= 0x100 && d.size() <= 64 * K && has(d, 0, {0x4A, 0xFB, 0x00, 0x01}); }

Contents open_rom(const Format& format, View data, std::string_view name) {
  Contents c;
  const auto id = format.id;
  if (id == "bbcrom") {
    add_acorn(data, c.facts);
  } else if (id == "colrom") {
    add_coleco(data, c.facts);
  } else if (id == "qlrom") {
    const auto length = static_cast<std::size_t>(data[8] << 8 | data[9]);
    c.facts.push_back({"title", text_at(data, 10, std::min<std::size_t>(length, 64))});
  } else if (id == "cpcrom") {
    c.facts.push_back({"title", devices::cpc_rom_name(data)});
  } else if (id == "cbmrom") {
    const bool c64 = data[(data.size() % 0x400 == 2 ? 2u : 0u) + 4] == 0xC3;
    c.facts.push_back({"starts by itself on", c64 ? "C64, C128" : "VIC-20"});
  } else if (id == "msxrom") {
    if (const auto at = msx_heading(data)) {
      const auto start = word(data, *at + 2), basic = word(data, *at + 8);
      c.facts.push_back(start != 0   ? Fact{"starts at", address(start)}
                        : basic != 0 ? Fact{"holds", "a BASIC program"}
                                     : Fact{"holds", "BASIC statements or a device"});
    }
  }
  c.facts.push_back(
      {"size", data.size() % K == 0 ? std::format("{}K", data.size() / K) : std::format("{} bytes", data.size())});
  c.facts.push_back({"CRC-32", std::format("{:08x}", crc32(data))});
  c.facts.push_back({"SHA-1", sha1_hex(std::as_bytes(data))});
  if (id == "rom") {
    if (auto machines = takers(name, data.size()); !machines.empty()) {
      c.facts.push_back({"fits", std::move(machines)});
    }
  }
  auto files = std::make_unique<TapeFiles>("ROM");
  add_part(*files, "rom.bin", {}, data);
  c.files = std::move(files);
  return c;
}

} // namespace vitrine::media
