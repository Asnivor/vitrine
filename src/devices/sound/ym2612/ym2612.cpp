// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/ym2612/ym2612.h"

#include <algorithm>
#include <array>
#include <limits>
#include <span>
#include <vector>
#include <ymfm_opn.h>

#include "common/least.h"

namespace vitrine::devices {
namespace {

constexpr std::int64_t kStopped = std::numeric_limits<std::int64_t>::max();
constexpr int kBatch = 64;
// Six clocks a phi-1 cycle, 24 of those a sample.
constexpr int kClocksPerSample = 144;

} // namespace

struct Ym2612::Engine final : ymfm::ymfm_interface {
  explicit Engine(Part kind) : part(kind), chip(*this) {}

  void ymfm_set_timer(std::uint32_t timer, std::int32_t duration) override {
    deadline[timer] = duration < 0 ? kStopped : time + duration;
  }
  void ymfm_set_busy_end(std::uint32_t clocks) override {
    busy_end = time + clocks;
  }
  bool ymfm_is_busy() override { return time < busy_end; }
  void ymfm_update_irq(bool asserted) override { irq = asserted; }

  void render(std::int64_t end, StereoSynth& synth, std::int64_t frame_start) {
    std::array<ymfm::ym3438::output_data, kBatch> samples;
    while (sample_at < end) {
      const auto count =
          static_cast<int>(std::min<std::int64_t>(kBatch, (end - sample_at + kClocksPerSample - 1) / kClocksPerSample));
      if (part == Part::kYm2612) {
        chip.ym2612::generate(samples.data(), static_cast<std::uint32_t>(count));
      } else {
        chip.generate(samples.data(), static_cast<std::uint32_t>(count));
      }
      for (int i = 0; i < count; ++i) {
        const int new_left = samples[static_cast<std::size_t>(i)].data[0] * gain / 256;
        const int new_right = samples[static_cast<std::size_t>(i)].data[1] * gain / 256;
        const std::int64_t at = std::max<std::int64_t>(0, sample_at - frame_start);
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

  Part part;
  ymfm::ym3438 chip;
  std::array<std::int64_t, 2> deadline{kStopped, kStopped};
  std::int64_t time = 0;
  std::int64_t busy_end = 0;
  std::int64_t sample_at = 0;
  int left = 0;
  int right = 0;
  int gain = 256;
  bool irq = false;
};

Ym2612::Ym2612(Part part) : engine_(std::make_unique<Engine>(part)) { reset(); }

Ym2612::~Ym2612() = default;

void Ym2612::reset() {
  Engine& engine = *engine_;
  engine.deadline.fill(kStopped);
  engine.irq = false;
  engine.busy_end = 0;
  engine.chip.reset();
}

void Ym2612::run_to(std::int64_t clock, StereoSynth& synth, std::int64_t frame_start) {
  engine_->advance(clock, synth, frame_start);
}

void Ym2612::write_address(int bank, std::uint8_t value) {
  if (bank == 0) {
    engine_->chip.write_address(value);
  } else {
    engine_->chip.write_address_hi(value);
  }
}

void Ym2612::write_data(int bank, std::uint8_t value) {
  if (bank == 0) {
    engine_->chip.write_data(value);
  } else {
    engine_->chip.write_data_hi(value);
  }
}

std::uint8_t Ym2612::status() { return engine_->chip.read_status(); }

bool Ym2612::interrupt() const { return engine_->irq; }

std::int64_t Ym2612::next_event() const { return std::min(engine_->deadline[0], engine_->deadline[1]); }

void Ym2612::set_gain(int gain) { engine_->gain = gain; }

void Ym2612::sync_state(emu::StateArchive& archive) {
  Engine& engine = *engine_;
  archive.section("ym2612", 1, [&] {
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
