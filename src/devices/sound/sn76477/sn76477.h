// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Zsolt Vasvari, Derrick Renaud
// Derived from: MAME @ db241df3f0 src/devices/sound/sn76477.h (the pin interface and the chip's model)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
//   A plain C++ class instead of a MAME device: the pins are the same, the output is generated at a
//   fixed internal sample rate and level changes go to the machine's StereoSynth at their host times.

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <cstdint>

namespace vitrine::devices {

// The Texas Instruments SN76477 complex sound generator ("Super Noise"): one-shot, attack/decay,
// super-low-frequency oscillator, voltage-controlled oscillator, noise generator and noise filter,
// selected and mixed by external logic and programmed by resistors and capacitors.
//
// The model is MAME's (Zsolt Vasvari's software, Derrick Renaud's measurements and formulas): every
// resistor and capacitor pin changes the chip's charging rates and frequencies, and the internal
// sample loop updates six capacitor voltages per output sample. MAME advances it at the machine's
// sample rate; here too it runs at `sample_rate` (Vitrine's 48 kHz) and turns each sample into a
// step in a StereoSynth at the host time it falls on.
//
// Which pins are fitted and what the machine writes to them is the machine's business: the Hector
// writes the 16 AU lines from two address ranges and three mixer bits from its 0x3000 latch, and
// the values in `src/cores/hector/hector.cpp` are MAME's hec2hrp_m.cpp init_sn76477/update_sound.
class Sn76477 {
public:
  // The die's pin numbers, as MAME's header names them.
  static constexpr double kExternalVoltageDisconnect = -1.0;

  explicit Sn76477(int sample_rate = 48000);

  // Power-on: the chip's parameters and internal state as MAME's constructor/device_start leave them.
  void reset();

  // The host clock for run_to(): the machine's master ticks per second.
  void set_host_clock(std::uint64_t host_hz) { host_hz_ = host_hz; }
  // The rate the model advances at (Vitrine's kAudioSampleRate).
  [[nodiscard]] int sample_rate() const { return sample_rate_; }
  // Full scale for levels sent to the StereoSynth (0 leaves it silent, 32767 is full scale).
  void set_output_scale(int scale) { output_scale_ = scale; }

  // ---- logic pins: 0 or 1 ----
  void enable_w(int state);     // pin 9: active low (0 enabled, 1 inhibited)
  void mixer_a_w(int state);    // pin 26
  void mixer_b_w(int state);    // pin 25
  void mixer_c_w(int state);    // pin 27
  void envelope_1_w(int state); // pin 1
  void envelope_2_w(int state); // pin 28
  void vco_w(int state);        // pin 22: 0 external voltage, 1 the SLF
  void noise_clock_w(int state);

  // ---- resistor pins: ohms ----
  void one_shot_res_w(double data);
  void slf_res_w(double data);
  void vco_res_w(double data);
  void noise_clock_res_w(double data); // 0 selects the external noise clock pin
  void noise_filter_res_w(double data);
  void decay_res_w(double data);
  void attack_res_w(double data);
  void amplitude_res_w(double data);
  void feedback_res_w(double data);

  // ---- capacitor pins: farads, or a fixed voltage on them ----
  void one_shot_cap_w(double data);
  void one_shot_cap_voltage_w(double data);
  void slf_cap_w(double data);
  void slf_cap_voltage_w(double data);
  void vco_cap_w(double data);
  void vco_cap_voltage_w(double data);
  void noise_filter_cap_w(double data);
  void noise_filter_cap_voltage_w(double data);
  void attack_decay_cap_w(double data);
  void attack_decay_cap_voltage_w(double data);

  // ---- voltage pins: volts ----
  void vco_voltage_w(double data);
  void pitch_voltage_w(double data);

  // Advance to `host_time` (host ticks since power-on, after `frame_start`), turning every sample
  // the chip produces on the way into a level change in `out` at its time within the frame.
  void run_to(std::uint64_t host_time, std::uint64_t frame_start, StereoSynth& out);
  // A chip-level test helper: produce `count` samples at the internal rate (no synth, no host
  // timing). Does not advance the host sample index.
  void generate(std::int16_t* out, int count);

  void sync_state(emu::StateArchive& ar);

private:
  [[nodiscard]] double compute_one_shot_cap_charging_rate() const;
  [[nodiscard]] double compute_one_shot_cap_discharging_rate() const;
  [[nodiscard]] double compute_slf_cap_charging_rate() const;
  [[nodiscard]] double compute_slf_cap_discharging_rate() const;
  [[nodiscard]] double compute_vco_cap_charging_discharging_rate() const;
  [[nodiscard]] double compute_vco_duty_cycle() const;
  [[nodiscard]] std::uint32_t compute_noise_gen_freq() const;
  [[nodiscard]] double compute_noise_filter_cap_charging_rate() const;
  [[nodiscard]] double compute_noise_filter_cap_discharging_rate() const;
  [[nodiscard]] double compute_attack_decay_cap_charging_rate() const;
  [[nodiscard]] double compute_attack_decay_cap_discharging_rate() const;
  [[nodiscard]] double compute_center_to_peak_voltage_out() const;
  [[nodiscard]] std::uint32_t next_real_noise_bit();
  // One internal output sample, as a signed 16-bit level.
  [[nodiscard]] std::int16_t step_sample();
  void set_cap_voltage(bool& external, double& voltage, double data);

  int sample_rate_ = 48000;
  std::uint64_t host_hz_ = 48000;
  int output_scale_ = 32767;
  std::uint64_t sample_index_ = 0;
  int emitted_ = 0;

  // pins and their programmed values
  std::uint32_t enable_ = 0;
  std::uint32_t envelope_mode_ = 0;
  std::uint32_t vco_mode_ = 0;
  std::uint32_t mixer_mode_ = 0;
  double one_shot_res_ = 0, one_shot_cap_ = 0;
  bool one_shot_cap_voltage_ext_ = false;
  double slf_res_ = 0, slf_cap_ = 0;
  bool slf_cap_voltage_ext_ = false;
  double vco_voltage_ = 0, vco_res_ = 0, vco_cap_ = 0;
  bool vco_cap_voltage_ext_ = false;
  double noise_clock_res_ = 0;
  bool noise_clock_ext_ = false;
  std::uint32_t noise_clock_ = 0;
  double noise_filter_res_ = 0, noise_filter_cap_ = 0;
  bool noise_filter_cap_voltage_ext_ = false;
  double attack_res_ = 0, decay_res_ = 0, attack_decay_cap_ = 0;
  bool attack_decay_cap_voltage_ext_ = false;
  double amplitude_res_ = 0, feedback_res_ = 0, pitch_voltage_ = 0;

  // internal state
  double one_shot_cap_voltage_ = 0;
  std::uint32_t one_shot_running_ff_ = 0;
  double slf_cap_voltage_ = 0;
  std::uint32_t slf_out_ff_ = 0;
  double vco_cap_voltage_ = 0;
  std::uint32_t vco_out_ff_ = 0;
  std::uint32_t vco_alt_pos_edge_ff_ = 0;
  double noise_filter_cap_voltage_ = 0;
  std::uint32_t real_noise_bit_ff_ = 0;
  std::uint32_t filtered_noise_bit_ff_ = 0;
  std::uint32_t noise_gen_count_ = 0;
  double attack_decay_cap_voltage_ = 0;
  std::uint32_t rng_ = 0;
};

} // namespace vitrine::devices
