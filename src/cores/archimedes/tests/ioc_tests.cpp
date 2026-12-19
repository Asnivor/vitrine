// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/archimedes/ioc.h"

#include <catch2/catch_test_macros.hpp>

namespace {
using vitrine::cores::archimedes::Ioc;

TEST_CASE("IOC interval timers reload at 2 MHz and preserve a latched count", "[archimedes]") {
  Ioc ioc;
  ioc.write(Ioc::Timer0 + Ioc::Low, 0x20);
  ioc.write(Ioc::Timer0 + Ioc::High, 0x4e); // 20000 ticks per centisecond
  ioc.write(Ioc::Timer0 + Ioc::Go, 0);
  ioc.write(Ioc::MaskA, Ioc::Timeout0);
  ioc.advance(79999);
  CHECK_FALSE(ioc.irq());
  ioc.write(Ioc::Timer0 + Ioc::Latch, 0);
  ioc.advance(1);
  CHECK(ioc.irq());
  CHECK(ioc.read(Ioc::Timer0 + Ioc::Low) == 1);
  CHECK(ioc.read(Ioc::RequestA) == Ioc::Timeout0);
  ioc.write(Ioc::RequestA, 0xff);
  CHECK_FALSE(ioc.irq());
  CHECK(ioc.read(Ioc::StatusA) == Ioc::Force);
  ioc.advance(160000);
  CHECK(ioc.irq());
}

TEST_CASE("IOC rising flyback edge and level inputs", "[archimedes]") {
  Ioc ioc;
  ioc.write(Ioc::MaskA, Ioc::Flyback);
  ioc.flyback(true);
  CHECK(ioc.irq());
  ioc.write(Ioc::RequestA, Ioc::Flyback);
  ioc.flyback(true);
  CHECK_FALSE(ioc.irq());
  CHECK((ioc.read(Ioc::Control) & 128) != 0);
  ioc.sound(true);
  ioc.write(Ioc::MaskB, Ioc::Sound);
  CHECK(ioc.irq());
  ioc.sound(false);
  CHECK_FALSE(ioc.irq());
  ioc.write(Ioc::MaskF, Ioc::FloppyData);
  ioc.floppy(true, false);
  CHECK(ioc.fiq());
  ioc.floppy(false, true);
  CHECK_FALSE(ioc.fiq());
  ioc.pins(0x3e);
  ioc.write(Ioc::Control, 0x3d);
  CHECK((ioc.read(Ioc::Control) & 3) == 0);
}

TEST_CASE("IOC keyboard link at 31250 baud", "[archimedes]") {
  Ioc ioc;
  ioc.write(Ioc::Timer3, 1);
  ioc.write(Ioc::Timer3 + Ioc::Go, 0);
  ioc.write(Ioc::MaskB, Ioc::TxEmpty);
  ioc.write(Ioc::Serial, 0xff);
  ioc.advance(11 * 256 - 1);
  CHECK_FALSE(ioc.irq());
  ioc.advance(1);
  CHECK(ioc.irq());
  CHECK(ioc.transmitted() == 255);
  CHECK(ioc.transmitted() == -1);
  ioc.write(Ioc::MaskB, Ioc::RxFull);
  ioc.receive(0xfe);
  CHECK(ioc.irq());
  CHECK(ioc.read(Ioc::Serial) == 0xfe);
  CHECK_FALSE(ioc.irq());
}
} // namespace
