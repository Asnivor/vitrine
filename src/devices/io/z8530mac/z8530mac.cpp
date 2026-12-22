// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/z8530mac/z8530mac.h"

#include <algorithm>
#include <utility>

namespace vitrine::devices {
namespace {

// RR0
constexpr std::uint8_t kReceiveAvailable = 0x01;
constexpr std::uint8_t kZeroCount = 0x02;
constexpr std::uint8_t kTransmitEmpty = 0x04;
constexpr std::uint8_t kDcd = 0x08;
constexpr std::uint8_t kSyncHunt = 0x10;
constexpr std::uint8_t kCts = 0x20;
constexpr std::uint8_t kUnderrun = 0x40;
constexpr std::uint8_t kExternalBits = kZeroCount | kDcd | kSyncHunt | kCts | kUnderrun;

// RR1
constexpr std::uint8_t kAllSent = 0x01;
constexpr std::uint8_t kResidue = 0x06;
constexpr std::uint8_t kOverrun = 0x20;

// WR1
constexpr std::uint8_t kExternalEnable = 0x01;
constexpr std::uint8_t kTransmitEnable = 0x02;
constexpr std::uint8_t kReceiveOnReady = 0x20;
constexpr std::uint8_t kRequestFunction = 0x40;
constexpr std::uint8_t kRequestEnable = 0x80;

// WR3, WR5
constexpr std::uint8_t kReceiverOn = 0x01;
constexpr std::uint8_t kEnterHunt = 0x10;
constexpr std::uint8_t kTransmitterOn = 0x08;

// WR9
constexpr std::uint8_t kStatusInVector = 0x01;
constexpr std::uint8_t kMasterEnable = 0x08;
constexpr std::uint8_t kStatusHigh = 0x10;

// WR14
constexpr std::uint8_t kGeneratorOn = 0x01;
constexpr std::uint8_t kGeneratorFromPclk = 0x02;
constexpr std::uint8_t kLoopback = 0x10;

constexpr int kClosingBytes = 3;  // SDLC's two CRC bytes and a flag

bool synchronous(std::uint8_t wr4) { return (wr4 & 0x0c) == 0; }

} // namespace

Z8530Mac::Z8530Mac(std::uint32_t machine_clock, std::uint32_t pclk, std::uint32_t rtxc)
    : machine_clock_(machine_clock), pclk_(pclk), rtxc_(rtxc) {
  reset(0);
}

void Z8530Mac::reset(std::uint64_t now) {
  pointer_ = 0;
  vector_ = 0;
  master_ = 0;
  for (ChannelState& channel : channels_) {
    reset_channel(channel, true);
    restart_zero_count(channel, now);
  }
  update();
}

void Z8530Mac::reset_channel(ChannelState& channel, bool hardware) {
  const bool dcd = channel.dcd;
  const bool cts = channel.cts;
  const std::uint32_t sent = channel.sent;
  const std::uint8_t last_sent = channel.last_sent;
  const auto wr = channel.wr;
  channel = {};
  channel.dcd = dcd;
  channel.cts = cts;
  channel.sent = sent;
  channel.last_sent = last_sent;
  // the manual's table of the registers after a reset: the clock selection and the constant live through one of a
  // channel
  channel.wr[4] = 0x04;
  channel.wr[11] = hardware ? std::uint8_t{0x08} : wr[11];
  channel.wr[12] = wr[12];
  channel.wr[13] = wr[13];
  channel.wr[14] = hardware ? std::uint8_t{0x30} : static_cast<std::uint8_t>((wr[14] & 0x03) | 0x20);
  channel.wr[15] = 0xf8;
}

// ---- timing ----

std::uint64_t Z8530Mac::zero_period(const ChannelState& channel) const {
  const std::uint64_t source = (channel.wr[14] & kGeneratorFromPclk) != 0 ? pclk_ : rtxc_;
  const std::uint64_t constant = channel.wr[12] | (std::uint64_t{channel.wr[13]} << 8);
  return std::max<std::uint64_t>(1, (constant + 2) * machine_clock_ / source);
}

std::uint64_t Z8530Mac::byte_time(const ChannelState& channel) const {
  // WR11 D4-3: the transmitter's clock. The generator's output is half its zero counts.
  constexpr int kFromGenerator = 2;
  constexpr int kCharacterBits[] = {5, 7, 6, 8};  // WR5 D6-5
  constexpr int kMultiplier[] = {1, 16, 32, 64};  // WR4 D7-6
  constexpr int kStopHalves[] = {0, 2, 3, 4};     // WR4 D3-2
  const int source = (channel.wr[11] >> 3) & 3;
  int half_bits = kCharacterBits[(channel.wr[5] >> 5) & 3] * 2;
  std::uint64_t multiplier = 1;
  if (!synchronous(channel.wr[4])) {
    half_bits += 2 + kStopHalves[(channel.wr[4] >> 2) & 3] + ((channel.wr[4] & 1) != 0 ? 2 : 0);
    multiplier = static_cast<std::uint64_t>(kMultiplier[channel.wr[4] >> 6]);
  }
  const auto halves = static_cast<std::uint64_t>(half_bits);
  if (source == kFromGenerator) {
    return std::max<std::uint64_t>(1, halves * multiplier * zero_period(channel));
  }
  // The digital phase-locked loop never drives a transmitter here with a line that is idle: its rate is its
  // source's, a sixteenth or a thirty-second. RTxC and TRxC count as RTxC.
  if (source == 3) {
    multiplier *= 16;
  }
  return std::max<std::uint64_t>(1, halves * multiplier * machine_clock_ / (std::uint64_t{rtxc_} * 2));
}

void Z8530Mac::restart_zero_count(ChannelState& channel, std::uint64_t now) {
  const bool wanted = (channel.wr[14] & kGeneratorOn) != 0 && (channel.wr[15] & kZeroCount) != 0;
  channel.zero_time = wanted ? now + zero_period(channel) : kNever;
}

void Z8530Mac::advance(std::uint64_t now) {
  if (now < next_event_) {
    return;
  }
  for (ChannelState& channel : channels_) {
    while (channel.shifting && channel.shift_done <= now) {
      finish_byte(channel, channel.shift_done);
    }
    if (channel.zero_time <= now) {
      const std::uint8_t before = external_bits(channel);
      channel.zero_count = true;
      external_change(channel, before);
      channel.zero_count = false;
      const std::uint64_t period = zero_period(channel);
      channel.zero_time += ((now - channel.zero_time) / period + 1) * period;
    }
  }
  update();
}

void Z8530Mac::update() {
  interrupt_ = (master_ & kMasterEnable) != 0 && pending() != 0;
  next_event_ = kNever;
  for (const ChannelState& channel : channels_) {
    next_event_ = std::min({next_event_, channel.shifting ? channel.shift_done : kNever, channel.zero_time});
  }
}

// ---- the transmitter ----

void Z8530Mac::load_shifter(ChannelState& channel, std::uint64_t now) {
  channel.shifter = channel.buffer;
  channel.buffer_full = false;
  channel.shifting = true;
  channel.shift_done = now + byte_time(channel);
  channel.transmit_pending = (channel.wr[1] & kTransmitEnable) != 0;
}

void Z8530Mac::finish_byte(ChannelState& channel, std::uint64_t now) {
  if (channel.closing > 0) {
    --channel.closing;
  } else {
    ++channel.sent;
    channel.last_sent = channel.shifter;
    if ((channel.wr[14] & kLoopback) != 0) {
      accept(channel, channel.shifter);
    }
  }
  if (channel.buffer_full && channel.closing == 0) {
    load_shifter(channel, now);
    return;
  }
  if (channel.closing == 0 && synchronous(channel.wr[4]) && !channel.underrun) {
    // out of data in a frame: its CRC and closing flag go out by themselves
    const std::uint8_t before = external_bits(channel);
    channel.underrun = true;
    external_change(channel, before);
    channel.closing = kClosingBytes;
  }
  if (channel.closing > 0) {
    channel.shift_done = now + byte_time(channel);
    return;
  }
  channel.shifting = false;
  channel.shift_done = kNever;
}

void Z8530Mac::write_data(int which, std::uint8_t value, std::uint64_t now) {
  advance(now);
  ChannelState& channel = channels_[which];
  channel.buffer = value;
  channel.buffer_full = true;
  channel.transmit_pending = false;
  if (!channel.shifting && (channel.wr[5] & kTransmitterOn) != 0) {
    load_shifter(channel, now);
  }
  update();
}

// ---- the receiver ----

void Z8530Mac::accept(ChannelState& channel, std::uint8_t value) {
  if ((channel.wr[3] & kReceiverOn) == 0) {
    return;
  }
  if (channel.fifo_count == kFifoDepth) {
    channel.fifo[kFifoDepth - 1] = value;
    channel.overrun = true;
  } else {
    channel.fifo[channel.fifo_count] = value;
    ++channel.fifo_count;
  }
  const int mode = (channel.wr[1] >> 3) & 3;
  if (mode == 2 || (mode == 1 && channel.first_character) || (mode != 0 && channel.overrun)) {
    channel.receive_pending = true;
    channel.first_character = false;
  }
}

void Z8530Mac::receive(int which, std::uint8_t value, std::uint64_t now) {
  advance(now);
  if ((channels_[which].wr[14] & kLoopback) == 0) {
    accept(channels_[which], value);
  }
  update();
}

std::uint8_t Z8530Mac::read_data(int which, std::uint64_t now) {
  advance(now);
  ChannelState& channel = channels_[which];
  const std::uint8_t value = channel.fifo[0];
  if (channel.fifo_count > 0) {
    channel.fifo[0] = channel.fifo[1];
    channel.fifo[1] = channel.fifo[2];
    --channel.fifo_count;
  }
  if (channel.fifo_count == 0 && !channel.overrun) {
    channel.receive_pending = false;
  }
  update();
  return value;
}

// ---- the external and status interrupts ----

std::uint8_t Z8530Mac::external_bits(const ChannelState& channel) {
  return static_cast<std::uint8_t>((channel.zero_count ? kZeroCount : 0) | (channel.dcd ? kDcd : 0) |
                                   (channel.hunting ? kSyncHunt : 0) | (channel.cts ? kCts : 0) |
                                   (channel.underrun ? kUnderrun : 0));
}

// A change of an enabled bit interrupts, and holds RR0's external bits as they then are until the interrupt is reset.
// With the interrupt itself off they simply follow their lines.
void Z8530Mac::external_change(ChannelState& channel, std::uint8_t before) {
  const std::uint8_t after = external_bits(channel);
  if (channel.held || (channel.wr[1] & kExternalEnable) == 0 ||
      ((before ^ after) & channel.wr[15] & kExternalBits) == 0) {
    return;
  }
  channel.latched = after;
  channel.held = true;
  channel.external_pending = true;
}

void Z8530Mac::set_dcd(int which, bool active, std::uint64_t now) {
  ChannelState& channel = channels_[which];
  if (channel.dcd == active) {
    return;
  }
  advance(now);
  const std::uint8_t before = external_bits(channel);
  channel.dcd = active;
  external_change(channel, before);
  update();
}

void Z8530Mac::set_cts(int which, bool active, std::uint64_t now) {
  ChannelState& channel = channels_[which];
  if (channel.cts == active) {
    return;
  }
  advance(now);
  const std::uint8_t before = external_bits(channel);
  channel.cts = active;
  external_change(channel, before);
  update();
}

std::uint8_t Z8530Mac::status(const ChannelState& channel) const {
  const std::uint8_t external = channel.held ? channel.latched : external_bits(channel);
  return static_cast<std::uint8_t>((channel.fifo_count > 0 ? kReceiveAvailable : 0) |
                                   (channel.buffer_full ? 0 : kTransmitEmpty) | external);
}

std::uint8_t Z8530Mac::special(const ChannelState& channel) const {
  const bool sent = synchronous(channel.wr[4]) || (!channel.shifting && !channel.buffer_full);
  return static_cast<std::uint8_t>((sent ? kAllSent : 0) | kResidue | (channel.overrun ? kOverrun : 0));
}

// RR3: the interrupts waiting, channel A's in bits 5-3 and B's in 2-0, each as receive, transmit, external.
std::uint8_t Z8530Mac::pending() const {
  unsigned bits = 0;
  for (const ChannelState& channel : channels_) {
    bits = (bits << 3) | (channel.receive_pending ? 4u : 0u) | (channel.transmit_pending ? 2u : 0u) |
           (channel.external_pending ? 1u : 0u);
  }
  return static_cast<std::uint8_t>(bits);
}

// RR2 of channel B: the vector with the highest interrupt's code in it.
std::uint8_t Z8530Mac::vector() const {
  constexpr unsigned kNothing = 3;
  unsigned code = kNothing;
  for (int which = 0; which < 2; ++which) {
    const ChannelState& channel = channels_[which];
    const unsigned base = which == kA ? 4 : 0;
    if (channel.receive_pending) {
      code = base + (channel.overrun ? 3 : 2);
    } else if (channel.transmit_pending) {
      code = base;
    } else if (channel.external_pending) {
      code = base + 1;
    } else {
      continue;
    }
    break;
  }
  if ((master_ & kStatusHigh) != 0) {
    const unsigned reversed = ((code & 1) << 2) | (code & 2) | (code >> 2);
    return static_cast<std::uint8_t>((vector_ & 0x8f) | (reversed << 4));
  }
  return static_cast<std::uint8_t>((vector_ & 0xf1) | (code << 1));
}

bool Z8530Mac::request() const {
  constexpr std::uint8_t kReceiveRequest = kRequestEnable | kRequestFunction | kReceiveOnReady;
  return std::ranges::any_of(channels_, [](const ChannelState& channel) {
    return (channel.wr[1] & kReceiveRequest) == kReceiveRequest && channel.fifo_count > 0;
  });
}

// ---- the registers ----

std::uint8_t Z8530Mac::read_control(int which, std::uint64_t now) {
  advance(now);
  const ChannelState& channel = channels_[which];
  switch (const int reg = std::exchange(pointer_, std::uint8_t{0}); reg) {
  case 1:
  case 5:
    return special(channel);
  case 2:
  case 6:
    // B's copy has the status in it
    return which == kA ? vector_ : vector();
  case 3:
  case 7:
    return which == kA ? pending() : std::uint8_t{0};
  case 8:
    return read_data(which, now);
  case 10:
  case 14:
    return 0;
  case 12:
    return channel.wr[12];
  case 9:
  case 13:
    return channel.wr[13];
  case 11:
  case 15:
    return static_cast<std::uint8_t>(channel.wr[15] & 0xfa);
  default:
    return status(channel);
  }
}

void Z8530Mac::write_control(int which, std::uint8_t value, std::uint64_t now) {
  advance(now);
  ChannelState& channel = channels_[which];
  const int reg = std::exchange(pointer_, std::uint8_t{0});
  if (reg == 0) {
    constexpr int kPointHigh = 1;
    const int code = (value >> 3) & 7;
    pointer_ = static_cast<std::uint8_t>((value & 7) | (code == kPointHigh ? 8 : 0));
    command(channel, value);
  } else if (reg == 8) {
    write_data(which, value, now);
  } else {
    write_register(channel, reg, value, now);
  }
  update();
}

void Z8530Mac::command(ChannelState& channel, std::uint8_t value) {
  switch ((value >> 3) & 7) {
  case 2: {  // reset the external and status interrupts: the bits follow their lines again
    const std::uint8_t held = channel.latched;
    const bool was_held = channel.held;
    channel.held = false;
    channel.external_pending = false;
    if (was_held) {
      // a line that has moved on since is a change of its own (but a zero count is over at once)
      external_change(channel, static_cast<std::uint8_t>(held & ~kZeroCount));
    }
    break;
  }
  case 4:  // interrupt on the next byte received
    channel.first_character = true;
    break;
  case 5:
    channel.transmit_pending = false;
    break;
  case 6:  // error reset
    channel.overrun = false;
    if (channel.fifo_count == 0) {
      channel.receive_pending = false;
    }
    break;
  default:  // nothing, point high, send abort, and reset the highest interrupt under service: none ever is, as the
            // Macintosh has no acknowledge cycle
    break;
  }
  if ((value >> 6) == 3) {
    channel.underrun = false;  // the transmit underrun latch
  }
}

void Z8530Mac::write_register(ChannelState& channel, int reg, std::uint8_t value, std::uint64_t now) {
  if (reg == 2) {
    vector_ = value;
    return;
  }
  if (reg == 9) {
    master_ = static_cast<std::uint8_t>(value & 0x3f);
    const int resets = value >> 6;
    if (resets == 3) {
      master_ = static_cast<std::uint8_t>(value & (kStatusInVector | 0x02));
      vector_ = 0;
      for (ChannelState& each : channels_) {
        reset_channel(each, true);
        restart_zero_count(each, now);
      }
    } else if (resets != 0) {
      ChannelState& one = channels_[resets == 2 ? kA : kB];
      reset_channel(one, false);
      restart_zero_count(one, now);
    }
    return;
  }
  const std::uint8_t before = external_bits(channel);
  const std::uint8_t previous = std::exchange(channel.wr[static_cast<std::size_t>(reg)], value);
  switch (reg) {
  case 1:
    if ((value & kExternalEnable) == 0) {
      channel.external_pending = false;
      channel.held = false;
    }
    if ((value & kTransmitEnable) == 0) {
      channel.transmit_pending = false;
    }
    if ((value & 0x18) == 0) {
      channel.receive_pending = false;
    }
    break;
  case 3:
    if ((value & kEnterHunt) != 0 && synchronous(channel.wr[4])) {
      channel.hunting = true;  // and stays so: no flag ever comes down the line
    }
    if ((value & kReceiverOn) == 0) {
      channel.fifo_count = 0;
      channel.receive_pending = false;
    }
    break;
  case 5:
    if ((value & kTransmitterOn) != 0 && (previous & kTransmitterOn) == 0 && channel.buffer_full &&
        !channel.shifting) {
      load_shifter(channel, now);
    }
    break;
  case 12:
  case 13:
  case 14:
  case 15:
    restart_zero_count(channel, now);
    break;
  default:
    break;
  }
  external_change(channel, before);
}

void Z8530Mac::sync_channel(emu::StateArchive& archive, ChannelState& channel) {
  archive.sync_array("Registers", std::span(channel.wr));
  archive.sync_array("Fifo", std::span(channel.fifo));
  archive.sync("FifoCount", channel.fifo_count);
  archive.sync("Overrun", channel.overrun);
  archive.sync("FirstCharacter", channel.first_character);
  archive.sync("Buffer", channel.buffer);
  archive.sync("Shifter", channel.shifter);
  archive.sync("BufferFull", channel.buffer_full);
  archive.sync("Shifting", channel.shifting);
  archive.sync("Closing", channel.closing);
  archive.sync("ShiftDone", channel.shift_done);
  archive.sync("Sent", channel.sent);
  archive.sync("LastSent", channel.last_sent);
  archive.sync("Dcd", channel.dcd);
  archive.sync("Cts", channel.cts);
  archive.sync("Hunting", channel.hunting);
  archive.sync("Underrun", channel.underrun);
  archive.sync("ZeroTime", channel.zero_time);
  archive.sync("Latched", channel.latched);
  archive.sync("Held", channel.held);
  archive.sync("ReceivePending", channel.receive_pending);
  archive.sync("TransmitPending", channel.transmit_pending);
  archive.sync("ExternalPending", channel.external_pending);
}

void Z8530Mac::sync_state(emu::StateArchive& archive) {
  archive.section("Z8530Mac", 1, [&] {
    for (ChannelState& channel : channels_) {
      sync_channel(archive, channel);
    }
    archive.sync("Pointer", pointer_);
    archive.sync("Vector", vector_);
    archive.sync("Master", master_);
  });
  if (archive.is_reading()) {
    update();
  }
}

} // namespace vitrine::devices
