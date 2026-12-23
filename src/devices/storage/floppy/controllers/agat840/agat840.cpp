// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// From the controller's technical description and programmer's manual (agatcomp.ru, "Контроллер НГМД 840К"). MAME's
// src/devices/bus/a2bus/agat_fdc.cpp (BSD-3-Clause, Sergey Svishchev) was read alongside.

#include "devices/storage/floppy/controllers/agat840/agat840.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

constexpr int kByteClocks = 2288; // 32 us, in fifths of a master clock
constexpr int kClockParts = 5;
constexpr int kMotorRun = Agat840::kClockHz; // a second after it is switched off
constexpr std::size_t kIndexBytes = 125;     // the hole passes in 4 ms

// The first 8255's port C.
constexpr std::uint8_t kInwards = 0x04;
constexpr std::uint8_t kSecondDrive = 0x08;
constexpr std::uint8_t kSecondHead = 0x10;
constexpr std::uint8_t kWriting = 0x40;
constexpr std::uint8_t kMotorOn = 0x80;
// Its port B: the drives' kinds (both have 80 tracks and two sides), then what the selected one says, low when true.
constexpr std::uint8_t kNoIndex = 0x10;
constexpr std::uint8_t kWritable = 0x20;
constexpr std::uint8_t kNotTrackZero = 0x40;
constexpr std::uint8_t kNotReady = 0x80;
// The second 8255's port C, in mode 1.
constexpr std::uint8_t kWriteReady = 0x01;
constexpr std::uint8_t kWriteTaken = 0x02;
constexpr std::uint8_t kWriteEnable = 0x04;
constexpr std::uint8_t kReadReady = 0x08;
constexpr std::uint8_t kReadEnable = 0x10;
constexpr std::uint8_t kReadFull = 0x20;
constexpr std::uint8_t kNoSync = 0x40;
constexpr std::uint8_t kReady = 0x80;

constexpr std::uint8_t kModeWord = 0x80; // else an 8255's control word sets or clears a bit of port C
constexpr int bit_of(std::uint8_t word) { return (word >> 1) & 7; }

} // namespace

void Agat840::reset() {
  control_ = 0; // the motor runs down as if switched off
  unused_port_ = 0;
  byte_read_ = false;
  byte_wanted_ = false;
  watch_read_ = false;
  watch_write_ = false;
  sync_wanted_ = true;
  write_sync_ = false;
}

void Agat840::mount(std::size_t drive, agat_disk::Image* image) {
  drives_[drive].image = image;
  drives_[drive].position = 0;
}

std::size_t Agat840::selected() const { return (control_ & kSecondDrive) != 0 ? 1 : 0; }

std::size_t Agat840::track() const {
  return drives_[selected()].cylinder * agat_disk::kHeads + ((control_ & kSecondHead) != 0 ? 1 : 0);
}

std::uint8_t Agat840::status() const {
  const Drive& drive = drives_[selected()];
  std::uint8_t status = drive.cylinder != 0 ? kNotTrackZero : 0;
  if (drive.image == nullptr) {
    return static_cast<std::uint8_t>(status | kNoIndex | kNotReady);
  }
  const bool index = motor_clocks_ > 0 && drive.position < kIndexBytes;
  status = static_cast<std::uint8_t>(status | (index ? 0 : kNoIndex));
  status = static_cast<std::uint8_t>(status | (drive.image->write_protected() ? 0 : kWritable));
  return static_cast<std::uint8_t>(status | (motor_clocks_ > 0 ? 0 : kNotReady));
}

std::uint8_t Agat840::handshake() const {
  const bool read_ready = watch_read_ && byte_read_;
  const bool write_ready = watch_write_ && byte_wanted_;
  int bits = write_ready ? kWriteReady : 0;
  bits |= byte_wanted_ ? kWriteTaken : 0;
  bits |= watch_write_ ? kWriteEnable : 0;
  bits |= read_ready ? kReadReady : 0;
  bits |= watch_read_ ? kReadEnable : 0;
  bits |= byte_read_ ? kReadFull : 0;
  bits |= sync_wanted_ ? kNoSync : 0;
  bits |= read_ready || write_ready ? kReady : 0;
  return static_cast<std::uint8_t>(bits);
}

std::uint8_t Agat840::peek(int port) const {
  switch (port) {
  case 0:
    return unused_port_;
  case 1:
    return status();
  case 2:
    return control_;
  case 4:
    return read_byte_;
  case 5:
    return write_byte_;
  case 6:
    return handshake();
  default:
    return 0xFF;
  }
}

std::uint8_t Agat840::read(int port) {
  const std::uint8_t value = peek(port);
  if (port == 4) {
    byte_read_ = false;
  }
  return value;
}

