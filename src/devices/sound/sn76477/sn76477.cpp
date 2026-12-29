// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Zsolt Vasvari, Derrick Renaud
// Derived from: MAME @ db241df3f0 src/devices/sound/sn76477.cpp (the pin model, the measured formulas and the
//   per-sample capacitor/oscillator update)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "devices/sound/sn76477/sn76477.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace vitrine::devices {
namespace {

constexpr double kResInf = 1.0e30;
constexpr double res_k(double k) { return k * 1.0e3; }
constexpr double cap_u(double u) { return u * 1.0e-6; }
constexpr double cap_n(double n) { return n * 1.0e-9; }

// The capacitor thresholds and gains MAME measured on a real device.
constexpr double kOneShotCapVoltageMin = 0.0;
constexpr double kOneShotCapVoltageMax = 2.5;
constexpr double kOneShotCapVoltageRange = kOneShotCapVoltageMax - kOneShotCapVoltageMin;
constexpr double kSlfCapVoltageMin = 0.33;
constexpr double kSlfCapVoltageMax = 2.37;
constexpr double kSlfCapVoltageRange = kSlfCapVoltageMax - kSlfCapVoltageMin;
constexpr double kVcoMaxExtVoltage = 2.35;
constexpr double kVcoToSlfVoltageDiff = 0.35;
constexpr double kVcoCapVoltageMin = kSlfCapVoltageMin;
constexpr double kVcoCapVoltageMax = kSlfCapVoltageMax + kVcoToSlfVoltageDiff;
constexpr double kVcoCapVoltageRange = kVcoCapVoltageMax - kVcoCapVoltageMin;
constexpr double kVcoDutyCycle50 = 5.0;
constexpr double kVcoMinDutyCycle = 18.0;
constexpr double kNoiseMinClockRes = res_k(10);
constexpr double kNoiseMaxClockRes = 3.3e6;
constexpr double kNoiseCapVoltageMin = 0.0;
constexpr double kNoiseCapVoltageMax = 5.0;
constexpr double kNoiseCapVoltageRange = kNoiseCapVoltageMax - kNoiseCapVoltageMin;
constexpr double kNoiseCapHighThreshold = 3.35;
constexpr double kNoiseCapLowThreshold = 0.74;
constexpr double kAdCapVoltageMin = 0.0;
constexpr double kAdCapVoltageMax = 4.44;
constexpr double kAdCapVoltageRange = kAdCapVoltageMax - kAdCapVoltageMin;
constexpr double kOutCenterLevelVoltage = 2.57;
constexpr double kOutHighClipThreshold = 3.51;
constexpr double kOutLowClipThreshold = 0.715;

// Output gain against the attack/decay cap voltage in 0.1 V steps (measured).
constexpr double kOutPosGain[] = {0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.00, 0.01, 0.03, 0.11,
                                  0.15, 0.19, 0.21, 0.23, 0.26, 0.29, 0.31, 0.33, 0.36, 0.38, 0.41, 0.43,
                                  0.46, 0.49, 0.52, 0.54, 0.57, 0.60, 0.62, 0.65, 0.68, 0.70, 0.73, 0.76,
                                  0.80, 0.82, 0.84, 0.87, 0.90, 0.93, 0.96, 0.98, 1.00};
constexpr double kOutNegGain[] = {0.00,  0.00,  0.00,  0.00,  0.00,  0.00,  0.00,  0.00,  0.00,  -0.01, -0.02, -0.09,
                                  -0.13, -0.15, -0.17, -0.19, -0.22, -0.24, -0.26, -0.28, -0.30, -0.32, -0.34, -0.37,
                                  -0.39, -0.41, -0.44, -0.46, -0.48, -0.51, -0.53, -0.56, -0.58, -0.60, -0.62, -0.65,
                                  -0.67, -0.69, -0.72, -0.74, -0.76, -0.78, -0.81, -0.84, -0.85};

void sync_double(emu::StateArchive& ar, std::string_view name, double& value) {
  auto bits = std::bit_cast<std::uint64_t>(value);
  ar.sync(name, bits);
  value = std::bit_cast<double>(bits);
}

} // namespace

