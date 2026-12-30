// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/z80dart/z80dart.h"

#include <string>

namespace vitrine::devices {

void Z80Dart::reset() {
  for (auto& c : ch_) {
    const bool cts = c.cts, dcd = c.dcd, ri = c.ri;
    c = Channel{};
    c.cts = cts;
    c.dcd = dcd;
    c.ri = ri;
  }
  in_service_ = false;
  serving_ = -1;
  pending_seen_ = false;
}

std::uint8_t Z80Dart::rr0(const Channel& c) const {
  std::uint8_t v = 0;
  v |= c.rx_full ? 0x01 : 0;
  v |= !c.tx_full ? 0x04 : 0;
  if (c.ext_pending) {
    v |= c.ext_latched & 0x38; // the status as it was when it changed, until "reset ext/status interrupts"
  } else {
    v |= (c.dcd ? 0x08 : 0) | (c.ri ? 0x10 : 0) | (c.cts ? 0x20 : 0);
  }
  if (&c == &ch_[0] && (upd7201_ ? pending_seen_ : highest() >= 0)) {
    v |= 0x02; // (channel A's RR0: an interrupt pending in the chip)
  }
  if (upd7201_ && c.tx_underrun) {
    v |= 0x40;
  }
  return v;
}

int Z80Dart::char_pulses(const Channel& c) const {
  static constexpr int kData[4] = {5, 7, 6, 8};
  const int data = kData[(c.wr[5] >> 5) & 3];
  const int parity = (c.wr[4] & 1) != 0 ? 1 : 0;
  if ((c.wr[4] & 0x0C) == 0) {
    return data + parity; // an SIO's synchronous modes: a clock a bit, and nothing round the character
  }
  const int stop2 = ((c.wr[4] >> 2) & 3) == 3 ? 4 : ((c.wr[4] >> 2) & 3) == 2 ? 3 : 2; // in half bits
  static constexpr int kDivisor[4] = {1, 16, 32, 64};
  const int divisor = kDivisor[(c.wr[4] >> 6) & 3];
  return ((2 * (1 + data + parity) + stop2) * divisor + 1) / 2;
}

bool Z80Dart::synchronous_bit(int channel) const {
  const auto& c = ch_[ch(channel)];
  const int sent = char_pulses(c) - c.tx_count;
  return sent < 0 || sent > 7 || ((c.tx_shift >> sent) & 1) != 0;
}

void Z80Dart::start_tx(Channel& c) {
  c.tx_shift = c.tx_data;
  c.tx_full = false;
  c.tx_shifting = true;
  c.all_sent = false;
  c.tx_count = char_pulses(c);
  c.tx_int = true; // the buffer is empty again
}

std::uint8_t Z80Dart::read(int channel, bool control) {
  auto& c = ch_[ch(channel)];
  if (!control) {
    const auto v = c.rx_data;
    c.rx_full = false;
    c.rx_int = false;
    if (c.rx_behind_count > 0) {
      c.rx_data = c.rx_behind[0];
      c.rx_behind[0] = c.rx_behind[1];
      --c.rx_behind_count;
      c.rx_full = true;
      c.rx_int = ((c.wr[1] >> 3) & 3) >= 2; // it asks again for each
    }
    return v;
  }
  const auto pointer = c.pointer;
  c.pointer = 0;
  switch (pointer) {
  case 1:
    return static_cast<std::uint8_t>((c.all_sent ? 0x01 : 0) | 0x06 | (c.rx_overrun ? 0x20 : 0));
  case 2:
    if (ch(channel) == 1) {
      pending_seen_ = highest() >= 0;
      return vector_now();
    }
    return 0xFF;
  default:
    return rr0(c);
  }
}

void Z80Dart::write(int channel, bool control, std::uint8_t value) {
  auto& c = ch_[ch(channel)];
  if (!control) {
    c.tx_data = value;
    c.tx_full = true;
    c.tx_int = false;
    if (may_send(c) && !c.tx_shifting) {
      start_tx(c);
    }
    return;
  }
  if (c.pointer != 0) {
    c.wr[c.pointer] = value;
    if (c.pointer == 5 && may_send(c) && c.tx_full && !c.tx_shifting) {
      start_tx(c); // transmit enabled with a character waiting
    }
    c.pointer = 0;
    return;
  }
  c.wr[0] = value;
  if ((value & 0xC0) == 0xC0) {
    c.tx_underrun = false; // reset the transmit underrun/end of message latch
  }
  c.pointer = static_cast<std::uint8_t>(value & 7);
  switch ((value >> 3) & 7) {
  case 2: // reset external/status interrupts: the latch follows the lines again
    c.ext_pending = false;
    break;
  case 3: { // channel reset. The vector stays: the Partner's system resets channel B after it has set it.
    const bool cts = c.cts, dcd = c.dcd, ri = c.ri;
    const auto vector = c.wr[2];
    c = Channel{};
    c.wr[2] = vector;
    c.cts = cts;
    c.dcd = dcd;
    c.ri = ri;
    break;
  }
  case 4:
    c.rx_first = true;
    break; // enable the interrupt on the next character received
  case 5:
    c.tx_int = false;
    break; // reset the transmit interrupt pending
  case 6:
    c.rx_overrun = false;
    break; // error reset
  case 7:
    if (ch(channel) == 0) {
      reti(); // return from interrupt (channel A)
    }
    break;
  default:
    break;
  }
}

void Z80Dart::clock(int channel) {
  auto& c = ch_[ch(channel)];
  if (!c.tx_shifting || --c.tx_count > 0) {
    return;
  }
  c.tx_shifting = false;
  if (tx_fn_ != nullptr) {
    tx_fn_(tx_context_, static_cast<int>(ch(channel)), c.tx_shift);
  }
  if (c.tx_full && may_send(c)) {
    start_tx(c);
  } else {
    c.all_sent = true;
  }
}

void Z80Dart::receive(int channel, std::uint8_t byte) {
  auto& c = ch_[ch(channel)];
  if ((c.wr[3] & 0x01) == 0) {
    return; // the receiver is off
  }
  if (c.rx_full && receive_fifo_) {
    if (c.rx_behind_count == c.rx_behind.size()) {
      c.rx_overrun = true; // the last to come takes the place of the one before it
      --c.rx_behind_count;
    }
    c.rx_behind[c.rx_behind_count] = byte;
    ++c.rx_behind_count;
    return; // the interrupt for the first is still there, or it was read and this one asks then
  }
  if (c.rx_full) {
    c.rx_overrun = true;
  }
  c.rx_data = byte;
  c.rx_full = true;
  const int mode = (c.wr[1] >> 3) & 3;
  if (mode == 1 && c.rx_first) {
    c.rx_int = true;
    c.rx_first = false;
  } else if (mode >= 2) {
    c.rx_int = true;
  }
}

void Z80Dart::ext_change(int channel) {
  auto& c = ch_[ch(channel)];
  if ((c.wr[1] & 0x01) != 0 && !c.ext_pending) {
    c.ext_latched = static_cast<std::uint8_t>((c.dcd ? 0x08 : 0) | (c.ri ? 0x10 : 0) | (c.cts ? 0x20 : 0));
    c.ext_pending = true;
  }
}

void Z80Dart::set_cts(int channel, bool active) {
  auto& c = ch_[ch(channel)];
  if (c.cts != active) {
    c.cts = active;
    ext_change(channel);
    if (auto_enables_ && active && c.tx_full && !c.tx_shifting && may_send(c)) {
      start_tx(c);
    }
  }
}
void Z80Dart::set_dcd(int channel, bool active) {
  auto& c = ch_[ch(channel)];
  if (c.dcd != active) {
    c.dcd = active;
    ext_change(channel);
  }
}
void Z80Dart::set_ri(int channel, bool active) {
  auto& c = ch_[ch(channel)];
  if (c.ri != active) {
    c.ri = active;
    ext_change(channel);
  }
}

bool Z80Dart::asking(int channel, Source s) const {
  const auto& c = ch_[ch(channel)];
  switch (s) {
  case kRx:
    return c.rx_int && ((c.wr[1] >> 3) & 3) != 0;
  case kTx:
    return c.tx_int && (c.wr[1] & 0x02) != 0;
  case kExt:
    return c.ext_pending && (c.wr[1] & 0x01) != 0;
  default:
    return false;
  }
}

int Z80Dart::highest() const {
  for (int channel = 0; channel < 2; ++channel) {
    for (const Source s : {kRx, kTx, kExt}) {
      if (asking(channel, s)) {
        return channel * 4 + s;
      }
    }
  }
  return -1;
}

bool Z80Dart::interrupt_request() const { return !in_service_ && highest() >= 0; }

std::uint8_t Z80Dart::vector_now() const {
  const auto base = ch_[1].wr[2];
  if ((ch_[1].wr[1] & 0x04) == 0) {
    return base; // (status doesn't affect the vector)
  }
  // V3-V1: B's transmit 0, status 1, receive 2, special 3; A's 4-7; nothing pending reads 3
  static constexpr std::uint8_t kCode[4] = {2, 0, 1, 3};
  const int h = highest();
  if (upd7201_) {
    const int which = h < 0 ? 7 : (h / 4 == 0 ? 4 : 0) + kCode[h % 4];
    const int shift = (ch_[0].wr[2] & 0x10) != 0 ? 0 : 2;
    return static_cast<std::uint8_t>((base & ~(7 << shift)) | (which << shift));
  }
  const int code = h < 0 ? 3 : (h / 4 == 0 ? 4 : 0) + kCode[h % 4];
  return static_cast<std::uint8_t>((base & 0xF1) | (code << 1));
}

std::uint8_t Z80Dart::acknowledge() {
  const auto v = vector_now();
  serving_ = highest();
  in_service_ = true;
  return v;
}

void Z80Dart::reti() {
  in_service_ = false;
  serving_ = -1;
}

void Z80Dart::sync_state(emu::StateArchive& ar) {
  ar.section("z80dart", 1, [&] {
    ar.sync("in_service", in_service_);
    ar.sync("serving", serving_);
    if (upd7201_) {
      ar.sync("pending_seen", pending_seen_);
    }
    for (std::size_t i = 0; i < ch_.size(); ++i) {
      auto& c = ch_[i];
      ar.section(i == 0 ? "a" : "b", 1, [&] {
        ar.sync_array("wr", std::span(c.wr));
        ar.sync("pointer", c.pointer);
        ar.sync("rx_data", c.rx_data);
        ar.sync("rx_full", c.rx_full);
        ar.sync("rx_overrun", c.rx_overrun);
        ar.sync("rx_first", c.rx_first);
        ar.sync("tx_data", c.tx_data);
        ar.sync("tx_full", c.tx_full);
        ar.sync("tx_shifting", c.tx_shifting);
        ar.sync("tx_shift", c.tx_shift);
        ar.sync("tx_count", c.tx_count);
        ar.sync("all_sent", c.all_sent);
        ar.sync("cts", c.cts);
        ar.sync("dcd", c.dcd);
        ar.sync("ri", c.ri);
        ar.sync("ext_latched", c.ext_latched);
        ar.sync("ext_pending", c.ext_pending);
        ar.sync("rx_int", c.rx_int);
        ar.sync("tx_int", c.tx_int);
        if (receive_fifo_) {
          ar.sync_array("rx_behind", std::span(c.rx_behind));
          ar.sync("rx_behind_count", c.rx_behind_count);
        }
        if (upd7201_) {
          ar.sync("tx_underrun", c.tx_underrun);
        }
      });
    }
  });
}

} // namespace vitrine::devices
