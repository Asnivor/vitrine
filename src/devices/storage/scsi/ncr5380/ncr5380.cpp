// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Patrick Mackinlay
// Derived from: MAME @ db241df3f0 src/devices/machine/ncr5380.cpp, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/storage/scsi/ncr5380/ncr5380.h"

namespace vitrine::devices {
namespace {

// The initiator command register.
constexpr std::uint8_t kAssertReset = 0x80;
constexpr std::uint8_t kArbitrationInProgress = 0x40;  // (read)
constexpr std::uint8_t kAssertAcknowledge = 0x10;
constexpr std::uint8_t kAssertBusy = 0x08;
constexpr std::uint8_t kAssertSelect = 0x04;
constexpr std::uint8_t kAssertAttention = 0x02;
constexpr std::uint8_t kAssertData = 0x01;
constexpr std::uint8_t kCommandWritable = 0x9f;

// The mode register.
constexpr std::uint8_t kArbitrate = 0x01;
constexpr std::uint8_t kDmaMode = 0x02;
constexpr std::uint8_t kMonitorBusy = 0x04;

} // namespace

void Ncr5380::clear_registers() {
  output_ = command_ = mode_ = target_command_ = input_ = select_enable_ = 0;
  arbitrating_ = busy_error_ = interrupt_ = data_request_ = byte_waiting_ = dma_acknowledge_ = false;
  transfer_ = Transfer::kNone;
}

void Ncr5380::reset(std::uint64_t now) {
  clear_registers();
  run(now);
}

// ---- the bus ----

void Ncr5380::collect() {
  targets_ = {};
  for (const ScsiBusTarget* disk : disks_) {
    if (disk == nullptr) {
      continue;
    }
    const ScsiTargetLines& one = disk->lines();
    targets_.busy |= one.busy;
    targets_.request |= one.request;
    targets_.message |= one.message;
    targets_.command |= one.command;
    targets_.input |= one.input;
    targets_.data |= one.data;
  }
}

void Ncr5380::drive() {
  initiator_.reset = (command_ & kAssertReset) != 0;
  initiator_.busy = (command_ & kAssertBusy) != 0 || arbitrating_;
  initiator_.select = (command_ & kAssertSelect) != 0;
  initiator_.attention = (command_ & kAssertAttention) != 0;
  initiator_.acknowledge = (command_ & kAssertAcknowledge) != 0 || dma_acknowledge_;
  // The data drivers are on only while the bus is in the output phase that the target command register names.
  const bool driving = (command_ & kAssertData) != 0 && !targets_.input && phase_matches();
  initiator_.data = driving || arbitrating_ ? output_ : std::uint8_t{0};
}

std::uint8_t Ncr5380::bus_data() const { return targets_.input ? targets_.data : initiator_.data; }

// The transfer under way and the lines it changes; whether anything moved.
bool Ncr5380::step() {
  const bool was_busy = targets_.busy;
  collect();
  bool moved = false;
  if (was_busy && !targets_.busy) {
    // the target has left the bus
    command_ &= kAssertReset;
    mode_ &= static_cast<std::uint8_t>(~kDmaMode);
    transfer_ = Transfer::kNone;
    data_request_ = byte_waiting_ = dma_acknowledge_ = false;
    if ((mode_ & kMonitorBusy) != 0) {
      busy_error_ = true;
      interrupt_ = true;
    }
    moved = true;
  }
  const bool new_request = targets_.request && !requested_;
  requested_ = targets_.request;
  if (new_request && (mode_ & kDmaMode) != 0 && !phase_matches()) {
    // The end of a transfer. A send's request for the next byte stays up: the program waits for it.
    interrupt_ = true;
    if (transfer_ == Transfer::kReceive) {
      transfer_ = Transfer::kNone;
    }
  }
  // The acknowledge of a received byte lasts until the DMA has taken it, so the target can't leave the phase before that.
  const bool taken = transfer_ != Transfer::kReceive || !data_request_;
  if (dma_acknowledge_ && !targets_.request && taken) {
    dma_acknowledge_ = false;
    if (transfer_ == Transfer::kSend) {
      data_request_ = true;
    }
    moved = true;
  } else if (targets_.request && phase_matches() && !dma_acknowledge_) {
    if (transfer_ == Transfer::kReceive && !data_request_) {
      input_ = targets_.data;
      data_request_ = true;
      dma_acknowledge_ = true;
      moved = true;
    } else if (transfer_ == Transfer::kSend && byte_waiting_) {
      byte_waiting_ = false;
      dma_acknowledge_ = true;
      moved = true;
    }
  }
  return moved;
}

void Ncr5380::run(std::uint64_t now) {
  // Each turn is one change of the lines on each side; a byte takes four, so this always settles.
  constexpr int kMostTurns = 32;
  for (int turn = 0; turn < kMostTurns; ++turn) {
    drive();
    for (ScsiBusTarget* disk : disks_) {
      if (disk != nullptr) {
        disk->update(initiator_, now);
      }
    }
    if (!step()) {
      drive();
      return;
    }
  }
}

// ---- the registers ----

std::uint8_t Ncr5380::bus_status() const {
  return static_cast<std::uint8_t>((initiator_.reset ? 0x80 : 0) | (targets_.busy || initiator_.busy ? 0x40 : 0) |
                                   (targets_.request ? 0x20 : 0) | (targets_.message ? 0x10 : 0) |
                                   (targets_.command ? 0x08 : 0) | (targets_.input ? 0x04 : 0) |
                                   (initiator_.select ? 0x02 : 0));
}

std::uint8_t Ncr5380::bus_and_status() const {
  return static_cast<std::uint8_t>((data_request_ ? 0x40 : 0) | (interrupt_ ? 0x10 : 0) |
                                   (phase_matches() ? 0x08 : 0) | (busy_error_ ? 0x04 : 0) |
                                   (initiator_.attention ? 0x02 : 0) | (initiator_.acknowledge ? 0x01 : 0));
}

std::uint8_t Ncr5380::peek(int reg) const {
  switch (reg & 7) {
  case 0:
    return bus_data();
  case 1:
    return static_cast<std::uint8_t>(command_ | (arbitrating_ ? kArbitrationInProgress : 0));
  case 2:
    return mode_;
  case 3:
    return target_command_;
  case 4:
    return bus_status();
  case 5:
    return bus_and_status();
  case 6:
    return input_;
  default:
    return 0;
  }
}

std::uint8_t Ncr5380::read(int reg, std::uint64_t now) {
  run(now);
  const std::uint8_t value = peek(reg);
  if ((reg & 7) == 7) {  // reset the parity and interrupt flags
    interrupt_ = false;
    busy_error_ = false;
  }
  return value;
}

void Ncr5380::write(int reg, std::uint8_t value, std::uint64_t now) {
  run(now);
  switch (reg & 7) {
  case 0:
    output_ = value;
    break;
  case 1:
    if ((value & kAssertReset) != 0 && (command_ & kAssertReset) == 0) {
      // the chip sees its own reset of the bus: every register is cleared, and it interrupts
      clear_registers();
      interrupt_ = true;
    }
    command_ = value & kCommandWritable;
    break;
  case 2:
    if ((value & kDmaMode) == 0) {
      transfer_ = Transfer::kNone;
      data_request_ = byte_waiting_ = dma_acknowledge_ = false;
    }
    if ((value & kMonitorBusy) == 0) {
      busy_error_ = false;
    }
    if ((value & kArbitrate) == 0) {
      arbitrating_ = false;
    } else if ((mode_ & kArbitrate) == 0) {
      // nobody else on this bus ever arbitrates: a free one is won
      arbitrating_ = !targets_.busy && !initiator_.select;
    }
    mode_ = value;
    break;
  case 3:
    target_command_ = value & 0x0f;
    break;
  case 4:
    select_enable_ = value;
    break;
  case 5:
    if ((mode_ & kDmaMode) != 0) {
      transfer_ = Transfer::kSend;
      data_request_ = true;
      byte_waiting_ = false;
    }
    break;
  case 7:
    if ((mode_ & kDmaMode) != 0) {
      transfer_ = Transfer::kReceive;
    }
    break;
  default:
    break;
  }
  run(now);
}

std::uint8_t Ncr5380::dma_read(std::uint64_t now) {
  run(now);
  const std::uint8_t value = input_;
  data_request_ = false;
  run(now);
  return value;
}

void Ncr5380::dma_write(std::uint8_t value, std::uint64_t now) {
  run(now);
  data_request_ = false;
  if ((mode_ & kDmaMode) != 0) {
    output_ = value;
    byte_waiting_ = transfer_ == Transfer::kSend;
  }
  run(now);
}

void Ncr5380::sync_state(emu::StateArchive& archive) {
  archive.section("Ncr5380", 1, [&] {
    archive.sync("Output", output_);
    archive.sync("Command", command_);
    archive.sync("Mode", mode_);
    archive.sync("TargetCommand", target_command_);
    archive.sync("Input", input_);
    archive.sync("SelectEnable", select_enable_);
    archive.sync("Arbitrating", arbitrating_);
    archive.sync("BusyError", busy_error_);
    archive.sync("Interrupt", interrupt_);
    archive.sync("DataRequest", data_request_);
    archive.sync("Requested", requested_);
    archive.sync("Transfer", transfer_);
    archive.sync("ByteWaiting", byte_waiting_);
    archive.sync("DmaAcknowledge", dma_acknowledge_);
  });
  if (archive.is_reading()) {
    collect();
    drive();
  }
}

} // namespace vitrine::devices