Sn76477::Sn76477(int sample_rate) : sample_rate_(sample_rate > 0 ? sample_rate : 48000), host_hz_(sample_rate) {
  sample_index_ = 0;
  emitted_ = 0;
  reset();
}

void Sn76477::reset() {
  enable_ = 0;
  envelope_mode_ = 0;
  vco_mode_ = 0;
  mixer_mode_ = 0;
  one_shot_res_ = kResInf;
  one_shot_cap_ = 0;
  one_shot_cap_voltage_ext_ = false;
  slf_res_ = kResInf;
  slf_cap_ = 0;
  slf_cap_voltage_ext_ = false;
  vco_voltage_ = 0;
  vco_res_ = kResInf;
  vco_cap_ = 0;
  vco_cap_voltage_ext_ = false;
  noise_clock_res_ = kResInf;
  noise_clock_ext_ = false;
  noise_clock_ = 0;
  noise_filter_res_ = kResInf;
  noise_filter_cap_ = 0;
  noise_filter_cap_voltage_ext_ = false;
  attack_res_ = kResInf;
  decay_res_ = kResInf;
  attack_decay_cap_ = 0;
  attack_decay_cap_voltage_ext_ = false;
  amplitude_res_ = kResInf;
  feedback_res_ = kResInf;
  pitch_voltage_ = 0;
  // MAME device_start's starting capacitor voltages and noise RNG.
  one_shot_cap_voltage_ = kOneShotCapVoltageMin;
  one_shot_running_ff_ = 0;
  slf_cap_voltage_ = kSlfCapVoltageMin;
  slf_out_ff_ = 0;
  vco_cap_voltage_ = kVcoCapVoltageMin;
  vco_out_ff_ = 0;
  vco_alt_pos_edge_ff_ = 0;
  noise_filter_cap_voltage_ = kNoiseCapVoltageMin;
  real_noise_bit_ff_ = 0;
  filtered_noise_bit_ff_ = 0;
  noise_gen_count_ = 0;
  attack_decay_cap_voltage_ = kAdCapVoltageMin;
  rng_ = 0;
}

// ---- the chip's measured formulas (volts per second, hertz, volts) ----

double Sn76477::compute_one_shot_cap_charging_rate() const {
  if (one_shot_res_ > 0 && one_shot_cap_ > 0) {
    return kOneShotCapVoltageRange / (0.8024 * one_shot_res_ * one_shot_cap_ + 0.002079);
  }
  if (one_shot_cap_ > 0) {
    return 1e-30; // no resistor: no charging current
  }
  if (one_shot_res_ > 0) {
    return 1e30; // no cap: the voltage changes at once
  }
  return 0;
}

double Sn76477::compute_one_shot_cap_discharging_rate() const {
  if (one_shot_res_ > 0 && one_shot_cap_ > 0) {
    return kOneShotCapVoltageRange / (854.7 * one_shot_cap_ + 0.00001795);
  }
  if (one_shot_res_ > 0) {
    return 1e30;
  }
  return 0;
}

double Sn76477::compute_slf_cap_charging_rate() const {
  if (slf_res_ > 0 && slf_cap_ > 0) {
    return kSlfCapVoltageRange / (0.5885 * slf_res_ * slf_cap_ + 0.001300);
  }
  return 0;
}

double Sn76477::compute_slf_cap_discharging_rate() const {
  if (slf_res_ > 0 && slf_cap_ > 0) {
    return kSlfCapVoltageRange / (0.5413 * slf_res_ * slf_cap_ + 0.001343);
  }
  return 0;
}

double Sn76477::compute_vco_cap_charging_discharging_rate() const {
  if (vco_res_ > 0 && vco_cap_ > 0) {
    return 0.64 * 2 * kVcoCapVoltageRange / (vco_res_ * vco_cap_);
  }
  return 0;
}

double Sn76477::compute_vco_duty_cycle() const {
  double duty = 0.5;
  if (vco_voltage_ > 0 && pitch_voltage_ != kVcoDutyCycle50) {
    duty = std::max(0.5 * (pitch_voltage_ / vco_voltage_), kVcoMinDutyCycle / 100.0);
    duty = std::min(duty, 1.0);
  }
  return duty;
}

