// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/ymopn/ymopn.h"

#include <algorithm>
#include <array>
#include <optional>
#include <ymfm_opn.h>

#include "common/least.h"

namespace vitrine::devices {
namespace {
constexpr int kStopped = 0x3FFFFFFF;
constexpr int kBatch = 64;
} // namespace

struct YmOpn::Engine final : ymfm::ymfm_interface {
  Engine(int multiplier, std::span<const std::uint8_t> rhythm)
      : scale_(multiplier), rhythm_(rhythm.begin(), rhythm.end()) {
    if (rhythm.empty()) {
      opn_.emplace(*this);
      opn_->set_fidelity(ymfm::OPN_FIDELITY_MIN);
    } else {
      opna_.emplace(*this);
      opna_->set_fidelity(ymfm::OPN_FIDELITY_MIN);
      ram_.resize(0x200000); // MAME pc8801fh_state::opna_map
    }
  }

  void ymfm_set_timer(std::uint32_t timer, std::int32_t duration) override {
    deadline_[timer] = duration < 0 ? kStopped : time_ + duration;
  }
  void ymfm_set_busy_end(std::uint32_t clocks) override { busy_ = time_ + static_cast<int>(clocks); }
  bool ymfm_is_busy() override { return time_ < busy_; }
  void ymfm_update_irq(bool asserted) override { irq_ = asserted; }
  std::uint8_t ymfm_external_read(ymfm::access_class type, std::uint32_t address) override {
    if (type == ymfm::ACCESS_IO) {
      return external_read ? external_read(static_cast<int>(address & 1)) : ports_[address & 1];
    }
    if (type == ymfm::ACCESS_ADPCM_B && !ram_.empty()) {
      return ram_[address & 0x1FFFFF];
    }
    return address < rhythm_.size() ? rhythm_[address] : 0xFF;
  }
  void ymfm_external_write(ymfm::access_class type, std::uint32_t address, std::uint8_t value) override {
    if (type == ymfm::ACCESS_IO) {
      if (external_write) {
        external_write(static_cast<int>(address & 1), value);
      }
    } else if (type == ymfm::ACCESS_ADPCM_B && !ram_.empty()) {
      ram_[address & 0x1FFFFF] = value;
    }
  }

  template <class Chip>
  void render(Chip& chip, int end, StereoSynth& synth) {
    // ymfm_opn.h specifies /24 and /48 at minimum fidelity.
    constexpr int kPeriod = Chip::FM_OUTPUTS == 1 ? 24 : 48;
    std::array<typename Chip::output_data, kBatch> samples;
    while (sample_ < end) {
      const int count = std::min(kBatch, (end - sample_ + kPeriod - 1) / kPeriod);
      chip.generate(samples.data(), static_cast<std::uint32_t>(count));
      for (int i = 0; i < count; ++i) {
        const auto& data = samples[i].data;
        int ssg = 0;
        for (unsigned channel = Chip::FM_OUTPUTS; channel < Chip::OUTPUTS; ++channel) {
          ssg += data[channel];
        }
        const int left = data[0] / 2 + ssg / 4;
        const int right = data[Chip::FM_OUTPUTS - 1] / 2 + ssg / 4;
        synth.add_delta(static_cast<std::uint32_t>(sample_ / scale_), left - left_, right - right_);
        left_ = left;
        right_ = right;
        sample_ += kPeriod;
      }
    }
  }

  void advance(int end, StereoSynth& synth) {
    while (time_ < end) {
      time_ = least(end, deadline_[0], deadline_[1]);
      if (opn_) {
        render(*opn_, time_, synth);
      } else {
        render(*opna_, time_, synth);
      }
      for (unsigned timer = 0; timer < 2; ++timer) {
        if (deadline_[timer] == time_) {
          deadline_[timer] = kStopped;
          m_engine->engine_timer_expired(timer);
        }
      }
    }
  }

  int scale_;
  std::vector<std::uint8_t> rhythm_, ram_;
  std::optional<ymfm::ym2203> opn_;
  std::optional<ymfm::ym2608> opna_;
  std::array<int, 2> deadline_{kStopped, kStopped};
  std::array<std::uint8_t, 2> ports_{255, 255};
  std::function<std::uint8_t(int)> external_read;
  std::function<void(int, std::uint8_t)> external_write;
  int time_ = 0, busy_ = 0, sample_ = 0, left_ = 0, right_ = 0;
  bool irq_ = false;
};

YmOpn::YmOpn(int multiplier, std::span<const std::uint8_t> rhythm)
    : engine_(std::make_unique<Engine>(multiplier, rhythm)) {
  reset();
}

YmOpn::~YmOpn() = default;

void YmOpn::reset() {
  auto& chip = *engine_;
  chip.deadline_.fill(kStopped);
  chip.irq_ = false;
  chip.busy_ = 0;
  if (chip.opn_) {
    chip.opn_->reset();
  } else {
    chip.opna_->reset();
  }
}

void YmOpn::run_to(int cycle, StereoSynth& synth) { engine_->advance(cycle * engine_->scale_, synth); }

void YmOpn::end_frame() {
  auto& chip = *engine_;
  for (int& deadline : chip.deadline_) {
    if (deadline != kStopped) {
      deadline -= chip.time_;
    }
  }
  chip.busy_ = std::max(0, chip.busy_ - chip.time_);
  chip.sample_ -= chip.time_;
  chip.time_ = 0;
}

int YmOpn::next_event() const {
  const auto& chip = *engine_;
  return (std::min(chip.deadline_[0], chip.deadline_[1]) + chip.scale_ - 1) / chip.scale_;
}

bool YmOpn::interrupt() const { return engine_->irq_; }

void YmOpn::inputs(std::uint8_t first, std::uint8_t second) { engine_->ports_ = {first, second}; }

void YmOpn::set_external_io(std::function<std::uint8_t(int)> read, std::function<void(int, std::uint8_t)> write) {
  engine_->external_read = std::move(read);
  engine_->external_write = std::move(write);
}

void YmOpn::write(int port, std::uint8_t value) {
  if (engine_->opn_) {
    engine_->opn_->write(port, value);
  } else {
    engine_->opna_->write(port, value);
  }
}

std::uint8_t YmOpn::read(int port) { return engine_->opn_ ? engine_->opn_->read(port) : engine_->opna_->read(port); }

void YmOpn::sync_state(emu::StateArchive& archive) {
  auto& chip = *engine_;
  archive.section("ymopn", 1, [&] {
    const auto transfer = [&](ymfm::ymfm_saved_state& state) {
      if (chip.opn_) {
        chip.opn_->save_restore(state);
      } else {
        chip.opna_->save_restore(state);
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
    if (chip.opna_) {
      archive.sync_array("adpcm", std::span(chip.ram_));
    }
    archive.sync_array("deadline", std::span(chip.deadline_));
    archive.sync_array("ports", std::span(chip.ports_));
    archive.sync("time", chip.time_);
    archive.sync("busy", chip.busy_);
    archive.sync("sample", chip.sample_);
    archive.sync("left", chip.left_);
    archive.sync("right", chip.right_);
    archive.sync("irq", chip.irq_);
  });
}
} // namespace vitrine::devices
