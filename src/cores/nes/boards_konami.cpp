// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/bus/nes/ (what some of the registers do), copyright-holders Fabio Priuli

// Konami's chips, the VRC1 to VRC7.

#include "cores/nes/cartridge.h"

namespace vitrine::cores::nes {
namespace {

constexpr std::size_t kMirror = 8;
constexpr std::size_t kMode = 9;   // the VRC4's: the RAM and which half of the program is fixed
constexpr std::size_t kPrg = 10;   // three
constexpr std::size_t kLatch = 15; // the VRC2's one bit at 6000h

bool is_vrc2(int mapper, int submapper) { return mapper == 22 || ((mapper == 23 || mapper == 25) && submapper == 3); }

} // namespace

// Which of a bank's four registers: every board has the chip's two address lines on others of the processor's. A file
// without a submapper doesn't tell which, so both that are in question are taken.
unsigned Cartridge::vrc_register(std::uint16_t address) const {
  const auto line = [&](int which) { return static_cast<unsigned>(address >> which & 1); };
  const auto either = [&](int usual, int other, int low, int high, int low2, int high2) {
    unsigned reg = 0;
    if (submapper_ == usual || submapper_ == 0 || submapper_ == 3) {
      reg |= line(low) | line(high) << 1;
    }
    if (submapper_ == other || submapper_ == 0) {
      reg |= line(low2) | line(high2) << 1;
    }
    return reg;
  };
  switch (mapper_) {
  case 21:
    return either(1, 2, 1, 2, 6, 7);
  case 23:
    return either(1, 2, 0, 1, 2, 3);
  case 25:
    return either(1, 2, 1, 0, 3, 2);
  case 22:
  case 26:
    return line(1) | line(0) << 1;
  default:
    return line(0) | line(1) << 1;
  }
}

// 0 and 1 the halves of what it counts from, 2 the control, 3 the answer.
void Cartridge::write_vrc_counter(unsigned reg, std::uint8_t value) {
  Counter& c = counter_;
  constexpr std::int32_t kDots = 341;
  switch (reg) {
  case 0:
    c.latch = (c.latch & 0xF0) | (value & 0x0F);
    break;
  case 1:
    c.latch = (c.latch & 0x0F) | (value & 0x0F) << 4;
    break;
  case 2:
    c.mode = value & 4;
    c.on = (value & 2) != 0;
    c.again = (value & 1) != 0;
    if (c.on) {
      c.count = c.latch;
      c.part = kDots;
    }
    interrupt_ = false;
    break;
  default:
    c.on = c.again;
    interrupt_ = false;
    break;
  }
}

bool Cartridge::write_konami(std::uint16_t address, std::uint8_t value) {
  const unsigned top = address >> 12;
  switch (mapper_) {
  case 21:
  case 22:
  case 23:
  case 25: {
    if (address < 0x8000) {
      if (address >= 0x6000 && address < 0x7000) {
        reg_[kLatch] = value;
      }
      return true;
    }
    const unsigned reg = vrc_register(address);
    if (top == 8 || top == 10) {
      reg_[kPrg + (top == 10 ? 1U : 0U)] = value & 0x1F;
    } else if (top == 9) {
      reg_[(reg & 2) != 0 && !is_vrc2(mapper_, submapper_) ? kMode : kMirror] = value;
    } else if (top < 15) {
      std::uint16_t& bank = wide_[(top - 11) * 2 + (reg >> 1)];
      if ((reg & 1) == 0) {
        bank = static_cast<std::uint16_t>((bank & 0x1F0) | (value & 0x0F));
      } else {
        bank = static_cast<std::uint16_t>((bank & 0x00F) | (value & 0x1F) << 4);
      }
    } else {
      if (!is_vrc2(mapper_, submapper_)) {
        write_vrc_counter(reg, value);
      }
      return true;
    }
    map();
    return true;
  }
  case 24:
  case 26: {
    if (address < 0x8000) {
      return true;
    }
    const unsigned reg = vrc_register(address);
    switch (top) {
    case 8:
      reg_[kPrg] = value;
      break;
    case 9:
    case 10:
      vrc6_.write(top - 9, reg, value);
      return true;
    case 11:
      if (reg != 3) {
        vrc6_.write(2, reg, value);
        return true;
      }
      reg_[kMirror] = value;
      break;
    case 12:
      reg_[kPrg + 1] = value;
      break;
    case 13:
    case 14:
      wide_[(top - 13) * 4 + reg] = value;
      break;
    default:
      if (reg == 0) {
        counter_.latch = value;
      } else if (reg < 3) {
        write_vrc_counter(reg + 1, value);
      }
      return true;
    }
    map();
    return true;
  }
  case 85: {
    if (address < 0x8000) {
      return true;
    }
    const unsigned high = submapper_ == 1   ? address >> 3 & 1U
                          : submapper_ == 2 ? address >> 4 & 1U
                                            : (address >> 3 | address >> 4) & 1U;
    if (top == 9 && (address & 0x10) != 0 && submapper_ != 1) {
      if ((address & 0x20) != 0) {
        vrc7_.write_data(value);
      } else {
        vrc7_.write_address(value);
      }
      return true;
    }
    const unsigned reg = (top - 8) * 2 + high;
    if (reg < 3) {
      reg_[kPrg + reg] = value;
    } else if (reg >= 4 && reg < 12) {
      wide_[reg - 4] = value;
    } else if (reg == 12) {
      reg_[kMirror] = value;
    } else if (reg == 13) {
      counter_.latch = value;
      return true;
    } else if (reg > 13) {
      write_vrc_counter(reg - 12, value);
      return true;
    }
    map();
    return true;
  }
  case 73:
    if (top < 8) {
      return true;
    }
    if (top < 12) {
      const unsigned shift = (top - 8) * 4;
      counter_.latch = (counter_.latch & ~(0xF << shift)) | (value & 15) << shift;
    } else if (top < 14) {
      write_vrc_counter(top - 10, value);
    } else if (top == 15) {
      reg_[kPrg] = value & 7;
      map();
    }
    return true;
  case 75:
    if (top == 8 || top == 10 || top == 12) {
      reg_[kPrg + (top - 8) / 2] = value & 15;
    } else if (top == 9) {
      reg_[kMirror] = value;
    } else if (top >= 14) {
      wide_[top - 14] = value & 15;
    }
    map();
    return true;
  default:
    return false;
  }
}

bool Cartridge::map_konami() {
  switch (mapper_) {
  case 21:
  case 22:
  case 23:
  case 25: {
    const bool older = is_vrc2(mapper_, submapper_);
    const bool swapped = (reg_[kMode] & 2) != 0;
    prg8(swapped ? 2 : 0, reg_[kPrg]);
    prg8(1, reg_[kPrg + 1]);
    prg8(swapped ? 0 : 2, -2);
    prg8(3, -1);
    for (int slot = 0; slot < 8; ++slot) {
      chr1(slot, wide_[static_cast<std::size_t>(slot)] >> (mapper_ == 22 ? 1 : 0));
    }
    mirror_two(reg_[kMirror] & (older ? 1U : 3U));
    if (!older && game_.detailed) {
      const bool on = (reg_[kMode] & 1) != 0;
      ram8(-1, 0, on, on);
    }
    return true;
  }
  case 24:
  case 26: {
    prg16(0, reg_[kPrg] & 15);
    prg8(2, reg_[kPrg + 1] & 31);
    prg8(3, -1);
    const bool on = (reg_[kMirror] & 0x80) != 0;
    ram8(-1, 0, on, on);
    mirror_two(reg_[kMirror] >> 2 & 3U);
    break;
  }
  case 85: {
    prg8(0, reg_[kPrg] & 63);
    prg8(1, reg_[kPrg + 1] & 63);
    prg8(2, reg_[kPrg + 2] & 63);
    prg8(3, -1);
    const bool on = (reg_[kMirror] & 0x80) != 0;
    ram8(-1, 0, on, on);
    mirror_two(reg_[kMirror] & 3U);
    break;
  }
  case 73:
    prg16(0, reg_[kPrg]);
    prg16(1, -1);
    return true;
  case 75:
    prg8(0, reg_[kPrg]);
    prg8(1, reg_[kPrg + 1]);
    prg8(2, reg_[kPrg + 2]);
    prg8(3, -1);
    chr4(0, wide_[0] | (reg_[kMirror] & 2) << 3);
    chr4(1, wide_[1] | (reg_[kMirror] & 4) << 2);
    mirror_bit((reg_[kMirror] & 1) != 0);
    return true;
  default:
    return false;
  }
  for (int slot = 0; slot < 8; ++slot) {
    chr1(slot, wide_[static_cast<std::size_t>(slot)]);
  }
  return true;
}

} // namespace vitrine::cores::nes
