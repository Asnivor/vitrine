// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont
// Copyright (c) Olivier Galibert
// Derived from: MAME @ 0e74339f6b src/mame/apple/mesh.cpp (the registers, the
//               sequencer's steps and what ends each)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/storage/scsi/controllers/mesh/mesh.h"

#include <algorithm>
#include <span>

namespace vitrine::devices {
namespace {

enum Register : int {
  kCountLow,
  kCountHigh,
  kFifo,
  kSequence,
  kBusStatus0,
  kBusStatus1,
  kFifoCount,
  kException,
  kError,
  kInterruptMask,
  kInterrupt,
  kSourceId,
  kDestinationId,
  kSync,
  kVersion,
  kTimeout
};

enum Command : int {
  kArbitrate = 1,
  kSelectTarget,
  kSendCommand,
  kGetStatus,
  kDataOut,
  kDataIn,
  kMessageOut,
  kMessageIn,
  kBusFree,
  kParityOn,
  kParityOff,
  kReselectOn,
  kReselectOff,
  kResetChip,
  kFlushFifo
};
constexpr std::uint8_t kCommandMask = 0x0f;
constexpr std::uint8_t kAttention = 0x20;
constexpr std::uint8_t kAsTarget = 0x40;
constexpr std::uint8_t kByDma = 0x80;

enum InterruptFlag : std::uint8_t { kDoneFlag = 0x01, kExceptionFlag = 0x02, kErrorFlag = 0x04 };
enum ExceptionFlag : std::uint8_t { kSelectionTimeout = 0x01, kPhaseMismatch = 0x02 };
enum ErrorFlag : std::uint8_t { kSequenceError = 0x10, kBusReset = 0x20, kDisconnected = 0x40 };

// The lines in the two bus status registers.
enum Bus0 : std::uint8_t {
  kInput = 0x01,
  kControl = 0x02,
  kMessage = 0x04,
  kAttentionLine = 0x08,
  kAcknowledgeLine = 0x10,
  kRequest = 0x20
};
enum Bus1 : std::uint8_t { kSelectLine = 0x20, kBusyLine = 0x40, kResetLine = 0x80 };

constexpr std::uint8_t kIdMask = 7;
constexpr std::uint32_t kWholeCount = 0x10000;

constexpr std::uint64_t kBusSettle = 1'200;       // ns from a free bus to our ID on it
constexpr std::uint64_t kArbitrationTime = 2'400; // and until it is looked at
constexpr std::uint64_t kTimeoutUnit = 10'000'000;
constexpr std::uint8_t kUsualTimeout = 25; // 250 ms, where the program gives none

// The phase that each transfer is for, as ScsiTargetLines numbers them.
int phase_for(int command) {
  switch (command) {
  case kSendCommand:
    return 2;
  case kGetStatus:
    return 3;
  case kDataIn:
    return 1;
  case kMessageOut:
    return 6;
  case kMessageIn:
    return 7;
  default:
    return 0;
  }
}

} // namespace

void MeshScsi::reset(std::uint64_t now) {
  state_ = State::kIdle;
  initiator_ = {};
  connected_ = started_ = false;
  sequence_ = exception_ = error_ = interrupt_mask_ = 0;
  fifo_.fill(0);
  fifo_count_ = 0;
  done_ = true;
  run(now);
}

int MeshScsi::command() const { return sequence_ & kCommandMask; }
bool MeshScsi::transfers() const { return command() >= kSendCommand && command() <= kMessageIn; }
bool MeshScsi::sends() const { return command() == kSendCommand || command() == kDataOut || command() == kMessageOut; }
std::uint8_t MeshScsi::interrupt_flags() const {
  return static_cast<std::uint8_t>((done_ ? kDoneFlag : 0) | (exception_ != 0 ? kExceptionFlag : 0) |
                                   (error_ != 0 ? kErrorFlag : 0));
}

// ---- the FIFO and the counter ----

void MeshScsi::push(std::uint8_t value) {
  if (fifo_count_ < kFifoSize) {
    fifo_[fifo_count_++] = value;
  }
}

std::uint8_t MeshScsi::pop() {
  if (fifo_count_ == 0) {
    return 0;
  }
  const std::uint8_t value = fifo_[0];
  std::copy(fifo_.begin() + 1, fifo_.begin() + fifo_count_, fifo_.begin());
  --fifo_count_;
  return value;
}

void MeshScsi::count_down() {
  if (!transfers()) {
    return;
  }
  if (!started_) {
    started_ = true;
    if (count_ == 0) {
      count_ = kWholeCount;
    }
  }
  if (count_ != 0) {
    --count_;
  }
}

// ---- the registers ----

std::uint8_t MeshScsi::read(int reg, std::uint64_t now) {
  run(now);
  switch (reg) {
  case kCountLow:
    return static_cast<std::uint8_t>(count_);
  case kCountHigh:
    return static_cast<std::uint8_t>(count_ >> 8);
  case kFifo: {
    if ((sequence_ & kByDma) != 0) {
      return 0;
    }
    const std::uint8_t value = pop();
    run(now);
    return value;
  }
  case kSequence:
    return sequence_;
  case kBusStatus0:
    return static_cast<std::uint8_t>((lines_.request ? kRequest : 0) | (initiator_.acknowledge ? kAcknowledgeLine : 0) |
                                     (initiator_.attention ? kAttentionLine : 0) | (lines_.message ? kMessage : 0) |
                                     (lines_.command ? kControl : 0) | (lines_.input ? kInput : 0));
  case kBusStatus1:
    return static_cast<std::uint8_t>((initiator_.reset ? kResetLine : 0) |
                                     (initiator_.busy || lines_.busy ? kBusyLine : 0) |
                                     (initiator_.select ? kSelectLine : 0));
  case kFifoCount:
    return fifo_count_;
  case kException:
    return exception_;
  case kError:
    return error_;
  case kInterruptMask:
    return interrupt_mask_;
  case kInterrupt:
    return interrupt_flags();
  case kSourceId:
    return source_;
  case kDestinationId:
    return destination_;
  case kSync:
    return sync_;
  case kVersion:
    return version_;
  case kTimeout:
    return timeout_;
  default:
    return 0xff;
  }
}

void MeshScsi::write(int reg, std::uint8_t value, std::uint64_t now) {
  run(now);
  switch (reg) {
  case kCountLow:
    count_ = (count_ & 0xff00) | value;
    started_ = false;
    break;
  case kCountHigh:
    count_ = (count_ & 0xff) | static_cast<std::uint32_t>(value << 8);
    started_ = false;
    break;
  case kFifo:
    if ((sequence_ & kByDma) == 0) {
      push(value);
      if (sends()) {
        count_down();
      }
    }
    break;
  case kSequence:
    if (exception_ != 0 || error_ != 0) {
      error_ |= kSequenceError;
    } else {
      start(value, now);
    }
    break;
  case kBusStatus0:
    if (exception_ == 0) {
      initiator_.attention = (value & kAttentionLine) != 0;
      initiator_.acknowledge = (value & kAcknowledgeLine) != 0;
    }
    break;
  case kBusStatus1:
    if (exception_ == 0) {
      const bool reset = (value & kResetLine) != 0;
      if (reset && !initiator_.reset) {
        error_ |= kBusReset;
        connected_ = false;
      }
      initiator_.reset = reset;
      initiator_.busy = (value & kBusyLine) != 0;
      initiator_.select = (value & kSelectLine) != 0;
    }
    break;
  case kException:
    exception_ &= static_cast<std::uint8_t>(~value);
    break;
  case kError:
    error_ &= static_cast<std::uint8_t>(~value);
    break;
  case kInterruptMask:
    interrupt_mask_ = value & (kDoneFlag | kExceptionFlag | kErrorFlag);
    break;
  case kInterrupt:
    if ((value & kErrorFlag) != 0) {
      error_ = 0;
    }
    if ((value & kExceptionFlag) != 0) {
      exception_ = 0;
    }
    if ((value & kDoneFlag) != 0) {
      done_ = false;
    }
    break;
  case kSourceId:
    source_ = value & kIdMask;
    break;
  case kDestinationId:
    destination_ = value & kIdMask;
    break;
  case kSync:
    sync_ = value;
    break;
  case kTimeout:
    timeout_ = value;
    break;
  default:
    break;
  }
  run(now);
}

void MeshScsi::start(std::uint8_t sequence, std::uint64_t now) {
  sequence_ = sequence;
  started_ = done_ = false;
  switch (command()) {
  case kArbitrate:
    state_ = State::kWaitFree;
    break;
  case kSelectTarget:
    initiator_.data = static_cast<std::uint8_t>((1 << source_) | (1 << destination_));
    initiator_.select = true;
    initiator_.attention = (sequence & kAttention) != 0;
    initiator_.busy = false;
    state_ = State::kSelect;
    due_ = now + nanoseconds(kTimeoutUnit * (timeout_ != 0 ? timeout_ : kUsualTimeout));
    break;
  case kSendCommand:
  case kGetStatus:
  case kDataOut:
  case kDataIn:
  case kMessageOut:
  case kMessageIn:
    if ((sequence & kAsTarget) != 0) {
      error_ |= kSequenceError;
      finish();
      break;
    }
    initiator_.attention = (sequence & kAttention) != 0;
    // ACK stays up from the byte before until its REQ goes
    state_ = initiator_.acknowledge ? State::kAcknowledge : State::kTransfer;
    break;
  case kBusFree:
    connected_ = false;
    initiator_ = {.reset = initiator_.reset};
    state_ = State::kWaitBusFree;
    break;
  case kResetChip:
    reset(now);
    break;
  case kFlushFifo:
    fifo_count_ = 0;
    finish();
    break;
  case kParityOn:
  case kParityOff:
  case kReselectOn:
  case kReselectOff:
    finish();
    break;
  default:
    error_ |= kSequenceError;
    finish();
    break;
  }
}

void MeshScsi::finish() {
  state_ = State::kIdle;
  done_ = true;
}

// ---- the DMA side ----

bool MeshScsi::data_request() const {
  if ((sequence_ & kByDma) == 0 || !transfers()) {
    return false;
  }
  if (sends()) {
    return !done_ && fifo_count_ < kFifoSize && !counted_out();
  }
  return fifo_count_ != 0;
}

std::uint8_t MeshScsi::dma_read(std::uint64_t now) {
  const std::uint8_t value = pop();
  run(now);
  return value;
}

void MeshScsi::dma_write(std::uint8_t value, std::uint64_t now) {
  push(value);
  count_down();
  run(now);
}

// ---- the bus ----

void MeshScsi::collect() {
  lines_ = {};
  for (const ScsiBusTarget* target : targets_) {
    if (target == nullptr) {
      continue;
    }
    const ScsiTargetLines& one = target->lines();
    lines_.busy |= one.busy;
    lines_.request |= one.request;
    lines_.message |= one.message;
    lines_.command |= one.command;
    lines_.input |= one.input;
    lines_.data |= one.data;
  }
}

void MeshScsi::run(std::uint64_t now) {
  // Each turn is one change of the lines on each side; a FIFO's worth of bytes takes four a byte.
  constexpr int kMostTurns = 128;
  for (int turn = 0; turn < kMostTurns; ++turn) {
    for (ScsiBusTarget* target : targets_) {
      if (target != nullptr) {
        target->update(initiator_, now);
      }
    }
    collect();
    if (!step(now)) {
      return;
    }
  }
}

bool MeshScsi::step(std::uint64_t now) {
  if (connected_ && !lines_.busy) {
    // the target went before the program had said that it may
    connected_ = false;
    error_ |= kDisconnected;
    finish();
    return true;
  }
  switch (state_) {
  case State::kIdle:
    return false;
  case State::kWaitFree:
    if (lines_.busy || initiator_.select) {
      return false;
    }
    state_ = State::kAssert;
    due_ = now + nanoseconds(kBusSettle);
    return true;
  case State::kAssert:
    if (now < due_) {
      return false;
    }
    initiator_.data = static_cast<std::uint8_t>(1 << source_);
    initiator_.busy = true;
    state_ = State::kArbitrated;
    due_ = now + nanoseconds(kArbitrationTime);
    return true;
  case State::kArbitrated: // nobody else arbitrates here
    if (now < due_) {
      return false;
    }
    finish();
    return true;
  case State::kSelect:
    if (!lines_.busy && now < due_) {
      return false;
    }
    initiator_.select = false;
    initiator_.data = 0;
    connected_ = lines_.busy;
    if (!connected_) {
      initiator_.attention = false;
      exception_ |= kSelectionTimeout;
    }
    finish();
    return true;
  case State::kWaitBusFree:
    if (lines_.busy && !lines_.request) {
      return false;
    }
    if (lines_.busy) {
      // it has more to say
      connected_ = true;
      exception_ |= kPhaseMismatch;
    }
    finish();
    return true;
  default:
    return step_transfer();
  }
}

bool MeshScsi::step_transfer() {
  if (state_ == State::kAcknowledge) {
    if (lines_.request) {
      return false;
    }
    initiator_.acknowledge = false;
    initiator_.data = 0;
    state_ = State::kTransfer;
    return true;
  }
  // All is counted: what was sent has to leave the FIFO, and data that came has to be taken out of it.
  if (counted_out() && (fifo_count_ == 0 || !(sends() || command() == kDataIn))) {
    finish();
    return true;
  }
  if (!lines_.request || (counted_out() && !sends())) {
    return false;
  }
  if (lines_.phase() != phase_for(command())) {
    exception_ |= kPhaseMismatch;
    finish();
    return true;
  }
  if (sends()) {
    if (fifo_count_ == 0) {
      return false;
    }
    initiator_.data = pop();
  } else {
    if (fifo_count_ == kFifoSize) {
      return false;
    }
    push(lines_.data);
    count_down();
  }
  initiator_.acknowledge = true;
  // The last byte's ACK stays up when the command is over: the next command, or the program, lets it go.
  if (counted_out() && (fifo_count_ == 0 || !(sends() || command() == kDataIn))) {
    finish();
  } else {
    state_ = State::kAcknowledge;
  }
  return true;
}

void MeshScsi::sync_state(emu::StateArchive& archive) {
  archive.section("MESH", 1, [&] {
    archive.sync_array("Fifo", std::span(fifo_));
    archive.sync("FifoCount", fifo_count_);
    archive.sync("Count", count_);
    archive.sync("Started", started_);
    archive.sync("Sequence", sequence_);
    archive.sync("Exception", exception_);
    archive.sync("Error", error_);
    archive.sync("InterruptMask", interrupt_mask_);
    archive.sync("Done", done_);
    archive.sync("Source", source_);
    archive.sync("Destination", destination_);
    archive.sync("Sync", sync_);
    archive.sync("Timeout", timeout_);
    archive.sync("State", state_);
    archive.sync("Due", due_);
    archive.sync("Connected", connected_);
    archive.sync("BusReset", initiator_.reset);
    archive.sync("BusBusy", initiator_.busy);
    archive.sync("BusSelect", initiator_.select);
    archive.sync("BusAttention", initiator_.attention);
    archive.sync("BusAcknowledge", initiator_.acknowledge);
    archive.sync("BusData", initiator_.data);
  });
  if (archive.is_reading()) {
    if (fifo_count_ > kFifoSize || state_ > State::kAcknowledge || source_ > kIdMask || destination_ > kIdMask) {
      throw emu::StateError("MESH state out of range");
    }
    collect();
  }
}

} // namespace vitrine::devices
