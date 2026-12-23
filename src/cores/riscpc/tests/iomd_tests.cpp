// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/riscpc/iomd.h"

#include <catch2/catch_test_macros.hpp>

using namespace vitrine::cores::riscpc;

TEST_CASE("IOMD: identity and the power-on interrupt", "[riscpc]") {
  Iomd iomd(Iomd::Kind::kIomd);
  CHECK(iomd.read(0x94, 0) == 0xE7);
  CHECK(iomd.read(0x98, 0) == 0xD4);
  CHECK((iomd.read(0x10, 0) & Iomd::kPowerOn) != 0);
  CHECK_FALSE(iomd.irq());
  iomd.write(0x18, Iomd::kPowerOn, 0);
  CHECK(iomd.irq());
  iomd.write(0x14, Iomd::kPowerOn, 0);
  CHECK_FALSE(iomd.irq());

  Iomd arm7500(Iomd::Kind::kArm7500);
  CHECK(arm7500.read(0x94, 0) == 0x98);
  CHECK(arm7500.read(0x98, 0) == 0x5B);
}

TEST_CASE("IOMD: a timer counts at 2 MHz, latches and interrupts", "[riscpc]") {
  Iomd iomd(Iomd::Kind::kIomd);
  iomd.write(0x40, 0xCF, 0); // 1999: a millisecond
  iomd.write(0x44, 0x07, 0);
  iomd.write(0x48, 0, 0); // go
  iomd.write(0x18, Iomd::kTimer0, 0);
  iomd.write(0x4C, 0, 500 * kTicksPerMicrosecond); // latch
  CHECK((iomd.read(0x40, 500 * kTicksPerMicrosecond) | iomd.read(0x44, 500 * kTicksPerMicrosecond) << 8) == 1000);
  iomd.run_to(999 * kTicksPerMicrosecond);
  CHECK_FALSE(iomd.irq());
  iomd.run_to(1000 * kTicksPerMicrosecond);
  CHECK(iomd.irq());
}

TEST_CASE("IOMD: the keyboard's port takes a byte's time each way", "[riscpc]") {
  Iomd iomd(Iomd::Kind::kIomd);
  CHECK_FALSE(iomd.keyboard().can_receive()); // it is off
  iomd.write(0x08, 0x08, 0);
  REQUIRE(iomd.keyboard().can_receive());
  iomd.keyboard().receive(0x1C, 0);
  iomd.write(0x28, Iomd::kKeyboardReceived, 0);
  iomd.run_to(100 * kTicksPerMicrosecond);
  CHECK_FALSE(iomd.irq());
  iomd.run_to(1000 * kTicksPerMicrosecond);
  CHECK(iomd.irq());
  CHECK(iomd.read(0x04, 1000 * kTicksPerMicrosecond) == 0x1C);
  CHECK_FALSE(iomd.irq());
  CHECK(iomd.polled());

  iomd.write(0x04, 0xED, 1000 * kTicksPerMicrosecond);
  CHECK_FALSE(iomd.keyboard().take_sent());
  iomd.run_to(2000 * kTicksPerMicrosecond);
  CHECK(iomd.keyboard().take_sent() == 0xED);
}

TEST_CASE("IOMD: sound DMA goes from one buffer to the other, and asks for more", "[riscpc]") {
  Iomd iomd(Iomd::Kind::kIomd);
  iomd.write(0x190, 0x80, 0); // clear
  iomd.write(0x190, 0x20, 0); // enable
  CHECK_FALSE(iomd.sound_fetch());
  iomd.write(0x180, 0x10001000, 0); // buffer A: two transfers
  iomd.write(0x184, 0x00000010, 0);
  iomd.write(0x188, 0x10002000, 0); // buffer B: one
  iomd.write(0x18C, 0x00000000, 0);
  iomd.write(0x1F8, 0x10, 0);
  CHECK_FALSE(iomd.irq());
  CHECK(iomd.sound_fetch() == 0x10001000u);
  CHECK(iomd.sound_fetch() == 0x10001010u);
  CHECK(iomd.irq()); // A wants filling again
  CHECK(iomd.sound_fetch() == 0x10002000u);
  CHECK_FALSE(iomd.sound_fetch()); // nobody did
}

TEST_CASE("IOMD: the picture's address wraps from the buffer's end to its start", "[riscpc]") {
  Iomd iomd(Iomd::Kind::kIomd);
  iomd.write(0x1E0, 0x60, 0);
  iomd.write(0x1D8, 0x10000000, 0); // start
  iomd.write(0x1D4, 0x00000FF0, 0); // end
  iomd.write(0x1DC, 0x10000F00, 0); // the first line
  iomd.set_flyback(true);
  CHECK(iomd.video_on());
  CHECK(iomd.video_address() == 0x10000F00);
  CHECK(iomd.video_run() == 0x100);
  iomd.video_advance(0x40);
  CHECK(iomd.video_address() == 0x10000F40);
  iomd.video_advance(0xC0);
  CHECK(iomd.video_address() == 0x10000000);
}
