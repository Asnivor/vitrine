// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/bus/apple2/mockingboard/mockingboard.h"

namespace vitrine::devices {

Mockingboard::Mockingboard(int chip_hz, int host_hz) {
  for (auto& half : halves_) {
    half.ay.set_variant(Ay3891x::Variant::AY_3_8913);
    half.ay.init_variable(chip_hz, host_hz);
  }
  halves_[0].ay.set_pan(Ay3891x::Pan::Left);
  halves_[1].ay.set_pan(Ay3891x::Pan::Right);
  reset();
}

void Mockingboard::reset() {
  for (auto& half : halves_) {
    half.via.reset();
    half.ay.reset();
    half.mode = kIdle;
    half.data = 0;
    half.selected = false;
  }
}

void Mockingboard::write(std::uint8_t offset, std::uint8_t value, StereoSynth& synth, int time) {
  auto& [via, ay, mode, data, selected] = half(offset);
  via.write(offset & 15, value);

  // Nothing else drives the ports: a line that is an input rests high, and /RESET with it.
  via.b.p = static_cast<std::uint8_t>((via.b.or_ & via.b.ddr) | ~via.b.ddr);
  via.a.p = static_cast<std::uint8_t>((via.a.or_ & via.a.ddr) | ~via.a.ddr);
  const std::uint8_t lines = via.b.p & via.b.ddr & 3;
  if ((via.b.p & 4) == 0) {
    ay.update(synth, time);
    ay.reset();
    mode = kIdle;
    selected = false;
    return;
  }
  const bool changed = lines != mode || via.a.p != data;
  mode = lines;
  data = via.a.p;
  switch (lines) {
  case kLatch:
    selected = data < 16;
    if (selected) {
      ay.select_register(data);
    }
    break;
  case kWrite:
    // (writing the envelope's shape again would start it again)
    if (selected && changed) {
      ay.update(synth, time);
      ay.write(data);
    }
    break;
  default:
    break;
  }
}

void Mockingboard::end_frame(StereoSynth& synth, int frame_length) {
  for (auto& half : halves_) {
    half.ay.end_frame(synth, frame_length);
  }
}

void Mockingboard::sync_state(emu::StateArchive& ar) {
  ar.section("Mockingboard", 1, [&] {
    for (auto& half : halves_) {
      half.via.sync_state(ar);
      half.ay.sync_state(ar);
      ar.sync("Mode", half.mode);
      ar.sync("Data", half.data);
      ar.sync("Selected", half.selected);
    }
  });
}

} // namespace vitrine::devices
