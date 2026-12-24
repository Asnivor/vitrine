// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/z80ctc/z80ctc.h"

#include <algorithm>
#include <string>

namespace vitrine::devices {

void Z80Ctc::reset() {
  for (auto& c : ch_) {
    c.control = kReset;
    c.state = State::Stopped;
    c.grid = false;
    c.waiting_tc = false;
    c.pending = false;
    c.in_service = false;
    c.tc = 256;
    c.down = 256;
  }
}

int Z80Ctc::value_at(const Channel& c, std::int64_t cycle) {
  if (c.state != State::Running || !c.grid) {
    return c.down;
  }
  const auto v = static_cast<int>(c.count_from - steps(c, c.start, cycle));
  return std::clamp(v, 1, 256);  // (a zero count not yet run reads as the moment before it)
}

void Z80Ctc::start_grid(Channel& c, std::int64_t at, int from) const {
  c.grid = true;
  c.start = at;
  c.count_from = from;
  if (timer(c)) {
    c.step = prescale(c);
    c.phase = at;  // the prescaler starts with the timer
  } else {
    c.step = c.clock_period;
    c.phase = c.clock_phase;
  }
}

void Z80Ctc::freeze(Channel& c, std::int64_t cycle) {
  if (c.grid) {
    c.down = value_at(c, cycle);
    c.grid = false;
  }
}

std::uint8_t Z80Ctc::peek_counter(int channel, std::int64_t cycle) const {
  return static_cast<std::uint8_t>(value_at(ch_[ch(channel)], cycle) & 0xFF);
}

std::uint8_t Z80Ctc::read(int channel, std::int64_t cycle) {
  run_to(cycle);
  return peek_counter(channel, cycle);
}

void Z80Ctc::begin_counting(int channel, std::int64_t cycle) {
  auto& c = ch_[ch(channel)];
  c.down = c.tc;
  c.grid = false;
  if (!timer(c)) {
    c.state = State::Running;
    if (c.clock_period > 0) {
      start_grid(c, cycle, c.tc);
    }
    return;
  }
  if ((c.control & kTriggerStart) == 0) {
    c.state = State::Running;
    start_grid(c, cycle + kStartDelay, c.tc);
    return;
  }
  if (c.clock_period > 0) {
    // the trigger is a clock: it starts at its next edge
    const auto edge = c.clock_phase + (floor_div(cycle - c.clock_phase, c.clock_period) + 1) * c.clock_period;
    c.state = State::Running;
    start_grid(c, edge + kStartDelay, c.tc);
    return;
  }
  c.state = State::WaitTrigger;
}

void Z80Ctc::write(int channel, std::uint8_t value, std::int64_t cycle) {
  run_to(cycle);
  auto& c = ch_[ch(channel)];
  if (c.waiting_tc) {
    c.tc = value == 0 ? 256 : value;
    c.waiting_tc = false;
    if (c.state == State::Stopped) {
      begin_counting(channel, cycle);
    } else if (c.state == State::WaitTrigger) {
      c.down = c.tc;
    }
    // (counting: the new constant is loaded at the next zero count)
    return;
  }
  if ((value & kControl) == 0) {
    if (ch(channel) == 0) {
      vector_ = static_cast<std::uint8_t>(value & 0xF8);
    }
    return;
  }
  const bool was_running = c.state == State::Running;
  const bool was_timer = timer(c);
  const int old_prescale = prescale(c);
  c.control = value;
  c.waiting_tc = (value & kTimeConstant) != 0;
  if ((value & kInterrupt) == 0) {
    c.pending = false;  // disabling the channel's interrupt withdraws its request
  }
  if ((value & kReset) != 0) {
    freeze(c, cycle);
    c.state = State::Stopped;  // (an interrupt already asked for stays asked for)
    return;
  }
  if (was_running && timer(c) != was_timer) {
    freeze(c, cycle);
    if (c.waiting_tc) {
      c.state = State::Stopped;  // the time constant that follows starts it in its new mode
    } else if (timer(c)) {
      begin_counting(channel, cycle);  // a counter made a timer starts again from its constant
    } else if (c.clock_period > 0) {
      start_grid(c, cycle, c.down);  // a timer made a counter counts on from where it was
    }
    return;
  }
  if (was_running && timer(c) && prescale(c) != old_prescale) {
    freeze(c, cycle);
    start_grid(c, cycle, c.down);
  }
}

void Z80Ctc::zero_count(int channel, std::int64_t cycle) {
  auto& c = ch_[ch(channel)];
  if ((c.control & kInterrupt) != 0) {
    c.pending = true;
  }
  if (c.grid) {
    c.start = cycle;  // (a grid point: the prescaler or the clock runs on in step)
    c.count_from = c.tc;
  } else {
    c.down = c.tc;
  }
  if (zc_fn_ != nullptr && ch(channel) < 3) {
    zc_fn_(zc_context_, channel, cycle);
  }
}

void Z80Ctc::active_edge(int channel, std::int64_t cycle) {
  auto& c = ch_[ch(channel)];
  if (c.state == State::WaitTrigger && timer(c)) {
    c.state = State::Running;
    start_grid(c, cycle + kStartDelay, c.down);
    return;
  }
  if (c.state == State::Running && !timer(c) && !c.grid) {
    if (--c.down <= 0) {
      zero_count(channel, cycle);
    }
  }
}

void Z80Ctc::set_trigger(int channel, bool level, std::int64_t cycle) {
  run_to(cycle);
  auto& c = ch_[ch(channel)];
  if (c.clock_period > 0 || level == c.trigger) {
    return;
  }
  c.trigger = level;
  const bool active = (c.control & kRisingEdge) != 0 ? level : !level;
  if (active) {
    active_edge(channel, cycle);
  }
}

void Z80Ctc::pulse_trigger(int channel, std::int64_t cycle) {
  const bool idle = ch_[ch(channel)].trigger;
  set_trigger(channel, !idle, cycle);
  set_trigger(channel, idle, cycle);
}

void Z80Ctc::set_trigger_clock(int channel, int period, std::int64_t phase) {
  auto& c = ch_[ch(channel)];
  c.clock_period = std::max(period, 0);
  c.clock_phase = phase;
}

void Z80Ctc::switch_trigger_clock(int channel, int period, std::int64_t phase, std::int64_t cycle) {
  run_to(cycle);
  auto& c = ch_[ch(channel)];
  if (period == c.clock_period && phase == c.clock_phase) {
    return;
  }
  const bool counts = c.state == State::Running && !timer(c);
  if (counts) {
    freeze(c, cycle);
  }
  set_trigger_clock(channel, period, phase);
  if (counts && c.clock_period > 0) {
    start_grid(c, cycle, c.down);
  }
}

std::int64_t Z80Ctc::next_event() const {
  std::int64_t next = kNever;
  for (int channel = 0; channel < 4; ++channel) {
    next = std::min(next, next_event(channel));
  }
  return next;
}

std::int64_t Z80Ctc::next_event(int channel) const {
  const auto& c = ch_[ch(channel)];
  return c.state == State::Running && c.grid ? zero_at(c) : kNever;
}

void Z80Ctc::run_to(std::int64_t cycle) {
  for (;;) {
    std::int64_t next = kNever;
    int which = -1;
    for (int i = 0; i < 4; ++i) {
      const auto& c = ch_[static_cast<std::size_t>(i)];
      if (c.state == State::Running && c.grid) {
        const auto z = zero_at(c);
        if (z < next) {
          next = z;
          which = i;
        }
      }
    }
    if (which < 0 || next > cycle) {
      break;
    }
    now_ = std::max(now_, next);
    zero_count(which, next);
  }
  now_ = std::max(now_, cycle);
}

bool Z80Ctc::interrupt_request() const {
  for (const auto& c : ch_) {
    if (c.in_service) {
      return false;  // (it and everything below it wait for its RETI)
    }
    if (c.pending) {
      return true;
    }
  }
  return false;
}

bool Z80Ctc::ieo(bool iei) const {
  if (!iei) {
    return false;
  }
  return std::none_of(ch_.begin(), ch_.end(), [](const Channel& c) { return c.in_service; });
}

std::uint8_t Z80Ctc::vector_peek() const {
  for (std::size_t i = 0; i < ch_.size(); ++i) {
    if (ch_[i].in_service) {
      break;
    }
    if (ch_[i].pending) {
      return static_cast<std::uint8_t>(vector_ | (i << 1));
    }
  }
  return vector_;
}

std::uint8_t Z80Ctc::acknowledge() {
  for (std::size_t i = 0; i < ch_.size(); ++i) {
    auto& c = ch_[i];
    if (c.in_service) {
      break;
    }
    if (c.pending) {
      c.pending = false;
      c.in_service = true;
      return static_cast<std::uint8_t>(vector_ | (i << 1));
    }
  }
  return vector_;
}

void Z80Ctc::reti() {
  for (auto& c : ch_) {
    if (c.in_service) {
      c.in_service = false;
      return;
    }
  }
}

void Z80Ctc::sync_state(emu::StateArchive& ar) {
  ar.section("z80ctc", 1, [&] {
    ar.sync("vector", vector_);
    ar.sync("now", now_);
    for (std::size_t i = 0; i < ch_.size(); ++i) {
      auto& c = ch_[i];
      ar.section("ch" + std::to_string(i), 1, [&] {
        ar.sync("control", c.control);
        ar.sync("tc", c.tc);
        ar.sync("down", c.down);
        ar.sync("state", c.state);
        ar.sync("waiting_tc", c.waiting_tc);
        ar.sync("trigger", c.trigger);
        ar.sync("grid", c.grid);
        ar.sync("start", c.start);
        ar.sync("phase", c.phase);
        ar.sync("step", c.step);
        ar.sync("count_from", c.count_from);
        ar.sync("pending", c.pending);
        ar.sync("in_service", c.in_service);
      });
    }
  });
}

} // namespace vitrine::devices
