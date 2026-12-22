// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/z8530gs/z8530gs.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices {

namespace {

// RR0
constexpr std::uint8_t kReceiveAvailable = 0x01;
constexpr std::uint8_t kTransmitEmpty = 0x04;
constexpr std::uint8_t kDcd = 0x08;
constexpr std::uint8_t kCts = 0x20;
constexpr std::uint8_t kUnderrun = 0x40;
constexpr std::uint8_t kExternalBits = kDcd | kCts;
// RR1
constexpr std::uint8_t kAllSent = 0x01;
constexpr std::uint8_t kResidue = 0x06;
constexpr std::uint8_t kOverrun = 0x20;
// WR1
constexpr std::uint8_t kExternalInterrupt = 0x01;
constexpr std::uint8_t kTransmitInterrupt = 0x02;
constexpr std::uint8_t kReceiveInterruptMode = 0x18;
constexpr std::uint8_t kInterruptFirst = 0x08;
constexpr std::uint8_t kInterruptAll = 0x10;
// WR3, WR5
constexpr std::uint8_t kReceiveEnable = 0x01;
constexpr std::uint8_t kTransmitEnable = 0x08;
// WR9
constexpr std::uint8_t kVectorIncludesStatus = 0x01;
constexpr std::uint8_t kMasterEnable = 0x08;
constexpr std::uint8_t kStatusHigh = 0x10;
// WR14
constexpr std::uint8_t kGeneratorEnable = 0x01;
constexpr std::uint8_t kGeneratorFromPclk = 0x02;
constexpr std::uint8_t kAutoEcho = 0x08;
constexpr std::uint8_t kLoopback = 0x10;
// RR3: channel A's three sources are three bits above B's.
constexpr std::uint8_t kPendingExternal = 0x01;
constexpr std::uint8_t kPendingTransmit = 0x02;
constexpr std::uint8_t kPendingReceive = 0x04;

} // namespace

void Z8530Gs::reset_channel(Channel& channel) {
  const bool cts = channel.cts;
  const bool dcd = channel.dcd;
  auto sent = std::move(channel.sent);
  channel = {};
  channel.cts = cts;
  channel.dcd = dcd;
  channel.sent = std::move(sent);
  channel.wr[4] = 0x04;
  channel.wr[11] = 0x08;
  channel.wr[14] = 0x30;
  channel.wr[15] = 0xF8;
}

void Z8530Gs::reset() {
  for (Channel& channel : channels_) {
    reset_channel(channel);
  }
  pointer_ = 0;
  vector_ = 0;
  master_ = 0;
}

// ---- time ----

std::uint64_t Z8530Gs::character_time(const Channel& channel) const {
  constexpr std::array<std::uint64_t, 4> kDividers{1, 16, 32, 64};
  constexpr std::array<std::uint64_t, 4> kDataBits{5, 7, 6, 8};
  // Twice the number of stop bits, by WR4's code; the synchronous code counts as none.
  constexpr std::array<std::uint64_t, 4> kHalfStopBits{0, 2, 3, 4};
  const std::uint64_t half_bits = 2 + kDataBits[(channel.wr[5] >> 5) & 3] * 2 + ((channel.wr[4] & 1) != 0 ? 2 : 0) +
                                  kHalfStopBits[(channel.wr[4] >> 2) & 3];
  std::uint64_t source = clocks_.rtxc;
  std::uint64_t divider = kDividers[channel.wr[4] >> 6];
  if (((channel.wr[11] >> 3) & 3) == 2) { // the transmitter runs from the baud-rate generator
    if ((channel.wr[14] & kGeneratorEnable) == 0) {
      return 0;
    }
    const std::uint64_t constant = channel.wr[12] | (static_cast<std::uint64_t>(channel.wr[13]) << 8);
    divider *= 2 * (constant + 2);
    source = (channel.wr[14] & kGeneratorFromPclk) != 0 ? clocks_.pclk : clocks_.rtxc;
  }
  return std::max<std::uint64_t>(1, clocks_.time * half_bits * divider / (2 * clocks_.scale * source));
}

