// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder, Carl
// Derived from: MAME @ db241df3f0 src/devices/machine/i8257.cpp and i8257.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.

#include "devices/io/i8257/i8257.h"

#include <string>

namespace vitrine::devices {

void I8257::reset() {
  state_ = State::Si;
  transfer_mode_ = 0;
  status_ = 0;
  msb_ = false;
  current_channel_ = -1;
  last_channel_ = 3;
  request_ = 0;
  temp_ = 0;
  ready_ = true;
  hack_ = false;
  tc_ = false;
  hreq_ = false;
  channels_.fill(Channel{});
  host_.dma_hrq(false);
  host_.dma_tc(false);
  set_dack();
}

void I8257::set_dreq(int channel, bool state) {
  if (channel < 0 || channel > 3) {
    return;
  }
  if (state) {
    request_ |= static_cast<std::uint8_t>(1 << channel);
  } else {
    request_ = static_cast<std::uint8_t>(request_ & ~(1 << channel));
  }
}

void I8257::set_hreq(bool state) {
  if (hreq_ == state) {
    return;
  }
  hreq_ = state;
  host_.dma_hrq(state);
}

void I8257::set_tc(bool state) {
  if (tc_ == state) {
    return;
  }
  tc_ = state;
  host_.dma_tc(state);
}

void I8257::set_dack() {
  for (int channel = 0; channel < 4; ++channel) {
    host_.dma_dack(channel, current_channel_ == channel);
  }
}

void I8257::dma_read() {
  const std::uint16_t offset = channels_[static_cast<std::size_t>(current_channel_)].address;
  switch (transfer_mask()) {
  case kModeVerify: break;
  case kModeWrite: temp_ = host_.dma_io_read(current_channel_, offset); break;
  case kModeRead: temp_ = host_.dma_memory_read(offset); break;
  default: break;
  }
}

void I8257::dma_write() {
  const std::uint16_t offset = channels_[static_cast<std::size_t>(current_channel_)].address;
  switch (transfer_mask()) {
  case kModeVerify: host_.dma_verify(current_channel_, offset); break;
  case kModeWrite: host_.dma_memory_write(offset, temp_); break;
  case kModeRead: host_.dma_io_write(current_channel_, offset, temp_); break;
  default: break;
  }
}

void I8257::advance() {
  const bool tc = tc_;
  const bool autoload = mode_autoload() && current_channel_ == 2;
  set_tc(false);
  if (tc) {
    status_ |= static_cast<std::uint8_t>(1 << current_channel_);
    if (autoload) {
      channels_[2].address = channels_[3].address;
      channels_[2].count = channels_[3].count;
      channels_[2].mode = channels_[3].mode;
    } else if (mode_tc_stop()) {
      transfer_mode_ = static_cast<std::uint8_t>(transfer_mode_ & ~(1 << current_channel_));
    }
  }
  if (!(autoload && tc)) {
    Channel& channel = channels_[static_cast<std::size_t>(current_channel_)];
    channel.count = static_cast<std::uint16_t>((channel.count - 1) & 0x3FFF);
    channel.address = static_cast<std::uint16_t>(channel.address + 1);
  }
}

bool I8257::next_channel() {
  int priority[4] = {0, 1, 2, 3};
  if (mode_rotating_priority()) {
    int last_channel = last_channel_;
    for (int channel = 3; channel >= 0; --channel) {
      priority[channel] = last_channel;
      --last_channel;
      if (last_channel < 0) {
        last_channel = 3;
      }
    }
  }
  for (const int channel : priority) {
    if (is_request_active(channel)) {
      current_channel_ = last_channel_ = channel;
      return true;
    }
  }
  return false;
}

void I8257::clock() {
  switch (state_) {
  case State::Si:
    set_tc(false);
    if (next_channel()) {
      state_ = State::S0;
    }
    break;
  case State::S0:
    set_hreq(true);
    if (hack_) {
      state_ = State::S1;
    }
    break;
  case State::S1:
    set_tc(false);
    state_ = State::S2;
    break;
  case State::S2:
    set_dack();
    state_ = State::S3;
    break;
  case State::S3:
    dma_read();
    if (mode_extended_write()) {
      dma_write();
    }
    if (ready_) {
      state_ = State::S4;
      if (channels_[static_cast<std::size_t>(current_channel_)].count == 0 && transfer_mask() != kModeRead) {
        set_tc(true);
      }
    } else {
      state_ = State::Sw;
    }
    break;
  case State::Sw:
    if (ready_) {
      state_ = State::S4;
      if (channels_[static_cast<std::size_t>(current_channel_)].count == 0 && transfer_mask() != kModeRead) {
        set_tc(true);
      }
    }
    break;
  case State::S4:
    if (!mode_extended_write()) {
      dma_write();
    }
    if (channels_[static_cast<std::size_t>(current_channel_)].count == 0 && transfer_mask() == kModeRead) {
      set_tc(true);
    }
    advance();
    if (hack_ && next_channel()) {
      state_ = State::S1;
    } else {
      set_hreq(false);
      current_channel_ = -1;
      state_ = State::Si;
      set_dack();
    }
    break;
  }
}

std::uint8_t I8257::read(std::uint16_t offset) {
  std::uint8_t data = 0;
  if ((offset & 0x08) == 0) {
    const int channel = (offset >> 1) & 0x03;
    const Channel& ch = channels_[static_cast<std::size_t>(channel)];
    if ((offset & 0x01) == kRegisterAddress) {
      data = msb_ ? static_cast<std::uint8_t>(ch.address >> 8) : static_cast<std::uint8_t>(ch.address & 0xFF);
    } else {
      if (msb_) {
        data = static_cast<std::uint8_t>(ch.count >> 8);
        if (reverse_rw_ && ch.mode != 0) {
          data |= ch.mode == 1 ? 0x80 : 0x40;
        } else {
          data |= static_cast<std::uint8_t>(ch.mode << 6);
        }
      } else {
        data = static_cast<std::uint8_t>(ch.count & 0xFF);
      }
    }
    msb_ = !msb_;
  } else if (offset == kRegisterStatus) {
    data = status_;
    status_ = static_cast<std::uint8_t>(status_ & 0xF0);
  }
  return data;
}

void I8257::write(std::uint16_t offset, std::uint8_t data) {
  if ((offset & 0x08) == 0) {
    const int channel = (offset >> 1) & 0x03;
    Channel& ch = channels_[static_cast<std::size_t>(channel)];
    if ((offset & 0x01) == kRegisterAddress) {
      if (msb_) {
        ch.address = static_cast<std::uint16_t>((static_cast<unsigned>(data) << 8) | (ch.address & 0xFF));
        if (mode_autoload() && channel == 2) {
          channels_[3].address = static_cast<std::uint16_t>((static_cast<unsigned>(data) << 8) |
                                                            (channels_[3].address & 0xFF));
        }
      } else {
        ch.address = static_cast<std::uint16_t>((ch.address & 0xFF00) | data);
        if (mode_autoload() && channel == 2) {
          channels_[3].address = static_cast<std::uint16_t>((channels_[3].address & 0xFF00) | data);
        }
      }
    } else {
      if (msb_) {
        ch.count = static_cast<std::uint16_t>(((static_cast<unsigned>(data) & 0x3F) << 8) | (ch.count & 0xFF));
        ch.mode = static_cast<std::uint8_t>(data >> 6);
        if (reverse_rw_ && ch.mode != 0) {
          ch.mode = ch.mode == 1 ? 2 : 1;
        }
        if (mode_autoload() && channel == 2) {
          channels_[3].count =
              static_cast<std::uint16_t>(((static_cast<unsigned>(data) & 0x3F) << 8) | (channels_[3].count & 0xFF));
          channels_[3].mode = ch.mode;
        }
      } else {
        ch.count = static_cast<std::uint16_t>((ch.count & 0xFF00) | data);
        if (mode_autoload() && channel == 2) {
          channels_[3].count = static_cast<std::uint16_t>((channels_[3].count & 0xFF00) | data);
        }
      }
    }
    msb_ = !msb_;
  } else if (offset == kRegisterMode) {
    transfer_mode_ = data;
  }
}

void I8257::sync_state(emu::StateArchive& ar) {
  ar.section("I8257", 1, [&] {
    ar.sync("reverse_rw", reverse_rw_);
    ar.sync("tc", tc_);
    ar.sync("msb", msb_);
    ar.sync("hreq", hreq_);
    ar.sync("hack", hack_);
    ar.sync("ready", ready_);
    ar.sync("state", state_);
    ar.sync("current_channel", current_channel_);
    ar.sync("last_channel", last_channel_);
    ar.sync("transfer_mode", transfer_mode_);
    ar.sync("status", status_);
    ar.sync("request", request_);
    ar.sync("temp", temp_);
    for (int channel = 0; channel < 4; ++channel) {
      ar.sync("address" + std::to_string(channel), channels_[static_cast<std::size_t>(channel)].address);
      ar.sync("count" + std::to_string(channel), channels_[static_cast<std::size_t>(channel)].count);
      ar.sync("mode" + std::to_string(channel), channels_[static_cast<std::size_t>(channel)].mode);
    }
  });
}

} // namespace vitrine::devices
