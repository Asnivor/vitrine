// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/pce/vdp/vdc.cpp (the raster comparison, access slots), Copyright (c) 2004-2025
// ares team, Near et al (ISC, licenses/ares-ISC.txt)
#include "devices/video/huc6270/huc6270.h"

#include <algorithm>

namespace vitrine::devices {

int HuC6270::increment() const {
  constexpr int kSteps[] = {1, 32, 64, 128}; // CR.IW (H7-6)
  return kSteps[(registers_[Cr] >> 11) & 3];
}

std::uint16_t HuC6270::load(int address) const {
  if ((address & 0x8000) == 0) {
    return vram_[address & 0x7fff];
  }
  return upper_.empty() ? std::uint16_t{0} : upper_[static_cast<std::size_t>(address & 0x7fff)];
}

void HuC6270::store(int address, std::uint16_t value) {
  if ((address & 0x8000) == 0) {
    vram_[address & 0x7fff] = value;
  } else if (!upper_.empty()) {
    upper_[static_cast<std::size_t>(address & 0x7fff)] = value;
  }
}

bool HuC6270::needs_vram(int port, bool writing) const {
  return (port & 3) == 3 && (selected_ == Vwr || (writing && selected_ == Marr));
}

bool HuC6270::accessible() const {
  if (dma()) {
    return false;
  }
  int position = dot_ - start_;
  if (!active_ || position < 0 || position >= width_) {
    return true;
  }
  // MWR.VM table (H7-7). In four-clock mode BAT and CG consume all eight dots.
  switch (mode_ & 3) {
  case 0:
    return (position & 1) == 0;
  case 3:
    return false;
  default:
    return (position & 7) == 2;
  }
}

std::uint8_t HuC6270::read(int port) {
  switch (port & 3) {
  case 0: {
    auto result = status_; // SR read acknowledges all six causes together.
    status_ = 0;
    return result;
  }
  case 2:
    return selected_ == Vwr ? static_cast<std::uint8_t>(buffer_) : 0;
  case 3:
    if (selected_ == Vwr) {
      auto high = static_cast<std::uint8_t>(buffer_ >> 8);
      registers_[Marr] = static_cast<std::uint16_t>(registers_[Marr] + increment());
      buffer_ = load(registers_[Marr]);
      return high;
    }
    break;
  }
  return 0;
}

void HuC6270::write(int port, std::uint8_t data) {
  if ((port & 3) == 0) {
    selected_ = data & 31;
    return;
  }
  if ((port & 3) == 1) {
    return;
  }
  bool high = (port & 1) != 0;
  auto& value = registers_[selected_];
  value = static_cast<std::uint16_t>(high ? (value & 255) | (data << 8) : (value & 0xff00) | data);
  switch (selected_) {
  case Marr:
    buffer_ = load(value);
    break; // VRR prefetch
  case Vwr:
    if (high) {
      store(registers_[Mawr], value);
      registers_[Mawr] = static_cast<std::uint16_t>(registers_[Mawr] + increment());
    }
    break;
  case Byr:
    scroll_ = value & 511;
    break; // both halves reload the live counter
  case Lenr:
    if (high && !active_) {
      copying_ = true;
      dma_phase_ = 0;
    }
    break;
  case Dvssr:
    if (high) {
      queued_ = true;
    } // H7-12, the next vertical blank starts the copy
    break;
  }
}

void HuC6270::transfer(int dots) {
  // Each VRAM copy needs a read slot and a write slot. Keep partial progress
  // across calls so a state can be taken between words.
  dma_phase_ += dots;
  while (dma_phase_ >= 2 && dma()) {
    dma_phase_ -= 2;
    if (copying_) {
      auto& source = registers_[Sour];
      auto& target = registers_[Desr];
      store(target, load(source));
      source = static_cast<std::uint16_t>(source + ((registers_[Dcr] & 4) != 0 ? -1 : 1));
      target = static_cast<std::uint16_t>(target + ((registers_[Dcr] & 8) != 0 ? -1 : 1));
      if (registers_[Lenr]-- == 0) {
        copying_ = false;
        if ((registers_[Dcr] & 2) != 0) {
          status_ |= CopyEnd;
        }
      }
    } else {
      satb_[sat_index_] = load(registers_[Dvssr] + sat_index_);
      if (++sat_index_ == 256 && (registers_[Dcr] & 1) != 0) {
        status_ |= SatEnd;
      }
    }
  }
  if (!dma()) {
    dma_phase_ = 0;
  }
}

void HuC6270::begin_line(int line) {
  if (line == 0) {
    // VSW and VDS encode N-1 and N-2. A VCE sync ends even an oversized display.
    first_ = (registers_[Vpr] & 31) + (registers_[Vpr] >> 8) + 3;
    end_ = std::min(261, first_ + (registers_[Vdr] & 511) + 1);
    burst_ = (registers_[Cr] & 0xc0) == 0;
  }
  row_ = line - first_;
  // The counter reloads just before display, not at VCE sync. Monster Lair
  // uses $13f during the following vertical blank to select its score panel.
  if (row_ == -1) {
    raster_ = 64;
  }
  active_ = !burst_ && row_ >= 0 && line < end_;
  if (row_ == 0 && active_) {
    copying_ = false; // H7-4: cancellation does not signal DV.
  }
  if (line == end_) {
    mode_ = registers_[Mwr] & 15;
    if ((registers_[Cr] & 8) != 0) {
      status_ |= Vblank;
    }
    if (queued_ || (registers_[Dcr] & 16) != 0) {
      sat_index_ = 0;
      queued_ = false;
      if (!copying_) {
        dma_phase_ = 0;
      }
    }
  }
  dot_ = 0;
  start_ = 8 * (1 + std::max(2, (registers_[Hsr] >> 8) & 127));
  width_ = 8 * (1 + (registers_[Hdr] & 127));
  collision_dot_ = -1;
  dots_.fill(burst_ ? 0 : 256);
}

void HuC6270::advance(int dots) {
  if (dma()) {
    transfer(dots);
  }
  int next = dot_ + dots;
  if (active_ && dot_ < start_ && next >= start_) {
    display();
  }
  // RCR $40 requests the first display line. The comparison occurs four dots
  // before the preceding HDW ends (ares VDC hclock).
  int compare = start_ + width_ - 4;
  if (dot_ < compare && next >= compare && raster_ >= 0) {
    if (raster_ == (registers_[Rcr] & 1023) && (registers_[Cr] & 4) != 0) {
      status_ |= Raster;
    }
    raster_ = (raster_ + 1) & 1023;
  }
  if (dot_ < collision_dot_ && next >= collision_dot_ && (registers_[Cr] & 1) != 0) {
    status_ |= Collision;
  }
  dot_ = next;
}

int HuC6270::dots_to_event() const {
  int next = kMaxWidth;
  for (const int event : {start_, start_ + width_ - 4, collision_dot_}) {
    if (event > dot_) {
      next = std::min(next, event - dot_);
    }
  }
  if (dma()) { // two dots a word
    const int words = copying_ ? registers_[Lenr] + 1 : 256 - sat_index_;
    next = std::min(next, std::max(1, words * 2 - dma_phase_));
  }
  return next;
}

void HuC6270::display() {
  // H7-7. A write during the preceding display takes effect here as BYR+1.
  scroll_ = row_ == 0 ? registers_[Byr] & 511 : (scroll_ + 1) & 511;
  if (start_ >= kMaxWidth) {
    return;
  }
  std::fill_n(dots_.data() + start_, std::min(width_, kMaxWidth - start_), 0);
  if ((registers_[Cr] & 0x80) != 0) {
    background();
  }
  if ((registers_[Cr] & 0x40) != 0) {
    sprites();
  }
}

void HuC6270::background() {
  constexpr int kColumns[] = {32, 64, 128, 128};
  int columns = kColumns[(registers_[Mwr] >> 4) & 3];
  int rows = (registers_[Mwr] & 64) != 0 ? 64 : 32;
  int base = ((scroll_ >> 3) & (rows - 1)) * columns;
  int limit = std::min(width_, kMaxWidth - start_);
  for (int x = 0; x < limit;) {
    int source = x + registers_[Bxr];
    int tile = load(base + ((source >> 3) & (columns - 1)));
    int address = ((tile & 4095) << 4) + (scroll_ & 7);
    int low = load(address);
    int high = load(address + 8);
    if ((mode_ & 3) == 3) { // MWR.CM selects one pair of planes.
      if ((registers_[Mwr] & 128) != 0) {
        low = high;
      }
      high = 0;
    }
    for (int bit = 7 - (source & 7); bit >= 0 && x < limit; --bit, ++x) {
      int colour =
          ((low >> bit) & 1) | ((low >> (bit + 7)) & 2) | (((high >> bit) & 1) << 2) | (((high >> (bit + 8)) & 1) << 3);
      if (colour != 0) {
        dots_[start_ + x] = static_cast<std::uint16_t>(((tile >> 8) & 0xf0) | colour);
      }
    }
  }
}

void HuC6270::sprites() {
  // SAT order determines the winner even when that sprite is behind the BAT.
  // Track the owner separately so a hidden sprite zero still collides.
  std::array<std::uint8_t, kMaxWidth> owner{};
  int slots = 0;
  for (int entry = 0; entry < 64; ++entry) {
    const auto* sprite = satb_.data() + 4 * entry;
    int flags = sprite[3];
    constexpr int kHeights[] = {16, 32, 64, 64};
    int height = kHeights[(flags >> 12) & 3];
    int y = row_ + 64 - (sprite[0] & 1023);
    if (y < 0 || y >= height) {
      continue;
    }
    if ((flags & 0x8000) != 0) {
      y = height - 1 - y;
    } // vertical flip
    int left = (sprite[1] & 1023) - 32;
    int halves = (flags & 0x100) != 0 ? 2 : 1;
    int pattern = (sprite[2] >> 1) & 1023;
    pattern &= ~((height / 16 - 1) * 2 + halves - 1);
    bool reverse = (flags & 0x800) != 0;
    for (int half = 0; half < halves; ++half) {
      if (slots++ == kSpriteSlots) {
        if ((registers_[Cr] & 2) != 0) {
          status_ |= Overflow;
        }
        return;
      }
      int tile = pattern + 2 * (y >> 4) + (reverse ? halves - 1 - half : half);
      int address = 64 * tile + (y & 15);
      int planes = (mode_ & 12) == 4 ? 2 : 4;
      if (planes == 2 && (sprite[2] & 1) != 0) {
        address += 32;
      }
      int bits[4] = {};
      for (int plane = 0; plane < planes; ++plane) {
        bits[plane] = load(address + 16 * plane);
      }
      for (int pixel = 0; pixel < 16; ++pixel) {
        int x = left + 16 * half + pixel;
        if (x < 0 || x >= width_ || start_ + x >= kMaxWidth) {
          continue;
        }
        int bit = reverse ? pixel : 15 - pixel;
        int colour = 0;
        for (int plane = 0; plane < planes; ++plane) {
          colour |= ((bits[plane] >> bit) & 1) << plane;
        }
        if (colour == 0) {
          continue;
        }
        if (owner[x] == 1 && (collision_dot_ < 0 || start_ + x + 1 < collision_dot_)) {
          collision_dot_ = start_ + x + 1;
        }
        if (owner[x] != 0) {
          continue;
        }
        owner[x] = static_cast<std::uint8_t>(entry + 1);
        auto& output = dots_[start_ + x];
        if ((flags & 0x80) != 0 || output == 0) {
          output = static_cast<std::uint16_t>(256 + 16 * (flags & 15) + colour);
        }
      }
    }
  }
}
} // namespace vitrine::devices