std::uint32_t Sn76477::compute_noise_gen_freq() const {
  if (noise_clock_res_ >= kNoiseMinClockRes && noise_clock_res_ <= kNoiseMaxClockRes) {
    return static_cast<std::uint32_t>(339100000 * std::pow(noise_clock_res_, -0.8849));
  }
  return 0;
}

double Sn76477::compute_noise_filter_cap_charging_rate() const {
  if (noise_filter_res_ > 0 && noise_filter_cap_ > 0) {
    return kNoiseCapVoltageRange / (0.1571 * noise_filter_res_ * noise_filter_cap_ + 0.00001430);
  }
  if (noise_filter_cap_ > 0) {
    return 1e-30;
  }
  if (noise_filter_res_ > 0) {
    return 1e30;
  }
  return 0;
}

double Sn76477::compute_noise_filter_cap_discharging_rate() const {
  if (noise_filter_res_ > 0 && noise_filter_cap_ > 0) {
    return kNoiseCapVoltageRange / (0.1331 * noise_filter_res_ * noise_filter_cap_ + 0.00001734);
  }
  if (noise_filter_cap_ > 0) {
    return 1e-30;
  }
  if (noise_filter_res_ > 0) {
    return 1e30;
  }
  return 0;
}

double Sn76477::compute_attack_decay_cap_charging_rate() const {
  if (attack_res_ > 0 && attack_decay_cap_ > 0) {
    return kAdCapVoltageRange / (attack_res_ * attack_decay_cap_);
  }
  if (attack_decay_cap_ > 0) {
    return 1e-30;
  }
  if (attack_res_ > 0) {
    return 1e30;
  }
  return 0;
}

double Sn76477::compute_attack_decay_cap_discharging_rate() const {
  if (decay_res_ > 0 && attack_decay_cap_ > 0) {
    return kAdCapVoltageRange / (decay_res_ * attack_decay_cap_);
  }
  if (attack_decay_cap_ > 0) {
    return 1e-30;
  }
  if (attack_res_ > 0) {
    return 1e30;
  }
  return 0;
}

double Sn76477::compute_center_to_peak_voltage_out() const {
  if (amplitude_res_ > 0) {
    return 3.818 * (feedback_res_ / amplitude_res_) + 0.03;
  }
  return 0;
}

// ---- pins ----

void Sn76477::enable_w(int state) {
  if (state == static_cast<int>(enable_)) {
    return;
  }
  enable_ = static_cast<std::uint32_t>(state);
  if (enable_ == 0) {
    // falling edge: start the attack phase and the one-shot, whatever the envelope mode
    attack_decay_cap_voltage_ = kAdCapVoltageMin;
    one_shot_running_ff_ = 1;
  }
}

void Sn76477::mixer_a_w(int state) {
  if (state != static_cast<int>((mixer_mode_ >> 0) & 0x01)) {
    mixer_mode_ = (mixer_mode_ & ~0x01u) | (static_cast<std::uint32_t>(state) << 0);
  }
}

void Sn76477::mixer_b_w(int state) {
  if (state != static_cast<int>((mixer_mode_ >> 1) & 0x01)) {
    mixer_mode_ = (mixer_mode_ & ~0x02u) | (static_cast<std::uint32_t>(state) << 1);
  }
}

void Sn76477::mixer_c_w(int state) {
  if (state != static_cast<int>((mixer_mode_ >> 2) & 0x01)) {
    mixer_mode_ = (mixer_mode_ & ~0x04u) | (static_cast<std::uint32_t>(state) << 2);
  }
}

void Sn76477::envelope_1_w(int state) {
  if (state != static_cast<int>((envelope_mode_ >> 0) & 0x01)) {
    envelope_mode_ = (envelope_mode_ & ~0x01u) | (static_cast<std::uint32_t>(state) << 0);
  }
}

void Sn76477::envelope_2_w(int state) {
  if (state != static_cast<int>((envelope_mode_ >> 1) & 0x01)) {
    envelope_mode_ = (envelope_mode_ & ~0x02u) | (static_cast<std::uint32_t>(state) << 1);
  }
}

