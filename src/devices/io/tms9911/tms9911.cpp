// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/tms9911/tms9911.h"

#include <algorithm>
#include <string>

namespace vitrine::devices {

void Tms9911::reset() { *this = Tms9911{}; }

void Tms9911::write(int bit, bool level) {
  constexpr int kAddressBits = 16;
  Channel& channel = selected();
  if (bit < kAddressBits) {
    std::uint16_t& value = channel.at_address ? channel.address : channel.last;
    const int mask = 1 << bit;
    value = static_cast<std::uint16_t>(level ? value | mask : value & ~mask);
    return;
  }
  switch (bit) {
  case 16: channel.at_address = level; break;
  case 17:
    channel.enabled = level;
    channel.active = channel.active && level;
    break;
  case 18: channel.carry_on = level; break;
  case 19: channel.from_memory = level; break;
  case 20: channel.words = level; break;
  case 21: channel.complete = channel.complete && level; break;
  case 22: channel.interrupts = level; break;
  case 24: selected_ = previous_; break;
  case 25:
    previous_ = selected_;
    selected_ = level ? 1 : 0;
    break;
  case 30: chained_ = level; break;
  case 31: reset(); break;
  default: break;
  }
}

bool Tms9911::read(int bit) const {
  constexpr int kAddressBits = 16;
  const Channel& channel = selected();
  if (bit < kAddressBits) {
    return ((channel.at_address ? channel.address : channel.last) >> bit & 1) != 0;
  }
  switch (bit) {
  case 16: return channel.at_address;
  case 17: return channel.enabled;
  case 18: return channel.carry_on;
  case 19: return channel.from_memory;
  case 20: return channel.words;
  case 21: return channel.complete;
  case 22: return channel.interrupts;
  case 23: return channel.active;
  case 25: return selected_ != 0;
  case 26: return channels_[0].complete;
  case 27: return channels_[1].complete;
  case 30: return chained_;
  case 31: return true; // there is one
  default: return false;
  }
}

std::optional<Tms9911::Transfer> Tms9911::request(int channel) {
  // Chained, the first channel's requests go on to the second once the first is through.
  const std::size_t index = chained_ && !channels_[0].enabled ? 1 : static_cast<std::size_t>(channel);
  Channel& used = channels_[index];
  if (!used.enabled) {
    return std::nullopt;
  }
  used.active = true;
  const Transfer transfer{used.address, used.from_memory};
  used.address = static_cast<std::uint16_t>(used.address + (used.words ? 2 : 1));
  if (used.address == used.last) {
    used.complete = true;
    if (!used.carry_on) {
      used.enabled = false;
      used.active = false;
    }
  }
  return transfer;
}

bool Tms9911::interrupt() const {
  return std::ranges::any_of(channels_, [](const Channel& channel) { return channel.complete && channel.interrupts; });
}

void Tms9911::sync_state(emu::StateArchive& archive) {
  archive.section("tms9911", 1, [&] {
    archive.sync("selected", selected_);
    archive.sync("previous", previous_);
    archive.sync("chained", chained_);
    for (std::size_t index = 0; index < channels_.size(); ++index) {
      Channel& channel = channels_[index];
      const std::string name = "channel" + std::to_string(index) + "_";
      archive.sync(name + "address", channel.address);
      archive.sync(name + "last", channel.last);
      archive.sync(name + "at_address", channel.at_address);
      archive.sync(name + "enabled", channel.enabled);
      archive.sync(name + "carry_on", channel.carry_on);
      archive.sync(name + "from_memory", channel.from_memory);
      archive.sync(name + "words", channel.words);
      archive.sync(name + "complete", channel.complete);
      archive.sync(name + "interrupts", channel.interrupts);
      archive.sync(name + "active", channel.active);
    }
  });
}

} // namespace vitrine::devices
