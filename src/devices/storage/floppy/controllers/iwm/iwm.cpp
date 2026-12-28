// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) Olivier Galibert
// Derived from: MAME @ db241df3f0 src/devices/machine/iwm.cpp and iwm.h, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/storage/floppy/controllers/iwm/iwm.h"

#include <algorithm>

namespace vitrine::devices {
namespace {
constexpr std::uint64_t kMotorOffClocks = 8388608; // 2^23: about a second
constexpr unsigned kDataClearClocks = 14;          // a byte read stays this long (asynchronous mode)
constexpr unsigned kWriteLoadClocks = 7;
constexpr std::uint64_t kNotDue = ~std::uint64_t{0};
constexpr int kLineAddresses = 8;
constexpr int kCellsPerByte = 8;
constexpr std::uint8_t kStatusEnabled = 0x20;
} // namespace

void Iwm::connect(int select, IwmDrive* drive, std::uint64_t now) {
  if (drives_[select] == drive) {
    return;
  }
  sync(now);
  const bool current = ((lines_ & kSelect) != 0 ? 1 : 0) == select;
  if (current) {
    end_write(now);
    if (drives_[select] != nullptr && enabled()) {
      drives_[select]->set_enabled(now, false);
    }
  }
  drives_[select] = drive;
  if (drive != nullptr) {
    drive->set_phases(now, phases_);
    if (current && enabled()) {
      drive->set_enabled(now, true);
    }
  }
}

void Iwm::reset(std::uint64_t now) {
  if (enabled()) {
    stop(now);
  }
  time_ = now;
  next_step_ = sync_update_ = clear_due_ = motor_off_ = 0;
  phases_ = lines_ = mode_ = data_ = 0;
  handshake_ = 0xbf;
  read_shift_ = write_shift_ = write_bits_ = 0;
  for (IwmDrive* drive : drives_) {
    if (drive != nullptr) {
      drive->set_phases(now, 0);
    }
  }
}

void Iwm::set_phases(std::uint8_t phases, std::uint64_t now) {
  sync(now);
  phases_ = phases;
  for (IwmDrive* drive : drives_) {
    if (drive != nullptr) {
      drive->set_phases(now, phases_);
    }
  }
}

// The state machine's timing (IWM specification, "Mode register"): the window in which a flux change makes a one, and
// half of it.
unsigned Iwm::window() const {
  if ((mode_ & kEightMegahertz) != 0) {
    return (fast() ? 16 : 36) * clocks_;
  }
  return (fast() ? 14 : 28) * clocks_;
}

unsigned Iwm::half_window() const {
  if ((mode_ & kEightMegahertz) != 0) {
    return (fast() ? 8 : 16) * clocks_;
  }
  return (fast() ? 7 : 14) * clocks_;
}

// The end of the half cell that starts at `time`, when writing.
std::uint64_t Iwm::after_half_cell(std::uint64_t time) {
  if (synchronous() && bus_ != nullptr) {
    return bus_->after(time, fast() ? 2 : 4);
  }
  return time + half_window();
}

std::uint8_t Iwm::selected_register(bool sense) const {
  switch (lines_ & (kQ6 | kQ7)) {
  case 0:
    return enabled() ? data_ : std::uint8_t{0xff};
  case kQ6:
    return static_cast<std::uint8_t>((sense ? 0x80 : 0) | (enabled() ? kStatusEnabled : 0) | (mode_ & 0x1f));
  case kQ7:
    return handshake_;
  default:
    return 0xff;
  }
}

std::uint8_t Iwm::read(int address, std::uint64_t now) {
  access(address, 0, now);
  bool sense = true; // pulled up when no drive answers
  if ((lines_ & (kQ6 | kQ7)) == kQ6 && selected() != nullptr) {
    sense = selected()->sense(now);
  }
  return selected_register(sense);
}

void Iwm::write(int address, std::uint8_t value, std::uint64_t now) { access(address, value, now); }

std::uint8_t Iwm::peek(int address) const {
  Iwm copy = *this;
  copy.drives_[0] = copy.drives_[1] = nullptr;
  if (address >= kLineAddresses) {
    const auto line = static_cast<std::uint8_t>(1 << (address >> 1));
    copy.lines_ = static_cast<std::uint8_t>((address & 1) != 0 ? (copy.lines_ | line) : (copy.lines_ & ~line));
  }
  return copy.selected_register(true);
}

void Iwm::access(int address, std::uint8_t value, std::uint64_t now) {
  sync(now);
  const bool on = (address & 1) != 0;
  const auto line = static_cast<std::uint8_t>(1 << (address >> 1));
  if (address < kLineAddresses) {
    phases_ = static_cast<std::uint8_t>(on ? (phases_ | line) : (phases_ & ~line));
    // the four lines run to both connectors: a drive that isn't enabled follows them too, and only doesn't act
    for (IwmDrive* drive : drives_) {
      if (drive != nullptr) {
        drive->set_phases(now, phases_);
      }
    }
  } else {
    IwmDrive* const before = selected();
    lines_ = static_cast<std::uint8_t>(on ? (lines_ | line) : (lines_ & ~line));
    if (selected() != before && enabled()) {
      if (write_gate_ && before != nullptr) {
        before->end_write(now);
        write_gate_ = false;
      }
      if (before != nullptr) {
        before->set_enabled(now, false);
      }
      if (selected() != nullptr) {
        selected()->set_enabled(now, true);
      }
    }
  }
  update_lines(now);

  // Reading the status register starts the search for a byte again.
  if ((lines_ & (kQ6 | kQ7)) == kQ6 && activity_ == Activity::kActive && direction_ == Direction::kRead) {
    read_shift_ = 0;
  }
  // A byte that has been read goes away, so that the program can tell the next from it.
  if (enabled() && (lines_ & kQ7) == 0 && !synchronous() && (data_ & 0x80) != 0) {
    clear_due_ = time_ + std::uint64_t{kDataClearClocks} * clocks_;
  }
  if ((lines_ & (kQ6 | kQ7)) == (kQ6 | kQ7) && on) {
    if (enabled()) {
      data_ = value;
      if (synchronous() && direction_ == Direction::kWrite) {
        write_shift_ = value;
      }
      if ((mode_ & kLatch) != 0) {
        handshake_ &= static_cast<std::uint8_t>(~kBufferEmpty);
      }
    } else {
      mode_ = value;
    }
  }
}

void Iwm::update_lines(std::uint64_t now) {
  if ((lines_ & kMotor) != 0) {
    if (activity_ != Activity::kActive) {
      const bool was_enabled = enabled();
      activity_ = Activity::kActive;
      if (!was_enabled && selected() != nullptr) {
        selected()->set_enabled(now, true);
      }
    }
    if ((lines_ & kQ7) == 0) {
      if (direction_ != Direction::kRead) {
        end_write(now);
        direction_ = Direction::kRead;
        step_ = Step::kIdle;
        next_step_ = sync_update_ = clear_due_ = 0;
        data_ = 0;
      }
    } else if (direction_ != Direction::kWrite) {
      direction_ = Direction::kWrite;
      step_ = Step::kIdle;
      handshake_ |= kNoUnderrun;
      next_step_ = 0;
      write_gate_ = true;
      if (selected() != nullptr) {
        selected()->begin_write(now);
      }
    }
  } else if (activity_ == Activity::kActive) {
    end_write(now);
    if ((mode_ & kNoTimer) != 0) {
      stop(now);
    } else {
      activity_ = Activity::kDelay;
      motor_off_ = now + kMotorOffClocks * clocks_;
    }
  }
}

void Iwm::end_write(std::uint64_t now) {
  if (write_gate_ && selected() != nullptr) {
    selected()->end_write(now);
  }
  write_gate_ = false;
}

void Iwm::stop(std::uint64_t now) {
  end_write(now);
  activity_ = Activity::kIdle;
  direction_ = Direction::kNone;
  step_ = Step::kIdle;
  handshake_ &= static_cast<std::uint8_t>(~kNoUnderrun);
  if (selected() != nullptr) {
    selected()->set_enabled(now, false);
  }
}

void Iwm::sync(std::uint64_t now) {
  if (activity_ == Activity::kDelay && now >= motor_off_) {
    const std::uint64_t off = motor_off_;
    motor_off_ = kNotDue;
    sync(off);
    stop(off);
  }
  if (enabled() && now > time_) {
    if (direction_ == Direction::kRead) {
      run_read(now);
    } else if (direction_ == Direction::kWrite) {
      run_write(now);
    }
  }
  time_ = now;
}

void Iwm::run_read(std::uint64_t now) {
  IwmDrive* const drive = selected();
  std::uint64_t flux = 0;
  while (now > time_) {
    if (flux <= time_) {
      flux = drive != nullptr ? drive->next_flux(time_ + 1, now) : IwmDrive::kNever;
    }
    if (now < next_step_) {
      time_ = now;
      break;
    }
    if (time_ < next_step_) {
      time_ = next_step_;
    }
    if (step_ == Step::kIdle) {
      read_shift_ = 0;
      step_ = Step::kReadNoEdge;
      next_step_ = time_ + window();
      sync_update_ = clear_due_ = 0;
      continue;
    }
    const std::uint64_t end = next_step_ + (step_ == Step::kReadNoEdge ? window() : half_window());
    if (step_ == Step::kReadNoEdge && end >= flux && now >= flux) {
      time_ = next_step_ = std::max(flux, next_step_);
      step_ = Step::kReadEdge;
      continue;
    }
    if (now < end) {
      time_ = now;
      break;
    }
    read_shift_ = static_cast<std::uint8_t>((read_shift_ << 1) | (step_ == Step::kReadEdge ? 1 : 0));
    next_step_ = time_ = end;
    step_ = Step::kReadNoEdge;
    if (synchronous()) {
      if (read_shift_ >= 0x80) {
        data_ = read_shift_;
        read_shift_ = 0;
      } else if (read_shift_ >= 0x04) {
        data_ = read_shift_;
        sync_update_ = 0;
      } else if (read_shift_ >= 0x02) {
        sync_update_ = time_ + std::uint64_t{fast() ? 4u : 8u} * clocks_;
      }
    } else if (read_shift_ >= 0x80) {
      data_ = read_shift_;
      clear_due_ = 0;
      read_shift_ = 0;
    }
  }
  if (sync_update_ != 0 && sync_update_ <= time_) {
    if (synchronous()) {
      data_ = read_shift_;
    }
    sync_update_ = 0;
  }
  if (clear_due_ != 0 && clear_due_ <= time_) {
    if (!synchronous()) {
      data_ = 0;
    }
    clear_due_ = 0;
  }
}

void Iwm::run_write(std::uint64_t now) {
  IwmDrive* const drive = selected();
  while (now > time_) {
    if (now < next_step_ || (handshake_ & kNoUnderrun) == 0) {
      time_ = now;
      break;
    }
    if (time_ < next_step_) {
      time_ = next_step_;
    }
    switch (step_) {
    case Step::kIdle:
      if (synchronous()) {
        write_shift_ = data_;
        step_ = Step::kWriteMiddle;
        next_step_ = after_half_cell(time_);
      } else {
        step_ = Step::kWriteLoad;
        next_step_ = time_ + std::uint64_t{kWriteLoadClocks} * clocks_;
      }
      break;
    case Step::kWriteLoad:
      if ((handshake_ & kBufferEmpty) != 0) {
        end_write(time_);
        handshake_ &= static_cast<std::uint8_t>(~kNoUnderrun);
        step_ = Step::kWriteUnderrun;
        time_ = now;
      } else {
        write_shift_ = data_;
        write_bits_ = kCellsPerByte;
        step_ = Step::kWriteMiddle;
        handshake_ |= kBufferEmpty;
        next_step_ = time_ + half_window() - std::uint64_t{kWriteLoadClocks} * clocks_;
      }
      break;
    case Step::kWriteMiddle:
      if (drive != nullptr && write_gate_) {
        drive->write_cell(time_, (write_shift_ & 0x80) != 0);
      }
      write_shift_ = static_cast<std::uint8_t>(write_shift_ << 1);
      step_ = Step::kWriteEnd;
      next_step_ = after_half_cell(time_);
      break;
    case Step::kWriteEnd:
      step_ = Step::kWriteMiddle;
      next_step_ = after_half_cell(time_);
      if (!synchronous()) {
        --write_bits_;
        if (write_bits_ == 0) {
          step_ = Step::kWriteLoad;
          next_step_ = time_ + std::uint64_t{kWriteLoadClocks} * clocks_;
        }
      }
      break;
    default:
      time_ = now;
      break;
    }
  }
}

void Iwm::sync_state(emu::StateArchive& archive) {
  archive.section("Iwm", 2, [&] {
    archive.sync("Activity", activity_);
    archive.sync("Direction", direction_);
    archive.sync("Step", step_);
    archive.sync("Time", time_);
    archive.sync("NextStep", next_step_);
    archive.sync("SyncUpdate", sync_update_);
    archive.sync("ClearDue", clear_due_);
    archive.sync("MotorOff", motor_off_);
    archive.sync("Phases", phases_);
    archive.sync("Lines", lines_);
    archive.sync("Mode", mode_);
    archive.sync("Data", data_);
    archive.sync("Handshake", handshake_);
    archive.sync("ReadShift", read_shift_);
    archive.sync("WriteShift", write_shift_);
    archive.sync("WriteBits", write_bits_);
    archive.sync("WriteGate", write_gate_);
  });
}

} // namespace vitrine::devices
