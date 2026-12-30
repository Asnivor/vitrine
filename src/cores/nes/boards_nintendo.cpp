// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/nes/ (what some of the registers do), copyright-holders Fabio Priuli

// Nintendo's own boards with a chip: the MMC1, MMC2, MMC4 and MMC5.

#include "cores/nes/cartridge.h"

#include <algorithm>

namespace vitrine::cores::nes {

bool Cartridge::write_nintendo(std::uint16_t address, std::uint8_t value) {
  switch (mapper_) {
  case 1:
  case 105:
  case 155:
    if (address >= 0x8000) {
      write_mmc1(address, value);
    }
    return true;
  case 9:
  case 10:
    if (address >= 0xA000) {
      reg_[(address >> 12) - 10U] = value;
      map();
    }
    return true;
  case 5:
    return write_mmc5(address, value);
  default:
    return false;
  }
}

bool Cartridge::map_nintendo() {
  switch (mapper_) {
  case kDiskSystem: // 32K of RAM under its program
    ram8(0, 1);
    ram8(1, 2);
    ram8(2, 3);
    prg8(3, 0);
    mirror_bit(!disk_system_.names_across());
    return true;
  case 1:
  case 105:
  case 155:
    map_mmc1();
    return true;
  case 9:
    prg8(0, reg_[0] & 15);
    prg8(1, -3);
    prg8(2, -2);
    prg8(3, -1);
    break;
  case 10:
    prg16(0, reg_[0] & 15);
    prg16(1, -1);
    break;
  case 5:
    map_mmc5();
    return true;
  default:
    return false;
  }
  chr4(0, reg_[1U + latches_[0]] & 31);
  chr4(1, reg_[3U + latches_[1]] & 31);
  mirror_bit((reg_[5] & 1) != 0);
  return true;
}

// ---- MMC1: a bit at a time ----
// 0 to 3 are its registers (control, the two halves of the picture's memory, the program), 8 and 9 the bits so far, 10
// how far the tournament cartridge's lock is open.
void Cartridge::write_mmc1(std::uint16_t address, std::uint8_t value) {
  const bool again = last_write_ == cycle_ - 1; // an instruction that writes twice is heard once
  last_write_ = cycle_;
  if (again) {
    return;
  }
  if ((value & 0x80) != 0) {
    reg_[8] = reg_[9] = 0;
    reg_[0] |= 0x0C;
    map();
    return;
  }
  reg_[8] = static_cast<std::uint8_t>(reg_[8] | (value & 1) << reg_[9]);
  constexpr std::uint8_t kBits = 5;
  if (++reg_[9] < kBits) {
    return;
  }
  const std::size_t which = address >> 13 & 3U;
  reg_[which] = reg_[8];
  reg_[8] = reg_[9] = 0;
  if (mapper_ == 105 && which == 1) {
    const bool held = (reg_[1] & 0x10) != 0;
    if (!held) {
      reg_[10] = std::max<std::uint8_t>(reg_[10], 1);
    } else {
      if (reg_[10] == 1) {
        reg_[10] = 2;
      }
      counter_.count = 0;
      interrupt_ = false;
    }
  }
  map();
}

void Cartridge::map_mmc1() {
  mirror(std::array{Mirror::Low, Mirror::High, Mirror::Vertical, Mirror::Horizontal}[reg_[0] & 3U]);
  const bool halves = (reg_[0] & 0x10) != 0;
  if (mapper_ != 105) {
    if (halves) {
      chr4(0, reg_[1]);
      chr4(1, reg_[2]);
    } else {
      chr8(reg_[1] >> 1);
    }
  }
  // The larger boards take what the picture's ROM doesn't need for the other memories
  constexpr std::size_t kLarge = 0x40000;
  int outer = game_.prg.size() > kLarge ? reg_[1] & 0x10 : 0;
  int bank = reg_[3] & 15;
  if (mapper_ == 105) {
    if (reg_[10] < 2 || (reg_[1] & 8) == 0) {
      prg32(reg_[10] < 2 ? 0 : reg_[1] >> 1 & 3);
      return;
    }
    outer = 8;
    bank &= 7;
  }
  const int last = mapper_ == 105 ? 7 : 15;
  if (submapper_ == 5) {
    prg32(0);
  } else if ((reg_[0] & 8) == 0) {
    prg32((outer | bank) >> 1);
  } else if ((reg_[0] & 4) == 0) {
    prg16(0, outer);
    prg16(1, outer | bank);
  } else {
    prg16(0, outer | bank);
    prg16(1, outer | last);
  }
  constexpr std::size_t kTwo = 0x4000;
  constexpr std::size_t kFour = 0x8000;
  int ram = 0;
  if (ram_.size() == kFour) {
    ram = reg_[1] >> 2 & 3;
  } else if (ram_.size() == kTwo) {
    ram = game_.chr.empty() ? reg_[1] >> 3 & 1 : reg_[1] >> 4 & 1;
  }
  const bool on = mapper_ == 155 || (reg_[3] & 0x10) == 0;
  ram8(-1, ram, on, on);
}

// ---- MMC5 ----
// Where its registers are in reg_.
namespace {
enum : std::size_t {
  kPrgMode,
  kChrMode,
  kProtect,
  kProtect2,
  kExMode,
  kNames,
  kFillTile,
  kFillColour,
  kPrgBanks, // five
  kChrHigh = 13,
  kChrLast,
  kSplit,
  kSplitScroll,
  kSplitBank,
  kLine,
  kLineOn,
  kFactor,
  kFactor2
};
} // namespace

bool Cartridge::write_mmc5(std::uint16_t address, std::uint8_t value) {
  if (address >= 0x6000) {
    return true;
  }
  if (address >= 0x5C00) {
    const unsigned mode = reg_[kExMode] & 3U;
    if (mode != 3) {
      ex_ram_[address & 0x3FF] = mode == 2 || mmc5_.in_picture ? value : std::uint8_t{0};
    }
    return true;
  }
  if (address >= 0x5120 && address < 0x512C) {
    wide_[address & 15] = static_cast<std::uint16_t>(value | (reg_[kChrHigh] & 3) << 8);
    reg_[kChrLast] = address >= 0x5128 ? 1 : 0;
    map();
    return true;
  }
  if (address >= 0x5100 && address <= 0x5107) {
    reg_[address & 7] = value;
    map();
    return true;
  }
  if (address >= 0x5113 && address <= 0x5117) {
    reg_[kPrgBanks + (address - 0x5113U)] = value;
    map();
    return true;
  }
  switch (address) {
  case 0x5000:
  case 0x5002:
  case 0x5003:
    extra_first_.write(address & 3, value);
    break;
  case 0x5004:
  case 0x5006:
  case 0x5007:
    extra_second_.write(address & 3, value);
    break;
  case 0x5010:
    mmc5_.pcm_reads = (value & 1) != 0;
    break;
  case 0x5011:
    if (!mmc5_.pcm_reads && value != 0) {
      mmc5_.pcm = value;
    }
    break;
  case 0x5015:
    extra_first_.enable((value & 1) != 0);
    extra_second_.enable((value & 2) != 0);
    break;
  case 0x5130:
    reg_[kChrHigh] = value;
    break;
  case 0x5200:
  case 0x5201:
  case 0x5202:
    reg_[kSplit + (address & 3)] = value;
    break;
  case 0x5203:
    reg_[kLine] = value;
    break;
  case 0x5204:
    reg_[kLineOn] = value & 0x80;
    interrupt_ = mmc5_.pending && reg_[kLineOn] != 0;
    break;
  case 0x5205:
    reg_[kFactor] = value;
    break;
  case 0x5206:
    reg_[kFactor2] = value;
    break;
  default:
    break;
  }
  return true;
}

void Cartridge::map_mmc5() {
  // The program: of a bank's number the top bit says that it is in the ROM
  const auto put = [&](int slot, int count, std::size_t which) {
    const int bank = reg_[kPrgBanks + which];
    const bool rom = which == 4 || (bank & 0x80) != 0;
    const bool writable = (reg_[kProtect] & 3) == 2 && (reg_[kProtect2] & 3) == 1;
    for (int part = 0; part < count; ++part) {
      if (rom) {
        prg8(slot + part, ((bank & 0x7F) & ~(count - 1)) | part);
      } else {
        ram8(slot + part, ((bank & 7) & ~(count - 1)) | part, true, writable);
      }
    }
  };
  constexpr std::size_t kTwoChips = 0x4000; // of 8K, which the third bit tells apart
  const bool writable = (reg_[kProtect] & 3) == 2 && (reg_[kProtect2] & 3) == 1;
  const int ram = reg_[kPrgBanks] & 7;
  ram8(-1, ram_.size() == kTwoChips ? ram >> 2 : ram, true, writable);
  switch (reg_[kPrgMode] & 3) {
  case 0:
    put(0, 4, 4);
    break;
  case 1:
    put(0, 2, 2);
    put(2, 2, 4);
    break;
  case 2:
    put(0, 2, 2);
    put(2, 1, 3);
    put(3, 1, 4);
    break;
  default:
    put(0, 1, 1);
    put(1, 1, 2);
    put(2, 1, 3);
    put(3, 1, 4);
    break;
  }

  // The first set of the picture's banks; the second is worked out as it is read
  const int size = 8 >> (reg_[kChrMode] & 3); // in KB
  for (int slot = 0; slot < 8 / size; ++slot) {
    chr(size * 0x400, slot, wide_[static_cast<std::size_t>((slot + 1) * size - 1)]);
  }
  for (std::size_t page = 0; page < names_page_.size(); ++page) {
    const unsigned which = reg_[kNames] >> page * 2 & 3U;
    if (which < 2) {
      names(static_cast<int>(page), static_cast<int>(which));
    } else {
      names_page_[page] = which == 2 && (reg_[kExMode] & 2) == 0 ? ex_ram_.data() : nothing_.data();
      names_writable_[page] = which == 2 && (reg_[kExMode] & 2) == 0;
    }
  }
}

std::uint8_t Cartridge::read_mmc5(std::uint16_t address, std::uint8_t open) {
  if (address >= 0x6000) {
    const std::uint8_t* const page = read_page_[address >> 12];
    const std::uint8_t value = page != nullptr ? page[address & 0xFFF] : open;
    if (mmc5_.pcm_reads && address >= 0x8000 && address < 0xC000 && value != 0) {
      mmc5_.pcm = value;
    }
    return value;
  }
  if (address >= 0x5C00) {
    return (reg_[kExMode] & 2) != 0 ? ex_ram_[address & 0x3FF] : open;
  }
  const unsigned product = static_cast<unsigned>(reg_[kFactor]) * reg_[kFactor2];
  switch (address) {
  case 0x5015:
    return static_cast<std::uint8_t>((extra_first_.sounds() ? 1 : 0) | (extra_second_.sounds() ? 2 : 0));
  case 0x5204: {
    const int value = (mmc5_.pending ? 0x80 : 0) | (mmc5_.in_picture ? 0x40 : 0);
    mmc5_.pending = false;
    interrupt_ = false;
    return static_cast<std::uint8_t>(value);
  }
  case 0x5205:
    return static_cast<std::uint8_t>(product);
  case 0x5206:
    return static_cast<std::uint8_t>(product >> 8);
  default:
    return open;
  }
}

// It sees every fetch, and answers some of them itself.
std::uint8_t Cartridge::ppu_read_mmc5(std::uint16_t address, const PictureState& now) {
  constexpr int kPictureLines = 240;
  const bool fetches = now.drawing && now.line < kPictureLines;
  std::vector<std::uint8_t>& memory = game_.chr.empty() ? chr_ram_ : game_.chr;
  const auto from = [&](std::size_t place) { return memory[place % memory.size()]; };
  if (!fetches) {
    if (address < 0x2000 && now.tall && reg_[kChrLast] != 0) {
      const unsigned size = 0x2000U >> (reg_[kChrMode] & 3U);
      const std::size_t bank = wide_[8 + ((address & 0xFFFU) | (size - 1)) / 0x400 % 4];
      return from(bank * size + (address & (size - 1)));
    }
    if (address >= 0x2000 && (reg_[kNames] >> (address >> 10 & 3) * 2 & 3) == 3) {
      return (address & 0x3FF) < 0x3C0 ? reg_[kFillTile] : static_cast<std::uint8_t>((reg_[kFillColour] & 3) * 0x55);
    }
    return ppu_peek(address);
  }

  counter_.part = 0; // the cycles without a fetch
  if (now.line >= 0 && now.line != mmc5_.line) {
    mmc5_.line = now.line;
    if (!mmc5_.in_picture) {
      mmc5_.pending = false;
    } else if (now.line == reg_[kLine]) {
      mmc5_.pending = true;
    }
    mmc5_.in_picture = true;
    interrupt_ = mmc5_.pending && reg_[kLineOn] != 0;
  }

  const unsigned mode = reg_[kExMode] & 3U;
  if (address >= 0x2000) {
    const unsigned place = address & 0x3FF;
    // Which column the fetch is for: the first two are fetched at the end of the line before
    constexpr int kEarly = 320;
    const int column = now.column > kEarly ? (now.column - kEarly - 1) / 8 : (now.column - 1) / 8 + 2;
    mmc5_.split = false;
    if ((reg_[kSplit] & 0x80) != 0 && mode < 2 && !now.sprites) {
      const int edge = reg_[kSplit] & 0x1F;
      mmc5_.split = (reg_[kSplit] & 0x40) != 0 ? column >= edge : column < edge;
    }
    if (mmc5_.split) {
      const int line = now.line + (now.column > kEarly ? 1 : 0);
      mmc5_.split_row = (reg_[kSplitScroll] + line) % kPictureLines;
      const int across = column & 31;
      if ((now.column & 7) < 3) {
        return ex_ram_[static_cast<std::size_t>(mmc5_.split_row / 8 * 32 + across)];
      }
      const std::uint8_t colours = ex_ram_[static_cast<std::size_t>(0x3C0 + mmc5_.split_row / 32 * 8 + across / 4)];
      const int which = (mmc5_.split_row / 16 % 2 * 2 + across / 2 % 2) * 2;
      return static_cast<std::uint8_t>((colours >> which & 3) * 0x55);
    }
    const bool name = place < 0x3C0 || (now.column & 7) < 3;
    if (mode == 1 && !now.sprites) {
      if (!name) {
        return static_cast<std::uint8_t>((mmc5_.ex_byte >> 6) * 0x55);
      }
      mmc5_.ex_byte = ex_ram_[place];
    }
    if ((reg_[kNames] >> (address >> 10 & 3) * 2 & 3) == 3) {
      return place < 0x3C0 ? reg_[kFillTile] : static_cast<std::uint8_t>((reg_[kFillColour] & 3) * 0x55);
    }
    return ppu_peek(address);
  }

  if (now.sprites) {
    return ppu_peek(address);
  }
  if (mmc5_.split) {
    return from(static_cast<std::size_t>(reg_[kSplitBank]) * 0x1000 + (address & 0xFF8U) +
                static_cast<std::size_t>(mmc5_.split_row & 7));
  }
  if (mode == 1) {
    const std::size_t bank = (mmc5_.ex_byte & 0x3FU) | (reg_[kChrHigh] & 3U) << 6;
    return from(bank * 0x1000 + (address & 0xFFFU));
  }
  if (now.tall) {
    const unsigned size = 0x2000U >> (reg_[kChrMode] & 3U);
    const std::size_t bank = wide_[8 + ((address & 0xFFFU) | (size - 1)) / 0x400 % 4];
    return from(bank * size + (address & (size - 1)));
  }
  return ppu_peek(address);
}

} // namespace vitrine::cores::nes
