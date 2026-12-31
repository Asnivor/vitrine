// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/ym2151/ym2151.h"

#include <algorithm>
#include <array>
#include <limits>
#include <span>
#include <vector>
#include <ymfm_opm.h>

#include "common/least.h"

namespace vitrine::devices {
namespace {

constexpr std::int64_t kStopped = std::numeric_limits<std::int64_t>::max();
constexpr int kBatch = 64;
// Two clocks a phi-1 cycle, 32 of those a sample.
constexpr int kClocksPerSample = 64;
// How long after a data write BUSY shows. No document found gives it. It is longer than about 4 clocks: Akumajou
// Dracula's X68030 code writes, reads the status 1 us later, and writes again for as long as that says busy.
constexpr int kBusyDelay = 8;

} // namespace

struct Ym2151::Engine final : ymfm::ymfm_interface {
  Engine() : chip(*this) {}

  void ymfm_set_timer(std::uint32_t timer, std::int32_t duration) override {
    deadline[timer] = duration < 0 ? kStopped : time + duration;
  }
  void ymfm_set_busy_end(std::uint32_t clocks) override {
    // Written while busy, it stays busy; otherwise the flag takes a moment to rise.
    if (time >= busy_end) {
      busy_start = time + kBusyDelay;
    }
    busy_end = time + clocks;
  }
  bool ymfm_is_busy() override { return time >= busy_start && time < busy_end; }
  void ymfm_update_irq(bool asserted) override { irq = asserted; }
  void ymfm_external_write(ymfm::access_class type, std::uint32_t, std::uint8_t value) override {
    if (type == ymfm::ACCESS_IO) {
      pins = value & 3;
    }
  }

  void render(std::int64_t end, StereoSynth& synth, std::int64_t frame_start) {
    std::array<ymfm::ym2151::output_data, kBatch> samples;
    while (sample_at < end) {
      const auto count =
          static_cast<int>(std::min<std::int64_t>(kBatch, (end - sample_at + kClocksPerSample - 1) / kClocksPerSample));
      chip.generate(samples.data(), static_cast<std::uint32_t>(count));
      for (int i = 0; i < count; ++i) {
        const auto& sides = samples[static_cast<std::size_t>(i)].data;
        const int new_left = (mono ? sides[0] + sides[1] : sides[0]) * gain / 256;
        const int new_right = mono ? new_left : sides[1] * gain / 256;
        const std::int64_t at = std::max<std::int64_t>(0, sample_at * synth_clocks / chip_clocks - frame_start);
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

  ymfm::ym2151 chip;
  std::array<std::int64_t, 2> deadline{kStopped, kStopped};
  std::int64_t time = 0;
  std::int64_t busy_start = 0;
  std::int64_t busy_end = 0;
  std::int64_t sample_at = 0;
  std::int64_t synth_clocks = 1; // which take as long as this many of the chip's:
  std::int64_t chip_clocks = 1;
  int left = 0;
  int right = 0;
  int gain = 256;
  int pins = 0;
  bool mono = false;
  bool irq = false;
};

Ym2151::Ym2151() : engine_(std::make_unique<Engine>()) { reset(); }

Ym2151::~Ym2151() = default;

void Ym2151::reset() {
  Engine& engine = *engine_;
  engine.deadline.fill(kStopped);
  engine.irq = false;
  engine.busy_start = 0;
  engine.busy_end = 0;
  engine.pins = 0;
  engine.chip.reset();
}

void Ym2151::run_to(std::int64_t clock, StereoSynth& synth, std::int64_t frame_start) {
  engine_->advance(clock, synth, frame_start);
}

void Ym2151::write_address(std::uint8_t value) { engine_->chip.write_address(value); }

void Ym2151::write_data(std::uint8_t value) { engine_->chip.write_data(value); }

std::uint8_t Ym2151::status() { return engine_->chip.read_status(); }

bool Ym2151::interrupt() const { return engine_->irq; }

int Ym2151::outputs() const { return engine_->pins; }

std::int64_t Ym2151::next_event() const { return std::min(engine_->deadline[0], engine_->deadline[1]); }

void Ym2151::set_synth_clock(std::int64_t synth, std::int64_t chip) {
  engine_->synth_clocks = synth;
  engine_->chip_clocks = chip;
}

void Ym2151::set_gain(int gain) { engine_->gain = gain; }

void Ym2151::set_mono(bool mono) { engine_->mono = mono; }

void Ym2151::sync_state(emu::StateArchive& archive) {
  Engine& engine = *engine_;
  archive.section("ym2151", 1, [&] {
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
    archive.sync("busy_start", engine.busy_start);
    archive.sync("busy_end", engine.busy_end);
    archive.sync("sample_at", engine.sample_at);
    archive.sync("left", engine.left);
    archive.sync("right", engine.right);
    archive.sync("pins", engine.pins);
    archive.sync("irq", engine.irq);
  });
}

} // namespace vitrine::devices
