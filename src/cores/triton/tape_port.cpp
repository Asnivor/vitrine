// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/triton/tape_port.h"

namespace vitrine::cores::triton {
namespace {

constexpr int kBaud = 300;
constexpr int kHalfWaves = 4800;               // a second, of the high tone
constexpr int kBitWaves = kHalfWaves / kBaud;
constexpr int kSamples = 38'400;               // a second
constexpr int kBitSamples = kSamples / kBaud;
constexpr int kDataBits = 8;
constexpr int kStopBits = 2;
// Between the half waves of the two tones, 208 and 417 us.
constexpr int kLongHalfWave = 3200;            // a second

} // namespace

TapePort::TapePort(Cassette& cassette, int clock_hz) : cassette_(cassette), clock_hz_(clock_hz) {}

void TapePort::reset() {
  is_waiting_ = false;
  bits_left_ = 0;
  waves_left_ = 0;
  sent_bit_ = true;
  receiving_ = -1;
  available_ = false;
  framing_error_ = false;
  overrun_ = false;
}

std::int64_t TapePort::time_of(std::int64_t count, int rate) const { return count * clock_hz_ / rate; }

void TapePort::advance(std::int64_t now) {
  while (time_of(half_waves_ + 1, kHalfWaves) <= now) {
    ++half_waves_;
    half_wave();
  }
  if (!cassette_.playing()) {
    samples_ = now * kSamples / clock_hz_;
    line_ = true;
    receiving_ = -1;
    return;
  }
  while (time_of(samples_ + 1, kSamples) <= now) {
    ++samples_;
    sample(time_of(samples_, kSamples));
  }
}

void TapePort::transmit(std::uint8_t value) {
  waiting_ = value;
  is_waiting_ = true;
}

std::uint8_t TapePort::receive() {
  available_ = false;
  return received_;
}

std::uint8_t TapePort::status() const {
  constexpr int kAvailable = 0x01;
  constexpr int kFramingError = 0x04;
  constexpr int kOverrun = 0x08;
  constexpr int kBufferEmpty = 0x10;
  return static_cast<std::uint8_t>((available_ ? kAvailable : 0) | (framing_error_ ? kFramingError : 0) |
                                   (overrun_ ? kOverrun : 0) | (is_waiting_ ? 0 : kBufferEmpty));
}

void TapePort::next_sent_bit() {
  waves_left_ = kBitWaves;
  if (bits_left_ == 0) {
    if (!is_waiting_) {
      sent_bit_ = true;
      waves_left_ = 1; // a character may start at any time
      return;
    }
    is_waiting_ = false;
    constexpr int kStops = (1 << kStopBits) - 1;
    sending_ = (kStops << (kDataBits + 1)) | (waiting_ << 1);
    bits_left_ = 1 + kDataBits + kStopBits;
  }
  sent_bit_ = (sending_ & 1) != 0;
  sending_ >>= 1;
  --bits_left_;
}

void TapePort::half_wave() {
  if (waves_left_ == 0) {
    next_sent_bit();
    second_half_ = false;
  }
  --waves_left_;
  if (sent_bit_ || !second_half_) {
    output_ = !output_;
    cassette_.output(output_);
  }
  second_half_ = !second_half_;
}

void TapePort::sample(std::int64_t now) {
  const bool level = cassette_.ear();
  if (level != input_) {
    input_ = level;
    line_ = (now - last_edge_) * kLongHalfWave < clock_hz_;
    last_edge_ = now;
  }
  if (receiving_ < 0) {
    if (!line_) {
      receiving_ = 0;
      until_bit_ = kBitSamples / 2;
    }
    return;
  }
  if (--until_bit_ == 0) {
    until_bit_ = kBitSamples;
    receive_bit(line_);
  }
}

void TapePort::receive_bit(bool level) {
  const int bit = receiving_;
  ++receiving_;
  if (bit == 0) {
    if (level) {
      receiving_ = -1; // it was no start bit
    }
    return;
  }
  if (bit <= kDataBits) {
    shifter_ = static_cast<std::uint8_t>((shifter_ >> 1) | (level ? 0x80 : 0));
    return;
  }
  overrun_ = available_;
  framing_error_ = !level;
  received_ = shifter_;
  available_ = true;
  receiving_ = -1;
}

void TapePort::sync_state(emu::StateArchive& archive) {
  archive.section("tape_port", 1, [&] {
    archive.sync("half_waves", half_waves_);
    archive.sync("samples", samples_);
    archive.sync("waiting", waiting_);
    archive.sync("is_waiting", is_waiting_);
    archive.sync("sending", sending_);
    archive.sync("bits_left", bits_left_);
    archive.sync("waves_left", waves_left_);
    archive.sync("sent_bit", sent_bit_);
    archive.sync("second_half", second_half_);
    archive.sync("output", output_);
    archive.sync("input", input_);
    archive.sync("last_edge", last_edge_);
    archive.sync("line", line_);
    archive.sync("receiving", receiving_);
    archive.sync("until_bit", until_bit_);
    archive.sync("shifter", shifter_);
    archive.sync("received", received_);
    archive.sync("available", available_);
    archive.sync("framing_error", framing_error_);
    archive.sync("overrun", overrun_);
  });
}

} // namespace vitrine::cores::triton
