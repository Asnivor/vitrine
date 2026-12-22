// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Olivier Galibert
// Derived from: MAME src/devices/machine/iwm.cpp, iwm.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

namespace vitrine::devices {

template <class Host>
void IwmGs<Host>::reset(std::uint64_t time) {
  if (direction_ == Direction::Write) {
    host_.iwm_write_end(time);
  }
  last_sync_ = time;
  next_change_ = sync_update_ = async_update_ = motor_off_ = 0;
  activity_ = Activity::Idle;
  direction_ = Direction::Idle;
  state_ = State::Idle;
  phases_ = 0;
  lines_ = 0;
  mode_ = 0;
  data_ = 0;
  handshake_ = 0xBF;
  read_shift_ = write_shift_ = write_bits_ = 0;
  enabled_drive_ = 0;
  host_.iwm_phases(0, time);
  host_.iwm_enable(0, time);
}

// The read window: 28 or 14 clocks of FCLK, or 36 and 16 with an 8 MHz one.
template <class Host>
std::uint64_t IwmGs<Host>::window() const {
  if ((mode_ & kEightMegahertz) != 0) {
    return fast() ? 32 : 72;
  }
  return fast() ? 28 : 56;
}

template <class Host>
std::uint64_t IwmGs<Host>::half_window() const {
  if ((mode_ & kEightMegahertz) != 0) {
    return fast() ? 16 : 32;
  }
  return fast() ? 14 : 28;
}

template <class Host>
std::uint64_t IwmGs<Host>::after_half_cell(std::uint64_t time) {
  if (synchronous()) {
    return host_.iwm_q3_time(host_.iwm_q3_count(time) + (fast() ? 2 : 4));
  }
  return time + half_window();
}

// ---- the lines ----

template <class Host>
void IwmGs<Host>::update_enable(std::uint64_t time) {
  const int drive = activity_ == Activity::Idle ? 0 : ((lines_ & kSelect) != 0 ? 2 : 1);
  if (drive != enabled_drive_) {
    enabled_drive_ = drive;
    host_.iwm_enable(drive, time);
  }
}

template <class Host>
void IwmGs<Host>::begin_reading(std::uint64_t time) {
  if (direction_ == Direction::Write) {
    host_.iwm_write_end(time);
  }
  direction_ = Direction::Read;
  state_ = State::Idle;
  next_change_ = sync_update_ = async_update_ = 0;
  data_ = 0;
}

template <class Host>
void IwmGs<Host>::begin_writing(std::uint64_t time) {
  direction_ = Direction::Write;
  state_ = State::Idle;
  handshake_ |= kNoUnderrun;
  next_change_ = 0;
  last_sync_ = time;
}

template <class Host>
void IwmGs<Host>::start_motor(std::uint64_t time) {
  activity_ = Activity::Active;
  if ((lines_ & kL7) == 0) {
    if (direction_ != Direction::Read) {
      begin_reading(time);
    }
  } else if (direction_ != Direction::Write) {
    begin_writing(time);
  }
}

template <class Host>
void IwmGs<Host>::stop_motor(std::uint64_t time) {
  if (direction_ == Direction::Write) {
    host_.iwm_write_end(time);
  }
  activity_ = Activity::Idle;
  direction_ = Direction::Idle;
  state_ = State::Idle;
  handshake_ &= static_cast<std::uint8_t>(~kNoUnderrun);
}

template <class Host>
void IwmGs<Host>::run_motor_delay(std::uint64_t time) {
  if (activity_ == Activity::Delay && time >= motor_off_) {
    stop_motor(motor_off_);
    update_enable(motor_off_);
  }
}

template <class Host>
void IwmGs<Host>::access(int address, std::uint8_t value, std::uint64_t time) {
  sync(time);
  const bool on = (address & 1) != 0;
  const int line = address >> 1;
  if (line < 4) {
    const auto mask = static_cast<std::uint8_t>(1u << line);
    const auto phases = static_cast<std::uint8_t>(on ? (phases_ | mask) : (phases_ & ~mask));
    if (phases != phases_) {
      phases_ = phases;
      host_.iwm_phases(phases, time);
    }
  } else {
    const auto mask = static_cast<std::uint8_t>(0x10u << (line - 4));
    lines_ = static_cast<std::uint8_t>(on ? (lines_ | mask) : (lines_ & ~mask));
  }

  if ((lines_ & kMotor) != 0) {
    start_motor(time);
  } else if (activity_ == Activity::Active) {
    if ((mode_ & kNoTimer) != 0) {
      stop_motor(time);
    } else {
      if (direction_ == Direction::Write) {
        host_.iwm_write_end(time);
      }
      activity_ = Activity::Delay;
      motor_off_ = time + kMotorDelay;
    }
  }
  update_enable(time);

  if ((lines_ & (kL6 | kL7)) == kL6 && activity_ == Activity::Active && direction_ == Direction::Read) {
    read_shift_ = 0;
  }
  // In asynchronous mode a byte that has been read is dropped 14 clocks of FCLK later.
  if (activity_ != Activity::Idle && (lines_ & kL7) == 0 && !synchronous() && (data_ & 0x80) != 0) {
    async_update_ = last_sync_ + 28;
  }
  if ((lines_ & (kL6 | kL7)) == (kL6 | kL7) && on) {
    if (activity_ == Activity::Idle) {
      mode_ = value;
      return;
    }
    data_ = value;
    if (synchronous() && direction_ == Direction::Write) {
      write_shift_ = value;
    }
    if ((mode_ & kLatched) != 0) {
      handshake_ &= static_cast<std::uint8_t>(~kReady);
    }
  }
}

// ---- the registers ----

template <class Host>
std::uint8_t IwmGs<Host>::selected_register(std::uint64_t time) {
  switch (lines_ & (kL6 | kL7)) {
  case 0:
    return activity_ != Activity::Idle ? data_ : 0xFF;
  case kL6: // the status register: the sense line, the motor and the mode
    return static_cast<std::uint8_t>((host_.iwm_sense(time) ? 0x80 : 0) | (activity_ != Activity::Idle ? 0x20 : 0) |
                                     (mode_ & 0x1F));
  case kL7:
    return handshake_;
  default:
    return 0xFF;
  }
}

template <class Host>
std::uint8_t IwmGs<Host>::read(int address, std::uint64_t time) {
  access(address, 0, time);
  return selected_register(time);
}

template <class Host>
void IwmGs<Host>::write(int address, std::uint8_t value, std::uint64_t time) {
  access(address, value, time);
}

template <class Host>
std::uint8_t IwmGs<Host>::peek(std::uint64_t time) {
  return selected_register(time);
}

// ---- the bits ----

template <class Host>
void IwmGs<Host>::sync(std::uint64_t time) {
  run_motor_delay(time);
  if (activity_ == Activity::Idle || time <= last_sync_) {
    last_sync_ = time > last_sync_ ? time : last_sync_;
    return;
  }
  switch (direction_) {
  case Direction::Idle:
    last_sync_ = time;
    break;
  case Direction::Read:
    read_until(time);
    break;
  case Direction::Write:
    write_until(time);
    break;
  }
}

// A cell has gone by. In synchronous mode the data register follows the shift register once its top bit is near, and
// holds a whole byte for the time of a cell or so into the next one, as the Disk II's sequencer does.
template <class Host>
void IwmGs<Host>::take_read_bit(bool one) {
  read_shift_ = static_cast<std::uint8_t>((read_shift_ << 1) | (one ? 1 : 0));
  if (synchronous()) {
    if (read_shift_ >= 0x80) {
      data_ = read_shift_;
      read_shift_ = 0;
    } else if (read_shift_ >= 0x04) {
      data_ = read_shift_;
      sync_update_ = 0;
    } else if (read_shift_ >= 0x02) {
      sync_update_ = last_sync_ + (fast() ? 8 : 16);
    }
  } else if (read_shift_ >= 0x80) {
    data_ = read_shift_;
    async_update_ = 0;
    read_shift_ = 0;
  }
}

template <class Host>
void IwmGs<Host>::read_until(std::uint64_t time) {
  constexpr std::uint64_t kNone = ~std::uint64_t{0};
  std::uint64_t flux = 0;
  while (time > last_sync_) {
    if (flux <= last_sync_) {
      flux = kNone;
      std::uint64_t at = 0;
      if (host_.iwm_next_flux(last_sync_, time, at)) {
        flux = at;
      }
    }
    if (time < next_change_) {
      last_sync_ = time;
      break;
    }
    if (last_sync_ < next_change_) {
      last_sync_ = next_change_;
    }
    if (state_ == State::Idle) {
      read_shift_ = 0;
      state_ = State::WindowOpen;
      next_change_ = last_sync_ + window();
      sync_update_ = async_update_ = 0;
      continue;
    }
    // A window closes a cell after the last bit, or half a cell after a transition, which is a one.
    const bool one = state_ == State::WindowFlux;
    const std::uint64_t end = next_change_ + (one ? half_window() : window());
    if (!one && flux <= end && flux <= time) {
      last_sync_ = next_change_ = flux > next_change_ ? flux : next_change_;
      state_ = State::WindowFlux;
      continue;
    }
    if (time < end) {
      last_sync_ = time;
      break;
    }
    next_change_ = last_sync_ = end;
    take_read_bit(one);
    state_ = State::WindowOpen;
  }
  if (sync_update_ != 0 && sync_update_ <= last_sync_) {
    if (synchronous()) {
      data_ = read_shift_;
    }
    sync_update_ = 0;
  }
  if (async_update_ != 0 && async_update_ <= last_sync_) {
    if (!synchronous()) {
      data_ = 0;
    }
    async_update_ = 0;
  }
}

template <class Host>
void IwmGs<Host>::write_until(std::uint64_t time) {
  constexpr std::uint64_t kLoadTime = 14;
  while (time > last_sync_) {
    if (time < next_change_ || (handshake_ & kNoUnderrun) == 0) {
      last_sync_ = time;
      return;
    }
    if (last_sync_ < next_change_) {
      last_sync_ = next_change_;
    }
    switch (state_) {
    case State::Idle:
      if (synchronous()) {
        write_shift_ = data_;
        state_ = State::Middle;
        next_change_ = after_half_cell(last_sync_);
      } else {
        state_ = State::Load;
        write_bits_ = 8;
        next_change_ = last_sync_ + kLoadTime;
      }
      break;
    case State::Load:
      if ((handshake_ & kReady) != 0) { // nothing new in the data register
        host_.iwm_write_end(last_sync_);
        handshake_ &= static_cast<std::uint8_t>(~kNoUnderrun);
        state_ = State::Underrun;
      } else {
        write_shift_ = data_;
        handshake_ |= kReady;
        state_ = State::Middle;
        next_change_ = last_sync_ + half_window() - kLoadTime;
      }
      break;
    case State::Middle:
      host_.iwm_write_bit(last_sync_, (write_shift_ & 0x80) != 0);
      write_shift_ = static_cast<std::uint8_t>(write_shift_ << 1);
      state_ = State::End;
      next_change_ = after_half_cell(last_sync_);
      break;
    case State::End:
      if (!synchronous() && --write_bits_ == 0) {
        state_ = State::Load;
        write_bits_ = 8;
        next_change_ = last_sync_ + kLoadTime;
      } else {
        state_ = State::Middle;
        next_change_ = after_half_cell(last_sync_);
      }
      break;
    default:
      last_sync_ = time;
      return;
    }
  }
}

template <class Host>
void IwmGs<Host>::sync_state(emu::StateArchive& archive) {
  archive.section("IWM", 1, [&] {
    archive.sync("LastSync", last_sync_);
    archive.sync("NextChange", next_change_);
    archive.sync("SyncUpdate", sync_update_);
    archive.sync("AsyncUpdate", async_update_);
    archive.sync("MotorOff", motor_off_);
    archive.sync("Activity", activity_);
    archive.sync("Direction", direction_);
    archive.sync("State", state_);
    archive.sync("EnabledDrive", enabled_drive_);
    archive.sync("Phases", phases_);
    archive.sync("Lines", lines_);
    archive.sync("Mode", mode_);
    archive.sync("Data", data_);
    archive.sync("Handshake", handshake_);
    archive.sync("ReadShift", read_shift_);
    archive.sync("WriteShift", write_shift_);
    archive.sync("WriteBits", write_bits_);
  });
}

} // namespace vitrine::devices
