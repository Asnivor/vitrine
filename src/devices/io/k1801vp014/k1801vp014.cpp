// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/k1801vp014/k1801vp014.h"

namespace vitrine::devices {

namespace {

constexpr int kDigitLine = 4;       // X4: 0 to 7
constexpr int kPunctuationLine = 5; // X5: 8, 9 and the signs
constexpr int kFirstLetterLine = 6; // X6 to X9
constexpr int kFirstSign = 4;       // on X5, from this column on the shift works the other way round

// The keys of the first three lines whose codes the monitor wants through its second vector.
bool is_command(int line, int column) {
  switch (line) {
  case 0:
    return column != 3;
  case 1:
    return column == 1 || column == 3;
  case 2:
    return column == 1;
  default:
    return false;
  }
}

} // namespace

K1801Vp014::Code K1801Vp014::code_of(int line, int column, const Shifts& shifts) {
  int value = 0;
  if (line < kDigitLine) {
    value = line * 8 + column;
  } else if (line < kFirstLetterLine) {
    const bool sign = line == kPunctuationLine && column >= kFirstSign;
    const int base = shifts.shift != sign ? 0040 : 0060;
    value = base + (line - kDigitLine) * 8 + column;
  } else {
    int base = 0140;
    if (shifts.control) {
      base = 0;
    } else if (shifts.shift || shifts.capitals) {
      base = 0100;
    }
    value = base + (line - kFirstLetterLine) * 8 + column;
  }
  const bool second = shifts.alternate || is_command(line, column);
  return {static_cast<std::uint8_t>(value), second ? kAlternateVector : kVector};
}

void K1801Vp014::power_on() {
  code_ = {};
  ready_ = false;
  disabled_ = false;
  acknowledged_ = false;
  taken_ = false;
}

void K1801Vp014::bus_reset(std::int64_t now) {
  update(now);
  ready_ = false;
  disabled_ = false;
  acknowledged_ = false;
  taken_ = false;
  key_since_ = now;
}

void K1801Vp014::set_key(int key, const Shifts& shifts, std::int64_t now) {
  update(now);
  shifts_ = shifts;
  if (key != key_) {
    key_ = key;
    key_since_ = now;
    taken_ = false;
  }
}

void K1801Vp014::update(std::int64_t now) {
  if (key_ == kNoKey || taken_ || now - key_since_ < bounce_) {
    return;
  }
  taken_ = true;
  code_ = code_of(key_ / kColumns, key_ % kColumns, shifts_);
  ready_ = true;
  acknowledged_ = false;
}

std::uint16_t K1801Vp014::status(std::int64_t now) {
  update(now);
  return static_cast<std::uint16_t>((ready_ ? kReady : 0) | (disabled_ ? kDisabled : 0));
}

void K1801Vp014::write_status(std::uint16_t value) { disabled_ = (value & kDisabled) != 0; }

std::uint16_t K1801Vp014::read_data(std::int64_t now) {
  update(now);
  ready_ = false;
  acknowledged_ = false;
  return code_.value;
}

bool K1801Vp014::interrupt(std::int64_t now) {
  update(now);
  return ready_ && !disabled_ && !acknowledged_;
}

std::uint16_t K1801Vp014::acknowledge() {
  acknowledged_ = true;
  return code_.vector;
}

void K1801Vp014::sync_state(emu::StateArchive& archive) {
  archive.section("k1801vp014", 1, [&] {
    archive.sync("key", key_);
    archive.sync("key_since", key_since_);
    archive.sync("shift", shifts_.shift);
    archive.sync("control", shifts_.control);
    archive.sync("alternate", shifts_.alternate);
    archive.sync("capitals", shifts_.capitals);
    archive.sync("taken", taken_);
    archive.sync("code", code_.value);
    archive.sync("vector", code_.vector);
    archive.sync("ready", ready_);
    archive.sync("disabled", disabled_);
    archive.sync("acknowledged", acknowledged_);
  });
}

} // namespace vitrine::devices
