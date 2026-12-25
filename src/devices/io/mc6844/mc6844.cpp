// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/mc6844/mc6844.h"

#include <string>

namespace vitrine::devices {

void Mc6844::reset() {
  // The addresses and counts are kept.
  for (Channel& channel : channels_) {
    channel.control = 0;
  }
  priority_ = 0;
  interrupts_ = 0;
  chain_ = 0;
}

int Mc6844::ended() const {
  int bits = 0;
  for (int channel = 0; channel < kChannels; ++channel) {
    if ((at(channel).control & kEnd) != 0) {
      bits |= 1 << channel;
    }
  }
  return bits;
}

void Mc6844::write(int reg, std::uint8_t value) {
  reg &= 0x1F;
  if (reg < kControls) {
    Channel& channel = at(reg >> 2);
    std::uint16_t& word = (reg & 2) != 0 ? channel.count : channel.address;
    word = static_cast<std::uint16_t>((reg & 1) != 0 ? (word & 0xFF00) | value : (word & 0x00FF) | (value << 8));
    return;
  }
  switch (reg) {
  case kPriority:
    priority_ = value;
    break;
  case kInterrupts:
    interrupts_ = value & 0x0F;
    break;
  case kChain:
    chain_ = value & 0x0F;
    break;
  default:
    if (reg < kPriority) {
      Channel& channel = at(reg - kControls);
      channel.control = static_cast<std::uint8_t>((channel.control & ~kWritable) | (value & kWritable));
    }
    break;
  }
}

std::uint8_t Mc6844::peek(int reg) const {
  reg &= 0x1F;
  if (reg < kControls) {
    const Channel& channel = at(reg >> 2);
    const std::uint16_t word = (reg & 2) != 0 ? channel.count : channel.address;
    return static_cast<std::uint8_t>((reg & 1) != 0 ? word & 0xFF : word >> 8);
  }
  switch (reg) {
  case kPriority:
    return priority_;
  case kInterrupts:
    return static_cast<std::uint8_t>(interrupts_ | (interrupt() ? kRequest : 0));
  case kChain:
    return chain_;
  default:
    return reg < kPriority ? at(reg - kControls).control : 0;
  }
}

std::uint8_t Mc6844::read(int reg) {
  const std::uint8_t value = peek(reg);
  reg &= 0x1F;
  if (reg >= kControls && reg < kPriority) {
    Channel& channel = at(reg - kControls);
    channel.control = static_cast<std::uint8_t>(channel.control & ~kEnd);
  }
  return value;
}

bool Mc6844::wants(int channel) const { return ((priority_ >> (channel & 3)) & 1) != 0 && at(channel).count != 0; }

void Mc6844::moved(int number) {
  Channel& channel = at(number);
  channel.address =
      static_cast<std::uint16_t>((channel.control & kDown) != 0 ? channel.address - 1 : channel.address + 1);
  --channel.count;
  if (channel.count == 0) {
    channel.control = static_cast<std::uint8_t>((channel.control & ~kBusy) | kEnd);
  } else {
    channel.control |= kBusy;
  }
}

void Mc6844::sync_state(emu::StateArchive& archive) {
  archive.section("mc6844", 1, [&] {
    for (int number = 0; number < kChannels; ++number) {
      Channel& channel = at(number);
      const std::string name = "channel" + std::to_string(number);
      archive.sync(name + "_address", channel.address);
      archive.sync(name + "_count", channel.count);
      archive.sync(name + "_control", channel.control);
    }
    archive.sync("priority", priority_);
    archive.sync("interrupts", interrupts_);
    archive.sync("chain", chain_);
  });
}

} // namespace vitrine::devices
