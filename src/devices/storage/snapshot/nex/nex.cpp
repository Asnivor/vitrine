// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/snapshot/nex/nex.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>

namespace vitrine::devices {
namespace {

constexpr std::string_view kMark = "NextV";
constexpr std::size_t kHeaderSize = 512;
constexpr std::size_t kPaletteSize = 512;
constexpr std::size_t kCopperSize = 2048;
constexpr std::size_t kBankSize = 0x4000;
constexpr std::size_t kUlaSize = 0x1B00;
constexpr std::size_t kTimexSize = 0x1800; // each half
constexpr std::size_t kTimexSecond = 0x2000;
constexpr int kUlaBank = 5;
constexpr int kLayer2Bank = 9;
constexpr int kBanks = 112;

// The header
constexpr std::size_t kVersion = 4;
constexpr std::size_t kRamNeeded = 8;
constexpr std::size_t kScreens = 10;
constexpr std::size_t kBorder = 11;
constexpr std::size_t kStackPointer = 12;
constexpr std::size_t kProgramCounter = 14;
constexpr std::size_t kBankMap = 18;
constexpr std::size_t kKeepsRegisters = 134;
constexpr std::size_t kScreenColour = 138;
constexpr std::size_t kEntryBank = 139;
constexpr std::size_t kFileHandle = 140;
constexpr std::size_t kMoreScreens = 152;
constexpr std::size_t kHasCopper = 153;
constexpr std::size_t kTilemap = 154;

// Byte 10
constexpr int kLayer2 = 0x01;
constexpr int kUla = 0x02;
constexpr int kLoRes = 0x04;
constexpr int kHiRes = 0x08;
constexpr int kHiColour = 0x10;
constexpr int kExtended = 0x40; // V1.3: byte 152 has the screen
constexpr int kNoPalette = 0x80;

// Takes an image's parts in turn. What a file cut short lacks is left out.
class Reader {
public:
  explicit Reader(std::span<const std::uint8_t> image) : rest_(image) {}
  std::span<const std::uint8_t> take(std::size_t size) {
    const auto part = rest_.first(std::min(size, rest_.size()));
    rest_ = rest_.subspan(part.size());
    return part;
  }
  [[nodiscard]] std::size_t left() const { return rest_.size(); }

private:
  std::span<const std::uint8_t> rest_;
};

std::uint16_t word(std::span<const std::uint8_t> header, std::size_t at) {
  return static_cast<std::uint16_t>(header[at] | (header[at + 1] << 8));
}

void take_layer2(NexProgram& program, Reader& reader, int banks) {
  for (int bank = 0; bank < banks; ++bank) {
    program.blocks.push_back({kLayer2Bank + bank, 0, reader.take(kBankSize)});
  }
}

void take_timex(NexProgram& program, Reader& reader) {
  program.blocks.push_back({kUlaBank, 0, reader.take(kTimexSize)});
  program.blocks.push_back({kUlaBank, kTimexSecond, reader.take(kTimexSize)});
}

void take_screens(NexProgram& program, Reader& reader, std::span<const std::uint8_t> header) {
  using Screen = NexProgram::Screen;
  const int screens = header[kScreens];
  const bool palette_kept = (screens & kNoPalette) == 0;
  if ((screens & kExtended) != 0) {
    if (palette_kept) {
      program.palette = reader.take(kPaletteSize);
    }
    constexpr int kWideBanks = 5;
    switch (header[kMoreScreens]) {
    case 1:
      program.screen = Screen::Layer2Wide;
      take_layer2(program, reader, kWideBanks);
      break;
    case 2:
      program.screen = Screen::Layer2Fine;
      take_layer2(program, reader, kWideBanks);
      break;
    case 3:
      program.screen = Screen::Tilemap; // its data come with bank 5
      std::copy_n(header.begin() + kTilemap, program.tilemap.size(), program.tilemap.begin());
      break;
    default:
      break;
    }
    if (header[kHasCopper] == 1) {
      program.copper = reader.take(kCopperSize);
    }
    return;
  }
  // only Layer 2 and LoRes come with a palette, and not beside another screen
  if (palette_kept && (screens & (kLayer2 | kLoRes)) != 0 && (screens & (kUla | kHiRes | kHiColour)) == 0) {
    program.palette = reader.take(kPaletteSize);
  }
  if ((screens & kLayer2) != 0) {
    program.screen = Screen::Layer2;
    take_layer2(program, reader, 3);
  }
  if ((screens & kUla) != 0) {
    program.screen = Screen::Ula;
    program.blocks.push_back({kUlaBank, 0, reader.take(kUlaSize)});
  }
  struct Timex {
    int flag;
    Screen screen;
  };
  for (const Timex& timex : {Timex{kLoRes, Screen::LoRes}, Timex{kHiRes, Screen::HiRes},
                             Timex{kHiColour, Screen::HiColour}}) {
    if ((screens & timex.flag) != 0) {
      program.screen = timex.screen;
      take_timex(program, reader);
    }
  }
}

} // namespace

bool is_nex(std::span<const std::uint8_t> image) {
  const auto same = [](char mark, std::uint8_t byte) { return static_cast<std::uint8_t>(mark) == byte; };
  return image.size() >= kMark.size() && std::equal(kMark.begin(), kMark.end(), image.begin(), same);
}

NexProgram read_nex(std::span<const std::uint8_t> image) {
  if (!is_nex(image) || image.size() < kHeaderSize) {
    throw std::runtime_error("This isn't a ZX Spectrum Next program (.nex): it doesn't begin with a .nex header.");
  }
  Reader reader(image);
  const auto header = reader.take(kHeaderSize);

  NexProgram program;
  for (std::size_t at = kVersion; at < kVersion + 4; ++at) {
    program.version += static_cast<char>(header[at]);
  }
  program.needs_2mb = header[kRamNeeded] != 0;
  program.border = header[kBorder] & 7;
  program.screen_colour = header[kScreenColour];
  program.stack_pointer = word(header, kStackPointer);
  program.program_counter = word(header, kProgramCounter);
  program.entry_bank = header[kEntryBank];
  program.keeps_registers = header[kKeepsRegisters] != 0;
  program.file_handle = word(header, kFileHandle);
  take_screens(program, reader, header);

  constexpr std::array<int, 6> kFirstBanks{5, 2, 0, 1, 3, 4};
  for (int place = 0; place < kBanks; ++place) {
    const auto at = static_cast<std::size_t>(place);
    const int bank = at < kFirstBanks.size() ? kFirstBanks[at] : place;
    if (header[kBankMap + static_cast<std::size_t>(bank)] != 0) {
      if (reader.left() == 0) {
        throw std::runtime_error("This .nex program is cut short: bank " + std::to_string(bank) + " isn't in it.");
      }
      program.blocks.push_back({bank, 0, reader.take(kBankSize)});
      ++program.banks;
    }
  }
  program.appended = reader.left();
  return program;
}

} // namespace vitrine::devices
