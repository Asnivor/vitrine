// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Dragon loads real software: tapes (CAS) through the BASIC ROM with the motor relay, disks through
// DragonDOS, cartridges; and a state saved in the middle of a load replays exactly. The ROMs and software are
// local only (tests/data/local/firmware/dragon, tests/data/local/dragon); without them these skip.

#include "cores/registry.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace vitrine;

std::filesystem::path local() { return std::filesystem::path(VITRINE_SOURCE_DIR) / "tests" / "data" / "local"; }
std::filesystem::path firmware_dir() { return local() / "firmware" / "dragon"; }

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::unique_ptr<host::Session> boot(const std::string& model, const std::string& dos) {
  const auto* f = cores::find_core("dragon");
  static host::FirmwareManager fw(firmware_dir(), std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("model", model);
  sync.set("dos", dos);
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) s.run_frame(idle);
}

// Types a line: letters, digits, space, ':' and '"' (with SHIFT), ENTER at the end.
void type_line(host::Session& s, const std::string& text) {
  auto press = [&](std::initializer_list<std::string> keys) {
    auto in = s.make_input();
    for (const auto& k : keys) {
      const auto b = s.controller().find_button(k);
      REQUIRE(b.has_value());
      in.set_pressed(*b, true);
    }
    for (int i = 0; i < 3; ++i) s.run_frame(in);
    run(s, 3);
  };
  for (const char c : text) {
    if (c == ' ') press({"Key SPACE"});
    else if (c == ':') press({"Key Colon"});
    else if (c == '"') press({"Key SHIFT", "Key 2"});
    else press({std::string("Key ") + c});
  }
  press({"Key ENTER"});
}

std::size_t slot_of(host::Session& s, const std::string& id) {
  auto* bay = s.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  const auto slots = bay->slots();
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].id == id) return i;
  }
  FAIL("no slot " << id);
  return 0;
}

// The VDG's mode as PIA1 port B drives it: bit 7 A/G (1: graphics), 4-6 GM, 3 CSS.
std::uint8_t vdg_mode(host::Session& s) {
  auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
  return bus->peek(0xFF22);
}

} // namespace

TEST_CASE("Dragon: Chuckie Egg loads from tape with CLOADM, the motor relay running the deck (local)", "[dragon]") {
  const auto tape = local() / "dragon" / "cas" / "Chuckie Egg (1983)(A&F Software).cas";
  if (!std::filesystem::exists(firmware_dir() / "d32.rom") || !std::filesystem::exists(tape)) {
    SKIP("The Dragon ROMs or Chuckie Egg are not in tests/data/local");
  }
  auto s = boot("Dragon32", "None");
  run(*s, 100);
  s->insert_media(slot_of(*s, "tape"), read_file(tape), tape.filename().string());
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  CHECK_FALSE(deck->playing());  // the motor is off until the ROM turns it on
  type_line(*s, "CLOADM:EXEC");
  run(*s, 50);
  CHECK(deck->playing());
  run(*s, 4800);  // (88 s of tape)
  // the game's title screen is in a colour graphics mode
  CHECK((vdg_mode(*s) & 0x80) != 0);
}

TEST_CASE("Dragon: a state saved while a tape loads replays the load exactly (local)", "[dragon]") {
  const auto tape = local() / "dragon" / "cas" / "Chuckie Egg (1983)(A&F Software).cas";
  if (!std::filesystem::exists(firmware_dir() / "d32.rom") || !std::filesystem::exists(tape)) {
    SKIP("The Dragon ROMs or Chuckie Egg are not in tests/data/local");
  }
  auto s = boot("Dragon32", "None");
  run(*s, 100);
  s->insert_media(slot_of(*s, "tape"), read_file(tape), tape.filename().string());
  type_line(*s, "CLOADM:EXEC");
  run(*s, 600);
  const auto state = s->save_state();
  std::vector<std::uint64_t> first;
  for (int i = 0; i < 600; ++i) {
    run(*s, 1);
    first.push_back(s->digest().video ^ (s->digest().audio * 31));
  }
  const auto end_state = s->save_state();
  s->load_state(state);
  for (int i = 0; i < 600; ++i) {
    run(*s, 1);
    REQUIRE((s->digest().video ^ (s->digest().audio * 31)) == first[static_cast<std::size_t>(i)]);
  }
  CHECK(s->save_state() == end_state);  // the machine, the tape's place and all
}
