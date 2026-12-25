// SPDX-License-Identifier: BSD-3-Clause
// Copyright-holders: hap, Couriersud
// Derived from: MAME src/devices/machine/tms6100.cpp @ 1aea20ce3eec79226d6c8b3169e3808b1bc7e8b3
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <utility>
#include <vector>

namespace vitrine::devices {

// Texas Instruments' TMS6100 voice synthesis memory (VSM), the serial speech ROM a TMS5220 reads (README.md).
// The speech chip drives four address lines (ADD1, 2, 4, 8), two mode lines (M0, M1) and a clock; a command is
// taken on the clock's falling edge when M0 or M1 has just risen. Load Address takes the address a nibble at a
// time (five nibbles: 14 address bits and the chip-select bits above them), Read Bit shifts the current byte
// out on ADD8 a bit at a time (least significant first), and Read and Branch replaces the address with the
// 14-bit pointer stored at it. The image holds every chip select's 16K (`rom`, a power of two in size): a
// chip that isn't fitted reads as zeros. With no image at all there is nothing on the pin, which reads as ones.
class Tms6100 {
public:
  explicit Tms6100(std::vector<std::uint8_t> rom) : rom_(std::move(rom)) {
    mask_ = rom_.empty() ? 0 : static_cast<std::uint32_t>(rom_.size() - 1);
  }

  void reset() {
    address_ = 0;
    sa_ = 0;
    count_ = 0;
    prev_cmd_ = 0;
    prev_m_ = 0;
    add_ = 0;
    data_ = 0;
    m0_ = m1_ = clk_ = rck_ = 0;
  }

  void m0(bool state) { m0_ = state ? 1 : 0; }
  void m1(bool state) { m1_ = state ? 1 : 0; }
  void add(std::uint8_t nibble) { add_ = static_cast<std::uint8_t>(nibble & 0x0F); }
  [[nodiscard]] bool data_line() const { return rom_.empty() || (data_ & 8) != 0; }
  void clk(bool state) {
    if (clk_ != 0 && rck_ == 0 && !state) {
      const auto m = static_cast<std::uint8_t>(m1_ << 1 | m0_);
      if ((m & ~prev_m_ & 1) != 0 || (m & ~prev_m_ & 2) != 0) {
        command(m);
      }
      prev_m_ = m;
    }
    clk_ = state ? 1 : 0;
  }

  [[nodiscard]] std::uint32_t address() const { return address_; }

  void sync_state(emu::StateArchive& ar) {
    ar.sync("address", address_);
    ar.sync("sa", sa_);
    ar.sync("count", count_);
    ar.sync("prev_cmd", prev_cmd_);
    ar.sync("prev_m", prev_m_);
    ar.sync("add", add_);
    ar.sync("data", data_);
    ar.sync("m0", m0_);
    ar.sync("m1", m1_);
    ar.sync("clk", clk_);
    ar.sync("rck", rck_);
  }

private:
  enum : std::uint8_t { kNop = 0, kReadBit = 1, kLoadAddress = 2, kReadAndBranch = 3 };

  [[nodiscard]] std::uint8_t byte_at(std::uint32_t a) const { return rom_.empty() ? 0 : rom_[a & mask_]; }

  void command(std::uint8_t cmd) {
    switch (cmd) {
    case kReadBit:
      if (prev_cmd_ == kLoadAddress) {
        count_ = 0;
      } else {
        if (count_ == 0) {
          sa_ = byte_at(address_);
        } else {
          sa_ = static_cast<std::uint8_t>((sa_ >> 1) | ((sa_ << 7) & 0x80));
        }
        data_ = static_cast<std::uint8_t>((sa_ << 3) & 8);
        count_ = static_cast<std::uint8_t>((count_ + 1) & 7);
        if (count_ == 0) {
          ++address_;  // into the chip-select bits too
        }
      }
      break;
    case kLoadAddress:
      if (prev_cmd_ == kReadBit) {
        address_ = (address_ & ~0xFu) | add_;
        count_ = 0;
      } else if (prev_cmd_ == kLoadAddress) {
        if (count_ < 4) {
          const int shift = 4 * (count_ + 1);
          address_ = (address_ & ~(0xFu << shift)) | (static_cast<std::uint32_t>(add_) << shift);
        }
        count_ = static_cast<std::uint8_t>((count_ + 1) & 7);
      }
      break;
    case kReadAndBranch:
      if (prev_cmd_ == kLoadAddress || (prev_cmd_ == kReadBit && count_ == 0)) {
        count_ = 0;
        std::uint32_t rb = byte_at(address_);
        ++address_;
        rb |= static_cast<std::uint32_t>(byte_at(address_)) << 8;
        address_ = (address_ & ~0x3FFFu) | (rb & 0x3FFF);
      }
      break;
    default:
      break;
    }
    prev_cmd_ = cmd;
  }

  std::vector<std::uint8_t> rom_;
  std::uint32_t mask_ = 0;
  std::uint32_t address_ = 0;
  std::uint8_t sa_ = 0, count_ = 0, prev_cmd_ = 0, prev_m_ = 0, add_ = 0, data_ = 0;
  std::uint8_t m0_ = 0, m1_ = 0, clk_ = 0, rck_ = 0;
};

} // namespace vitrine::devices
