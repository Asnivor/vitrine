// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/atarist/mega_ste.h"

#include <algorithm>
#include <bit>
#include <span>

namespace vitrine::cores::atarist {
namespace {
constexpr std::uint32_t kSerial = 0xff8c80;  // the Z8530: control and data of channel A, then of B, on odd addresses
constexpr std::uint32_t kUnit = 0xff8e00;    // the System Control Unit, on odd addresses
constexpr std::uint32_t kControl = 0xff8e20; // the cache and the clock, at +1
constexpr int kSerialClock = 3672000;        // the ports' own crystal

enum UnitRegister { kSystemMask, kSystemState, kSystemRequest, kVmeRequest, kGeneral1, kGeneral2, kVmeMask, kVmeState };
constexpr int kLevel5 = 1 << 5;
constexpr int kLevel6 = 1 << 6;
constexpr int kOnVme = kLevel5 | kLevel6; // wired through the VME bus's mask, though the chips are on the board
constexpr int kSoftware = 1 << 1;
constexpr int kTagBits = 10;
} // namespace

MegaSte::MegaSte(int frequency)
    : serial_({static_cast<std::uint64_t>(frequency), 1, static_cast<std::uint32_t>(frequency), kSerialClock}) {}

void MegaSte::reset() {
  serial_.reset(now_);
  control_ = 0;
  unit_.fill(0);
  unit_[kGeneral1] = 1; // TOS 2 crashes without it (Hatari scu_vme.c SCU_Reset)
  flush_cache();
}

void MegaSte::advance(int cycles) {
  now_ += static_cast<std::uint64_t>(cycles);
  if (serial_.next_event() <= now_) {
    serial_.advance(now_);
  }
}

bool MegaSte::cached(std::uint32_t address, bool write, bool word) {
  if ((control_ & kCache) == 0) {
    return false;
  }
  const auto line = (address >> 1) & (kLines - 1);
  const auto tag = flushes_ << kTagBits | ((address >> 14) & ((1u << kTagBits) - 1));
  const bool hit = lines_[line] == tag;
  if (!write || word) {
    // a byte written changes a word that is there already, but doesn't bring one in
    lines_[line] = tag;
  }
  return hit && !write;
}

void MegaSte::flush_cache() {
  if (++flushes_ >> (32 - kTagBits) != 0) {
    lines_.fill(0);
    flushes_ = 1;
  }
}

int MegaSte::level(int waiting) const {
  waiting |= (unit_[kSystemRequest] & 1) != 0 ? kSoftware : 0;
  waiting |= serial_.irq() ? kLevel5 : 0;
  const int seen = (waiting & unit_[kSystemMask] & ~kOnVme) | (waiting & unit_[kVmeMask] & kOnVme);
  return std::max(0, std::bit_width(static_cast<unsigned>(seen & 0xfe)) - 1);
}

std::optional<std::uint8_t> MegaSte::access(std::uint32_t address, bool write, std::uint8_t value, int& waiting) {
  const bool odd = (address & 1) != 0;
  if (address >= kSerial && address < kSerial + 8) {
    if (!odd) {
      return 0xff;
    }
    const int channel = (address & 4) == 0 ? devices::Z8530::kChannelA : devices::Z8530::kChannelB;
    const bool data = (address & 2) != 0;
    if (write) {
      data ? serial_.write_data(channel, value, now_) : serial_.write_control(channel, value, now_);
      return 0;
    }
    return data ? serial_.read_data(channel, now_) : serial_.read_control(channel, now_);
  }
  if (address >= kControl && address < kControl + 4) {
    if (address != kControl + 1) {
      return 0xff;
    }
    if (write) {
      // the cache only works at 16 MHz: asked for at 8, its bit doesn't stay on (Hatari ioMemTabSTE.c)
      control_ = static_cast<std::uint8_t>((value & kFast) != 0 ? value : value & ~kCache);
      if ((control_ & kCache) == 0) {
        flush_cache();
      }
    }
    return control_;
  }
  if (address >= kUnit && address < kUnit + 16) {
    if (!odd) {
      return 0xff;
    }
    const auto reg = (address - kUnit) / 2;
    if (reg == kSystemState || reg == kVmeState) {
      const int all = waiting | ((unit_[kSystemRequest] & 1) != 0 ? kSoftware : 0) | (serial_.irq() ? kLevel5 : 0);
      return static_cast<std::uint8_t>(reg == kVmeState ? all & kOnVme : all & ~kOnVme);
    }
    if (reg == kSystemMask) {
      waiting &= ~(kHblank | kVblank);
    }
    if (write) {
      unit_[reg] = value;
    }
    return unit_[reg];
  }
  return std::nullopt;
}

void MegaSte::sync_state(emu::StateArchive& archive) {
  archive.section("MegaSTE", 1, [&] {
    serial_.sync_state(archive);
    archive.sync("Now", now_);
    archive.sync("Control", control_);
    archive.sync_array("Unit", std::span(unit_));
    archive.sync_array("Lines", std::span(lines_));
    archive.sync("Flushes", flushes_);
  });
}
} // namespace vitrine::cores::atarist
