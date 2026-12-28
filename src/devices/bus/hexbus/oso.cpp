// SPDX-License-Identifier: LGPL-2.1-or-later AND GPL-3.0-or-later
// copyright-holders:Michael Zapf
// Derived from: MAME @ db241df3f0
//               src/devices/bus/ti99/internal/998board.cpp (the chip's registers, and its states from TI's
//   schematics)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/bus/hexbus/oso.h"

namespace vitrine::devices {
namespace {

// A 74109: J sets it, K (active low) clears it, and both turn it over.
bool jk(bool state, bool j, bool k_low) {
  if (j) {
    return k_low || !state;
  }
  return k_low && state;
}

} // namespace

void HexbusOso::reset() {
  data_ = status_ = control_ = transmit_ = 0;
  was_available_ = false;
  loaded_ = started_ = send1_ = send2_ = upper_ = was_sending_ = false;
  count_ = 0;
  asked_ = was_asked_ = take1_ = take2_ = second_ = take_low_ = take_high_ = unread_ = false;
  drive();
}

std::uint8_t HexbusOso::peek(int reg) const {
  switch (reg & 3) {
  case 0:
    return data_;
  case 1:
    return status_;
  case 2:
    return control_;
  default:
    return transmit_;
  }
}

std::uint8_t HexbusOso::read(int reg) {
  const std::uint8_t value = peek(reg);
  if ((reg & 3) == 0) {
    unread_ = false;
  } else if ((reg & 3) == 1) {
    set_status(kEvents, false);
  }
  return value;
}

void HexbusOso::write(int reg, std::uint8_t value) {
  switch (reg & 3) {
  case 0:
    loaded_ = true;
    if (!send1_) {
      was_sending_ = true;
      set_status(kSending, true);
    }
    transmit_ = value;
    break;
  case 1:
    control_ = value;
    if ((control_ & kSend) == 0) {
      send1_ = send2_ = started_ = false;
    }
    if ((control_ & kReceive) == 0) {
      take1_ = take2_ = asked_ = false;
    }
    drive();
    break;
  default:
    break;
  }
}

void HexbusOso::clock_sender(bool handshake) {
  constexpr std::uint8_t kHold = 30; // cycles that a half stays out
  const bool held = (count_ & 0x1E) == kHold;
  const bool go = (started_ && !send2_ && !send1_) || (held && send1_ != send2_) || (handshake && send2_ && send1_);
  const bool j1 = go && send2_;
  const bool k1 = !(go && !send2_) && (go || !send2_ || !upper_);
  const bool k2 = !send1_ || go;
  if (send1_ == send2_) {
    count_ = 0;
  }
  if (send1_) {
    loaded_ = false;
  }
  const bool sending = loaded_ || send1_ || send2_;
  set_status(kSending, sending);
  if (was_sending_ && !sending) {
    set_status(kSent, true);
  }
  was_sending_ = sending;

  const bool was2 = send2_;
  send1_ = jk(send1_, j1, k1);
  send2_ = jk(send2_, go, k2);
  if (was2 && !send2_) {
    upper_ = true;
  }
  if (!send1_ && !send2_) {
    upper_ = false;
  }
}

void HexbusOso::clock_receiver(const Hexbus::Lines& lines) {
  // The lines are open to the halves of the data register while the flip-flops say so.
  if (take_high_) {
    data_ = static_cast<std::uint8_t>((data_ & 0x0F) | lines.data << 4);
  }
  if (take_low_) {
    data_ = static_cast<std::uint8_t>((data_ & 0xF0) | lines.data);
  }

  const bool ask = (status_ & kSending) == 0 && lines.available && lines.handshake;
  const bool next = (asked_ && !take2_) || (lines.handshake && take2_);
  const bool d1 = (next && take2_) || (take2_ && take1_ && !second_);
  const bool j2 = next && !take1_;
  const bool k2 = !take1_ || second_;
  if (!was_asked_ && ask) {
    asked_ = true;
  }
  was_asked_ = ask;

  const bool was1 = take1_;
  const bool was2 = take2_;
  take1_ = d1;
  take2_ = jk(take2_, j2, k2);
  if (take2_) {
    asked_ = false;
  }
  if (!was1 && take1_) {
    second_ = !second_;
  }
  const bool receiving = take1_ || take2_;
  set_status(kReceiving, receiving);
  if (!receiving) {
    second_ = false;
  }
  take_high_ = second_ && !take1_ && take2_;
  take_low_ = !second_ && !take1_ && take2_;
  if (was2 && !take2_) {
    set_status(kReceived, true);
    unread_ = true;
  }
}

Hexbus::Lines HexbusOso::own() const {
  Hexbus::Lines own;
  own.available = (control_ & kPullAvailable) != 0;
  own.handshake = send1_ != send2_ || unread_;
  if ((status_ & kSending) != 0) {
    own.data = static_cast<std::uint8_t>((upper_ ? transmit_ >> 4 : transmit_) & 0x0F);
  }
  return own;
}

void HexbusOso::tick() {
  const Hexbus::Lines lines = bus_.lines();
  set_status(kHandshake, lines.handshake);
  set_status(kAvailable, lines.available);
  if (lines.available && !was_available_) {
    set_status(kAvailableFell, true);
  }
  if (!lines.available && was_available_) {
    set_status(kAvailableRose, true);
  }
  was_available_ = lines.available;

  if ((control_ & kSend) != 0) {
    clock_sender(lines.handshake);
  }
  if ((control_ & kReceive) != 0) {
    clock_receiver(lines);
  } else {
    unread_ = false;
  }
  drive();

  // The clock's other half.
  started_ = loaded_;
  count_ = static_cast<std::uint8_t>(send1_ != send2_ ? count_ + 1 : 0);
  if ((control_ & kSend) == 0) {
    send1_ = send2_ = started_ = false;
    count_ = 0;
  }
  if ((control_ & kReceive) == 0) {
    take1_ = take2_ = asked_ = false;
  }
}

void HexbusOso::sync_state(emu::StateArchive& archive) {
  archive.section("oso", 1, [&] {
    archive.sync("data", data_);
    archive.sync("status", status_);
    archive.sync("control", control_);
    archive.sync("transmit", transmit_);
    archive.sync("was_available", was_available_);
    archive.sync("loaded", loaded_);
    archive.sync("started", started_);
    archive.sync("send1", send1_);
    archive.sync("send2", send2_);
    archive.sync("upper", upper_);
    archive.sync("was_sending", was_sending_);
    archive.sync("count", count_);
    archive.sync("asked", asked_);
    archive.sync("was_asked", was_asked_);
    archive.sync("take1", take1_);
    archive.sync("take2", take2_);
    archive.sync("second", second_);
    archive.sync("take_low", take_low_);
    archive.sync("take_high", take_high_);
    archive.sync("unread", unread_);
  });
  if (archive.is_reading()) {
    bus_.restore(device_, own());
  }
}

} // namespace vitrine::devices
