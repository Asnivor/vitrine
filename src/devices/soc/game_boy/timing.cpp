// SPDX-License-Identifier: GPL-3.0-or-later AND MIT
// Copyright (c) 2015-2026 Lior Halphon
// Derived from: SameBoy @ ea667ad79a Core/timing.c, Core/joypad.c
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// Time: a 16-bit counter from whose falling bits come the timer's, the link's and the sound's clocks.

#include "devices/soc/game_boy/game_boy_chip.h"
#include "devices/soc/game_boy/registers.h"

#include <algorithm>
#include <array>

namespace vitrine::devices {

using namespace gb;

namespace {
constexpr std::array<std::uint16_t, 4> kTimerBits = {512, 8, 32, 128};
} // namespace

void GameBoyChip::advance(unsigned cycles) {
  if (speed_countdown_ != 0) {
    if (speed_countdown_ == cycles) {
      double_speed_ = !double_speed_;
      speed_countdown_ = 0;
    } else if (speed_countdown_ > cycles) {
      speed_countdown_ = low8(speed_countdown_ - cycles);
    } else {
      const unsigned before = speed_countdown_;
      cycles -= before;
      speed_countdown_ = 0;
      advance(before);
      double_speed_ = !double_speed_;
    }
  }
  dma_cycles_ = low16(cycles);
  run_timers(cycles);
  if (speed_halt_ != 0) {
    speed_halt_ -= static_cast<std::int32_t>(cycles);
    if (speed_halt_ <= 0) {
      speed_halt_ = 0;
      halted_ = false;
    }
  }
  if (speed_freeze_ != 0) {
    if (speed_freeze_ >= cycles) {
      speed_freeze_ = low8(speed_freeze_ - cycles);
      return;
    }
    cycles -= speed_freeze_;
    speed_freeze_ = 0;
  }

  // What follows doesn't know the processor's speed.
  const unsigned ticks = double_speed_ ? cycles : cycles * 2;
  if (lcdc(kPanelOn)) {
    speed_alignment_ = low8(speed_alignment_ + ticks);
  }
  elapsed_ += static_cast<int>(ticks);
  cartridge_->run(ticks, !halted_ && !stopped_);
  if (bus_held_ > ticks) {
    bus_held_ = low8(bus_held_ - ticks);
  } else {
    bus_held_ = 0;
    cartridge_bus_ = 0xFF;
  }
  run_buttons(ticks);
  run_sound(false);
  run_video(ticks);
  if (!stopped_) {
    run_dma();
  }
}

// ---- the divider and the timer ----
void GameBoyChip::run_timers(unsigned cycles) {
  const std::uint16_t sound_cycles = double_speed_ ? 1 : 2;
  if (stopped_) {
    if (is_color()) {
      sound_.cycles = low16(sound_.cycles + static_cast<unsigned>(sound_cycles));
    }
    return;
  }
  // The counter moves in the last period of four.
  divider_cycles_ += static_cast<std::int32_t>(cycles);
  while (divider_cycles_ > 0) {
    if (divider_state_ == 0) {
      divider_cycles_ -= 3;
      divider_state_ = 1;
      continue;
    }
    if (divider_state_ == 2 && sound_.envelope_pending) {
      sound_late_envelopes();
    }
    tick_timers();
    sound_.cycles = low16(sound_.cycles + static_cast<unsigned>(sound_cycles));
    divider_cycles_ -= 4;
    divider_state_ = 2;
  }
}

void GameBoyChip::tick_timers() {
  if (timer_reload_ == TimerReload::Reloaded) {
    timer_reload_ = TimerReload::Running;
  } else if (timer_reload_ == TimerReload::Reloading) {
    io_[kRequests] |= kTimerRequest;
    timer_reload_ = TimerReload::Reloaded;
  }
  set_divider(low16(divider_ + 4U));
}

void GameBoyChip::set_divider(std::uint16_t value) {
  const unsigned fallen = divider_ & ~static_cast<unsigned>(value);
  const unsigned risen = ~static_cast<unsigned>(divider_) & value;
  if ((io_[kTimerControl] & 4) != 0 && (fallen & kTimerBits[io_[kTimerControl] & 3U]) != 0) {
    count_timer();
  }
  if ((fallen & link_mask_) != 0) {
    clock_link();
  }
  const unsigned sound_bit = double_speed_ ? 0x2000 : 0x1000;
  if ((fallen & sound_bit) != 0) {
    sound_event();
  } else if ((risen & sound_bit) != 0) {
    sound_second_event();
  }
  divider_ = value;
}

void GameBoyChip::count_timer() {
  if (++io_[kTimer] == 0) {
    io_[kTimer] = io_[kTimerReload];
    timer_reload_ = TimerReload::Reloading;
  }
}

// The timer counts the falls of a bit and its own switch together.
void GameBoyChip::change_timer_control(std::uint8_t value) {
  const std::uint8_t old = io_[kTimerControl];
  const bool was_high = (old & 4) != 0 && (divider_ & kTimerBits[old & 3U]) != 0;
  const bool is_high = (value & 4) != 0 && (divider_ & kTimerBits[value & 3U]) != 0;
  if (was_high && !is_high) {
    count_timer();
  }
  io_[kTimerControl] = value;
}

// ---- the link ----
void GameBoyChip::clock_link() {
  link_clock_ = !link_clock_;
  if (link_clock_ || (io_[kLinkControl] & 0x81) != 0x81) {
    return;
  }
  const bool out = (io_[kLinkData] & 0x80) != 0;
  const bool in = link_ == nullptr || link_->exchange(out);
  io_[kLinkData] = low8((unsigned{io_[kLinkData]} << 1) | (in ? 1U : 0U));
  if (++link_count_ == 8) {
    link_count_ = 0;
    io_[kLinkControl] = low8(io_[kLinkControl] & ~0x80U);
    io_[kRequests] |= kLinkRequest;
  }
}

void GameBoyChip::write_link_control(std::uint8_t value) {
  link_count_ = 0;
  if (!color_mode_) {
    value |= 2;
  }
  if (link_clock_) {
    clock_link();
  }
  io_[kLinkControl] = value | 0x7C;
  link_mask_ = color_mode_ && (value & 2) != 0 ? 4 : 0x80;
}

// ---- the buttons ----
void GameBoyChip::set_keys(unsigned held) {
  if (keys_ != held) {
    keys_ = held;
    keys_changed_ = true;
  }
}

bool GameBoyChip::take_polled() {
  const bool polled = polled_;
  polled_ = false;
  return polled;
}

// The first consoles' lines take a while to rise when another group is chosen.
void GameBoyChip::write_buttons(std::uint8_t value) {
  if (partner_ != nullptr) {
    io_[kButtons] = low8((value & 0x30U) | (io_[kButtons] & 0x0FU) | 0xC0U);
    set_button_lines(partner_->choose_buttons((value & 0x10) != 0, (value & 0x20) != 0));
    return;
  }
  const std::uint8_t old = io_[kButtons];
  if (((old ^ value) & 0x30) == 0) {
    return;
  }
  if (!is_color() && !is_super()) {
    if (button_delay_ != 0) {
      io_[kButtons] = low8((button_select_ & 0xF0U) | (old & 0x0FU));
    }
    button_select_ = value;
    unsigned delay = 0;
    switch ((io_[kButtons] & 0x30U) >> 4U | (value & 0x30U) >> 2U) {
    case 0x4:
    case 0xC:
    case 0xE:
      delay = 48;
      break;
    case 0x6:
      delay = model_ == Model::Pocket ? 56 : 48;
      break;
    case 0x8:
    case 0x9:
    case 0xD:
      delay = 24;
      break;
    default:
      break;
    }
    if (delay != 0 && model_ == Model::Pocket) {
      delay -= 16;
    }
    button_delay_ = low8(std::max<unsigned>(button_delay_, delay));
    if (button_delay_ != 0) {
      value &= io_[kButtons];
    }
  }
  io_[kButtons] = low8((value & 0xF0U) | (io_[kButtons] & 0x0FU));
  update_buttons();
}

void GameBoyChip::update_buttons() {
  if (partner_ != nullptr) {
    return;
  }
  const unsigned chosen = ~static_cast<unsigned>(io_[kButtons]) >> 4;
  unsigned held = ((chosen & 1) != 0 ? keys_ & 0x0F : 0) | ((chosen & 2) != 0 ? keys_ >> 4 & 0x0F : 0);
  if ((chosen & 3) == 1) { // the cross can't be pressed at both ends
    held &= ~(((held & 1) << 1) | ((held & 4) << 1));
  }
  set_button_lines(~held & 0x0F);
}

void GameBoyChip::set_button_lines(unsigned lines) {
  if ((io_[kButtons] & 0x0F & ~lines) != 0) {
    io_[kRequests] |= kButtonRequest;
  }
  io_[kButtons] = low8((io_[kButtons] & 0xF0U) | (lines & 0x0F) | 0xC0);
}

void GameBoyChip::run_buttons(unsigned ticks) {
  bool changed = keys_changed_;
  keys_changed_ = false;
  if (button_delay_ != 0) {
    if (button_delay_ > ticks) {
      button_delay_ = low8(button_delay_ - ticks);
    } else {
      button_delay_ = 0;
      io_[kButtons] = low8((button_select_ & 0xF0U) | (io_[kButtons] & 0x0FU));
      changed = true;
    }
  }
  if (changed) {
    update_buttons();
  }
}

} // namespace vitrine::devices
