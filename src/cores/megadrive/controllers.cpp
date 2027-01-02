// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause AND ISC
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa ares/md/controller/, MAME @ db241df3f0 src/devices/bus/sms_ctrl/ (see controllers.h),
// Copyright (c) 2004-2025 ares team, Near et al; copyright-holders Vas Crabb

#include "cores/megadrive/controllers.h"

#include <algorithm>
#include <string>
#include <utility>

namespace vitrine::cores::megadrive {
namespace {

// Times in the 68000's clocks.
constexpr std::int64_t kPadForgets = 12'270; // about 1.6 ms after TH last rose
constexpr std::int64_t kMouseNibble = 55;    // 7.2 us
constexpr std::int64_t kMouseReady = 37;     // 4.8 us

constexpr std::uint8_t kLower = 0x3F; // the lines without TH

std::uint8_t pressed(unsigned buttons) { return static_cast<std::uint8_t>(~buttons & kLower); }

} // namespace

// ---- a player ----
Player::Player(emu::ControllerDefinition& controller, int number) : has_mouse_(number <= 2) {
  const std::string start = "P" + std::to_string(number) + " ";
  const std::string group = "Controller " + std::to_string(number);
  constexpr std::array<const char*, 12> kNames = {"Up", "Down",  "Left", "Right", "B", "C",
                                                  "A",  "Start", "Z",    "Y",     "X", "Mode"};
  for (std::size_t index = 0; index < kNames.size(); ++index) {
    buttons_[index] = controller.add_button(start + kNames[index], group);
  }
  if (has_mouse_) {
    axes_[0] = controller.add_axis(start + "Mouse X", {-127, 127, 0}, "Mouse");
    axes_[1] = controller.add_axis(start + "Mouse Y", {-127, 127, 0}, "Mouse");
  }
}

void Player::sample(const emu::InputFrame& input) {
  unsigned held = 0;
  for (std::size_t index = 0; index < buttons_.size(); ++index) {
    held |= input.pressed(buttons_[index]) ? 1U << index : 0U;
  }
  // A cross can't be pressed on both sides.
  if ((held & (kUp | kDown)) == (kUp | kDown)) {
    held &= ~unsigned{kDown};
  }
  if ((held & (kLeft | kRight)) == (kLeft | kRight)) {
    held &= ~unsigned{kRight};
  }
  held_ = static_cast<std::uint16_t>(held);
  if (has_mouse_) {
    constexpr int kFarthest = 0x1000;
    moved_[0] = std::clamp(moved_[0] + input.axis(axes_[0]), -kFarthest, kFarthest);
    moved_[1] = std::clamp(moved_[1] - input.axis(axes_[1]), -kFarthest, kFarthest);
  }
}

std::array<int, 2> Player::take_movement() { return std::exchange(moved_, {}); }

void Player::sync_state(emu::StateArchive& archive) {
  archive.sync("held", held_);
  archive.sync_array("moved", std::span(moved_));
}

// ---- the pads ----
int Pad::count(std::int64_t clock) const { return six_ && clock - rose_ < kPadForgets ? rises_ : 0; }

std::uint8_t Pad::lines(unsigned held, std::int64_t clock) const {
  const int rises = count(clock);
  if (th_) {
    const unsigned cross = rises == 3 ? held >> 8 & 0xF : held & 0xF;
    return pressed(cross | (held & (Player::kB | Player::kC)));
  }
  // Without TH the two lower lines of the cross are low, by which a program knows a pad; the third time all four are
  // low, by which it knows six buttons, and then none.
  const unsigned cross = rises == 2 ? 0xF : rises == 3 ? 0 : (held & 0x3) | 0xC;
  return pressed(cross | (held >> 2 & 0x30));
}

void Pad::set_th(bool high, std::int64_t clock) {
  if (high && !th_) {
    rises_ = static_cast<std::uint8_t>(std::min(count(clock) + 1, 4));
    rose_ = clock;
  }
  th_ = high;
}

void Pad::sync_state(emu::StateArchive& archive) {
  archive.sync("th", th_);
  archive.sync("rises", rises_);
  archive.sync("rose", rose_);
}

// ---- the mouse ----
void Mouse::set_lines(bool th, bool tr, Player& player, std::int64_t clock) {
  settle(player, clock);
  if (th != th_) {
    th_ = th;
    tr_ = tr;
    busy_ = 0;
    if (th) {
      out_ = 0x30;
      place_ = 0;
    } else {
      out_ = 0x3B;
      if (!tr) {
        busy_ = 1;
        answering_ = false;
        due_ = clock + kMouseNibble;
      }
    }
  } else if (!th_ && tr != tr_) {
    tr_ = tr;
    if (busy_ == 0) { // else it answers when it has done
      busy_ = 1;
      answering_ = tr;
      due_ = clock + kMouseNibble;
    }
  }
}

void Mouse::settle(Player& player, std::int64_t clock) {
  while (busy_ != 0 && clock >= due_) {
    if (busy_ == 2) {
      out_ = static_cast<std::uint8_t>((out_ & ~kTl) | (answering_ ? kTl : 0));
      busy_ = 0;
      if (answering_ != tr_) {
        busy_ = 1;
        answering_ = tr_;
        due_ += kMouseNibble;
      }
      continue;
    }
    unsigned nibble = 0xF;
    if (place_ == 0) {
      if (!answering_) {
        moved_ = player.take_movement();
      }
    } else if (place_ == 1 && answering_) {
      const unsigned held = player.held();
      nibble = ((held & Player::kA) != 0 ? 1U : 0U) | ((held & Player::kC) != 0 ? 2U : 0U) |
               ((held & Player::kB) != 0 ? 4U : 0U) | ((held & Player::kStart) != 0 ? 8U : 0U);
    } else if (place_ == 1) {
      const auto far = [](int count) { return count < -256 || count > 255; };
      nibble = (far(moved_[1]) ? 8U : 0U) | (far(moved_[0]) ? 4U : 0U) | (moved_[1] < 0 ? 2U : 0U) |
               (moved_[0] < 0 ? 1U : 0U);
    } else {
      const auto count = static_cast<unsigned>(moved_[place_ - 2U]);
      nibble = (answering_ ? count : count >> 4) & 0xF;
    }
    out_ = static_cast<std::uint8_t>((out_ & 0x30) | nibble);
    if (answering_) {
      place_ = (place_ + 1) & 3;
    }
    busy_ = 2;
    due_ += kMouseReady;
  }
}

std::uint8_t Mouse::lines(Player& player, std::int64_t clock) {
  settle(player, clock);
  return out_;
}

void Mouse::sync_state(emu::StateArchive& archive) {
  archive.sync("th", th_);
  archive.sync("tr", tr_);
  archive.sync("out", out_);
  archive.sync("place", place_);
  archive.sync("busy", busy_);
  archive.sync("answering", answering_);
  archive.sync("due", due_);
  archive.sync_array("moved", std::span(moved_));
  place_ &= 3;
}

// ---- the Team Player ----
void TeamPlayer::set_lines(bool th, bool tr, std::span<const Player* const, 4> players, bool six) {
  if (th != th_) {
    th_ = th;
    tr_ = true;
    place_ = 0;
    out_ = th ? 0x33 : 0x3F;
    for (std::size_t index = 0; index < held_.size(); ++index) {
      held_[index] = static_cast<std::uint16_t>(players[index]->held());
    }
    six_ = six;
  }
  if (!th_ && tr != tr_) {
    tr_ = tr;
    next(tr);
  }
}

void TeamPlayer::next(bool tr) {
  constexpr std::uint8_t kFirstPad = 2;
  constexpr std::uint8_t kFirstNibble = 6;
  // Two nibbles of nought, one for each pad's kind, then two for each pad or three.
  const auto answer = [&](unsigned nibble) { out_ = static_cast<std::uint8_t>(kTr | (tr ? kTl : 0) | (nibble & 0xF)); };
  const int nibbles = six_ ? 3 : 2;
  const int place = place_;
  if (place < kFirstPad) {
    answer(0);
  } else if (place < kFirstNibble) {
    answer(six_ ? 1 : 0);
  } else if (const int pad = (place - kFirstNibble) / nibbles; pad < 4) {
    const unsigned up = ~unsigned{held_[static_cast<std::size_t>(pad)]};
    const int number = (place - kFirstNibble) % nibbles;
    // the cross; B, C, A and Start; the other four
    answer(number == 0 ? up : number == 1 ? up >> 4 : up >> 8);
  } else {
    answer(0);
    return;
  }
  ++place_;
}

void TeamPlayer::sync_state(emu::StateArchive& archive) {
  archive.sync("th", th_);
  archive.sync("tr", tr_);
  archive.sync("six", six_);
  archive.sync("out", out_);
  archive.sync("place", place_);
  archive.sync_array("held", std::span(held_));
}

// ---- a port ----
void Port::plug(PortDevice device, std::array<Player*, 4> players, bool six) {
  device_ = device;
  players_ = players;
  six_ = six;
  for (Pad& pad : pads_) {
    pad = {};
    pad.set_six(six);
  }
  mouse_.reset();
  team_.reset();
  menacer_.reset();
  justifiers_.reset();
}

void Port::power_on() {
  control_ = 0;
  latch_ = lines_ = 0x7F;
  serial_out = 0xFF;
  serial_control = 0;
}

std::uint8_t Port::device_lines(std::int64_t clock) {
  switch (device_) {
  case PortDevice::Pad:
    return static_cast<std::uint8_t>(kTh | pads_[0].lines(players_[0]->held(), clock));
  case PortDevice::Mouse:
    return static_cast<std::uint8_t>(kTh | mouse_.lines(*players_[0], clock));
  case PortDevice::Team:
    return static_cast<std::uint8_t>(kTh | team_.lines());
  case PortDevice::Menacer:
    return menacer_.lines();
  case PortDevice::Justifier:
    return justifiers_.lines((*hands_)[0].held(), (*hands_)[1].held(), clock);
  case PortDevice::FourWay: {
    const std::size_t player = selector_ == nullptr ? 0U : selector_->lines_ >> 4 & 7U;
    if (player >= players_.size()) { // this is how a program finds it
      return 0x7C;
    }
    return static_cast<std::uint8_t>(kTh | pads_[player].lines(players_[player]->held(), clock));
  }
  default:
    return 0x7F;
  }
}

// The lines are pulled up; what the console drives has the last word.
void Port::update(std::int64_t clock) {
  const std::uint8_t outputs = 0x80 | control_;
  const std::uint8_t before = lines_;
  lines_ = static_cast<std::uint8_t>((latch_ & outputs) | (device_lines(clock) & ~outputs));
  if (lines_ == before) {
    return;
  }
  const bool th = (lines_ & kTh) != 0;
  const bool tr = (lines_ & kTr) != 0;
  switch (device_) {
  case PortDevice::Pad:
    pads_[0].set_th(th, clock);
    break;
  case PortDevice::Mouse:
    mouse_.set_lines(th, tr, *players_[0], clock);
    break;
  case PortDevice::Team: {
    const std::array<const Player*, 4> players = {players_[0], players_[1], players_[2], players_[3]};
    team_.set_lines(th, tr, players, six_);
    break;
  }
  case PortDevice::FourWay:
    for (Pad& pad : pads_) {
      pad.set_th(th, clock);
    }
    break;
  case PortDevice::Menacer:
    menacer_.set_lines(tr, (lines_ & kTl) != 0, (*hands_)[0].held());
    break;
  case PortDevice::Justifier:
    justifiers_.set_lines(th, tr, (lines_ & kTl) != 0);
    break;
  default:
    break;
  }
  lines_ = static_cast<std::uint8_t>((latch_ & outputs) | (device_lines(clock) & ~outputs));
}

bool Port::light(int gun, std::int64_t clock) {
  constexpr std::uint8_t kInterrupts = 0x80;
  update(clock);
  const bool before = (lines_ & kTh) != 0;
  if (device_ == PortDevice::Menacer && gun == 0) {
    menacer_.light();
  } else if (device_ == PortDevice::Justifier) {
    justifiers_.light(gun, clock);
  }
  update(clock);
  return before && (lines_ & kTh) == 0 && (control_ & kInterrupts) != 0;
}

std::uint8_t Port::read_data(std::int64_t clock) {
  update(clock);
  return lines_;
}
void Port::write_data(std::uint8_t value, std::int64_t clock) {
  latch_ = value;
  update(clock);
}
void Port::write_control(std::uint8_t value, std::int64_t clock) {
  control_ = value;
  update(clock);
}

void Port::sync_state(emu::StateArchive& archive) {
  archive.section("port", 1, [&] {
    archive.sync("control", control_);
    archive.sync("latch", latch_);
    archive.sync("lines", lines_);
    archive.sync("serial_out", serial_out);
    archive.sync("serial_control", serial_control);
    for (Pad& pad : pads_) {
      archive.section("pad", 1, [&] { pad.sync_state(archive); });
    }
    archive.section("mouse", 1, [&] { mouse_.sync_state(archive); });
    archive.section("team", 1, [&] { team_.sync_state(archive); });
    if (device_ == PortDevice::Menacer) {
      archive.section("menacer", 1, [&] { menacer_.sync_state(archive); });
    } else if (device_ == PortDevice::Justifier) {
      archive.section("justifiers", 1, [&] { justifiers_.sync_state(archive); });
    }
  });
}

} // namespace vitrine::cores::megadrive
