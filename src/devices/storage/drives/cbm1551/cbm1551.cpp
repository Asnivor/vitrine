// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (C) 2003-2016 Istvan Varga <istvanv@users.sourceforge.net>
// Derived from: plus4emu (github.com/istvan-v/plus4emu) @ 939e65233b src/vc1551.cpp, GPL-2.0-or-later (see cbm1551.h).
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

#include "devices/storage/drives/cbm1551/cbm1551.h"

#include <utility>

namespace vitrine::devices {

std::uint8_t cbm1551_detail::Link::read(std::uint16_t address) { return d->read(address); }
void cbm1551_detail::Link::write(std::uint16_t address, std::uint8_t value) { d->write(address, value); }

namespace {
constexpr int kIrqPeriod = 8324;  // microseconds between the drive's interrupts (its timer: about 120 Hz)
constexpr int kIrqLength = 8;
constexpr int kDiskChange = 250'000;  // the write-protect sense inverted this long after a disk goes in or out
} // namespace

Cbm1551::Cbm1551(Config config) : config_(std::move(config)), cpu_(link_, M6502Variant::Nmos6502) {
  config_.rom.resize(0x4000, 0xFF);
  power_on();
}

void Cbm1551::power_on() {
  ram_.fill(0);
  cpu_.power_on();
  head_.power_on();
  tpi_.reset();
  cable_.reset();
  tpi_.in = {0xFF, 0xFF, 0xFF};
  cable_.in = {0xFF, 0xFF, 0xFF};
  // the cable's TPI as the computer's KERNAL finds it before it sets it up (plus4emu's)
  cable_.write(2, 0x40);
  cable_.write(3, 0xFF);
  cable_.write(4, 0x00);
  cable_.write(5, 0x40);
  irq_timer_ = kIrqPeriod;
  byte_ready_seen_ = false;
  data_bus_ = 0;
  reset();
}

void Cbm1551::reset() {
  cpu_.reset_now();
  ram_[0] = 0;
  ram_[1] &= 0x90;
  tpi_.reset();
  // the device number's jumper on port C bit 5: open for 9
  tpi_.in[2] = static_cast<std::uint8_t>(0xDF | ((config_.device & 1) << 5));
  wire();
}

// The cable: the two port As joined (each drives low what it outputs low), the drive's port C bits 0-1 (its status)
// to the cable's port B, and the handshake: the cable's port C bits 6-7 against the drive's port C bits 3 and 7.
void Cbm1551::wire() {
  const auto data = static_cast<std::uint8_t>(tpi_.output(0) & cable_.output(0));
  tpi_.in[0] = data;
  cable_.in[0] = data;
  const std::uint8_t drive_c = tpi_.output(2);
  const auto status = static_cast<std::uint8_t>(cable_.output(1) & drive_c & 0x03);
  tpi_.set_bits(2, 0x03, status);
  cable_.in[1] = status;
  const std::uint8_t c = cable_.output(2);
  const auto d = static_cast<std::uint8_t>(drive_c & 0x88);
  const auto hs = static_cast<std::uint8_t>(((c & (d << 4)) | (c & (d >> 1))) & 0xC0);
  tpi_.set_bits(2, 0x88, static_cast<std::uint8_t>(((hs & 0x80) >> 4) | ((hs & 0x40) << 1)));
  cable_.in[2] = hs;
}

std::uint8_t Cbm1551::read(std::uint16_t a) {
  if (a < 0x1000) {
    data_bus_ = ram_[a & 0x07FF];
  } else if (a >= 0x4000 && a < 0x8000) {
    ram_[1] &= 0x7F;  // (any access to the TPI takes BYTE READY away)
    data_bus_ = tpi_.read(a & 7);
  } else if (a >= 0xC000) {
    data_bus_ = config_.rom[a & 0x3FFF];
  }
  return data_bus_;
}

void Cbm1551::write(std::uint16_t a, std::uint8_t v) {
  data_bus_ = v;
  if (a == 0x0001) {
    ram_[1] = static_cast<std::uint8_t>((ram_[1] & 0x90) | (v & 0x6F));
  } else if (a < 0x1000) {
    ram_[a & 0x07FF] = v;
  } else if (a >= 0x4000 && a < 0x8000) {
    ram_[1] &= 0x7F;
    tpi_.write(a & 7, v);
    wire();
  }
}

std::uint8_t Cbm1551::peek(std::uint16_t a) const {
  if (a < 0x1000) {
    return ram_[a & 0x07FF];
  }
  if (a >= 0x4000 && a < 0x8000) {
    return tpi_.read(a & 7);
  }
  return a >= 0xC000 ? config_.rom[a & 0x3FFF] : 0xFF;
}

bool Cbm1551::host_read(std::uint16_t address, std::uint8_t& value) const {
  // the cable's chip select: address bit 5 against the drive's port C bit 2 (8: $FEF0, 9: $FEC0)
  if ((((address >> 3) ^ tpi_.output(2)) & 0x04) != 0) {
    return false;
  }
  value = cable_.read(address & 7);
  return true;
}

bool Cbm1551::host_write(std::uint16_t address, std::uint8_t value) {
  if ((((address >> 3) ^ tpi_.output(2)) & 0x04) != 0) {
    return false;
  }
  cable_.write(address & 7, value);
  wire();
  return true;
}

void Cbm1551::insert(std::shared_ptr<GcrDisk> disk) {
  write_protect_ = disk && disk->write_protected;
  head_.insert(std::move(disk));
  disk_change_ = kDiskChange;
}

void Cbm1551::eject() {
  head_.eject();
  disk_change_ = kDiskChange;
}

void Cbm1551::tick() {
  // the interrupt timer: a pulse every 8.3 ms
  if (--irq_timer_ < 0) {
    cpu_.set_irq(true);
    if (irq_timer_ < -kIrqLength) {
      irq_timer_ = kIrqPeriod;
      cpu_.set_irq(false);
    }
  }
  // write protect (bit 4: 1 when the tab lets it write), inverted for a moment as a disk goes in or out (the DOS
  // sees the change)
  bool wp = head_.disk() != nullptr && head_.disk()->write_protected;
  if (disk_change_ > 0) {
    --disk_change_;
    wp = !wp;
  }
  ram_[1] = static_cast<std::uint8_t>((ram_[1] & ~0x10) | (wp ? 0x00 : 0x10));
  // the mechanism: the stepper and motor from the port, the bit rate from bits 5-6, read or write from port C bit 4
  const std::uint8_t p = ram_[1];
  const bool writing = (tpi_.output(2) & 0x10) == 0;
  head_.rotate(16, (p & 0x04) != 0, (p >> 5) & 3, writing, tpi_.output(1));
  head_.step(p & 3);
  const bool ready = head_.byte_ready();
  if (ready && !byte_ready_seen_) {
    tpi_.in[1] = writing ? 0xFF : head_.read_byte();
    if (!head_.sync()) {
      ram_[1] |= 0x80;
    }
  }
  byte_ready_seen_ = ready;
  tpi_.set_bits(2, 0x40, head_.sync() ? 0x00 : 0x40);
  // two CPU cycles a microsecond
  cpu_.tick();
  cpu_.tick();
}

void Cbm1551::sync_state(emu::StateArchive& ar) {
  ar.section("Cbm1551", 1, [&] {
    cpu_.sync_state(ar);
    ar.sync_array("ram", std::span(ram_));
    ar.section("tpi", 1, [&] { tpi_.sync_state(ar); });
    ar.section("cable", 1, [&] { cable_.sync_state(ar); });
    ar.sync("data_bus", data_bus_);
    ar.sync("irq_timer", irq_timer_);
    ar.sync("byte_ready_seen", byte_ready_seen_);
    ar.sync("disk_change", disk_change_);
    head_.sync_state(ar);
  });
}

} // namespace vitrine::devices