void Agat840::write(int port, std::uint8_t value) {
  switch (port) {
  case 0:
    unused_port_ = value;
    break;
  case 2:
    set_control(value);
    break;
  case 3:
    write_control(value);
    break;
  case 5:
    write_byte_ = value;
    byte_wanted_ = false;
    break;
  case 6:
    watch_read_ = (value & kReadEnable) != 0;
    watch_write_ = (value & kWriteEnable) != 0;
    break;
  case 7:
    write_mode(value);
    break;
  case 8:
    write_sync_ = true;
    break;
  case 9:
    step();
    break;
  case 10:
    sync_wanted_ = true;
    break;
  default:
    break;
  }
}

void Agat840::write_control(std::uint8_t value) {
  if ((value & kModeWord) != 0) {
    set_control(0);
    return;
  }
  const int mask = 1 << bit_of(value);
  set_control(static_cast<std::uint8_t>((value & 1) != 0 ? control_ | mask : control_ & ~mask));
}

void Agat840::set_control(std::uint8_t value) {
  const int changed = control_ ^ value;
  control_ = value;
  if ((changed & kMotorOn) != 0 || (value & kMotorOn) != 0) {
    motor_clocks_ = kMotorRun;
  }
  if ((changed & kWriting) != 0) {
    byte_wanted_ = (value & kWriting) != 0;
    byte_read_ = false;
    write_sync_ = false;
  }
}

void Agat840::write_mode(std::uint8_t value) {
  if ((value & kModeWord) != 0) {
    watch_read_ = false;
    watch_write_ = false;
    byte_read_ = false;
    byte_wanted_ = false;
    return;
  }
  const int mask = 1 << bit_of(value);
  const bool on = (value & 1) != 0;
  if (mask == kReadEnable) {
    watch_read_ = on;
  } else if (mask == kWriteEnable) {
    watch_write_ = on;
  }
}

void Agat840::step() {
  Drive& drive = drives_[selected()];
  ++drive.steps;
  if ((control_ & kInwards) != 0) {
    drive.cylinder = std::min(drive.cylinder + 1, agat_disk::kCylinders - 1);
  } else if (drive.cylinder > 0) {
    --drive.cylinder;
  } else {
    ++drive.bumps;
  }
}

void Agat840::turn() {
  if ((control_ & kMotorOn) == 0) {
    motor_clocks_ = std::max(motor_clocks_ - kCycleClocks, 0);
  }
  byte_clocks_ += kCycleClocks * kClockParts;
  if (byte_clocks_ >= kByteClocks) {
    byte_clocks_ -= kByteClocks;
    pass_byte();
  }
}

void Agat840::pass_byte() {
  Drive& drive = drives_[selected()];
  if (drive.image == nullptr) {
    return;
  }
  const std::size_t index = track();
  const agat_disk::Track& bytes = drive.image->track(index);
  drive.position = drive.position + 1 < bytes.bytes.size() ? drive.position + 1 : 0;
  if ((control_ & kWriting) != 0) {
    if (!drive.image->write_protected()) {
      drive.image->write(index, drive.position, write_byte_, write_sync_);
    }
    write_sync_ = false;
    byte_wanted_ = true;
    return;
  }
  read_byte_ = bytes.bytes[drive.position];
  byte_read_ = true;
  if (bytes.sync[drive.position] != 0) {
    sync_wanted_ = false;
  }
}

void Agat840::sync_state(emu::StateArchive& archive) {
  archive.section("agat840", 1, [&] {
    archive.sync("control", control_);
    archive.sync("unused_port", unused_port_);
    archive.sync("motor_clocks", motor_clocks_);
    archive.sync("byte_clocks", byte_clocks_);
    archive.sync("read_byte", read_byte_);
    archive.sync("write_byte", write_byte_);
    archive.sync("byte_read", byte_read_);
    archive.sync("byte_wanted", byte_wanted_);
    archive.sync("watch_read", watch_read_);
    archive.sync("watch_write", watch_write_);
    archive.sync("sync_wanted", sync_wanted_);
    archive.sync("write_sync", write_sync_);
    for (Drive& drive : drives_) {
      auto cylinder = static_cast<std::uint32_t>(drive.cylinder);
      auto position = static_cast<std::uint32_t>(drive.position);
      archive.sync("cylinder", cylinder);
      archive.sync("position", position);
      archive.sync("steps", drive.steps);
      archive.sync("bumps", drive.bumps);
      if (cylinder >= agat_disk::kCylinders) {
        throw emu::StateError("Agat disk drive: the head is out of range");
      }
      drive.cylinder = cylinder;
      drive.position = position;
    }
  });
}

} // namespace vitrine::devices
