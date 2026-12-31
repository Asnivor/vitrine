// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/ym2610/ym2610.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <vector>
#include <ymfm_opn.h>

#include "common/least.h"

namespace vitrine::devices {
namespace {

constexpr std::int64_t kStopped = std::numeric_limits<std::int64_t>::max();
constexpr int kBatch = 64;
constexpr int kClocksPerSample = 144;

} // namespace

struct Ym2610::Engine final : ymfm::ymfm_interface {
  Engine(int synth_clocks, int chip_clocks) : numerator(synth_clocks), denominator(chip_clocks), chip(*this) {
    chip.set_fidelity(ymfm::OPN_FIDELITY_MIN); // a sample each 144 clocks, the tones averaged to it
  }

  void ymfm_set_timer(std::uint32_t timer, std::int32_t duration) override {
    deadline[timer] = duration < 0 ? kStopped : time + duration;
  }
  void ymfm_set_busy_end(std::uint32_t clocks) override { busy_end = time + clocks; }
  bool ymfm_is_busy() override { return time < busy_end; }
  void ymfm_update_irq(bool asserted) override { irq = asserted; }
  std::uint8_t ymfm_external_read(ymfm::access_class type, std::uint32_t address) override {
    const std::span<const std::uint8_t> rom = type == ymfm::ACCESS_ADPCM_A   ? samples_a
                                              : type == ymfm::ACCESS_ADPCM_B ? samples_b
                                                                             : std::span<const std::uint8_t>{};
    return address < rom.size() ? rom[address] : 0;
  }

  void render(std::int64_t end, StereoSynth& synth, std::int64_t frame_start) {
    std::array<ymfm::ym2610::output_data, kBatch> samples;
    while (sample_at < end) {
      const auto count =
          static_cast<int>(std::min<std::int64_t>(kBatch, (end - sample_at + kClocksPerSample - 1) / kClocksPerSample));
      chip.generate(samples.data(), static_cast<std::uint32_t>(count));
      for (int i = 0; i < count; ++i) {
        const auto& data = samples[static_cast<std::size_t>(i)].data;
        const int tones = data[2] * tone_gain;
        const int new_left = (data[0] * gain + tones) / 256;
        const int new_right = (data[1] * gain + tones) / 256;
        const std::int64_t at = std::max<std::int64_t>(0, sample_at * numerator / denominator - frame_start);
        synth.add_delta(static_cast<std::uint32_t>(at), new_left - left, new_right - right);
        left = new_left;
        right = new_right;
        sample_at += kClocksPerSample;
      }
    }
  }

  void advance(std::int64_t end, StereoSynth& synth, std::int64_t frame_start) {
    while (time < end) {
      time = least(end, deadline[0], deadline[1]);
      render(time, synth, frame_start);
      for (std::uint32_t timer = 0; timer < 2; ++timer) {
        if (deadline[timer] == time) {
          deadline[timer] = kStopped;
          m_engine->engine_timer_expired(timer);
        }
      }
    }
  }

  int numerator;
  int denominator;
  ymfm::ym2610 chip;
  std::span<const std::uint8_t> samples_a;
  std::span<const std::uint8_t> samples_b;
  std::array<std::int64_t, 2> deadline{kStopped, kStopped};
  std::int64_t time = 0;
  std::int64_t busy_end = 0;
  std::int64_t sample_at = 0;
  int left = 0;
  int right = 0;
  int gain = 256;
  int tone_gain = 256;
  bool irq = false;
};

Ym2610::Ym2610(int synth_clocks, int chip_clocks) : engine_(std::make_unique<Engine>(synth_clocks, chip_clocks)) {
  reset();
}

Ym2610::~Ym2610() = default;

void Ym2610::set_samples(std::span<const std::uint8_t> a, std::span<const std::uint8_t> b) {
  engine_->samples_a = a;
  engine_->samples_b = b;
}

void Ym2610::reset() {
  Engine& engine = *engine_;
  engine.deadline.fill(kStopped);
  engine.irq = false;
  engine.busy_end = 0;
  engine.chip.reset();
}

void Ym2610::run_to(std::int64_t clock, StereoSynth& synth, std::int64_t frame_start) {
  engine_->advance(clock, synth, frame_start);
}

void Ym2610::write(int address, std::uint8_t value) { engine_->chip.write(static_cast<std::uint32_t>(address), value); }

std::uint8_t Ym2610::read(int address) { return engine_->chip.read(static_cast<std::uint32_t>(address)); }

bool Ym2610::interrupt() const { return engine_->irq; }

std::int64_t Ym2610::next_event() const { return std::min(engine_->deadline[0], engine_->deadline[1]); }

void Ym2610::set_gain(int music, int tones) {
  engine_->gain = music;
  engine_->tone_gain = tones;
}

void Ym2610::sync_state(emu::StateArchive& archive) {
  Engine& engine = *engine_;
  archive.section("ym2610", 1, [&] {
    std::vector<std::uint8_t> bytes;
    ymfm::ymfm_saved_state save(bytes, true);
    engine.chip.save_restore(save);
    archive.sync_array("ymfm", std::span(bytes));
    if (archive.is_reading()) {
      ymfm::ymfm_saved_state restore(bytes, false);
      engine.chip.save_restore(restore);
    }
    archive.sync_array("deadline", std::span(engine.deadline));
    archive.sync("time", engine.time);
    archive.sync("busy_end", engine.busy_end);
    archive.sync("sample_at", engine.sample_at);
    archive.sync("left", engine.left);
    archive.sync("right", engine.right);
    archive.sync("irq", engine.irq);
  });
}

} // namespace vitrine::devices
