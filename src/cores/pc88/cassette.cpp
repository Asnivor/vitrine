// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Curt Coder, Angelo Salese
// Derived from: MAME @ db241df3f0 src/mame/nec/pc8001.cpp (CMT carrier and baud control)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/pc88/cassette.h"

namespace vitrine::cores::pc88 {
namespace {
constexpr int kTicks = 4800;
constexpr int kMotor = 8;
constexpr int kCarrier = 4;
constexpr int kFast = 16;
constexpr int kSerial = 32;
constexpr int kFrameBits = 11; // start, eight data, two stop
} // namespace

void Cassette::reset() {
  deck_.stop(false);
  ready_ = motor_ = enabled_ = false;
  expect_mode_ = true;
  remaining_ = 0;
  control_ = 0;
}

void Cassette::mode(int control, std::int64_t now) {
  ticks_ = (control & kFast) != 0 ? 4 : 8;
  control_ = control;
  const bool motor = (control & (kMotor | kSerial)) == kMotor;
  if (motor == motor_) {
    return;
  }
  motor_ = motor;
  if (!motor) {
    deck_.stop(false);
    return;
  }
  previous_ = edge_ = now;
  bits_ = -1;
  duration_ = fraction_ = remaining_ = 0;
  ready_ = false;
  if (deck_.loaded() && !deck_.recording()) {
    deck_.play();
  }
  level_ = deck_.ear_level();
}

void Cassette::command(int value) {
  if (expect_mode_) {
    expect_mode_ = false;
  } else {
    expect_mode_ = (value & 64) != 0; // internal reset
    enabled_ = !expect_mode_ && (value & 4) != 0;
    if (!enabled_) {
      ready_ = false;
    }
  }
}

std::uint8_t Cassette::status() const {
  return static_cast<std::uint8_t>((ready_ ? 2 : 0) | (remaining_ == 0 ? 5 : 0));
}

std::uint8_t Cassette::receive() {
  ready_ = false;
  return static_cast<std::uint8_t>(data_);
}

void Cassette::transmit(int value) {
  if (motor_ && deck_.recording()) {
    tx_ = (value << 1) | 0x600;
    remaining_ = kFrameBits;
    position_ = 0;
  }
}

void Cassette::tick(std::int64_t now) {
  // N-BASIC 1.1 CSAVE starts with 0E, then writes 0A before D3.
  // The latter must idle at mark between characters (as on T88).
  const bool mark = remaining_ == 0 ? (control_ & kCarrier) == 0 : (tx_ & 1) != 0;
  if (mark || position_ % 2 == 0) {
    output_ = !output_;
    deck_.record_level(output_, now);
  }
  if (++position_ == ticks_) {
    position_ = 0;
    if (remaining_ > 0) {
      --remaining_;
      tx_ >>= 1;
    }
  }
}

void Cassette::edge(int duration) {
  // MAME cmt_poll_cb distinguishes 1200 Hz and 2400 Hz half
  // periods. The first space after idle marks starts the UART.
  const bool mark = duration < clock_ / 3200;
  if (duration > clock_ / 1600 || !enabled_) {
    bits_ = -1;
    duration_ = 0;
    return;
  }
  if (mark != mark_) {
    mark_ = mark;
    duration_ = 0;
  }
  duration_ += mark ? 1 : 2;
  if (duration_ < ticks_) {
    return;
  }
  duration_ = 0;
  if (bits_ < 0) {
    if (!mark) {
      rx_ = 0;
      bits_ = 0;
    }
  } else if (bits_ < 8) {
    if (mark) {
      rx_ |= 1 << bits_;
    }
    ++bits_;
  } else {
    if (mark) {
      data_ = rx_;
      ready_ = true;
    }
    bits_ = -1;
  }
}

void Cassette::advance(std::int64_t now) {
  if (!motor_) {
    return;
  }
  if (deck_.recording()) {
    fraction_ += static_cast<int>(now - previous_) * kTicks;
    if (fraction_ >= clock_) {
      fraction_ -= clock_;
      tick(now - fraction_ / kTicks);
    }
  } else if (deck_.playing()) {
    const bool level = deck_.ear_bit(now);
    if (level != level_) {
      edge(static_cast<int>(now - edge_));
      level_ = level;
      edge_ = now;
    }
  }
  previous_ = now;
}

void Cassette::sync_state(emu::StateArchive& archive) {
  archive.section("cassette", 1, [&] {
    archive.sync("previous", previous_);
    archive.sync("edge", edge_);
    archive.sync("fraction", fraction_);
    archive.sync("ticks", ticks_);
    archive.sync("control", control_);
    archive.sync("rx", rx_);
    archive.sync("bits", bits_);
    archive.sync("duration", duration_);
    archive.sync("data", data_);
    archive.sync("tx", tx_);
    archive.sync("remaining", remaining_);
    archive.sync("position", position_);
    archive.sync("ready", ready_);
    archive.sync("level", level_);
    archive.sync("motor", motor_);
    archive.sync("mark", mark_);
    archive.sync("output", output_);
    archive.sync("expect_mode", expect_mode_);
    archive.sync("enabled", enabled_);
  });
}
} // namespace vitrine::cores::pc88
