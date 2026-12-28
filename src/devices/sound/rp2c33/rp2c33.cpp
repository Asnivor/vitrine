// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/devices/sound/rp2c33_snd.cpp, copyright-holders cam900, Brad Smith, Brezza

#include "devices/sound/rp2c33/rp2c33.h"

#include <span>

namespace vitrine::devices {
namespace {

constexpr std::uint16_t kWave = 0x4040;
constexpr std::uint16_t kRegisters = 0x4080;

constexpr std::uint16_t with_low(std::uint16_t pitch, std::uint8_t value) {
  return static_cast<std::uint16_t>((pitch & 0xF00) | value);
}
constexpr std::uint16_t with_high(std::uint16_t pitch, std::uint8_t value) {
  return static_cast<std::uint16_t>((pitch & 0x0FF) | (value & 15) << 8);
}
constexpr std::int32_t seven_bits(std::int32_t value) { return (value & 0x3F) - (value & 0x40); }

} // namespace

void Rp2c33Sound::write(std::uint16_t address, std::uint8_t value) {
  if (address >= kWave && address < kRegisters) {
    if (writing_) {
      wave_[address - kWave] = value & 0x3F;
    }
    return;
  }
  switch (address) {
  case 0x4080:
    volume_.write(value);
    break;
  case 0x4082:
    pitch_ = with_low(pitch_, value);
    break;
  case 0x4083:
    pitch_ = with_high(pitch_, value);
    halted_ = (value & 0x80) != 0;
    envelopes_run_ = (value & 0x40) == 0;
    if (halted_) {
      part_ = 0;
      step_ = 0;
    }
    if (!envelopes_run_) {
      volume_.part = bend_.part = 0;
    }
    break;
  case 0x4084:
    bend_.write(value);
    break;
  case 0x4085:
    sweep_ = seven_bits(value);
    break;
  case 0x4086:
    table_pitch_ = with_low(table_pitch_, value);
    break;
  case 0x4087:
    table_pitch_ = with_high(table_pitch_, value);
    table_halted_ = (value & 0x80) != 0;
    if (table_halted_) {
      table_part_ = 0;
    }
    break;
  case 0x4088:
    if (table_halted_) {
      table_[table_step_ / 2] = value & 7;
      table_step_ = (table_step_ + 2) & 63;
    }
    break;
  case 0x4089:
    writing_ = (value & 0x80) != 0;
    master_ = value & 3;
    break;
  case 0x408A:
    envelope_speed_ = value;
    break;
  default:
    break;
  }
  bend();
}

std::uint8_t Rp2c33Sound::read(std::uint16_t address, std::uint8_t open) const {
  const auto six_bits = [&](std::uint8_t value) { return static_cast<std::uint8_t>((open & 0xC0) | (value & 0x3F)); };
  if (address >= kWave && address < kRegisters) {
    return six_bits(wave_[writing_ ? address - kWave : step_]);
  }
  switch (address) {
  case 0x4090:
    return six_bits(volume_.gain);
  case 0x4092:
    return six_bits(bend_.gain);
  default:
    return open;
  }
}

void Rp2c33Sound::step_table() {
  constexpr std::array<std::int8_t, 8> kMoves = {0, 1, 2, 4, 0, -4, -2, -1};
  constexpr std::uint8_t kBack = 4; // to nought
  const std::uint8_t entry = table_[table_step_ / 2];
  table_step_ = (table_step_ + 1) & 63;
  sweep_ = entry == kBack ? 0 : seven_bits(sweep_ + kMoves[entry]);
  bend();
}

// How far the pitch is bent now, with the chip's own way of rounding.
void Rp2c33Sound::bend() {
  std::int32_t value = sweep_ * bend_.gain;
  const std::int32_t rest = value & 15;
  value >>= 4;
  if (rest > 0 && (value & 0x80) == 0) {
    value += sweep_ < 0 ? -1 : 2;
  }
  constexpr std::int32_t kTurn = 256;
  constexpr std::int32_t kTop = 192;
  constexpr std::int32_t kBottom = -64;
  while (value >= kTop) {
    value -= kTurn;
  }
  while (value < kBottom) {
    value += kTurn;
  }
  constexpr std::int32_t kHalf = 32;
  bent_ = (value * pitch_ + kHalf) >> 6;
}

// The voice goes through a filter in the disk's adapter that takes away what is above 2 kHz.
void Rp2c33Sound::filter() {
  constexpr std::array<std::int32_t, 4> kMaster = {30, 20, 15, 12};
  if (!writing_) {
    held_ = wave_[step_] * std::min(volume_.gain, kLoudest) * kMaster[master_] / kMaster[0];
  }
  constexpr std::int32_t kShare = 27; // of 256, for sixteen cycles
  filtered_ += (held_ * kFine - filtered_) * kShare / 256;
}

void Rp2c33Sound::sync_state(emu::StateArchive& archive) {
  const auto envelope = [&](const char* tag, Envelope& its) {
    archive.section(tag, 1, [&] {
      archive.sync("still", its.still);
      archive.sync("up", its.up);
      archive.sync("speed", its.speed);
      archive.sync("gain", its.gain);
      archive.sync("part", its.part);
    });
  };
  archive.section("rp2c33_sound", 1, [&] {
    archive.sync_array("wave", std::span(wave_));
    archive.sync_array("table", std::span(table_));
    envelope("volume", volume_);
    envelope("bend", bend_);
    archive.sync("pitch", pitch_);
    archive.sync("table_pitch", table_pitch_);
    archive.sync("halted", halted_);
    archive.sync("envelopes_run", envelopes_run_);
    archive.sync("table_halted", table_halted_);
    archive.sync("writing", writing_);
    archive.sync("master", master_);
    archive.sync("envelope_speed", envelope_speed_);
    archive.sync("part", part_);
    archive.sync("step", step_);
    archive.sync("table_part", table_part_);
    archive.sync("table_step", table_step_);
    archive.sync("sweep", sweep_);
    archive.sync("bent", bent_);
    archive.sync("filter_part", filter_part_);
    archive.sync("held", held_);
    archive.sync("filtered", filtered_);
  });
  if (archive.is_reading()) { // they pick from tables
    step_ &= 63;
    table_step_ &= 63;
    master_ &= 3;
    for (std::uint8_t& entry : table_) {
      entry &= 7;
    }
  }
}

} // namespace vitrine::devices
