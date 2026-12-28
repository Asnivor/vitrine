// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Olivier Galibert
// Derived from: MAME @ db241df3f0 src/devices/sound/votrax.cpp, which also explains where the filters' formulas are
// from Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. A plain class on its clock. The
// filters are worked out once for every setting and then count in whole numbers, so that they give the same on every
// machine.

#include "devices/sound/sc01a/sc01a.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>
#include <tuple>

namespace vitrine::devices {
namespace {

constexpr int kValueBits = 24;
constexpr std::int64_t kOne = std::int64_t{1} << kValueBits;
constexpr int kFactorBits = 28;
constexpr double kPi = std::numbers::pi;

constexpr std::uint8_t kPauses[] = {0x03, 0x3E};
constexpr std::uint8_t kSilence = 0x3F;

template <std::size_t Count>
unsigned bits(std::uint64_t word, const std::array<int, Count>& places) {
  unsigned value = 0;
  for (const int place : places)
    value = value << 1 | static_cast<unsigned>(word >> place & 1);
  return value;
}

// A capacitor of several, of which the value's bits choose.
template <std::size_t Count>
double joined(std::size_t value, const std::array<double, Count>& areas) {
  double total = 0;
  for (std::size_t bit = 0; bit < Count; ++bit)
    total += (value >> bit & 1) != 0 ? areas[bit] : 0;
  return total;
}

std::int64_t factor(double value) {
  return static_cast<std::int64_t>(std::llround(value * static_cast<double>(std::int64_t{1} << kFactorBits)));
}

// The bilinear transform's constant, which keeps the frequency `peak` where it is.
double warp(double peak, double sample_rate) { return 2 * kPi * peak / std::tan(kPi * peak / sample_rate); }

template <std::size_t Size>
void shift_in(std::array<std::int64_t, Size>& history, std::int64_t value) {
  std::copy_backward(history.begin(), history.end() - 1, history.end());
  history[0] = value;
}

template <class Filter, std::size_t Before, std::size_t After>
std::int64_t filtered(const Filter& filter, const std::array<std::int64_t, Before>& in,
                      const std::array<std::int64_t, After>& out) {
  static_assert(Before >= std::tuple_size_v<decltype(filter.in)> && After >= std::tuple_size_v<decltype(filter.out)>);
  std::int64_t total = std::int64_t{1} << (kFactorBits - 1);
  for (std::size_t index = 0; index < filter.in.size(); ++index)
    total += in[index] * filter.in[index];
  for (std::size_t index = 0; index < filter.out.size(); ++index)
    total -= out[index] * filter.out[index];
  return total >> kFactorBits;
}

} // namespace

// ---- the filters ----

struct Sc01a::Tables {
  explicit Tables(int clock_hz) : sample_rate(clock_hz / 18.0), switching(clock_hz / 36.0) {
    constexpr std::array<double, 4> kFirst{2546, 4973, 9861, 19724};
    constexpr std::array<double, 5> kSecond{833, 1663, 3164, 6327, 12654};
    constexpr std::array<double, 4> kSecondWidth{1390, 2965, 5875, 11297};
    constexpr std::array<double, 4> kThird{2226, 4485, 9056, 18111};
    for (std::size_t value = 0; value < first.size(); ++value)
      first[value] = resonator(11247, 11797, 949, 52067, 2280 + joined(value, kFirst), 166272);
    for (std::size_t width = 0; width < kWidths; ++width) {
      const double top = 829 + joined(width, kSecondWidth);
      for (std::size_t value = 0; value < kSeconds; ++value) {
        const double between = 2352 + joined(value, kSecond);
        second[width * kSeconds + value] = resonator(24840, 29154, top, 38180, between, 34270);
        second_noise[width * kSeconds + value] = injection(29154, top, 38180, between);
      }
    }
    for (std::size_t value = 0; value < third.size(); ++value)
      third[value] = resonator(0, 17594, 868, 18828, 8480 + joined(value, kThird), 50019);
    fourth = resonator(0, 28810, 1165, 21457, 8558, 7289);
    last = low_pass(1122, 23131);
    shaper = noise_shaper(15500, 14854, 8450, 9523, 14083);
  }