void Sn76477::vco_w(int state) {
  if (state != static_cast<int>(vco_mode_)) {
    vco_mode_ = static_cast<std::uint32_t>(state);
  }
}

void Sn76477::one_shot_res_w(double data) {
  if (data != one_shot_res_) {
    one_shot_res_ = data;
  }
}

void Sn76477::one_shot_cap_w(double data) {
  if (data != one_shot_cap_) {
    one_shot_cap_ = data;
  }
}

void Sn76477::set_cap_voltage(bool& external, double& voltage, double data) {
  if (data == kExternalVoltageDisconnect) {
    external = false;
  } else if (!external || data != voltage) {
    external = true;
    voltage = data;
  }
}

void Sn76477::one_shot_cap_voltage_w(double data) {
  set_cap_voltage(one_shot_cap_voltage_ext_, one_shot_cap_voltage_, data);
}

void Sn76477::slf_res_w(double data) {
  if (data != slf_res_) {
    slf_res_ = data;
  }
}

void Sn76477::slf_cap_w(double data) {
  if (data != slf_cap_) {
    slf_cap_ = data;
  }
}

void Sn76477::slf_cap_voltage_w(double data) { set_cap_voltage(slf_cap_voltage_ext_, slf_cap_voltage_, data); }

void Sn76477::vco_res_w(double data) {
  if (data != vco_res_) {
    vco_res_ = data;
  }
}

void Sn76477::vco_cap_w(double data) {
  if (data != vco_cap_) {
    vco_cap_ = data;
  }
}

void Sn76477::vco_cap_voltage_w(double data) { set_cap_voltage(vco_cap_voltage_ext_, vco_cap_voltage_, data); }

void Sn76477::vco_voltage_w(double data) {
  if (data != vco_voltage_) {
    vco_voltage_ = data;
  }
}

void Sn76477::pitch_voltage_w(double data) {
  if (data != pitch_voltage_) {
    pitch_voltage_ = data;
  }
}

void Sn76477::noise_clock_w(int state) {
  const auto next = static_cast<std::uint32_t>(state);
  if (next != noise_clock_) {
    noise_clock_ = next;
    if (noise_clock_ != 0 && noise_clock_ext_) {
      real_noise_bit_ff_ = next_real_noise_bit();
    }
  }
}

void Sn76477::noise_clock_res_w(double data) {
  if ((data == 0 && !noise_clock_ext_) || (data != 0 && data != noise_clock_res_)) {
    if (data == 0) {
      noise_clock_ext_ = true;
    } else {
      noise_clock_ext_ = false;
      noise_clock_res_ = data;
    }
  }
}

void Sn76477::noise_filter_res_w(double data) {
  if (data != noise_filter_res_) {
    noise_filter_res_ = data;
  }
}

void Sn76477::noise_filter_cap_w(double data) {
  if (data != noise_filter_cap_) {
    noise_filter_cap_ = data;
  }
}

void Sn76477::noise_filter_cap_voltage_w(double data) {
  set_cap_voltage(noise_filter_cap_voltage_ext_, noise_filter_cap_voltage_, data);
}

void Sn76477::attack_res_w(double data) {
  if (data != attack_res_) {
    attack_res_ = data;
  }
}

void Sn76477::decay_res_w(double data) {
  if (data != decay_res_) {
    decay_res_ = data;
  }
}

void Sn76477::attack_decay_cap_w(double data) {
  if (data != attack_decay_cap_) {
    attack_decay_cap_ = data;
  }
}

void Sn76477::attack_decay_cap_voltage_w(double data) {
  set_cap_voltage(attack_decay_cap_voltage_ext_, attack_decay_cap_voltage_, data);
}

void Sn76477::amplitude_res_w(double data) {
  if (data != amplitude_res_) {
    amplitude_res_ = data;
  }
}

void Sn76477::feedback_res_w(double data) {
  if (data != feedback_res_) {
    feedback_res_ = data;
  }
}

// ---- the noise generator: a 31-bit LFSR, forced to 1 when bits 0-4 and 28 are all zero ----

