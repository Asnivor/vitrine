// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/sid/sid.h"

#include "devices/sound/sid/residfp/SID.h"
#include "devices/sound/sid/residfp/State.h"

#include <cmath>

namespace vitrine::devices {

namespace rs = reSIDfp;

struct Sid::Impl {
  rs::SID sid;
};

Sid::Sid(const Config& config) : config_(config), impl_(std::make_unique<Impl>()) {
  auto& s = impl_->sid;
  s.setChipModel(config.chip == Chip::Mos6581 ? rs::MOS6581 : rs::CSG8580);
  s.setCombinedWaveforms(config.combined == CombinedWaveforms::Weak     ? rs::WEAK
                         : config.combined == CombinedWaveforms::Strong ? rs::STRONG
                                                                        : rs::AVERAGE);
  s.setFilter6581Curve(config.filter_6581_curve);
  s.setFilter6581Range(config.filter_6581_range);
  s.setFilter8580Curve(config.filter_8580_curve);
  s.set6581caps(config.caps == Caps6581::Caps2200  ? rs::CAPS2200
                : config.caps == Caps6581::Caps330 ? rs::CAPS330
                                                   : rs::CAPS470);
  s.enableFilter(config.filter);
  s.setSamplingParameters(config.clock_hz, rs::RESAMPLE, config.sample_rate);
  s.reset();
}

Sid::~Sid() = default;

void Sid::reset() { impl_->sid.reset(); }

std::uint8_t Sid::read(int reg) { return impl_->sid.read(reg & 0x1F); }

std::uint8_t Sid::peek(int reg) const { return impl_->sid.peek(reg & 0x1F); }

void Sid::write(int reg, std::uint8_t value) { impl_->sid.write(reg & 0x1F, value); }

void Sid::set_paddles(std::uint8_t x, std::uint8_t y) { impl_->sid.setPaddle(x, y); }

void Sid::input(int value) { impl_->sid.input(value); }

int Sid::clock(unsigned cycles, std::int16_t* out) {
  return cycles == 0 ? 0 : impl_->sid.clock(cycles, out);
}

// The resampler steps in whole 1024ths of a cycle (rounded down), so it makes a little more than the nominal
// rate: a thousandth's headroom covers it, and a few samples for the filter's start.
int Sid::max_samples(unsigned cycles) const {
  return static_cast<int>(std::ceil(static_cast<double>(cycles) * config_.sample_rate / config_.clock_hz * 1.001)) + 8;
}

void Sid::sync_state(emu::StateArchive& ar) { rs::State::sync_state(impl_->sid, ar); }

} // namespace vitrine::devices
