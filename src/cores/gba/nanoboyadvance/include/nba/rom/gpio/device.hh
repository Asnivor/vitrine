// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/include/nba/rom/gpio/device.hh, changed for Vitrine (README.md)

#pragma once

#include <nba/integer.hh>
#include <nba/archive.hh>

namespace nba {

struct GPIODevice {
  enum class PortDirection {
    In  = 0, // GPIO -> GBA
    Out = 1  // GPIO <- GBA
  };

  virtual ~GPIODevice() = default;

  virtual void Reset() = 0;
  virtual auto Read() -> int = 0;
  virtual void Write(int value) = 0;

  virtual void Sync(Archive& archive) = 0;

  void SetPortDirections(int port_directions) {
    this->port_directions = port_directions;
  }

  auto GetPortDirection(int pin) const -> PortDirection {
    return static_cast<PortDirection>((port_directions >> pin) & 1);
  }

protected:
  int port_directions = 0;
};

} // namespace nba
