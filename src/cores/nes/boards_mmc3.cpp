// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/nes/ (what some of the registers do), copyright-holders Fabio Priuli

// The boards with an MMC3 or a chip like it, from the 108 that came before to Tengen's RAMBO-1 and the copies.

#include "cores/nes/cartridge.h"

#include <algorithm>
#include <utility>

namespace vitrine::cores::nes {
namespace {

// 0 to 7 the banks, 8 which is written next with the two modes, 9 the pages of names, 10 the RAM's protection, 11 to
// 14 what the board has beside the chip.
constexpr std::size_t kSelect = 8;
constexpr std::size_t kNames = 9;
constexpr std::size_t kRam = 10;
constexpr std::size_t kOuter = 11;
constexpr std::size_t kThird = 18; // the RAMBO-1's third bank of the program

bool has_mmc3(int mapper) {
  switch (mapper) {
  case 4:
  case 12:
  case 37:
  case 44:
  case 45:
  case 47:
  case 49:
  case 52:
  case 74:
  case 115:
  case 118:
  case 119:
  case 189:
  case 191:
  case 192:
  case 194:
  case 195:
  case 205:
  case 245:
  case 250:
    return true;
  default:
    return false;
  }
}
bool has_108(int mapper) { return mapper == 206 || mapper == 76 || mapper == 88 || mapper == 95 || mapper == 154; }
bool has_rambo(int mapper) { return mapper == 64 || mapper == 158; }

} // namespace

bool Cartridge::write_mmc3(std::uint16_t address, std::uint8_t value) {
  const bool whole = has_mmc3(mapper_);
  if (!whole && !has_108(mapper_) && !has_rambo(mapper_)) {
    return false;
  }
  // The registers beside the chip
  if (address < 0x8000) {
    const bool ram_on = (reg_[kRam] & 0xC0) == 0x80;
    switch (mapper_) {
    case 4:
      if (submapper_ == 1 && address >= 0x7000 && (reg_[kSelect] & 0x20) != 0 && !ram_.empty()) {
        const unsigned both = (address & 0x200U) != 0 ? 0xC0U : 0x30U;
        if ((reg_[kRam] & both) == both) {
          ram_[(address & 0x3FFU) % ram_.size()] = value;
        }
      }
      break;
    case 12:
      if (address >= 0x4100 && address < 0x6000) {
        reg_[kOuter] = value;
      }
      break;
    case 37:
    case 47:
    case 49:
      if (address >= 0x6000 && ram_on) {
        reg_[kOuter] = value;
      }
      break;
    case 52:
      if (address >= 0x6000 && ram_on && (reg_[kOuter] & 0x80) == 0) {
        reg_[kOuter] = value;
      }
      break;
    case 45:
      if (address >= 0x6000 && (reg_[kOuter + 3] & 0x40) == 0) { // four registers, one after the other
        const std::size_t which = reg_[15] & 3U;
        reg_[kOuter + which] = value;
        reg_[15] = static_cast<std::uint8_t>((which + 1) & 3);
      }
      break;
    case 115:
      if (address >= 0x6000) {
        reg_[kOuter + (address & 1U)] = value;
      }
      break;
    case 189:
      if (address >= 0x4100 && address < 0x6000) {
        reg_[kOuter] = value;
      }
      break;
    case 205:
      if (address >= 0x6000) {
        reg_[kOuter] = value;
      }
      break;
    default:
      return true;
    }
    map();
    return true;
  }

  unsigned reg = (address >> 12 & 6U) | (address & 1U);
  if (mapper_ == 250) { // the wires are others: the data on the address lines
    value = static_cast<std::uint8_t>(address);
    reg = (address >> 12 & 6U) | (address >> 10 & 1U);
  }
  if (has_108(mapper_)) {
    if (mapper_ == 154) {
      reg_[kNames] = value >> 6 & 1;
    }
    if (reg > 1) {
      map();
      return true;
    }
    if (reg == 0) {
      value &= 7;
    }
  }
  switch (reg) {
  case 0:
    reg_[kSelect] = value;
    break;
  case 1: {
    const std::size_t which = reg_[kSelect] & (has_rambo(mapper_) ? 15U : 7U);
    reg_[which == kSelect || which == kNames ? which + 8 : which == 15 ? kThird : which] = value;
    break;
  }
  case 2:
    reg_[kNames] = value;
    break;
  case 3:
    if (!has_rambo(mapper_)) {
      reg_[kRam] = value;
      if (mapper_ == 44) {
        reg_[kOuter] = value & 7;
      }
    }
    break;
  case 4:
    counter_.latch = value;
    break;
  case 5:
    counter_.again = true;
    counter_.count = 0;
    if (has_rambo(mapper_)) {
      counter_.mode = value & 1;
    }
    break;
  case 6:
    counter_.on = false;
    interrupt_ = false;
    reg_[20] = 0;
    break;
  default:
    counter_.on = true;
    break;
  }
  if (reg < 4) {
    map();
  }
  return true;
}

bool Cartridge::map_mmc3() {
  const bool rambo = has_rambo(mapper_);
  if (!has_mmc3(mapper_) && !has_108(mapper_) && !rambo) {
    return false;
  }
  // Banks of 8K for the program and 1K for the picture, in the usual places
  std::array<int, 4> program = {reg_[6], reg_[7], -2, -1};
  std::array<int, 8> picture = {reg_[0] & ~1, reg_[0] | 1, reg_[1] & ~1, reg_[1] | 1,
                                reg_[2],      reg_[3],     reg_[4],      reg_[5]};
  if (rambo) {
    program[2] = reg_[kThird];
    if ((reg_[kSelect] & 0x20) != 0) {
      picture[0] = reg_[0];
      picture[1] = reg_[16];
      picture[2] = reg_[1];
      picture[3] = reg_[17];
    }
    if ((reg_[kSelect] & 0x40) != 0) {
      program = {reg_[kThird], reg_[6], reg_[7], -1};
    }
  } else if ((reg_[kSelect] & 0x40) != 0) {
    std::swap(program[0], program[2]);
  }
  if ((reg_[kSelect] & 0x80) != 0) {
    std::rotate(picture.begin(), picture.begin() + 4, picture.end());
  }

  // The outer banks of those with several games: the last bank is of the part, not of the whole
  int prg_mask = prg_banks(0x2000) - 1;
  int prg_outer = 0;
  int chr_mask = 0xFFFF;
  int chr_outer = 0;
  const int outer = reg_[kOuter];
  switch (mapper_) {
  case 37: {
    const int block = outer & 7;
    prg_mask = block >= 4 && block != 7 ? 15 : 7;
    prg_outer = block < 3 ? 0 : block == 3 ? 8 : block == 7 ? 24 : 16;
    chr_mask = 0x7F;
    chr_outer = (block & 4) << 5;
    break;
  }
  case 44: {
    const int block = std::min(outer, 6);
    prg_mask = block == 6 ? 31 : 15;
    prg_outer = block << 4;
    chr_mask = block == 6 ? 0xFF : 0x7F;
    chr_outer = block << 7;
    break;
  }
  case 45: {
    const int size = reg_[kOuter + 2] & 15;
    chr_mask = size >= 8 ? (1 << (size - 7)) - 1 : 0;
    chr_outer = reg_[kOuter] | (reg_[kOuter + 2] & 0xF0) << 4;
    prg_mask = (reg_[kOuter + 3] & 0x3F) ^ 0x3F;
    prg_outer = reg_[kOuter + 1] | (reg_[kOuter + 2] & 0xC0) << 2;
    break;
  }
  case 47:
    prg_mask = 15;
    prg_outer = (outer & 1) << 4;
    chr_mask = 0x7F;
    chr_outer = (outer & 1) << 7;
    break;
  case 49:
    prg_mask = 15;
    prg_outer = (outer & 0xC0) >> 2;
    chr_mask = 0x7F;
    chr_outer = (outer & 0xC0) << 1;
    break;
  case 52: {
    const int small = outer >> 3 & 1; // 128K of each, else 256K
    const int small_chr = outer >> 6 & 1;
    prg_mask = 31 >> small;
    prg_outer = (outer & (6 | small)) << 4;
    chr_mask = 0xFF >> small_chr;
    chr_outer = (((outer & 4) | (outer >> 4 & 2) | (outer >> 4 & 1)) & (6 | small_chr)) << 7;
    break;
  }
  case 205: {
    const int block = outer & 3;
    prg_mask = block < 2 ? 31 : 15;
    prg_outer = block << 4;
    chr_mask = block < 2 ? 0xFF : 0x7F;
    chr_outer = block << 7;
    break;
  }
  default:
    break;
  }
  for (std::size_t slot = 0; slot < program.size(); ++slot) {
    const int bank = program[slot] < 0 ? prg_mask + 1 + program[slot] : program[slot] & prg_mask;
    prg8(static_cast<int>(slot), prg_outer | bank);
  }
  if (mapper_ == 189) {
    prg32((outer | outer >> 4) & 7);
  } else if (mapper_ == 49 && (outer & 1) == 0) {
    prg32(outer >> 4 & 3);
  } else if (mapper_ == 115 && (outer & 0x80) != 0) {
    if ((outer & 0x20) != 0) {
      prg32(outer >> 1 & 7);
    } else {
      prg16(0, outer & 15);
      prg16(1, outer & 15);
    }
  } else if (mapper_ == 206 && submapper_ == 1) {
    prg32(0);
  }

  // The picture's memory, which in some copies is part ROM, part RAM
  for (std::size_t slot = 0; slot < picture.size(); ++slot) {
    const int bank = picture[slot];
    const int place = static_cast<int>(slot);
    const auto put = [&](bool in_ram, int part) {
      if (in_ram) {
        chr_ram1(place, part);
      } else {
        chr1(place, bank);
      }
    };
    switch (mapper_) {
    case 12:
      chr1(place, bank | ((outer & (slot < 4 ? 0x01 : 0x10)) != 0 ? 0x100 : 0));
      break;
    case 74:
      put(bank == 8 || bank == 9, bank & 1);
      break;
    case 76:
      break;
    case 88:
    case 154:
      chr1(place, slot < 4 ? bank & 0x3F : bank | 0x40);
      break;
    case 95:
      chr1(place, bank & 0x1F);
      break;
    case 115:
      chr1(place, bank | (reg_[kOuter + 1] & 1) << 8);
      break;
    case 119:
      if ((bank & 0x40) != 0) {
        chr_ram1(place, bank & 7);
      } else {
        chr1(place, bank & 0x3F);
      }
      break;
    case 191:
      put((bank & 0x80) != 0, bank & 7);
      break;
    case 192:
      put(bank >= 8 && bank <= 11, bank & 3);
      break;
    case 194:
      put(bank < 2, bank);
      break;
    case 195:
      put(bank < 4, bank);
      break;
    case 245:
      chr1(place, bank & 7);
      break;
    default:
      chr1(place, chr_outer | (bank & chr_mask));
      break;
    }
  }
  if (mapper_ == 76) {
    for (int slot = 0; slot < 4; ++slot) {
      chr2(slot, reg_[2U + static_cast<std::size_t>(slot)] & 0x3F);
    }
  } else if (mapper_ == 245) { // the program's higher half is chosen by the picture's bank
    const int half = (reg_[0] & 2) << 5;
    for (std::size_t slot = 0; slot < program.size(); ++slot) {
      const int bank = program[slot] < 0 ? 64 + program[slot] : program[slot] & 0x3F;
      prg8(static_cast<int>(slot), half | bank);
    }
  }

  // The names
  switch (mapper_) {
  case 118:
  case 158: // each bank says which page is seen beside it
    for (std::size_t page = 0; page < names_page_.size(); ++page) {
      names(static_cast<int>(page), picture[page] >> 7);
    }
    break;
  case 95:
    for (int page = 0; page < 4; ++page) {
      names(page, reg_[static_cast<std::size_t>(page / 2)] >> 5 & 1);
    }
    break;
  case 154:
    mirror(reg_[kNames] != 0 ? Mirror::High : Mirror::Low);
    break;
  case 76:
  case 88:
  case 206:
    break; // soldered
  default:
    mirror_bit((reg_[kNames] & 1) != 0);
    break;
  }

  // The RAM
  if (mapper_ == 37 || mapper_ == 47 || mapper_ == 49 || (mapper_ == 4 && submapper_ == 1)) {
    ram8(-1, 0, false, false);
  } else if (mapper_ == 4 || mapper_ == 118 || mapper_ == 119) {
    // An MMC6's game in an old file would lose its RAM by the chip's other protection: so only reading is refused
    ram8(-1, 0, (reg_[kRam] & 0x80) != 0 || !game_.detailed, (reg_[kRam] & 0xC0) == 0x80 || !game_.detailed);
  }
  return true;
}

} // namespace vitrine::cores::nes
