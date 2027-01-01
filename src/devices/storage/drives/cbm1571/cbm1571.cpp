// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 1571 from its documented wiring (Commodore's 1571 service material and schematic; the memory map and VIA1's
// port A as the DOS uses them: the track 1 sensor, the side select, the 2 MHz switch and BYTE READY on PA7). The
// rest is the 1541's.

#include "devices/storage/drives/cbm1571/cbm1571.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices {

std::uint8_t cbm1571_detail::Link::read(std::uint16_t address) { return d->read(address); }
void cbm1571_detail::Link::write(std::uint16_t address, std::uint8_t value) { d->write(address, value); }

Cbm1571::Cbm1571(Config config) : config_(std::move(config)), cpu_(link_, M6502Variant::Nmos6502) {
  config_.rom.resize(0x8000, 0xFF);
  fdc_.set_1770(true);
  fdc_.drives = {&mfm_drive_, nullptr};
  fdc_.configure_timing(kClockHz);
  // A seek to the track that it is on still keeps the chip busy for 90 us (measured on the WD1772, from Hatari's
  // notes): the DOS waits at $8859 to see BUSY set, for ever if it has gone by then. CP/M's disks start with such a
  // seek.
  fdc_.set_type1_commit_us(90);
  mfm_drive_.configure_timing(kClockHz);
  power_on();
}

void Cbm1571::power_on() {
  ram_.fill(0);
  via1_.reset();
  via2_.reset();
  cia_.reset();
  fdc_.reset();
  cpu_.power_on();
  clk_out_ = data_out_ = atna_ = false;
  irq1_ = irq2_ = false;
  fast_ = odd_tick_ = false;
  byte_latch_ = byte_was_ready_ = false;
  head_.set_side(0);
  head_.power_on();
}

void Cbm1571::reset() {
  via1_.reset();
  via2_.reset();
  cia_.reset();
  fdc_.reset();
  cpu_.reset_now();
  fast_ = false;
  head_.set_side(0);
}

// ---- the bus ----

std::uint8_t Cbm1571::peek(std::uint16_t a) const {
  if (a < 0x1000) {
    return ram_[a & 0x7FF];
  }
  if (a >= 0x8000) {
    return config_.rom[a & 0x7FFF];
  }
  if (a >= 0x4000) {
    return cia_.peek(a & 0x0F);
  }
  if (a >= 0x2000) {
    return fdc_.peek(a & 3);
  }
  if (a >= 0x1C00) {
    return via2_.peek(a & 0x0F);
  }
  if (a >= 0x1800) {
    return via1_.peek(a & 0x0F);
  }
  return static_cast<std::uint8_t>(a >> 8);  // nothing there: the bus floats
}

std::uint8_t Cbm1571::read(std::uint16_t a) {
  if (a < 0x1000) {
    return ram_[a & 0x7FF];
  }
  if (a >= 0x8000) {
    return config_.rom[a & 0x7FFF];
  }
  if (a >= 0x4000) {
    return cia_.read(a & 0x0F);
  }
  if (a >= 0x2000) {
    return fdc_.read(a & 3);
  }
  if (a >= 0x1C00) {
    if ((a & 0x0F) == 0x01 || (a & 0x0F) == 0x0F) {
      byte_latch_ = false;  // the byte taken: PA7's BYTE READY clears
    }
    return via2_.read(a & 0x0F);
  }
  if (a >= 0x1800) {
    const std::uint8_t value = via1_.read(a & 0x0F);
    if ((a & 0x0F) == 0x01 || (a & 0x0F) == 0x0F) {
      // the poll that sees PA7 takes it too: the DOS's 2 MHz write loops (BIT $180F / BMI / STA $1C01, at $97BC
      // in 310654-05) never read VIA2's port A, so a latch only that read cleared would hand them every byte at once
      byte_latch_ = false;
    }
    return value;
  }
  return static_cast<std::uint8_t>(a >> 8);
}

void Cbm1571::write(std::uint16_t a, std::uint8_t v) {
  if (a < 0x1000) {
    ram_[a & 0x7FF] = v;
  } else if (a >= 0x8000) {
    // the ROM
  } else if (a >= 0x4000) {
    cia_.write(a & 0x0F, v);
  } else if (a >= 0x2000) {
    fdc_.write(a & 3, v);
  } else if (a >= 0x1C00) {
    via2_.write(a & 0x0F, v);
  } else if (a >= 0x1800) {
    via1_.write(a & 0x0F, v);
  }
}

