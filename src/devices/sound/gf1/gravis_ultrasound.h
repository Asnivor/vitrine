// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

// Advanced Gravis' UltraSound with its GF1 chip: 14 to 32 voices that play samples from a megabyte of memory of the
// card's own, each with a volume ramp and a place from left to right, two timers, and a DMA channel that fills the
// memory (README.md). The more voices, the lower the rate: 44.1 kHz with 14 and 19.3 with 32.
class GravisUltrasound {
public:
  static constexpr std::int64_t kNever = INT64_MAX;
  static constexpr std::size_t kMemoryBytes = 0x100000;

  struct Config {
    std::int64_t clock_hz = 1'000'000;
    std::int64_t sound_ticks = 1; // host clocks to one of the synth's
  };
  explicit GravisUltrasound(const Config& config);

  void reset();

  // The card's ports by their place from its first: 0 to Fh, 100h to 107h, and the AdLib's 388h and 389h as 8 and 9.
  std::uint8_t read(int port, std::int64_t time);
  void write(int port, std::uint8_t value, std::int64_t time);

  void run_to(std::int64_t time);
  // Voices are looked at a few samples at a time, which is as late as their interrupts can be.
  [[nodiscard]] std::int64_t next_event() const;

  // The lines that software has chosen, or -1.
  [[nodiscard]] int interrupt_line() const { return interrupt_line_; }
  [[nodiscard]] int dma_channel() const { return dma_channel_; }
  [[nodiscard]] bool interrupt() const;

  [[nodiscard]] bool data_request() const { return dma_left_ > 0; }
  std::uint8_t dma_read(std::int64_t time);
  void dma_write(std::uint8_t value, std::int64_t time);
  void terminal_count();

  // A byte that has been sent to the MIDI connector.
  bool take_midi(std::uint8_t& value);

  void begin_frame(std::int64_t start) { frame_start_ = start; }
  void set_synth(StereoSynth* synth) { synth_ = synth; }
  [[nodiscard]] const std::vector<std::uint8_t>& memory() const { return memory_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kVoices = 32;

  struct Voice {
    std::uint8_t control = 3; // stopped
    std::uint16_t frequency = 0x400;
    // Addresses have nine bits below the point.
    std::uint32_t start = 0;
    std::uint32_t end = 0;
    std::uint32_t current = 0;
    std::uint8_t ramp_rate = 0;
    std::uint8_t ramp_start = 0;
    std::uint8_t ramp_end = 0;
    std::uint16_t volume = 0; // four bits of exponent, eight of fraction, four that the ramp counts in
    std::uint8_t pan = 7;
    std::uint8_t ramp_control = 3;
    std::uint16_t ramp_count = 0;
  };

  [[nodiscard]] std::uint16_t read_register() const;
  std::uint16_t take_interrupt_source();
  void write_register(std::uint16_t value, std::uint16_t mask);
  void write_voice(int index, std::uint16_t value, std::uint16_t mask);
  void write_timer_data(std::uint8_t value, std::int64_t time);
  void write_lines(std::uint8_t value);
  [[nodiscard]] std::uint8_t status() const;
  [[nodiscard]] std::uint8_t timer_status() const;
  void play(std::int64_t time);
  [[nodiscard]] int sample(const Voice& voice) const;
  void step(Voice& voice);
  void step_ramp(Voice& voice);
  void put_level(int left, int right, std::int64_t time);
  void start_transfer(std::int64_t time);
  void count_transfer(std::int64_t time);
  [[nodiscard]] std::uint32_t transfer_address() const;
  [[nodiscard]] std::int64_t sample_ticks() const;
  [[nodiscard]] std::int64_t timer_ticks(int timer) const;

  Config config_;
  StereoSynth* synth_ = nullptr;
  std::int64_t frame_start_ = 0;
  std::vector<std::uint8_t> memory_;
  std::array<Voice, kVoices> voices_{};

  std::uint8_t mix_control_ = 0x03;
  std::uint8_t interrupt_latch_ = 0;
  std::uint8_t dma_latch_ = 0;
  int interrupt_line_ = -1;
  int dma_channel_ = -1;
  std::uint8_t voice_ = 0;
  std::uint8_t register_ = 0;
  std::uint8_t active_ = 14;
  std::uint8_t reset_register_ = 0;
  std::uint32_t memory_address_ = 0;

  std::uint8_t dma_control_ = 0;
  std::uint16_t dma_address_ = 0;
  std::uint32_t dma_moved_ = 0;
  int dma_left_ = 0; // of this turn on the bus
  bool dma_done_ = false;
  std::int64_t dma_event_ = kNever;

  std::uint8_t timer_control_ = 0;
  std::uint8_t timer_index_ = 0;
  std::uint8_t timer_mask_ = 0;
  std::array<std::uint8_t, 2> timer_count_{};
  std::array<std::int64_t, 2> timer_event_{kNever, kNever};
  std::array<bool, 2> timer_expired_{};
  std::array<bool, 2> timer_interrupt_{};

  std::uint8_t midi_ = 0;
  bool midi_sent_ = false;

  std::int64_t sample_event_ = kNever;
  int left_out_ = 0; // what the synth has been given
  int right_out_ = 0;
};

} // namespace vitrine::devices
