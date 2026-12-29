// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/memory_card/ds6417/ds6417.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>

using namespace vitrine;

namespace {

void send(devices::Ds6417& card, std::initializer_list<int> bytes) {
  for (const int byte : bytes) {
    for (int bit = 0; bit < 8; ++bit) {
      card.set_clock(false);
      card.set_data((byte >> bit & 1) != 0);
      card.set_clock(true);
    }
  }
}

int receive(devices::Ds6417& card) {
  int value = 0;
  for (int bit = 0; bit < 8; ++bit) {
    card.set_clock(true);
    card.set_clock(false);
    value |= card.data() ? 1 << bit : 0;
  }
  return value;
}

} // namespace

TEST_CASE("DS6417: bytes written come back", "[ds6417]") {
  devices::Ds6417 card;
  card.set_reset(true);
  send(card, {0xE8, 0xFE, 0x7F, 0x11 << 3, 0, 0, 0, 0x12, 0x34, 0x56});
  card.set_reset(false);
  CHECK(card.memory()[0x7FFE] == 0x12);
  CHECK(card.memory()[0x0000] == 0x56); // past the end, from the start
  card.set_reset(true);
  send(card, {0xE8, 0xFF, 0x7F, 0x06 << 3, 0, 0, 0});
  CHECK(receive(card) == 0x34);
  CHECK(receive(card) == 0x56);
}

TEST_CASE("DS6417: a command for another card is let by", "[ds6417]") {
  devices::Ds6417 card;
  card.set_reset(true);
  send(card, {0x55});
  send(card, {0xE8, 0, 0, 0x11 << 3, 0, 0, 0, 0x77});
  CHECK(card.memory()[0] == 0x77);
}
