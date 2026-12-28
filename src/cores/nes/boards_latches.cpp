// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/nes/ (what some of the registers do), copyright-holders Fabio Priuli

// The boards of a few ordinary chips, which keep a written byte or its address, and most cartridges with many games.
// reg_[0] is the byte and wide_[0] the address, unless said otherwise.

#include "cores/nes/cartridge.h"

namespace vitrine::cores::nes {
namespace {

enum class Where : std::uint8_t { Nowhere, High, Ram, Low, Special };

// Where such a board listens.
Where listens(int mapper) {
  switch (mapper) {
  case 0:
  case 60:
    return Where::Nowhere;
  case 38:
  case 86:
  case 87:
  case 101:
  case 140:
  case 184:
  case 41:
  case 246:
  case 34:
  case 111:
  case 31:
  case 28:
  case 57:
  case 71:
  case 72:
  case 92:
  case 97:
  case 96:
  case 150:
  case 243:
  case 185:
  case 225:
  case 226:
  case 230:
  case 232:
  case 234:
  case 244:
  case 255:
    return Where::Special;
  case 79:
  case 113:
  case 133:
  case 145:
  case 146:
  case 147:
  case 240:
    return Where::Low;
  default:
    return Where::High;
  }
}
// Those on which the ROM talks at the same time as the processor, always.
bool has_conflict(int mapper) {
  switch (mapper) {
  case 11:
  case 66:
  case 70:
  case 77:
  case 78:
  case 89:
  case 93:
  case 144:
  case 148:
  case 149:
  case 152:
    return true;
  default:
    return false;
  }
}

} // namespace

// The cartridge with fifteen games that calls itself Maxi listens to reading.
void Cartridge::read_maxi(std::uint16_t address, std::uint8_t value) {
  const bool first = address >= 0xFF80 && address < 0xFFA0;
  const bool second = address >= 0xFFE8 && address < 0xFFF8;
  if (first && (reg_[0] & 0x3F) == 0) {
    reg_[0] = value;
    map();
  } else if (second && reg_[1] != value) {
    reg_[1] = value;
    map();
  }
}

bool Cartridge::write_latches(std::uint16_t address, std::uint8_t value) {
  const unsigned top = address >> 12;
  switch (listens(mapper_)) {
  case Where::Nowhere:
    return true;
  case Where::High:
    if (address < 0x8000) {
      return true;
    }
    if (submapper_ == 2 || has_conflict(mapper_)) {
      // Death Race's board lets the ROM win the lowest bit
      value = conflict(address, static_cast<std::uint8_t>(mapper_ == 144 ? value | 1 : value));
    }
    break;
  case Where::Ram:
    if (top != 6 && top != 7) {
      return true;
    }
    break;
  case Where::Low:
    if (address >= 0x6000 || (address & 0x100) == 0 || (mapper_ == 147 && (address & 3) != 2)) {
      return true;
    }
    break;
  case Where::Special:
    switch (mapper_) {
    case 38:
      if (top != 7) {
        return true;
      }
      break;
    case 86:
      if (top != 6) {
        return true;
      }
      break;
    case 87:
    case 101:
    case 140:
    case 184:
      if (top != 6 && top != 7) {
        return true;
      }
      break;
    case 41: // the address, then a byte that counts only for some games
      if (address >= 0x6000 && address < 0x6800) {
        break;
      }
      if (address >= 0x8000 && (wide_[0] & 4) != 0) {
        reg_[1] = conflict(address, value);
        map();
      }
      return true;
    case 246:
      if (address >= 0x6000 && address < 0x6800) {
        reg_[address & 7] = value;
        map();
      }
      return true;
    case 34:
      if (address >= 0x7FFD && address < 0x8000) {
        reg_[address - 0x7FFDU] = value;
      } else if (address >= 0x8000 && submapper_ != 1) {
        reg_[0] = submapper_ == 2 ? conflict(address, value) : value;
      }
      map();
      return true;
    case 111:
      if (top != 5 && top != 7) {
        return true;
      }
      break;
    case 31:
      if (top == 5) {
        reg_[address & 7] = value;
        map();
      }
      return true;
    case 28:
      if (top == 5) {
        reg_[4] = static_cast<std::uint8_t>((value >> 6 & 2) | (value & 1));
      } else if (address >= 0x8000) {
        reg_[reg_[4] & 3U] = value;
        if (reg_[4] < 2 && (reg_[2] & 2) == 0) {
          reg_[2] = static_cast<std::uint8_t>((reg_[2] & 0xFE) | (value >> 4 & 1));
        }
        map();
      }
      return true;
    case 57:
      if (address >= 0x8000) {
        reg_[address >> 11 & 1U] = value;
        map();
      }
      return true;
    case 71:
      if (address >= 0xC000) {
        reg_[0] = value;
      } else if (top == 9) {
        reg_[1] = value;
      }
      map();
      return true;
    case 72:
    case 92: // each bank is taken as its bit goes high
      if (address >= 0x8000) {
        value = conflict(address, value);
        const int rises = value & ~reg_[0];
        reg_[0] = value;
        if ((rises & 0x80) != 0) {
          reg_[1] = value & 15;
        }
        if ((rises & 0x40) != 0) {
          reg_[2] = value & 15;
        }
        map();
      }
      return true;
    case 97:
      if (address >= 0x8000 && address < 0xC000) {
        break;
      }
      return true;
    case 96:
      if (address >= 0x8000) {
        reg_[0] = conflict(address, value); // the second is what the names' address says
        map();
      }
      return true;
    case 150:
    case 243:
      if (address < 0x6000 && (address & 0x100) != 0) {
        if ((address & 1) == 0) {
          reg_[8] = value & 7;
        } else {
          reg_[reg_[8] & 7U] = value;
          map();
        }
      }
      return true;
    case 185:
      if (address >= 0x8000) {
        break;
      }
      return true;
    case 225:
    case 255:
      if (address >= 0x5800 && address < 0x6000) {
        reg_[address & 3] = value & 15;
        return true;
      }
      if (address >= 0x8000) {
        wide_[0] = address;
        map();
      }
      return true;
    case 226:
      if (address >= 0x8000) {
        reg_[address & 1] = value;
        map();
      }
      return true;
    case 230: // the second says whether it is the first of the two cartridges in it
    case 233:
      if (address >= 0x8000) {
        reg_[0] = value;
        map();
      }
      return true;
    case 232:
      if (address >= 0x8000) {
        reg_[address < 0xC000 ? 1 : 0] = value;
        map();
      }
      return true;
    case 244:
      if (address >= 0x8065 && address < 0x80A5) {
        reg_[0] = static_cast<std::uint8_t>((address - 0x8065U) & 3U);
      } else if (address >= 0x80A5 && address < 0x80E5) {
        reg_[1] = static_cast<std::uint8_t>((address - 0x80A5U) & 7U);
      }
      map();
      return true;
    default:
      return true;
    }
    break;
  }
  reg_[0] = value;
  wide_[0] = address;
  map();
  return true;
}

bool Cartridge::map_latches() {
  const int value = reg_[0];
  const int address = wide_[0];
  const auto bit = [](int of, int which) { return (of >> which & 1) != 0; };
  const auto page = [&](bool second) { mirror(second ? Mirror::High : Mirror::Low); };
  // Two banks of 16K: the same twice, or a pair
  const auto pair = [&](int bank, bool twice) {
    prg16(0, twice ? bank : bank & ~1);
    prg16(1, twice ? bank : bank | 1);
  };
  const auto first = [&](int bank) { // and the last stays
    prg16(0, bank);
    prg16(1, -1);
  };
  switch (mapper_) {
  case 0:
    return true;

  // ---- one byte ----
  case 2:
    first(value);
    return true;
  case 3:
  case 101:
    chr8(value);
    return true;
  case 185: { // the picture's ROM answers only if the byte is right: a lock
    const bool open = submapper_ >= 4 ? (value & 3) == submapper_ - 4 : (value & 15) != 0 && value != 0x13;
    if (!open) {
      chr_page_.fill(nothing_.data());
    }
    return true;
  }
  case 7:
    prg32(value & 15);
    page(bit(value, 4));
    return true;
  case 11:
  case 144:
    prg32(value & 15);
    chr8(value >> 4);
    return true;
  case 13:
    chr4(0, 0);
    chr4(1, value & 3);
    return true;
  case 29:
    first(value >> 2 & 7);
    chr8(value & 3);
    return true;
  case 30:
    first(value & 31);
    chr8(value >> 5 & 3);
    if (submapper_ == 15) {
      page(bit(value, 7));
    }
    return true;
  case 34:
    prg32(value);
    if (game_.chr.size() > 0x2000) {
      chr4(0, reg_[1]);
      chr4(1, reg_[2]);
    }
    return true;
  case 38:
    prg32(value & 3);
    chr8(value >> 2 & 3);
    return true;
  case 66:
    prg32(value >> 4 & 3);
    chr8(value & 3);
    return true;
  case 70:
  case 152:
    first(value >> 4 & 7);
    chr8(value & 15);
    if (mapper_ == 152) {
      page(bit(value, 7));
    }
    return true;
  case 71:
    first(value);
    if (submapper_ == 1) {
      page(bit(reg_[1], 4));
    }
    return true;
  case 72:
    first(reg_[1]);
    chr8(reg_[2]);
    return true;
  case 92:
    prg16(0, 0);
    prg16(1, reg_[1]);
    chr8(reg_[2]);
    return true;
  case 77: // 2K of ROM, and RAM for the rest and for two more pages of names
    prg32(value & 15);
    chr2(0, value >> 4);
    for (int slot = 2; slot < 8; ++slot) {
      chr_ram1(slot, slot);
    }
    mirror(Mirror::Four);
    return true;
  case 78:
    first(value & 7);
    chr8(value >> 4);
    if (submapper_ == 3) {
      mirror_bit(!bit(value, 3));
    } else {
      page(bit(value, 3));
    }
    return true;
  case 79:
  case 146:
    prg32(value >> 3 & 1);
    chr8(value & 7);
    return true;
  case 113:
    prg32(value >> 3 & 7);
    chr8((value & 7) | (value >> 3 & 8));
    mirror_bit(!bit(value, 7));
    return true;
  case 86:
    prg32(value >> 4 & 3);
    chr8((value & 3) | (value >> 4 & 4));
    return true;
  case 87:
    chr8((value >> 1 & 1) | (value << 1 & 2));
    return true;
  case 89:
    first(value >> 4 & 7);
    chr8((value & 7) | (value >> 4 & 8));
    page(bit(value, 3));
    return true;
  case 93:
    first(value >> 4 & 7);
    return true;
  case 94:
    first(value >> 2 & 7);
    return true;
  case 97:
    prg16(0, -1);
    prg16(1, value & 15);
    mirror_bit(!bit(value, 7));
    return true;
  case 96:
    prg32(value & 3);
    chr4(0, (value & 4) | reg_[1]);
    chr4(1, (value & 4) | 3);
    return true;
  case 107:
    prg32(value >> 1);
    chr8(value);
    return true;
  case 111: // the pages of names are in the picture's 32K of RAM as well
    prg32(value & 15);
    chr8(value >> 4 & 1);
    for (std::size_t which = 0; which < names_page_.size() && chr_ram_.size() >= 0x8000; ++which) {
      names_page_[which] = chr_ram_.data() + 0x4000 + (bit(value, 5) ? 0x2000 : 0) + which * 0x400;
    }
    return true;
  case 133:
    prg32(value >> 2 & 1);
    chr8(value & 3);
    return true;
  case 140:
    prg32(value >> 4 & 3);
    chr8(value & 15);
    return true;
  case 145:
  case 149:
    chr8(value >> 7);
    return true;
  case 147:
    prg32((value >> 6 & 2) | (value >> 2 & 1));
    chr8(value >> 3 & 15);
    return true;
  case 148:
    prg32(value >> 3 & 1);
    chr8(value & 7);
    return true;
  case 177:
    prg32(value & 31);
    mirror_bit(bit(value, 5));
    return true;
  case 180:
    prg16(0, 0);
    prg16(1, value & 7);
    return true;
  case 184:
    chr4(0, value & 7);
    chr4(1, (value >> 4 & 7) | 4);
    return true;
  case 240:
    prg32(value >> 4);
    chr8(value & 15);
    return true;
  case 241:
    prg32(value);
    return true;

  // ---- several bytes ----
  case 28: { // Action 53: a game's part of the ROM, and in it banks as three common boards have them
    const int mode = reg_[2];
    const int size = mode >> 4 & 3;
    const int mask = (2 << size) - 1;
    const int outer = reg_[3] << 1;
    const auto place = [&](int inner) { return (outer & ~mask) | (inner & mask); };
    chr8(value & 3);
    mirror(std::array{Mirror::Low, Mirror::High, Mirror::Vertical,
                      Mirror::Horizontal}[static_cast<std::size_t>(mode & 3)]);
    if ((mode & 8) == 0) {
      prg16(0, place(reg_[1] << 1));
      prg16(1, place(reg_[1] << 1 | 1));
    } else if ((mode & 4) == 0) {
      prg16(0, outer);
      prg16(1, place(reg_[1]));
    } else {
      prg16(0, place(reg_[1]));
      prg16(1, outer | 1);
    }
    return true;
  }
  case 31:
    for (int slot = 0; slot < 8; ++slot) {
      prg_at(8 + slot, reg_[static_cast<std::size_t>(slot)]);
    }
    return true;
  case 60:
    pair(value, true);
    chr8(value);
    return true;
  case 150:
    chr8((reg_[2] << 3 & 8) | (reg_[4] << 2 & 4) | (reg_[6] & 3));
    prg32(reg_[5] != 0 ? reg_[5] & 7 : reg_[2] & 1);
    if ((reg_[7] >> 1 & 3) == 3) {
      mirror(Mirror::Low);
    } else {
      mirror_bit((reg_[7] & 2) != 0);
    }
    return true;
  case 243:
    chr8((reg_[2] << 3 & 8) | (reg_[6] << 1 & 6) | (reg_[4] & 1));
    prg32(reg_[5] & 1);
    mirror_bit((reg_[7] & 1) != 0);
    return true;
  case 232: {
    const int block = submapper_ == 1 ? (reg_[1] >> 4 & 1) | (reg_[1] >> 2 & 2) : reg_[1] >> 3 & 3;
    prg16(0, block << 2 | (value & 3));
    prg16(1, block << 2 | 3);
    return true;
  }
  case 244:
    prg32(value);
    chr8(reg_[1]);
    return true;
  case 246:
    for (int slot = 0; slot < 4; ++slot) {
      // The last begins as FFh, for the processor has to find its start
      prg8(slot, slot == 3 && reg_[3] == 0 ? -1 : reg_[static_cast<std::size_t>(slot)]);
      chr2(slot, reg_[4U + static_cast<std::size_t>(slot)]);
    }
    return true;

  // ---- many games ----
  case 15: {
    const int bank = value & 63;
    switch (address & 3) {
    case 0:
      prg16(0, bank);
      prg16(1, bank ^ 1);
      break;
    case 1:
      prg16(0, bank);
      prg16(1, bank | 7);
      break;
    case 2:
      for (int slot = 0; slot < 4; ++slot) {
        prg8(slot, bank << 1 | value >> 7);
      }
      break;
    default:
      pair(bank, true);
      break;
    }
    mirror_bit(bit(value, 6));
    return true;
  }
  case 41:
    prg32(address & 7);
    chr8((address >> 1 & 12) | (reg_[1] & 3));
    mirror_bit(bit(address, 5));
    return true;
  case 57:
    pair(reg_[1] >> 5, !bit(reg_[1], 4));
    chr8((value & 0x40) >> 3 | (reg_[1] & 4) | (reg_[static_cast<std::size_t>(value >> 7)] & 3));
    mirror_bit(bit(reg_[1], 3));
    return true;
  case 58:
  case 213:
    pair(address & 7, bit(address, 6));
    chr8(address >> 3 & 7);
    mirror_bit(bit(address, 7));
    return true;
  case 61:
    pair((address & 15) << 1 | (address >> 5 & 1), bit(address, 4));
    mirror_bit(bit(address, 7));
    return true;
  case 62:
    pair((address & 0x40) | (address >> 8 & 63), bit(address, 5));
    chr8((address & 31) << 2 | (value & 3));
    mirror_bit(bit(address, 7));
    return true;
  case 200:
    pair(address & 7, true);
    chr8(address & 7);
    mirror_bit(bit(address, 3));
    return true;
  case 201:
    prg32(address & 3);
    chr8(address & 7);
    return true;
  case 202: {
    const int bank = address >> 1 & 7;
    pair(bank, (bank & 6) != 6);
    chr8(bank);
    mirror_bit(bit(address, 0));
    return true;
  }
  case 203:
    pair(value >> 2 & 3, true);
    chr8(value & 3);
    return true;
  case 204:
    pair(address & 7, (address & 6) != 6);
    chr8((address & 6) == 6 ? address & 6 : address & 7);
    mirror_bit(bit(address, 4));
    return true;
  case 212:
    pair(address & 7, !bit(address, 14));
    chr8(address & 7);
    mirror_bit(bit(address, 3));
    return true;
  case 225:
  case 255: {
    const int high = address >> 8 & 0x40;
    pair(high | (address >> 6 & 63), bit(address, 12));
    chr8(high | (address & 63));
    mirror_bit(bit(address, 13));
    return true;
  }
  case 226:
    pair((reg_[1] & 1) << 6 | (value & 0x80) >> 2 | (value & 31), bit(value, 5));
    mirror_bit(!bit(value, 6));
    return true;
  case 227:
  case 242: {
    const int inner = address >> 2 & 7;
    const int outer = (address >> 2 & 0x18) | (address >> 3 & 0x20);
    const bool pairs = bit(address, 0);
    prg16(0, outer | (pairs ? inner & ~1 : inner));
    prg16(1, outer | (bit(address, 7) ? (pairs ? inner | 1 : inner) : bit(address, 9) ? 7 : 0));
    mirror_bit(bit(address, 1));
    return true;
  }
  case 228: { // the third of the four chips isn't there
    int bank = address >> 6 & 0x7F;
    constexpr int kThird = 0x60;
    if ((bank & 0x60) == kThird) {
      bank -= 0x20;
    }
    pair(bank, bit(address, 5));
    chr8((address & 15) << 2 | (value & 3));
    mirror_bit(bit(address, 13));
    return true;
  }
  case 229:
    pair((address & 0x1E) != 0 ? address & 31 : 0, (address & 0x1E) != 0);
    chr8(address & 31);
    mirror_bit(bit(address, 5));
    return true;
  case 230:
    if (reg_[1] == 0) {
      prg16(0, value & 7);
      prg16(1, 7);
      mirror(Mirror::Vertical);
    } else {
      pair((value & 31) + 8, bit(value, 5));
      mirror_bit(!bit(value, 6));
    }
    return true;
  case 231:
    prg16(0, address & 0x1E);
    prg16(1, (address & 0x1E) | (address >> 5 & 1));
    mirror_bit(bit(address, 7));
    return true;
  case 233:
    pair(reg_[1] | (value & 31), bit(value, 5));
    mirror_bit(!bit(value, 6));
    return true;
  case 234: {
    const int first_reg = reg_[0];
    const int second_reg = reg_[1];
    const bool small = bit(first_reg, 6);
    const int outer = first_reg & 15;
    prg32(small ? (outer & 14) | (second_reg & 1) : outer);
    chr8(small ? (outer & 14) << 2 | (second_reg >> 4 & 7) : outer << 2 | (second_reg >> 4 & 3));
    mirror_bit(bit(first_reg, 7));
    return true;
  }
  default:
    return false;
  }
}

} // namespace vitrine::cores::nes