std::uint64_t Z8530Gs::next_event() const { return std::min(channels_[0].shift_ends, channels_[1].shift_ends); }

void Z8530Gs::run_to(std::uint64_t time) {
  for (std::uint64_t event = next_event(); event <= time && event != kNever; event = next_event()) {
    now_ = event;
    for (Channel& channel : channels_) {
      if (channel.shift_ends == event) {
        finish_character(channel);
      }
    }
  }
  now_ = std::max(now_, time);
}

void Z8530Gs::start_shifting(Channel& channel, std::uint64_t time) {
  if (channel.transmit_empty || channel.shift_ends != kNever || (channel.wr[5] & kTransmitEnable) == 0) {
    return;
  }
  const std::uint64_t length = character_time(channel);
  if (length == 0) { // no clock: it waits in the buffer
    return;
  }
  channel.shifting = channel.buffer;
  channel.transmit_empty = true;
  channel.shift_ends = time + length;
  if ((channel.wr[1] & kTransmitInterrupt) != 0) {
    channel.transmit_pending = true;
  }
}

void Z8530Gs::finish_character(Channel& channel) {
  const std::uint64_t ended = channel.shift_ends;
  const auto value = static_cast<std::uint8_t>(channel.shifting & character_mask(channel.wr[5] >> 5));
  channel.shift_ends = kNever;
  if ((channel.wr[14] & kLoopback) != 0) {
    put_received(channel, value);
  }
  channel.sent.push_back(value);
  start_shifting(channel, ended);
}

std::uint8_t Z8530Gs::character_mask(std::uint8_t size_bits) {
  constexpr std::array<std::uint8_t, 4> kMasks{0x1F, 0x7F, 0x3F, 0xFF};
  return kMasks[size_bits & 3];
}

void Z8530Gs::put_received(Channel& channel, std::uint8_t value) {
  if ((channel.wr[3] & kReceiveEnable) == 0) {
    return;
  }
  Received received{static_cast<std::uint8_t>(value & character_mask(channel.wr[3] >> 6)), 0};
  if (channel.fifo_count == kFifo) { // the newest character replaces the last one, which carries the overrun
    received.errors = kOverrun;
    channel.fifo[kFifo - 1] = received;
  } else {
    channel.fifo[channel.fifo_count++] = received;
  }
  const std::uint8_t mode = channel.wr[1] & kReceiveInterruptMode;
  if (mode == kInterruptAll || (mode == kInterruptFirst && channel.first_character)) {
    channel.receive_pending = true;
    channel.first_character = false;
  }
}

void Z8530Gs::receive(int channel, std::uint8_t value) {
  Channel& target = channels_[index(channel)];
  if ((target.wr[14] & kLoopback) != 0) {
    return;
  }
  put_received(target, value);
  if ((target.wr[14] & kAutoEcho) != 0) {
    target.sent.push_back(value);
  }
}

std::vector<std::uint8_t> Z8530Gs::take_sent(int channel) {
  return std::exchange(channels_[index(channel)].sent, {});
}

// ---- interrupts ----

std::uint8_t Z8530Gs::external_bits(const Channel& channel) {
  return static_cast<std::uint8_t>((channel.dcd ? kDcd : 0) | (channel.cts ? kCts : 0));
}

void Z8530Gs::external_change(Channel& channel, std::uint8_t before) {
  const auto changed = static_cast<std::uint8_t>((before ^ external_bits(channel)) & channel.wr[15] & kExternalBits);
  if (changed != 0 && !channel.external_waiting) {
    channel.latched = external_bits(channel);
    channel.external_waiting = true;
  }
}

void Z8530Gs::set_cts(int channel, bool active) {
  Channel& target = channels_[index(channel)];
  const std::uint8_t before = external_bits(target);
  target.cts = active;
  external_change(target, before);
}

void Z8530Gs::set_dcd(int channel, bool active) {
  Channel& target = channels_[index(channel)];
  const std::uint8_t before = external_bits(target);
  target.dcd = active;
  external_change(target, before);
}

