// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/ymopl/ymopl.h"

#include <algorithm>
#include <array>
#include <optional>
#include <vector>
#include <ymfm_opl.h>

#include "common/least.h"

namespace vitrine::devices {
namespace {

constexpr int kStopped = 0x3FFFFFFF;
constexpr int kBatch = 64;
constexpr int kOpl2Period = 72; // chip clocks to a sample
constexpr int kOpl3Period = 288;

} // namespace

struct YmOpl::Engine final : ymfm::ymfm_interface {
  Engine(Kind kind, int multiplier) : scale_(multiplier) {
    if (kind == Kind::kOpl2) {
      opl2_.emplace(*this);
    } else {
      opl3_.emplace(*this);
    }
  }

  void ymfm_set_timer(std::uint32_t timer, std::int32_t duration) override {
    deadline_[timer] = duration < 0 ? kStopped : time_ + duration;
  }
  void ymfm_set_busy_end(std::uint32_t clocks) override { busy_ = time_ + static_cast<int>(clocks); }
  bool ymfm_is_busy() override { return time_ < busy_; }
  void ymfm_update_irq(bool asserted) override { irq_ = asserted; }

  template <class Chip>
  void render(Chip& chip, int period, int end, StereoSynth& synth) {
    std::array<typename Chip::output_data, kBatch> samples;
    while (sample_ < end) {
      const int count = std::min(kBatch, (end - sample_ + period - 1) / period);
      chip.generate(samples.data(), static_cast<std::uint32_t>(count));
      for (int i = 0; i < count; ++i) {
        const auto& data = samples[static_cast<std::size_t>(i)].data;
        const int left = data[0] * gains_[0] / 256;
        const int right = data[Chip::OUTPUTS > 1 ? 1 : 0] * gains_[1] / 256;
        synth.add_delta(static_cast<std::uint32_t>(sample_ / scale_), left - left_, right - right_);
        left_ = left;
        right_ = right;
        sample_ += period;
      }
    }
  }

  template <class Chip>
  static std::array<int, 2> one_sample(Chip& chip) {
    typename Chip::output_data sample;
    chip.generate(&sample, 1);
    return {sample.data[0], sample.data[Chip::OUTPUTS > 1 ? 1 : 0]};
  }

  void ring_timers() {
    for (std::uint32_t timer = 0; timer < deadline_.size(); ++timer) {
      if (deadline_[timer] <= time_) {
        deadline_[timer] = kStopped;
        m_engine->engine_timer_expired(timer);
      }
    }
  }

  void advance(int end, StereoSynth& synth) {
    while (time_ < end) {
      time_ = least(end, deadline_[0], deadline_[1]);
      if (opl2_) {
        render(*opl2_, kOpl2Period, time_, synth);
      } else {
        render(*opl3_, kOpl3Period, time_, synth);
      }
      ring_timers();
    }
  }

  // Back to a frame that begins `clocks` later.
  void rebase(int clocks) {
    for (int& deadline : deadline_) {
      if (deadline != kStopped) {
        deadline -= clocks;
      }
    }
    busy_ = std::max(0, busy_ - clocks);
    time_ -= clocks;
  }

  int scale_;
  std::optional<ymfm::ym3812> opl2_;
  std::optional<ymfm::ymf262> opl3_;
  std::array<int, 2> deadline_{kStopped, kStopped};
  std::array<int, 2> gains_{256, 256};
  int time_ = 0, busy_ = 0, sample_ = 0, left_ = 0, right_ = 0;
  bool irq_ = false;
};

YmOpl::YmOpl(Kind kind, int multiplier) : engine_(std::make_unique<Engine>(kind, multiplier)) { reset(); }

YmOpl::~YmOpl() = default;

void YmOpl::reset() {
  Engine& chip = *engine_;
  chip.deadline_.fill(kStopped);
  chip.irq_ = false;
  chip.busy_ = 0;
  if (chip.opl2_) {
    chip.opl2_->reset();
  } else {
    chip.opl3_->reset();
  }
}

void YmOpl::run_to(int time, StereoSynth& synth) { engine_->advance(time * engine_->scale_, synth); }

void YmOpl::end_frame(int length) {
  Engine& chip = *engine_;
  const int clocks = length * chip.scale_;
  chip.rebase(clocks);
  chip.sample_ -= clocks;
}

std::array<int, 2> YmOpl::next_sample() {
  Engine& chip = *engine_;
  const auto sample = chip.opl2_ ? Engine::one_sample(*chip.opl2_) : Engine::one_sample(*chip.opl3_);
  const int clocks = chip.opl2_ ? kOpl2Period : kOpl3Period;
  chip.time_ += clocks;
  chip.ring_timers();
  chip.rebase(clocks);
  return sample;
}

void YmOpl::write(int port, std::uint8_t value) {
  if (engine_->opl2_) {
    engine_->opl2_->write(static_cast<std::uint32_t>(port & 1), value);
  } else {
    engine_->opl3_->write(static_cast<std::uint32_t>(port & 3), value);
  }
}

std::uint8_t YmOpl::read(int port) {
  return engine_->opl2_ ? engine_->opl2_->read(static_cast<std::uint32_t>(port & 1))
                        : engine_->opl3_->read(static_cast<std::uint32_t>(port & 3));
}

bool YmOpl::interrupt() const { return engine_->irq_; }

void YmOpl::set_gain(int left, int right) { engine_->gains_ = {left, right}; }

void YmOpl::sync_state(emu::StateArchive& archive) {
  Engine& chip = *engine_;
  archive.section("ymopl", 1, [&] {
    const auto transfer = [&chip](ymfm::ymfm_saved_state& state) {
      if (chip.opl2_) {
        chip.opl2_->save_restore(state);
      } else {
        chip.opl3_->save_restore(state);
      }
    };
    std::vector<std::uint8_t> bytes;
    ymfm::ymfm_saved_state save(bytes, true);
    transfer(save);
    archive.sync_array("ymfm", std::span(bytes));
    if (archive.is_reading()) {
      ymfm::ymfm_saved_state restore(bytes, false);
      transfer(restore);
    }
    archive.sync_array("deadline", std::span(chip.deadline_));
    archive.sync_array("gains", std::span(chip.gains_));
    archive.sync("time", chip.time_);
    archive.sync("busy", chip.busy_);
    archive.sync("sample", chip.sample_);
    archive.sync("left", chip.left_);
    archive.sync("right", chip.right_);
    archive.sync("irq", chip.irq_);
  });
}

} // namespace vitrine::devices
