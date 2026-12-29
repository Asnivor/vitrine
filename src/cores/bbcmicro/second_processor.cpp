// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: b2 by Tom Seddon (github.com/tom-seddon/b2) @ 2cd8e53a8a, src/beeb/src/BBCMicro_Update.inl (the
//               parasite's bus and its boot mode), GPL-3.0

#include "cores/bbcmicro/second_processor.h"

#include <algorithm>

namespace vitrine::cores::bbc {

SecondProcessor::SecondProcessor(std::vector<std::uint8_t> rom, devices::TubeUla& tube)
    : rom_(std::move(rom)), tube_(tube) {
  if (rom_.empty()) {
    rom_.assign(0x800, 0xFF);
  }
  power_on();
}

void SecondProcessor::power_on() {
  std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
  cpu_.power_on();
  boot_ = true;
}

void SecondProcessor::hold_reset() {
  cpu_.reset_now();
  boot_ = true;
}

void SecondProcessor::tick() {
  cpu_.set_irq(tube_.parasite_irq());
  cpu_.set_nmi(tube_.parasite_nmi());
  cpu_.tick();
}

std::uint8_t SecondProcessor::Bus::read(std::uint16_t a) {
  if ((a & 0xFFF0) == 0xFEF0) {
    p->boot_ = false;
    return p->tube_.parasite_read(a & 7);
  }
  if (p->boot_ && a >= 0xF000) {
    return p->rom_[a % p->rom_.size()];
  }
  return p->ram_[a];
}

void SecondProcessor::Bus::write(std::uint16_t a, std::uint8_t v) {
  if ((a & 0xFFF0) == 0xFEF0) {
    p->boot_ = false;
    p->tube_.parasite_write(a & 7, v);
    return;
  }
  p->ram_[a] = v;
}

void SecondProcessor::sync_state(emu::StateArchive& ar) {
  ar.section("SecondProcessor", 1, [&] {
    cpu_.sync_state(ar);
    ar.sync_vector("ram", ram_);
    ar.sync("boot", boot_);
  });
}

} // namespace vitrine::cores::bbc
