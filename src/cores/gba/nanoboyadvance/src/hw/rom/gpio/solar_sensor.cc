// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/src/hw/rom/gpio/solar_sensor.cc, changed for Vitrine (README.md)

#include <nba/rom/gpio/solar_sensor.hh>

namespace nba {

SolarSensor::SolarSensor() {
  SetLightLevel(0x60);
  Reset();
}

void SolarSensor::Reset() {
  old_clk = false;
  counter = 0;
}

auto SolarSensor::Read() -> int {
  return (counter > current_level) ? (1 << Pin::FLG) : 0;
}

void SolarSensor::Write(int value) {
  bool clk = (value & (1 << Pin::CLK)) && GetPortDirection(Pin::CLK) == PortDirection::Out;
  bool rst = (value & (1 << Pin::RST)) && GetPortDirection(Pin::RST) == PortDirection::Out;

  if(rst) {
    counter = 0;
  } else if(old_clk && !clk) {
    counter++;
  }

  old_clk = clk;
}

void SolarSensor::SetLightLevel(u8 level) {
  current_level = 255 - level;
}

} // namespace nba
