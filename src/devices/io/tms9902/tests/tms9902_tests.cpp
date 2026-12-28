// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/tms9902/tms9902.h"

#include <catch2/catch_test_macros.hpp>

#include <bit>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

using vitrine::devices::Tms9902;

void load(Tms9902& chip, int value, int bits) {
  for (int bit = 0; bit < bits; ++bit) {
    chip.write(bit, (value >> bit & 1) != 0);
  }
}

// Two stop bits, no parity, eight data bits, the clock by three; 300 baud from 3 MHz.
void set_up(Tms9902& chip) {
  chip.write(31, true);
  load(chip, 0x43, 8);
  chip.write(13, false);
  load(chip, 0x4D0, 12);
}
constexpr std::int64_t kBit = 2 * 3 * 8 * 0xD0;

std::vector<std::uint8_t> save(Tms9902& chip) {
  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  chip.sync_state(writer);
  std::vector<std::uint8_t> out(bytes.size());
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    out[i] = std::to_integer<std::uint8_t>(bytes[i]);
  }
  return out;
}

void load_state(Tms9902& chip, const std::vector<std::uint8_t>& image) {
  std::vector<std::byte> bytes(image.size());
  for (std::size_t i = 0; i < image.size(); ++i) {
    bytes[i] = static_cast<std::byte>(image[i]);
  }
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  chip.sync_state(reader);
}

void receive_byte(Tms9902& chip, std::uint8_t value, bool stop_bit, std::int64_t now) {
  constexpr std::int64_t kHalf = kBit / 2;
  constexpr std::int64_t kFull = kBit;
  chip.set_input(false);
  chip.advance(now);
  chip.advance(now + kHalf);
  std::int64_t sample = now + kHalf + kFull;
  for (int bit = 0; bit < 8; ++bit) {
    chip.set_input((value & (1 << bit)) != 0);
    chip.advance(sample);
    sample += kFull;
  }
  chip.set_input(stop_bit);
  chip.advance(sample);
}

} // namespace

TEST_CASE("TMS9902: a character goes out at its rate and comes back in", "[tms9902]") {
  Tms9902 chip;
  set_up(chip);
  CHECK(chip.read(22));
  chip.write(16, true);
  load(chip, 0xA5, 8);
  CHECK(chip.read(22)); // at once into the shift register
  CHECK_FALSE(chip.read(23));

  // The output wired to the input.
  std::int64_t now = 0;
  std::vector<bool> bits;
  while (now < 12 * kBit) {
    chip.set_input(chip.output());
    if (now % kBit == kBit / 2) {
      bits.push_back(chip.output());
    }
    now += kBit / 8;
    chip.advance(now);
  }
  CHECK(bits == std::vector<bool>{false, true, false, true, false, false, true, false, true, true, true, true});
  CHECK(chip.read(21));
  int value = 0;
  for (int bit = 0; bit < 8; ++bit) {
    value |= chip.read(bit) ? 1 << bit : 0;
  }
  CHECK(value == 0xA5);
  CHECK_FALSE(chip.read(9));
  CHECK(chip.take_sent() == std::vector<std::uint8_t>{0xA5});
  CHECK_FALSE(chip.interrupt());
}

TEST_CASE("TMS9902: the interval timer", "[tms9902]") {
  Tms9902 chip;
  chip.write(31, true);
  load(chip, 0x43, 8);
  load(chip, 10, 8);
  chip.write(20, true);
  chip.advance(10 * 64 * 3 - 1);
  CHECK_FALSE(chip.interrupt());
  chip.advance(10 * 64 * 3);
  CHECK(chip.interrupt());
  chip.write(20, true);
  CHECK_FALSE(chip.interrupt());
  chip.advance(3 * 10 * 64 * 3);
  CHECK(chip.read(24)); // two more, unanswered
}

TEST_CASE("TMS9902 reset returns software-visible status to idle", "[tms9902]") {
  Tms9902 chip;
  chip.write(31, true);

  CHECK_FALSE(chip.read(21)); // no received character
  CHECK(chip.read(22));       // the transmit buffer is empty
  CHECK(chip.read(23));       // the transmitter is idle
  CHECK_FALSE(chip.read(24)); // no timer error
  CHECK_FALSE(chip.read(25)); // no timer elapsed
  CHECK_FALSE(chip.read(26)); // RTS is inactive
  CHECK_FALSE(chip.read(27)); // DSR is inactive
  CHECK(chip.read(30));       // control, rate or interval loading is pending
  CHECK_FALSE(chip.interrupt());
}

