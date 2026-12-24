// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The parts of the Olivetti M20's board, without its ROM.

#include "cores/m20/keyboard.h"
#include "cores/m20/memory_map.h"
#include "cores/m20/printer_port.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>

using namespace vitrine::cores::m20;

namespace {

constexpr std::int64_t kClock = 4'000'000;
constexpr std::int64_t kCharacterTime = kClock * 11 / 1200;

std::size_t block(unsigned segment, unsigned offset) { return segment * 4 + offset / 0x4000; }

std::size_t key_number(const std::string& name) {
  for (std::size_t key = 0; key < kKeys.size(); ++key) {
    if (name == kKeys[key].control) {
      return key;
    }
  }
  FAIL("no key " << name);
  return 0;
}

} // namespace

TEST_CASE("M20: the address PROMs' maps for both sizes of card", "[m20]") {
  const MemoryMap board(128 * 1024);
  CHECK(board.program(block(0, 0x0000)) == 0x4000);
  CHECK(board.program(block(0, 0xC000)) == 0x10000);
  CHECK(board.data(block(0, 0x4000)) == MemoryMap::kNothing);
  CHECK(board.data(block(1, 0x8000)) == 0x1C000);
  CHECK(board.program(block(3, 0)) == 0); // the picture
  CHECK(board.program(MemoryMap::kRomBlock) == MemoryMap::kNothing);

  const MemoryMap small(224 * 1024);
  CHECK(small.data(block(0, 0x4000)) == 0x24000);
  CHECK(small.data(block(8, 0xC000)) == 0x30000);
  CHECK(small.program(block(8, 0xC000)) == 0x28000);
  CHECK(small.data(block(12, 0)) == 0x34000);

  const MemoryMap large(512 * 1024);
  CHECK(large.data(block(0, 0x8000)) == 0x40000);
  CHECK(large.program(block(8, 0xC000)) == 0x28000);
  CHECK(large.data(block(8, 0xC000)) == 0x30000);
  CHECK(large.data(block(13, 0xC000)) == 0x60000);
  CHECK(large.data(block(15, 0x8000)) == 0x7C000);
  CHECK(large.data(block(15, 0xC000)) == 0x60000);
}

TEST_CASE("M20: every byte of the memory has an address", "[m20]") {
  for (const std::size_t kilobytes : {128, 160, 192, 224, 256, 384, 512}) {
    const std::size_t size = kilobytes * 1024;
    const MemoryMap map(size);
    std::set<std::int32_t> reached;
    for (std::size_t at = 0; at < MemoryMap::kBlocks; ++at) {
      for (const auto place : {map.program(at), map.data(at)}) {
        if (place != MemoryMap::kNothing) {
          CHECK(static_cast<std::size_t>(place) < size);
          reached.insert(place);
        }
      }
    }
    INFO(kilobytes);
    CHECK(reached.size() == size / MemoryMap::kBlockSize);
  }
}

TEST_CASE("M20: the keyboard sends a key's code, with SHIFT, CTRL or COMMAND added", "[m20]") {
  Keyboard keyboard(kClock);
  std::int64_t now = 0;
  const auto press = [&](const char* name, Keyboard::Modifiers modifiers) {
    Keyboard::Keys keys{};
    keys[key_number(name)] = true;
    keyboard.set_keys(keys, modifiers, now);
    CHECK_FALSE(keyboard.take_character(now + kCharacterTime - 1).has_value());
    now += kCharacterTime + 1;
    const auto character = keyboard.take_character(now);
    keyboard.set_keys({}, {}, now);
    return character;
  };
  CHECK(press("Key A", {}) == 0x02);
  CHECK(press("Key A", {.shift = true}) == 0x32);
  CHECK(press("Key A", {.control = true}) == 0x62);
  CHECK(press("Key A", {.command = true}) == 0x92);
  CHECK(press("Key Reset", {.control = true}) == 0x60);
  CHECK(press("Key Return", {}) == 0xC1);
  CHECK(press("Key Pad Divide", {.shift = true}) == 0x03);
}

TEST_CASE("M20: a held key repeats", "[m20]") {
  Keyboard keyboard(kClock);
  Keyboard::Keys keys{};
  keys[key_number("Key X")] = true;
  keyboard.set_keys(keys, {}, 0);
  int characters = 0;
  constexpr std::int64_t kStep = 1000;
  for (std::int64_t now = 0; now < kClock; now += kStep) {
    if (keyboard.take_character(now)) {
      ++characters;
    }
  }
  CHECK(characters > 5);
  CHECK(characters < 10);
  keyboard.set_keys({}, {}, kClock);
  for (std::int64_t now = kClock; now < 2 * kClock; now += kStep) {
    if (const auto character = keyboard.take_character(now)) {
      CHECK(now < kClock + kCharacterTime); // one that was on its way
    }
  }
}

TEST_CASE("M20: the buzzer sounds at 3100 Hz for 50 ms", "[m20]") {
  Keyboard keyboard(kClock);
  keyboard.receive(0x0A, 0);
  int edges = 0;
  std::int64_t now = 0;
  bool level = keyboard.buzzer(now);
  CHECK(level);
  while (keyboard.next_buzzer_edge(now) != Keyboard::kNever) {
    now = keyboard.next_buzzer_edge(now);
    if (keyboard.buzzer(now) != level) {
      level = !level;
      ++edges;
    }
  }
  CHECK(now == kClock / 20);
  CHECK_FALSE(level);
  CHECK(edges >= 308);
  CHECK(edges <= 310);
}

TEST_CASE("M20: the printer takes a character at the strobe", "[m20]") {
  PrinterPort port(true);
  CHECK_FALSE(port.write(3, 0xA2).has_value()); // port A with its handshake, B an input
  CHECK_FALSE(port.write(3, 0x0D).has_value()); // INTE
  CHECK(port.interrupt());
  CHECK_FALSE(port.write(0, 'M').has_value());
  CHECK_FALSE(port.interrupt());
  CHECK((port.read(2) & 0x80) == 0);
  CHECK(port.write(3, 0x0B) == 'M'); // the strobe
  CHECK(port.interrupt());
  CHECK_FALSE(port.write(3, 0x0A).has_value());
  CHECK((port.read(2) & 0x80) != 0);
}
