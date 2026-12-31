// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/scsi/bus_target/scsi_bus_target.h"

#include <algorithm>

#include "common/least.h"

namespace vitrine::devices {
namespace {

constexpr std::uint8_t kGood = 0x00;
constexpr std::uint8_t kCheckCondition = 0x02;

// Until the command's first byte says how long it is, or the message's only one has come.
constexpr std::uint32_t kUnknownLength = 512;

// By the command's group, its top three bits. Groups 6 and 7 are the makers' own, which are ten bytes here.
std::uint32_t command_length(std::uint8_t opcode) {
  constexpr int kGroupShift = 5;
  constexpr int kLongGroup = 5;
  const int group = opcode >> kGroupShift;
  return group == 0 ? 6 : (group == kLongGroup ? 12 : 10);
}

} // namespace

void ScsiBusTarget::set_attached(bool on) {
  attached_ = on;
  state_ = State::kFree;
  lines_ = {};
  head_ = 0;
}

std::uint32_t ScsiBusTarget::lba6() const {
  return ((command_[1] & 0x1fu) << 16) | (static_cast<std::uint32_t>(command_[2]) << 8) | command_[3];
}

std::uint32_t ScsiBusTarget::lba10() const {
  return (static_cast<std::uint32_t>(command_[2]) << 24) | (static_cast<std::uint32_t>(command_[3]) << 16) |
         (static_cast<std::uint32_t>(command_[4]) << 8) | command_[5];
}

// ---- the bus ----

void ScsiBusTarget::enter(State state, std::uint64_t now, std::uint64_t delay) {
  state_ = state;
  position_ = 0;
  ready_time_ = now + delay;
  lines_ = {};
  lines_.busy = state != State::kFree;
  lines_.message = state == State::kMessageOut || state == State::kMessageIn;
  lines_.command = lines_.message || state == State::kCommand || state == State::kStatus;
  lines_.input = state == State::kDataIn || state == State::kStatus || state == State::kMessageIn;
}

// The byte for the initiator, with REQ or before it.
void ScsiBusTarget::present() {
  switch (state_) {
  case State::kDataIn: {
    const std::uint32_t offset = position_ % block_bytes_;
    if (blocks_ && offset == 0) {
      read_block(lba_ + position_ / block_bytes_);
      ++accesses_;
    }
    lines_.data = buffer_[blocks_ ? offset : position_];
    break;
  }
  case State::kStatus:
    lines_.data = status_;
    break;
  default:
    lines_.data = 0; // (a message in is always "command complete")
    break;
  }
}

void ScsiBusTarget::update(const ScsiInitiatorLines& bus, std::uint64_t now) {
  if (!attached_) {
    return;
  }
  if (bus.reset) {
    enter(State::kFree, now);
    acknowledged_ = false;
    return;
  }
  if (state_ == State::kFree) {
    if (bus.select && !bus.busy && ((bus.data >> id_) & 1) != 0) {
      enter(State::kSelected, now);
      acknowledged_ = false;
    }
    return;
  }
  if (state_ == State::kSelected) {
    if (bus.select) {
      return;
    }
    enter(bus.attention ? State::kMessageOut : State::kCommand, now);
    length_ = kUnknownLength;
  }

  if (bus.acknowledge != acknowledged_) {
    acknowledged_ = bus.acknowledge;
    if (acknowledged_ && lines_.request) {
      lines_.request = false;
      if (lines_.input) {
        ++position_;
      } else {
        byte_given(bus.data);
      }
    }
  }
  if (!lines_.request && !acknowledged_ && now >= ready_time_) {
    // the phase under way is over once its last byte has been acknowledged and ACK has gone again
    if (position_ == length_) {
      switch (state_) {
      case State::kMessageOut:
        enter(State::kCommand, now);
        length_ = kUnknownLength;
        break;
      case State::kCommand:
        blocks_ = false;
        run_command(now);
        break;
      case State::kDataIn:
        finish(now);
        break;
      case State::kDataOut:
        data_received(now);
        break;
      case State::kStatus:
        enter(State::kMessageIn, now);
        length_ = 1;
        break;
      default:
        enter(State::kFree, now);
        break;
      }
      if (state_ == State::kFree || now < ready_time_) {
        return;
      }
    }
    present();
    lines_.request = true;
  }
}

void ScsiBusTarget::byte_given(std::uint8_t value) {
  switch (state_) {
  case State::kMessageOut:
    // an IDENTIFY or an ABORT: one byte, which nothing here depends on
    ++position_;
    length_ = position_;
    break;
  case State::kCommand:
    if (position_ == 0) {
      length_ = command_length(value);
    }
    if (position_ < command_.size()) {
      command_[position_] = value;
    }
    ++position_;
    break;
  case State::kDataOut: {
    const std::uint32_t offset = position_ % block_bytes_;
    buffer_[blocks_ ? offset : position_] = value;
    ++position_;
    if (blocks_ && offset == block_bytes_ - 1) {
      ++accesses_;
      write_block(lba_ + position_ / block_bytes_ - 1);
    }
    break;
  }
  default:
    break;
  }
}

void ScsiBusTarget::data_received(std::uint64_t now) {
  if (!blocks_) {
    take_parameters(std::span(buffer_).first(length_));
  }
  if (sense_key_ != 0) {
    fail(sense_key_, sense_code_, now);
  } else {
    finish(now);
  }
}

// ---- answers ----

void ScsiBusTarget::finish(std::uint64_t now) {
  if (blocks_) {
    head_ = lba_ + length_ / block_bytes_;
  }
  status_ = kGood;
  enter(State::kStatus, now);
  length_ = 1;
}

void ScsiBusTarget::fail(std::uint8_t key, std::uint8_t code, std::uint64_t now) {
  set_sense(key, code);
  status_ = kCheckCondition;
  enter(State::kStatus, now);
  length_ = 1;
}

void ScsiBusTarget::reply(std::span<const std::uint8_t> bytes, std::size_t limit, std::uint64_t now) {
  const std::size_t count = least(bytes.size(), limit, buffer_.size());
  blocks_ = false;
  if (count == 0) {
    finish(now);
    return;
  }
  std::copy_n(bytes.begin(), count, buffer_.begin());
  enter(State::kDataIn, now);
  length_ = static_cast<std::uint32_t>(count);
}

void ScsiBusTarget::request_sense(std::uint64_t now) {
  std::array<std::uint8_t, 18> data{};
  data[0] = 0x70;
  data[2] = sense_key_;
  data[7] = static_cast<std::uint8_t>(data.size() - 8);
  data[12] = sense_code_;
  set_sense(0, 0);
  reply(data, command_[4] == 0 ? 4u : command_[4], now);
}

void ScsiBusTarget::send_blocks(std::uint32_t lba, std::uint32_t blocks, std::uint64_t now, std::uint64_t delay) {
  blocks_ = true;
  lba_ = lba;
  length_ = blocks * block_bytes_;
  if (blocks == 0) {
    finish(now);
    return;
  }
  enter(State::kDataIn, now, delay);
}

void ScsiBusTarget::take_blocks(std::uint32_t lba, std::uint32_t blocks, std::uint64_t now, std::uint64_t delay) {
  blocks_ = true;
  lba_ = lba;
  length_ = blocks * block_bytes_;
  if (blocks == 0) {
    finish(now);
    return;
  }
  enter(State::kDataOut, now, delay);
}

void ScsiBusTarget::receive(std::uint32_t bytes, std::uint64_t now) {
  blocks_ = false;
  if (bytes == 0) {
    finish(now);
    return;
  }
  enter(State::kDataOut, now);
  length_ = std::min(bytes, static_cast<std::uint32_t>(buffer_.size()));
}

void ScsiBusTarget::sync_target(emu::StateArchive& archive) {
  archive.sync("State", state_);
  archive.sync("Busy", lines_.busy);
  archive.sync("Request", lines_.request);
  archive.sync("Message", lines_.message);
  archive.sync("Command", lines_.command);
  archive.sync("Input", lines_.input);
  archive.sync("Data", lines_.data);
  archive.sync("Acknowledged", acknowledged_);
  archive.sync("ReadyTime", ready_time_);
  archive.sync_array("CommandBlock", std::span(command_));
  archive.sync_array("Buffer", std::span(buffer_));
  archive.sync("BlockBytes", block_bytes_);
  archive.sync("Position", position_);
  archive.sync("Length", length_);
  archive.sync("Sectors", blocks_);
  archive.sync("Lba", lba_);
  archive.sync("Head", head_);
  archive.sync("Status", status_);
  archive.sync("SenseKey", sense_key_);
  archive.sync("SenseCode", sense_code_);
}

} // namespace vitrine::devices
