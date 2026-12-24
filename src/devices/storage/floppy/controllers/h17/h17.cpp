// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The registers, the latch's bits and the S2350's flags are described by MAME's H-17 card and S2350
// (src/devices/bus/heathzenith/h89/h17_fdc.cpp and src/devices/machine/s2350.cpp, BSD-3-Clause, Mark Garlanger).

#include "devices/storage/floppy/controllers/h17/h17.h"

#include <string>

namespace vitrine::devices {

void H17Controller::reset() {
  selected_ = -1;
  motor_ = false;
  stepping_ = false;
  write_gate_ = false;
  ram_writable_ = false;
  receive_shift_ = 0;
  received_ = 0;
  receive_count_ = 0;
  searching_ = false;
  in_sync_ = false;
  sync_found_ = false;
  available_ = false;
  overrun_ = false;
  holding_empty_ = true;
  fill_sent_ = false;
}

void H17Controller::run_to(std::int64_t clock) {
  const std::int64_t end = clock / kClocksPerBit;
  while (bits_ < end) {
    pass_bit();
    ++bits_;
  }
}

H17Controller::Drive* H17Controller::turning_drive() {
  if (selected_ < 0 || !motor_) {
    return nullptr;
  }
  Drive& drive = drives_[static_cast<std::size_t>(selected_)];
  return drive.disk ? &drive : nullptr;
}

void H17Controller::pass_bit() {
  Drive* drive = turning_drive();
  const bool sent = next_sent_bit();
  bool value = false;
  if (drive != nullptr) {
    HardSectorDisk& disk = *drive->disk;
    const int side = side_ < disk.layout().sides ? side_ : 0;
    if (write_gate_ && !disk.write_protected) {
      disk.write_bit(drive->cylinder, side, position(), sent);
    }
    value = disk.bit(drive->cylinder, side, position());
  }
  receive_bit(value);
}

void H17Controller::receive_bit(bool value) {
  if (!in_sync_ && !searching_) {
    return;
  }
  receive_shift_ = static_cast<std::uint8_t>((receive_shift_ >> 1) | (value ? 0x80 : 0));
  if (!in_sync_) {
    if (receive_shift_ == sync_) {
      in_sync_ = true;
      sync_found_ = true;
      receive_count_ = 0;
    }
    return;
  }
  if (++receive_count_ == 8) {
    receive_count_ = 0;
    overrun_ = overrun_ || available_;
    received_ = receive_shift_;
    available_ = true;
  }
}

bool H17Controller::next_sent_bit() {
  if (send_count_ == 0) {
    fill_sent_ = fill_sent_ || holding_empty_;
    send_shift_ = holding_empty_ ? fill_ : holding_;
    holding_empty_ = true;
  }
  const bool bit = ((send_shift_ >> send_count_) & 1) != 0;
  send_count_ = (send_count_ + 1) % 8;
  return bit;
}

std::uint8_t H17Controller::read(int address) {
  switch (address & 3) {
  case 0:
    available_ = false;
    return received_;
  case 1: {
    const auto status = static_cast<std::uint8_t>((available_ ? 0x01 : 0) | (overrun_ ? 0x02 : 0) | (sync_found_ ? 0x08 : 0) |
                                                  (fill_sent_ ? 0x40 : 0) | (holding_empty_ ? 0x80 : 0));
    fill_sent_ = false;
    overrun_ = false;
    sync_found_ = false;
    return status;
  }
  case 2: // the search for a sync character begins
    sync_found_ = false;
    searching_ = true;
    in_sync_ = false;
    receive_shift_ = 0;
    receive_count_ = 0;
    return sync_;
  default:
    return drive_status();
  }
}

void H17Controller::write(int address, std::uint8_t value) {
  switch (address & 3) {
  case 0:
    holding_ = value;
    holding_empty_ = false;
    break;
  case 1:
    fill_ = value;
    break;
  case 2:
    sync_ = value;
    break;
  default:
    write_latch(value);
    break;
  }
}

// Ten sector holes to a turn, and the index hole halfway between the last and the first. The ROM reads a sector from 17
// bits after its hole passes.
bool H17Controller::hole() const {
  constexpr int kSectorBits = kTurnBits / 10;
  constexpr int kHoleBits = kClockHz / kClocksPerBit / 500; // 2 ms
  constexpr int kIndex = kTurnBits - kSectorBits / 2;
  const int at = position();
  return at % kSectorBits < kHoleBits || (at >= kIndex && at < kIndex + kHoleBits);
}

std::uint8_t H17Controller::drive_status() const {
  std::uint8_t status = sync_found_ ? 0x08 : 0;
  if (selected_ >= 0) {
    const Drive& drive = drives_[static_cast<std::size_t>(selected_)];
    const bool passes = drive.disk && motor_ && hole();
    const bool is_protected = drive.disk && drive.disk->write_protected;
    status = static_cast<std::uint8_t>(status | (passes ? 0x01 : 0) | (drive.cylinder == 0 ? 0x02 : 0) |
                                       (is_protected ? 0x04 : 0));
  }
  return status;
}

void H17Controller::write_latch(std::uint8_t value) {
  constexpr int kWriteGate = 0x01;
  constexpr int kFirstDrive = 0x02;
  constexpr int kMotor = 0x10;
  constexpr int kInward = 0x20;
  constexpr int kStep = 0x40;
  constexpr int kRamWritable = 0x80;
  constexpr int kLastCylinder = 79;
  write_gate_ = (value & kWriteGate) != 0;
  motor_ = (value & kMotor) != 0;
  ram_writable_ = (value & kRamWritable) != 0;
  selected_ = -1;
  for (int number = static_cast<int>(kDrives) - 1; number >= 0; --number) {
    if ((value & (kFirstDrive << number)) != 0) {
      selected_ = number;
    }
  }
  const bool step = (value & kStep) != 0;
  if (step && !stepping_ && selected_ >= 0) {
    Drive& drive = drives_[static_cast<std::size_t>(selected_)];
    const int next = drive.cylinder + ((value & kInward) != 0 ? 1 : -1);
    if (next >= 0 && next <= kLastCylinder) {
      drive.cylinder = next;
      ++drive.steps;
    }
  }
  stepping_ = step;
}

void H17Controller::sync_state(emu::StateArchive& archive) {
  archive.section("h17", 1, [&] {
    for (std::size_t index = 0; index < kDrives; ++index) {
      archive.sync("cylinder" + std::to_string(index), drives_[index].cylinder);
    }
    archive.sync("bits", bits_);
    archive.sync("selected", selected_);
    archive.sync("side", side_);
    archive.sync("motor", motor_);
    archive.sync("stepping", stepping_);
    archive.sync("write_gate", write_gate_);
    archive.sync("ram_writable", ram_writable_);
    archive.sync("sync", sync_);
    archive.sync("receive_shift", receive_shift_);
    archive.sync("received", received_);
    archive.sync("receive_count", receive_count_);
    archive.sync("searching", searching_);
    archive.sync("in_sync", in_sync_);
    archive.sync("sync_found", sync_found_);
    archive.sync("available", available_);
    archive.sync("overrun", overrun_);
    archive.sync("fill", fill_);
    archive.sync("holding", holding_);
    archive.sync("send_shift", send_shift_);
    archive.sync("send_count", send_count_);
    archive.sync("holding_empty", holding_empty_);
    archive.sync("fill_sent", fill_sent_);
  });
}

} // namespace vitrine::devices
