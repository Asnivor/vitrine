// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/z8530/z8530.h"

namespace vitrine::devices {
namespace {

// RR0
constexpr std::uint8_t kReceiveAvailable = 0x01;
constexpr std::uint8_t kTransmitEmpty = 0x04;
constexpr std::uint8_t kDcd = 0x08;
constexpr std::uint8_t kCts = 0x20;
constexpr std::uint8_t kModemBits = kDcd | kCts;
// RR1
constexpr std::uint8_t kAllSent = 0x01;
constexpr std::uint8_t kReceiveOverrun = 0x20;
// WR1
constexpr std::uint8_t kExternalEnable = 0x01;
constexpr std::uint8_t kTransmitEnable = 0x02;
// WR9
constexpr std::uint8_t kVectorIncludesStatus = 0x01;
constexpr std::uint8_t kNoVector = 0x02;
constexpr std::uint8_t kMasterEnable = 0x08;
constexpr std::uint8_t kStatusHigh = 0x10;

} // namespace

void Z8530::reset() {
  reset_channel(kChannelA);
  reset_channel(kChannelB);
  vector_base_ = 0;
  master_control_ = 0;
  pending_ = 0;
  in_service_ = 0;
}

void Z8530::reset_channel(int index) {
  Channel& channel = channels_[static_cast<std::size_t>(index)];
  const auto modem = static_cast<std::uint8_t>(channel.status & kModemBits);
  channel = Channel{};
  channel.status = static_cast<std::uint8_t>(0x44 | modem);
  channel.wr[4] = 0x04;
  channel.wr[11] = 0x08;
  channel.wr[15] = 0xF8;
  channel.errors = kAllSent | 0x06;
  const int shift = index == kChannelA ? 0 : 3;
  pending_ &= static_cast<std::uint8_t>(~(7 << shift));
  in_service_ &= static_cast<std::uint8_t>(~(7 << shift));
}

int Z8530::character_clocks(const Channel& channel) const {
  static constexpr std::array<int, 4> kMultiplier{1, 16, 32, 64};
  static constexpr std::array<int, 4> kBits{5, 7, 6, 8};
  const int divisor = (channel.wr[13] << 8 | channel.wr[12]) + 2;
  const int stop_halves = (channel.wr[4] >> 2 & 3) + 1;
  const int bits = 1 + kBits[static_cast<std::size_t>(channel.wr[5] >> 5 & 3)] + (channel.wr[4] & 1);
  const int bit_clocks = 2 * divisor * kMultiplier[static_cast<std::size_t>(channel.wr[4] >> 6)];
  return bits * bit_clocks + stop_halves * bit_clocks / 2;
}

void Z8530::advance(int clocks) {
  for (int index = 0; index < 2; ++index) {
    Channel& channel = channels_[static_cast<std::size_t>(index)];
    if (channel.transmit_clocks == 0) {
      continue;
    }
    channel.transmit_clocks -= clocks;
    if (channel.transmit_clocks > 0) {
      continue;
    }
    if (channel.transmit_waiting) {
      channel.transmit_waiting = false;
      channel.status |= kTransmitEmpty;
      channel.transmit_clocks += character_clocks(channel);
      if (channel.transmit_clocks < 1) {
        channel.transmit_clocks = 1;
      }
      if ((channel.wr[1] & kTransmitEnable) != 0) {
        pending_ |= static_cast<std::uint8_t>(1 << (index == kChannelA ? kTransmitA : kTransmitB));
      }
    } else {
      channel.transmit_clocks = 0;
      channel.errors |= kAllSent;
    }
  }
}

int Z8530::next_event() const {
  int result = INT_MAX;
  for (const Channel& channel : channels_) {
    if (channel.transmit_clocks > 0 && channel.transmit_clocks < result) {
      result = channel.transmit_clocks;
    }
  }
  return result;
}

std::uint8_t Z8530::vector(int source) const {
  if ((master_control_ & kVectorIncludesStatus) == 0) {
    return vector_base_;
  }
  // V3-V1: the channel, then transmit, external, receive, special receive.
  static constexpr std::array<std::uint8_t, kSources> kCodes{6, 4, 5, 2, 0, 1};
  int code = source < 0 ? 3 : kCodes[static_cast<std::size_t>(source)];
  if ((source == kReceiveA || source == kReceiveB) &&
      (channels_[source == kReceiveA ? 0 : 1].errors & kReceiveOverrun) != 0) {
    ++code;
  }
  if ((master_control_ & kStatusHigh) != 0) {
    const int reversed = (code & 1) << 2 | (code & 2) | (code & 4) >> 2;
    return static_cast<std::uint8_t>((vector_base_ & 0x8F) | reversed << 4);
  }
  return static_cast<std::uint8_t>((vector_base_ & 0xF1) | code << 1);
}

std::uint8_t Z8530::read_control(int index) {
  Channel& channel = channels_[static_cast<std::size_t>(index)];
  const int reg = channel.pointer;
  channel.pointer = 0;
  switch (reg) {
  case 0:
  case 4: {
    const std::uint8_t status = channel.latched ? channel.latched_status : channel.status;
    const std::uint8_t live = channel.status & kTransmitEmpty;
    return static_cast<std::uint8_t>((status & ~(kTransmitEmpty | kReceiveAvailable)) | live |
                                     (channel.fifo_count != 0 ? kReceiveAvailable : 0));
  }
  case 1:
  case 5: return channel.errors;
  case 2:
  case 6: return index == kChannelA ? vector_base_ : vector(highest_pending());
  case 3:
  case 7: {
    if (index != kChannelA) {
      return 0;
    }
    // Bits 5-0: receive, transmit and external of A, then of B.
    std::uint8_t result = 0;
    for (int source = 0; source < kSources; ++source) {
      if ((pending_ & (1 << source)) != 0) {
        result |= static_cast<std::uint8_t>(0x20 >> source);
      }
    }
    return result;
  }
  case 8: return read_data(index);
  case 12: return channel.wr[12];
  case 9:
  case 13: return channel.wr[13];
  case 11:
  case 15: return channel.wr[15] & 0xFA;
  default: return 0;
  }
}

void Z8530::write_control(int index, std::uint8_t value) {
  Channel& channel = channels_[static_cast<std::size_t>(index)];
  const int reg = channel.pointer;
  const int shift = index == kChannelA ? 0 : 3;
  channel.pointer = 0;
  if (reg == 0) {
    channel.pointer = value & 7;
    switch (value >> 3 & 7) {
    case 1: channel.pointer |= 8; break;
    case 2:
      channel.latched = false;
      pending_ &= static_cast<std::uint8_t>(~(1 << (kExternalA + shift)));
      break;
    case 4: channel.first_armed = true; break;
    case 5: pending_ &= static_cast<std::uint8_t>(~(1 << (kTransmitA + shift))); break;
    case 6:
      channel.errors &= static_cast<std::uint8_t>(~kReceiveOverrun);
      update_receive(index);
      break;
    case 7:
      // The highest source in service.
      in_service_ &= static_cast<std::uint8_t>(in_service_ - 1);
      break;
    default: break;
    }
    return;
  }
  channel.wr[static_cast<std::size_t>(reg)] = value;
  switch (reg) {
  case 1:
    if ((value & kTransmitEnable) == 0) {
      pending_ &= static_cast<std::uint8_t>(~(1 << (kTransmitA + shift)));
    }
    if ((value & kExternalEnable) == 0) {
      pending_ &= static_cast<std::uint8_t>(~(1 << (kExternalA + shift)));
    }
    channel.first_armed = true;
    update_receive(index);
    break;
  case 2: vector_base_ = value; break;
  case 3:
    if ((value & 1) == 0) {
      channel.fifo_count = 0;
      update_receive(index);
    }
    break;
  case 8: write_data(index, value); break;
  case 9:
    master_control_ = value & 0x3F;
    if ((value & 0xC0) == 0xC0) {
      reset();
      master_control_ = value & 0x1C;
    } else if ((value & 0x80) != 0) {
      reset_channel(kChannelA);
    } else if ((value & 0x40) != 0) {
      reset_channel(kChannelB);
    }
    break;
  default: break;
  }
}

std::uint8_t Z8530::read_data(int index) {
  Channel& channel = channels_[static_cast<std::size_t>(index)];
  const std::uint8_t value = channel.fifo[0];
  if (channel.fifo_count != 0) {
    channel.fifo[0] = channel.fifo[1];
    channel.fifo[1] = channel.fifo[2];
    --channel.fifo_count;
  }
  update_receive(index);
  return value;
}

void Z8530::write_data(int index, std::uint8_t) {
  Channel& channel = channels_[static_cast<std::size_t>(index)];
  pending_ &= static_cast<std::uint8_t>(~(1 << (index == kChannelA ? kTransmitA : kTransmitB)));
  channel.errors &= static_cast<std::uint8_t>(~kAllSent);
  channel.status &= static_cast<std::uint8_t>(~kTransmitEmpty);
  if ((channel.wr[5] & 0x08) == 0) {
    return;
  }
  channel.transmit_waiting = true;
  if (channel.transmit_clocks == 0) {
    // The byte moves on to the empty shift register within a bit or so.
    channel.transmit_clocks = 1;
  }
}

void Z8530::receive(int index, std::uint8_t value) {
  Channel& channel = channels_[static_cast<std::size_t>(index)];
  if ((channel.wr[3] & 1) == 0) {
    return;
  }
  if (channel.fifo_count == channel.fifo.size()) {
    channel.fifo[2] = value;
    channel.errors |= kReceiveOverrun;
  } else {
    channel.fifo[channel.fifo_count] = value;
    ++channel.fifo_count;
  }
  update_receive(index);
}

void Z8530::update_receive(int index) {
  Channel& channel = channels_[static_cast<std::size_t>(index)];
  const auto mask = static_cast<std::uint8_t>(1 << (index == kChannelA ? kReceiveA : kReceiveB));
  const int mode = channel.wr[1] >> 3 & 3;
  const bool special = (channel.errors & kReceiveOverrun) != 0;
  const bool available = channel.fifo_count != 0;
  bool request = false;
  if (mode == 1) {
    request = (available && channel.first_armed) || special;
    if (available) {
      channel.first_armed = false;
    }
    request = request || ((pending_ & mask) != 0 && available);
  } else if (mode == 2) {
    request = available || special;
  } else if (mode == 3) {
    request = special;
  }
  pending_ = static_cast<std::uint8_t>(request ? pending_ | mask : pending_ & ~mask);
}

void Z8530::external_change(int index, std::uint8_t mask) {
  Channel& channel = channels_[static_cast<std::size_t>(index)];
  if ((channel.wr[1] & kExternalEnable) == 0 || (channel.wr[15] & mask) == 0) {
    return;
  }
  if (!channel.latched) {
    channel.latched = true;
    channel.latched_status = channel.status;
  }
  pending_ |= static_cast<std::uint8_t>(1 << (index == kChannelA ? kExternalA : kExternalB));
}

void Z8530::set_modem(int index, std::uint8_t bit, bool asserted) {
  Channel& channel = channels_[static_cast<std::size_t>(index)];
  if (((channel.status & bit) != 0) == asserted) {
    return;
  }
  channel.status ^= bit;
  external_change(index, bit);
}

void Z8530::set_cts(int channel, bool asserted) { set_modem(channel, kCts, asserted); }

void Z8530::set_dcd(int channel, bool asserted) { set_modem(channel, kDcd, asserted); }

bool Z8530::rts(int channel) const { return (channels_[static_cast<std::size_t>(channel)].wr[5] & 0x02) != 0; }

bool Z8530::dtr(int channel) const { return (channels_[static_cast<std::size_t>(channel)].wr[5] & 0x80) != 0; }

int Z8530::highest_pending() const {
  for (int source = 0; source < kSources; ++source) {
    // A source in service holds off itself and everything below it.
    if ((in_service_ & (1 << source)) != 0) {
      return -1;
    }
    if ((pending_ & (1 << source)) != 0) {
      return source;
    }
  }
  return -1;
}

bool Z8530::irq() const { return (master_control_ & kMasterEnable) != 0 && highest_pending() >= 0; }

int Z8530::acknowledge() {
  if (!irq()) {
    return -1;
  }
  const int source = highest_pending();
  const int result = (master_control_ & kNoVector) != 0 ? -1 : vector(source);
  in_service_ |= static_cast<std::uint8_t>(1 << source);
  return result;
}

void Z8530::sync_state(emu::StateArchive& archive) {
  archive.section("z8530", 1, [&] {
    for (Channel& channel : channels_) {
      archive.sync_array("wr", std::span(channel.wr));
      archive.sync_array("fifo", std::span(channel.fifo));
      archive.sync("fifo_count", channel.fifo_count);
      archive.sync("status", channel.status);
      archive.sync("latched_status", channel.latched_status);
      archive.sync("errors", channel.errors);
      archive.sync("pointer", channel.pointer);
      archive.sync("latched", channel.latched);
      archive.sync("first_armed", channel.first_armed);
      archive.sync("transmit_clocks", channel.transmit_clocks);
      archive.sync("transmit_waiting", channel.transmit_waiting);
    }
    archive.sync("vector_base", vector_base_);
    archive.sync("master_control", master_control_);
    archive.sync("pending", pending_);
    archive.sync("in_service", in_service_);
  });
}

} // namespace vitrine::devices