std::uint32_t Sn76477::next_real_noise_bit() {
  std::uint32_t out = ((rng_ >> 28) & 1) ^ (rng_ & 1);
  if ((rng_ & 0x1000001Fu) == 0) {
    out = 1;
  }
  rng_ = (rng_ >> 1) | (out << 30);
  return out;
}

std::int16_t Sn76477::step_sample() {
  const double sample_rate = static_cast<double>(sample_rate_);
  const double one_shot_charging_step = compute_one_shot_cap_charging_rate() / sample_rate;
  const double one_shot_discharging_step = compute_one_shot_cap_discharging_rate() / sample_rate;
  const double slf_charging_step = compute_slf_cap_charging_rate() / sample_rate;
  const double slf_discharging_step = compute_slf_cap_discharging_rate() / sample_rate;
  const double vco_duty_cycle_multiplier = (1 - compute_vco_duty_cycle()) * 2;
  const double vco_charging_step =
      compute_vco_cap_charging_discharging_rate() / vco_duty_cycle_multiplier / sample_rate;
  const double vco_discharging_step =
      compute_vco_cap_charging_discharging_rate() * vco_duty_cycle_multiplier / sample_rate;
  const double noise_filter_charging_step = compute_noise_filter_cap_charging_rate() / sample_rate;
  const double noise_filter_discharging_step = compute_noise_filter_cap_discharging_rate() / sample_rate;
  const std::uint32_t noise_gen_freq = compute_noise_gen_freq();
  const double attack_decay_charging_step = compute_attack_decay_cap_charging_rate() / sample_rate;
  const double attack_decay_discharging_step = compute_attack_decay_cap_discharging_rate() / sample_rate;
  const double center_to_peak = compute_center_to_peak_voltage_out();

  // one-shot capacitor
  if (!one_shot_cap_voltage_ext_) {
    if (one_shot_running_ff_ != 0) {
      one_shot_cap_voltage_ = std::min(one_shot_cap_voltage_ + one_shot_charging_step, kOneShotCapVoltageMax);
    } else {
      one_shot_cap_voltage_ = std::max(one_shot_cap_voltage_ - one_shot_discharging_step, kOneShotCapVoltageMin);
    }
  }
  if (one_shot_cap_voltage_ >= kOneShotCapVoltageMax) {
    one_shot_running_ff_ = 0;
  }

  // super-low-frequency oscillator
  if (!slf_cap_voltage_ext_) {
    if (slf_out_ff_ == 0) {
      slf_cap_voltage_ = std::min(slf_cap_voltage_ + slf_charging_step, kSlfCapVoltageMax);
    } else {
      slf_cap_voltage_ = std::max(slf_cap_voltage_ - slf_discharging_step, kSlfCapVoltageMin);
    }
  }
  if (slf_cap_voltage_ >= kSlfCapVoltageMax) {
    slf_out_ff_ = 1;
  } else if (slf_cap_voltage_ <= kSlfCapVoltageMin) {
    slf_out_ff_ = 0;
  }

  // voltage-controlled oscillator
  const double vco_cap_voltage_max = (vco_mode_ != 0 ? slf_cap_voltage_ : vco_voltage_) + kVcoToSlfVoltageDiff;
  if (!vco_cap_voltage_ext_) {
    if (vco_out_ff_ == 0) {
      vco_cap_voltage_ = std::min(vco_cap_voltage_ + vco_charging_step, vco_cap_voltage_max);
    } else {
      vco_cap_voltage_ = std::max(vco_cap_voltage_ - vco_discharging_step, kVcoCapVoltageMin);
    }
  }
  if (vco_cap_voltage_ >= vco_cap_voltage_max) {
    if (vco_out_ff_ == 0) {
      vco_alt_pos_edge_ff_ = !vco_alt_pos_edge_ff_;
    }
    vco_out_ff_ = 1;
  } else if (vco_cap_voltage_ <= kVcoCapVoltageMin) {
    vco_out_ff_ = 0;
  }

  // noise generator and filter
  while (noise_clock_ext_ == false && noise_gen_count_ <= noise_gen_freq) {
    noise_gen_count_ += static_cast<std::uint32_t>(sample_rate_);
    real_noise_bit_ff_ = next_real_noise_bit();
  }
  noise_gen_count_ -= noise_gen_freq;
  if (!noise_filter_cap_voltage_ext_) {
    if (real_noise_bit_ff_ != 0) {
      noise_filter_cap_voltage_ = std::min(noise_filter_cap_voltage_ + noise_filter_charging_step, kNoiseCapVoltageMax);
    } else {
      noise_filter_cap_voltage_ =
          std::max(noise_filter_cap_voltage_ - noise_filter_discharging_step, kNoiseCapVoltageMin);
    }
  }
  if (noise_filter_cap_voltage_ >= kNoiseCapHighThreshold) {
    filtered_noise_bit_ff_ = 0;
  } else if (noise_filter_cap_voltage_ <= kNoiseCapLowThreshold) {
    filtered_noise_bit_ff_ = 1;
  }

  // envelope mode picks what charges the attack/decay capacitor
  bool attack_decay_charging = true;
  switch (envelope_mode_) {
  case 0: // VCO
    attack_decay_charging = vco_out_ff_ != 0;
    break;
  case 1: // one-shot
    attack_decay_charging = one_shot_running_ff_ != 0;
    break;
  case 2: // mixer only: never decays
    attack_decay_charging = true;
    break;
  default: // 3: VCO with alternating polarity
    attack_decay_charging = vco_out_ff_ != 0 && vco_alt_pos_edge_ff_ != 0;
    break;
  }
  if (!attack_decay_cap_voltage_ext_) {
    if (attack_decay_charging) {
      if (attack_decay_charging_step > 0) {
        attack_decay_cap_voltage_ = std::min(attack_decay_cap_voltage_ + attack_decay_charging_step, kAdCapVoltageMax);
      } else {
        attack_decay_cap_voltage_ = kAdCapVoltageMax;
      }
    } else {
      if (attack_decay_discharging_step > 0) {
        attack_decay_cap_voltage_ =
            std::max(attack_decay_cap_voltage_ - attack_decay_discharging_step, kAdCapVoltageMin);
      } else {
        attack_decay_cap_voltage_ = kAdCapVoltageMin;
      }
    }
  }

  // mix, unless inhibited or the VCO is saturated
  double voltage_out = kOutCenterLevelVoltage;
  if (enable_ == 0 && vco_cap_voltage_ <= kVcoCapVoltageMax) {
    std::uint32_t mixed = 0;
    switch (mixer_mode_) {
    case 0:
      mixed = vco_out_ff_;
      break;
    case 1:
      mixed = slf_out_ff_;
      break;
    case 2:
      mixed = filtered_noise_bit_ff_;
      break;
    case 3:
      mixed = vco_out_ff_ & filtered_noise_bit_ff_;
      break;
    case 4:
      mixed = slf_out_ff_ & filtered_noise_bit_ff_;
      break;
    case 5:
      mixed = vco_out_ff_ & slf_out_ff_ & filtered_noise_bit_ff_;
      break;
    case 6:
      mixed = vco_out_ff_ & slf_out_ff_;
      break;
    default:
      mixed = 0; // inhibited
      break;
    }
    const int index =
        std::clamp(static_cast<int>(attack_decay_cap_voltage_ * 10.0), 0, static_cast<int>(std::size(kOutPosGain)) - 1);
    if (mixed != 0) {
      voltage_out = kOutCenterLevelVoltage + center_to_peak * kOutPosGain[index];
      voltage_out = std::min(voltage_out, kOutHighClipThreshold);
    } else {
      voltage_out = kOutCenterLevelVoltage + center_to_peak * kOutNegGain[index];
      voltage_out = std::max(voltage_out, kOutLowClipThreshold);
    }
  }

  // As MAME's stream: -1 at the low clip, 0 at the centre.
  const double fraction = (voltage_out - kOutLowClipThreshold) / (kOutCenterLevelVoltage - kOutLowClipThreshold) - 1.0;
  const double scaled = std::clamp(fraction * 32767.0, -32768.0, 32767.0);
  return static_cast<std::int16_t>(scaled);
}

