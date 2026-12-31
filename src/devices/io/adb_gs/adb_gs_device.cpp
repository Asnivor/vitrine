// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont, Olivier Galibert
// Derived from: MAME @ db241df3f0 src/devices/bus/adb/adbhle.cpp, adbhlekeyboard.cpp, adbhlemouse.cpp; adbhlepippin.cpp
// @ 0e74339f6b Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/io/adb_gs/adb_gs_device.h"

#include <algorithm>

#include "common/least.h"

namespace vitrine::devices {

namespace {

// The bus's times in microseconds, with the tolerances of a device's receiver.
constexpr std::uint64_t kResetLow = 3000;
constexpr std::uint64_t kAttentionLow = 500;
constexpr std::uint64_t kSyncHighMin = 35, kSyncHighMax = 110;
constexpr std::uint64_t kBitLowMin = 20, kBitLowMax = 90;
constexpr std::uint64_t kZeroThreshold = 50; // a shorter low is a one
constexpr std::uint64_t kCellMin = 70, kCellMax = 140;
constexpr std::uint64_t kBitHighTimeout = 110;
constexpr std::uint64_t kTurnaroundMin = 100, kTurnaroundMax = 300;
constexpr std::uint64_t kCell = 100, kOneLow = 35, kZeroLow = 65, kStopLow = 70;
constexpr std::uint64_t kTalkTurnaround = 200;
constexpr std::uint64_t kServiceRequest = 300; // from the start of the command's last bit

bool bit_low_is_valid(std::uint64_t low) { return low >= kBitLowMin && low <= kBitLowMax; }

bool cell_is_valid(std::uint64_t low, std::uint64_t high) { return low + high >= kCellMin && low + high <= kCellMax; }

} // namespace

void AdbGsDevice::power_on(std::uint64_t time) {
  random_ = static_cast<std::uint8_t>(0xA5 ^ default_address_);
  reset_protocol();
  phase_ = Phase::Idle;
  line_high_ = true;
  edge_ = time;
}

void AdbGsDevice::reset_protocol() {
  go_idle();
  talking_low_ = false;
  requests_enabled_ = true;
  request_ends_ = reset_at_ = kNever;
  collision_ = false;
  address_ = default_address_;
  handler_ = default_handler_;
  bus_reset();
}

void AdbGsDevice::go_idle() {
  timer_ = kNever;
  action_ = Action::None;
  phase_ = Phase::Idle;
}

std::uint64_t AdbGsDevice::next_event() const { return least(timer_, reset_at_, request_ends_); }

void AdbGsDevice::run_to(std::uint64_t time) {
  if (request_ends_ <= time) {
    request_ends_ = kNever;
  }
  if (reset_at_ <= time) {
    reset_protocol();
    phase_ = Phase::ResetHold;
  }
  if (timer_ > time) {
    return;
  }
  timer_ = kNever;
  if (phase_ == Phase::TalkWait) {
    if (!line_high_) {
      end_talk(false);
      return;
    }
    phase_ = Phase::Transmit;
    cell_ = 0;
    begin_cell(time);
  } else if (phase_ == Phase::Transmit) {
    if (talking_low_) {
      talking_low_ = false;
      if (cell_ == stop_cell()) {
        end_talk(true);
        return;
      }
      timer_ = time + kCell - (cell_is_one() ? kOneLow : kZeroLow);
    } else {
      ++cell_;
      begin_cell(time);
    }
  } else {
    go_idle(); // the host stopped in the middle
  }
}

bool AdbGsDevice::cell_is_one() const {
  if (cell_ == 0) {
    return true;
  }
  if (cell_ == stop_cell()) {
    return false;
  }
  const unsigned bit = cell_ - 1u;
  return ((sending_[bit / 8] >> (7 - bit % 8)) & 1) != 0;
}

void AdbGsDevice::begin_cell(std::uint64_t time) {
  talking_low_ = true;
  timer_ = time + (cell_ == stop_cell() ? kStopLow : (cell_is_one() ? kOneLow : kZeroLow));
}

void AdbGsDevice::end_talk(bool success) {
  const int reg = command_ & 3;
  collision_ = !success;
  talking_low_ = false;
  go_idle();
  if (reg != 3) {
    talk_done(reg, success);
  }
}

void AdbGsDevice::line_changed(bool high, std::uint64_t time) {
  if (high == line_high_) {
    return;
  }
  const std::uint64_t length = time - edge_;
  edge_ = time;
  line_high_ = high;
  if (!high) {
    reset_at_ = time + kResetLow;
    if (phase_ == Phase::Transmit) {
      if (!talking_low_) {
        end_talk(false); // another device pulled the line down first
      }
      return;
    }
    if (phase_ == Phase::TalkWait) {
      end_talk(false);
      return;
    }
    if (phase_ == Phase::Sync && (length < kSyncHighMin || length > kSyncHighMax)) {
      go_idle();
      return;
    }
    if ((phase_ == Phase::Command && bits_ != 0) || phase_ == Phase::ListenData) {
      if (!cell_is_valid(last_low_, length)) {
        go_idle();
        return;
      }
    }
    if (phase_ == Phase::ListenWait && (length < kTurnaroundMin || length > kTurnaroundMax)) {
      go_idle();
      return;
    }
    fell(time);
  } else {
    reset_at_ = kNever;
    rose(length, time);
  }
}

void AdbGsDevice::fell(std::uint64_t time) {
  switch (phase_) {
  case Phase::Sync:
    phase_ = Phase::Command;
    timer_ = kNever;
    command_ = 0;
    bits_ = 0;
    break;
  case Phase::Command:
    timer_ = kNever;
    if (bits_ == 7) {
      last_bit_ = time;
    } else if (bits_ == 8) {
      command_received(time);
    }
    break;
  case Phase::ListenWait:
    timer_ = kNever;
    phase_ = Phase::ListenStart;
    break;
  case Phase::ListenData:
    timer_ = kNever;
    if (bits_ == 16) {
      phase_ = Phase::ListenStop;
    }
    break;
  default:
    break;
  }
}

void AdbGsDevice::rose(std::uint64_t low, std::uint64_t time) {
  if (phase_ == Phase::ResetHold) {
    phase_ = Phase::Idle;
    return;
  }
  if (phase_ != Phase::Transmit && low >= kAttentionLow) {
    action_ = Action::None;
    phase_ = Phase::Sync;
    timer_ = time + kSyncHighMax;
    return;
  }
  const bool one = low < kZeroThreshold;
  switch (phase_) {
  case Phase::Command:
    if (!bit_low_is_valid(low)) {
      go_idle();
      return;
    }
    command_ = static_cast<std::uint8_t>((command_ << 1) | (one ? 1 : 0));
    ++bits_;
    last_low_ = low;
    timer_ = time + kBitHighTimeout;
    break;
  case Phase::CommandStop:
    command_finished(time);
    break;
  case Phase::ListenStart:
    if (!bit_low_is_valid(low) || !one) {
      go_idle();
      return;
    }
    phase_ = Phase::ListenData;
    bits_ = 0;
    last_low_ = low;
    timer_ = time + kBitHighTimeout;
    break;
  case Phase::ListenData: {
    if (!bit_low_is_valid(low)) {
      go_idle();
      return;
    }
    auto& byte = received_[bits_ / 8u];
    byte = static_cast<std::uint8_t>((byte << 1) | (one ? 1 : 0));
    ++bits_;
    last_low_ = low;
    timer_ = time + kBitHighTimeout;
    break;
  }
  case Phase::ListenStop: {
    const int reg = command_ & 3;
    go_idle();
    if (bit_low_is_valid(low) && !one) {
      if (reg == 3) {
        listen_address();
      } else {
        listen(reg, received_);
      }
    }
    break;
  }
  default:
    break;
  }
}

// The command is whole as its stop bit begins, which is when a device that wants service holds the line.
void AdbGsDevice::command_received(std::uint64_t time) {
  const int reg = command_ & 3;
  phase_ = Phase::CommandStop;
  action_ = Action::None;
  if ((command_ & 0x0F) == 0) {
    action_ = Action::Reset;
    return;
  }
  if ((command_ >> 4) != address_) {
    if (wants_service() && requests_enabled_) {
      request_ends_ = std::max(last_bit_ + kServiceRequest, time);
    }
    return;
  }
  if ((command_ & 0x0F) == 1) {
    action_ = Action::Flush;
    return;
  }
  const int operation = (command_ >> 2) & 3;
  if (operation == 2) {
    action_ = Action::Listen;
  } else if (operation == 3) {
    if (reg == 3) {
      // A random address, so that two devices at one address collide and can be told apart.
      const bool feedback = (random_ & 1) != 0;
      random_ = static_cast<std::uint8_t>((random_ >> 1) ^ (feedback ? 0xB8 : 0));
      sending_[0] = static_cast<std::uint8_t>(0x40 | (requests_enabled_ ? 0x20 : 0) | (random_ & 0x0F));
      sending_[1] = handler_;
      sending_bytes_ = 2;
      action_ = Action::Talk;
    } else if (const std::size_t bytes = talk_long(reg, sending_); bytes != 0) {
      sending_bytes_ = static_cast<std::uint8_t>(bytes);
      action_ = Action::Talk;
    } else if (Register data{}; talk(reg, data)) {
      sending_[0] = data[0];
      sending_[1] = data[1];
      sending_bytes_ = 2;
      action_ = Action::Talk;
    }
  }
}

void AdbGsDevice::command_finished(std::uint64_t time) {
  const Action action = action_;
  go_idle();
  switch (action) {
  case Action::Reset:
    reset_protocol();
    break;
  case Action::Flush:
    flush();
    break;
  case Action::Listen:
    phase_ = Phase::ListenWait;
    timer_ = time + kTurnaroundMax;
    break;
  case Action::Talk:
    phase_ = Phase::TalkWait;
    timer_ = time + kTalkTurnaround;
    break;
  case Action::None:
    break;
  }
}

// Register 3: the device's address and what kind it is.
void AdbGsDevice::listen_address() {
  const auto address = static_cast<std::uint8_t>(received_[0] & 0x0F);
  switch (received_[1]) {
  case 0x00:
    address_ = address;
    requests_enabled_ = (received_[0] & 0x20) != 0;
    break;
  case 0xFE:
    if (!collision_) {
      address_ = address;
    }
    break;
  default: // a self test, an activator, or a kind
    if (received_[1] != handler_ && accepts_handler(received_[1])) {
      handler_ = received_[1];
      handler_changed();
    }
    break;
  }
}

void AdbGsDevice::sync_state(emu::StateArchive& archive) {
  archive.section("ADB device", 2, [&] {
    archive.sync("Address", address_);
    archive.sync("Handler", handler_);
    archive.sync("Phase", phase_);
    archive.sync("Action", action_);
    archive.sync("LineHigh", line_high_);
    archive.sync("RequestsEnabled", requests_enabled_);
    archive.sync("Collision", collision_);
    archive.sync("TalkingLow", talking_low_);
    archive.sync("Command", command_);
    archive.sync("Bits", bits_);
    archive.sync("Cell", cell_);
    archive.sync("Random", random_);
    archive.sync_array("Received", std::span(received_));
    archive.sync_array("Sending", std::span(sending_));
    archive.sync("SendingBytes", sending_bytes_);
    archive.sync("Edge", edge_);
    archive.sync("LastLow", last_low_);
    archive.sync("LastBit", last_bit_);
    archive.sync("Timer", timer_);
    archive.sync("ResetAt", reset_at_);
    archive.sync("RequestEnds", request_ends_);
    sync_device(archive);
  });
  if (archive.is_reading() && (bits_ > 16 || sending_bytes_ > kLongest || cell_ > stop_cell())) {
    throw emu::StateError("ADB device state out of range");
  }
}

// ---- the keyboard ----

void AdbGsKeyboard::push(std::uint8_t code) {
  if (count_ < kQueue) {
    queue_[(start_ + count_) % kQueue] = code;
    ++count_;
  }
}

void AdbGsKeyboard::set_key(std::uint8_t code, bool down) {
  if (down_[code] == down) {
    return;
  }
  down_[code] = down;
  if (code == kResetKey) {
    push(down ? 0x7F : 0xFF);
    push(down ? 0x7F : 0xFF);
    return;
  }
  std::uint8_t modifier = 0;
  switch (code) {
  case 0x39: // Caps Lock
    modifier = 0x20;
    break;
  case 0x36: // Control
    modifier = 0x08;
    break;
  case 0x38: // Shift
    modifier = 0x04;
    break;
  case 0x3A: // Option
    modifier = 0x02;
    break;
  case 0x37: // Open Apple
    modifier = 0x01;
    break;
  default:
    break;
  }
  modifiers_ = static_cast<std::uint8_t>(down ? (modifiers_ & ~modifier) : (modifiers_ | modifier));
  push(static_cast<std::uint8_t>(code | (down ? 0 : 0x80)));
}

bool AdbGsKeyboard::talk(int reg, Register& data) {
  sending_count_ = 0;
  if (reg == 2) {
    data = {modifiers_, 0xFF};
    return true;
  }
  if (reg != 0 || count_ == 0) {
    return false;
  }
  const std::uint8_t first = queue_[start_];
  std::uint8_t second = count_ > 1 ? queue_[(start_ + 1) % kQueue] : 0xFF;
  sending_count_ = count_ > 1 ? 2 : 1;
  // The Reset key's code fills both bytes, so a key before it goes alone.
  if ((second & 0x7F) == 0x7F && (first & 0x7F) != 0x7F) {
    second = 0xFF;
    sending_count_ = 1;
  }
  data = {first, second};
  return true;
}

void AdbGsKeyboard::talk_done(int reg, bool success) {
  if (reg == 0 && success) {
    start_ = static_cast<std::uint8_t>((start_ + sending_count_) % kQueue);
    count_ = static_cast<std::uint8_t>(count_ - sending_count_);
  }
  sending_count_ = 0;
}

void AdbGsKeyboard::bus_reset() {
  start_ = count_ = sending_count_ = 0;
  // Keys held through a reset are reported again, as the keyboard scans its matrix afresh.
  for (std::size_t code = 0; code < down_.size(); ++code) {
    if (down_[code] && code != kResetKey) {
      push(static_cast<std::uint8_t>(code));
    }
  }
}

void AdbGsKeyboard::sync_device(emu::StateArchive& archive) {
  archive.sync_array("Down", std::span(down_));
  archive.sync_array("Queue", std::span(queue_));
  archive.sync("Start", start_);
  archive.sync("Count", count_);
  archive.sync("SendingCount", sending_count_);
  archive.sync("Modifiers", modifiers_);
  if (archive.is_reading() && (start_ >= kQueue || count_ > kQueue || sending_count_ > count_)) {
    throw emu::StateError("ADB keyboard state out of range");
  }
}

// ---- the mouse ----

bool AdbGsMouse::talk(int reg, Register& data) {
  if (reg != 0 || !wants_service()) {
    return false;
  }
  sending_dx_ = std::clamp(dx_, -63, 63);
  sending_dy_ = std::clamp(dy_, -63, 63);
  sending_button_ = button_;
  data[0] = static_cast<std::uint8_t>((button_ ? 0 : 0x80) | (sending_dy_ & 0x7F));
  data[1] = static_cast<std::uint8_t>(0x80 | (sending_dx_ & 0x7F));
  return true;
}

void AdbGsMouse::talk_done(int reg, bool success) {
  if (reg == 0 && success) {
    dx_ -= sending_dx_;
    dy_ -= sending_dy_;
    sent_button_ = sending_button_;
  }
}

void AdbGsMouse::flush() {
  dx_ = dy_ = sending_dx_ = sending_dy_ = 0;
  sent_button_ = sending_button_ = button_;
}

void AdbGsMouse::sync_device(emu::StateArchive& archive) {
  archive.sync("DX", dx_);
  archive.sync("DY", dy_);
  archive.sync("SendingDX", sending_dx_);
  archive.sync("SendingDY", sending_dy_);
  archive.sync("Button", button_);
  archive.sync("SentButton", sent_button_);
  archive.sync("SendingButton", sending_button_);
}

// ---- the Pippin's pad ----

bool AdbPippinPad::talk(int reg, Register& data) {
  if (reg != 0 || !wants_service()) {
    return false;
  }
  sending_dx_ = std::clamp(dx_, -64, 63);
  sending_dy_ = std::clamp(dy_, -64, 63);
  sending_buttons_ = buttons_;
  data[0] = static_cast<std::uint8_t>(((buttons_ & kLeftShoulder) != 0 ? 0 : 0x80) | (sending_dy_ & 0x7F));
  data[1] = static_cast<std::uint8_t>(((buttons_ & kRightShoulder) != 0 ? 0 : 0x80) | (sending_dx_ & 0x7F));
  return true;
}

std::size_t AdbPippinPad::talk_long(int reg, std::span<std::uint8_t> data) {
  Register first{};
  if (handler() != kAllButtons || !talk(reg, first)) {
    return 0;
  }
  data[0] = first[0];
  data[1] = first[1];
  data[2] = static_cast<std::uint8_t>(~buttons_ >> 8);
  data[3] = static_cast<std::uint8_t>(0xF8 | ((~buttons_ >> 4) & 7));
  return 4;
}

void AdbPippinPad::talk_done(int reg, bool success) {
  if (reg == 0 && success) {
    dx_ -= sending_dx_;
    dy_ -= sending_dy_;
    sent_buttons_ = sending_buttons_;
    report_ = false;
  }
}

void AdbPippinPad::flush() {
  dx_ = dy_ = sending_dx_ = sending_dy_ = 0;
  sent_buttons_ = sending_buttons_ = buttons_;
  report_ = false;
}

bool AdbPippinPad::accepts_handler(std::uint8_t handler) const { return handler == 1 || handler == kAllButtons; }

void AdbPippinPad::sync_device(emu::StateArchive& archive) {
  archive.sync("DX", dx_);
  archive.sync("DY", dy_);
  archive.sync("SendingDX", sending_dx_);
  archive.sync("SendingDY", sending_dy_);
  archive.sync("Buttons", buttons_);
  archive.sync("SentButtons", sent_buttons_);
  archive.sync("SendingButtons", sending_buttons_);
  archive.sync("Report", report_);
}

} // namespace vitrine::devices
