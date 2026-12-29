// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/devices/bus/ieee488/c8050.cpp, c8050fdc.cpp, c2040.cpp, c2040fdc.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/storage/drives/cbm_dual/cbm_dual.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr int kDark = 250'000;

constexpr std::array<std::uint8_t, 16> kGcr{0x0A, 0x0B, 0x12, 0x13, 0x0E, 0x0F, 0x16, 0x17,
                                            0x09, 0x19, 0x1A, 0x1B, 0x0D, 0x1D, 0x1E, 0x15};

// The encoder ROM (901467) on the way to the disk. With MODE high it makes sync marks of FF: only bits 6 and 2 of the
// byte reach the disk.
std::uint16_t encode(std::uint8_t byte, bool mode) {
  if (mode) {
    return static_cast<std::uint16_t>(0x37B | (byte & 0x40) << 1 | (byte & 4));
  }
  return static_cast<std::uint16_t>(kGcr[byte >> 4] << 5 | kGcr[byte & 15]);
}

struct Decoded {
  std::uint8_t byte;
  bool good;
};

// And on the way back: five bits that are no code give nothing but the one bit that doesn't pass through the ROM.
Decoded decode(std::uint16_t bits) {
  const auto nibble = [](int five) {
    const auto at = std::ranges::find(kGcr, static_cast<std::uint8_t>(five));
    return at == kGcr.end() ? -1 : static_cast<int>(at - kGcr.begin());
  };
  const int high = nibble(bits >> 5 & 31), low = nibble(bits & 31);
  return {static_cast<std::uint8_t>((high < 0 ? bits >> 7 & 1 ? 0x40 : 0 : high << 4) | (low < 0 ? bits & 4 : low)),
          high >= 0 && low >= 0};
}

} // namespace

namespace cbm_dual_detail {
std::uint8_t DosLink::read(std::uint16_t address) { return d->read(address); }
void DosLink::write(std::uint16_t address, std::uint8_t value) { d->write(address, value); }
std::uint8_t ControllerLink::read(std::uint16_t address) { return d->read_controller(address); }
void ControllerLink::write(std::uint16_t address, std::uint8_t value) { d->write_controller(address, value); }
} // namespace cbm_dual_detail

CbmDualDrive::CbmDualDrive(Model model, Roms roms, int device)
    : model_(model), roms_(std::move(roms)), device_(std::clamp(device, 8, 15) - 8),
      dos_(dos_link_, M6502Variant::Nmos6502), controller_(controller_link_, M6502Variant::Nmos6502) {
  if (roms_.dos.size() != (model == Model::Cbm4040 ? 0x3000u : 0x4000u) || roms_.controller.size() != 0x400) {
    throw std::invalid_argument("A Commodore dual drive needs its DOS and its controller's ROM");
  }
  power_on();
}

void CbmDualDrive::power_on() {
  riot_ram_.fill(0);
  rriot_ram_.fill(0);
  shared_.fill(0);
  reset();
  dos_.power_on();
  controller_.power_on();
  for (auto& unit : units_) {
    unit = {std::move(unit.disk)};
    unit.position = model_ == Model::Cbm4040 ? 34 : 38; // over the directory
    unit.phase = unit.position & 1;                     // (any that the stepper can hold it with)
  }
  clock_ = count_ = 0;
  shift_ = out_shift_ = 0;
  sync_ = ready_ = error_ = writing_ = false;
  byte_ = 0;
}

void CbmDualDrive::reset() {
  for (auto& riot : riot_) {
    riot.reset();
  }
  rriot_.reset();
  via_.reset();
  dos_.reset_now();
  controller_.reset_now();
  out_ = {};
}

void CbmDualDrive::insert(int unit, std::shared_ptr<GcrDisk> disk) {
  auto& u = units_[index(unit)];
  u.disk = std::move(disk);
  u.dark = kDark;
}

// ---- the processors' memory ----

std::size_t CbmDualDrive::rom_at(std::uint16_t a) const {
  return model_ == Model::Cbm4040 ? (a & 0x7FFFu) - 0x5000u : a - 0xC000u;
}