std::uint8_t Z8530Gs::pending_bits() const {
  std::uint8_t bits = 0;
  for (const int number : {kChannelA, kChannelB}) {
    const Channel& channel = channels_[index(number)];
    const std::uint8_t own = static_cast<std::uint8_t>(
        (channel.external_waiting && (channel.wr[1] & kExternalInterrupt) != 0 ? kPendingExternal : 0) |
        (channel.transmit_pending ? kPendingTransmit : 0) | (channel.receive_pending ? kPendingReceive : 0));
    bits |= static_cast<std::uint8_t>(number == kChannelA ? own << 3 : own);
  }
  return bits;
}

bool Z8530Gs::irq() const { return (master_ & kMasterEnable) != 0 && pending_bits() != 0; }

// RR2 as channel B reads it: the vector with the highest pending source in it.
std::uint8_t Z8530Gs::modified_vector() const {
  const std::uint8_t pending = pending_bits();
  unsigned code = 3; // nothing: channel B's special condition
  if ((pending & (kPendingReceive << 3)) != 0) {
    code = 6;
  } else if ((pending & (kPendingTransmit << 3)) != 0) {
    code = 4;
  } else if ((pending & (kPendingExternal << 3)) != 0) {
    code = 5;
  } else if ((pending & kPendingReceive) != 0) {
    code = 2;
  } else if ((pending & kPendingTransmit) != 0) {
    code = 0;
  } else if ((pending & kPendingExternal) != 0) {
    code = 1;
  }
  if ((master_ & kStatusHigh) != 0) {
    const unsigned reversed = ((code & 1) << 2) | (code & 2) | ((code & 4) >> 2);
    return static_cast<std::uint8_t>((vector_ & 0x8F) | (reversed << 4));
  }
  return static_cast<std::uint8_t>((vector_ & 0xF1) | (code << 1));
}

// ---- the registers ----

std::uint8_t Z8530Gs::status(const Channel& channel) {
  const std::uint8_t external = channel.external_waiting ? channel.latched : external_bits(channel);
  return static_cast<std::uint8_t>((channel.fifo_count != 0 ? kReceiveAvailable : 0) |
                                   (channel.transmit_empty ? kTransmitEmpty : 0) | external | kUnderrun);
}

std::uint8_t Z8530Gs::read_control(int number) {
  Channel& channel = channels_[index(number)];
  const std::uint8_t pointer = std::exchange(pointer_, std::uint8_t{0});
  switch (pointer) {
  case 0:
  case 4:
    return status(channel);
  case 1:
  case 5: {
    const bool idle = channel.transmit_empty && channel.shift_ends == kNever;
    const std::uint8_t errors = channel.fifo_count != 0 ? channel.fifo[0].errors : std::uint8_t{0};
    return static_cast<std::uint8_t>((idle ? kAllSent : 0) | kResidue | channel.errors | errors);
  }
  case 2:
  case 6:
    return number == kChannelA ? vector_ : modified_vector();
  case 3:
  case 7:
    return number == kChannelA ? pending_bits() : std::uint8_t{0};
  case 8:
    return read_data(number);
  case 12:
    return channel.wr[12];
  case 9:
  case 13:
    return channel.wr[13];
  case 11:
  case 15:
    return channel.wr[15];
  default: // RR10: the synchronous modes' status
    return 0;
  }
}

std::uint8_t Z8530Gs::read_data(int number) {
  Channel& channel = channels_[index(number)];
  const Received first = channel.fifo[0];
  if (channel.fifo_count != 0) {
    channel.errors |= first.errors;
    std::copy(channel.fifo.begin() + 1, channel.fifo.end(), channel.fifo.begin());
    --channel.fifo_count;
  }
  channel.receive_pending = channel.fifo_count != 0 && (channel.wr[1] & kReceiveInterruptMode) == kInterruptAll;
  return first.value;
}

