// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/vrc7/vrc7.h"

#include <span>
#include <vector>
#include <ymfm_opl.h>

namespace vitrine::devices {
namespace {
constexpr int kCyclesPerSample = 36;
} // namespace

struct Vrc7::Engine final : ymfm::ymfm_interface {
  Engine() : chip(*this) {}

  ymfm::ds1001 chip;
  int sample_at = 0; // the next sample's time in this frame
  int level = 0;
  int gain = 256;
};

Vrc7::Vrc7() : engine_(std::make_unique<Engine>()) { reset(); }

Vrc7::~Vrc7() = default;

void Vrc7::reset() { engine_->chip.reset(); }

void Vrc7::run_to(int time, StereoSynth& synth) {
  Engine& engine = *engine_;
  while (engine.sample_at < time) {
    ymfm::ds1001::output_data sample;
    engine.chip.generate(&sample);
    const int level = sample.data[0] * engine.gain / 256;
    if (level != engine.level) {
      synth.add_delta(static_cast<std::uint32_t>(engine.sample_at), level - engine.level, level - engine.level);
      engine.level = level;
    }
    engine.sample_at += kCyclesPerSample;
  }
}

void Vrc7::end_frame(int time, StereoSynth& synth) {
  run_to(time, synth);
  engine_->sample_at -= time;
}

void Vrc7::write_address(std::uint8_t value) { engine_->chip.write_address(value); }

void Vrc7::write_data(std::uint8_t value) { engine_->chip.write_data(value); }

void Vrc7::set_gain(int gain) { engine_->gain = gain; }

void Vrc7::sync_state(emu::StateArchive& archive) {
  Engine& engine = *engine_;
  archive.section("vrc7", 1, [&] {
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
