// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/pce/cartridge/board/arcade-card-pro.cpp, Copyright (c) 2004-2025 ares team,
// Near et al (ISC, licenses/ares-ISC.txt)
// Derived from: MAME @ db241df3f0 src/devices/bus/pce/pce_acard.cpp (rotation), BSD-3-Clause,
// licenses/MAME-pcengine-BSD-3-Clause.txt

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <bit>
#include <cstdint>
#include <vector>

namespace vitrine::cores::pcengine {

// The four 8K bank windows alias the four data ports, not contiguous DRAM.
class ArcadeCard {
public:
  std::vector<std::uint8_t> ram_;

  void reset() {
    ram_.assign(2 * 1024 * 1024, 0);
    pages_ = {};
    value_ = 0;
    shift_ = rotate_ = 0;
  }
  std::uint8_t peek(int page) const { return ram_[pages_[page].address()]; }

  std::uint8_t read(int port) {
    if (port >= 0x1a00 && port < 0x1a80) {
      auto& page = pages_[(port >> 4) & 3];
      const int reg = port & 15;
      if (reg < 2) {
        return ram_[page.next()];
      }
      if (reg <= 4) {
        return static_cast<std::uint8_t>(page.base >> ((reg - 2) * 8));
      }
      if (reg <= 8) {
        return static_cast<std::uint8_t>((reg <= 6 ? page.offset : page.step) >> ((reg & 1) ? 0 : 8));
      }
      return reg == 9 ? page.control : 255;
    }
    switch (port) {
    case 0x1ae0:
    case 0x1ae1:
    case 0x1ae2:
    case 0x1ae3:
      return static_cast<std::uint8_t>(value_ >> ((port & 3) * 8));
    case 0x1ae4:
      return shift_;
    case 0x1ae5:
      return rotate_;
    case 0x1afd:
      return 0;
    case 0x1afe:
      return 0x10;
    case 0x1aff:
      return 0x51;
    default:
      return 255;
    }
  }

  void write(int port, std::uint8_t data) {
    if (port >= 0x1a00 && port < 0x1a80) {
      auto& page = pages_[(port >> 4) & 3];
      const int reg = port & 15;
      if (reg < 2) {
        ram_[page.next()] = data;
      } else if (reg <= 4) {
        put(page.base, reg - 2, data);
      } else if (reg <= 6) {
        put(page.offset, reg - 5, data);
      } else if (reg <= 8) {
        put(page.step, reg - 7, data);
      } else if (reg == 9) {
        page.control = data & 127;
      }
      // The add can be triggered by either offset byte or by a separate strobe.
      const int trigger = page.control >> 5;
      if ((reg == 5 && trigger == 1) || (reg == 6 && trigger == 2) || (reg == 10 && trigger == 3)) {
        page.base = (page.base + page.displacement()) & 0xffffff;
      }
    } else if (port >= 0x1ae0 && port <= 0x1ae3) {
      put(value_, port & 3, data);
    } else if (port == 0x1ae4) {
      shift_ = data & 15;
      value_ = shift_ < 8 ? value_ << shift_ : value_ >> (16 - shift_);
    } else if (port == 0x1ae5) {
      rotate_ = data & 15;
      value_ = std::rotl(value_, rotate_ < 8 ? rotate_ : rotate_ - 16);
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.sync_array("DRAM", std::span(ram_));
    archive.sync("Value", value_);
    archive.sync("Shift", shift_);
    archive.sync("Rotate", rotate_);
    for (auto& page : pages_) {
      archive.sync("Base", page.base);
      archive.sync("Offset", page.offset);
      archive.sync("Increment", page.step);
      archive.sync("Control", page.control);
    }
  }

private:
  template <class T>
  static void put(T& target, int index, std::uint32_t data) {
    const int shift = index * 8;
    target = static_cast<T>((target & ~(255u << shift)) | (data << shift));
  }
  struct Page {
    std::uint32_t base = 0;
    std::uint16_t offset = 0, step = 0;
    std::uint8_t control = 0;
    std::uint32_t displacement() const { return offset - ((control & 8) ? 65536u : 0u); }
    std::uint32_t address() const { return (base + ((control & 2) ? displacement() : 0)) & 0x1fffff; }
    std::uint32_t next() {
      const auto current = address();
      if (control & 1) {
        if (control & 16) {
          base = (base + step) & 0xffffff;
        } else {
          offset += step;
        }
      }
      return current;
    }
  };
  std::array<Page, 4> pages_{};
  std::uint32_t value_ = 0;
  std::uint8_t shift_ = 0, rotate_ = 0;
};
} // namespace vitrine::cores::pcengine
