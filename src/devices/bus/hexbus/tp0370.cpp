// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Michael Zapf
// Derived from: MAME @ db241df3f0 src/devices/bus/hexbus/tp0370.cpp (the registers and what they do)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/bus/hexbus/tp0370.h"

namespace vitrine::devices {

void Tp0370::reset() {
  ignores_messages_ = ignores_ = true;
  answering_ = interrupt_ = expects_message_ = message_began_ = false;
  transmit_ = 0xF0;
  own_ = {};
  drive();
}

void Tp0370::drive() {
  bus_.drive(device_, own_);
  const Hexbus::Lines lines = bus_.lines();
  available_ = lines.available;
  handshake_ = lines.handshake;
}

// The data stay until the last device has let go of the handshake line.
void Tp0370::let_go_of_data() {
  if (!handshake_) {
    own_.data = 15;
    bus_.restore(device_, own_);
  }
}

std::uint8_t Tp0370::read(int reg) {
  if (reg == 0) {
    return static_cast<std::uint8_t>(data_ << 4);
  }
  unsigned status = 0;
  if (message_began_) {
    status = 0xC0;
  } else if (interrupt_) {
    status = 0x80;
  } else if (ignores_messages_ || ignores_) {
    status = 0x40;
  }
  status |= available_ ? 0x20U : 0U;
  status |= handshake_ ? 0x10U : 0U;
  message_began_ = false;
  return static_cast<std::uint8_t>(status);
}

void Tp0370::write(int reg, std::uint8_t value) {
  constexpr std::uint8_t kIgnoreMessages = 0x80;
  constexpr std::uint8_t kIgnore = 0x40;
  constexpr std::uint8_t kPullAvailable = 0x20;
  constexpr std::uint8_t kPullHandshake = 0x10;
  if (reg == 0) {
    transmit_ = value;
    return;
  }
  ignores_messages_ = (value & kIgnoreMessages) != 0;
  ignores_ = (value & kIgnore) != 0;
  if ((value & kPullHandshake) != 0 && interrupt_) {
    interrupt_ = false; // the latch keeps the line down
    return;
  }
  own_.available = (value & kPullAvailable) != 0;
  own_.handshake = (value & kPullHandshake) != 0;
  if (own_.handshake) {
    own_.data = transmit_ >> 4;
  }
  answering_ = answering_ || own_.handshake;
  drive();
  let_go_of_data();
}

void Tp0370::hexbus_changed(const Hexbus::Lines& lines) {
  const bool was_available = available_;
  const bool was_handshake = handshake_;
  available_ = lines.available;
  handshake_ = lines.handshake;
  let_go_of_data();
  if (ignores_messages_) {
    return;
  }
  if (available_ && !was_available) {
    ignores_ = false;
    expects_message_ = true;
  } else if (!available_ && was_available) {
    answering_ = false;
  }
  if (ignores_ || !handshake_ || was_handshake || answering_) {
    return;
  }
  data_ = lines.data;
  message_began_ = expects_message_ && !message_began_;
  expects_message_ = expects_message_ && !message_began_;
  interrupt_ = true;
  own_.handshake = true;
  bus_.drive(device_, own_);
}

void Tp0370::sync_state(emu::StateArchive& archive) {
  archive.section("tp0370", 1, [&] {
    archive.sync("own_data", own_.data);
    archive.sync("own_available", own_.available);
    archive.sync("own_handshake", own_.handshake);
    archive.sync("data", data_);
    archive.sync("transmit", transmit_);
    archive.sync("available", available_);
    archive.sync("handshake", handshake_);
    archive.sync("ignores_messages", ignores_messages_);
    archive.sync("ignores", ignores_);
    archive.sync("answering", answering_);
    archive.sync("interrupt", interrupt_);
    archive.sync("expects_message", expects_message_);
    archive.sync("message_began", message_began_);
  });
  if (archive.is_reading()) {
    bus_.restore(device_, own_);
  }
}

} // namespace vitrine::devices
