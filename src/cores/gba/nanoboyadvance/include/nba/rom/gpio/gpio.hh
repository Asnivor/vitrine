// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/include/nba/rom/gpio/gpio.hh, changed for Vitrine (README.md)

#pragma once

#include <nba/rom/gpio/device.hh>
#include <nba/integer.hh>
#include <nba/archive.hh>
#include <memory>
#include <vector>

namespace nba {

struct GPIO {
  GPIO() {
    Reset();
  }

  void Reset();
  void Attach(std::shared_ptr<GPIODevice> device);

  bool IsReadable() const {
    return allow_reads;
  }

  auto Read (u32 address) -> u8;
  void Write(u32 address, u8 value);

  void Sync(Archive& archive);

private:
  enum class Register {
    Data = 0xC4,
    Direction = 0xC6,
    Control = 0xC8
  };

  bool allow_reads;
  u8 rd_mask;
  u8 wr_mask;
  u8 port_data;

  std::vector<std::shared_ptr<GPIODevice>> devices;
};

} // namespace nba
