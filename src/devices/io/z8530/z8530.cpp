// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/z8530/z8530.h"

#include <algorithm>
#include <bit>
#include <utility>

#include "common/least.h"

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
constexpr std::uint8_t kNoVector = 0x02;
constexpr std::uint8_t kMasterEnable = 0x08;
constexpr std::uint8_t kStatusHigh = 0x10;

// WR14
constexpr std::uint8_t kGeneratorOn = 0x01;
constexpr std::uint8_t kGeneratorFromPclk = 0x02;
constexpr std::uint8_t kAutoEcho = 0x08;
constexpr std::uint8_t kLoopback = 0x10;

constexpr int kClosingBytes = 3; // SDLC's two CRC bytes and a flag

// What an interrupt adds to a byte laid out as RR3: channel A's in bits 5-3 and B's in 2-0.
constexpr unsigned kReceivePending = 4;
constexpr unsigned kTransmitPending = 2;
constexpr unsigned kExternalPending = 1;

// A character's bits by the registers' two-bit code.
constexpr std::array<int, 4> kCharacterBits{5, 7, 6, 8};

std::uint8_t trim(std::uint8_t value, int code) {
  return static_cast<std::uint8_t>(value & ((1 << kCharacterBits[static_cast<std::size_t>(code & 3)]) - 1));
}

bool synchronous(std::uint8_t wr4) { return (wr4 & 0x0c) == 0; }

} // namespace

Z8530::Z8530(const Clocks& clocks) : clocks_(clocks) { reset(0); }

void Z8530::reset(std::uint64_t now) {
  pointer_ = 0;
  vector_ = 0;
  master_ = 0;
  reset_channel(kChannelA, true, now);
  reset_channel(kChannelB, true, now);
  update();
}

void Z8530::reset_channel(int which, bool hardware, std::uint64_t now) {
  Channel& channel = at(which);
  const Channel old = channel;
  channel = {};
  channel.dcd = old.dcd;
  channel.cts = old.cts;
  channel.sent = old.sent;
  channel.last_sent = old.last_sent;
  // The manual's table of the registers after a reset: the clock selection and the constant live through one of a
  // channel.
  channel.wr[4] = 0x04;
  channel.wr[11] = hardware ? std::uint8_t{0x08} : old.wr[11];
  channel.wr[12] = old.wr[12];
  channel.wr[13] = old.wr[13];
  channel.wr[14] = hardware ? std::uint8_t{0x30} : static_cast<std::uint8_t>((old.wr[14] & 0x03) | 0x20);
  channel.wr[15] = 0xf8;
  in_service_ &= which == kChannelA ? std::uint8_t{0x07} : std::uint8_t{0x38};
  restart_zero_count(channel, now);
}

// ---- timing ----

std::uint64_t Z8530::zero_period(const Channel& channel) const {
  const std::uint64_t source = (channel.wr[14] & kGeneratorFromPclk) != 0 ? clocks_.pclk : clocks_.rtxc;
  const std::uint64_t constant = channel.wr[12] | (std::uint64_t{channel.wr[13]} << 8);
  return std::max<std::uint64_t>(1, (constant + 2) * clocks_.machine / (clocks_.scale * source));
}

// How long a character is on the line; 0 while the transmitter has no clock.
std::uint64_t Z8530::byte_time(const Channel& channel) const {
  constexpr int kFromGenerator = 2; // WR11 D4-3: the transmitter's clock
  constexpr int kFromLoop = 3;
  constexpr std::array<int, 4> kMultiplier{1, 16, 32, 64}; // WR4 D7-6
  constexpr std::array<int, 4> kStopHalves{0, 2, 3, 4};    // WR4 D3-2
  const int source = (channel.wr[11] >> 3) & 3;
  int half_bits = kCharacterBits[(channel.wr[5] >> 5) & 3] * 2;
  std::uint64_t divider = 1;
  if (!synchronous(channel.wr[4])) {
    half_bits += 2 + kStopHalves[(channel.wr[4] >> 2) & 3] + ((channel.wr[4] & 1) != 0 ? 2 : 0);
    divider = static_cast<std::uint64_t>(kMultiplier[channel.wr[4] >> 6]);
  }
  std::uint64_t rate = clocks_.rtxc; // TRxC counts as RTxC
  if (source == kFromGenerator) {
    if ((channel.wr[14] & kGeneratorOn) == 0) {
      return 0;
    }
    // The generator's output is half its zero counts.
    const std::uint64_t constant = channel.wr[12] | (std::uint64_t{channel.wr[13]} << 8);
    divider *= 2 * (constant + 2);
    rate = (channel.wr[14] & kGeneratorFromPclk) != 0 ? clocks_.pclk : clocks_.rtxc;
  } else if (source == kFromLoop) {
    // The digital phase-locked loop has an idle line to follow here: it runs at a sixteenth of its source.
    divider *= 16;
  }
  return std::max<std::uint64_t>(1, clocks_.machine * static_cast<std::uint64_t>(half_bits) * divider /
                                        (2 * clocks_.scale * rate));
}

