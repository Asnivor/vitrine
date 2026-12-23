// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/ins8154/ins8154.h"

#include <span>

namespace vitrine::devices {

void Ins8154::reset() {
  latch_a_ = 0;
  latch_b_ = 0;
  direction_a_ = 0;
  direction_b_ = 0;
  mode_ = 0;
}

std::uint8_t Ins8154::read(int address) const {
  address &= 0x7F;
  if (address < kPortA) {
    // one bit, returned on data bit 7, where BIT and BMI see it; the other data bits read 0
    const std::uint8_t port = (address & kPortB) != 0 ? port_b() : port_a();
    return ((port >> (address & 7)) & 1) != 0 ? 0x80 : 0x00;
  }
  switch (address) {
  case kPortA: return port_a();
  case kPortBAll: return port_b();
  default: return 0xFF;  // the direction and mode registers can only be written
  }
}

void Ins8154::write(int address, std::uint8_t value) {
  address &= 0x7F;
  if (address < kPortA) {
    // set or clear one bit of an output latch; the data written doesn't matter
    std::uint8_t& latch = (address & kPortB) != 0 ? latch_b_ : latch_a_;
    const auto bit = static_cast<std::uint8_t>(1u << (address & 7));
    if ((address & kSetBit) != 0) {
      latch = static_cast<std::uint8_t>(latch | bit);
    } else {
      latch = static_cast<std::uint8_t>(latch & ~bit);
    }
    return;
  }
  switch (address) {
  case kPortA: latch_a_ = value; break;
  case kPortBAll: latch_b_ = value; break;
  case kDirectionA: direction_a_ = value; break;
  case kDirectionB: direction_b_ = value; break;
  case kMode: mode_ = value; break;
  default: break;
  }
}

void Ins8154::sync_state(emu::StateArchive& ar) {
  ar.section("INS8154", 1, [&] {
    ar.sync_array("ram", std::span(ram_));
    ar.sync("latch_a", latch_a_);
    ar.sync("latch_b", latch_b_);
    ar.sync("direction_a", direction_a_);
    ar.sync("direction_b", direction_b_);
    ar.sync("mode", mode_);
    ar.sync("port_a_in", port_a_in);
    ar.sync("port_b_in", port_b_in);
  });
}

} // namespace vitrine::devices
