// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/applix/keyboard_line.h"

#include "cores/ibmpc/time.h"

namespace vitrine::cores::applix {
namespace {

constexpr int kBitCycles = KeyboardLine::kClockHz / 10'000; // the keyboard's clock is about 10 kHz
constexpr int kRest = KeyboardLine::kClockHz / 1000;        // between two codes
constexpr std::int64_t kTicks = ibmpc::kTicksPerSecond / KeyboardLine::kClockHz;

} // namespace

void KeyboardLine::reset(std::int64_t cycles) {
  keyboard_.reset(cycles * kTicks);
  bits_left_ = 0;
  phase_ = 0;
  resting_ = 0;
  counting_ = false;
  cb1_ = false;
  cb2_ = false;
}

void KeyboardLine::set_clock(bool high, std::int64_t cycles) { keyboard_.set_clock(high, cycles * kTicks); }

void KeyboardLine::set_counting(bool on) {
  counting_ = on;
  if (!on) {
    cb1_ = false;
  }
}

void KeyboardLine::step(std::int64_t cycles) {
  if (bits_left_ > 0) {
    if (phase_ == 0) {
      cb2_ = (code_ & 1) != 0;
      code_ >>= 1;
    }
    // CB1 is the keyboard's clock upside down.
    cb1_ = counting_ && phase_ >= kBitCycles / 2;
    if (++phase_ == kBitCycles) {
      phase_ = 0;
      if (--bits_left_ == 0) {
        cb1_ = false;
        resting_ = kRest;
      }
    }
    return;
  }
  if (resting_ > 0) {
    if (--resting_ == 0) {
      keyboard_.set_ready(true, cycles * kTicks);
    }
    return;
  }
  const std::int64_t time = cycles * kTicks;
  if (time >= keyboard_.next_event()) {
    const int code = keyboard_.receive(time);
    if (code >= 0) {
      constexpr int kCodeBits = 8;
      code_ = code;
      bits_left_ = kCodeBits;
      phase_ = 0;
    }
  }
}

void KeyboardLine::sync_state(emu::StateArchive& archive) {
  archive.section("keyboard_line", 1, [&] {
    keyboard_.sync_state(archive);
    archive.sync("code", code_);
    archive.sync("bits_left", bits_left_);
    archive.sync("phase", phase_);
    archive.sync("resting", resting_);
    archive.sync("counting", counting_);
    archive.sync("cb1", cb1_);
    archive.sync("cb2", cb2_);
  });
}

} // namespace vitrine::cores::applix
