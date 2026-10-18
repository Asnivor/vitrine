// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 1541 from its schematics (Commodore 1540/1541 service manual, 251853, and the 1541 schematic 1540050) and
// the DOS's use of them as "Inside Commodore DOS" and the ROM disassemblies describe: the address decoding, the
// VIAs' wiring, the read/write electronics (the 10-bit SYNC detector, the byte counter, BYTE READY on SO and CA1),
// the stepper's two phases and the four bit rates.

#include "devices/storage/drives/cbm1541/cbm1541.h"

#include <algorithm>

namespace vitrine::devices {

std::uint8_t cbm1541_detail::Link::read(std::uint16_t address) { return d->read(address); }
void cbm1541_detail::Link::write(std::uint16_t address, std::uint8_t value) { d->write(address, value); }

Cbm1541::Cbm1541(Config config) : config_(std::move(config)), cpu_(link_, M6502Variant::Nmos6502) {
  config_.rom.resize(0x4000, 0xFF);
  power_on();
}

void Cbm1541::power_on() {
  ram_.fill(0);
  via1_.reset();
  via2_.reset();
  cpu_.power_on();
  clk_out_ = data_out_ = atna_ = false;
  irq1_ = irq2_ = false;
  shift_ = 0;
  bit_count_ = 0;
  byte_ready_ = 0;
  sync_ = writing_ = false;
  clock_ = 0;
  last_phase_ = half_track_ & 3;
}

void Cbm1541::reset() {
  via1_.reset();
  via2_.reset();
  cpu_.reset_now();
}

void Cbm1541::insert(std::shared_ptr<GcrDisk> disk) {
  disk_ = std::move(disk);
  bit_pos_ = 0;
}

void Cbm1541::eject() { disk_.reset(); }

// DATA: the drive's own output, or the hardware's answer to ATN (the acknowledge differing from ATN in).
bool Cbm1541::pulls_data() const { return data_out_ || (atna_ != others_.atn); }

GcrDisk::Track* Cbm1541::track() {
  if (!disk_) {
    return nullptr;
  }
  auto& t = disk_->tracks[static_cast<std::size_t>(half_track_)];
  return t.bit_count > 0 ? &t : nullptr;
}

// ---- the bus ----

std::uint8_t Cbm1541::peek(std::uint16_t a) const {
  if (a < 0x1800) {
    return ram_[a & 0x7FF];
  }
  if (a < 0x1C00) {
    return via1_.peek(a & 0x0F);
  }
  if (a < 0x2000) {
    return via2_.peek(a & 0x0F);
  }
  if (a >= 0x8000) {
    return config_.rom[a & 0x3FFF];
  }
  return static_cast<std::uint8_t>(a >> 8);  // nothing there: the bus floats
}

std::uint8_t Cbm1541::read(std::uint16_t a) {
  if (a < 0x1800) {
    return ram_[a & 0x7FF];
  }
  if (a < 0x1C00) {
    return via1_.read(a & 0x0F);
  }
  if (a < 0x2000) {
    return via2_.read(a & 0x0F);
  }
  if (a >= 0x8000) {
    return config_.rom[a & 0x3FFF];
  }
  return static_cast<std::uint8_t>(a >> 8);
}

void Cbm1541::write(std::uint16_t a, std::uint8_t v) {
  if (a < 0x1800) {
    ram_[a & 0x7FF] = v;
  } else if (a < 0x1C00) {
    via1_.write(a & 0x0F, v);
  } else if (a < 0x2000) {
    via2_.write(a & 0x0F, v);
  }
}

// The lines and the mechanism onto the VIAs' pins: each pin as its output drives it (an input pulled high), then
// what the outside pulls low.
void Cbm1541::drive_pins() {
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
  // the device number: PB5 and PB6 grounded by their jumpers for device 8
  const int number = std::clamp(config_.device, 8, 11) - 8;
  in = static_cast<std::uint8_t>((in & ~0x60) | (number << 5));
  via1_.b.p = static_cast<std::uint8_t>(pb1 & (in | via1_.b.ddr));
  via1_.a.p = static_cast<std::uint8_t>(via1_.a.or_ | ~via1_.a.ddr);
  via1_.a.c1 = atn ? 1 : 0;  // ATN in, inverted: CA1 rises as ATN is asserted

  // VIA2 port B: write protect (the tab covers the sensor: 0) and SYNC (0 while it lasts)
  std::uint8_t in2 = 0xFF;
  if (disk_ && disk_->write_protected) {
    in2 &= static_cast<std::uint8_t>(~0x10);
  }
  if (sync_) {
    in2 &= static_cast<std::uint8_t>(~0x80);
  }
  via2_.b.p = static_cast<std::uint8_t>((via2_.b.or_ | ~via2_.b.ddr) & (in2 | via2_.b.ddr));
  // port A: the byte the head read; CA1: BYTE READY (low while it lasts)
  via2_.a.p = static_cast<std::uint8_t>((via2_.a.or_ & via2_.a.ddr) | (read_byte_ & ~via2_.a.ddr));
  via2_.a.c1 = byte_ready_ > 0 ? 0 : 1;
  // SO: BYTE READY, where CA2 (high) lets it through
  const bool soe = (via2_.pcr() & 0x0E) == 0x0E;
  cpu_.set_so(!(byte_ready_ > 0 && soe));
}

// The stepper: its two phases (VIA2 PB0-1) one on from where they were moves the head in half a track, one
// back moves it out; out past track 1 it knocks against the stop.
void Cbm1541::step_head() {
  const int phase = (via2_.b.or_ | ~via2_.b.ddr) & 3;
  const int diff = (phase - last_phase_) & 3;
  last_phase_ = phase;
  int next = half_track_;
  if (diff == 1) {
    ++next;
  } else if (diff == 3) {
    --next;
  } else {
    return;
  }
  if (next < 0) {
    bumped_ = true;
    return;
  }
  next = std::min(next, GcrDisk::kHalfTracks - 1);
  if (next == half_track_) {
    return;
  }
  // the head keeps its place in the rotation on the new track
  if (disk_) {
    const auto old_len = disk_->tracks[static_cast<std::size_t>(half_track_)].bit_count;
    const auto new_len = disk_->tracks[static_cast<std::size_t>(next)].bit_count;
    if (old_len > 0 && new_len > 0) {
      bit_pos_ = static_cast<std::uint32_t>(static_cast<std::uint64_t>(bit_pos_) * new_len / old_len);
    }
  }
  steps_ += next - half_track_;
  half_track_ = next;
}

// The disk turning under the head for one 1 MHz cycle: bit cells at the rate VIA2 selects.
void Cbm1541::rotate() {
  if (byte_ready_ > 0) {
    --byte_ready_;
  }
  if (!motor() || !disk_) {
    sync_ = false;
    return;
  }
  const auto pb2 = static_cast<std::uint8_t>(via2_.b.or_ | ~via2_.b.ddr);
  const int cell = 4 * (16 - ((pb2 >> 5) & 3));
  clock_ += 16;
  while (clock_ >= cell) {
    clock_ -= cell;
    auto* t = track();
    if (t != nullptr) {
      bit_pos_ = (bit_pos_ + 1) % t->bit_count;
    }
    writing_ = (via2_.pcr() & 0xE0) == 0xC0;  // CB2 held low: write
    if (writing_) {
      const bool bit = (write_shift_ & 0x80) != 0;
      write_shift_ = static_cast<std::uint8_t>(write_shift_ << 1);
      if (t != nullptr && !disk_->write_protected) {
        t->set_bit(bit_pos_, bit);
        disk_->dirty = true;
      }
      sync_ = false;
      if (++bit_count_ >= 8) {
        bit_count_ = 0;
        write_shift_ = static_cast<std::uint8_t>(via2_.a.or_ | ~via2_.a.ddr);
        byte_ready_ = 2;
      }
      continue;
    }
    const bool bit = t != nullptr && t->bit(bit_pos_);
    shift_ = static_cast<std::uint16_t>(((shift_ << 1) | (bit ? 1 : 0)) & 0x3FF);
    sync_ = shift_ == 0x3FF;
    if (sync_) {
      bit_count_ = 0;
    } else if (++bit_count_ >= 8) {
      bit_count_ = 0;
      read_byte_ = static_cast<std::uint8_t>(shift_ & 0xFF);
      byte_ready_ = 2;
    }
  }
}

void Cbm1541::tick() {
  drive_pins();
  irq1_ = via1_.phi2_leading();
  irq2_ = via2_.phi2_leading();
  cpu_.set_irq(irq1_ || irq2_);
  rotate();
  drive_pins();
  cpu_.tick();
  drive_pins();
  irq1_ = via1_.phi2_trailing() || irq1_;
  irq2_ = via2_.phi2_trailing() || irq2_;
  step_head();
}

void Cbm1541::sync_state(emu::StateArchive& ar) {
  ar.section("Cbm1541", 1, [&] {
    cpu_.sync_state(ar);
    ar.section("via1", 1, [&] { via1_.sync_state(ar); });
    ar.section("via2", 1, [&] { via2_.sync_state(ar); });
    ar.sync_array("ram", std::span(ram_));
    ar.sync("clk_out", clk_out_);
    ar.sync("data_out", data_out_);
    ar.sync("atna", atna_);
    ar.sync("irq1", irq1_);
    ar.sync("irq2", irq2_);
    ar.sync("half_track", half_track_);
    ar.sync("last_phase", last_phase_);
    ar.sync("bit_pos", bit_pos_);
    ar.sync("clock", clock_);
    ar.sync("shift", shift_);
    ar.sync("bit_count", bit_count_);
    ar.sync("write_shift", write_shift_);
    ar.sync("sync", sync_);
    ar.sync("byte_ready", byte_ready_);
    ar.sync("writing", writing_);
    ar.sync("read_byte", read_byte_);
  });
}

} // namespace vitrine::devices
