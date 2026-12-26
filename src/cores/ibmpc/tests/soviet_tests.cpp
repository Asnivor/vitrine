// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/keyboard_layouts.h"
#include "cores/ibmpc/tests/machine_bench.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace vitrine::cores::ibmpc {
namespace {

using namespace ibmpc_tests;

// From the PC's folder of disks.
constexpr const char* kAlfaDos1 = "../../pcrel/disks/alpha-dos-01.05.ima";
constexpr const char* kAlfaDos2 = "../../pcrel/disks/alpha-dos-02.01.ima";

bool has(std::initializer_list<const char*> roms) {
  const auto firmware = options().firmware;
  for (const char* rom : roms) {
    if (!firmware(rom)) {
      return false;
    }
  }
  return true;
}

// A key that the bench's typing has no letter for.
void press(host::Session& session, const char* key) {
  auto input = session.make_input();
  const auto button = session.core().controller().find_button(key);
  REQUIRE(button.has_value());
  input.set_pressed(*button, true);
  for (int i = 0; i < 4; ++i) {
    session.run_frame(input, {});
  }
  run(session, 4);
}

void check_replay(host::Session& session) {
  const auto state = session.save_state();
  const std::uint64_t first = replay_hash(session);
  session.load_state(state);
  CHECK(replay_hash(session) == first);
}

} // namespace

TEST_CASE("The Soviet keyboards have each key once", "[ibmpc][soviet]") {
  for (const auto kind : {KeyboardKind::kEs92, KeyboardKind::kIskra}) {
    std::set<int> codes;
    std::set<std::string> names;
    std::size_t keys = 0;
    for (const Key& key : keyboard_keys(kind).keys) {
      if (key.code != 0) {
        ++keys;
        codes.insert(key.code);
        names.insert(key_control(key));
      }
    }
    CHECK(codes.size() == keys);
    CHECK(names.size() == keys);
    CHECK(keys == (kind == KeyboardKind::kEs92 ? 92U : 85U));
  }
}

TEST_CASE("The ES-1840 fills its display card's characters and starts Alfa-DOS (local)", "[ibmpc][soviet]") {
  if (!has({"ibmpc.es1840-4-0"})) {
    SKIP("Local ES-1840 ROMs unavailable");
  }
  auto session = make({{"model", "es1840"}, {"ram_es", "512"}});
  if (!insert(*session, 0, kAlfaDos1, "")) {
    SKIP("Local Alfa-DOS unavailable");
  }
  REQUIRE(run_until(*session, "1-08-1988", 5000));
  type(*session, "\n\n");
  press(*session, "Key Lat");
  type(*session, "VER\n");
  REQUIRE(run_until(*session, "Microsoft Corp.", 600));
  // The letter A's lines, a word for each, with eight dots in the even byte.
  const auto* bus = session->core().service<emu::MemoryDomains>()->domains()[0];
  int lines = 0;
  for (std::uint64_t line = 0; line < 16; ++line) {
    lines += bus->peek(0xDC000 + 'A' * 32 + line * 2) != 0 ? 1 : 0;
  }
  CHECK(lines >= 8);
  CHECK(lines < 16);
  check_replay(*session);
}

TEST_CASE("The ES-1841 starts without a hard disk, and finds one that is fitted (local)", "[ibmpc][soviet]") {
  if (!has({"ibmpc.es1841-2-0"})) {
    SKIP("Local ES-1841 ROMs unavailable");
  }
  const bool fitted = GENERATE(false, true);
  auto session = make({{"model", "es1841"}, {"ram_es", "512"}, {"hard_disk_in_bios", fitted ? "fitted" : "none"}});
  if (!insert(*session, 0, kAlfaDos2, "")) {
    SKIP("Local Alfa-DOS unavailable");
  }
  if (fitted) {
    constexpr std::size_t kTenMegabytes = 306 * 4 * 17 * 512;
    session->insert_media(2, std::vector<std::uint8_t>(kTenMegabytes), "blank.img");
  }
  // Error 1701 would stop it before the disk.
  REQUIRE(run_until(*session, "1-11-1989", 6000));
  CHECK(session->core().service<emu::MemoryDomains>()->domains()[0]->peek(0x475) == (fitted ? 1 : 0));
  type(*session, "\n\n");
  press(*session, "Key Lat");
  type(*session, "DIR\n");
  CHECK(run_until(*session, "ASCII", 900));
  check_replay(*session);
}

TEST_CASE("The Iskras start DOS and have one more key, for Russian (local)", "[ibmpc][soviet]") {
  const std::string model = GENERATE(as<std::string>{}, "iskra1030", "iskra1031");
  if (!has({"ibmpc.iskra1030-even", "ibmpc.iskra1031-2-even", "ibmpc.iskra1030-characters"})) {
    SKIP("Local Iskra ROMs unavailable");
  }
  auto session = make({{"model", model.c_str()}, {"ram", "256"}});
  if (!insert(*session, 0, "ibm5150/pcdos33.zip", "startup")) {
    SKIP("Local DOS unavailable");
  }
  const bool started = run_until(*session, "Enter new date", 4500);
  INFO(screen(*session, 80));
  REQUIRE(started);
  type(*session, "\n\n");
  REQUIRE(run_until(*session, "A>", 1000));
  press(*session, model == "iskra1030" ? "Key Rus/Lat" : "Key Rus/Lat Lock");
  type(*session, "Q");
  press(*session, model == "iskra1030" ? "Key Rus/Lat" : "Key Rus/Lat Lock");
  type(*session, "Q");
  run(*session, 30);
  const std::string text = screen(*session, 80);
  INFO(text);
  CHECK(text.find("A> q") != std::string::npos); // the first isn't ASCII
  check_replay(*session);
}

TEST_CASE("The Thomson TO16 starts DOS (local)", "[ibmpc][soviet]") {
  if (!has({"ibmpc.to16-bios"})) {
    SKIP("Local TO16 ROM unavailable");
  }
  auto session = make({{"model", "to16"}, {"ram", "256"}});
  if (!insert(*session, 0, "ibm5150/pcdos33.zip", "startup")) {
    SKIP("Local DOS unavailable");
  }
  REQUIRE(run_until(*session, "Enter new date", 4500));
  check_replay(*session);
}

TEST_CASE("IBM's hard disk ROM of 1982 finds a disk (local)", "[ibmpc][soviet]") {
  if (!has_firmware()) {
    SKIP("Local IBM ROMs unavailable");
  }
  auto session = make({{"model", "5160"}, {"ram", "128"}, {"hard_disk", "ibm-1982"}});
  session->insert_media(2, std::vector<std::uint8_t>(306 * 4 * 17 * 512), "blank.img");
  run(*session, 2500);
  CHECK(screen(*session, 40).find("1701") == std::string::npos);
  CHECK(session->core().service<emu::MemoryDomains>()->domains()[0]->peek(0x475) == 1);
}

} // namespace vitrine::cores::ibmpc