TEST_CASE("TMS9902 request-to-send holds RTS and break forces the line high or low", "[tms9902]") {
  Tms9902 chip;
  chip.write(31, true);

  chip.write(16, true);
  CHECK(chip.read(26));
  CHECK(chip.request_to_send());

  chip.write(17, true);
  CHECK_FALSE(chip.output()); // break is active while RTS is held
  chip.write(17, false);
  CHECK(chip.output()); // clearing break leaves the RTS-held transmitter idle high
  chip.write(16, false);
  CHECK_FALSE(chip.request_to_send());
}

TEST_CASE("TMS9902 interval zero disables the timer and interval one counts once", "[tms9902]") {
  Tms9902 chip;
  chip.write(31, true);
  load(chip, 0x43, 8);
  load(chip, 1, 8);
  chip.write(20, true);

  chip.advance(192 - 1);
  CHECK_FALSE(chip.read(25));
  chip.advance(192);
  CHECK(chip.read(25));

  chip.write(20, true); // writing the timer-enable CRU bit acknowledges elapsed status
  CHECK_FALSE(chip.read(25));
  CHECK_FALSE(chip.read(24));

  chip.write(13, true);
  load(chip, 0, 8);
  chip.advance(1'000);
  CHECK_FALSE(chip.read(25)); // a zero interval has no next timer event
}

TEST_CASE("TMS9902 a missing stop bit sets the framing error", "[tms9902]") {
  Tms9902 chip;
  set_up(chip);
  chip.write(18, true);

  receive_byte(chip, 0xA5, false, 0);

  CHECK(chip.read(21));
  CHECK(chip.read(12));
  CHECK(chip.read(9));
  CHECK(chip.read(31));
  CHECK(chip.interrupt());
  CHECK_FALSE(chip.read(10));
}

TEST_CASE("TMS9902 a second loaded character sets the overrun status", "[tms9902]") {
  Tms9902 chip;
  set_up(chip);
  chip.write(18, true);

  receive_byte(chip, 0xA5, true, 0);
  CHECK(chip.read(21));
  receive_byte(chip, 0x5A, true, 12 * kBit);

  CHECK(chip.read(11));
  CHECK(chip.read(9));
  CHECK(chip.read(21));
  CHECK(chip.read(31));
}

TEST_CASE("TMS9902 odd parity accepts the parity bit for an odd data value", "[tms9902]") {
  Tms9902 chip;
  chip.write(31, true);
  load(chip, 0x73, 8); // odd parity, eight data bits and two stop bits
  chip.write(13, false);
  load(chip, 0x4D0, 12);
  chip.write(18, true);

  constexpr std::int64_t kHalf = kBit / 2;
  constexpr std::int64_t kFull = kBit;
  chip.set_input(false);
  chip.advance(0);
  chip.advance(kHalf);
  std::int64_t sample = kHalf + kFull;
  for (int bit = 0; bit < 8; ++bit) {
    chip.set_input((0xA5 & (1 << bit)) != 0);
    chip.advance(sample);
    sample += kFull;
  }
  chip.set_input(true); // A5h has four ones: the parity bit makes them odd
  chip.advance(sample);
  chip.set_input(true);
  chip.advance(sample + kFull);

  CHECK_FALSE(chip.read(10));
  CHECK_FALSE(chip.read(9));
  chip.write(18, false);
  CHECK_FALSE(chip.read(21));
}

TEST_CASE("TMS9902 receive-enable write acknowledges the received character", "[tms9902]") {
  Tms9902 chip;
  set_up(chip);
  chip.write(18, true);
  receive_byte(chip, 0xA5, true, 0);
  CHECK(chip.read(21));
  CHECK(chip.interrupt());

  chip.write(18, false);
  CHECK_FALSE(chip.read(21));
  CHECK_FALSE(chip.interrupt());
}

TEST_CASE("TMS9902 saved during transmission resumes identically", "[tms9902]") {
  Tms9902 original;
  Tms9902 restored;
  set_up(original);
  set_up(restored);
  original.write(16, true);
  restored.write(16, true);
  load(original, 0xA5, 8);
  load(restored, 0xA5, 8);

  std::int64_t now = 0;
  while (now < 2 * kBit) {
    now += kBit / 8;
    original.set_input(original.output());
    restored.set_input(restored.output());
    original.advance(now);
    restored.advance(now);
  }

  const auto state = save(original);
  load_state(restored, state);
  while (now < 12 * kBit) {
    now += kBit / 8;
    original.set_input(original.output());
    restored.set_input(restored.output());
    original.advance(now);
    restored.advance(now);
    CHECK(original.output() == restored.output());
  }

  CHECK(original.read(21) == restored.read(21));
  CHECK(original.read(22) == restored.read(22));
  CHECK(original.read(23) == restored.read(23));
  CHECK(original.read(31) == restored.read(31));
}