void Sn76477::generate(std::int16_t* out, int count) {
  for (int i = 0; i < count; ++i) {
    out[i] = step_sample();
  }
}

void Sn76477::run_to(std::uint64_t host_time, std::uint64_t frame_start, StereoSynth& out) {
  if (host_hz_ == 0) {
    return;
  }
  for (;;) {
    const std::uint64_t sample_time = sample_index_ * host_hz_ / static_cast<std::uint64_t>(sample_rate_);
    if (sample_time >= host_time) {
      break;
    }
    const std::int16_t sample = step_sample();
    const int level = static_cast<int>(static_cast<std::int64_t>(sample) * output_scale_ / 32767);
    const int delta = level - emitted_;
    if (delta != 0) {
      const std::uint64_t relative = sample_time > frame_start ? sample_time - frame_start : 0;
      out.add_delta(static_cast<std::uint32_t>(relative), delta, delta);
      emitted_ = level;
    }
    ++sample_index_;
  }
}

void Sn76477::sync_state(emu::StateArchive& ar) {
  ar.section("sn76477", 1, [&] {
    ar.sync("enable", enable_);
    ar.sync("envelope_mode", envelope_mode_);
    ar.sync("vco_mode", vco_mode_);
    ar.sync("mixer_mode", mixer_mode_);
    sync_double(ar, "one_shot_res", one_shot_res_);
    sync_double(ar, "one_shot_cap", one_shot_cap_);
    ar.sync("one_shot_cap_voltage_ext", one_shot_cap_voltage_ext_);
    sync_double(ar, "slf_res", slf_res_);
    sync_double(ar, "slf_cap", slf_cap_);
    ar.sync("slf_cap_voltage_ext", slf_cap_voltage_ext_);
    sync_double(ar, "vco_voltage", vco_voltage_);
    sync_double(ar, "vco_res", vco_res_);
    sync_double(ar, "vco_cap", vco_cap_);
    ar.sync("vco_cap_voltage_ext", vco_cap_voltage_ext_);
    sync_double(ar, "noise_clock_res", noise_clock_res_);
    ar.sync("noise_clock_ext", noise_clock_ext_);
    ar.sync("noise_clock", noise_clock_);
    sync_double(ar, "noise_filter_res", noise_filter_res_);
    sync_double(ar, "noise_filter_cap", noise_filter_cap_);
    ar.sync("noise_filter_cap_voltage_ext", noise_filter_cap_voltage_ext_);
    sync_double(ar, "attack_res", attack_res_);
    sync_double(ar, "decay_res", decay_res_);
    sync_double(ar, "attack_decay_cap", attack_decay_cap_);
    ar.sync("attack_decay_cap_voltage_ext", attack_decay_cap_voltage_ext_);
    sync_double(ar, "amplitude_res", amplitude_res_);
    sync_double(ar, "feedback_res", feedback_res_);
    sync_double(ar, "pitch_voltage", pitch_voltage_);
    sync_double(ar, "one_shot_cap_voltage", one_shot_cap_voltage_);
    ar.sync("one_shot_running_ff", one_shot_running_ff_);
    sync_double(ar, "slf_cap_voltage", slf_cap_voltage_);
    ar.sync("slf_out_ff", slf_out_ff_);
    sync_double(ar, "vco_cap_voltage", vco_cap_voltage_);
    ar.sync("vco_out_ff", vco_out_ff_);
    ar.sync("vco_alt_pos_edge_ff", vco_alt_pos_edge_ff_);
    sync_double(ar, "noise_filter_cap_voltage", noise_filter_cap_voltage_);
    ar.sync("real_noise_bit_ff", real_noise_bit_ff_);
    ar.sync("filtered_noise_bit_ff", filtered_noise_bit_ff_);
    ar.sync("noise_gen_count", noise_gen_count_);
    sync_double(ar, "attack_decay_cap_voltage", attack_decay_cap_voltage_);
    ar.sync("rng", rng_);
    ar.sync("sample_index", sample_index_);
    ar.sync("emitted", emitted_);
  });
}

} // namespace vitrine::devices
