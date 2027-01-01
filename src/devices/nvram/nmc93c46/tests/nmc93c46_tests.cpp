// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/nvram/nmc93c46/nmc93c46.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <utility>

namespace vitrine::devices {
namespace {

void send(Nmc93c46& chip, std::uint32_t value, int bits) {
  for (int bit = bits - 1; bit >= 0; --bit) {
    const bool data = (value >> bit & 1) != 0;
    chip.set_lines(true, false, data);
    chip.set_lines(true, true, data);
  }
}

// A start bit, the opcode and the address.
void command(Nmc93c46& chip, std::uint32_t opcode, std::uint32_t address) {
  send(chip, 4 | opcode, 3);
  send(chip, address, 6);
}

void deselect(Nmc93c46& chip) { chip.set_lines(false, false, false); }

int read_word(Nmc93c46& chip) {
  int value = 0;
  for (int i = 0; i < 16; ++i) {
    chip.set_lines(true, false, false);
    chip.set_lines(true, true, false);
    value = value << 1 | static_cast<int>(chip.output());
  }
  return value;
}

} // namespace

TEST_CASE("The 93C46 writes a word only once writing is on", "[nmc93c46]") {
  Nmc93c46 chip;
  command(chip, 1, 5);
  send(chip, 0x1234, 16);
  deselect(chip);
  CHECK(chip.words()[5] == 0xFFFF);

  command(chip, 0, 0x30);
  deselect(chip);
  command(chip, 1, 5);
  send(chip, 0x1234, 16);
  CHECK(chip.words()[5] == 0xFFFF); // not before it is deselected
  deselect(chip);
  CHECK(chip.words()[5] == 0x1234);
  CHECK(chip.output()); // ready

  command(chip, 3, 5);
  deselect(chip);
  CHECK(chip.words()[5] == 0xFFFF);
}

TEST_CASE("The 93C46 reads a zero, its word and then the next", "[nmc93c46]") {
  Nmc93c46 chip;
  std::array<std::uint16_t, Nmc93c46::kWords> words{};
  words.fill(0xFFFF);
  words[62] = 0x8001;
  words[63] = 0x5A3C;
  words[0] = 0x0F0F;
  chip.set_words(words);
  chip.set_lines(true, false, false); // clocks before the start bit do nothing
  chip.set_lines(true, true, false);
  command(chip, 2, 62);
  CHECK_FALSE(chip.output());
  CHECK(read_word(chip) == 0x8001);
  CHECK(read_word(chip) == 0x5A3C);
  CHECK(read_word(chip) == 0x0F0F);
}

TEST_CASE("The 93C46 wired as bytes has 128 of them", "[nmc93c46]") {
  Nmc93c46 chip(Nmc93c46::Organisation::kBytes);
  send(chip, 4, 3); // writing on
  send(chip, 0x60, 7);
  deselect(chip);
  for (const auto& [address, value] : {std::pair{0x7FU, 0x12U}, {0x00U, 0x34U}, {0x01U, 0x56U}}) {
    send(chip, 5, 3);
    send(chip, address, 7);
    send(chip, value, 8);
    deselect(chip);
  }
  CHECK(chip.words()[63] == 0xFF12);
  CHECK(chip.words()[0] == 0x3456);

  send(chip, 6, 3);
  send(chip, 0x7F, 7);
  CHECK(read_word(chip) == 0x1234); // two bytes, one after the other
}

TEST_CASE("The 93C66 reads and writes 16-bit words", "[nmc93c46]") {
  Nmc93c46 chip(Nmc93c46::Organisation::kWords, Nmc93c46::Kind::k93C66);
  std::array<std::uint16_t, 256> words{};
  words.fill(0xFFFF);
  words[255] = 0x1234;
  chip.set_words(words);

  send(chip, 6, 3);
  send(chip, 255, 8);
  CHECK(read_word(chip) == 0x1234);
  CHECK(chip.words().size() == 256);
  deselect(chip);

  send(chip, 4, 3);
  send(chip, 0xC0, 8);
  deselect(chip);
  send(chip, 5, 3);
  send(chip, 254, 8);
  send(chip, 0x5678, 16);
  deselect(chip);
  CHECK(chip.words()[254] == 0x5678);
}

TEST_CASE("The 93C66 has 512 bytes in byte organisation", "[nmc93c46]") {
  Nmc93c46 chip(Nmc93c46::Organisation::kBytes, Nmc93c46::Kind::k93C66);
  send(chip, 4, 3);
  send(chip, 0x180, 9);
  deselect(chip);
  send(chip, 5, 3);
  send(chip, 511, 9);
  send(chip, 0x12, 8);
  deselect(chip);

  CHECK(chip.words().size() == 256);
  CHECK(chip.words()[255] == 0xFF12);
}

TEST_CASE("The 93C76 has an address bit more than it looks at", "[nmc93c46]") {
  Nmc93c46 chip(Nmc93c46::Organisation::kWords, Nmc93c46::Kind::k93C76);
  std::array<std::uint16_t, 512> words{};
  words[3] = 0x1234;
  chip.set_words(words);
  send(chip, 6, 3);
  send(chip, 0x203, 10);
  CHECK(read_word(chip) == 0x1234);
}

} // namespace vitrine::devices