std::uint8_t CbmDualDrive::peek(std::uint16_t a) const {
  if (model_ == Model::Cbm4040) {
    a &= 0x7FFF;
  }
  if (a < 0x1000) {
    return (a & 0x200) != 0 ? riot_[a >> 7 & 1].peek(a & 0x1F) : riot_ram_[a & 0xFF];
  }
  if (a < 0x5000) {
    return shared_[((a >> 12) - 1u) << 10 | (a & 0x3FFu)];
  }
  const auto rom = rom_at(a);
  return rom < roms_.dos.size() ? roms_.dos[rom] : static_cast<std::uint8_t>(a >> 8);
}

std::uint8_t CbmDualDrive::read(std::uint16_t a) {
  const auto at = static_cast<std::uint16_t>(model_ == Model::Cbm4040 ? a & 0x7FFF : a);
  return at < 0x1000 && (at & 0x200) != 0 ? riot_[at >> 7 & 1].read(at & 0x1F) : peek(a);
}

void CbmDualDrive::write(std::uint16_t a, std::uint8_t v) {
  if (model_ == Model::Cbm4040) {
    a &= 0x7FFF;
  }
  if (a < 0x1000) {
    if ((a & 0x200) != 0) {
      riot_[a >> 7 & 1].write(a & 0x1F, v);
    } else {
      riot_ram_[a & 0xFF] = v;
    }
  } else if (a < 0x5000) {
    shared_[((a >> 12) - 1u) << 10 | (a & 0x3FFu)] = v;
  }
}

std::uint8_t CbmDualDrive::peek_controller(std::uint16_t a) const {
  a &= 0x1FFF;
  if (a < 0x400) {
    if ((a & 0xC0) == 0x40) {
      return via_.peek(a & 15);
    }
    return (a & 0xC0) == 0x80 ? rriot_.peek(a & 15) : (a & 0xC0) == 0 ? rriot_ram_[a & 0x3F] : std::uint8_t{0xFF};
  }
  if (a < 0x1400) {
    return shared_[a - 0x400u];
  }
  return a >= 0x1C00 ? roms_.controller[a & 0x3FF] : static_cast<std::uint8_t>(a >> 8);
}

std::uint8_t CbmDualDrive::read_controller(std::uint16_t a) {
  if ((a & 0x1C00) == 0) {
    if ((a & 0xC0) == 0x40) {
      return via_.read(a & 15);
    }
    if ((a & 0xC0) == 0x80) {
      return rriot_.read(a & 15);
    }
  }
  return peek_controller(a);
}

void CbmDualDrive::write_controller(std::uint16_t a, std::uint8_t v) {
  a &= 0x1FFF;
  if (a < 0x400) {
    if ((a & 0xC0) == 0x40) {
      via_.write(a & 15, v);
    } else if ((a & 0xC0) == 0x80) {
      rriot_.write(a & 15, v);
    } else if ((a & 0xC0) == 0) {
      rriot_ram_[a & 0x3F] = v;
    }
  } else if (a < 0x1400) {
    shared_[a - 0x400u] = v;
  }
}

// ---- the bus ----

// The second 6532: port A PA0 ATN acknowledge, PA1 data accepted, PA2 ready, PA3 EOI and PA4 DAV out, PA5 EOI, PA6 DAV
// and PA7 ATN (turned over) in; port B the device number's three straps, PB3 to PB5 the lights, PB6 NDAC and PB7 NRFD
// in.
void CbmDualDrive::bus_pins(const Ieee488Lines& others) {
  const auto pa = riot_[1].port_a();
  const bool acknowledge = (pa & 1) != 0;
  out_.eoi = (pa & 0x08) != 0;
  out_.dav = (pa & 0x10) != 0;
  // (gates hold the bus until the DOS has answered ATN, and again until it has seen it go)
  out_.nrfd = (pa & 0x04) != 0 && others.atn != acknowledge;
  out_.ndac = (pa & 0x02) == 0 && (others.atn || acknowledge);
  out_.data = riot_[0].port_b();
  const auto pins = static_cast<std::uint8_t>((others.eoi && out_.eoi ? 0x20 : 0) |
                                              (others.dav && out_.dav ? 0x40 : 0) | (others.atn ? 0 : 0x80) | 0x1F);
  riot_[0].set_port_a(others.data & out_.data);
  riot_[1].set_port_a(pins);
  riot_[1].set_port_b(static_cast<std::uint8_t>(device_ | 0x38 | (others.ndac && out_.ndac ? 0x40 : 0) |
                                                (others.nrfd && out_.nrfd ? 0x80 : 0)));
}

