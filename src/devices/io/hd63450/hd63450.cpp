// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/hd63450/hd63450.h"

namespace vitrine::devices {
namespace {

std::uint8_t byte_of(std::uint32_t value, int index) {
  return static_cast<std::uint8_t>(value >> (8 * (3 - index)));
}

void set_byte(std::uint32_t& value, int index, std::uint8_t byte) {
  const int shift = 8 * (3 - index);
  value = (value & ~(0xFFu << shift)) | (static_cast<std::uint32_t>(byte) << shift);
}

void set_byte(std::uint16_t& value, int index, std::uint8_t byte) {
  value = static_cast<std::uint16_t>(index == 0 ? (value & 0x00FF) | (byte << 8) : (value & 0xFF00) | byte);
}

} // namespace

void Hd63450::reset() {
  for (Channel& channel : channels_) {
    const bool request = channel.request;
    const auto pcl = static_cast<std::uint8_t>(channel.csr & kPclState);
    channel = Channel{};
    channel.request = request;
    channel.csr = pcl;
  }
  general_ = 0;
  active_channels_ = 0;
  last_ = 3;
}

std::uint32_t Hd63450::step(int control, std::uint32_t amount) {
  return control == 1 ? amount : control == 2 ? 0u - amount : 0u;
}

std::uint8_t Hd63450::read(int address) const {
  const Channel& channel = channels_[static_cast<std::size_t>((address >> 6) & 3)];
  const int reg = address & 0x3F;
  switch (reg) {
  case 0x00: return channel.csr;
  case 0x01: return channel.cer;
  case 0x04: return channel.dcr;
  case 0x05: return channel.ocr;
  case 0x06: return channel.scr;
  case 0x07: return channel.ccr;
  case 0x0A: return static_cast<std::uint8_t>(channel.mtc >> 8);
  case 0x0B: return static_cast<std::uint8_t>(channel.mtc);
  case 0x0C:
  case 0x0D:
  case 0x0E:
  case 0x0F: return byte_of(channel.mar, reg - 0x0C);
  case 0x14:
  case 0x15:
  case 0x16:
  case 0x17: return byte_of(channel.dar, reg - 0x14);
  case 0x1A: return static_cast<std::uint8_t>(channel.btc >> 8);
  case 0x1B: return static_cast<std::uint8_t>(channel.btc);
  case 0x1C:
  case 0x1D:
  case 0x1E:
  case 0x1F: return byte_of(channel.bar, reg - 0x1C);
  case 0x25: return channel.niv;
  case 0x27: return channel.eiv;
  case 0x29: return channel.mfc;
  case 0x2D: return channel.cpr;
  case 0x31: return channel.dfc;
  case 0x39: return channel.bfc;
  case 0x3F: return (address >> 6) == 3 ? general_ : 0xFF;
  default: return 0xFF;
  }
}

void Hd63450::write(int address, std::uint8_t value) {
  Channel& channel = channels_[static_cast<std::size_t>((address >> 6) & 3)];
  const int reg = address & 0x3F;
  // The registers a running channel is using may not be written.
  const bool in_use = (reg >= 0x04 && reg <= 0x06) || (reg >= 0x0A && reg <= 0x17) || reg == 0x29 || reg == 0x31;
  if (in_use && (channel.csr & kActive) != 0) {
    fail(channel, kTiming);
    return;
  }
  switch (reg) {
  case 0x00:
    channel.csr &= static_cast<std::uint8_t>(~(value & 0xF6));
    if ((value & kError) != 0) {
      channel.cer = 0;
    }
    break;
  case 0x04: channel.dcr = value & 0xFB; break;
  case 0x05: channel.ocr = value; break;
  case 0x06: channel.scr = value & 0x0F; break;
  case 0x07:
    channel.ccr = value & (kContinue | kHalt | kInterrupt);
    if ((value & kAbort) != 0) {
      if ((channel.csr & kActive) != 0) {
        fail(channel, kSoftwareAbort);
      }
      break;
    }
    if ((value & kStart) != 0) {
      start(channel);
    } else if ((value & kContinue) != 0 && ((channel.csr & kActive) == 0 || (channel.csr & kBlockComplete) != 0)) {
      fail(channel, kTiming);
    }
    break;
  case 0x0A:
  case 0x0B: set_byte(channel.mtc, reg - 0x0A, value); break;
  case 0x0C:
  case 0x0D:
  case 0x0E:
  case 0x0F: set_byte(channel.mar, reg - 0x0C, value); break;
  case 0x14:
  case 0x15:
  case 0x16:
  case 0x17: set_byte(channel.dar, reg - 0x14, value); break;
  case 0x1A:
  case 0x1B: set_byte(channel.btc, reg - 0x1A, value); break;
  case 0x1C:
  case 0x1D:
  case 0x1E:
  case 0x1F: set_byte(channel.bar, reg - 0x1C, value); break;
  case 0x25: channel.niv = value; break;
  case 0x27: channel.eiv = value; break;
  case 0x29: channel.mfc = value & 7; break;
  case 0x2D: channel.cpr = value & 3; break;
  case 0x31: channel.dfc = value & 7; break;
  case 0x39: channel.bfc = value & 7; break;
  case 0x3F:
    if ((address >> 6) == 3) {
      general_ = value & 0x0F;
    }
    break;
  default: break;
  }
}

void Hd63450::start(Channel& channel) {
  if ((channel.csr & (kComplete | kBlockComplete | kDeviceTermination | kError | kActive)) != 0) {
    fail(channel, kTiming);
    return;
  }
  const int chain = (channel.ocr >> 2) & 3;
  const int size = (channel.ocr >> 4) & 3;
  const bool external = (channel.ocr & 2) != 0;
  const bool wide_port = (channel.dcr & 0x08) != 0;
  const bool single_address = (channel.dcr & 0x20) != 0;
  if (chain == 1 || (chain != 0 && (channel.ccr & kContinue) != 0) || (channel.dcr & 0xC0) == 0x40 ||
      (channel.scr & 0x0C) == 0x0C || (channel.scr & 0x03) == 0x03 || (size == 3 && wide_port) ||
      (!single_address && external && wide_port && size == 0)) {
    fail(channel, kConfiguration);
    return;
  }
  if (chain == 0 && channel.mtc == 0) {
    fail(channel, kCountMemory);
    return;
  }
  if (chain == 2 && channel.btc == 0) {
    fail(channel, kCountBase);
    return;
  }
  channel.csr |= kActive;
  channel.first = true;
  channel.load_block = chain != 0;
  update_active();
}

void Hd63450::fail(Channel& channel, ErrorCode code) {
  channel.csr = static_cast<std::uint8_t>((channel.csr & ~kActive) | kComplete | kError);
  channel.cer = code;
  channel.ccr &= kInterrupt;
  update_active();
}

void Hd63450::update_active() {
  active_channels_ = 0;
  for (std::size_t i = 0; i < channels_.size(); ++i) {
    if ((channels_[i].csr & kActive) != 0) {
      active_channels_ |= static_cast<std::uint8_t>(1 << i);
    }
  }
}

bool Hd63450::ready(const Channel& channel, std::int64_t clock) const {
  if ((channel.csr & kActive) == 0 || (channel.ccr & kHalt) != 0) {
    return false;
  }
  switch (channel.ocr & 3) {
  case 0: {
    // The general control register's burst of 2^(BT+4) clocks in every 2^(BT+BR+5).
    const int burst = ((general_ >> 2) & 3) + 4;
    const int interval = burst + (general_ & 3) + 1;
    return (clock & ((std::int64_t{1} << interval) - 1)) < (std::int64_t{1} << burst);
  }
  case 1: return true;
  case 2: return channel.request;
  default: return channel.first || channel.request;
  }
}

int Hd63450::choose(std::int64_t clock) const {
  int best = -1;
  // Channels of equal priority take turns.
  for (int offset = 1; offset <= kChannels; ++offset) {
    const int index = (last_ + offset) & 3;
    const Channel& channel = channels_[static_cast<std::size_t>(index)];
    if (ready(channel, clock) && (best < 0 || channel.cpr < channels_[static_cast<std::size_t>(best)].cpr)) {
      best = index;
    }
  }
  return best;
}

void Hd63450::set_request(int channel, bool asserted) {
  channels_[static_cast<std::size_t>(channel)].request = asserted;
}

void Hd63450::set_pcl(int index, bool high) {
  Channel& channel = channels_[static_cast<std::size_t>(index)];
  if (!high && (channel.csr & kPclState) != 0) {
    channel.csr |= kPclTransition;
  }
  channel.csr = static_cast<std::uint8_t>((channel.csr & ~kPclState) | (high ? kPclState : 0));
}

bool Hd63450::interrupting(const Channel& channel) {
  if ((channel.ccr & kInterrupt) == 0) {
    return false;
  }
  const bool pcl_interrupt = (channel.dcr & 7) == 1 && (channel.csr & kPclTransition) != 0;
  return pcl_interrupt || (channel.csr & (kComplete | kBlockComplete | kDeviceTermination | kError)) != 0;
}

bool Hd63450::irq() const { return acknowledge() >= 0; }

int Hd63450::acknowledge() const {
  const Channel* best = nullptr;
  for (const Channel& channel : channels_) {
    if (interrupting(channel) && (best == nullptr || channel.cpr < best->cpr)) {
      best = &channel;
    }
  }
  if (best == nullptr) {
    return -1;
  }
  return (best->csr & kError) != 0 ? best->eiv : best->niv;
}

void Hd63450::sync_state(emu::StateArchive& archive) {
  archive.section("hd63450", 1, [&] {
    for (Channel& channel : channels_) {
      archive.sync("csr", channel.csr);
      archive.sync("cer", channel.cer);
      archive.sync("dcr", channel.dcr);
      archive.sync("ocr", channel.ocr);
      archive.sync("scr", channel.scr);
      archive.sync("ccr", channel.ccr);
      archive.sync("mtc", channel.mtc);
      archive.sync("mar", channel.mar);
      archive.sync("dar", channel.dar);
      archive.sync("btc", channel.btc);
      archive.sync("bar", channel.bar);
      archive.sync("niv", channel.niv);
      archive.sync("eiv", channel.eiv);
      archive.sync("mfc", channel.mfc);
      archive.sync("cpr", channel.cpr);
      archive.sync("dfc", channel.dfc);
      archive.sync("bfc", channel.bfc);
      archive.sync("request", channel.request);
      archive.sync("first", channel.first);
      archive.sync("load_block", channel.load_block);
    }
    archive.sync("general", general_);
    archive.sync("active_channels", active_channels_);
    archive.sync("last", last_);
  });
}

} // namespace vitrine::devices
