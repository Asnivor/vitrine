// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder
// Derived from: MAME @ db241df3f0 src/mame/act/victor9k_fdc.cpp and victor9k_fdc.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/victor9000/floppy.h"

#include <algorithm>
#include <cstdlib>

namespace vitrine::cores::victor9000 {
namespace {

constexpr int kSpeedRamBytes = 64;
constexpr int kSpeedCycle = 3; // microseconds: 15 clocks at 5 MHz

// A bit of the byte that the ROM gives for a group of ten, whose other bits come straight from the group.
constexpr int kGoodCode = 0x08;

bool bit_of(int value, int bit) { return (value >> bit & 1) != 0; }

// A port's pins: what the 6522 drives, and elsewhere what comes in.
std::uint8_t pins(const devices::Via6522::Port& port, int inputs) {
  return static_cast<std::uint8_t>((port.or_ & port.ddr) | (inputs & ~port.ddr));
}

// CA2 or CB2, which only takes a level while the control register has it as an input.
void set_second_line(devices::Via6522& via, devices::Via6522::Port& port, bool level) {
  const int control = &port == &via.a ? via.pcr() : via.pcr() >> 4;
  if (!bit_of(control, 3)) {
    port.c2 = level ? 1 : 0;
  }
}

} // namespace

FloppyBoard::FloppyBoard(std::span<const std::uint8_t> speed_program, std::span<const std::uint8_t> code_table)
    : speed_(SpeedLink{this}, speed_program, kSpeedRamBytes) {
  std::copy_n(code_table.begin(), std::min(code_table.size(), code_table_.size()), code_table_.begin());
}

void FloppyBoard::reset() {
  for (devices::Via6522& via : vias_) {
    via.reset();
  }
  for (ViaRest& rest : rests_) {
    rest.wake();
  }
  speed_.reset();
  speed_held_ = true;
  speed_wait_ = 0;
  for (Drive& drive : drives_) {
    drive.motor = false;
  }
  byte_ready_ = false;
}

// ---- the processor's side ----

std::uint8_t FloppyBoard::read(int chip, int reg) {
  if (static_cast<std::size_t>(chip) == kBytes) {
    byte_ready_ = false;
  }
  set_pins(); // a 6522 lets go of its pins at the end of each cycle
  rests_[static_cast<std::size_t>(chip)].wake();
  return vias_[static_cast<std::size_t>(chip)].read(reg);
}

void FloppyBoard::write(int chip, int reg, std::uint8_t value) {
  if (static_cast<std::size_t>(chip) == kBytes) {
    byte_ready_ = false;
  }
  rests_[static_cast<std::size_t>(chip)].wake();
  vias_[static_cast<std::size_t>(chip)].write(reg, value);
  read_outputs();
}

bool FloppyBoard::interrupt() const {
  return std::ranges::any_of(vias_, [](const devices::Via6522& via) { return via.irq(); });
}

bool FloppyBoard::light(int drive) const {
  const devices::Via6522::Port& port = vias_[kLines].a;
  const int bit = drive == 0 ? 0 : 2;
  return bit_of(port.or_ & port.ddr, bit);
}

// ---- time ----

void FloppyBoard::tick() {
  if (!speed_held_) {
    if (speed_wait_ == 0) {
      speed_wait_ = speed_.step() * kSpeedCycle;
    }
    --speed_wait_;
  }
  for (std::size_t which = 0; which < spindles_.size(); ++which) {
    run_spindle(which);
  }
  run_disk();
  run_vias();
}

// What set_pins() drives into the four lines of each, except from the 6522s' own outputs: a write to those wakes them.
void FloppyBoard::run_vias() {
  const int doors = (drives_[0].disk == nullptr ? 1 : 0) | (drives_[1].disk == nullptr ? 2 : 0);
  // (the 8048's two lines arrive through the pins of the second 6522, which can drive them itself)
  constexpr int kReadyLines = 0xC0;
  const int ready = (speed_port2_ & kReadyLines) >> 6 | (outputs(vias_[kLines].b) & 3) << 2 |
                    (vias_[kLines].b.ddr & 3) << 4;
  const std::array<int, 3> lines = {doors, 0, ready | (byte_pin_ ? 0x40 : 0)};
  for (std::size_t chip = 0; chip < vias_.size(); ++chip) {
    rests_[chip].start(vias_[chip], lines[chip]);
  }
  if (std::ranges::all_of(rests_, &ViaRest::resting)) {
    return;
  }
  set_pins();
  for (std::size_t chip = 0; chip < vias_.size(); ++chip) {
    rests_[chip].finish(vias_[chip]);
  }
}

// The lines into the 6522s.
void FloppyBoard::set_pins() {
  devices::Via6522& motors = vias_[kMotors];
  devices::Via6522& lines = vias_[kLines];
  devices::Via6522& bytes = vias_[kBytes];

  // Four lines for each drive that say what speed it is to turn at, both ways between the processor and the 8048.
  motors.a.p = pins(motors.a, speed_port1_ | 0xF0);
  motors.b.p = pins(motors.b, speed_port1_ >> 4 | 0xF0);
  motors.a.c1 = drives_[0].disk == nullptr ? 1 : 0;
  motors.b.c1 = drives_[1].disk == nullptr ? 1 : 0;

  const devices::VictorDisk* disk = drives_[drive_].disk.get();
  int port_a = 0xFF;
  port_a &= drives_[0].track == 0 ? ~0x02 : 0xFF;
  port_a &= drives_[1].track == 0 ? ~0x08 : 0xFF;
  port_a &= disk != nullptr && !disk->write_protected ? ~0x40 : 0xFF;
  port_a &= sync_pin_ ? 0xFF : ~0x80;
  lines.a.p = pins(lines.a, port_a);

  constexpr int kDoubleSidedDrives = 0x20;
  int port_b = 0xFF & ~kDoubleSidedDrives;
  port_b &= bit_of(speed_port2_, 6) ? 0xFF : ~0x01;
  port_b &= bit_of(speed_port2_, 7) ? 0xFF : ~0x02;
  port_b &= drives_[1].disk != nullptr ? ~0x08 : 0xFF;
  port_b &= drives_[0].disk != nullptr ? ~0x10 : 0xFF;
  lines.b.p = pins(lines.b, port_b);
  lines.b.c1 = bit_of(lines.b.p, 7) ? 1 : 0;

  bytes.a.p = decoded();
  bytes.a.c1 = byte_pin_ ? 1 : 0;
  set_second_line(bytes, bytes.a, bit_of(lines.b.p, 0));
  bytes.b.p = outputs(bytes.b);
  bytes.b.c1 = bit_of(bytes.b.p, 7) ? 1 : 0;
  set_second_line(bytes, bytes.b, bit_of(lines.b.p, 1));
}

// What the processor has changed that the board does something about.
void FloppyBoard::read_outputs() {
  const int select = outputs(vias_[kLines].a);
  side_ = bit_of(select, 4) ? 1 : 0;
  drive_ = bit_of(select, 5) ? 1 : 0;

  // The 8048 runs only while its line is driven low.
  const bool held = bit_of(outputs(vias_[kLines].b), 2);
  if (held && !speed_held_) {
    speed_.reset();
    speed_wait_ = 0;
  }
  speed_held_ = held;

  step(0, outputs(vias_[kMotors].a) >> 4);
  step(1, outputs(vias_[kMotors].b) >> 4);
}

// The stepping motors, a track for each quarter of their turn.
void FloppyBoard::step(std::size_t which, int phase) {
  const int previous = phases_[which];
  if (phase == previous) {
    return;
  }
  phases_[which] = static_cast<std::uint8_t>(phase);
  const bool enabled = !bit_of(outputs(vias_[kLines].b), which == 0 ? 6 : 7);
  if (!enabled) {
    return;
  }
  constexpr std::array<int, 4> kInward = {0xA, 0x6, 0x5, 0x9};
  const auto from = std::ranges::find(kInward, previous) - kInward.begin();
  const auto to = std::ranges::find(kInward, phase) - kInward.begin();
  if (from == 4 || to == 4) {
    return;
  }
  Drive& drive = drives_[which];
  if (to == (from + 1) % 4 && drive.track < devices::VictorDisk::kTracks - 1) {
    ++drive.track;
    ++drive.steps;
  } else if (to == (from + 3) % 4 && drive.track > 0) {
    --drive.track;
    ++drive.steps;
  }
}

// ---- the motors ----

std::uint8_t FloppyBoard::speed_port_in(int port) const {
  if (port == 1) {
    const int first = outputs(vias_[kMotors].a) & 15;
    const int second = outputs(vias_[kMotors].b) & 15;
    return static_cast<std::uint8_t>(second << 4 | first);
  }
  const int ready = outputs(vias_[kLines].b) & 3;
  return static_cast<std::uint8_t>(0x3F | ready << 6);
}

void FloppyBoard::speed_port_out(int port, std::uint8_t value) {
  if (port == 1) {
    speed_port1_ = value;
    return;
  }
  speed_port2_ = value;
  for (std::size_t which = 0; which < drives_.size(); ++which) {
    const int lines = value >> (which * 2);
    const bool start = bit_of(lines, 0);
    const bool stop = bit_of(lines, 1);
    if (stop) {
      drives_[which].motor = false;
    } else if (start) {
      drives_[which].motor = true;
    }
  }
}

void FloppyBoard::set_speed(std::uint8_t level) {
  if (bit_of(speed_port2_, 5)) {
    spindles_[0].level = level;
  }
  if (bit_of(speed_port2_, 4)) {
    spindles_[1].level = level;
  }
}

// The speed for a level isn't documented, but the 8048 measures what it gets and corrects the level, so any range that
// has all nine speeds in it will do.
int FloppyBoard::turns(const Spindle& spindle) {
  constexpr int kSlowest = 24'000;
  constexpr int kFastest = 43'000;
  return kSlowest + (255 - spindle.level) * (kFastest - kSlowest) / 255;
}

// The tachometer gives 256 periods a second at 300 turns a minute.
void FloppyBoard::run_spindle(std::size_t which) {
  if (!drives_[which].motor) {
    return;
  }
  constexpr std::int32_t kHalfPeriod = 58'593'750;
  Spindle& spindle = spindles_[which];
  spindle.tachometer_time += turns(spindle);
  if (spindle.tachometer_time >= kHalfPeriod) {
    spindle.tachometer_time -= kHalfPeriod;
    spindle.tachometer = !spindle.tachometer;
  }
}

// ---- the bits ----

// The controller's own clock is 15 MHz / 32: 15 parts in 32 of a bit each microsecond.
void FloppyBoard::run_disk() {
  constexpr std::int32_t kParts = 15;
  constexpr std::int32_t kBit = 32;
  bit_time_ += kParts;
  if (bit_time_ >= kBit) {
    bit_time_ -= kBit;
    clock_bit();
  }
}

void FloppyBoard::clock_bit() {
  const bool reading = vias_[kLines].a.c2 != 0;
  Drive& drive = drives_[drive_];
  devices::VictorDisk* disk = drive.disk.get();
  bool bit = false;
  if (disk != nullptr && drive.motor) {
    const devices::VictorDisk::Track& track = disk->track(side_, drive.track);
    if (track.bit_count != 0) {
      std::uint32_t& head = head_[drive_];
      head = head + 1 >= track.bit_count ? 0 : head + 1;
      if (reading) {
        // The clock follows the disk only while its speed is about what the track was written at.
        constexpr int kTolerance = 8; // per cent
        const int right = devices::VictorDisk::speed_of(side_, drive.track) * 100;
        const bool locked = std::abs(turns(spindles_[drive_]) - right) * 100 <= right * kTolerance;
        bit = locked && track.bit(head);
      } else if (!disk->write_protected) {
        disk->write_bit(side_, drive.track, head, bit_of(write_shift_, 9));
      }
    }
  }

  constexpr int kGroup = 0x3FF;
  read_shift_ = static_cast<std::uint16_t>((read_shift_ << 1 | (bit ? 1 : 0)) & kGroup);
  const bool sync_pin = read_shift_ != kGroup;
  if (reading && !sync_pin) {
    bit_count_ = 0;
  } else if (!reading || sync_pin_) {
    bit_count_ = static_cast<std::uint8_t>(bit_count_ == 9 ? 0 : bit_count_ + 1);
  }
  if (sync_pin) {
    sync_bits_ = 0;
    sync_bytes_ = 9;
  } else if (!sync_pin_) {
    ++sync_bits_;
    if (sync_bits_ == 10) {
      sync_bits_ = 0;
      sync_bytes_ = static_cast<std::uint8_t>((sync_bytes_ + 1) & 15);
    }
  }
  sync_pin_ = sync_pin;
  long_sync_pin_ = sync_bytes_ != 15 || sync_bits_ != 9;

  const devices::Via6522::Port& data = vias_[kBytes].b;
  const int wanted = outputs(data);
  const int write_sync = vias_[kMotors].a.c2 != 0 ? 0x10 : 0;
  code_address_ = static_cast<std::uint16_t>(reading ? 0x400 | read_shift_
                                                     : 0x200 | (wanted & 0xF0) << 1 | write_sync | (wanted & 0x0F));
  code_ = code_table_[code_address_];

  const bool byte_pin = bit_count_ != 9;
  if (!byte_pin) {
    write_shift_ = static_cast<std::uint16_t>((code_ & 0xC0) << 2 | (code_address_ & 0x80) | (code_ & 0x3C) << 1 |
                                              (code_address_ & 0x04) | (code_ & 0x03));
    byte_ready_ = byte_ready_ || byte_pin_;
  } else {
    write_shift_ = static_cast<std::uint16_t>(write_shift_ << 1 & kGroup);
  }
  byte_pin_ = byte_pin;
}

// The byte in a group of ten: some of its bits are the group's own and the ROM gives the others.
std::uint8_t FloppyBoard::decoded() const {
  const int bits = (bit_of(code_, 6) ? 0x80 : 0) | (bit_of(code_address_, 7) ? 0x40 : 0) | (code_ & 0x33) |
                   (bit_of(code_, 2) ? kGoodCode : 0) | (code_address_ & 0x04);
  return static_cast<std::uint8_t>(bits);
}

void FloppyBoard::sync_state(emu::StateArchive& archive) {
  archive.section("victor_floppy", 1, [&] {
    for (devices::Via6522& via : vias_) {
      via.sync_state(archive);
    }
    for (ViaRest& rest : rests_) {
      rest.sync_state(archive);
    }
    speed_.sync_state(archive);
    archive.sync("speed_held", speed_held_);
    archive.sync("speed_wait", speed_wait_);
    archive.sync("speed_port1", speed_port1_);
    archive.sync("speed_port2", speed_port2_);
    for (Drive& drive : drives_) {
      archive.sync("motor", drive.motor);
      archive.sync("track", drive.track);
      if (archive.is_reading()) {
        drive.track = std::clamp(drive.track, 0, devices::VictorDisk::kTracks - 1);
      }
    }
    for (Spindle& spindle : spindles_) {
      archive.sync("level", spindle.level);
      archive.sync("tachometer", spindle.tachometer);
      archive.sync("tachometer_time", spindle.tachometer_time);
    }
    archive.sync_array("phases", std::span(phases_));
    archive.sync("bit_time", bit_time_);
    archive.sync_array("head", std::span(head_));
    archive.sync("read_shift", read_shift_);
    archive.sync("write_shift", write_shift_);
    archive.sync("code_address", code_address_);
    archive.sync("code", code_);
    archive.sync("bit_count", bit_count_);
    archive.sync("sync_bits", sync_bits_);
    archive.sync("sync_bytes", sync_bytes_);
    archive.sync("sync_pin", sync_pin_);
    archive.sync("long_sync_pin", long_sync_pin_);
    archive.sync("byte_pin", byte_pin_);
    archive.sync("byte_ready", byte_ready_);
    if (archive.is_reading()) {
      code_address_ &= 0x7FF;
      read_outputs();
    }
  });
}

} // namespace vitrine::cores::victor9000