// ---- the mechanisms ----

// The 6530's port A is the byte to write; PB0 the unit, PB1 and PB2 the speed, PB3 in the write-protect sensor, PB4 the
// 8250's second head, PB6 in the 4040's SYNC, or whether the drive has one head. The 6522 reads the byte on port A, and
// its port B has the steppers' phases (PB0-1 unit 1, PB2-3 unit 0), the motors (PB4, PB5, low is on) and the others'
// SYNC (PB7); CA1 byte ready, CA2 MODE, CB1 the decoder's error, CB2 read or write.
void CbmDualDrive::controller_pins() {
  const auto& unit = units_[rriot_.port_b() & 1];
  std::uint8_t pb = 0xFF;
  if (!dark(unit)) {
    pb &= 0xF7;
  }
  if (model_ == Model::Cbm8250 || (model_ == Model::Cbm4040 && sync_)) {
    pb &= 0xBF;
  }
  rriot_.set_port_b(pb);
  via_.a.p = static_cast<std::uint8_t>((via_.a.or_ & via_.a.ddr) | (byte_ & ~via_.a.ddr));
  const std::uint8_t in = model_ != Model::Cbm4040 && sync_ ? 0x7F : 0xFF;
  via_.b.p = static_cast<std::uint8_t>((via_.b.or_ | ~via_.b.ddr) & (in | via_.b.ddr));
  via_.a.c1 = ready_ ? 0 : 1;
  via_.b.c1 = error_ ? 1 : 0;
  controller_.set_so(!ready_ || model_ == Model::Cbm4040); // (the 4040 watches CA1 alone)
}

void CbmDualDrive::step(Unit& unit, int phase) {
  // (the 4040's controller counts its phases, the others' turns one bit at a time)
  constexpr std::array<std::array<int, 4>, 2> kPhases{{{1, 2, 3, 0}, {1, 3, 0, 2}}};
  const auto& next = kPhases[model_ == Model::Cbm4040 ? 0 : 1];
  if (phase == unit.phase || !unit.motor) {
    return;
  }
  const int by = next[static_cast<std::size_t>(unit.phase)] == phase   ? 1
                 : next[static_cast<std::size_t>(phase)] == unit.phase ? -1
                                                                       : 0;
  unit.phase = phase;
  const int before = unit.position;
  unit.position = std::clamp(before + by, 0, GcrDisk::kHalfTracks - 1);
  unit.steps += by != 0 ? 1 : 0;
  unit.bumps += by < 0 && before == 0 ? 1 : 0;
}

void CbmDualDrive::mechanism() {
  const auto pb = static_cast<std::uint8_t>(via_.b.or_ | ~via_.b.ddr);
  units_[0].motor = (pb & 0x20) == 0;
  units_[1].motor = (pb & 0x10) == 0;
  step(units_[0], pb >> 2 & 3);
  step(units_[1], pb & 3);
  for (auto& unit : units_) {
    if (unit.dark > 0) {
      --unit.dark;
    }
  }
}

GcrDisk::Track* CbmDualDrive::track(Unit& unit) const {
  if (!unit.disk) {
    return nullptr;
  }
  const bool second = model_ == Model::Cbm8250 && (rriot_.port_b() & 0x10) == 0;
  return &(second ? unit.disk->second_side : unit.disk->tracks)[static_cast<std::size_t>(unit.position)];
}

// A fifth of a second of bits at the speed that is chosen, where nothing is recorded.
std::uint32_t CbmDualDrive::length(const GcrDisk::Track* track) const {
  if (track != nullptr && track->bit_count != 0) {
    return track->bit_count;
  }
  const auto speed = 16u - (rriot_.port_b() >> 1 & 3u);
  return model_ == Model::Cbm4040 ? 800'000u / speed / 8 * 8 : 1'200'000u / speed / 8 * 8;
}

void CbmDualDrive::rotate() {
  if (!units_[0].motor && !units_[1].motor) {
    return;
  }
  // The clock is 16 MHz with four to a count in the 4040, and 6 MHz in the others.
  const int speed = 16 - (rriot_.port_b() >> 1 & 3);
  clock_ += model_ == Model::Cbm4040 ? 4 : 6;
  while (clock_ >= speed) {
    clock_ -= speed;
    cell();
  }
}

