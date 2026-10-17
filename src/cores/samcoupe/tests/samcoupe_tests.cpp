// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The SAM Coupé core: it boots ROM 3.1 (shipped in firmware/samcoupe) to SAM BASIC and polls the
// keyboard there; a run is deterministic; a savestate halfway carries on to the same frames.

#include "cores/registry.h"
#include "host/firmware/firmware_manager.h"
#include "emu/services.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

std::unique_ptr<host::Session> boot(const std::string& machine = "Coupe512") {
  const auto* f = cores::find_core("samcoupe");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", machine);
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
}

// The frame from which the machine reads its keyboard every frame (SAM BASIC is waiting), or -1.
int frames_to_basic(host::Session& s, int limit) {
  const auto idle = s.make_input();
  int polled_run = 0;
  for (int frame = 0; frame < limit; ++frame) {
    s.run_frame(idle);
    polled_run = s.core().counters().is_lag ? 0 : polled_run + 1;
    if (polled_run >= 50) {
      return frame - 49;
    }
  }
  return -1;
}

} // namespace

TEST_CASE("SAM Coupe: ROM 3.1 boots to SAM BASIC on each model", "[samcoupe]") {
  for (const char* model : {"Coupe256", "Coupe512", "Elite"}) {
    INFO(model);
    auto s = boot(model);
    const int frame = frames_to_basic(*s, 1500);
    CHECK(frame > 0);
  }
}

TEST_CASE("SAM Coupe: a savestate halfway carries on to the same frames", "[samcoupe]") {
  auto a = boot();
  const auto idle = a->make_input();
  for (int i = 0; i < 300; ++i) {
    a->run_frame(idle);
  }
  const auto state = a->save_state();
  for (int i = 0; i < 300; ++i) {
    a->run_frame(idle);
  }
  const auto expected = a->digest();

  auto b = boot();
  b->load_state(state);
  for (int i = 0; i < 300; ++i) {
    b->run_frame(idle);
  }
  CHECK(b->digest() == expected);
}

namespace {

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void press(host::Session& s, std::initializer_list<const char*> names, int frames = 4) {
  auto in = s.make_input();
  for (const auto* n : names) {
    for (std::size_t i = 0; i < s.controller().buttons().size(); ++i) {
      if (s.controller().buttons()[i].name == n) {
        in.set_pressed(i, true);
      }
    }
  }
  for (int i = 0; i < frames; ++i) {
    s.run_frame(in);
  }
  const auto idle = s.make_input();
  for (int i = 0; i < 6; ++i) {
    s.run_frame(idle);
  }
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

int lit_pixels(host::Session& s) {
  const auto v = s.core().video();
  int n = 0;
  for (int y = 0; y < v.height; ++y) {
    for (const auto p : v.row(y)) {
      n += (p & 0x00FFFFFFu) != 0;
    }
  }
  return n;
}

const std::filesystem::path kTosec = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/samcoupe/tosec/x";

} // namespace

// F9 at the start-up screen goes to BASIC; F9 again boots drive 1 (the ROM loads the boot sector, the
// disk's own DOS and its AUTO file).
TEST_CASE("SAM Coupe: Manic Miner boots from disk (local)", "[samcoupe][local]") {
  const auto disk = kTosec / "Manic Miner (1992)(Revelation Software).dsk";
  if (!std::filesystem::exists(disk)) {
    SKIP("Manic Miner's disk is not in tests/data/local/samcoupe/tosec/x");
  }
  auto s = boot();
  run(*s, 300);
  s->insert_media(0, read_file(disk), "manic.dsk");
  press(*s, {"Key F9"});
  run(*s, 150);
  press(*s, {"Key F9"});
  run(*s, 800);
  CHECK(lit_pixels(*s) > 50'000);  // the mode 4 title (75,000 lit; BASIC's screen a few hundred)
}

// LOAD "" with a SAM tape: auto play starts the deck at the ROM's loader, and its headers and first
// blocks load (the Prince of Persia cover demo).
TEST_CASE("SAM Coupe: a tape loads from LOAD \"\" with auto play (local)", "[samcoupe][tape][local]") {
  const auto tape = kTosec / "pop_demo.tap";
  if (!std::filesystem::exists(tape)) {
    SKIP("the Prince of Persia demo tape is not in tests/data/local/samcoupe/tosec/x");
  }
  auto s = boot();
  run(*s, 300);
  press(*s, {"Key Space"}, 3);
  run(*s, 60);
  s->insert_media(2, read_file(tape), "pop_demo.tap");
  for (const char* k : {"Key L", "Key O", "Key A", "Key D", "Key Space", "Key Quote", "Key Quote", "Key Return"}) {
    press(*s, {k}, 3);
  }
  const auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  run(*s, 2500);
  CHECK(deck->current_block() >= 4);  // the program, its header again, and the code's header in
}
