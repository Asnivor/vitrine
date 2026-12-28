// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Frank Palazzolo, Jarek Burczynski, Aaron Giles, Jonathan Gevaryahu, Couriersud
// Derived from: MAME @ db241df3f0 src/devices/sound/tms5110.cpp, tms5110.h, and the TMS5110A's pitch table in
// tms5110r.hxx Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. The TMS5110A alone, with its
// speech ROM; MAME's defaults: the loudspeaker's pin, a start at once, and the patent's interpolation in steps.

#include "devices/sound/tms5110/tms5110.h"

#include "devices/sound/tms5220/speech_tables.h"

#include <algorithm>
#include <cstddef>
#include <span>
#include <utility>

namespace vitrine::devices {
namespace {

using namespace speech;

constexpr int kPitchBits = 5;
constexpr std::array<std::int16_t, 32> kPitch = {0,  15, 16, 17, 19, 21, 22, 25, 26, 29, 32,  36,  40,  42,  46,  50,
                                                 55, 60, 64, 68, 72, 76, 80, 84, 86, 93, 101, 110, 120, 132, 144, 159};
constexpr std::size_t kLowerK = 4; // the reflection coefficients of a frame without a pitch

[[nodiscard]] std::int32_t wrapped(std::int32_t value, std::int32_t half) {
  while (value >= half) {
    value -= 2 * half;
  }
  while (value < -half) {
    value += 2 * half;
  }
  return value;
}
// A coefficient of ten bits by a running sum of fifteen.
[[nodiscard]] std::int32_t multiply(std::int32_t coefficient, std::int32_t running) {
  return (wrapped(coefficient, 512) * wrapped(running, 16384)) >> 9;
}

// The loudspeaker's pin has eight bits, and clips: the rest is filled up so that the whole range is used.
[[nodiscard]] std::int16_t at_the_pin(std::int32_t value) {
  const std::int32_t cut = std::clamp(value, -2048, 2047) & ~0x0F;
  return static_cast<std::int16_t>(cut * 16 | (cut & 0x7F0) >> 3 | (cut & 0x400) >> 10);
}

} // namespace

Tms5110::Tms5110(std::vector<std::uint8_t> rom) : rom_(std::move(rom)) { power_on(); }

void Tms5110::power_on() {
  rom_.reset();
  bus_ = Bus::Input;
  reset();
}

void Tms5110::reset() {
  ctl_ = 0;
  pdc_ = false;
  address_next_ = bit_to_pass_ = false;
  bits_ = 0;
  wanted_ = talk_ = talking_ = false;
  energy_index_ = pitch_index_ = 0;
  k_index_.fill(0);
  energy_ = pitch_ = previous_energy_ = 0;
  k_.fill(0);
  was_silent_ = was_unvoiced_ = true;
  zero_ = zero_upper_ = false;
  hold_ = true;
  pitch_zero_ = false;
  period_ = part_ = phase_ = 0;
  first_phase_ = 1;
  pitch_count_ = 0;
  noise_ = 0x1FFF;
  upper_.fill(0);
  lower_.fill(0);
}

// ---- commands ----

void Tms5110::write_pdc(bool high) {
  const bool fell = pdc_ && !high;
  pdc_ = high;
  if (!fell) {
    return;
  }
  // a command that asks is followed by two more pulses: one turns the lines round, and the next turns them back
  switch (bus_) {
  case Bus::Input:
    command();
    break;
  case Bus::TalkSoon:
    bus_ = Bus::Talk;
    break;
  case Bus::BitsSoon:
    bus_ = Bus::Bits;
    break;
  default:
    bus_ = Bus::Input;
    break;
  }
}

std::uint8_t Tms5110::read_ctl() const {
  switch (bus_) {
  case Bus::Talk:
    return talking() ? 1 : 0;
  case Bus::Bits:
    return bits_;
  default:
    return ctl_;
  }
}

void Tms5110::command() {
  if (address_next_) {
    address_next_ = false;
    bit_to_pass_ = true;
    load_address(ctl_);
    return;
  }
  switch (ctl_ >> 1) { // CTL1 doesn't matter
  case 0:              // RESET
    pass_a_bit();
    reset();
    break;
  case 1: // LOAD ADDRESS
    address_next_ = true;
    break;
  case 2: // OUTPUT
    bus_ = Bus::BitsSoon;
    break;
  case 3: // SPEAK SLOWLY, which no data sheet has
    speak(0);
    break;
  case 4: // READ BIT
    if (bit_to_pass_) {
      pass_a_bit();
    } else {
      bits_ = static_cast<std::uint8_t>(bits_ >> 1 | read_bits(1) << 3);
    }
    break;
  case 5: // SPEAK
    speak(1);
    break;
  case 6: // READ AND BRANCH
    read_and_branch();
    bit_to_pass_ = false;
    break;
  default: // TEST TALK
    bus_ = Bus::TalkSoon;
    break;
  }
}

void Tms5110::speak(std::uint8_t first_part) {
  pass_a_bit();
  wanted_ = talk_ = true;
  zero_ = zero_upper_ = true;
  was_silent_ = was_unvoiced_ = true;
  first_phase_ = first_part;
}

// ---- the speech ROM ----

void Tms5110::drive_rom(bool clock, bool m0, bool m1, std::uint8_t address) {
  rom_.m0(m0);
  rom_.m1(m1);
  rom_.add(address);
  rom_.clk(clock);
}
void Tms5110::load_address(std::uint8_t nibble) {
  drive_rom(true, false, true, nibble);
  drive_rom(false, false, true, nibble);
  drive_rom(true, false, false, nibble);
  drive_rom(false, false, false, nibble);
}
unsigned Tms5110::read_bits(int count) {
  unsigned value = 0;
  for (int bit = 0; bit < count; ++bit) {
    drive_rom(true, true, false, 0);
    drive_rom(false, true, false, 0);
    drive_rom(true, false, false, 0);
    drive_rom(false, false, false, 0);
    value = value << 1 | (rom_.data_line() ? 1u : 0u);
  }
  return value;
}
void Tms5110::read_and_branch() {
  drive_rom(false, true, true, 0);
  drive_rom(true, true, true, 0);
  drive_rom(false, true, true, 0);
  drive_rom(false, false, false, 0);
  drive_rom(true, false, false, 0);
  drive_rom(false, false, false, 0);
}
void Tms5110::pass_a_bit() {
  if (bit_to_pass_) {
    static_cast<void>(read_bits(1));
    bit_to_pass_ = false;
  }
}

// ---- speech ----

void Tms5110::parse_frame() {
  zero_ = zero_upper_ = false;
  energy_index_ = static_cast<std::uint8_t>(read_bits(kEnergyBits));
  if (silence() || stop()) {
    return;
  }
  const bool repeat = read_bits(1) != 0;
  pitch_index_ = static_cast<std::uint8_t>(read_bits(kPitchBits));
  zero_upper_ = unvoiced();
  if (repeat) {
    return;
  }
  const std::size_t count = unvoiced() ? kLowerK : k_index_.size();
  for (std::size_t index = 0; index < count; ++index) {
    k_index_[index] = static_cast<std::uint8_t>(read_bits(kKBits[index]));
  }
}

// Each part of a period but the last brings one parameter nearer to the frame's.
void Tms5110::interpolate() {
  const int shift = kInterpShift[period_];
  const bool keep = hold_ && period_ != 0;
  const auto nearer = [&](std::int32_t now, std::int32_t wanted, bool zero) {
    return zero ? 0 : now + (keep ? 0 : (wanted - now) >> shift);
  };
  if (part_ == 0) {
    pitch_zero_ = pitch_zero_ && period_ != 0;
    energy_ = nearer(energy_, kEnergy[energy_index_], zero_);
  } else if (part_ == 1) {
    pitch_ = nearer(pitch_, kPitch[pitch_index_], zero_);
  } else if (part_ < 12) {
    const auto index = static_cast<std::size_t>(part_ - 2);
    k_[index] = nearer(k_[index], kK5220[index][k_index_[index]], index < kLowerK ? zero_ : zero_upper_);
  }
}

std::int32_t Tms5110::filter() {
  // half of the chirp's highest for a noise; the chirp stays at its last value
  constexpr std::int32_t kNoise = 0x40;
  std::int32_t source = 0;
  if (was_unvoiced_) {
    source = (noise_ & 1) != 0 ? ~(kNoise - 1) : kNoise;
  } else {
    source = static_cast<std::int8_t>(kChirp[std::min<std::size_t>(pitch_count_, kChirp.size() - 1)]);
  }
  constexpr int kStepsInSample = 20;
  for (int step = 0; step < kStepsInSample; ++step) {
    const int in = (noise_ >> 12 ^ noise_ >> 3 ^ noise_ >> 2 ^ noise_) & 1;
    noise_ = static_cast<std::uint16_t>(noise_ << 1 | in);
  }

  upper_[10] = multiply(previous_energy_, source * 64);
  for (std::size_t stage = k_.size(); stage-- > 0;) {
    upper_[stage] = upper_[stage + 1] - multiply(k_[stage], lower_[stage]);
  }
  for (std::size_t stage = k_.size() - 1; stage > 0; --stage) {
    lower_[stage] = lower_[stage - 1] + multiply(k_[stage - 1], upper_[stage - 1]);
  }
  lower_[0] = upper_[0];
  previous_energy_ = energy_;
  return wrapped(upper_[0], 16384);
}

std::int16_t Tms5110::sample() {
  if (!talking_) {
    count_parts();
    return -1; // as the chip does while it is idle
  }
  if (period_ == 0 && part_ == 12 && phase_ == 1) {
    parse_frame();
    if (stop()) {
      talk_ = wanted_ = false; // it goes on until the energy has run down
    }
    hold_ = was_unvoiced_ != unvoiced() || (was_silent_ && !silence());
  } else if (phase_ == 2) {
    interpolate();
  }
  const std::int16_t out = at_the_pin(filter());
  count_parts();
  ++pitch_count_;
  if (pitch_count_ >= pitch_ || pitch_zero_) {
    pitch_count_ = 0;
  }
  pitch_count_ &= 0x1FF;
  return out;
}

void Tms5110::count_parts() {
  ++phase_;
  if (phase_ == 2 && part_ == 12) {
    end_period();
  } else if (phase_ == 3) {
    phase_ = first_phase_;
    ++part_;
  }
}

void Tms5110::end_period() {
  constexpr std::uint8_t kLastPeriod = 7;
  if (period_ == kLastPeriod) {
    if (talking_) {
      pitch_zero_ = pitch_zero_ || hold_;
      was_silent_ = silence();
      was_unvoiced_ = unvoiced();
    }
    talking_ = talk_;
    talk_ = talk_ || wanted_;
  }
  phase_ = first_phase_;
  part_ = 0;
  period_ = (period_ + 1) & 7;
}

void Tms5110::sync_state(emu::StateArchive& archive) {
  archive.section("tms5110", 1, [&] {
    rom_.sync_state(archive);
    archive.sync("ctl", ctl_);
    archive.sync("pdc", pdc_);
    archive.sync("bus", bus_);
    archive.sync("address_next", address_next_);
    archive.sync("bit_to_pass", bit_to_pass_);
    archive.sync("bits", bits_);
    archive.sync("wanted", wanted_);
    archive.sync("talk", talk_);
    archive.sync("talking", talking_);
    archive.sync("energy_index", energy_index_);
    archive.sync("pitch_index", pitch_index_);
    archive.sync_array("k_index", std::span(k_index_));
    archive.sync("energy", energy_);
    archive.sync("pitch", pitch_);
    archive.sync_array("k", std::span(k_));
    archive.sync("previous_energy", previous_energy_);
    archive.sync("was_silent", was_silent_);
    archive.sync("was_unvoiced", was_unvoiced_);
    archive.sync("zero", zero_);
    archive.sync("zero_upper", zero_upper_);
    archive.sync("hold", hold_);
    archive.sync("pitch_zero", pitch_zero_);
    archive.sync("period", period_);
    archive.sync("part", part_);
    archive.sync("phase", phase_);
    archive.sync("first_phase", first_phase_);
    archive.sync("pitch_count", pitch_count_);
    archive.sync("noise", noise_);
    archive.sync_array("upper", std::span(upper_));
    archive.sync_array("lower", std::span(lower_));
  });
  energy_index_ &= 0x0F;
  pitch_index_ &= 0x1F;
  for (std::uint8_t& index : k_index_) {
    index &= 0x1F;
  }
  period_ &= 7;
}

} // namespace vitrine::devices