void CbmDualDrive::cell() {
  const auto chosen = static_cast<std::size_t>(rriot_.port_b() & 1);
  const bool reads = (via_.pcr() & 0xE0) != 0xC0;
  bool bit = false;
  for (std::size_t i = 0; i < units_.size(); ++i) {
    auto& unit = units_[i];
    if (!unit.motor) {
      continue;
    }
    auto* const t = track(unit);
    const auto cells = length(t);
    unit.bit %= cells;
    if (i == chosen && t != nullptr) {
      if (reads) {
        bit = t->bit_count != 0 && t->bit(unit.bit);
      } else if (!dark(unit)) {
        if (t->bit_count != cells) {
          t->bits.assign(cells / 8, 0);
          t->bit_count = cells;
        }
        t->zone = static_cast<std::uint8_t>(rriot_.port_b() >> 1 & 3);
        t->set_bit(unit.bit, (out_shift_ & 0x200) != 0);
        unit.disk->dirty = true;
        writing_ = true;
      }
    }
    if (++unit.bit == cells) {
      unit.bit = 0;
    }
  }
  if (reads && writing_) {
    writing_ = false;
    if (units_[chosen].disk) {
      ++units_[chosen].disk->changes;
    }
  }

  shift_ = static_cast<std::uint16_t>((shift_ << 1 | (bit ? 1 : 0)) & 0x3FF);
  const bool sync = reads && shift_ == 0x3FF;
  if (sync) {
    count_ = 0;
  } else if (!sync_) {
    count_ = (count_ + 1) % 10;
  }
  sync_ = sync;
  ready_ = count_ == 9;
  error_ = false;
  if (ready_) {
    const auto read = decode(shift_);
    if (reads) {
      byte_ = read.byte;
      error_ = !read.good;
    }
    out_shift_ = encode(rriot_.port_a(), (via_.pcr() & 0x0E) != 0x0C);
  } else {
    out_shift_ = static_cast<std::uint16_t>(out_shift_ << 1 & 0x3FF);
  }
}

void CbmDualDrive::tick(const Ieee488Lines& others) {
  bus_pins(others);
  for (auto& riot : riot_) {
    riot.tick();
  }
  rriot_.tick();
  controller_pins();
  via_.phi2_leading(); // (its interrupt pin goes nowhere: the controller polls the flag)
  rotate();
  controller_pins();
  dos_.set_irq(riot_[1].irq());
  controller_.set_irq(rriot_.irq());
  dos_.tick();
  controller_.tick();
  controller_pins();
  via_.phi2_trailing();
  mechanism();
  bus_pins(others);
}

void CbmDualDrive::sync_state(emu::StateArchive& ar) {
  ar.section("CbmDualDrive", 1, [&] {
    ar.section("dos", 1, [&] { dos_.sync_state(ar); });
    ar.section("controller", 1, [&] { controller_.sync_state(ar); });
    riot_[0].sync_state(ar, "riot0");
    riot_[1].sync_state(ar, "riot1");
    rriot_.sync_state(ar, "rriot");
    ar.section("via", 1, [&] { via_.sync_state(ar); });
    ar.sync_array("riot_ram", std::span(riot_ram_));
    ar.sync_array("rriot_ram", std::span(rriot_ram_));
    ar.sync_array("shared", std::span(shared_));
    ar.sync("atn", out_.atn);
    ar.sync("dav", out_.dav);
    ar.sync("nrfd", out_.nrfd);
    ar.sync("ndac", out_.ndac);
    ar.sync("eoi", out_.eoi);
    ar.sync("data", out_.data);
    for (auto& unit : units_) {
      ar.sync("position", unit.position);
      ar.sync("phase", unit.phase);
      ar.sync("dark", unit.dark);
      ar.sync("motor", unit.motor);
      ar.sync("bit", unit.bit);
    }
    ar.sync("clock", clock_);
    ar.sync("shift", shift_);
    ar.sync("out_shift", out_shift_);
    ar.sync("count", count_);
    ar.sync("sync", sync_);
    ar.sync("ready", ready_);
    ar.sync("error", error_);
    ar.sync("byte", byte_);
    ar.sync("writing", writing_);
    for (auto& unit : units_) {
      if (unit.position < 0 || unit.position >= GcrDisk::kHalfTracks || unit.phase < 0 || unit.phase > 3) {
        throw emu::StateError("Invalid Commodore drive head position");
      }
    }
  });
}

} // namespace vitrine::devices
