// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/altair/acia_port.h"

namespace vitrine::cores::altair {

void AciaPort::power_on() {
  chip_.power_on();
  sending_ = false;
  bits_left_ = 0;
}

void AciaPort::run_to(std::int64_t clock, devices::H19Terminal* terminal) {
  if (sending_ && clock >= send_end_) {
    sending_ = false;
    if (terminal != nullptr) {
      terminal->receive(sent_);
    }
  }
  if (!sending_ && chip_.transmit_ready()) {
    sent_ = chip_.transmit();
    sending_ = true;
    send_end_ = clock + static_cast<std::int64_t>(kCharacterBits) * bit_clocks_;
  }
  std::uint8_t value = 0;
  if (bits_left_ == 0 && terminal != nullptr && terminal->take_sent(value)) {
    constexpr int kStopBit = 0x200;
    arriving_ = static_cast<std::uint16_t>(kStopBit | value << 1); // and the start bit, a 0
    bits_left_ = kCharacterBits;
    next_bit_ = clock;
  }
  while (bits_left_ > 0 && clock >= next_bit_) {
    chip_.receive_bit((arriving_ & 1) != 0);
    arriving_ = static_cast<std::uint16_t>(arriving_ >> 1);
    --bits_left_;
    next_bit_ += bit_clocks_;
  }
}

void AciaPort::sync_state(emu::StateArchive& archive) {
  archive.section("acia_port", 1, [&] {
    chip_.sync_state(archive);
    archive.sync("sending", sending_);
    archive.sync("sent", sent_);
    archive.sync("send_end", send_end_);
    archive.sync("arriving", arriving_);
    archive.sync("bits_left", bits_left_);
    archive.sync("next_bit", next_bit_);
  });
}

} // namespace vitrine::cores::altair