  // The capacitors are given by their areas, of which only the proportions count: `in` and `over` those of the input
  // and over the first amplifier, `_top` the plain one, `_low` the switched one that stands for a resistance.
  [[nodiscard]] Resonator resonator(double in_top, double in_low, double over_top, double over_low, double between,
                                    double second_over) const {
    const double k0 = in_top / (switching * in_low);
    const double k1 = second_over * over_top / (switching * in_low * between);
    const double k2 = second_over * over_low / (switching * switching * in_low * between);
    const double zc = warp(std::sqrt(std::fabs(k0 * k1 - k2)) / (2 * kPi * k2), sample_rate);
    const double m0 = zc * k0;
    const double m1 = zc * k1;
    const double m2 = zc * zc * k2;
    const double whole = 1 + m1 + m2;
    return {{factor((1 + m0) / whole), factor((3 + m0) / whole), factor((3 - m0) / whole), factor((1 - m0) / whole)},
            {factor((3 + m1 - m2) / whole), factor((3 - m1 - m2) / whole), factor((1 - m1 + m2) / whole)}};
  }

  [[nodiscard]] Injection injection(double in_low, double over_top, double over_low, double between) const {
    const double k0 = switching * over_top;
    const double k1 = switching * (in_low * between / over_top + over_top);
    const double m = 2 * sample_rate * over_low;
    return {{factor((k0 + m) / (k1 + m)), factor((k0 - m) / (k1 + m))}, {factor((k1 - m) / (k1 + m))}};
  }

  // The values on the die would cut at about 150 Hz; recordings have it at about 4 kHz.
  [[nodiscard]] LowPass low_pass(double top, double low) const {
    const double k = low / (switching * top) * (150.0 / 4000.0);
    const double m = warp(1 / (2 * kPi * k), sample_rate) * k;
    return {{factor(1 / (1 + m))}, {factor((1 - m) / (1 + m))}};
  }

  [[nodiscard]] Shaper noise_shaper(double first_over, double between_top, double between_low, double second_over,
                                    double back) const {
    const double k0 = between_top * second_over * between_low / back;
    const double k1 = between_top * (switching * between_low);
    const double k2 = first_over * between_top * second_over / (switching * back);
    const double zc = warp(std::sqrt(1 / k2) / (2 * kPi), sample_rate);
    const double m0 = zc * k0;
    const double m1 = zc * k1;
    const double m2 = zc * zc * k2;
    const double whole = 1 + m1 + m2;
    return {{factor(m0 / whole), 0, factor(-m0 / whole)},
            {factor((2 - 2 * m2) / whole), factor((1 - m1 + m2) / whole)}};
  }

  static constexpr std::size_t kSeconds = 32;
  static constexpr std::size_t kWidths = 16;

