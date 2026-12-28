// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Olivier Galibert
// Derived from: MAME src/devices/machine/ncr53c90.cpp, BSD-3-Clause (see ncr53c96.h)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/storage/scsi/controllers/ncr53c96/ncr53c96.h"

#include <algorithm>
#include <span>

namespace vitrine::devices {
namespace {

enum Register : int {
  kCountLow = 0,
  kCountHigh = 1,
  kFifo = 2,
  kCommand = 3,
  kStatus = 4,       // written: the target's ID
  kInterrupt = 5,    // the selection's time limit
  kSequenceStep = 6, // the synchronous transfer's period
  kFifoFlags = 7,    // and its offset
  kConfig1 = 8,
  kClockConversion = 9,
  kConfig2 = 11,
  kConfig3 = 12,
};

// The status register, over the bus's phase.
constexpr std::uint8_t kCountZero = 0x10;
constexpr std::uint8_t kGrossError = 0x40;
constexpr std::uint8_t kInterruptPending = 0x80;

// The interrupt register.
constexpr std::uint8_t kFunctionComplete = 0x08;
constexpr std::uint8_t kBusService = 0x10;
constexpr std::uint8_t kDisconnected = 0x20;
constexpr std::uint8_t kIllegalCommand = 0x40;
constexpr std::uint8_t kBusWasReset = 0x80;

constexpr std::uint8_t kDmaBit = 0x80;
enum Opcode : std::uint8_t {
  kNop = 0x00,
  kFlushFifo = 0x01,
  kResetChip = 0x02,
  kResetBus = 0x03,
  kTransferInformation = 0x10,
  kCommandComplete = 0x11,
  kMessageAccepted = 0x12,
  kTransferPad = 0x18,
  kSetAttention = 0x1a,
  kResetAttention = 0x1b,
  kSelectNoAttention = 0x41,
  kSelectAttention = 0x42,
  kSelectAttentionStop = 0x43,
  kEnableSelection = 0x44,
  kDisableSelection = 0x45,
};

constexpr std::uint8_t kIdMask = 7;
constexpr std::uint8_t kNoResetInterrupt = 0x40; // config 1
constexpr std::uint8_t kSaveResidual = 0x04;     // config 3

constexpr int kMessageOut = 6;
constexpr int kCommandPhase = 2;
constexpr int kMessageIn = 7;
constexpr int kDataIn = 1;
constexpr int kInputBit = 1;

// Arbitration and selection until SEL is alone on the bus, in the chip's internal clocks.
constexpr std::uint64_t kArbitration = 19;
constexpr std::uint64_t kResetTime = 130;
constexpr std::uint64_t kTimeoutUnit = 8192;

} // namespace

void Ncr53c96::clear() {
  fifo_.fill(0);
  fifo_count_ = 0;
  count_start_ = count_ = 0;
  status_ = interrupt_status_ = sequence_step_ = 0;
  sync_period_ = 5;
  sync_offset_ = 0;
  clock_conversion_ = 2;
  config_ = {static_cast<std::uint8_t>(config_[0] & kIdMask), 0, 0};
  state_ = State::kIdle;
  by_dma_ = false;
  leave_bus();
}

void Ncr53c96::leave_bus() {
  initiator_ = {};
  connected_ = hold_acknowledge_ = false;
  commands_.fill(0);
  command_count_ = 0;
  dma_ = Dma::kNone;
}

void Ncr53c96::reset(std::uint64_t now) {
  clear();
  run(now);
}

// ---- the bus ----

void Ncr53c96::collect() {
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

void Ncr53c96::run(std::uint64_t now) {
  // Each turn is one change of the lines on each side; a FIFO's worth of bytes takes four a byte.
  constexpr int kMostTurns = 128;
  for (int turn = 0; turn < kMostTurns; ++turn) {
    for (ScsiBusTarget* disk : disks_) {
      if (disk != nullptr) {
        disk->update(initiator_, now);
      }
    }
    collect();
    if (!step(now)) {
      return;
    }
  }
}

bool Ncr53c96::send(std::uint8_t value) {
  if (!targets_.request || initiator_.acknowledge) {
    return false;
  }
  initiator_.data = value;
  initiator_.acknowledge = true;
  return true;
}

bool Ncr53c96::receive(std::uint8_t& value) {
  if (!targets_.request || initiator_.acknowledge) {
    return false;
  }
  value = targets_.data;
  initiator_.acknowledge = true;
  return true;
}

// ACK goes once the target has taken REQ away.
bool Ncr53c96::release_acknowledge() {
  if (!initiator_.acknowledge || targets_.request || hold_acknowledge_) {
    return false;
  }
  initiator_.acknowledge = false;
  initiator_.data = 0;
  return true;
}

// The command is over, for these reasons.
void Ncr53c96::finish(std::uint8_t reason) {
  state_ = State::kIdle;
  dma_ = Dma::kNone;
  interrupt_status_ |= reason;
}

bool Ncr53c96::step(std::uint64_t now) {
  if (connected_ && !targets_.busy) {
    // the target has left the bus
    state_ = State::kIdle;
    leave_bus();
    interrupt_status_ |= kDisconnected;
    return true;
  }
  if (release_acknowledge()) {
    return true;
  }
  if (initiator_.acknowledge && !hold_acknowledge_) {
    return false;
  }
  std::uint8_t value = 0;
  switch (state_) {
  case State::kBusReset:
    if (now < due_) {
      return false;
    }
    state_ = State::kIdle;
    leave_bus();
    if ((config_[0] & kNoResetInterrupt) == 0) {
      interrupt_status_ |= kBusWasReset;
    }
    return true;
  case State::kArbitrate:
  case State::kSelect:
  case State::kSelectMessage:
  case State::kSelectCommand:
    return step_select(now);
  case State::kTransfer:
    return step_transfer();
  case State::kPad:
    if (!targets_.request) {
      return false;
    }
    if (count_is_zero()) {
      finish(kFunctionComplete);
      return true;
    }
    if (targets_.phase() != phase_) {
      command_count_ = 0;
      finish(kBusService);
      return true;
    }
    count_down();
    return (phase_ & kInputBit) != 0 ? receive(value) : send(0);
  case State::kStatus:
    if (!receive(value)) {
      return false;
    }
    push(value);
    state_ = State::kStatusMessage;
    return true;
  case State::kStatusMessage:
    if (!targets_.request) {
      return false;
    }
    if (targets_.phase() != kMessageIn) {
      command_count_ = 0;
      finish(kBusService);
      return true;
    }
    receive(value);
    push(value);
    hold_acknowledge_ = true;
    finish(kFunctionComplete);
    return true;
  case State::kMessageAccepted:
    if (!targets_.request) {
      return false;
    }
    finish(kBusService);
    return true;
  default:
    return false;
  }
}

bool Ncr53c96::step_select(std::uint64_t now) {
  const std::uint8_t opcode = commands_[0] & static_cast<std::uint8_t>(~kDmaBit);
  switch (state_) {
  case State::kArbitrate:
    if (now < due_) {
      return false;
    }
    initiator_.busy = false;
    initiator_.select = true;
    initiator_.attention = opcode != kSelectNoAttention;
    initiator_.data = static_cast<std::uint8_t>((1 << (config_[0] & kIdMask)) | (1 << target_));
    state_ = State::kSelect;
    due_ = now + chip_clocks(kTimeoutUnit * conversion() * timeout_);
    return true;
  case State::kSelect:
    if (targets_.busy) {
      initiator_.select = false;
      initiator_.data = 0;
      connected_ = true;
      state_ = opcode == kSelectNoAttention ? State::kSelectCommand : State::kSelectMessage;
      return true;
    }
    if (now < due_) {
      return false;
    }
    state_ = State::kIdle;
    leave_bus();
    interrupt_status_ |= kDisconnected;
    return true;
  default:
    break;
  }
  // Nothing to send yet: the Macintosh's program selects first and writes the command after it.
  if (fifo_count_ == 0 && sequence_step_ == 0) {
    sequence_step_ = 1;
  }
  if (!targets_.request) {
    return false;
  }
  if (state_ == State::kSelectMessage) {
    if (targets_.phase() != kMessageOut) {
      finish(kFunctionComplete);
      return true;
    }
    if (fifo_count_ == 0) {
      return false;
    }
    initiator_.attention = opcode == kSelectAttentionStop;
    send(pop());
    if (opcode == kSelectAttentionStop) {
      sequence_step_ = 1;
      finish(kFunctionComplete | kBusService);
    } else {
      state_ = State::kSelectCommand;
    }
    return true;
  }
  if (targets_.phase() != kCommandPhase) {
    constexpr std::uint8_t kPartSent = 2;
    constexpr std::uint8_t kAllSent = 4;
    const bool all = fifo_count_ == 0 && (!by_dma_ || (status_ & kCountZero) != 0);
    sequence_step_ = all ? kAllSent : kPartSent;
    finish(kFunctionComplete | kBusService);
    return true;
  }
  if (fifo_count_ == 0) {
    return false;
  }
  constexpr std::uint8_t kSending = 3;
  sequence_step_ = std::max(sequence_step_, kSending);
  return send(pop());
}

bool Ncr53c96::step_transfer() {
  const bool in = (phase_ & kInputBit) != 0;
  const bool counted = (status_ & kCountZero) != 0;
  if (hold_acknowledge_) {
    // a message's last byte has come: the DMA may still have to take it
    if (by_dma_ && fifo_count_ != 0) {
      return false;
    }
    finish(kFunctionComplete);
    return true;
  }
  if (!targets_.request) {
    return false;
  }
  if (moved_byte_) {
    const bool done = by_dma_ ? counted && (in || fifo_count_ == 0) : in || fifo_count_ == 0;
    const bool changed = targets_.phase() != phase_;
    if (done || changed) {
      if (by_dma_ && data_request() && (in || !changed)) {
        return false; // until the FIFO has been emptied
      }
      if (changed && !done) {
        command_count_ = 0;
      }
      finish(kBusService);
      return true;
    }
  }
  if (!in) {
    if (fifo_count_ == 0) {
      return false;
    }
    if (phase_ == kMessageOut && fifo_count_ == 1 && (!by_dma_ || count_ == 0)) {
      initiator_.attention = false;
    }
    send(pop());
    moved_byte_ = true;
    return true;
  }
  if (fifo_count_ == kFifoSize) {
    return false;
  }
  std::uint8_t value = 0;
  hold_acknowledge_ = phase_ == kMessageIn && (!by_dma_ || count_ == 1);
  receive(value);
  push(value);
  if (by_dma_) {
    count_down();
  }
  moved_byte_ = true;
  return true;
}

// ---- the FIFO and the counter ----

void Ncr53c96::push(std::uint8_t value) {
  if (fifo_count_ < kFifoSize) {
    fifo_[fifo_count_++] = value;
  }
}

std::uint8_t Ncr53c96::pop() {
  if (fifo_count_ == 0) {
    return 0;
  }
  const std::uint8_t value = fifo_[0];
  std::copy(fifo_.begin() + 1, fifo_.end(), fifo_.begin());
  --fifo_count_;
  return value;
}

bool Ncr53c96::count_is_zero() const { return (status_ & kCountZero) != 0; }

// From 0 it goes round once: a count of 0 means 65,536.
void Ncr53c96::count_down() {
  if (count_is_zero()) {
    return;
  }
  --count_;
  if (count_ == 0) {
    status_ |= kCountZero;
  }
}

bool Ncr53c96::data_request() const {
  switch (dma_) {
  case Dma::kIn: {
    // by words: an odd byte at the end is offered alone, unless it is to be left for the processor
    const bool more_to_come = !count_is_zero() && targets_.phase() == phase_;
    return fifo_count_ > ((config_[2] & kSaveResidual) != 0 || more_to_come ? 1 : 0);
  }
  case Dma::kOut:
    return !count_is_zero() && fifo_count_ < kFifoSize - 1;
  default:
    return false;
  }
}

std::uint8_t Ncr53c96::dma_read(std::uint64_t now) {
  run(now);
  const std::uint8_t value = fifo_count_ != 0 ? pop() : std::uint8_t{0xff};
  run(now);
  return value;
}

std::uint16_t Ncr53c96::dma_read_word(std::uint64_t now) {
  run(now);
  const std::uint8_t high = fifo_count_ != 0 ? pop() : std::uint8_t{0xff};
  const std::uint8_t low = fifo_count_ != 0 ? pop() : std::uint8_t{0xff};
  run(now);
  return static_cast<std::uint16_t>((high << 8) | low);
}

void Ncr53c96::dma_write(std::uint8_t value, std::uint64_t now) {
  run(now);
  if (!count_is_zero()) {
    push(value);
    count_down();
  }
  run(now);
}

void Ncr53c96::dma_write_word(std::uint16_t value, std::uint64_t now) {
  dma_write(static_cast<std::uint8_t>(value >> 8), now);
  dma_write(static_cast<std::uint8_t>(value), now);
}

// ---- the registers ----

std::uint8_t Ncr53c96::peek(int reg) const {
  switch (reg & 15) {
  case kCountLow:
    return static_cast<std::uint8_t>(count_);
  case kCountHigh:
    return static_cast<std::uint8_t>(count_ >> 8);
  case kFifo:
    return fifo_count_ != 0 ? fifo_[0] : std::uint8_t{0};
  case kCommand:
    return commands_[0];
  case kStatus:
    return static_cast<std::uint8_t>((interrupt() ? kInterruptPending : 0) | status_ | targets_.phase());
  case kInterrupt:
    return interrupt_status_;
  case kSequenceStep:
    return sequence_step_;
  case kFifoFlags:
    return static_cast<std::uint8_t>((sequence_step_ << 5) | fifo_count_);
  case kConfig1:
    return config_[0];
  case kConfig2:
    return config_[1];
  case kConfig3:
    return config_[2];
  default:
    return 0;
  }
}

std::uint8_t Ncr53c96::read(int reg, std::uint64_t now) {
  run(now);
  const std::uint8_t value = peek(reg);
  switch (reg & 15) {
  case kFifo:
    pop();
    run(now);
    break;
  case kInterrupt:
    if (interrupt_status_ != 0) {
      status_ &= kCountZero;
      interrupt_status_ = 0;
      sequence_step_ = 0;
      next_command(now);
      run(now);
    }
    break;
  default:
    break;
  }
  return value;
}

void Ncr53c96::write(int reg, std::uint8_t value, std::uint64_t now) {
  run(now);
  switch (reg & 15) {
  case kCountLow:
    count_start_ = static_cast<std::uint16_t>((count_start_ & 0xff00) | value);
    break;
  case kCountHigh:
    count_start_ = static_cast<std::uint16_t>((count_start_ & 0x00ff) | (value << 8));
    break;
  case kFifo:
    push(value);
    break;
  case kCommand:
    write_command(value, now);
    break;
  case kStatus:
    target_ = value & kIdMask;
    break;
  case kInterrupt:
    timeout_ = value;
    break;
  case kSequenceStep:
    sync_period_ = value & 0x1f;
    break;
  case kFifoFlags:
    sync_offset_ = value & 0x0f;
    break;
  case kConfig1:
    config_[0] = value;
    break;
  case kClockConversion:
    clock_conversion_ = value & 7;
    break;
  case kConfig2:
    config_[1] = value;
    break;
  case kConfig3:
    config_[2] = value;
    break;
  default:
    break;
  }
  run(now);
}

// The command register is two deep; the resets go past what waits in it.
void Ncr53c96::write_command(std::uint8_t value, std::uint64_t now) {
  const std::uint8_t opcode = value & static_cast<std::uint8_t>(~kDmaBit);
  if (opcode == kResetChip || opcode == kResetBus) {
    command_count_ = 0;
  } else if (command_count_ == commands_.size()) {
    status_ |= kGrossError;
    return;
  }
  commands_[command_count_++] = value;
  if (command_count_ == 1) {
    start_command(now);
  }
}

void Ncr53c96::next_command(std::uint64_t now) {
  if (command_count_ == 0) {
    return;
  }
  --command_count_;
  if (command_count_ != 0) {
    commands_[0] = commands_[1];
    start_command(now);
  }
}

void Ncr53c96::start_command(std::uint64_t now) {
  const std::uint8_t opcode = commands_[0] & static_cast<std::uint8_t>(~kDmaBit);
  const bool general = opcode <= kResetBus;
  const bool for_connected = opcode >= kTransferInformation && opcode <= kResetAttention;
  if (!general && for_connected != connected_) {
    interrupt_status_ |= kIllegalCommand;
    return;
  }
  by_dma_ = (commands_[0] & kDmaBit) != 0;
  count_ = by_dma_ ? count_start_ : std::uint16_t{0};
  if (by_dma_) {
    status_ &= static_cast<std::uint8_t>(~kCountZero);
  }
  if (for_connected && opcode != kSetAttention) {
    hold_acknowledge_ = false; // (only "message accepted" follows a held one)
  }
  switch (opcode) {
  case kNop:
    next_command(now);
    break;
  case kFlushFifo:
    fifo_count_ = 0;
    next_command(now);
    break;
  case kResetChip:
    clear();
    break;
  case kResetBus:
    leave_bus();
    initiator_.reset = true;
    state_ = State::kBusReset;
    due_ = now + chip_clocks(kResetTime * conversion());
    break;
  case kTransferInformation:
  case kTransferPad:
    state_ = opcode == kTransferPad ? State::kPad : State::kTransfer;
    phase_ = static_cast<std::uint8_t>(targets_.phase());
    moved_byte_ = false;
    dma_ = !by_dma_ || opcode == kTransferPad ? Dma::kNone : (phase_ & kInputBit) != 0 ? Dma::kIn : Dma::kOut;
    break;
  case kCommandComplete:
    state_ = State::kStatus;
    break;
  case kMessageAccepted:
    state_ = State::kMessageAccepted;
    break;
  case kSetAttention:
    initiator_.attention = true;
    next_command(now);
    break;
  case kResetAttention:
    initiator_.attention = false;
    next_command(now);
    break;
  case kSelectNoAttention:
  case kSelectAttention:
  case kSelectAttentionStop:
    sequence_step_ = 0;
    dma_ = by_dma_ ? Dma::kOut : Dma::kNone;
    initiator_.busy = true;
    initiator_.data = static_cast<std::uint8_t>(1 << (config_[0] & kIdMask));
    state_ = State::kArbitrate;
    due_ = now + chip_clocks(kArbitration * conversion());
    break;
  case kEnableSelection: // nothing on this bus ever selects the computer
    next_command(now);
    break;
  case kDisableSelection:
    finish(kFunctionComplete);
    break;
  default:
    interrupt_status_ |= kIllegalCommand;
    break;
  }
}

void Ncr53c96::sync_state(emu::StateArchive& archive) {
  archive.section("Ncr53c96", 1, [&] {
    archive.sync("Reset", initiator_.reset);
    archive.sync("Busy", initiator_.busy);
    archive.sync("Select", initiator_.select);
    archive.sync("Attention", initiator_.attention);
    archive.sync("Acknowledge", initiator_.acknowledge);
    archive.sync("Data", initiator_.data);
    archive.sync_array("Fifo", std::span(fifo_));
    archive.sync("FifoCount", fifo_count_);
    archive.sync("CountStart", count_start_);
    archive.sync("Count", count_);
    archive.sync_array("Commands", std::span(commands_));
    archive.sync("CommandCount", command_count_);
    archive.sync("Status", status_);
    archive.sync("InterruptStatus", interrupt_status_);
    archive.sync("SequenceStep", sequence_step_);
    archive.sync("Target", target_);
    archive.sync("Timeout", timeout_);
    archive.sync("SyncPeriod", sync_period_);
    archive.sync("SyncOffset", sync_offset_);
    archive.sync("ClockConversion", clock_conversion_);
    archive.sync_array("Config", std::span(config_));
    archive.sync("State", state_);
    archive.sync("Due", due_);
    archive.sync("Connected", connected_);
    archive.sync("ByDma", by_dma_);
    archive.sync("Dma", dma_);
    archive.sync("Phase", phase_);
    archive.sync("MovedByte", moved_byte_);
    archive.sync("HoldAcknowledge", hold_acknowledge_);
  });
  if (archive.is_reading()) {
    fifo_count_ = std::min<std::uint8_t>(fifo_count_, kFifoSize);
    command_count_ = std::min<std::uint8_t>(command_count_, 2);
    collect();
  }
}

} // namespace vitrine::devices
