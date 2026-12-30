// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/ymopn/ymopn.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

TEST_CASE("YM2203 SSG input and timer A survive a state round trip", "[pc88][ymopn]") {
  vitrine::devices::StereoSynth synth;
  synth.set_rates(4'000'000, 48000);
  vitrine::devices::YmOpn chip;
  chip.inputs(0xFE, 0x7F);
  chip.write(0, 14);
  CHECK(chip.read(1) == 0xFE);
  const auto reg = [&](int index, int data) {
    chip.write(0, static_cast<std::uint8_t>(index));
    chip.write(1, static_cast<std::uint8_t>(data));
  };
  reg(0x24, 255);
  reg(0x25, 3);
  reg(0x27, 5);
  CHECK((chip.read(0) & 128) != 0);
  const int expiry = chip.next_event();
  REQUIRE(expiry == 72);
  chip.run_to(expiry - 1, synth);
  CHECK_FALSE(chip.interrupt());
  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  chip.sync_state(writer);
  chip.run_to(expiry, synth);
  CHECK(chip.interrupt());
  reg(0x27, 16);
  CHECK_FALSE(chip.interrupt());
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  chip.sync_state(reader);
  chip.run_to(expiry, synth);
  CHECK((chip.read(0) & 1) != 0);
  CHECK(chip.interrupt());
}

TEST_CASE("YM2203 reset leaves status clear and ports at the input levels", "[pc88][ymopn]") {
  vitrine::devices::YmOpn chip;
  chip.inputs(0xA5, 0x3C);

  chip.reset();

  CHECK(chip.read(0) == 0);
  chip.write(0, 14);
  CHECK(chip.read(1) == 0xA5);
  chip.write(0, 15);
  CHECK(chip.read(1) == 0x3C);
  CHECK_FALSE(chip.interrupt());
}

TEST_CASE("YM2203 timer A status is set by an expiry and cleared by reset", "[pc88][ymopn]") {
  vitrine::devices::StereoSynth synth;
  synth.set_rates(4'000'000, 48000);
  vitrine::devices::YmOpn chip;
  const auto reg = [&](int index, int data) {
    chip.write(0, static_cast<std::uint8_t>(index));
    chip.write(1, static_cast<std::uint8_t>(data));
  };

  reg(0x24, 255);
  reg(0x25, 3);
  reg(0x27, 0x05); // Load and enable timer A.

  // Timer A counts (1024 - 1023) ticks.  One tick is 12 operator clocks at a /6 prescale.
  CHECK(chip.next_event() == 72);
  chip.run_to(72, synth);
  CHECK((chip.read(0) & 0x01) != 0);
  CHECK(chip.interrupt());

  reg(0x27, 0x14); // Reset timer A's status and stop it.
  CHECK((chip.read(0) & 0x01) == 0);
  CHECK_FALSE(chip.interrupt());
}

TEST_CASE("YM2203 timer B status is set by an expiry and cleared separately", "[pc88][ymopn]") {
  vitrine::devices::StereoSynth synth;
  synth.set_rates(4'000'000, 48000);
  vitrine::devices::YmOpn chip;
  const auto reg = [&](int index, int data) {
    chip.write(0, static_cast<std::uint8_t>(index));
    chip.write(1, static_cast<std::uint8_t>(data));
  };

  reg(0x26, 255);
  reg(0x27, 0x0A); // Load and enable timer B.

  // Timer B counts 16 * (256 - 255) ticks, each at 12 operator clocks /6 prescale.
  REQUIRE(chip.next_event() == 1152);
  chip.run_to(1152, synth);
  CHECK((chip.read(0) & 0x02) != 0);
  CHECK(chip.interrupt());

  reg(0x27, 0x22); // Reset timer B's status and stop it.
  CHECK((chip.read(0) & 0x02) == 0);
  CHECK_FALSE(chip.interrupt());
}

TEST_CASE("YM2203 timers A and B expire in separate status bits", "[pc88][ymopn]") {
  vitrine::devices::StereoSynth synth;
  synth.set_rates(4'000'000, 48000);
  vitrine::devices::YmOpn chip;
  const auto reg = [&](int index, int data) {
    chip.write(0, static_cast<std::uint8_t>(index));
    chip.write(1, static_cast<std::uint8_t>(data));
  };

  reg(0x24, 255);
  reg(0x25, 3);
  reg(0x26, 255);
  reg(0x27, 0x0F); // Load and enable both timers.

  chip.run_to(72, synth);
  CHECK((chip.read(0) & 0x03) == 0x01);
  CHECK(chip.interrupt());
  chip.run_to(1152, synth);
  CHECK((chip.read(0) & 0x03) == 0x03);
}

TEST_CASE("YM2203 timer reload keeps it running and clears its old status", "[pc88][ymopn]") {
  vitrine::devices::StereoSynth synth;
  synth.set_rates(4'000'000, 48000);
  vitrine::devices::YmOpn chip;
  const auto reg = [&](int index, int data) {
    chip.write(0, static_cast<std::uint8_t>(index));
    chip.write(1, static_cast<std::uint8_t>(data));
  };

  reg(0x24, 255);
  reg(0x25, 3);
  reg(0x27, 0x05);
  chip.run_to(72, synth);
  CHECK((chip.read(0) & 0x01) != 0);

  reg(0x27, 0x15); // Reset status, reload and keep timer A enabled.
  CHECK((chip.read(0) & 0x01) == 0);
  CHECK(chip.next_event() == 144);
  chip.run_to(144, synth);
  CHECK((chip.read(0) & 0x01) != 0);
  CHECK(chip.interrupt());
}

TEST_CASE("YM2203 register writes report BUSY until the chip clocks finish", "[pc88][ymopn]") {
  vitrine::devices::StereoSynth synth;
  synth.set_rates(4'000'000, 48000);
  vitrine::devices::YmOpn chip;

  chip.write(0, 14);
  chip.write(1, 0x55);

  // The YM2203's register write busy period is 32 prescaled clocks, or 32 * 6 = 192 chip clocks.
  CHECK((chip.read(0) & 0x80) != 0);
  chip.run_to(191, synth);
  CHECK((chip.read(0) & 0x80) != 0);
  chip.run_to(192, synth);
  CHECK((chip.read(0) & 0x80) == 0);
}

TEST_CASE("YM2203 external SSG callbacks override and observe the two port pins", "[pc88][ymopn]") {
  vitrine::devices::YmOpn chip;
  std::array<std::uint8_t, 2> pins{0x11, 0x22};
  chip.set_external_io([&pins](int port) { return pins[static_cast<std::size_t>(port)]; },
                       [&pins](int port, std::uint8_t value) { pins[static_cast<std::size_t>(port)] = value; });

  chip.write(0, 14);
  CHECK(chip.read(1) == 0x11);
  chip.write(0, 15);
  CHECK(chip.read(1) == 0x22);
  chip.write(0, 7);
  chip.write(1, 0xC0); // both ports as outputs
  chip.write(0, 14);
  chip.write(1, 0x99);
  CHECK(pins[0] == 0x99);
  chip.write(0, 15);
  chip.write(1, 0x66);
  CHECK(pins[1] == 0x66);
}