void Z8530::restart_zero_count(Channel& channel, std::uint64_t now) {
  const bool wanted = (channel.wr[14] & kGeneratorOn) != 0 && (channel.wr[15] & kZeroCount) != 0;
  channel.zero_time = wanted ? now + zero_period(channel) : kNever;
}

void Z8530::advance(std::uint64_t now) {
  if (now < next_event_) {
    return;
  }
  for (Channel& channel : channels_) {
    while (channel.shift_done <= now) {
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

void Z8530::update() {
  irq_ = (master_ & kMasterEnable) != 0 && requesting() != 0;
  next_event_ = kNever;
  for (const Channel& channel : channels_) {
    next_event_ = least(next_event_, channel.shift_done, channel.zero_time);
  }
}

// ---- the transmitter ----

// The buffer's byte moves on, if there is one, the shifter is free and the transmitter is on with a clock.
void Z8530::load_shifter(Channel& channel, std::uint64_t now) {
  if (!channel.buffer_full || channel.shift_done != kNever || (channel.wr[5] & kTransmitterOn) == 0) {
    return;
  }
  const std::uint64_t length = byte_time(channel);
  if (length == 0) {
    return;
  }
  channel.shifter = trim(channel.buffer, channel.wr[5] >> 5);
  channel.buffer_full = false;
  channel.shift_done = now + length;
  channel.transmit_pending = (channel.wr[1] & kTransmitEnable) != 0;
}

void Z8530::finish_byte(Channel& channel, std::uint64_t now) {
  channel.shift_done = kNever;
  if (channel.closing > 0) {
    --channel.closing;
  } else {
    ++channel.sent;
    channel.last_sent = channel.shifter;
    if ((channel.wr[14] & kLoopback) != 0) {
      accept(channel, channel.shifter);
    }
  }
  if (channel.closing == 0) {
    load_shifter(channel, now);
    if (channel.shift_done != kNever) {
      return;
    }
    if (synchronous(channel.wr[4]) && !channel.underrun) {
      // out of data in a frame: its CRC and closing flag go out by themselves
      const std::uint8_t before = external_bits(channel);
      channel.underrun = true;
      external_change(channel, before);
      channel.closing = kClosingBytes;
    }
  }
  if (channel.closing > 0) {
    channel.shift_done = now + std::max<std::uint64_t>(1, byte_time(channel));
  }
}

void Z8530::write_data(int which, std::uint8_t value, std::uint64_t now) {
  advance(now);
  Channel& channel = at(which);
  channel.buffer = value;
  channel.buffer_full = true;
  channel.transmit_pending = false;
  load_shifter(channel, now);
  update();
}

// ---- the receiver ----

bool Z8530::overran(const Channel& channel) {
  return channel.overrun || (channel.fifo_count > 0 && channel.fifo[0].overrun);
}

void Z8530::accept(Channel& channel, std::uint8_t value) {
  if ((channel.wr[3] & kReceiverOn) == 0) {
    return;
  }
  const std::uint8_t trimmed = trim(value, channel.wr[3] >> 6);
  if (channel.fifo_count == kFifoDepth) {
    channel.fifo[kFifoDepth - 1] = {trimmed, true};
  } else {
    channel.fifo[channel.fifo_count] = {trimmed, false};
    ++channel.fifo_count;
  }
  if (((channel.wr[1] >> 3) & 3) == 1 && channel.first_character) {
    channel.receive_pending = true;
    channel.first_character = false;
  }
  update_receive(channel);
}

// The receive interrupt by WR1's mode: off, the first byte, every byte, or an overrun only (which the first two have
// as well).
void Z8530::update_receive(Channel& channel) {
  const int mode = (channel.wr[1] >> 3) & 3;
  const bool waiting = channel.fifo_count > 0;
  channel.receive_pending =
      mode != 0 && (overran(channel) || (mode == 2 && waiting) || (mode == 1 && waiting && channel.receive_pending));
}

void Z8530::receive(int which, std::uint8_t value, std::uint64_t now) {
  advance(now);
  Channel& channel = at(which);
  if ((channel.wr[14] & kLoopback) == 0) {
    accept(channel, value);
    if ((channel.wr[14] & kAutoEcho) != 0) {
      ++channel.sent;
      channel.last_sent = value;
    }
  }
  update();
}

std::uint8_t Z8530::read_data(int which, std::uint64_t now) {
  advance(now);
  Channel& channel = at(which);
  const std::uint8_t value = channel.fifo[0].value;
  if (channel.fifo_count > 0) {
    channel.overrun = overran(channel);
    channel.fifo[0] = channel.fifo[1];
    channel.fifo[1] = channel.fifo[2];
    --channel.fifo_count;
  }
  update_receive(channel);
  update();
  return value;
}

// ---- the external and status interrupts ----

std::uint8_t Z8530::external_bits(const Channel& channel) {
  return static_cast<std::uint8_t>((channel.zero_count ? kZeroCount : 0) | (channel.dcd ? kDcd : 0) |
                                   (channel.hunting ? kSyncHunt : 0) | (channel.cts ? kCts : 0) |
                                   (channel.underrun ? kUnderrun : 0));
}

// A change of an enabled bit interrupts, and holds RR0's external bits as they then are until the interrupt is reset.
// With the interrupt itself off they simply follow their lines.
void Z8530::external_change(Channel& channel, std::uint8_t before) {
  const std::uint8_t after = external_bits(channel);
  if (channel.held || (channel.wr[1] & kExternalEnable) == 0 ||
      ((before ^ after) & channel.wr[15] & kExternalBits) == 0) {
    return;
  }
  channel.latched = after;
  channel.held = true;
  channel.external_pending = true;
}

void Z8530::set_dcd(int which, bool active, std::uint64_t now) {
  Channel& channel = at(which);
  if (channel.dcd == active) {
    return;
  }
  advance(now);
  const std::uint8_t before = external_bits(channel);
  channel.dcd = active;
  external_change(channel, before);
  update();
}

void Z8530::set_cts(int which, bool active, std::uint64_t now) {
  Channel& channel = at(which);
  if (channel.cts == active) {
    return;
  }
  advance(now);
  const std::uint8_t before = external_bits(channel);
  channel.cts = active;
  external_change(channel, before);
  update();
}

std::uint8_t Z8530::status(const Channel& channel) {
  const std::uint8_t external = channel.held ? channel.latched : external_bits(channel);
  return static_cast<std::uint8_t>((channel.fifo_count > 0 ? kReceiveAvailable : 0) |
                                   (channel.buffer_full ? 0 : kTransmitEmpty) | external);
}

// RR1
std::uint8_t Z8530::special_status(const Channel& channel) {
  const bool all_sent = synchronous(channel.wr[4]) || (channel.shift_done == kNever && !channel.buffer_full);
  return static_cast<std::uint8_t>((all_sent ? kAllSent : 0) | kResidue | (overran(channel) ? kOverrun : 0));
}

// RR3: the interrupts waiting, channel A's in bits 5-3 and B's in 2-0, each as receive, transmit, external.
std::uint8_t Z8530::pending() const {
  unsigned bits = 0;
  for (const Channel& channel : channels_) {
    bits = (bits << 3) | (channel.receive_pending ? kReceivePending : 0) |
           (channel.transmit_pending ? kTransmitPending : 0) | (channel.external_pending ? kExternalPending : 0);
  }
  return static_cast<std::uint8_t>(bits);
}

// Those of them that ask for the processor: one in service holds off itself and everything below it.
std::uint8_t Z8530::requesting() const {
  if (in_service_ == 0) {
    return pending();
  }
  return static_cast<std::uint8_t>(pending() & ~((1u << std::bit_width(in_service_)) - 1));
}

// RR2 of channel B: the vector with the highest interrupt's code in it.
std::uint8_t Z8530::vector() const {
  constexpr std::array<unsigned, 7> kCodes{3, 1, 0, 2, 5, 4, 6}; // nothing, then RR3's bits from the lowest
  const auto highest = static_cast<std::size_t>(std::bit_width(requesting()));
  unsigned code = kCodes[highest];
  if ((highest == 6 && overran(channels_[0])) || (highest == 3 && overran(channels_[1]))) {
    ++code; // the special receive condition
  }
  if ((master_ & kStatusHigh) != 0) {
    const unsigned reversed = ((code & 1) << 2) | (code & 2) | (code >> 2);
    return static_cast<std::uint8_t>((vector_ & 0x8f) | (reversed << 4));
  }
  return static_cast<std::uint8_t>((vector_ & 0xf1) | (code << 1));
}

int Z8530::acknowledge() {
  if (!irq_) {
    return -1;
  }
  const int given = (master_ & kStatusInVector) != 0 ? vector() : vector_;
  in_service_ |= std::bit_floor(requesting());
  update();
  return (master_ & kNoVector) != 0 ? -1 : given;
}

bool Z8530::request() const {
  constexpr std::uint8_t kReceiveRequest = kRequestEnable | kRequestFunction | kReceiveOnReady;
  return std::ranges::any_of(channels_, [](const Channel& channel) {
    return (channel.wr[1] & kReceiveRequest) == kReceiveRequest && channel.fifo_count > 0;
  });
}

// ---- the registers ----

std::uint8_t Z8530::read_control(int which, std::uint64_t now) {
  advance(now);
  const Channel& channel = at(which);
  switch (const int reg = std::exchange(pointer_, std::uint8_t{0}); reg) {
  case 1:
  case 5:
    return special_status(channel);
  case 2:
  case 6:
    // B's copy has the status in it
    return which == kChannelA ? vector_ : vector();
  case 3:
  case 7:
    return which == kChannelA ? pending() : std::uint8_t{0};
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

void Z8530::write_control(int which, std::uint8_t value, std::uint64_t now) {
  advance(now);
  Channel& channel = at(which);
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

void Z8530::command(Channel& channel, std::uint8_t value) {
  switch ((value >> 3) & 7) {
  case 2: { // reset the external and status interrupts: the bits follow their lines again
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
  case 4: // interrupt on the next byte received
    channel.first_character = true;
    break;
  case 5:
    channel.transmit_pending = false;
    break;
  case 6: // error reset
    channel.overrun = false;
    channel.fifo[0].overrun = false;
    update_receive(channel);
    break;
  case 7: // the highest interrupt in service is done with
    in_service_ ^= std::bit_floor(in_service_);
    break;
  default: // nothing, point high, and send abort
    break;
  }
  if ((value >> 6) == 3) {
    channel.underrun = false; // the transmit underrun latch
  }
}

void Z8530::write_register(Channel& channel, int reg, std::uint8_t value, std::uint64_t now) {
  if (reg == 2) {
    vector_ = value;
    return;
  }
  if (reg == 9) {
    write_master(value, now);
    return;
  }
  const std::uint8_t before = external_bits(channel);
  channel.wr[static_cast<std::size_t>(reg)] = value;
  switch (reg) {
  case 1:
    if ((value & kExternalEnable) == 0) {
      channel.external_pending = false;
      channel.held = false;
    }
    if ((value & kTransmitEnable) == 0) {
      channel.transmit_pending = false;
    }
    update_receive(channel);
    break;
  case 3:
    if ((value & kEnterHunt) != 0 && synchronous(channel.wr[4])) {
      channel.hunting = true; // and stays so: no flag ever comes down the line
    }
    if ((value & kReceiverOn) == 0) {
      channel.fifo_count = 0;
      update_receive(channel);
    }
    break;
  case 5:
    load_shifter(channel, now);
    break;
  case 12:
  case 13:
  case 14:
  case 15:
    restart_zero_count(channel, now);
    load_shifter(channel, now); // the transmitter's clock may just have come on
    break;
  default:
    break;
  }
  external_change(channel, before);
}

// WR9 is both channels'. A reset by it leaves the interrupt bits as they are written with it.
void Z8530::write_master(std::uint8_t value, std::uint64_t now) {
  const int resets = value >> 6;
  if (resets == 3) {
    reset(now);
  } else if (resets != 0) {
    reset_channel(resets == 2 ? kChannelA : kChannelB, false, now);
  }
  master_ = static_cast<std::uint8_t>(value & 0x3f);
}

void Z8530::sync_state(emu::StateArchive& archive) {
  archive.section("Z8530", 2, [&] {
    for (Channel& channel : channels_) {
      archive.sync_array("Registers", std::span(channel.wr));
      for (Received& received : channel.fifo) {
        archive.sync("Received", received.value);
        archive.sync("ReceivedOverrun", received.overrun);
      }
      archive.sync("FifoCount", channel.fifo_count);
      archive.sync("Overrun", channel.overrun);
      archive.sync("FirstCharacter", channel.first_character);
      archive.sync("Buffer", channel.buffer);
      archive.sync("Shifter", channel.shifter);
      archive.sync("BufferFull", channel.buffer_full);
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
      if (archive.is_reading() && channel.fifo_count > kFifoDepth) {
        throw emu::StateError("Z8530 receive FIFO out of range");
      }
    }
    archive.sync("Pointer", pointer_);
    archive.sync("Vector", vector_);
    archive.sync("Master", master_);
    archive.sync("InService", in_service_);
  });
  if (archive.is_reading()) {
    update();
  }
}

} // namespace vitrine::devices
