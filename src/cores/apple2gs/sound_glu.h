// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/apple2gs.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/es5503/es5503.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::cores::apple2gs {

// The Ensoniq DOC with its 64 KB of RAM, and the sound GLU between it and the 65816. The DOC serves one oscillator
// every eight of its clocks and the GLU gets its bus for two of them, so an access waits for its slot: a write is held,
// and a read returns what the read before it fetched.
//
// Times given are the machine's clocks; the DOC runs at half that rate.
class SoundGlu {
public:
  SoundGlu();

  void power_on();
  void reset();

  // Runs the DOC to a time. sink(time, levels) gets each round's channel levels.
  template <class Sink>
  void run_to(std::uint64_t time, Sink&& sink) {
    run_glu(time / 2, sink);
    doc_.run_to(time / 2 / devices::Es5503::kClocksPerSlot + 1,
                [&](std::uint64_t slot, auto levels) { sink(slot * 16, levels); });
  }

  // The four registers at $C03C-$C03F. `cycle` is when the Mega II cycle of the access began.
  template <class Sink>
  std::uint8_t read(int reg, std::uint64_t cycle, Sink&& sink) {
    const std::uint64_t clock = cycle / 2 + kReadClock;
    run_glu(clock, sink);
    const std::uint8_t value = peek(reg);
    if (reg == kData) {
      request_read(clock);
    }
    return value;
  }
  template <class Sink>
  void write(int reg, std::uint8_t value, std::uint64_t cycle, Sink&& sink) {
    const std::uint64_t clock = cycle / 2 + kWriteClock;
    run_glu(clock, sink);
    write_register(reg, value, clock, sink);
  }
  [[nodiscard]] std::uint8_t peek(int reg) const;

  [[nodiscard]] bool irq() const { return doc_.irq(); }
  [[nodiscard]] bool may_interrupt() const { return step_ != Step::Idle || doc_.may_interrupt(); }
  [[nodiscard]] std::uint8_t volume() const { return control_ & 0x0F; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] const devices::Es5503& doc() const { return doc_; }
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kControl = 0, kData = 1, kAddressLow = 2, kAddressHigh = 3;
  static constexpr std::uint8_t kRamAccess = 0x40, kIncrement = 0x20;
  // When in a Mega II cycle the GLU sees a write, or starts the fetch for a read, in the DOC's clocks.
  static constexpr std::uint64_t kWriteClock = 4, kReadClock = 7;

  enum class Step : std::uint8_t { Idle, Waiting, Running, Late, Done };

  template <class Sink>
  void run_glu(std::uint64_t clock, Sink&& sink);
  template <class Sink>
  void access(std::uint64_t clock, Sink&& sink);
  template <class Sink>
  void write_register(int reg, std::uint8_t value, std::uint64_t clock, Sink&& sink);
  template <class Sink>
  void run_doc(std::uint64_t clock, Sink&& sink) {
    doc_.run_to(clock / devices::Es5503::kClocksPerSlot + 1,
                [&](std::uint64_t slot, auto levels) { sink(slot * 16, levels); });
  }
  void request_read(std::uint64_t clock);
  [[nodiscard]] static std::uint64_t slot_after(std::uint64_t clock) { return clock + ((11 - (clock & 7)) & 7); }

  devices::Es5503 doc_;
  std::array<std::uint8_t, 0x10000> ram_{};
  std::uint8_t control_ = 0;
  std::uint16_t address_ = 0;
  std::uint8_t latch_ = 0;              // what the last read fetched
  std::uint8_t written_ = 0, held_ = 0; // the data register, and the copy the access under way uses
  Step step_ = Step::Idle;
  bool writing_ = false, queued_ = false;
  std::uint64_t clock_ = 0; // the GLU has run to here
  std::uint64_t slot_ = 0;  // when the access under way starts
  bool to_ram_ = false;     // the mode and the low address in the middle of the access
  std::uint8_t low_ = 0;
  std::uint8_t last_register_ = 0; // the DOC register written last, and in which slot
  std::uint64_t last_slot_ = 0;
};

template <class Sink>
void SoundGlu::access(std::uint64_t clock, Sink&& sink) {
  const bool ram = (control_ & kRamAccess) != 0;
  const auto address = static_cast<std::uint16_t>((address_ & 0xFF00) | low_);
  // An access right behind a register write lands on the same register.
  const bool same = last_slot_ + 8 == slot_;
  const std::uint8_t reg = same ? last_register_ : low_;
  run_doc(clock, sink);
  if (writing_) {
    // Changing the mode in the middle of a write loses it.
    if (ram == to_ram_) {
      if (ram) {
        ram_[address] = held_;
      } else {
        doc_.write(reg, held_);
        last_register_ = reg;
        last_slot_ = slot_;
      }
    }
  } else if (to_ram_) {
    latch_ = ram_[address];
  } else {
    latch_ = doc_.read(reg);
    if (same) {
      latch_ &= doc_.bus(); // the read fights whatever the DOC last fetched
    }
  }
  if ((control_ & kIncrement) != 0) {
    ++address_;
  }
}

template <class Sink>
void SoundGlu::run_glu(std::uint64_t clock, Sink&& sink) {
  constexpr std::uint64_t kStepClocks[] = {0, 0, 1, 2, 5};
  while (step_ != Step::Idle) {
    const std::uint64_t when = slot_ + kStepClocks[static_cast<std::size_t>(step_)];
    if (when >= clock) { // in a tie the 65816 comes first
      break;
    }
    switch (step_) {
    case Step::Waiting:
      held_ = written_;
      step_ = Step::Running;
      break;
    case Step::Running:
      to_ram_ = (control_ & kRamAccess) != 0;
      low_ = static_cast<std::uint8_t>(address_);
      step_ = Step::Late;
      break;
    case Step::Late:
      access(when, sink);
      step_ = Step::Done;
      break;
    case Step::Done:
      if (queued_) {
        queued_ = false;
        writing_ = true;
        slot_ += 8;
        step_ = Step::Waiting;
      } else {
        step_ = Step::Idle;
      }
      break;
    case Step::Idle:
      break;
    }
  }
  if (clock > clock_) {
    clock_ = clock;
  }
}

template <class Sink>
void SoundGlu::write_register(int reg, std::uint8_t value, std::uint64_t clock, Sink&& sink) {
  switch (reg) {
  case kControl:
    control_ = value & 0x7F;
    break;
  case kData:
    written_ = value;
    if (step_ == Step::Idle) {
      writing_ = true;
      slot_ = slot_after(clock > clock_ ? clock : clock_);
      step_ = Step::Waiting;
    } else if (step_ == Step::Waiting) {
      // A write takes the place of a read that has not started, whose latch keeps the DOC's last byte.
      if (!writing_) {
        run_doc(clock, sink);
        latch_ = doc_.bus();
        writing_ = true;
      }
    } else if (step_ == Step::Done) {
      queued_ = true;
    } // in the middle of an access it is lost
    break;
  case kAddressLow:
    address_ = static_cast<std::uint16_t>((address_ & 0xFF00) | value);
    break;
  default:
    address_ = static_cast<std::uint16_t>((address_ & 0x00FF) | (value << 8));
    break;
  }
}

} // namespace vitrine::cores::apple2gs
