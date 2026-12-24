// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The tones and rates were worked out from the ROM's timer counts, and from a recording that came with the same
// program as bytes (docs/multi8.md section 7).

#include "cores/multi8/tape_line.h"

namespace vitrine::cores::multi8 {
namespace {

constexpr int kClocksPerBit = 16;
constexpr int kStopPlace = 9;

} // namespace

void TapeLine::reset() { *this = TapeLine(); }

void TapeLine::step(bool signal) {
  if (signal != signal_) {
    signal_ = signal;
    if (carrier()) { // the first change after a silence measures nothing
      line_ = since_ < kOneSteps;
    }
    since_ = 0;
  } else if (since_ < kCarrierSteps) {
    ++since_;
  }
  if (!carrier()) {
    line_ = true;
  }
}

void TapeLine::silence() {
  since_ = kCarrierSteps;
  line_ = true;
}

void TapeLine::receive_bit(devices::I8251& serial) {
  if ((serial.command() & devices::I8251::kReceiveEnable) == 0) {
    receive_place_ = -1;
    return;
  }
  if (receive_place_ < 0) {
    if (!line_) {
      receive_place_ = 0;
      receive_left_ = kClocksPerBit / 2;
      receive_data_ = 0;
    }
    return;
  }
  --receive_left_;
  if (receive_left_ > 0) {
    return;
  }
  receive_left_ = kClocksPerBit;
  if (receive_place_ == 0) {
    receive_place_ = line_ ? -1 : 1; // too short to be a start bit, or one
  } else if (receive_place_ < kStopPlace) {
    receive_data_ |= static_cast<std::uint8_t>((line_ ? 1 : 0) << (receive_place_ - 1));
    ++receive_place_;
  } else {
    serial.receive(receive_data_, !line_);
    receive_place_ = -1;
  }
}

void TapeLine::send_bit(devices::I8251& serial) {
  if (send_clock_ == 0) {
    if (send_left_ == 0) {
      // The shared 8251 tells of a character when it has gone, so the tape is one behind it.
      const int sent = serial.take_sent();
      if (sent >= 0) {
        constexpr std::uint16_t kStopBits = 0x600;
        constexpr int kCharacterBits = 11;
        send_data_ = static_cast<std::uint16_t>(kStopBits | sent << 1);
        send_left_ = kCharacterBits;
      }
    }
    send_one_ = true;
    if (send_left_ > 0) {
      send_one_ = (send_data_ & 1) != 0;
      send_data_ = static_cast<std::uint16_t>(send_data_ >> 1);
      --send_left_;
    }
  }
  const int half_wave = (send_one_ ? 2 : 4) * (fast_ ? 2 : 1);
  if (send_clock_ % half_wave == 0) {
    output_ = !output_;
  }
  send_clock_ = static_cast<std::uint8_t>((send_clock_ + 1) % kClocksPerBit);
}

void TapeLine::clock(devices::I8251& serial) {
  receive_bit(serial);
  send_bit(serial);
}

void TapeLine::sync_state(emu::StateArchive& archive) {
  archive.section("tape_line", 1, [&] {
    archive.sync("since", since_);
    archive.sync("signal", signal_);
    archive.sync("line", line_);
    archive.sync("receive_place", receive_place_);
    archive.sync("receive_left", receive_left_);
    archive.sync("receive_data", receive_data_);
    archive.sync("send_clock", send_clock_);
    archive.sync("send_data", send_data_);
    archive.sync("send_left", send_left_);
    archive.sync("send_one", send_one_);
    archive.sync("output", output_);
    archive.sync("fast", fast_);
  });
}

} // namespace vitrine::cores::multi8
