// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/ym2413/ym2413.h"

#include <span>
#include <vector>
#include <ymfm_opl.h>

namespace vitrine::devices {
namespace {
constexpr int kClocksPerSample = 72;
} // namespace

struct Ym2413::Engine final : ymfm::ymfm_interface {
  Engine() : chip(*this) {}

  ymfm::ym2413 chip;
  int sample_at = 0; // the next sample's time in this frame
  int level = 0;
  int gain = 256;
};

Ym2413::Ym2413() : engine_(std::make_unique<Engine>()) { reset(); }

Ym2413::~Ym2413() = default;

void Ym2413::reset() { engine_->chip.reset(); }

void Ym2413::run_to(int time, StereoSynth& synth) {
  Engine& engine = *engine_;
  while (engine.sample_at < time) {
    ymfm::ym2413::output_data sample;
    engine.chip.generate(&sample);
    const int level = (sample.data[0] + sample.data[1]) * engine.gain / 256; // the melody's pin and the rhythm's
    if (level != engine.level) {
      synth.add_delta(static_cast<std::uint32_t>(engine.sample_at), level - engine.level, level - engine.level);
      engine.level = level;
    }
    engine.sample_at += kClocksPerSample;
  }
}

void Ym2413::end_frame(int time, StereoSynth& synth) {
  run_to(time, synth);
  engine_->sample_at -= time;
}

void Ym2413::write_address(std::uint8_t value) { engine_->chip.write_address(value); }

void Ym2413::write_data(std::uint8_t value) { engine_->chip.write_data(value); }

void Ym2413::set_gain(int gain) { engine_->gain = gain; }

void Ym2413::sync_state(emu::StateArchive& archive) {
  Engine& engine = *engine_;
  archive.section("ym2413", 1, [&] {
    std::vector<std::uint8_t> bytes;
    ymfm::ymfm_saved_state save(bytes, true);
    engine.chip.save_restore(save);
    archive.sync_array("ymfm", std::span(bytes));
    if (archive.is_reading()) {
      ymfm::ymfm_saved_state restore(bytes, false);
      engine.chip.save_restore(restore);
    }
    archive.sync("sample_at", engine.sample_at);
    archive.sync("level", engine.level);
  });
}

} // namespace vitrine::devices
