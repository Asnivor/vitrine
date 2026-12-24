// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/dvk/console.h"

namespace vitrine::cores::dvk {

void Console::reset() {
  receiver_ = static_cast<std::uint16_t>(receiver_ & ~kEnable);
  sender_ = static_cast<std::uint16_t>(sender_ & ~kEnable);
  receiver_interrupt_ = false;
  sender_interrupt_ = false;
}

bool Console::catch_up(std::int64_t now, std::uint8_t& sent) {
  if (sent_at_ < 0 || now < sent_at_) {
    return false;
  }
  sent_at_ = -1;
  sent = sending_;
  sender_ |= kReady;
  sender_interrupt_ = (sender_ & kEnable) != 0;
  return true;
}

void Console::receive(std::uint8_t value) {
  if ((receiver_ & kReady) != 0) {
    receiver_ |= kOverrun;
  }
  received_ = value;
  receiver_ |= kReady;
  receiver_interrupt_ = (receiver_ & kEnable) != 0;
}

std::uint16_t Console::peek(int offset) const {
  switch (offset) {
  case 0:
    return receiver_;
  case 2:
    return received_;
  case 4:
    return sender_;
  default:
    return 0;
  }
}

std::uint16_t Console::read(int offset) {
  const std::uint16_t value = peek(offset);
  if (offset == 2) {
    receiver_ = static_cast<std::uint16_t>(receiver_ & ~(kReady | kOverrun));
    receiver_interrupt_ = false;
  }
  return value;
}

void Console::write(int offset, std::uint16_t value, std::int64_t now) {
  switch (offset) {
  case 0:
    enable(receiver_, receiver_interrupt_, value);
    break;
  case 4:
    enable(sender_, sender_interrupt_, value);
    break;
  case 6:
    sending_ = static_cast<std::uint8_t>(value & 0xFF);
    sender_ = static_cast<std::uint16_t>(sender_ & ~kReady);
    sender_interrupt_ = false;
    sent_at_ = now + character_time_;
    break;
  default:
    break;
  }
}

// Enabling the interrupt of an end that is ready gives it at once.
void Console::enable(std::uint16_t& status, bool& interrupt, std::uint16_t value) {
  const bool was_enabled = (status & kEnable) != 0;
  const bool enabled = (value & kEnable) != 0;
  status = static_cast<std::uint16_t>((status & ~kEnable) | (value & kEnable));
  if (!enabled) {
    interrupt = false;
  } else if (!was_enabled && (status & kReady) != 0) {
    interrupt = true;
  }
}

void Console::sync_state(emu::StateArchive& archive) {
  archive.section("console", 1, [&] {
    archive.sync("receiver", receiver_);
    archive.sync("sender", sender_);
    archive.sync("received", received_);
    archive.sync("sending", sending_);
    archive.sync("receiver_interrupt", receiver_interrupt_);
    archive.sync("sender_interrupt", sender_interrupt_);
    archive.sync("sent_at", sent_at_);
  });
}

} // namespace vitrine::cores::dvk
