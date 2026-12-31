// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Tyson Smith
// Derived from: MAME @ db241df3f0
//               src/devices/machine/wd33c9x.cpp (the registers, the status codes, the order of a combination
// command's phases)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/storage/scsi/controllers/wd33c93/wd33c93.h"

#include <algorithm>

#include "common/least.h"

namespace vitrine::devices {
namespace {

enum Register : std::uint8_t {
  kOwnId = 0x00, // the command's length for the combination commands
  kControl = 0x01,
  kTimeout = 0x02,
  kCommandBytes = 0x03, // to 0x0E
  kTargetLun = 0x0F,
  kCommandPhase = 0x10,
  kCountHigh = 0x12,
  kCountMiddle = 0x13,
  kCountLow = 0x14,
  kDestination = 0x15,
  kStatus = 0x17,
  kCommand = 0x18,
  kData = 0x19,
  kAuxiliary = 0x1F,
};

enum CommandCode : std::uint8_t {
  kReset = 0x00,
  kAbort = 0x01,
  kAssertAttention = 0x02,
  kNegateAcknowledge = 0x03,
  kDisconnect = 0x04,
  kSelectAttention = 0x06,
  kSelect = 0x07,
  kSelectAttentionTransfer = 0x08,
  kSelectTransfer = 0x09,
  kSetIntermediateDisconnect = 0x0F,
  kTransferPad = 0x19,
  kTransferInfo = 0x20,
};

// The SCSI status register's codes; the ones of the lower group have the target's phase in their low bits.
enum Status : std::uint8_t {
  kResetDone = 0x00,
  kResetAdvanced = 0x01,
  kSelected = 0x11,
  kCombinationDone = 0x16,
  kTransferDone = 0x18, // | phase
  kMessageHeld = 0x20,
  kSelectionAborted = 0x22,
  kTransferAborted = 0x28, // | phase
  kInvalidCommand = 0x40,
  kUnexpectedDisconnect = 0x41,
  kSelectionTimeout = 0x42,
  kUnexpectedPhase = 0x48, // | phase
  kDisconnected = 0x85,
  kServiceRequired = 0x88, // | phase
};

// The command phase register's values.
constexpr std::uint8_t kPhaseSelected = 0x10;
constexpr std::uint8_t kPhaseIdentified = 0x20;
constexpr std::uint8_t kPhaseCommand = 0x30; // and the bytes sent
constexpr std::uint8_t kPhaseCommandEnd = 0x3C;
constexpr std::uint8_t kPhaseCounted = 0x46; // the transfer count ran out
constexpr std::uint8_t kPhaseStatus = 0x47;
constexpr std::uint8_t kPhaseStatusIn = 0x50;
constexpr std::uint8_t kPhaseComplete = 0x60;

constexpr std::int64_t kSelectClocks = 100;    // arbitration and selection, some 7 us
constexpr std::int64_t kInterruptClocks = 20;  // from the end of a command to its interrupt
constexpr std::int64_t kTimeoutClocks = 80000; // for each count of the timeout register

} // namespace

void Wd33c93::reset(std::int64_t clock) {
  bus_.reset();
  registers_.fill(0);
  address_ = 0;
  advanced_ = false;
  command_ignored_ = false;
  state_ = State::Idle;
  ready_ = INT64_MAX;
  disconnect();
  interrupt_ = false;
  pending_count_ = 0;
  interrupt_at_ = INT64_MAX;
  raise(kResetDone, clock);
}

void Wd33c93::disconnect() {
  connected_ = false;
  phase_reported_ = false;
  message_held_ = false;
  byte_waiting_ = false;
}

std::uint8_t Wd33c93::auxiliary_status() const {
  std::uint8_t status = 0;
  if (byte_waiting_ && !by_dma_) {
    status |= kDataReady;
  }
  if (state_ != State::Idle) {
    status |= kBusy;
  }
  if (command_ignored_) {
    status |= kCommandIgnored;
  }
  if (interrupt_) {
    status |= kInterrupt;
  }
  return status;
}

std::uint8_t Wd33c93::read(std::int64_t clock) {
  run_to(clock);
  const std::uint8_t at = address_;
  if (at == kData) {
    if (byte_waiting_ && !by_dma_ && data_in()) {
      take_byte(clock);
      return data_;
    }
    return registers_[kData];
  }
  if (at == kAuxiliary) {
    return auxiliary_status();
  }
  if (at == kStatus) {
    interrupt_ = false;
    if (pending_count_ > 0) {
      interrupt_at_ = clock + kInterruptClocks;
    }
  }
  if (at != kCommand) {
    address_ = (at + 1) & 0x1F;
  }
  return registers_[at];
}

void Wd33c93::write(std::uint8_t value, std::int64_t clock) {
  run_to(clock);
  const std::uint8_t at = address_;
  switch (at) {
  case kCommand:
    command(value, clock);
    return;
  case kData:
    if (byte_waiting_ && !by_dma_ && !data_in()) {
      give_byte(value, clock);
    }
    return;
  case kAuxiliary:
    return;
  case kStatus:
    break; // read only
  default:
    registers_[at] = value;
    break;
  }
  address_ = (at + 1) & 0x1F;
}

std::uint32_t Wd33c93::count() const {
  if (single_byte_) {
    return 1;
  }
  return static_cast<std::uint32_t>(registers_[kCountHigh]) << 16 |
         static_cast<std::uint32_t>(registers_[kCountMiddle]) << 8 | registers_[kCountLow];
}

void Wd33c93::set_count(std::uint32_t count) {
  registers_[kCountHigh] = static_cast<std::uint8_t>(count >> 16);
  registers_[kCountMiddle] = static_cast<std::uint8_t>(count >> 8);
  registers_[kCountLow] = static_cast<std::uint8_t>(count);
}

int Wd33c93::command_length() const {
  switch (registers_[kCommandBytes] >> 5) {
  case 0:
    return 6;
  case 1:
  case 2:
    return 10;
  case 5:
    return 12;
  default:
    return advanced_ ? std::min(registers_[kOwnId] & 0x0F, 12) : 6; // the others' is the host's to say
  }
}

// ---- commands ----

void Wd33c93::command(std::uint8_t value, std::int64_t clock) {
  const std::uint8_t code = value & 0x7F;
  const bool immediate = code <= kDisconnect || code == kSetIntermediateDisconnect; // "level I"
  if (!immediate && (interrupt_ || interrupt_at_ != INT64_MAX || state_ != State::Idle)) {
    command_ignored_ = true;
    return;
  }
  command_ignored_ = false;
  registers_[kCommand] = value;
  switch (code) {
  case kReset: {
    const std::uint8_t own_id = registers_[kOwnId];
    if (connected_) {
      bus_.reset(); // the target is left without its initiator
    }
    std::fill(registers_.begin() + kControl, registers_.begin() + kStatus, std::uint8_t{0});
    advanced_ = (own_id & 0x08) != 0; // EAF
    state_ = State::Idle;
    ready_ = INT64_MAX;
    disconnect();
    interrupt_ = false;
    pending_count_ = 0;
    raise(advanced_ ? kResetAdvanced : kResetDone, clock);
    return;
  }
  case kAbort:
    if (state_ == State::Select || state_ == State::Timeout) {
      finish(kSelectionAborted, clock);
    } else if (state_ != State::Idle) {
      byte_waiting_ = false;
      finish(static_cast<std::uint8_t>(kTransferAborted | bus_phase()), clock);
    }
    return;
  case kAssertAttention:
    bus_.set_attention(true);
    return;
  case kNegateAcknowledge:
    if (message_held_) {
      message_held_ = false;
      phase_reported_ = false;
      bus_.release_acknowledge(clock);
      ready_ = clock + kInterruptClocks; // to look at what the target does next
    }
    return;
  case kDisconnect:
    if (connected_) {
      bus_.reset();
    }
    disconnect();
    state_ = State::Idle;
    ready_ = INT64_MAX;
    return;
  case kSetIntermediateDisconnect:
    registers_[kControl] |= 0x04;
    return;
  case kSelectAttention:
  case kSelect:
    if (connected_) {
      raise(kInvalidCommand, clock);
      return;
    }
    start_selection(clock);
    return;
  case kSelectAttentionTransfer:
  case kSelectTransfer:
    single_byte_ = false;
    pad_ = false;
    if (connected_) { // it goes on where the command phase register says it stopped
      state_ = State::Combination;
      ready_ = clock + kInterruptClocks;
      return;
    }
    registers_[kCommandPhase] = 0;
    start_selection(clock);
    return;
  case kTransferPad:
  case kTransferInfo:
    if (!connected_) {
      raise(kInvalidCommand, clock);
      return;
    }
    if (message_held_) {
      message_held_ = false;
      bus_.release_acknowledge(clock);
    }
    single_byte_ = (value & 0x80) != 0;
    pad_ = code != kTransferInfo;
    if (!single_byte_ && count() == 0) {
      set_count(1);
    }
    state_ = State::Transfer;
    phase_ = bus_.phase();
    ready_ = clock + 1;
    return;
  default:
    raise(kInvalidCommand, clock);
    return;
  }
}

void Wd33c93::start_selection(std::int64_t clock) {
  state_ = State::Select;
  ready_ = clock + kSelectClocks;
}

void Wd33c93::finish(std::uint8_t status, std::int64_t clock) {
  state_ = State::Idle;
  raise(status, clock);
  // The target may go on, or let go of the bus: that is another interrupt.
  ready_ = connected_ ? clock + kInterruptClocks : INT64_MAX;
}

void Wd33c93::raise(std::uint8_t status, std::int64_t clock) {
  if (pending_count_ < static_cast<int>(pending_.size())) {
    pending_[static_cast<std::size_t>(pending_count_++)] = status;
  }
  if (!interrupt_) {
    interrupt_at_ = clock + kInterruptClocks;
  }
}

// ---- time ----

std::int64_t Wd33c93::next_event() const { return least(ready_, interrupt_at_, bus_.next_event()); }

void Wd33c93::run_to(std::int64_t clock) {
  for (std::int64_t now = next_event(); now <= clock && now != INT64_MAX; now = next_event()) {
    if (interrupt_at_ == now) {
      interrupt_at_ = INT64_MAX;
      if (!interrupt_ && pending_count_ > 0) {
        registers_[kStatus] = pending_[0];
        std::shift_left(pending_.begin(), pending_.end(), 1);
        --pending_count_;
        interrupt_ = true;
      }
      continue;
    }
    if (bus_.next_event() == now) {
      bus_.run_to(now);
    }
    if (ready_ == now) {
      ready_ = INT64_MAX;
    }
    step(now);
    if (data_request()) {
      return; // the DMA gives or takes it at this moment, before anything later happens
    }
  }
}

void Wd33c93::step(std::int64_t clock) {
  switch (state_) {
  case State::Idle:
    if (!connected_ || message_held_) {
      return;
    }
    if (!bus_.busy()) {
      disconnect();
      raise(kDisconnected, clock);
    } else if (bus_.request() && !phase_reported_) {
      phase_reported_ = true;
      raise(static_cast<std::uint8_t>(kServiceRequired | bus_phase()), clock);
    }
    return;
  case State::Select: {
    const std::uint8_t code = registers_[kCommand] & 0x7F;
    const bool attention = code == kSelectAttention || code == kSelectAttentionTransfer;
    if (!bus_.select(registers_[kDestination] & 7, attention, clock)) {
      state_ = State::Timeout;
      ready_ = registers_[kTimeout] == 0 ? INT64_MAX : clock + registers_[kTimeout] * kTimeoutClocks;
      return;
    }
    connected_ = true;
    phase_reported_ = false;
    if (code == kSelectAttention || code == kSelect) {
      finish(kSelected, clock);
    } else {
      registers_[kCommandPhase] = kPhaseSelected;
      state_ = State::Combination;
    }
    return;
  }
  case State::Timeout:
    finish(kSelectionTimeout, clock);
    return;
  case State::Transfer:
    step_transfer(clock);
    return;
  case State::Combination:
    step_combination(clock);
    return;
  }
}

// ---- transfers ----

void Wd33c93::step_transfer(std::int64_t clock) {
  if (byte_waiting_) {
    return;
  }
  if (!bus_.busy()) {
    disconnect();
    finish(kUnexpectedDisconnect, clock);
    return;
  }
  if (!bus_.request()) {
    return;
  }
  const std::uint8_t asked = bus_.phase();
  if (count() == 0 || asked != phase_) {
    phase_reported_ = true;
    finish(static_cast<std::uint8_t>((count() == 0 ? kTransferDone : kUnexpectedPhase) | asked), clock);
    return;
  }
  offer_byte(clock);
}

// SELECT-AND-TRANSFER: the target's phases in turn, each step noted in the command phase register.
void Wd33c93::step_combination(std::int64_t clock) {
  if (byte_waiting_) {
    return;
  }
  std::uint8_t& progress = registers_[kCommandPhase];
  if (!bus_.busy()) {
    disconnect();
    finish(progress == kPhaseComplete ? kCombinationDone : kUnexpectedDisconnect, clock);
    return;
  }
  if (!bus_.request()) {
    return;
  }
  phase_ = bus_.phase();
  switch (phase_) {
  case ScsiDisk::kMessageOut:
    bus_.set_attention(false);
    // IDENTIFY: reselection allowed if the source ID register enables it, and the logical unit
    bus_.acknowledge(static_cast<std::uint8_t>(0x80 | (registers_[kTargetLun] & 7)));
    progress = kPhaseIdentified;
    bus_.release_acknowledge(clock);
    return;
  case ScsiDisk::kCommand: {
    if (progress < kPhaseCommand) {
      progress = kPhaseCommand;
    }
    const int sent = progress - kPhaseCommand;
    if (progress >= kPhaseCommandEnd || sent >= command_length()) {
      break;
    }
    bus_.acknowledge(registers_[static_cast<std::size_t>(kCommandBytes + sent)]);
    ++progress;
    bus_.release_acknowledge(clock);
    return;
  }
  case ScsiDisk::kDataOut:
  case ScsiDisk::kDataIn:
    if (count() == 0) {
      progress = kPhaseCounted;
      break;
    }
    offer_byte(clock);
    return;
  case ScsiDisk::kStatus:
    progress = kPhaseStatus;
    registers_[kTargetLun] = bus_.data();
    bus_.acknowledge(0);
    progress = kPhaseStatusIn;
    bus_.release_acknowledge(clock);
    return;
  case ScsiDisk::kMessageIn: {
    const std::uint8_t message = bus_.data();
    bus_.acknowledge(0);
    if (message != 0) { // not COMMAND COMPLETE: the host's to deal with
      registers_[kData] = message;
      message_held_ = true;
      finish(kMessageHeld, clock);
      return;
    }
    progress = kPhaseComplete;
    bus_.release_acknowledge(clock);
    if ((registers_[kControl] & 0x08) == 0) { // EDI: one interrupt, once the target has let go of the bus
      finish(kCombinationDone, clock);
    } else {
      ready_ = clock + 1;
    }
    return;
  }
  default:
    break;
  }
  phase_reported_ = true;
  finish(static_cast<std::uint8_t>(kUnexpectedPhase | phase_), clock);
}

// The target asks for a byte: the host or the DMA deals with it, or a padding command here.
void Wd33c93::offer_byte(std::int64_t clock) {
  const bool data_phase = phase_ <= ScsiDisk::kDataIn;
  by_dma_ = data_phase && (registers_[kControl] & 0xE0) != 0;
  if (data_in()) {
    data_ = bus_.data();
  }
  byte_waiting_ = true;
  request_clock_ = clock;
  if (pad_) {
    by_dma_ = false;
    if (data_in()) {
      take_byte(clock);
    } else {
      give_byte(0, clock);
    }
  }
}

void Wd33c93::take_byte(std::int64_t clock) {
  bus_.acknowledge(0);
  byte_done(clock);
}

void Wd33c93::give_byte(std::uint8_t value, std::int64_t clock) {
  if (phase_ == ScsiDisk::kMessageOut && count() == 1) {
    bus_.set_attention(false); // with the last byte of the message
  }
  bus_.acknowledge(value);
  byte_done(clock);
}

void Wd33c93::byte_done(std::int64_t clock) {
  byte_waiting_ = false;
  const std::uint32_t left = count() - 1;
  single_byte_ = false;
  set_count(left);
  if (phase_ == ScsiDisk::kMessageIn && left == 0) {
    message_held_ = true; // until NEGATE ACK
    finish(kMessageHeld, clock);
    return;
  }
  bus_.release_acknowledge(clock);
  if (!bus_.busy()) {
    ready_ = clock + 1;
  }
}

std::uint8_t Wd33c93::dma_read(std::int64_t clock) {
  const std::uint8_t value = data_;
  take_byte(clock);
  return value;
}

void Wd33c93::dma_write(std::uint8_t value, std::int64_t clock) { give_byte(value, clock); }

void Wd33c93::sync_state(emu::StateArchive& archive) {
  archive.section("wd33c93", 1, [&] {
    archive.sync_array("registers", std::span(registers_));
    archive.sync("address", address_);
    archive.sync("advanced", advanced_);
    archive.sync("command_ignored", command_ignored_);
    archive.sync("state", state_);
    archive.sync("ready", ready_);
    archive.sync("connected", connected_);
    archive.sync("phase_reported", phase_reported_);
    archive.sync("message_held", message_held_);
    archive.sync("single_byte", single_byte_);
    archive.sync("pad", pad_);
    archive.sync("phase", phase_);
    archive.sync("data", data_);
    archive.sync("byte_waiting", byte_waiting_);
    archive.sync("by_dma", by_dma_);
    archive.sync("request_clock", request_clock_);
    archive.sync("interrupt", interrupt_);
    archive.sync_array("pending", std::span(pending_));
    archive.sync("pending_count", pending_count_);
    archive.sync("interrupt_at", interrupt_at_);
    if (archive.is_reading()) { // a damaged state must not lead outside the registers or the queue
      address_ &= 0x1F;
      pending_count_ = std::clamp(pending_count_, 0, static_cast<int>(pending_.size()));
    }
  });
}

} // namespace vitrine::devices
