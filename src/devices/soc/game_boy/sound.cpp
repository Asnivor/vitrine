// SPDX-License-Identifier: GPL-3.0-or-later AND MIT
// Copyright (c) 2015-2026 Lior Halphon
// Derived from: SameBoy @ ea667ad79a Core/apu.c
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

// The sound: two square waves, the first with a sweep, 32 samples of four bits, and noise. It runs at 2 MHz, and what
// happens slower comes from the divider's falling bit. Each channel has a converter of its own, whose rest is as far
// from nought as its loudest.

#include "devices/soc/game_boy/game_boy_chip.h"
#include "devices/soc/game_boy/registers.h"

#include <algorithm>
#include <array>

namespace vitrine::devices {

using namespace gb;

namespace {

constexpr int kUnit = 40; // of the output, for a step of a channel at the lowest volume
constexpr unsigned kBatch = 32;
constexpr unsigned kLongest = 0x7FF;
constexpr unsigned kCounterMask = 0x3FFF;
constexpr std::uint16_t kShortLength = 0x40;
constexpr std::uint16_t kWaveLength = 0x100;

enum SkipEvent : std::uint8_t { kNoSkip, kSkipped, kSkipNext };

constexpr std::array<std::uint8_t, 32> kDuties = {0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 1,
                                                  1, 0, 0, 0, 0, 1, 1, 1, 0, 1, 1, 1, 1, 1, 1, 0};

// The bits that can't be read, from NR10 to the wave's RAM.
constexpr std::array<std::uint8_t, 32> kUnread = {0x80, 0x3F, 0x00, 0xFF, 0xBF, 0xFF, 0x3F, 0x00, 0xFF, 0xBF, 0x7F,
                                                  0xFF, 0x9F, 0xFF, 0xBF, 0xFF, 0xFF, 0x00, 0x00, 0xBF, 0x00, 0x00,
                                                  0x70, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

constexpr std::uint8_t kDacBits = 0xF8;

constexpr unsigned square_reload(std::uint16_t period) { return (period ^ kLongest) * 2 + 1; }
constexpr unsigned noise_divisor(unsigned rate) { return (rate & 7) != 0 ? (rate & 7) * 4 : 2; }

} // namespace

// ---- the output ----
void GameBoyChip::set_volume(int percent) { volume_ = percent * kUnit / 100; }

void GameBoyChip::begin_sound_frame(int ticks) { sound_time_ = static_cast<std::uint32_t>(std::max(ticks, 0)) / 4; }
void GameBoyChip::finish_sound() { run_sound(true); }

std::uint8_t GameBoyChip::square_envelope_register(std::size_t index) const { return io_[index == 0 ? kNr12 : kNr22]; }

bool GameBoyChip::dac_enabled(Channel channel) const {
  switch (channel) {
  case kSquare1:
    return (io_[kNr12] & kDacBits) != 0;
  case kSquare2:
    return (io_[kNr22] & kDacBits) != 0;
  case kWave:
    return sound_.wave.enabled;
  default:
    return (io_[kNr42] & kDacBits) != 0;
  }
}

void GameBoyChip::put_level(Channel channel, unsigned offset) {
  const int level = dac_enabled(channel) ? (0x0F - sound_.samples[channel] * 2) * volume_ : 0;
  const auto side = [&](unsigned shift) {
    const bool on = (io_[kNr51] >> shift & (1U << channel)) != 0;
    return on ? level * ((io_[kNr50] >> shift & 7) + 1) : 0;
  };
  const int left = side(4);
  const int right = side(0);
  std::array<int, 2>& before = levels_[channel];
  if (steps_ != nullptr) {
    if (left != before[0] || right != before[1]) {
      steps_->push_back({sound_time_ + offset, left - before[0], right - before[1]});
    }
  } else {
    output_->add_delta((sound_time_ + offset) * 2, left - before[0], right - before[1]);
  }
  before = {left, right};
}

void GameBoyChip::update_sample(Channel channel, std::uint8_t value, unsigned offset, bool force) {
  if (!force && value == 0 && sound_.samples[channel] == 0) {
    return;
  }
  if (dac_enabled(channel)) {
    sound_.samples[channel] = value;
  }
  put_level(channel, offset);
}

// Before the Color the wave's bit is taken when it moves on, and only the volume counts at once.
void GameBoyChip::update_square(std::size_t index, unsigned offset) {
  const Square& square = sound_.square[index];
  if (square.suppressed) {
    return;
  }
  const unsigned duty = io_[index == 0 ? kNr11 : kNr21] >> 6U;
  const bool high = is_color() ? kDuties[square.index + duty * 8] != 0 : square.duty_output;
  update_sample(static_cast<Channel>(index), high ? square.volume : std::uint8_t{0}, offset);
}

void GameBoyChip::update_wave(unsigned offset) {
  const Wave& wave = sound_.wave;
  const unsigned sample = (wave.index & 1) != 0 ? wave.byte & 0x0FU : wave.byte >> 4U;
  update_sample(kWave, low8(sample >> wave.shift), offset);
}

void GameBoyChip::update_noise(unsigned offset) {
  Noise& noise = sound_.noise;
  noise.output = (noise.lfsr & 1) != 0;
  if (sound_.active[kNoise]) {
    update_sample(kNoise, noise.output ? noise.volume : std::uint8_t{0}, offset);
  }
}

// ---- envelopes ----
void GameBoyChip::EnvelopeClock::set(bool value, bool up, std::uint8_t volume) {
  if (clock == value) {
    return;
  }
  clock = value;
  if (value) {
    should_lock = volume == (up ? 0x0F : 0);
  } else {
    locked = locked || should_lock;
  }
}

// A write to the envelope's register while the channel plays moves the volume.
template <class Unit>
void GameBoyChip::change_envelope(Unit& unit, std::uint8_t value, std::uint8_t old) const {
  const auto change = [&unit](unsigned to, unsigned from) {
    EnvelopeClock& clock = unit.envelope;
    if (clock.clock) {
      unit.envelope_count = low8(to & 7);
    }
    const bool up = (to & 8) != 0;
    bool steps = !clock.locked && (((to & 7) != 0 && (from & 7) == 0) || ((to & 0xF) == 8 && (from & 0xF) == 8));
    unsigned volume = unit.volume;
    if (((to ^ from) & 8) != 0) {
      if (!up) {
        volume = 0x10 - volume;
      } else {
        volume = (from & 7) == 0 && !clock.locked ? volume ^ 0x0F : 0x0E - volume;
        steps = false;
      }
    }
    if (steps) {
      volume += up ? 1U : 0xFU;
    } else if ((to & 7) == 0 && clock.clock) {
      clock.set(false, false, 0);
    }
    unit.volume = low8(volume & 0x0F);
  };
  if (is_color()) {
    change(value, old);
  } else { // the bus is high for a moment
    change(0xFF, old);
    change(value, 0xFF);
  }
}

void GameBoyChip::clock_square_envelope(std::size_t index) {
  Square& square = sound_.square[index];
  square.envelope.set(false, false, 0);
  const std::uint8_t control = square_envelope_register(index);
  if (square.envelope.locked || (control & 7) == 0) {
    return;
  }
  square.volume = low8(square.volume + ((control & 8) != 0 ? 1U : 0xFFU));
  if (sound_.active[index]) {
    update_square(index, 0);
  }
}

void GameBoyChip::clock_noise_envelope() {
  Noise& noise = sound_.noise;
  noise.envelope.set(false, false, 0);
  const std::uint8_t control = io_[kNr42];
  if (noise.envelope.locked || (control & 7) == 0) {
    return;
  }
  noise.volume = low8(noise.volume + ((control & 8) != 0 ? 1U : 0xFFU));
  if (sound_.active[kNoise]) {
    update_sample(kNoise, (noise.lfsr & 1) != 0 ? noise.volume : std::uint8_t{0}, 0);
  }
}

void GameBoyChip::clock_envelopes() {
  for (std::size_t index = 0; index < sound_.square.size(); ++index) {
    if (sound_.square[index].envelope.clock) {
      clock_square_envelope(index);
    }
  }
  if (sound_.noise.envelope.clock) {
    clock_noise_envelope();
  }
}

// ---- what the divider clocks ----
template <class Unit>
void GameBoyChip::clock_length(Channel channel, Unit& unit) {
  if (unit.length_enabled && unit.length != 0 && --unit.length == 0) {
    sound_.active[channel] = false;
    update_sample(channel, 0, 0);
  }
}

void GameBoyChip::sound_late_envelopes() {
  sound_.envelope_pending = false;
  if (sound_.enabled) {
    run_sound(true);
    clock_envelopes();
  }
}

// 512 times a second.
void GameBoyChip::sound_event() {
  run_sound(true);
  if (!sound_.enabled) {
    return;
  }
  if (sound_.skip_event == kSkipNext) {
    sound_.skip_event = kSkipped;
    return;
  }
  if (sound_.skip_event == kSkipped) {
    sound_.skip_event = kNoSkip;
  } else {
    ++sound_.divider;
  }

  if ((sound_.divider & 7) == 7) {
    const auto count = [](auto& unit) {
      if (!unit.envelope.clock) {
        unit.envelope_count = (unit.envelope_count - 1U) & 7;
      }
    };
    count(sound_.square[0]);
    count(sound_.square[1]);
    count(sound_.noise);
  }
  if (double_speed_) {
    sound_.envelope_pending = true;
  } else {
    clock_envelopes();
  }
  if ((sound_.divider & 1) != 0) {
    clock_length(kSquare1, sound_.square[0]);
    clock_length(kSquare2, sound_.square[1]);
    clock_length(kWave, sound_.wave);
    clock_length(kNoise, sound_.noise);
  }
  if ((sound_.divider & 3) == 3) {
    sound_.sweep_countdown = (sound_.sweep_countdown + 1U) & 7;
    trigger_sweep();
  }
}

// Half way to the next.
void GameBoyChip::sound_second_event() {
  run_sound(true);
  if (!sound_.enabled) {
    return;
  }
  const auto reload = [this](Channel channel, auto& unit, std::uint8_t control) {
    if (sound_.active[channel] && unit.envelope_count == 0) {
      unit.envelope_count = control & 7;
      unit.envelope.set(unit.envelope_count != 0, (control & 8) != 0, unit.volume);
    }
  };
  reload(kSquare1, sound_.square[0], io_[kNr12]);
  reload(kSquare2, sound_.square[1], io_[kNr22]);
  reload(kNoise, sound_.noise, io_[kNr42]);
}

// ---- the sweep ----
void GameBoyChip::sweep_calculated() {
  const bool down = (io_[kNr10] & 8) != 0;
  if (sound_.restart_hold == 0) {
    sound_.sweep_shadow = sound_.square[0].period;
  }
  if (down) {
    sound_.sweep_addend ^= kLongest;
  } else if (unsigned{sound_.sweep_shadow} + sound_.sweep_addend > kLongest) {
    sound_.active[kSquare1] = false;
    update_sample(kSquare1, 0, 0);
  }
  sound_.completed_addend = sound_.sweep_addend;
}

void GameBoyChip::trigger_sweep() {
  const std::uint8_t control = io_[kNr10];
  if ((control & 0x70) == 0 || sound_.sweep_countdown != 7) {
    return;
  }
  const unsigned shift = control & 7;
  std::uint16_t& period = sound_.square[0].period;
  if (shift != 0) {
    period = low16((unsigned{sound_.sweep_addend} + sound_.sweep_shadow + ((control & 8) != 0 ? 1U : 0U)) & kLongest);
  }
  if (sound_.restart_hold == 0) {
    sound_.sweep_addend = low16(unsigned{period} >> shift);
  }
  // The next sum and its check come later.
  sound_.sweep_calculate = low8(shift);
  sound_.sweep_reload = !double_speed_ && writing_divider_ ? std::uint8_t{1} : low8(1U + sound_.half);
  sound_.unshifted_sweep = shift == 0;
  sound_.sweep_countdown = low8((control >> 4U & 7) ^ 7);
  sound_.sweep_done_at_once = sound_.sweep_done_at_once || shift == 0;
}

void GameBoyChip::run_sweep(unsigned cycles) {
  unsigned halves = cycles / 2 + ((cycles & 1) != 0 && sound_.half == 0 ? 1U : 0U);
  if (sound_.sweep_reload > halves) {
    sound_.sweep_reload = low8(sound_.sweep_reload - halves);
    halves = 0;
  } else {
    if (sound_.sweep_reload != 0 && sound_.sweep_calculate == 0 && sound_.sweep_done_at_once) {
      sweep_calculated();
    }
    sound_.sweep_done_at_once = false;
    halves -= sound_.sweep_reload;
    sound_.sweep_reload = 0;
  }
  if (sound_.sweep_calculate != 0 && ((io_[kNr10] & 7) != 0 || sound_.unshifted_sweep)) {
    if (sound_.sweep_calculate > halves) {
      sound_.sweep_calculate = low8(sound_.sweep_calculate - halves);
    } else {
      sound_.sweep_calculate = 0;
      sweep_calculated();
    }
  }
  sound_.restart_hold = low8(sound_.restart_hold - std::min<unsigned>(sound_.restart_hold, cycles));
}

// ---- the channels' time ----
void GameBoyChip::run_square(std::size_t index, unsigned cycles) {
  Square& square = sound_.square[index];
  // Before the Color, the end of a note closes the output but not the clock.
  if (!sound_.active[index] && (is_color() || !square.clock_active)) {
    return;
  }
  unsigned left = cycles;
  square.delay = low8(square.delay - std::min<unsigned>(square.delay, left));
  const unsigned duty = io_[index == 0 ? kNr11 : kNr21] >> 6U;
  while (left > square.countdown) {
    left -= square.countdown + 1U;
    square.countdown = low16(square_reload(square.period));
    square.index = (square.index + 1U) & 7;
    square.duty_output = kDuties[square.index + duty * 8] != 0;
    square.suppressed = false;
    square.did_tick = true;
    if (sound_.active[index]) {
      update_square(index, cycles - left);
    }
  }
  square.just_reloaded = left == 0;
  square.countdown = low16(square.countdown - left);
}

// What the wave's RAM gives while nobody has chosen an address: the byte at the processor's.
std::uint8_t GameBoyChip::wave_bus_byte() const {
  if (!is_color() && !sound_.active[kWave] && sound_.wave.enabled && sound_.wave.pulsed) {
    return 0xFF;
  }
  return io_[kWaveRam + (address_bus_ & 0xFU)];
}

void GameBoyChip::run_wave(unsigned cycles) {
  Wave& wave = sound_.wave;
  wave.just_read = false;
  unsigned left = cycles;
  if (sound_.active[kWave]) {
    while (left > wave.countdown) {
      left -= wave.countdown + 1U;
      wave.countdown = low16(wave.period ^ kLongest);
      wave.index = (wave.index + 1U) & 0x1F;
      wave.byte = io_[kWaveRam + wave.index / 2U];
      update_wave(cycles - left);
      wave.just_read = left == 0;
    }
    wave.countdown = low16(wave.countdown - left);
  } else if (wave.enabled && wave.pulsed) {
    while (left > wave.countdown) {
      left -= wave.countdown + 1U;
      wave.countdown = low16(wave.period ^ kLongest);
      if (left != 0) {
        wave.byte = wave_bus_byte();
      } else {
        wave.faulty_read = 1;
      }
    }
    wave.countdown = low16(wave.countdown - left);
    if (wave.countdown == 0) {
      wave.faulty_read = 2;
    }
  }
}

bool GameBoyChip::noise_feedback() const {
  const unsigned lfsr = sound_.noise.lfsr;
  return ((lfsr ^ lfsr >> 1) & 1) == 0;
}

void GameBoyChip::step_noise(unsigned offset, bool feedback) {
  Noise& noise = sound_.noise;
  noise.bit_7_before = (noise.lfsr & 0x80) != 0;
  const unsigned high = noise.narrow ? 0x4040 : 0x4000;
  const unsigned shifted = noise.lfsr >> 1U;
  noise.lfsr = low16(feedback ? shifted | high : shifted & ~high);
  update_noise(offset);
  noise.stepped_narrow = noise.narrow;
}

// Before the Color the bit that comes in was taken at the clock's other edge.
void GameBoyChip::clock_noise(unsigned offset) {
  step_noise(offset, is_color() ? noise_feedback() : sound_.noise.feedback);
}

void GameBoyChip::run_noise(unsigned cycles) {
  Noise& noise = sound_.noise;
  if (!noise.counting && !noise.background_counting) {
    return;
  }
  const unsigned divisor = noise_divisor(io_[kNr43]);
  const unsigned mask = 1U << (io_[kNr43] >> 4U);
  if (noise.countdown == 0) {
    noise.countdown = low8(divisor);
  }
  unsigned left = cycles;
  while (left >= noise.countdown) {
    left -= noise.countdown;
    noise.countdown = low8(divisor);
    const bool before = (noise.counter & mask) != 0;
    noise.counter = (noise.counter + 1U) & kCounterMask;
    noise.did_step = true;
    const bool after = (noise.counter & mask) != 0;
    if (!sound_.active[kNoise]) {
      continue;
    }
    if (!is_color() && before && !after) {
      noise.feedback = noise_feedback();
    } else if (after && !before) {
      clock_noise(cycles - left);
    }
  }
  noise.just_reloaded = left == 0;
  noise.countdown = low8(noise.countdown - left);
}

void GameBoyChip::run_sound(bool force) {
  Wave& wave = sound_.wave;
  unsigned cycles = sound_.cycles;
  if (!force && cycles < kBatch && sound_.sweep_calculate == 0 && sound_.restart_hold == 0 &&
      sound_.sweep_reload == 0 && wave.faulty_read == 0 && !(wave.enabled && wave.pulsed)) {
    return;
  }
  sound_.cycles = 0;
  if (cycles == 0) {
    return;
  }
  if (wave.faulty_read != 0) {
    if (wave.faulty_read <= cycles) {
      wave.faulty_read = 0;
      wave.byte = wave_bus_byte();
      if (sound_.active[kWave]) {
        update_wave(0);
      }
    } else {
      wave.faulty_read = low8(wave.faulty_read - cycles);
    }
  }
  if (stopped_ && !is_color()) {
    sound_time_ += cycles;
    return;
  }
  bool start_noise = false;
  Noise& noise = sound_.noise;
  if (noise.delayed_start != 0) {
    if (noise.delayed_start > cycles) {
      noise.delayed_start = low8(noise.delayed_start - cycles);
    } else if (noise.delayed_start == cycles) {
      noise.delayed_start = 0;
      start_noise = true;
    } else {
      sound_.cycles = noise.delayed_start;
      cycles -= noise.delayed_start;
      run_sound(true);
    }
  }
  sound_.half ^= cycles & 1;
  noise.alignment = low8(noise.alignment + cycles);
  run_sweep(cycles);
  run_square(0, cycles);
  run_square(1, cycles);
  run_wave(cycles);
  run_noise(cycles);
  sound_time_ += cycles;
  if (start_noise) {
    write_sound(kNr44, io_[kNr44] | 0x80);
  }
}

// ---- registers ----
// When it is turned on while the divider's bit is high, the first event is left out.
void GameBoyChip::start_sound() {
  sound_ = {};
  sound_.enabled = true;
  sound_.half = 1;
  sound_.wave.shift = 4;
  if ((divider_ & (double_speed_ ? 0x2000U : 0x1000U)) != 0) {
    sound_.skip_event = kSkipNext;
    sound_.divider = 1;
  }
  sound_.square[0].countdown = sound_.square[1].countdown = 0xFFFF;
}

std::uint8_t GameBoyChip::read_sound(std::uint8_t index) {
  run_sound(true);
  if (index == kNr52) {
    unsigned value = sound_.enabled ? 0xF0 : 0x70;
    for (std::size_t channel = 0; channel < kChannels; ++channel) {
      value |= sound_.active[channel] ? 1U << channel : 0U;
    }
    return low8(value);
  }
  if (index < kWaveRam) {
    return io_[index] | kUnread[index - kNr10];
  }
  if (sound_.active[kWave]) {
    if (!is_color() && !sound_.wave.just_read) {
      return 0xFF;
    }
    return io_[kWaveRam + sound_.wave.index / 2U];
  }
  return io_[index];
}

void GameBoyChip::write_sound(std::uint8_t index, std::uint8_t value) {
  run_sound(true);
  if (index >= kWaveRam) {
    if (sound_.active[kWave]) {
      if (!is_color() && !sound_.wave.just_read) {
        return;
      }
      index = low8(kWaveRam + sound_.wave.index / 2U);
    }
    io_[index] = value;
    return;
  }
  const bool is_length = index == kNr11 || index == kNr21 || index == kNr31 || index == kNr41;
  if (!sound_.enabled && index != kNr52 && (is_color() || !is_length)) {
    return;
  }
  switch (index) {
  case kNr50:
  case kNr51:
    io_[index] = value;
    for (std::size_t channel = 0; channel < kChannels; ++channel) {
      put_level(static_cast<Channel>(channel), 0);
    }
    break;
  case kNr52:
    write_sound_switch(value);
    break;
  case kNr10:
    write_sweep(value);
    break;
  case kNr11:
  case kNr21:
    sound_.square[index == kNr11 ? 0 : 1].length = low16(kShortLength - (value & 0x3FU));
    if (!sound_.enabled) {
      value &= 0x3F;
    }
    break;
  case kNr12:
  case kNr22:
    write_square_envelope(index == kNr12 ? 0 : 1, value);
    break;
  case kNr13:
  case kNr23: {
    Square& square = sound_.square[index == kNr13 ? 0 : 1];
    square.period = low16((square.period & 0x700U) | value);
    if (square.just_reloaded) {
      square.countdown = low16(square_reload(square.period));
    }
    break;
  }
  case kNr14:
  case kNr24:
    write_square_control(index == kNr14 ? 0 : 1, value);
    break;
  case kNr30:
    write_wave_switch(value);
    break;
  case kNr31:
    sound_.wave.length = low16(kWaveLength - unsigned{value});
    break;
  case kNr32: {
    constexpr std::array<std::uint8_t, 4> kShifts = {4, 0, 1, 2};
    sound_.wave.shift = kShifts[value >> 5U & 3];
    if (sound_.active[kWave]) {
      update_wave(0);
    }
    break;
  }
  case kNr33:
    sound_.wave.period = low16((sound_.wave.period & 0x700U) | value);
    if (sound_.wave.faulty_read == 1) {
      sound_.wave.countdown = low16(sound_.wave.period ^ kLongest);
    }
    break;
  case kNr34:
    write_wave_control(value);
    break;
  case kNr41:
    sound_.noise.length = low16(kShortLength - (value & 0x3FU));
    break;
  case kNr42:
    write_noise_envelope(value);
    break;
  case kNr43:
    write_noise_rate(value);
    break;
  case kNr44:
    write_noise_control(value);
    break;
  default:
    break;
  }
  io_[index] = value;
  switch (index) { // the converters go on and off
  case kNr12:
    put_level(kSquare1, 0);
    break;
  case kNr22:
    put_level(kSquare2, 0);
    break;
  case kNr30:
    put_level(kWave, 0);
    break;
  case kNr42:
    put_level(kNoise, 0);
    break;
  default:
    break;
  }
}

void GameBoyChip::write_sound_switch(std::uint8_t value) {
  const bool on = (value & 0x80) != 0;
  const std::array<std::uint16_t, kChannels> lengths = {sound_.square[0].length, sound_.square[1].length,
                                                        sound_.wave.length, sound_.noise.length};
  if (on && !sound_.enabled) {
    start_sound();
  } else if (!on && sound_.enabled) {
    sound_ = {};
    std::fill(io_.begin() + kNr10, io_.begin() + kWaveRam, std::uint8_t{0});
    for (std::size_t channel = 0; channel < kChannels; ++channel) {
      put_level(static_cast<Channel>(channel), 0);
    }
  }
  if (on && !is_color()) {
    sound_.square[0].length = lengths[0];
    sound_.square[1].length = lengths[1];
    sound_.wave.length = lengths[2];
    sound_.noise.length = lengths[3];
  }
}

void GameBoyChip::write_sweep(std::uint8_t value) {
  const std::uint8_t old = io_[kNr10];
  if (!is_color()) {
    if (sound_.sweep_calculate != 0 && sound_.sweep_reload <= 1 && !(sound_.sweep_reload == 1 && sound_.half == 0) &&
        (old & 7) == 0 && sound_.half != 0 && --sound_.sweep_calculate <= 1) {
      sound_.sweep_calculate = 0;
      sweep_calculated();
    }
  } else {
    if (sound_.sweep_reload == 2) {
      sound_.sweep_calculate = value & 7;
      if (sound_.sweep_calculate == 0) {
        sound_.sweep_reload = 0;
      }
    }
    if ((value & 7) != 0 && (old & 7) == 0 && sound_.half == 0 && sound_.sweep_calculate > 1) {
      --sound_.sweep_calculate;
    }
  }
  const bool was_down = !is_color() || (old & 8) != 0;
  io_[kNr10] = value;
  if (unsigned{sound_.sweep_shadow} + sound_.completed_addend + (was_down ? 1U : 0U) > kLongest && (value & 8) == 0) {
    sound_.active[kSquare1] = false;
    update_sample(kSquare1, 0, 0);
  }
  trigger_sweep();
}

template <class Unit>
void GameBoyChip::start_length(Unit& unit, std::uint16_t full) {
  if (unit.length == 0) {
    unit.length = full;
    unit.length_enabled = false;
  }
}

// When the length starts to count between two of its clocks, it counts once at once.
template <class Unit>
void GameBoyChip::change_length(Channel channel, Unit& unit, std::uint8_t value, std::uint16_t full) {
  const bool enable = (value & 0x40) != 0;
  if (enable && !unit.length_enabled && (sound_.divider & 1) != 0 && unit.length != 0 && --unit.length == 0) {
    if ((value & 0x80) != 0) {
      unit.length = low16(full - 1U);
    } else {
      sound_.active[channel] = false;
      update_sample(channel, 0, 0);
    }
  }
  unit.length_enabled = enable;
}

// ---- the squares' registers ----
void GameBoyChip::write_square_envelope(std::size_t index, std::uint8_t value) {
  Square& square = sound_.square[index];
  if ((value & kDacBits) == 0) {
    io_[index == 0 ? kNr12 : kNr22] = value;
    sound_.active[index] = false;
    square.clock_active = false;
  } else if (sound_.active[index]) {
    change_envelope(square, value, square_envelope_register(index));
    update_square(index, 0);
  }
}

void GameBoyChip::write_square_control(std::size_t index, std::uint8_t value) {
  Square& square = sound_.square[index];
  const std::uint8_t old = io_[index == 0 ? kNr14 : kNr24];
  if ((value & 0x80) == 0 && sound_.active[index] && (old & 7) == 7 && (value & 7) != 7 &&
      (is_color() || (square.countdown & 1) != 0) && square.did_tick &&
      square.countdown / 2U == (square.period ^ kLongest)) {
    square.index = (square.index - 1U) & 7;
    square.suppressed = false;
  }
  const std::uint16_t old_period = square.period;
  square.period = low16((square.period & 0xFFU) | (value & 7U) << 8);
  if (square.just_reloaded) {
    square.countdown = low16(square_reload(square.period));
  }
  if ((value & 0x80) != 0) {
    trigger_square(index, value, old_period);
  }
  change_length(static_cast<Channel>(index), square, value, kShortLength);
}

void GameBoyChip::trigger_square(std::size_t index, std::uint8_t value, std::uint16_t old_period) {
  Square& square = sound_.square[index];
  const auto channel = static_cast<Channel>(index);
  const std::uint8_t envelope = square_envelope_register(index);
  const bool was_active = sound_.active[index];
  const int until = square.countdown - square.delay - (was_active ? 1 : 0);
  // On the Color the wave can move on at once.
  const bool moves =
      is_color() && (value & 4) == 0 && (until / 2 & 0x400) == 0 && !(was_active && square.just_reloaded);
  unsigned extra = 0;
  if (moves) {
    square.index = (square.index + 1U) & 7;
  }
  if (was_active) {
    if (moves) {
      square.suppressed = false;
    } else if (is_color() && square.period == kLongest && old_period != kLongest && square.suppressed) {
      extra = 2;
    }
  }
  square.clock_active = (envelope & kDacBits) != 0;
  square.envelope.locked = square.envelope.clock = false;
  square.did_tick = false;
  square.delay = low8((was_active ? 4U : 6U) - sound_.half + extra);
  square.countdown = low16((square.period ^ kLongest) * 2 + square.delay);
  square.volume = envelope >> 4;
  if (was_active) {
    update_square(index, 0);
  }
  square.envelope_count = envelope & 7;
  if (!was_active && (envelope & kDacBits) != 0) {
    sound_.active[index] = true;
    update_sample(channel, 0, 0);
    square.suppressed = !moves;
  }
  start_length(square, kShortLength);
  if (index != 0) {
    return;
  }
  const unsigned shift = io_[kNr10] & 7;
  sound_.sweep_done_at_once = false;
  sound_.sweep_shadow = 0;
  sound_.completed_addend = 0;
  sound_.sweep_addend = 0;
  if (shift != 0) {
    sound_.sweep_calculate = low8(shift);
    sound_.sweep_reload = low8((!is_color() && sound_.half == 0 ? 3U : 2U) + (was_active ? 0U : 1U));
    sound_.unshifted_sweep = false;
    sound_.sweep_addend = low16(unsigned{square.period} >> shift);
  }
  sound_.restart_hold = low8((is_color() ? 4U : 2U) - sound_.half);
  sound_.sweep_countdown = low8((io_[kNr10] >> 4U & 7) ^ 7);
}

// ---- the wave's registers ----
void GameBoyChip::write_wave_switch(std::uint8_t value) {
  Wave& wave = sound_.wave;
  wave.enabled = (value & 0x80) != 0;
  if (wave.enabled) {
    return;
  }
  wave.pulsed = false;
  if (sound_.active[kWave]) {
    if (wave.countdown == 0) {
      wave.byte = io_[kWaveRam + (r_[kPC] & 0xFU)];
    } else if (wave.just_read && !is_color()) {
      wave.byte = io_[kWaveRam + (kNr30 & 0xFU)];
    }
  }
  sound_.active[kWave] = false;
}

void GameBoyChip::write_wave_control(std::uint8_t value) {
  Wave& wave = sound_.wave;
  wave.period = low16((wave.period & 0xFFU) | (value & 7U) << 8);
  if ((value & 0x80) != 0) {
    trigger_wave();
  }
  change_length(kWave, wave, value, kWaveLength);
}

// Before the Color, a start just as a sample is read spoils the first four bytes.
void GameBoyChip::trigger_wave() {
  Wave& wave = sound_.wave;
  const auto ram = io_.begin() + kWaveRam;
  const bool reads = sound_.active[kWave] && wave.countdown == 0;
  wave.pulsed = true;
  if (!is_color() && reads) {
    const unsigned at = (wave.index + 1U) / 2 & 0xF;
    if (at < 4 && model_ != Model::Pocket) {
      ram[0] = ram[at];
    } else {
      const unsigned block = at & ~3U;
      const unsigned a = ram[0];
      const unsigned b = ram[block];
      const unsigned c = ram[at];
      ram[block] = low8((a & b) | (a & c) | (b & c));
      if (block != 0) {
        std::copy_n(ram + block, 4, ram);
      }
    }
  }
  wave.index = 0;
  if (reads) {
    wave.byte = ram[0];
  }
  if (wave.enabled) {
    sound_.active[kWave] = true;
    update_wave(0);
  }
  wave.countdown = low16((wave.period ^ kLongest) + 3);
  start_length(wave, kWaveLength);
}

// ---- the noise's registers ----
void GameBoyChip::write_noise_envelope(std::uint8_t value) {
  Noise& noise = sound_.noise;
  if ((value & kDacBits) == 0) {
    if (sound_.active[kNoise] && (io_[kNr43] & 7) != 0) {
      if (noise.countdown <= 2) {
        ++noise.counter;
      }
      noise.background_counting = false;
    }
    if (!is_color()) {
      noise.background_counting = false;
    }
    io_[kNr42] = value;
    sound_.active[kNoise] = false;
    noise.counting = false;
  } else if (sound_.active[kNoise]) {
    change_envelope(noise, value, io_[kNr42]);
    update_sample(kNoise, noise.output ? noise.volume : std::uint8_t{0}, 0);
  }
}

void GameBoyChip::write_noise_rate(std::uint8_t value) {
  Noise& noise = sound_.noise;
  if (noise.just_reloaded) {
    constexpr std::array<std::uint8_t, 4> kColor = {2, 1, 0, 3};
    constexpr std::array<std::uint8_t, 4> kFirst = {2, 1, 4, 3};
    const unsigned divisor = noise_divisor(value);
    const unsigned extra = (is_color() ? kColor : kFirst)[noise.alignment & 3U];
    noise.countdown = low8(divisor + (divisor == 2 ? 0 : extra));
  }
  if (!is_color()) {
    if (noise.just_reloaded) {
      const auto bit = [](unsigned counter, unsigned rate) { return (counter >> (rate >> 4) & 1) != 0; };
      const unsigned now = noise.counter;
      const unsigned before = (now - 1U) & kCounterMask;
      const unsigned old = io_[kNr43];
      if (!bit(now, old) && bit(now, value) && bit(now, 0x70) && bit(before, old) && !bit(before, value) &&
          bit(before, 0x70)) {
        step_noise(0, noise_feedback());
      }
    }
    change_noise_rate(0xFF); // the bus is high for a moment
  }
  change_noise_rate(value);
}

// The bit of the counter that steps the noise is chosen anew, and what the choice passes on its way can step it too.
void GameBoyChip::change_noise_rate(std::uint8_t value) {
  Noise& noise = sound_.noise;
  const bool old_narrow = noise.narrow;
  const std::uint8_t old = io_[kNr43];
  noise.narrow = (value & 8) != 0;
  io_[kNr43] = value;
  if (((old ^ value) & 0xF0) == 0) {
    return;
  }
  unsigned counter = noise.counter;
  if (!is_color() && noise.just_reloaded) {
    counter |= (counter - 1U) & kCounterMask;
  }
  const auto bit = [counter](unsigned rate) { return (counter >> (rate >> 4) & 1) != 0; };
  const bool before = bit(old);
  const bool between = bit((old & 0x7FU) | (value & 0x80U));
  const bool after = bit(value);
  if (!is_color() && before && !between) {
    noise.feedback = noise_feedback();
  }
  if (before == after && after != between) {
    if (is_color()) {
      if (after) {
        fault_noise_high(old, value, old_narrow);
      } else {
        fault_noise_low(old, value);
      }
    } else if (!after) {
      clock_noise(0);
    }
  } else if (!before && after) {
    if (is_color()) {
      step_noise(0, noise_feedback());
    } else {
      const bool narrow = noise.narrow;
      noise.narrow = true;
      clock_noise(0);
      noise.narrow = narrow;
      if ((value & 0xF0) <= 0x20 && between && (counter & 8) == 0) {
        step_noise(0, noise_feedback());
        const unsigned high = narrow ? 0x4040 : 0x4000;
        const unsigned rest = noise.lfsr & ~high;
        noise.lfsr = low16(rest | (rest & high >> 1) << 1);
      }
    }
  } else if (!is_color() && (value & 0xF0) <= 0x20 && !between && !after && !before && (counter & 8) != 0) {
    step_noise(0, noise_feedback());
  }
  if (!is_color() && between && !after) {
    noise.feedback = noise_feedback();
  }
}

// What one Color does, where others differ: the bits of neighbouring stages mix.
void GameBoyChip::fault_noise_high(std::uint8_t old, std::uint8_t value, bool old_narrow) {
  Noise& noise = sound_.noise;
  if ((value & 0x80) == 0) {
    step_noise(0, noise_feedback());
    return;
  }
  const unsigned from = old >> 4U & 7;
  const unsigned to = value >> 4U & 7;
  if ((from ^ 7) + to <= 7 && ((from ^ 7) & to) == 0) {
    return;
  }
  unsigned lfsr = (noise.lfsr & ~0x80U) | (noise.lfsr >> 1U & 0x80);
  if (to == 3 && (from == 0 || from == 4 || from == 2)) {
    unsigned kept = 0x545;
    if (from == 2) {
      kept = 0x555 | ((lfsr & 0xC) == 0xC ? 8U : 0U) | ((lfsr & 0xC00) == 0xC00 ? 0x800U : 0U);
    }
    noise.lfsr = low16(lfsr & (lfsr >> 1 | kept));
    update_noise(0);
    lfsr = noise.lfsr;
  }
  if (!noise.narrow && old_narrow && noise.stepped_narrow) {
    lfsr = (lfsr & ~0x40U) | (noise.bit_7_before ? 0x40U : 0U);
  }
  noise.lfsr = low16(lfsr | (noise.narrow ? 0x4040U : 0x4000U));
  noise.stepped_narrow = noise.narrow;
}

void GameBoyChip::fault_noise_low(std::uint8_t old, std::uint8_t value) {
  // By the old rate, from 0 to 5, and the new one, from 8 to D.
  constexpr std::array<std::array<std::uint8_t, 6>, 6> kFaults = {{{0, 0, 4, 2, 2, 2},
                                                                   {0, 0, 2, 4, 2, 2},
                                                                   {1, 2, 0, 1, 5, 3},
                                                                   {0, 0, 0, 0, 2, 2},
                                                                   {0, 2, 2, 2, 0, 0},
                                                                   {6, 0, 2, 2, 0, 0}}};
  Noise& noise = sound_.noise;
  const unsigned from = old >> 4U & 7;
  const unsigned to = value >> 4U & 7;
  const unsigned fault = (value & 0x80) != 0 && from < 6 && to < 6 ? kFaults[from][to] : 0U;
  const unsigned before = noise.lfsr;
  const auto clear = [&noise](unsigned bits) { noise.lfsr = low16(noise.lfsr & ~bits); };
  if (fault == 5) {
    if ((before & 3) == 2) {
      clear(noise.narrow ? 0x4040 : 0x4000);
    }
    if ((noise.lfsr & 0x19) == 8) {
      clear(8);
    }
  }
  if (fault == 3 || fault == 5) { // no step, but the output takes the next bit
    noise.lfsr = low16((noise.lfsr & ~1U) | (noise.lfsr >> 1U & 1));
    update_noise(0);
    noise.stepped_narrow = noise.narrow;
    return;
  }
  step_noise(0, noise_feedback());
  switch (fault) {
  case 6: {
    const unsigned low = noise.lfsr & 0x71;
    if ((noise.narrow && low == 0x20) || low == 0x61) {
      clear(0x20);
    }
    const unsigned high = noise.lfsr & 0x7001;
    if (high == 0x2000 || high == 0x6001) {
      clear(0x2000);
    }
    [[fallthrough]];
  }
  case 1:
    if ((noise.lfsr & 3) == 2) {
      clear(2);
    }
    break;
  case 2:
    clear(~(before | 1U));
    break;
  case 4:
    clear(~before & (noise.narrow ? 0x2022U : 0x2002U));
    break;
  default:
    break;
  }
}

// The first step after a start comes at a time that depends on what the counter did before.
void GameBoyChip::prepare_noise() {
  Noise& noise = sound_.noise;
  const bool active = sound_.active[kNoise];
  if (!is_color()) {
    noise.feedback = false;
  }
  noise.counting = (io_[kNr42] & kDacBits) != 0;
  const bool started_without_dac = noise.started_without_dac;
  noise.started_without_dac = !noise.counting;
  const bool was_counting = noise.background_counting;
  noise.background_counting = true;
  unsigned divisor = io_[kNr43] & 7;
  const unsigned phase = noise.alignment & 3;
  bool step = false;
  bool early = false;

  if (divisor > 1 && noise.countdown == 1) {
    noise.counter = (noise.counter + 1U) & kCounterMask;
  } else if (noise.countdown == 2 && phase == 0 && active) {
    if (divisor == 0) {
      divisor = 8;
    } else if (divisor == 1) {
      early = !noise.did_step;
      const unsigned mask = 1U << (io_[kNr43] >> 4U);
      const bool before = (noise.counter & mask) != 0;
      noise.counter = (noise.counter + 1U) & kCounterMask;
      step = !before && (noise.counter & mask) != 0;
    }
  }

  int countdown = static_cast<int>(divisor * 4 + 6);
  if ((phase & 1) != 0) {
    if (divisor == 0) {
      countdown += is_color() && was_counting ? -1 : 1;
    } else if ((phase & 2) != 0) {
      countdown += divisor == 1 && !active ? 1 : -3;
    } else {
      countdown -= divisor == 1 && active ? 5 : 1;
    }
  } else if (divisor != 0) {
    if ((phase & 2) != 0) {
      countdown -= 2;
    } else if (divisor > 1 || (active && (io_[kNr43] & 0xF0) == 0)) {
      countdown -= 4;
    }
  }
  if (divisor > 1) {
    if (!noise.counting && phase == 0) {
      countdown += 4;
    }
  } else if (was_counting && !active && phase == 0) {
    if (divisor != 0) {
      countdown -= 4;
    } else if (started_without_dac) {
      countdown += 28;
    }
  }
  if (early) {
    countdown -= 4;
  }
  noise.countdown = static_cast<std::uint8_t>(countdown & 0xFF);
  noise.lfsr = divisor == 0 && active && phase == 3 ? 0x0055 : 0;
  if (step) {
    step_noise(0, noise_feedback());
  }
}

void GameBoyChip::write_noise_control(std::uint8_t value) {
  constexpr std::uint8_t kFirstDelay = 6;
  Noise& noise = sound_.noise;
  if ((value & 0x80) != 0) {
    noise.envelope.locked = noise.envelope.clock = false;
    if (!is_color() && (noise.alignment & 3) != 0) {
      noise.delayed_start = kFirstDelay;
    } else {
      noise.lfsr = 0;
      prepare_noise();
      noise.volume = io_[kNr42] >> 4;
      noise.output = false;
      noise.envelope_count = io_[kNr42] & 7;
      noise.did_step = (noise.alignment & 3) == 2;
      if ((io_[kNr42] & kDacBits) != 0) {
        sound_.active[kNoise] = true;
        update_sample(kNoise, 0, 0);
      }
      start_length(noise, kShortLength);
    }
  }
  change_length(kNoise, noise, value, kShortLength);
}

} // namespace vitrine::devices
