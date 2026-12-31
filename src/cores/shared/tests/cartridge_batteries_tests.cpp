// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/kept_memory.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

using vitrine::cores::CartridgeBatteries;

TEST_CASE("Cartridge batteries: each cartridge gets its own memory back", "[batteries]") {
  std::array<std::uint8_t, 8> memory{};
  CartridgeBatteries batteries("Console-cartridges");
  CHECK(batteries.save_ram().empty());

  batteries.insert("one", memory);
  memory = {1, 2, 3};
  batteries.insert("two", memory);
  CHECK(memory == std::array<std::uint8_t, 8>{});
  memory[7] = 9;
  const auto file = batteries.save_ram(); // with the present cartridge's

  batteries.insert("one", memory);
  CHECK(memory == std::array<std::uint8_t, 8>{1, 2, 3});

  std::array<std::uint8_t, 8> other{};
  CartridgeBatteries later("Console-cartridges");
  later.insert("two", other);
  later.load_save_ram(file); // it reaches a cartridge that is in already
  CHECK(other[7] == 9);
  later.insert("one", other);
  CHECK(other == std::array<std::uint8_t, 8>{1, 2, 3});

  later.load_save_ram({});
  CHECK(other == std::array<std::uint8_t, 8>{});
  CHECK(later.save_ram().empty());
}

TEST_CASE("Cartridge batteries: two at once, and one that begins with something", "[batteries]") {
  const std::array<std::uint8_t, 4> original = {9, 9, 9, 9};
  std::array<std::uint8_t, 4> first{};
  std::array<std::uint8_t, 4> second{};
  CartridgeBatteries batteries("Console-cartridges");
  batteries.insert("one", first);
  batteries.add("flash", second, original);
  CHECK(second == original);
  CHECK(batteries.save_ram().empty()); // nothing has changed
  first[0] = 1;
  second = {};
  batteries.remove();
  batteries.insert("flash", first);
  CHECK(first == std::array<std::uint8_t, 4>{});
  batteries.add("one", second);
  CHECK(second[0] == 1);
}

TEST_CASE("Cartridge batteries: a file cut short gives what is whole in it", "[batteries]") {
  std::array<std::uint8_t, 4> memory{};
  CartridgeBatteries batteries("Console-cartridges");
  batteries.insert("one", memory);
  memory = {5, 6, 7, 8};
  batteries.insert("two", memory);
  memory = {1, 1, 1, 1};
  auto file = batteries.save_ram();
  file.pop_back();
  batteries.load_save_ram(file);
  CHECK(memory == std::array<std::uint8_t, 4>{});
  batteries.insert("one", memory);
  CHECK(memory == std::array<std::uint8_t, 4>{5, 6, 7, 8});
}

TEST_CASE("Cartridge batteries: a state brings the other cartridges' memories along", "[batteries]") {
  std::array<std::uint8_t, 4> memory{};
  CartridgeBatteries batteries("Console-cartridges");
  batteries.insert("one", memory);
  memory[0] = 5;
  batteries.insert("two", memory);
  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  batteries.sync_state(writer);
  batteries.load_save_ram({});
  auto reader = vitrine::emu::StateArchive::reader(state);
  batteries.sync_state(reader);
  batteries.insert("one", memory);
  CHECK(memory[0] == 5);
}

TEST_CASE("Cartridge batteries: those of other cartridges are left as they are", "[batteries]") {
  std::array<std::uint8_t, 4> memory{};
  CartridgeBatteries batteries("Console-cartridges");
  batteries.insert("one", memory);
  memory = {1};
  batteries.insert("two", memory);
  memory = {2};
  const auto then = batteries.save_ram();
  batteries.insert("one", memory);
  memory = {3};
  batteries.insert("three", memory);
  memory = {4};
  batteries.insert("two", memory);
  const auto others = batteries.elsewhere(); // "one" as it is now, and "three"

  batteries.load_save_ram(then);
  memory = {2, 2};
  CHECK(batteries.put_elsewhere(others));
  CHECK_FALSE(batteries.put_elsewhere(others));
  CHECK(memory == std::array<std::uint8_t, 4>{2, 2}); // the one that is in
  batteries.insert("one", memory);
  CHECK(memory[0] == 3);
  batteries.insert("three", memory);
  CHECK(memory[0] == 4);
}

TEST_CASE("Cartridge batteries: a save RAM of an earlier version, with one memory before the rest", "[batteries]") {
  std::array<std::uint8_t, 8> card{}, cartridge{};
  CartridgeBatteries before("Console");
  before.insert("game", cartridge);
  cartridge[0] = 5;
  std::vector<std::uint8_t> file{1, 2, 3, 4, 0, 0, 0, 9};
  const auto rest = before.save_ram();
  file.insert(file.end(), rest.begin(), rest.end());

  CartridgeBatteries batteries("Console", "card", card.size());
  cartridge = {};
  batteries.add("card", card);
  batteries.add("game", cartridge);
  batteries.load_save_ram(file);
  CHECK(card == std::array<std::uint8_t, 8>{1, 2, 3, 4, 0, 0, 0, 9});
  CHECK(cartridge[0] == 5);
  const auto now = batteries.save_ram();
  card = {};
  batteries.load_save_ram(now); // as it is written from now on
  CHECK(card[7] == 9);
}

TEST_CASE("A memory for saved games: files of it each keep their own", "[batteries]") {
  using Bytes = std::vector<std::uint8_t>;
  std::array<std::uint8_t, 4> memory{};
  CartridgeBatteries batteries("Console");
  vitrine::cores::KeptMemory kept({"memory", "Memory", {"srm"}, false}, batteries, "own", memory, Bytes{7, 7, 7, 7},
                                  vitrine::cores::plain_memory(4, "srm"));
  auto& slot = kept.slot();
  CHECK(memory[0] == 7);
  memory[1] = 1; // the machine's own
  CHECK(slot.card()->image == Bytes{7, 1, 7, 7});
  CHECK(slot.card()->extension == "srm");
  CHECK(slot.new_card()->image == Bytes{7, 7, 7, 7});

  slot.add({1, 2, 3, 4}, "game.SAV");
  CHECK_FALSE(slot.written(0));
  memory[3] = 9;
  REQUIRE(slot.written(0));
  CHECK(slot.written(0)->image == Bytes{1, 2, 3, 9});
  CHECK(slot.written(0)->extension == "sav");
  slot.select(std::nullopt);
  CHECK(slot.card()->image == Bytes{7, 1, 7, 7});
  slot.select(0); // what was written to the file's is still there
  CHECK(slot.card()->image == Bytes{1, 2, 3, 9});
  CHECK_THROWS(slot.add({1, 2}, "short.srm"));
}