void Z8530Gs::write_data(int number, std::uint8_t value) {
  Channel& channel = channels_[index(number)];
  channel.buffer = value;
  channel.transmit_empty = false;
  channel.transmit_pending = false;
  start_shifting(channel, now_);
}

void Z8530Gs::command(Channel& channel, std::uint8_t value) {
  pointer_ = value & 7;
  switch ((value >> 3) & 7) {
  case 1: // point high: registers 8 to 15
    pointer_ |= 8;
    break;
  case 2: // reset external/status interrupts
    channel.external_waiting = false;
    if (((channel.latched ^ external_bits(channel)) & channel.wr[15] & kExternalBits) != 0) {
      external_change(channel, channel.latched); // it changed again while it waited
    }
    break;
  case 4: // interrupt on the next character
    channel.first_character = true;
    break;
  case 5: // reset the transmit interrupt
    channel.transmit_pending = false;
    break;
  case 6: // error reset
    channel.errors = 0;
    break;
  default: // nothing, abort (synchronous), and the interrupt daisy chain's, which nothing here acknowledges
    break;
  }
}

void Z8530Gs::write_control(int number, std::uint8_t value) {
  Channel& channel = channels_[index(number)];
  const std::uint8_t pointer = std::exchange(pointer_, std::uint8_t{0});
  switch (pointer) {
  case 0:
    command(channel, value);
    break;
  case 1:
    channel.wr[1] = value;
    if ((value & kTransmitInterrupt) == 0) {
      channel.transmit_pending = false;
    }
    if ((value & kReceiveInterruptMode) == 0) {
      channel.receive_pending = false;
    } else if ((value & kReceiveInterruptMode) == kInterruptAll && channel.fifo_count != 0) {
      channel.receive_pending = true;
    }
    break;
  case 2:
    vector_ = value;
    break;
  case 3:
    channel.wr[3] = value;
    if ((value & kReceiveEnable) == 0) {
      channel.fifo_count = 0;
      channel.receive_pending = false;
    }
    break;
  case 8:
    write_data(number, value);
    break;
  case 9:
    if ((value & 0xC0) == 0xC0) {
      reset();
    } else if ((value & 0x80) != 0) {
      reset_channel(channels_[index(kChannelA)]);
    } else if ((value & 0x40) != 0) {
      reset_channel(channels_[index(kChannelB)]);
    }
    master_ = value & 0x3F;
    break;
  default:
    channel.wr[pointer] = value;
    if (pointer == 5 || pointer == 14) { // the transmitter or its clock may just have come on
      start_shifting(channel, now_);
    }
    break;
  }
}

void Z8530Gs::sync_state(emu::StateArchive& archive) {
  archive.section("Z8530", 1, [&] {
    archive.sync("Now", now_);
    archive.sync("Pointer", pointer_);
    archive.sync("Vector", vector_);
    archive.sync("Master", master_);
    for (Channel& channel : channels_) {
      archive.sync_array("Registers", std::span(channel.wr));
      for (Received& received : channel.fifo) {
        archive.sync("Received", received.value);
        archive.sync("ReceivedErrors", received.errors);
      }
      archive.sync("FifoCount", channel.fifo_count);
      archive.sync("Errors", channel.errors);
      archive.sync("Latched", channel.latched);
      archive.sync("ExternalWaiting", channel.external_waiting);
      archive.sync("TransmitEmpty", channel.transmit_empty);
      archive.sync("TransmitPending", channel.transmit_pending);
      archive.sync("ReceivePending", channel.receive_pending);
      archive.sync("FirstCharacter", channel.first_character);
      archive.sync("Cts", channel.cts);
      archive.sync("Dcd", channel.dcd);
      archive.sync("Buffer", channel.buffer);
      archive.sync("Shifting", channel.shifting);
      archive.sync("ShiftEnds", channel.shift_ends);
      archive.sync_vector("Sent", channel.sent);
      if (archive.is_reading() && channel.fifo_count > kFifo) {
        throw emu::StateError("Z8530 receive FIFO out of range");
      }
    }
  });
}

} // namespace vitrine::devices
