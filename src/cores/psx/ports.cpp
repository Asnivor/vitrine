// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#include "cores/psx/ports.h"

#include <algorithm>

namespace vitrine::cores::psx {

void Pad::toggle(bool pressed) {
  if (pressed && !held && !locked && (kind == Kind::DualShock || kind == Kind::DualAnalog)) {
    green = kind == Kind::DualAnalog && analog && !green;
    analog = green || !analog;
  }
  held = pressed;
}

unsigned Pad::id() const {
  switch (kind) {
  case Kind::None: return 0xff;
  case Kind::Mouse: return 0x12;
  case Kind::Guncon: return 0x63;
  case Kind::Justifier: return 0x31;
  case Kind::Negcon: return 0x23;
  case Kind::Joystick: return 0x53;
  case Kind::DualShock:
  case Kind::DualAnalog:
    return config ? 0xf3 : green ? 0x53 : analog ? 0x73 : 0x41;
  default: return 0x41;
  }
}

void Ports::reset() {
  for (auto& pad : pads) {
    const auto kind = pad.kind;
    pad = {};
    pad.kind = kind;
  }
  flags_.fill(8);
  all_.fill(true);
  polled = false;
  deselect();
}

void Ports::format(Card& card) {
  card.fill(0);
  card[0] = 'M';
  card[1] = 'C';
  card[127] = 'M' ^ 'C';
  for (unsigned sector = 1; sector <= 35; ++sector) {
    auto* frame = card.data() + sector * 128;
    if (sector < 16) {
      frame[0] = frame[127] = 0xa0;
    } else {
      std::fill_n(frame, 4, std::uint8_t{0xff});
    }
    frame[8] = frame[9] = 0xff;
  }
  std::copy_n(card.begin(), 128, card.begin() + 63 * 128);
}

unsigned Ports::card_byte(unsigned port, unsigned value) {
  const unsigned at = position_;
  if (at == 1) {
    command_ = value;
    length_ = value == 'R' ? 140 : value == 'W' ? 138 : value == 'S' ? 10 : 2;
    return flags_[port];
  }
  if (at == 2 || at == 3) {
    return at == 2 ? 0x5a : 0x5d;
  }
  if (command_ == 'S') {
    constexpr unsigned kId[] = {0x5c, 0x5d, 4, 0, 0, 0x80};
    return kId[at - 4];
  }
  if (at == 4) {
    sector_ = value << 8;
    checksum_ = value;
    return 0;
  }
  if (at == 5) {
    sector_ |= value;
    checksum_ ^= value;
    if (command_ == 'R' && sector_ >= 1024) {
      length_ = 10;
    }
    return previous_;
  }
  if (command_ == 'R') {
    if (at <= 7) {
      return at == 6 ? 0x5c : 0x5d;
    }
    if (at <= 9) {
      return sector_ >= 1024 ? 255 : at == 8 ? sector_ >> 8 : sector_ & 255;
    }
    if (at < 138) {
      const auto byte = cards[port][sector_ * 128 + at - 10];
      checksum_ ^= byte;
      return byte;
    }
    return at == 138 ? checksum_ : 0x47;
  }
  if (at < 134) {
    buffer_[at - 6] = static_cast<std::uint8_t>(value);
    checksum_ ^= value;
    return previous_;
  }
  if (at == 134) {
    result_ = sector_ >= 1024 ? 0xff : value == checksum_ ? 0x47 : 0x4e;
    if (result_ == 0x47) {
      std::copy(buffer_.begin(), buffer_.end(), cards[port].begin() + sector_ * 128);
      flags_[port] = 0;
    }
    return previous_;
  }
  return at == 135 ? 0x5c : at == 136 ? 0x5d : result_;
}

unsigned Ports::pad_byte(Pad& pad, unsigned at, unsigned value) {
  if (at == 1) {
    id_ = pad.id();
    command_ = value;
    if (id_ == 0xff || (command_ != 0x42 && !pad.config &&
        !(command_ == 0x43 && pad.kind == Pad::Kind::DualShock))) {
      return 0xff;
    }
    return id_;
  }
  if (at == 2) {
    return id_ == 0xff ? 0xff : 0x5a;
  }
  const unsigned n = at - 3;
  if (id_ == 0xff || n >= (id_ & 15) * 2) {
    return 0xff;
  }
  if (n == 0) {
    parameter_ = value;
  }
  if (command_ == 0x43 && n == 0) {
    pad.config = value == 1;
  }
  if (command_ == 0x42 || (command_ == 0x43 && id_ != 0xf3)) {
    if (command_ == 0x42) {
      if (pad.motors[n] == 0) {
        pad.small = value & 1;
      } else if (pad.motors[n] == 1) {
        pad.large = value;
      } else if (n == 1 && pad.motors[0] == 255) {
        pad.small = (parameter_ & 0xc0) == 0x40 ? value & 1 : 0;
      }
      if (pad.kind == Pad::Kind::Justifier && n == 0) {
        pad.light = (value & 0x10) != 0;
      }
    }
    if (n < 2) {
      unsigned buttons = pad.buttons;
      if (id_ == 0x41) {
        buttons &= ~6u;
      } else if (id_ == 0x12) {
        buttons = (buttons & 0xc00) | 0x300;
      } else if (id_ == 0x23) {
        buttons &= 0x38f8;
      } else if (id_ == 0x63 || id_ == 0x31) {
        buttons &= id_ == 0x63 ? 0x6008 : 0xc008;
      }
      return (~buttons >> (n * 8)) & 255;
    }
    if (id_ == 0x63) {
      return ((n < 4 ? pad.x : pad.y) >> ((n & 1) * 8)) & 255;
    }
    const auto axis = pad.sticks[n - 2];
    if (id_ == 0x12) {
      pad.sticks[n - 2] = 0;
    }
    return axis;
  }
  switch (command_) {
  case 0x44:
    if (n == 0 && value < 2) {
      pad.analog = value != 0;
    } else if (n == 1) {
      pad.locked = (value & 3) == 3;
    }
    return 0;
  case 0x45: {
    const unsigned reply[] = {1, 2, pad.analog ? 1u : 0u, 2, 1, 0};
    return reply[n];
  }
  case 0x46: {
    constexpr unsigned kReply[2][6] = {{0, 0, 1, 2, 0, 10}, {0, 0, 1, 1, 1, 20}};
    return parameter_ < 2 ? kReply[parameter_][n] : 0;
  }
  case 0x47:
    return n == 2 ? 2 : n == 4 ? 1 : 0;
  case 0x4c:
    return n == 3 && parameter_ < 2 ? 4 + parameter_ * 3 : 0;
  case 0x4d: {
    const auto old = pad.motors[n];
    pad.motors[n] = static_cast<std::uint8_t>(value);
    return old;
  }
  default:
    return 0;
  }
}

Ports::Reply Ports::transfer(unsigned port, unsigned value) {
  unsigned reply = 255;
  if (position_ == 0) {
    device_ = value;
    const bool card = value == 0x81;
    const bool tap = multitap[port];
    player_ = port + (value - 1) * 2;
    if (card ? !present[port] : value == 0 || value > (tap ? 4u : 1u) ||
                                (!tap && pads[player_].kind == Pad::Kind::None)) {
      return {};
    }
    long_reply_ = !card && tap && all_[port] && value == 1;
    length_ = 2;
  } else if (position_ >= length_) {
    return {};
  } else if (device_ == 0x81) {
    reply = card_byte(port, value);
  } else {
    polled = true;
    if (position_ == 2 && multitap[port]) {
      all_[port] = (value & 1) != 0;
    }
    if (long_reply_) {
      length_ = 35;
      if (position_ < 3) {
        reply = position_ == 1 ? 0x80 : 0x5a;
      } else {
        const unsigned index = (position_ - 3) / 8;
        reply = pad_byte(pads[port + index * 2], (position_ - 3) % 8 + 1, value);
      }
    } else {
      reply = pad_byte(pads[player_], position_, value);
      if (position_ == 1 && reply != 255) {
        length_ = 3 + (reply & 15) * 2;
      }
    }
  }
  previous_ = value;
  return {reply, ++position_ < length_};
}

void Pad::sync_state(emu::StateArchive& archive) {
  archive.sync("buttons", buttons);
  archive.sync_array("sticks", std::span(sticks));
  archive.sync_array("motors", std::span(motors));
  archive.sync("small", small);
  archive.sync("large", large);
  archive.sync("analog", analog);
  archive.sync("green", green);
  archive.sync("held", held);
  archive.sync("locked", locked);
  archive.sync("config", config);
  archive.sync("x", x);
  archive.sync("y", y);
  archive.sync("light", light);
}

void Ports::sync_state(emu::StateArchive& archive) {
  archive.section("ports", 1, [&] {
    for (auto& pad : pads) {
      pad.sync_state(archive);
    }
    for (auto& card : cards) {
      archive.sync_array("card", std::span(card));
    }
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync_array("flags", std::span(flags_));
    archive.sync("all1", all_[0]);
    archive.sync("all2", all_[1]);
    archive.sync("polled", polled);
    archive.sync("position", position_);
    archive.sync("device", device_);
    archive.sync("player", player_);
    archive.sync("length", length_);
    archive.sync("command", command_);
    archive.sync("parameter", parameter_);
    archive.sync("id", id_);
    archive.sync("previous", previous_);
    archive.sync("sector", sector_);
    archive.sync("checksum", checksum_);
    archive.sync("result", result_);
    archive.sync("long_reply", long_reply_);
  });
}

} // namespace vitrine::cores::psx
