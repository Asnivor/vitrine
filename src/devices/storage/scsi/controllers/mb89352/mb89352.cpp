// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Sven Schnelle
// Derived from: MAME @ db241df3f0
//               src/devices/machine/mb87030.cpp (the registers, the interrupts and the transfer's rules)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/scsi/controllers/mb89352/mb89352.h"

#include <algorithm>

namespace vitrine::devices {
namespace {

enum Register {
  kBdid = 0,
  kSctl = 1,
  kScmd = 2,
  kInts = 4,
  kPsns = 5,
  kSsts = 6,
  kSerr = 7,
  kPctl = 8,
  kMbc = 9,
  kDreg = 10,
  kTemp = 11,
  kTch = 12,
  kTcm = 13,
  kTcl = 14
};

// SCTL
constexpr int kInterruptEnable = 0x01;
constexpr int kArbitrationEnable = 0x10;
constexpr int kDisable = 0x80;
// SCMD
constexpr int kTerminationMode = 0x01;
constexpr int kProgramTransfer = 0x04;
constexpr int kResetOut = 0x10;
// INTS
constexpr int kHardError = 0x02;
constexpr int kTimeout = 0x04;
constexpr int kServiceRequired = 0x08;
constexpr int kCommandComplete = 0x10;
constexpr int kDisconnected = 0x20;
// SERR and SDGC
constexpr int kTransferOut = 0x20;
constexpr int kTransferEnable = 0x20;
// PCTL
constexpr int kBusFreeInterrupt = 0x80;

} // namespace

void Mb89352::reset() {
  id_ = 7;
  control_ = kDisable;
  command_ = 0;
  interrupts_ = 0;
  diagnosis_ = 0;
  error_ = 0;
  phase_control_ = 0;
  data_ = 0;
  temporary_ = 0;
  count_ = 0;
  fifo_head_ = 0;
  fifo_size_ = 0;
  state_ = State::Idle;
  ready_ = INT64_MAX;
  connected_ = false;
  in_progress_ = false;
  attention_ = false;
  acknowledging_ = false;
  by_dma_ = false;
}

bool Mb89352::irq() const {
  return (control_ & kInterruptEnable) != 0 && (interrupts_ != 0 || (error_ & kTransferOut) != 0);
}

bool Mb89352::data_request() const {
  if (!by_dma_ || !transferring()) {
    return false;
  }
  const bool input = (phase_control_ & 1) != 0;
  return input ? fifo_size_ > 0
               : fifo_size_ < kFifo && count_ > static_cast<std::uint32_t>(fifo_size_) && state_ == State::Transfer;
}

std::int64_t Mb89352::next_event() const { return std::min(ready_, disk_.next_event()); }

void Mb89352::run_to(std::int64_t clock, ScsiMedium* medium) {
  while (true) {
    const std::int64_t next = next_event();
    if (next > clock) {
      break;
    }
    disk_.run_to(next);
    if (ready_ <= next) {
      ready_ = INT64_MAX;
    }
    step(next, medium);
  }
}

void Mb89352::push(std::uint8_t value) {
  if (fifo_size_ < kFifo) {
    fifo_[static_cast<std::size_t>((fifo_head_ + fifo_size_) % kFifo)] = value;
    ++fifo_size_;
  }
}

std::uint8_t Mb89352::pull() {
  if (fifo_size_ > 0) {
    data_ = fifo_[static_cast<std::size_t>(fifo_head_)];
    fifo_head_ = (fifo_head_ + 1) % kFifo;
    --fifo_size_;
  }
  return data_;
}

void Mb89352::acknowledge(std::uint8_t value) {
  acknowledging_ = true;
  disk_.acknowledge(value);
}

void Mb89352::release(std::int64_t clock, ScsiMedium* medium) {
  if (acknowledging_) {
    acknowledging_ = false;
    disk_.release_acknowledge(clock, medium);
    disconnect_if_free();
  }
}

void Mb89352::disconnect_if_free() {
  if (disk_.busy() || (!connected_ && (phase_control_ & kBusFreeInterrupt) == 0)) {
    return;
  }
  if (state_ == State::Select || state_ == State::TimedOut) {
    return;
  }
  connected_ = false;
  in_progress_ = false;
  attention_ = false;
  interrupts_ = kDisconnected;
  state_ = State::Idle;
  ready_ = INT64_MAX;
}

void Mb89352::complete() {
  interrupts_ |= kCommandComplete;
  in_progress_ = false;
  state_ = State::Idle;
  ready_ = INT64_MAX;
}

void Mb89352::step(std::int64_t clock, ScsiMedium* medium) {
  if (ready_ != INT64_MAX) {
    return; // between handshakes
  }
  switch (state_) {
  case State::Idle:
  case State::TimedOut: return;
  case State::Select:
    if (!connected_) {
      connected_ = true;
      if (!disk_.select(temporary_, attention_, clock, medium)) {
        // The wait is the transfer counter's two high bytes (the data sheet's selection timeout).
        ready_ = clock + ((count_ & ~0xFFU) + 15) * 2;
        return;
      }
    }
    if (disk_.busy()) {
      complete();
      return;
    }
    count_ = 0;
    interrupts_ = kTimeout;
    state_ = State::TimedOut;
    return;
  case State::Drain:
    if (fifo_size_ == 0) {
      complete();
    }
    return;
  case State::Transfer: break;
  }
  if (acknowledging_) {
    // The last byte of a message in is left acknowledged for the program to accept.
    release(clock, medium);
    if (state_ != State::Transfer) {
      return;
    }
  }
  if (!disk_.request()) {
    return;
  }
  const auto phase = static_cast<int>(disk_.phase());
  if (phase != (phase_control_ & 7)) {
    interrupts_ |= kServiceRequired;
    in_progress_ = false;
    state_ = State::Idle;
    return;
  }
  const bool padding = (command_ & kTerminationMode) != 0;
  if (count_ == 0 && !padding) {
    complete();
    return;
  }
  if (count_ == 0) {
    // Termination mode: bytes go on being handshaken, and are not kept, until the phase changes.
    acknowledge(temporary_);
    ready_ = clock + kByteClocks;
    return;
  }
  if ((phase & 1) != 0) {
    if (fifo_size_ == kFifo) {
      return;
    }
    push(disk_.data());
    acknowledge(0);
    if ((diagnosis_ & kTransferEnable) != 0) {
      error_ |= kTransferOut;
    }
  } else {
    if (fifo_size_ == 0) {
      if ((diagnosis_ & kTransferEnable) != 0) {
        error_ |= kTransferOut;
      }
      return;
    }
    temporary_ = pull();
    if (phase == ScsiDisk::kMessageOut && count_ == 1) {
      attention_ = false;
      disk_.set_attention(false);
    }
    acknowledge(temporary_);
  }
  --count_;
  if (count_ == 0 && !padding) {
    if (phase != ScsiDisk::kMessageIn) {
      release(clock, medium);
    }
    if (state_ == State::Transfer) {
      state_ = State::Drain;
    }
  }
  if (state_ != State::Idle) {
    ready_ = clock + kByteClocks;
  }
}

void Mb89352::command(std::uint8_t value, std::int64_t clock, ScsiMedium* medium) {
  command_ = value;
  if ((value & kResetOut) != 0) {
    if ((control_ & kDisable) == 0) {
      disk_.reset();
    }
    fifo_size_ = 0;
    connected_ = false;
    in_progress_ = false;
    acknowledging_ = false;
    state_ = State::Idle;
    ready_ = INT64_MAX;
    return;
  }
  switch (value >> 5) {
  case 0: // bus release
    attention_ = false;
    if (state_ == State::Select) {
      connected_ = false;
      state_ = State::Idle;
      ready_ = INT64_MAX;
    }
    break;
  case 1: // select
    if ((control_ & kDisable) == 0) {
      state_ = State::Select;
      connected_ = false;
      ready_ = clock + ((control_ & kArbitrationEnable) != 0 ? 64 : 30);
    }
    break;
  case 2: // reset ATN
    attention_ = false;
    disk_.set_attention(false);
    break;
  case 3: // set ATN: with the next selection if there is no connection
    attention_ = true;
    if (connected_) {
      disk_.set_attention(true);
    }
    break;
  case 4: // transfer
    if (connected_) {
      by_dma_ = (value & kProgramTransfer) == 0;
      in_progress_ = true;
      state_ = State::Transfer;
      ready_ = clock + 5;
    }
    break;
  case 5: break; // transfer pause is a target's
  case 6: release(clock, medium); break;
  case 7: // set ACK
    if (connected_) {
      if ((disk_.phase() & 1) != 0) {
        temporary_ = disk_.data();
      }
      acknowledge(temporary_);
    }
    break;
  default: break;
  }
}

std::uint8_t Mb89352::read(int reg, std::int64_t clock, ScsiMedium* medium) {
  run_to(clock, medium);
  switch (reg) {
  case kBdid: return static_cast<std::uint8_t>(1 << id_);
  case kSctl: return control_;
  case kScmd: return command_;
  case kInts: return interrupts_;
  case kPsns: {
    const bool selecting = state_ == State::Select || state_ == State::TimedOut;
    const int lines = disk_.busy() ? static_cast<int>(disk_.phase()) | 0x08 | (disk_.request() ? 0x80 : 0) : 0;
    return static_cast<std::uint8_t>(lines | (selecting && connected_ ? 0x10 : 0) | (attention_ && connected_ ? 0x20 : 0) |
                                     (acknowledging_ ? 0x40 : 0));
  }
  case kSsts:
    return static_cast<std::uint8_t>((connected_ ? 0x80 : 0) | (state_ != State::Idle ? 0x20 : 0) |
                                     (in_progress_ ? 0x10 : 0) | (count_ == 0 ? 0x04 : 0) |
                                     (fifo_size_ == kFifo ? 0x02 : 0) | (fifo_size_ == 0 ? 0x01 : 0));
  case kSerr: return error_;
  case kPctl: return phase_control_;
  case kMbc: return static_cast<std::uint8_t>(count_ & 15);
  case kDreg: {
    const std::uint8_t value = pull();
    error_ &= static_cast<std::uint8_t>(~kTransferOut);
    step(clock, medium);
    return value;
  }
  case kTemp:
    if (disk_.busy() && disk_.request() && disk_.phase() == ScsiDisk::kStatus &&
        (phase_control_ & 7) == ScsiDisk::kStatus) {
      temporary_ = disk_.data();
    }
    return temporary_;
  case kTch: return static_cast<std::uint8_t>(count_ >> 16);
  case kTcm: return static_cast<std::uint8_t>(count_ >> 8);
  case kTcl: return static_cast<std::uint8_t>(count_);
  default: return 0xFF;
  }
}

void Mb89352::write(int reg, std::uint8_t value, std::int64_t clock, ScsiMedium* medium) {
  run_to(clock, medium);
  switch (reg) {
  case kBdid: id_ = value & 7; break;
  case kSctl:
    control_ = value;
    if ((value & kDisable) != 0) {
      state_ = State::Idle;
      ready_ = INT64_MAX;
      fifo_size_ = 0;
      in_progress_ = false;
    }
    break;
  case kScmd: command(value, clock, medium); break;
  case kInts:
    if (state_ == State::TimedOut && (interrupts_ & value & kTimeout) != 0) {
      if (count_ == 0) {
        connected_ = false;
        attention_ = false;
        state_ = State::Idle;
      } else {
        connected_ = false;
        state_ = State::Select;
        ready_ = clock + 1;
      }
    }
    interrupts_ &= static_cast<std::uint8_t>(~value);
    if ((value & kHardError) != 0) {
      error_ = 0;
    }
    break;
  case kPsns:
    diagnosis_ = value;
    if ((value & kTransferEnable) == 0) {
      error_ &= static_cast<std::uint8_t>(~kTransferOut);
    }
    step(clock, medium);
    break;
  case kPctl:
    phase_control_ = value;
    if ((value & kBusFreeInterrupt) != 0) {
      disconnect_if_free();
    }
    break;
  case kDreg:
    data_ = value;
    push(value);
    error_ &= static_cast<std::uint8_t>(~kTransferOut);
    step(clock, medium);
    break;
  case kTemp: temporary_ = value; break;
  case kTch: count_ = (count_ & 0x00FFFF) | static_cast<std::uint32_t>(value) << 16; break;
  case kTcm: count_ = (count_ & 0xFF00FF) | static_cast<std::uint32_t>(value) << 8; break;
  case kTcl: count_ = (count_ & 0xFFFF00) | value; break;
  default: break;
  }
}

void Mb89352::sync_state(emu::StateArchive& archive) {
  archive.section("mb89352", 1, [&] {
    archive.sync("id", id_);
    archive.sync("control", control_);
    archive.sync("command", command_);
    archive.sync("interrupts", interrupts_);
    archive.sync("diagnosis", diagnosis_);
    archive.sync("error", error_);
    archive.sync("phase_control", phase_control_);
    archive.sync("data", data_);
    archive.sync("temporary", temporary_);
    archive.sync("count", count_);
    archive.sync_array("fifo", std::span(fifo_));
    archive.sync("fifo_head", fifo_head_);
    archive.sync("fifo_size", fifo_size_);
    archive.sync("state", state_);
    archive.sync("ready", ready_);
    archive.sync("connected", connected_);
    archive.sync("in_progress", in_progress_);
    archive.sync("attention", attention_);
    archive.sync("acknowledging", acknowledging_);
    archive.sync("by_dma", by_dma_);
  });
  disk_.sync_state(archive);
}

} // namespace vitrine::devices
