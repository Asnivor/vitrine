// SPDX-FileCopyrightText: Copyright 2026 The NanoBoyAdvance Authors
// SPDX-License-Identifier: GPL-3.0-or-later
// Derived from: NanoBoyAdvance @ 55b5cf0ae3 src/nba/include/nba/rom/gpio/rtc.hh, changed for Vitrine (README.md)

#pragma once

#include <nba/rom/gpio/device.hh>

#include "devices/rtc/s3511/s3511.h"

namespace nba {

namespace core {

struct IRQ;

} // namespace nba::core

struct RTC final : GPIODevice {
  enum class Port {
    SCK,
    SIO,
    CS
  };

  enum class State {
    Command,
    Sending,
    Receiving,
    Complete
  };

  RTC(core::IRQ& irq);

  void Reset() override;
  auto Read() -> int override;
  void Write(int value) override;

  // (Vitrine) The chip itself: Seiko's S-3511A, which the host sets and clocks.
  auto Chip() -> vitrine::devices::S3511& { return chip; }
  // `clocks` of its 32,768 a second.
  void Clock(int clocks);

  void Sync(Archive& archive) override;

private:
  bool ReadSIO();
  void ReceiveCommandSIO();
  void ReceiveBufferSIO();
  void TransmitBufferSIO();

  int current_bit;
  int current_byte;
  int bytes; // of the command

  u8 data;

  struct PortData {
    int sck;
    int sio;
    int cs;
  } port;

  State state;

  core::IRQ& irq;
  vitrine::devices::S3511 chip;
  bool interrupt = false;
};

} // namespace nba