  double sample_rate;
  double switching; // of the capacitors
  std::array<Resonator, 16> first{};
  std::array<Resonator, kSeconds * kWidths> second{};
  std::array<Injection, kSeconds * kWidths> second_noise{};
  std::array<Resonator, 16> third{};
  Resonator fourth;
  LowPass last;
  Shaper shaper;
};

Sc01a::Sc01a(std::span<const std::uint8_t> rom, int clock_hz) : tables_(std::make_shared<const Tables>(clock_hz)) {
  std::copy_n(rom.begin(), std::min(rom.size(), rom_.size()), rom_.begin());
  power_on();
}

// ---- the digital half ----

// The chip has no reset: this is a state that its programs start well from.
void Sc01a::power_on() {
  phoneme_ = kSilence;
  inflection_ = 0;
  request_ = true;
  commits_ = false;
  timer_ = 0;
  clocks_ = 0;
  odd_ = false;
  moving_ = {};
  filters_ = {};
  pitch_ = closure_ = divider_ = 0;
  closed_ = true;
  noise_ = 0;
  noise_bit_ = false;
  output_ = 0;
  commit_phoneme();
  for (auto* history : {&voice_1_, &voice_2_, &voice_3_, &both_1_, &both_2_, &both_3_, &both_4_})
    history->fill(0);
  noise_1_.fill(0);
  noise_2_.fill(0);
  noise_3_.fill(0);
  noise_4_.fill(0);
  both_5_.fill(0);
  both_6_.fill(0);
}

void Sc01a::write(std::uint8_t phoneme) {
  constexpr std::int32_t kCommit = 72;
  phoneme_ = phoneme & (kPhonemes - 1);
  request_ = false;
  if (timer_ == 0 || !commits_) {
    timer_ = kCommit;
    commits_ = true;
  }
}

void Sc01a::run(int clocks) {
  while (clocks > 0) {
    int part = std::min(clocks, kSampleClocks - clocks_);
    if (timer_ != 0)
      part = std::min(part, static_cast<int>(timer_));
    clocks -= part;
    clocks_ += part;
    if (timer_ != 0) {
      timer_ -= part;
      if (timer_ == 0)
        timer_over();
    }
    if (clocks_ == kSampleClocks) {
      clocks_ = 0;
      odd_ = !odd_;
      if (odd_)
        update();
      make_sample();
    }
  }
}

void Sc01a::timer_over() {
  if (!commits_) {
    request_ = true;
    return;
  }
  commit_phoneme();
  commits_ = false;
  timer_ = 16 * (now_.duration * 4 + 1) * 4 * 9 + 2;
}

void Sc01a::commit_phoneme() {
  phoneme_clock_ = 0;
  ticks_ = 0;
  for (std::size_t entry = 0; entry < kPhonemes; ++entry) {
    std::uint64_t word = 0;
    for (std::size_t byte = 8; byte-- > 0;)
      word = word << 8 | rom_[entry * 8 + byte];
    if ((word >> 56 & 0x3F) != phoneme_)
      continue;
    const auto four = [word](int bit) {
      return static_cast<std::uint8_t>(bits(word, std::array{bit, bit + 7, bit + 14, bit + 21}));
    };
    now_.first = four(0);
    now_.voice = four(1);
    now_.second = four(2);
    now_.noise_path = four(3);
    now_.second_width = four(4);
    now_.third = four(5);
    now_.noise = four(6);
    now_.voice_delay = static_cast<std::uint8_t>(bits(word, std::array{34, 32, 30, 28}));
    now_.noise_delay = static_cast<std::uint8_t>(bits(word, std::array{35, 33, 31, 29}));
    now_.closure = (word >> 36 & 1) != 0;
    now_.duration = static_cast<std::uint8_t>(bits(~word, std::array{37, 38, 39, 40, 41, 42, 43}));
    now_.pause = std::ranges::find(kPauses, phoneme_) != std::end(kPauses); // on the die, not in the ROM
    if (now_.noise_delay == 0)
      closed_ = now_.closure;
    return;
  }
}

// At 20 kHz.
void Sc01a::update() {
  constexpr std::uint8_t kLastTick = 16;
  constexpr std::uint8_t kDivider = 48;
  constexpr std::uint8_t kAllClosed = 7 << 2;
  if (ticks_ != kLastTick && ++phoneme_clock_ == (now_.duration << 2 | 1)) {
    phoneme_clock_ = 0;
    if (++ticks_ == now_.noise_delay)
      closed_ = now_.closure;
  }

  if (++divider_ == kDivider)
    divider_ = 0;
  // An eighth of the way to where it is to go.
  const auto move = [](std::uint8_t& level, std::uint8_t to) {
    level = static_cast<std::uint8_t>(level - (level >> 3) + (to << 1));
  };
  if (divider_ == 0x28 && (!now_.pause || (filters_.noise == 0 && filters_.voice == 0))) { // 208 Hz
    move(moving_.first, now_.first);
    move(moving_.second, now_.second);
    move(moving_.second_width, now_.second_width);
    move(moving_.third, now_.third);
  }
  if ((divider_ & 15) == 0) { // 625 Hz
    if (ticks_ >= now_.noise_delay) {
      move(moving_.noise, now_.noise);
      move(moving_.noise_path, now_.noise_path);
    }
    if (ticks_ >= now_.voice_delay)
      move(moving_.voice, now_.voice);
  }

  if (!closed_ && (filters_.noise != 0 || filters_.voice != 0)) {
    closure_ = 0;
  } else if (closure_ != kAllClosed) {
    ++closure_;
  }

  ++pitch_;
  if (pitch_ == (0xE0 ^ (inflection_ << 5) ^ (filters_.first << 1)) + 2)
    pitch_ = 0;
  if ((pitch_ & 0xF9) == 0x08)
    commit_filters();

  const bool in = noise_bit_ && noise_ != 0x7FFF;
  noise_ = static_cast<std::uint16_t>((noise_ << 1 & 0x7FFE) | (in ? 1 : 0));
  noise_bit_ = ((noise_ >> 14 ^ noise_ >> 13) & 1) == 0;
}

void Sc01a::commit_filters() {
  filters_.noise = moving_.noise >> 4;
  filters_.noise_path = moving_.noise_path >> 4;
  filters_.voice = moving_.voice >> 4;
  filters_.first = moving_.first >> 4;
  filters_.second = moving_.second >> 3;
  filters_.second_width = moving_.second_width >> 4;
  filters_.third = moving_.third >> 4;
}

// ---- the analog half ----

void Sc01a::make_sample() {
  // The buzz: a sharp fall and rise, and a slope of seven steps.
  constexpr std::array<int, 9> kSevenths{0, -4, 7, 6, 5, 4, 3, 2, 1};
  constexpr std::int64_t kNoise = 5000 * kOne;
  const std::size_t part = pitch_ >> 3;
  shift_in(voice_1_, part < kSevenths.size() ? kOne * kSevenths[part] * filters_.voice / (7 * 15) : 0);
  shift_in(voice_2_, filtered(tables_->first[filters_.first], voice_1_, voice_2_));
  const std::size_t second = filters_.second_width * Tables::kSeconds + filters_.second;
  const Value voice = filtered(tables_->second[second], voice_2_, voice_3_);
  shift_in(voice_3_, voice);

  shift_in(noise_1_, ((pitch_ & 0x40) != 0 && noise_bit_ ? kNoise : -kNoise) * filters_.noise / 15);
  const Value noise = filtered(tables_->shaper, noise_1_, noise_2_);
  shift_in(noise_2_, noise);
  shift_in(noise_3_, noise * filters_.noise_path / 15);
  const Value through = filtered(tables_->second_noise[second], noise_3_, noise_4_);
  shift_in(noise_4_, through);

  shift_in(both_1_, voice + through);
  const Value third = filtered(tables_->third[filters_.third], both_1_, both_2_);
  shift_in(both_2_, third);
  shift_in(both_3_, third + noise * (15 ^ filters_.noise_path) / 15); // what didn't go through the second
  const Value fourth = filtered(tables_->fourth, both_3_, both_4_);
  shift_in(both_4_, fourth);
  shift_in(both_5_, fourth * (7 ^ (closure_ >> 2)) / 7);
  const Value last = filtered(tables_->last, both_5_, both_6_);
  shift_in(both_6_, last);

  constexpr std::int64_t kFull = 32'767 * 35 / 100;
  output_ = static_cast<std::int32_t>(last * kFull / kOne);
}

void Sc01a::sync_levels(emu::StateArchive& archive, Levels& levels) {
  archive.sync("noise", levels.noise);
  archive.sync("noise_path", levels.noise_path);
  archive.sync("voice", levels.voice);
  archive.sync("first", levels.first);
  archive.sync("second", levels.second);
  archive.sync("second_width", levels.second_width);
  archive.sync("third", levels.third);
}

void Sc01a::sync_state(emu::StateArchive& archive) {
  archive.section("sc01a", 1, [&] {
    archive.sync("phoneme", phoneme_);
    archive.sync("inflection", inflection_);
    archive.sync("request", request_);
    archive.sync("commits", commits_);
    archive.sync("timer", timer_);
    archive.sync("clocks", clocks_);
    archive.sync("odd", odd_);
    archive.sync("duration", now_.duration);
    archive.sync("noise_delay", now_.noise_delay);
    archive.sync("voice_delay", now_.voice_delay);
    archive.sync("phoneme_noise", now_.noise);
    archive.sync("phoneme_noise_path", now_.noise_path);
    archive.sync("phoneme_voice", now_.voice);
    archive.sync("phoneme_first", now_.first);
    archive.sync("phoneme_second", now_.second);
    archive.sync("phoneme_second_width", now_.second_width);
    archive.sync("phoneme_third", now_.third);
    archive.sync("closure_wanted", now_.closure);
    archive.sync("pause", now_.pause);
    sync_levels(archive, moving_);
    sync_levels(archive, filters_);
    archive.sync("phoneme_clock", phoneme_clock_);
    archive.sync("ticks", ticks_);
    archive.sync("pitch", pitch_);
    archive.sync("closure", closure_);
    archive.sync("divider", divider_);
    archive.sync("closed", closed_);
    archive.sync("noise_register", noise_);
    archive.sync("noise_bit", noise_bit_);
    archive.sync_array("voice_1", std::span(voice_1_));
    archive.sync_array("voice_2", std::span(voice_2_));
    archive.sync_array("voice_3", std::span(voice_3_));
    archive.sync_array("noise_1", std::span(noise_1_));
    archive.sync_array("noise_2", std::span(noise_2_));
    archive.sync_array("noise_3", std::span(noise_3_));
    archive.sync_array("noise_4", std::span(noise_4_));
    archive.sync_array("both_1", std::span(both_1_));
    archive.sync_array("both_2", std::span(both_2_));
    archive.sync_array("both_3", std::span(both_3_));
    archive.sync_array("both_4", std::span(both_4_));
    archive.sync_array("both_5", std::span(both_5_));
    archive.sync_array("both_6", std::span(both_6_));
    archive.sync("output", output_);
  });
  if (archive.is_reading()) {
    clocks_ = std::clamp(clocks_, 0, kSampleClocks - 1);
    timer_ = std::max(timer_, 0);
    filters_.first &= 15;
    filters_.second &= 31;
    filters_.second_width &= 15;
    filters_.third &= 15;
    filters_.noise_path &= 15;
  }
}

} // namespace vitrine::devices