// The lines and the mechanism onto the VIAs' pins, as the 1541's, with VIA1's port A.
void Cbm1571::drive_pins() {
  // VIA1 port B: the serial bus through its inverters
  const auto pb1 = static_cast<std::uint8_t>(via1_.b.or_ | ~via1_.b.ddr);
  data_out_ = (pb1 & 0x02) != 0;
  clk_out_ = (pb1 & 0x08) != 0;
  atna_ = (pb1 & 0x10) != 0;
  const bool atn = others_.atn;
  const bool clk = others_.clk || clk_out_;
  const bool data = others_.data || pulls_data();
  std::uint8_t in = 0xFF;
  if (!data) {
    in &= static_cast<std::uint8_t>(~0x01);
  }
  if (!clk) {
    in &= static_cast<std::uint8_t>(~0x04);
  }
  if (!atn) {
    in &= static_cast<std::uint8_t>(~0x80);
  }
  const int number = std::clamp(config_.device, 8, 11) - 8;
  in = static_cast<std::uint8_t>((in & ~0x60) | (number << 5));
  via1_.b.p = static_cast<std::uint8_t>(pb1 & (in | via1_.b.ddr));
  via1_.a.c1 = atn ? 1 : 0;

  // VIA1 port A: the track 1 sensor and BYTE READY in; the fast serial direction, the side and the clock out
  const auto pa1 = static_cast<std::uint8_t>(via1_.a.or_ | ~via1_.a.ddr);
  std::uint8_t in_a = 0xFF;
  if (head_.half_track() == 0) {
    in_a &= static_cast<std::uint8_t>(~0x01);
  }
  if (byte_latch_) {
    in_a &= static_cast<std::uint8_t>(~0x80);
  }
  via1_.a.p = static_cast<std::uint8_t>(pa1 & (in_a | via1_.a.ddr));
  head_.set_side((pa1 & 0x04) != 0 ? 1 : 0);
  fast_ = (pa1 & 0x20) != 0;

  // VIA2 port B: write protect (the tab covers the sensor: 0) and SYNC (0 while it lasts)
  std::uint8_t in2 = 0xFF;
  if (head_.write_protect_sensed()) {
    in2 &= static_cast<std::uint8_t>(~0x10);
  }
  if (head_.sync()) {
    in2 &= static_cast<std::uint8_t>(~0x80);
  }
  via2_.b.p = static_cast<std::uint8_t>((via2_.b.or_ | ~via2_.b.ddr) & (in2 | via2_.b.ddr));
  via2_.a.p = static_cast<std::uint8_t>((via2_.a.or_ & via2_.a.ddr) | (head_.read_byte() & ~via2_.a.ddr));
  via2_.a.c1 = head_.byte_ready() ? 0 : 1;
  const bool soe = (via2_.pcr() & 0x0E) == 0x0E;
  cpu_.set_so(!(head_.byte_ready() && soe));
}

void Cbm1571::cycle() {
  drive_pins();
  irq1_ = via1_.phi2_leading();
  irq2_ = via2_.phi2_leading();
  cia_.tick();
  cpu_.set_irq(irq1_ || irq2_ || cia_.irq());
  cpu_.tick();
  drive_pins();
  irq1_ = via1_.phi2_trailing() || irq1_;
  irq2_ = via2_.phi2_trailing() || irq2_;
  head_.step((via2_.b.or_ | ~via2_.b.ddr) & 3);
}

void Cbm1571::tick() {
  // the read/write electronics, at their own 16 MHz
  const auto pb2 = static_cast<std::uint8_t>(via2_.b.or_ | ~via2_.b.ddr);
  head_.rotate(8, motor(), (pb2 >> 5) & 3, (via2_.pcr() & 0xE0) == 0xC0,
               static_cast<std::uint8_t>(via2_.a.or_ | ~via2_.a.ddr));
  if (head_.byte_ready() && !byte_was_ready_) {
    byte_latch_ = true;
  }
  byte_was_ready_ = head_.byte_ready();
  fdc_.clock(1);
  if (fast_ || odd_tick_) {
    cycle();
  }
  odd_tick_ = !odd_tick_;
}

void Cbm1571::sync_state(emu::StateArchive& ar) {
  ar.section("Cbm1571", 2, [&] {
    cpu_.sync_state(ar);
    ar.section("via1", 1, [&] { via1_.sync_state(ar); });
    ar.section("via2", 1, [&] { via2_.sync_state(ar); });
    ar.section("cia", 1, [&] { cia_.sync_state(ar); });
    ar.section("fdc", 1, [&] { fdc_.sync_state(ar); });
    ar.section("mfm_drive", 1, [&] { mfm_drive_.sync_state(ar); });
    ar.sync_array("ram", std::span(ram_));
    ar.sync("clk_out", clk_out_);
    ar.sync("data_out", data_out_);
    ar.sync("atna", atna_);
    ar.sync("irq1", irq1_);
    ar.sync("irq2", irq2_);
    ar.sync("fast", fast_);
    ar.sync("odd_tick", odd_tick_);
    ar.sync("byte_latch", byte_latch_);
    ar.sync("byte_was_ready", byte_was_ready_);
    head_.sync_state(ar);
    bool atn = others_.atn, clk = others_.clk, data = others_.data;
    ar.sync("atn", atn);
    ar.sync("clk", clk);
    ar.sync("data", data);
    others_ = {atn, clk, data};
    if (ar.section_version() >= 2) {
      head_.sync_sensor_state(ar);
    }
  });
}

} // namespace vitrine::devices
