// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/cerberus/programs.h"

#include "devices/storage/sd_card/fat32_card.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cerberus {
namespace {

using devices::CardFile;

constexpr std::uint16_t kCodeStart = 0x0205;
constexpr int kMostInstructions = 4096;

// The length of each W65C02S instruction; 0 where the chip has none. The walk below stops at those.
constexpr std::array<std::uint8_t, 256> kLength = {
    1, 2, 0, 0, 2, 2, 2, 0, 1, 2, 1, 0, 3, 3, 3, 0, 2, 2, 2, 0, 2, 2, 2, 0, 1, 3, 1, 0, 0, 3, 3, 0,
    3, 2, 0, 0, 2, 2, 2, 0, 1, 2, 1, 0, 3, 3, 3, 0, 2, 2, 2, 0, 2, 2, 2, 0, 1, 3, 1, 0, 3, 3, 3, 0,
    1, 2, 0, 0, 0, 2, 2, 0, 1, 2, 1, 0, 3, 3, 3, 0, 2, 2, 2, 0, 0, 2, 2, 0, 1, 3, 1, 0, 0, 3, 3, 0,
    1, 2, 0, 0, 2, 2, 2, 0, 1, 2, 1, 0, 3, 3, 3, 0, 2, 2, 2, 0, 2, 2, 2, 0, 1, 3, 1, 0, 3, 3, 3, 0,
    2, 2, 0, 0, 2, 2, 2, 0, 1, 2, 1, 0, 3, 3, 3, 0, 2, 2, 2, 0, 2, 2, 2, 0, 1, 3, 1, 0, 3, 3, 3, 0,
    2, 2, 2, 0, 2, 2, 2, 0, 1, 2, 1, 0, 3, 3, 3, 0, 2, 2, 2, 0, 2, 2, 2, 0, 1, 3, 1, 0, 3, 3, 3, 0,
    2, 2, 2, 0, 2, 2, 2, 0, 1, 2, 1, 1, 3, 3, 3, 0, 2, 2, 2, 0, 0, 2, 2, 0, 1, 3, 1, 1, 0, 3, 3, 0,
    2, 2, 0, 0, 2, 2, 2, 0, 1, 2, 1, 0, 3, 3, 3, 0, 2, 2, 2, 0, 0, 2, 2, 0, 1, 3, 1, 0, 0, 3, 3, 0,
};

constexpr std::uint8_t kBrk = 0x00;
constexpr std::uint8_t kJsr = 0x20;
constexpr std::uint8_t kRti = 0x40;
constexpr std::uint8_t kJmp = 0x4C;
constexpr std::uint8_t kRts = 0x60;
constexpr std::uint8_t kJmpIndirect = 0x6C;
constexpr std::uint8_t kBra = 0x80;

std::string lower(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(),
                         [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
  return out;
}

std::string extension_of(std::string_view name) {
  if (const auto dot = name.rfind('.'); dot != std::string_view::npos) {
    return lower(name.substr(dot + 1));
  }
  return {};
}

std::string base_name(std::string_view name) {
  const auto slash = name.find_last_of("/\\");
  return std::string(slash == std::string_view::npos ? name : name.substr(slash + 1));
}

// CAT's prompt splits its commands at spaces, so the program's name on the card has none.
std::string card_name(std::string_view base) {
  constexpr std::size_t kMost = 30;
  std::string out;
  for (const char c : base) {
    const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
                       c == '_' || c == '-';
    out.push_back(plain ? c : '_');
    if (out.size() >= kMost) {
      break;
    }
  }
  return out;
}

} // namespace

bool is_card_image(std::span<const std::uint8_t> bytes) {
  constexpr std::size_t kBlock = 512;
  return bytes.size() > kBlock && bytes.size() % kBlock == 0 && bytes[kBlock - 2] == 0x55 &&
         bytes[kBlock - 1] == 0xAA;
}

bool is_6502_program(std::span<const std::uint8_t> program) {
  // Follow the code from the entry point at 0205 along jumps, calls and branches. A 6502 program reaches no
  // undefined opcode; a Z80 program's bytes do at once (every one of the Z80 programs in the references and on
  // the maker's card does so within 20 instructions; docs/cerberus.md lists them).
  const int size = static_cast<int>(program.size());
  std::vector<std::uint8_t> seen(program.size(), 0);
  std::vector<int> work{0};
  int instructions = 0;
  int undefined = 0;
  const auto offset_of = [&](int address) -> int {
    const int offset = address - static_cast<int>(kCodeStart);
    return offset >= 0 && offset < size ? offset : -1;
  };
  const auto word_at = [&](int at) { return static_cast<int>(program[at]) | static_cast<int>(program[at + 1]) << 8; };
  while (!work.empty() && instructions < kMostInstructions) {
    int at = work.back();
    work.pop_back();
    while (at >= 0 && at < size && seen[at] == 0 && instructions < kMostInstructions) {
      seen[at] = 1;
      const std::uint8_t opcode = program[at];
      const std::uint8_t length = kLength[opcode];
      ++instructions;
      if (length == 0) {
        ++undefined;
        break;
      }
      if (at + length > size) {
        break;
      }
      if (opcode == kJmp) {
        if (const int target = offset_of(word_at(at + 1)); target >= 0) {
          work.push_back(target);
        }
        break;
      }
      if (opcode == kJsr) {
        if (const int target = offset_of(word_at(at + 1)); target >= 0) {
          work.push_back(target);
        }
      } else if (opcode == kJmpIndirect) {
        // The target lies outside the file except for a jump table within range; follow it when its two bytes
        // are in the file and give a place in it.
        if (const int pointed = offset_of(word_at(at + 1)); pointed >= 0 && pointed + 1 < size) {
          if (const int target = offset_of(word_at(pointed)); target >= 0) {
            work.push_back(target);
          }
        }
        break;
      } else if ((opcode & 0x1F) == 0x10 || opcode == kBra) {
        // A conditional branch (10, 30, 50, 70, 90, B0, D0, F0) or BRA: its target and the way on.
        const int displacement = static_cast<std::int8_t>(program[at + 1]);
        const int target = offset_of(static_cast<int>(kCodeStart) + at + 2 + displacement);
        if (target >= 0) {
          work.push_back(target);
        }
      } else if (opcode == kRts || opcode == kRti || opcode == kBrk) {
        break;
      }
      at += length;
    }
  }
  // A 6502 program that jumps into tables may reach a few undefined bytes; the Z80 programs reach one in the
  // first few instructions.
  return undefined == 0 || (instructions >= 32 && undefined * 8 <= instructions);
}

std::optional<CardBuild> card_with(std::span<const emu::NamedFile> files, const CardFirmware& firmware) {
  const emu::NamedFile* chosen = nullptr;
  ProgramStart start;
  for (const emu::NamedFile& file : files) {
    if (file.name.empty() || file.name.back() == '/') {
      continue;
    }
    const std::string ext = extension_of(file.name);
    ProgramStart::Kind kind = ProgramStart::Kind::kNone;
    if (ext == "bbc") {
      kind = firmware.basicz80.empty() ? ProgramStart::Kind::kNone : ProgramStart::Kind::kBbc;
    } else if (ext == "prg") {
      kind = firmware.basic65.empty() ? ProgramStart::Kind::kNone : ProgramStart::Kind::kPrg;
    } else if (ext == "bin") {
      kind = is_6502_program(file.data) ? ProgramStart::Kind::kMachine6502 : ProgramStart::Kind::kMachineZ80;
    }
    if (kind != ProgramStart::Kind::kNone) {
      chosen = &file;
      start.kind = kind;
      start.name = card_name(base_name(file.name));
      break;
    }
  }
  if (chosen == nullptr) {
    return std::nullopt;
  }
  std::vector<CardFile> on_card = maker_files(firmware);
  on_card.insert(on_card.begin(), {start.name, {chosen->data.begin(), chosen->data.end()}});
  return CardBuild{devices::make_fat32_card(on_card), start};
}

std::vector<CardFile> maker_files(const CardFirmware& firmware) {
  std::vector<CardFile> on_card;
  const auto add = [&](std::string_view name, std::span<const std::uint8_t> data) {
    if (!data.empty()) {
      on_card.push_back({std::string(name), {data.begin(), data.end()}});
    }
  };
  add("chardefs.bin", firmware.chardefs);
  add("cerbicon.img", firmware.banner);
  add("basicz80.bin", firmware.basicz80);
  add("basic65.bin", firmware.basic65);
  add("capitan.fnt", firmware.capitan);
  add("help.txt", firmware.help);
  return on_card;
}

} // namespace vitrine::cerberus
