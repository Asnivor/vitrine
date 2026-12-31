// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/tms9902/tms9902.h"

#include <algorithm>
#include <bit>
#include <type_traits>
#include <utility>

#include "common/least.h"

namespace vitrine::devices {
namespace {

// What a machine that never takes them may keep of the characters sent.
constexpr std::size_t kSentRoom = 4096;

} // namespace

void Tms9902::reset() {
  flags_ = kLoadFlags;
  timer_at_ = kNever;
  timer_elapsed_ = false;
  timer_error_ = false;
  buffer_empty_ = true;
  rts_ = false;
  output_ = true;
  sending_bits_ = 0;
  send_at_ = kNever;
  receiving_ = kIdle;
  receive_at_ = kNever;
  received_loaded_ = false;
  overrun_ = false;
  parity_error_ = false;
  framing_error_ = false;
  data_set_changed_ = false;
}

// Half a bit's time in clocks. The rate registers hold a divider of ten bits and one more for eight times as slow.
int Tms9902::half_bit(std::uint16_t rate) const {
  const int slow = (rate & 0x400) != 0 ? 8 : 1;
  return divider() * slow * std::max(rate & 0x3FF, 1);
}

std::int64_t Tms9902::next_event() const { return least(timer_at_, send_at_, receive_at_); }

void Tms9902::advance(std::int64_t now) {
  // A start bit is seen when the line is looked at: the machine does so whenever it changes.
  if (receiving_ == kIdle && !input_ && (flags_ & kLoadFlags) == 0 && receive_at_ == kNever) {
    receiving_ = 0;
    receive_at_ = now_ + half_bit(receive_rate_);
  }
  while (next_event() <= now) {
    now_ = next_event();
    if (timer_at_ == now_) {
      timer_error_ = timer_error_ || timer_elapsed_;
      timer_elapsed_ = true;
      start_timer();
    } else if (send_at_ == now_) {
      next_sent_bit();
    } else {
      next_received_bit();
    }
  }
  now_ = now;
}

void Tms9902::start_timer() {
  constexpr int kTimerDivider = 64;
  timer_at_ = interval_ == 0 ? kNever : now_ + std::int64_t{interval_} * kTimerDivider * divider();
}

// ---- the transmitter ----

void Tms9902::update_transmitter() {
  const bool idle = send_at_ == kNever;
  if ((flags_ & kRequest) != 0) {
    rts_ = true;
  } else if (idle && buffer_empty_) {
    rts_ = false;
  }
  if (!idle) {
    return;
  }
  if (buffer_empty_) {
    output_ = (flags_ & kBreak) == 0 || !rts_;
    return;
  }
  if (!rts_) {
    return;
  }
  const int bits = data_bits();
  const auto data = static_cast<std::uint32_t>(buffer_ & ((1 << bits) - 1));
  sending_ = data << 1; // after the start bit
  sending_bits_ = 1 + bits;
  if (parity()) {
    const bool odd = (control_ & 0x10) != 0;
    const bool ones = (std::popcount(data) & 1) != 0;
    sending_ |= (ones != odd ? 1u : 0u) << sending_bits_;
    ++sending_bits_;
  }
  if (sent_.size() < kSentRoom) {
    sent_.push_back(static_cast<std::uint8_t>(data));
  }
  buffer_empty_ = true;
  send_at_ = now_;
  next_sent_bit();
}

void Tms9902::next_sent_bit() {
  const int half = half_bit(transmit_rate_);
  if (sending_bits_ > 0) {
    output_ = (sending_ & 1) != 0;
    sending_ >>= 1;
    --sending_bits_;
    send_at_ += 2 * half;
    return;
  }
  if (sending_bits_ == 0) {
    // One and a half stop bits, two, or one.
    const int choice = control_ >> 6;
    const int halves = choice == 0 ? 3 : choice == 1 ? 4 : 2;
    output_ = true;
    sending_bits_ = -1;
    send_at_ += halves * half;
    return;
  }
  sending_bits_ = 0;
  send_at_ = kNever;
  update_transmitter();
}

// ---- the receiver ----

void Tms9902::next_received_bit() {
  const int half = half_bit(receive_rate_);
  const int bit = receiving_;
  if (bit == 0 && input_) {
    receiving_ = kIdle; // no start bit after all
    receive_at_ = kNever;
    return;
  }
  const int all = data_bits() + (parity() ? 1 : 0);
  if (bit == 0) {
    received_bits_ = 0;
  } else if (bit <= all) {
    received_bits_ = static_cast<std::uint16_t>(received_bits_ | ((input_ ? 1 : 0) << (bit - 1)));
  } else {
    character_received(input_);
    return;
  }
  ++receiving_;
  receive_at_ += 2 * half;
}

void Tms9902::character_received(bool stop_bit) {
  const int bits = data_bits();
  overrun_ = received_loaded_;
  framing_error_ = !stop_bit;
  const int ones = std::popcount(static_cast<unsigned>(received_bits_));
  const bool odd = (control_ & 0x10) != 0;
  parity_error_ = parity() && ((ones & 1) != 0) != odd;
  received_ = static_cast<std::uint8_t>(received_bits_ & ((1 << bits) - 1));
  received_loaded_ = true;
  receiving_ = kIdle;
  receive_at_ = kNever;
}

// ---- the bus ----

bool Tms9902::interrupt() const {
  return (received_loaded_ && (flags_ & kReceiveEnable) != 0) || (buffer_empty_ && (flags_ & kTransmitEnable) != 0) ||
         (timer_elapsed_ && (flags_ & kTimerEnable) != 0) || (data_set_changed_ && (flags_ & kDataSetEnable) != 0);
}

void Tms9902::set_data_set_ready(bool on) {
  data_set_changed_ = data_set_changed_ || on != data_set_ready_;
  data_set_ready_ = on;
}

std::vector<std::uint8_t> Tms9902::take_sent() { return std::exchange(sent_, {}); }

void Tms9902::write_data(int bit, bool level) {
  const auto put = [&](auto& value, int size) {
    if (bit < size) {
      const int mask = 1 << bit;
      value = static_cast<std::remove_reference_t<decltype(value)>>(level ? value | mask : value & ~mask);
    }
  };
  constexpr int kByte = 8;
  constexpr int kRate = 11;
  if ((flags_ & kControl) != 0) {
    put(control_, kByte);
    if (bit == kByte - 1) {
      flags_ &= ~kControl;
    }
  } else if ((flags_ & kInterval) != 0) {
    put(interval_, kByte);
    if (bit == kByte - 1) {
      flags_ &= ~kInterval;
      start_timer();
    }
  } else if ((flags_ & (kReceiveRate | kTransmitRate)) != 0) {
    if ((flags_ & kReceiveRate) != 0) {
      put(receive_rate_, kRate);
    }
    if ((flags_ & kTransmitRate) != 0) {
      put(transmit_rate_, kRate);
    }
    if (bit == kRate - 1) {
      flags_ &= ~(kReceiveRate | kTransmitRate);
    }
  } else {
    put(buffer_, kByte);
    if (bit == kByte - 1) {
      buffer_empty_ = false;
      update_transmitter();
    }
  }
}

void Tms9902::write(int bit, bool level) {
  constexpr int kFirstFlag = 11;
  constexpr int kLastFlag = 21;
  constexpr int kResetBit = 31;
  constexpr int kReceiveBit = 18;
  constexpr int kTimerBit = 20;
  if (bit < kFirstFlag) {
    write_data(bit, level);
    return;
  }
  if (bit == kResetBit) {
    reset();
    return;
  }
  if (bit > kLastFlag) {
    return;
  }
  const std::uint32_t mask = 1u << bit;
  const std::uint32_t before = flags_;
  flags_ = level ? flags_ | mask : flags_ & ~mask;
  if (mask == kInterval && !level && (before & kInterval) != 0) {
    start_timer();
  }
  if (bit == kReceiveBit) {
    received_loaded_ = false;
  } else if (bit == kTimerBit) {
    timer_elapsed_ = false;
    timer_error_ = false;
  } else if (bit == kLastFlag) {
    data_set_changed_ = false;
  }
  update_transmitter();
}

bool Tms9902::read(int bit) const {
  const auto enabled = [this](std::uint32_t mask) { return (flags_ & mask) != 0; };
  switch (bit) {
  case 9: return overrun_ || parity_error_ || framing_error_;
  case 10: return parity_error_;
  case 11: return overrun_;
  case 12: return framing_error_;
  case 13: return receiving_ > 1;  // the first data bit has come
  case 14: return receiving_ >= 1; // the start bit has
  case 15: return input_;
  case 16: return received_loaded_ && enabled(kReceiveEnable);
  case 17: return buffer_empty_ && enabled(kTransmitEnable);
  case 19: return timer_elapsed_ && enabled(kTimerEnable);
  case 20: return data_set_changed_ && enabled(kDataSetEnable);
  case 21: return received_loaded_;
  case 22: return buffer_empty_;
  case 23: return send_at_ == kNever;
  case 24: return timer_error_;
  case 25: return timer_elapsed_;
  case 26: return rts_;
  case 27: return data_set_ready_;
  case 28: return rts_; // CTS
  case 29: return data_set_changed_;
  case 30: return (flags_ & (kLoadFlags | kBreak)) != 0;
  case 31: return interrupt();
  default: return bit < 8 && (received_ >> bit & 1) != 0;
  }
}

void Tms9902::sync_state(emu::StateArchive& archive) {
  archive.section("tms9902", 1, [&] {
    archive.sync("now", now_);
    archive.sync("flags", flags_);
    archive.sync("control", control_);
    archive.sync("interval", interval_);
    archive.sync("transmit_rate", transmit_rate_);
    archive.sync("receive_rate", receive_rate_);
    archive.sync("timer_at", timer_at_);
    archive.sync("timer_elapsed", timer_elapsed_);
    archive.sync("timer_error", timer_error_);
    archive.sync("buffer", buffer_);
    archive.sync("buffer_empty", buffer_empty_);
    archive.sync("rts", rts_);
    archive.sync("output", output_);
    archive.sync("sending", sending_);
    archive.sync("sending_bits", sending_bits_);
    archive.sync("send_at", send_at_);
    archive.sync("input", input_);
    archive.sync("receiving", receiving_);
    archive.sync("receive_at", receive_at_);
    archive.sync("received_bits", received_bits_);
    archive.sync("received", received_);
    archive.sync("received_loaded", received_loaded_);
    archive.sync("overrun", overrun_);
    archive.sync("parity_error", parity_error_);
    archive.sync("framing_error", framing_error_);
    archive.sync("data_set_ready", data_set_ready_);
    archive.sync("data_set_changed", data_set_changed_);
  });
}

} // namespace vitrine::devices
