// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/z8530gs/z8530gs.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace vitrine;
using devices::Z8530Gs;

namespace {

constexpr Z8530Gs::Clocks kClocks{157'500'000, 11, 3'579'545, 3'686'400};

void set(Z8530Gs& scc, int channel, int number, int value) {
  scc.write_control(channel, static_cast<std::uint8_t>((number >= 8 ? 0x08 : 0) | (number & 7)));
  scc.write_control(channel, static_cast<std::uint8_t>(value));
}
std::uint8_t get(Z8530Gs& scc, int channel, int number) {
  scc.write_control(channel, static_cast<std::uint8_t>((number >= 8 ? 0x08 : 0) | (number & 7)));
  return scc.read_control(channel);
}
// 9600 baud, 8N1, from the crystal on RTxC.
void set_up(Z8530Gs& scc, int channel) {
  set(scc, channel, 4, 0x44);
  set(scc, channel, 3, 0xC1);
  set(scc, channel, 5, 0x68);
  set(scc, channel, 11, 0x50);
  set(scc, channel, 12, 10);
  set(scc, channel, 13, 0);
  set(scc, channel, 14, 0x01);
}

} // namespace

TEST_CASE("Z8530: a character takes ten bits at the generator's rate", "[z8530]") {
  Z8530Gs scc(kClocks);
  set_up(scc, Z8530Gs::kChannelA);
  scc.run_to(1000);
  scc.write_data(Z8530Gs::kChannelA, 0x41);
  constexpr std::uint64_t kCharacter = 157'500'000ull * 10 / (11 * 9600);
  CHECK(scc.next_event() == 1000 + kCharacter);
  CHECK((scc.peek_status(Z8530Gs::kChannelA) & 0x04) != 0); // the buffer is free as soon as it is shifting
  scc.write_data(Z8530Gs::kChannelA, 0x42);
  CHECK((scc.peek_status(Z8530Gs::kChannelA) & 0x04) == 0);
  scc.run_to(1000 + kCharacter);
  CHECK(scc.take_sent(Z8530Gs::kChannelA) == std::vector<std::uint8_t>{0x41});
  CHECK((get(scc, Z8530Gs::kChannelA, 1) & 1) == 0);
  scc.run_to(1000 + 2 * kCharacter);
  CHECK(scc.take_sent(Z8530Gs::kChannelA) == std::vector<std::uint8_t>{0x42});
  CHECK((get(scc, Z8530Gs::kChannelA, 1) & 1) == 1);
}

TEST_CASE("Z8530: loopback receives what is sent and interrupts", "[z8530]") {
  Z8530Gs scc(kClocks);
  set_up(scc, Z8530Gs::kChannelB);
  set(scc, Z8530Gs::kChannelB, 14, 0x11);
  set(scc, Z8530Gs::kChannelB, 1, 0x10);
  set(scc, Z8530Gs::kChannelA, 2, 0xF0);
  set(scc, Z8530Gs::kChannelA, 9, 0x09);
  scc.write_data(Z8530Gs::kChannelB, 0x5A);
  CHECK_FALSE(scc.irq());
  scc.run_to(scc.next_event());
  CHECK(scc.irq());
  CHECK(get(scc, Z8530Gs::kChannelA, 3) == 0x04);
  CHECK(get(scc, Z8530Gs::kChannelB, 2) == 0xF4);
  CHECK(scc.read_data(Z8530Gs::kChannelB) == 0x5A);
  CHECK_FALSE(scc.irq());
}

TEST_CASE("Z8530: a fourth unread character overruns, and an external change is latched", "[z8530]") {
  Z8530Gs scc(kClocks);
  set_up(scc, Z8530Gs::kChannelA);
  for (int value = 1; value <= 4; ++value) {
    scc.receive(Z8530Gs::kChannelA, static_cast<std::uint8_t>(value));
  }
  CHECK(scc.read_data(Z8530Gs::kChannelA) == 1);
  CHECK(scc.read_data(Z8530Gs::kChannelA) == 2);
  CHECK((get(scc, Z8530Gs::kChannelA, 1) & 0x20) != 0);
  CHECK(scc.read_data(Z8530Gs::kChannelA) == 4);

  set(scc, Z8530Gs::kChannelA, 1, 0x01);
  set(scc, Z8530Gs::kChannelA, 9, 0x08);
  scc.set_cts(Z8530Gs::kChannelA, true);
  CHECK(scc.irq());
  scc.set_cts(Z8530Gs::kChannelA, false);
  CHECK((scc.peek_status(Z8530Gs::kChannelA) & 0x20) != 0);
  scc.write_control(Z8530Gs::kChannelA, 0x10);
  CHECK((scc.peek_status(Z8530Gs::kChannelA) & 0x20) == 0);
}

TEST_CASE("Z8530: a saved state continues identically", "[z8530]") {
  Z8530Gs scc(kClocks);
  set_up(scc, Z8530Gs::kChannelA);
  scc.write_data(Z8530Gs::kChannelA, 0x11);
  scc.write_data(Z8530Gs::kChannelA, 0x22);
  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  scc.sync_state(writer);
  Z8530Gs copy(kClocks);
  auto reader = emu::StateArchive::reader(state);
  copy.sync_state(reader);
  copy.run_to(1'000'000);
  CHECK(copy.take_sent(Z8530Gs::kChannelA) == std::vector<std::uint8_t>{0x11, 0x22});
}
