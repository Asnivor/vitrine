// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/alphatronic/tape_line.h"

#include <bit>

namespace vitrine::cores::alphatronic {
namespace {

// The 8251's mode instruction.
constexpr int kParityOn = 0x10;
constexpr int kEvenParity = 0x20;

int data_bits(const devices::I8251& serial) { return 5 + (serial.mode() >> 2 & 3); }
bool has_parity(const devices::I8251& serial) { return (serial.mode() & kParityOn) != 0; }
int stop_bits(const devices::I8251& serial) { return serial.mode() >> 6 == 3 ? 2 : 1; }

} // namespace

void TapeLine::reset() { *this = TapeLine(); }

int TapeLine::clocks_per_bit(const devices::I8251& serial) {
  switch (serial.mode() & 3) {
  case 1:
    return 1;
  case 3:
    return 64;
  default:
    return 16;
  }
}

void TapeLine::step(bool signal) {
  if (signal != signal_) {
    signal_ = signal;
    if (since_ < kCarrierSteps) { // the first change after a silence measures nothing
      line_ = since_ < kOneSteps;
    }
    since_ = 0;
  } else if (since_ < kCarrierSteps) {
    ++since_;
  }
  if (since_ >= kCarrierSteps) {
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
  const int bit = clocks_per_bit(serial);
  if (receive_place_ < 0) {
    if (!line_) {
      receive_place_ = 0;
      receive_left_ = bit / 2;
      receive_data_ = 0;
    }
    return;
  }
  --receive_left_;
  if (receive_left_ > 0) {
    return;
  }
  receive_left_ = bit;
  const int data = data_bits(serial);
  const int stop = 1 + data + (has_parity(serial) ? 1 : 0);
  if (receive_place_ == 0) {
    receive_place_ = line_ ? -1 : 1; // too short to be a start bit, or one
  } else if (receive_place_ < stop) {
    if (receive_place_ <= data) {
      receive_data_ |= static_cast<std::uint8_t>((line_ ? 1 : 0) << (receive_place_ - 1));
    }
    ++receive_place_;
  } else {
    serial.receive(receive_data_);
    receive_place_ = -1;
  }
}

void TapeLine::send_bit(devices::I8251& serial) {
  constexpr int kLongHalfWave = 8;
  if (send_clock_ == 0) {
    if (send_left_ == 0) {
      // The shared 8251 tells of a character when it has gone, so the tape is one behind it.
      const int sent = serial.take_sent();
      if (sent >= 0) {
        const int data = data_bits(serial);
        const unsigned value = static_cast<unsigned>(sent) & ((1u << data) - 1);
        unsigned bits = value << 1;
        int count = 1 + data;
        if (has_parity(serial)) {
          const bool odd_ones = std::popcount(value) % 2 != 0;
          const bool even = (serial.mode() & kEvenParity) != 0;
          bits |= (odd_ones == even ? 1u : 0u) << count;
          ++count;
        }
        for (int stop = stop_bits(serial); stop > 0; --stop) {
          bits |= 1u << count;
          ++count;
        }
        send_data_ = static_cast<std::uint16_t>(bits);
        send_left_ = count;
      }
    }
    send_one_ = true;
    if (send_left_ > 0) {
      send_one_ = (send_data_ & 1) != 0;
      send_data_ = static_cast<std::uint16_t>(send_data_ >> 1);
      --send_left_;
    }
  }
  if (send_clock_ % (send_one_ ? kLongHalfWave / 2 : kLongHalfWave) == 0) {
    output_ = !output_;
  }
  send_clock_ = (send_clock_ + 1) % clocks_per_bit(serial);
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
  });
}

} // namespace vitrine::cores::alphatronic
