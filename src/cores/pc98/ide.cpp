// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pc98/ide.h"

#include <algorithm>

namespace vitrine::cores::pc98 {

void Ide::reset(std::int64_t time) {
  for (devices::IdeChannel& channel : channels_) {
    channel.reset(time);
  }
  banks_.fill(0);
  ram_connected_ = false;
}

void Ide::run_to(std::int64_t time) {
  for (devices::IdeChannel& channel : channels_) {
    channel.run_to(time);
  }
}

std::int64_t Ide::next_event() const { return std::min(channels_[0].next_event(), channels_[1].next_event()); }

bool Ide::interrupt() const { return channels_[0].interrupt() || (cables_ > 1 && channels_[1].interrupt()); }

bool Ide::active() const { return channels_[0].active() || channels_[1].active(); }

std::uint8_t Ide::read(int port, std::int64_t time) {
  run_to(time);
  switch (port) {
  case 0x430:
  case 0x432:
    return banks_[static_cast<std::size_t>(port >> 1 & 1)];
  case 0x433: // whether the second cable has a drive
  case 0x435:
    return 0;
  case 0x1E8E:
    return ram_connected_ ? 0x81 : 0x80;
  default:
    break;
  }
  devices::IdeChannel* channel = selected();
  if (channel == nullptr || (port & 1) != 0) {
    return 0xFF;
  }
  if (port >= 0x740) {
    return port == 0x74C ? channel->alternate_status() : 0xFF;
  }
  const int reg = port >> 1 & 7;
  return reg == 0 ? static_cast<std::uint8_t>(channel->read_data(time)) : channel->read(reg);
}

void Ide::write(int port, std::uint8_t value, std::int64_t time) {
  run_to(time);
  switch (port) {
  case 0x430:
  case 0x432:
    // Bits 4 to 6 set something else up, and leave the cable alone: the PC-9821Ce2 writes 11 and 21 once as it starts,
    // and then looks for a drive on the first cable.
    if ((value & 0xF0) == 0) {
      banks_[static_cast<std::size_t>(port >> 1 & 1)] = value & 1;
    }
    return;
  case 0x433:
  case 0x435:
    return;
  case 0x1E8E:
    if ((value & 0x7E) == 0) {
      ram_connected_ = value == 0x81;
    }
    return;
  default:
    break;
  }
  devices::IdeChannel* channel = selected();
  if (channel == nullptr || (port & 1) != 0) {
    return;
  }
  if (port >= 0x740) {
    if (port == 0x74C) {
      channel->write_control(value, time);
    }
    return;
  }
  const int reg = port >> 1 & 7;
  if (reg != 0) {
    channel->write(reg, value, time);
  }
}

std::uint16_t Ide::read_data(std::int64_t time) {
  run_to(time);
  devices::IdeChannel* channel = selected();
  return channel != nullptr ? channel->read_data(time) : std::uint16_t{0xFFFF};
}

void Ide::write_data(std::uint16_t value, std::int64_t time) {
  run_to(time);
  if (devices::IdeChannel* channel = selected()) {
    channel->write_data(value, time);
  }
}

void Ide::sync_state(emu::StateArchive& archive) {
  archive.section("ide", 1, [&] {
    for (devices::IdeChannel& channel : channels_) {
      channel.sync_state(archive);
    }
    archive.sync_array("banks", std::span(banks_));
    archive.sync("ram_connected", ram_connected_);
    archive.sync_array("ram", std::span(ram_));
  });
}

} // namespace vitrine::cores::pc98
