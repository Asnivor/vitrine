// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The 1581 from its documented wiring (Commodore's 1581 user's guide and service material; the memory map and the
// CIA's port bits as the DOS uses them), checked against VICE's 1581 (drive/iec/cia1581d.c, iecbus.c and
// fdd.c: the side select's sense, ATN on the CIA's FLAG, the D81's physical layout). No code is taken from VICE.

#include "devices/storage/drives/cbm1581/cbm1581.h"


namespace vitrine::devices {

std::uint8_t cbm1581_detail::Link::read(std::uint16_t address) { return d->read(address); }
void cbm1581_detail::Link::write(std::uint16_t address, std::uint8_t value) { d->write(address, value); }

Cbm1581::Cbm1581(Config config) : config_(std::move(config)), cpu_(link_, M6502Variant::Nmos6502) {
  config_.rom.resize(0x8000, 0xFF);
  fdc_.drives = {&drive_, nullptr};
  fdc_.configure_timing(kClockHz);
  fdc_.set_type1_commit_us(32);  // the DOS waits for BUSY after a restore (see Wd1772::set_type1_commit_us)
  drive_.configure_timing(kClockHz);
  power_on();
}

void Cbm1581::power_on() {
  ram_.fill(0);
  cia_.reset();
  fdc_.reset();
  cpu_.power_on();
  clk_out_ = data_out_ = atna_ = false;
  drive_.motor_on = false;
  drive_pins();
}

void Cbm1581::reset() {
  cia_.reset();
  fdc_.reset();
  cpu_.reset_now();
  drive_pins();
}

void Cbm1581::insert(std::shared_ptr<FluxDisk> disk) {
  drive_.disk = std::move(disk);
  disk_changed_ = true;
}

void Cbm1581::eject() {
  drive_.disk.reset();
  disk_changed_ = true;
}

void Cbm1581::set_bus(const IecLines& others) {
  if (others.atn && !others_.atn) {
    cia_.flag_falling_edge();  // ATN asserted: the line falls
  }
  others_ = others;
}

// ---- the bus ----

std::uint8_t Cbm1581::port_a_out() const {
  return static_cast<std::uint8_t>(cia_.peek(0) & cia_.peek(2));
}

// The CIA's pins: the inputs as the bus, the jumpers and the drive set them; the outputs to the bus, the
// controller's side select and the motor.
void Cbm1581::drive_pins() {
  // port A: /READY (low: a disk is in and turning), the jumpers, /DISK CHANGE
  std::uint8_t a = 0xFF;
  if (drive_.disk && drive_.motor_on) {
    a &= static_cast<std::uint8_t>(~0x02);
  }
  a &= static_cast<std::uint8_t>(~0x18 | ((config_.device - 8) & 3) << 3);
  if (disk_changed_) {
    a &= static_cast<std::uint8_t>(~0x80);
  }
  cia_.set_port_a_input(a);
  // port B: the lines in (1 while pulled low), write protect (0: protected)
  std::uint8_t b = 0xFF;
  const bool data = others_.data || pulls_data();
  const bool clk = others_.clk || clk_out_;
  if (!data) {
    b &= static_cast<std::uint8_t>(~0x01);
  }
  if (!clk) {
    b &= static_cast<std::uint8_t>(~0x04);
  }
  if (!others_.atn) {
    b &= static_cast<std::uint8_t>(~0x80);
  }
  if (!drive_.disk || drive_.write_protected()) {
    b &= static_cast<std::uint8_t>(~0x40);
  }
  cia_.set_port_b_input(b);

  const std::uint8_t pb = static_cast<std::uint8_t>(cia_.peek(1) & cia_.peek(3));
  data_out_ = (pb & 0x02) != 0;
  clk_out_ = (pb & 0x08) != 0;
  atna_ = (pb & 0x10) != 0;

  const std::uint8_t pa = port_a_out();
  const bool motor = (cia_.peek(2) & 0x04) != 0 && (pa & 0x04) == 0;
  drive_.motor_on = motor;
  fdc_.select(0, (pa & 0x01) != 0 ? 0 : 1);
}

std::uint8_t Cbm1581::peek(std::uint16_t a) const {
  if (a < 0x2000) {
    return ram_[a];
  }
  if (a >= 0x8000) {
    return config_.rom[a & 0x7FFF];
  }
  if (a >= 0x4000 && a < 0x6000) {
    return cia_.peek(a & 0x0F);
  }
  if (a >= 0x6000) {
    return fdc_.peek(a & 3);
  }
  return 0xFF;
}

std::uint8_t Cbm1581::read(std::uint16_t a) {
  if (a < 0x2000) {
    return ram_[a];
  }
  if (a >= 0x8000) {
    return config_.rom[a & 0x7FFF];
  }
  if (a >= 0x4000 && a < 0x6000) {
    drive_pins();
    return cia_.read(a & 0x0F);
  }
  if (a >= 0x6000) {
    const auto v = fdc_.read(a & 3);
    return v;
  }
  return 0xFF;
}

void Cbm1581::write(std::uint16_t a, std::uint8_t v) {
  if (a < 0x2000) {
    ram_[a] = v;
  } else if (a >= 0x4000 && a < 0x6000) {
    cia_.write(a & 0x0F, v);
    drive_pins();
  } else if (a >= 0x6000 && a < 0x8000) {
    fdc_.write(a & 3, v);
  }
}

void Cbm1581::tick() {
  const int cylinder = drive_.current_cylinder();
  cia_.tick();
  fdc_.clock(1);
  drive_pins();  // (after the controller: the motor is the CIA's, not the controller's MO)
  cpu_.set_irq(cia_.irq());
  cpu_.tick();
  if (drive_.current_cylinder() != cylinder && drive_.disk) {
    disk_changed_ = false;  // the DOS steps the head to clear /DISK CHANGE
  }
}

void Cbm1581::sync_state(emu::StateArchive& ar) {
  ar.section("Cbm1581", 1, [&] {
    cpu_.sync_state(ar);
    ar.section("cia", 1, [&] { cia_.sync_state(ar); });
    ar.section("fdc", 1, [&] { fdc_.sync_state(ar); });
    ar.section("drive", 1, [&] { drive_.sync_state(ar); });
    ar.sync_array("ram", std::span(ram_));
    ar.sync("clk_out", clk_out_);
    ar.sync("data_out", data_out_);
    ar.sync("atna", atna_);
    ar.sync("disk_changed", disk_changed_);
    bool atn = others_.atn, clk = others_.clk, data = others_.data;
    ar.sync("atn", atn);
    ar.sync("clk", clk);
    ar.sync("data", data);
    others_ = {atn, clk, data};
  });
}

} // namespace vitrine::devices
