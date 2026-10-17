// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Loader acceleration (hardware/loader_accel.h): a program LOADed through the ROM arrives the same,
// in far fewer frames, with it on; and a savestate in the middle of an accelerated load carries on
// the same.

#include "cores/registry.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

std::unique_ptr<host::Session> boot(bool accelerate, const char* machine = "ZXSpectrum48") {
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", std::string(machine));
  sync.set("accelerate_loaders", accelerate);
  sync.set("flash_load", false);
  return std::make_unique<host::Session>(*f, sync, emu::SettingsValues(f->settings_schema()), o);
}

void add_block(std::vector<std::uint8_t>& tap, std::vector<std::uint8_t> b) {
  std::uint8_t x = 0;
  for (const auto v : b) {
    x ^= v;
  }
  b.push_back(x);
  tap.push_back(static_cast<std::uint8_t>(b.size() & 0xFF));
  tap.push_back(static_cast<std::uint8_t>(b.size() >> 8));
  tap.insert(tap.end(), b.begin(), b.end());
}

// 10 REM and 6000 bytes of a pattern (long enough for the data to outweigh the pilots).
std::vector<std::uint8_t> program() {
  std::vector<std::uint8_t> line{0x00, 0x0A, 0, 0, 0xEA};
  for (int i = 0; i < 6000; ++i) {
    line.push_back(static_cast<std::uint8_t>(0x20 + (i * 7) % 90));
  }
  line.push_back(0x0D);
  const auto length = line.size() - 4;
  line[2] = static_cast<std::uint8_t>(length & 0xFF);
  line[3] = static_cast<std::uint8_t>(length >> 8);
  return line;
}

std::vector<std::uint8_t> program_tap() {
  const auto prog = program();
  std::vector<std::uint8_t> header{0x00, 0x00};
  for (const char c : std::string("ACCEL     ")) {
    header.push_back(static_cast<std::uint8_t>(c));
  }
  const auto n = static_cast<int>(prog.size());
  for (const int v : {n, 0x8000, n}) {  // length, no autostart, program length
    header.push_back(static_cast<std::uint8_t>(v & 0xFF));
    header.push_back(static_cast<std::uint8_t>(v >> 8));
  }
  std::vector<std::uint8_t> tap;
  add_block(tap, header);
  std::vector<std::uint8_t> data{0xFF};
  data.insert(data.end(), prog.begin(), prog.end());
  add_block(tap, data);
  return tap;
}

void press(host::Session& s, std::initializer_list<const char*> names) {
  auto in = s.make_input();
  for (const auto* n : names) {
    for (std::size_t i = 0; i < s.controller().buttons().size(); ++i) {
      if (s.controller().buttons()[i].name == n) {
        in.set_pressed(i, true);
      }
    }
  }
  for (int i = 0; i < 4; ++i) {
    s.run_frame(in);
  }
  const auto idle = s.make_input();
  for (int i = 0; i < 6; ++i) {
    s.run_frame(idle);
  }
}

// LOAD "" typed; then frames until the program is in (PROG, at &5CCB on a 48K), or `limit`.
int load(host::Session& s, int limit) {
  const auto idle = s.make_input();
  for (int i = 0; i < 150; ++i) {
    s.run_frame(idle);
  }
  s.insert_media(0, program_tap(), "accel.tap");
  press(s, {"Key J"});
  press(s, {"Key Symbol Shift", "Key P"});
  press(s, {"Key Symbol Shift", "Key P"});
  press(s, {"Key Return"});
  auto* bus = s.core().service<emu::MemoryDomains>()->find("System Bus");
  const auto prog = program();
  for (int frame = 0; frame < limit; ++frame) {
    s.run_frame(idle);
    bool in = true;
    for (std::size_t i = 0; i < prog.size() && in; ++i) {
      in = bus->peek(0x5CCB + i) == prog[i];
    }
    if (in) {
      return frame;
    }
  }
  return -1;
}

} // namespace

TEST_CASE("Loader acceleration: the ROM's LOAD gets the same program in far fewer frames", "[zx][tape][accel]") {
  auto plain = boot(false);
  auto fast = boot(true);
  const int plain_frames = load(*plain, 6000);
  const int fast_frames = load(*fast, 6000);
  INFO("frames: " << plain_frames << " plain, " << fast_frames << " accelerated");
  REQUIRE(plain_frames > 0);
  REQUIRE(fast_frames > 0);
  CHECK(fast_frames * 3 < plain_frames * 2);  // the pilots still play in real time; the data doesn't
}

TEST_CASE("Loader acceleration: a savestate in the middle of the load carries on the same", "[zx][tape][accel]") {
  auto s = boot(true);
  const auto idle = s->make_input();
  for (int i = 0; i < 150; ++i) {
    s->run_frame(idle);
  }
  s->insert_media(0, program_tap(), "accel.tap");
  press(*s, {"Key J"});
  press(*s, {"Key Symbol Shift", "Key P"});
  press(*s, {"Key Symbol Shift", "Key P"});
  press(*s, {"Key Return"});
  for (int i = 0; i < 500; ++i) {  // into the program's data
    s->run_frame(idle);
  }
  const auto state = s->save_state();
  for (int i = 0; i < 300; ++i) {
    s->run_frame(idle);
  }
  const auto expected = s->digest();
  s->load_state(state);
  for (int i = 0; i < 300; ++i) {
    s->run_frame(idle);
  }
  CHECK(s->digest() == expected);
}

// Ballbreaker II's own loader (loaded by its first blocks) tests the EAR bit with OR A : AND &40,
// a shape none of Fuse's patterns has: accelerated all the same, it gets through its two big blocks
// in fewer frames. (Only passes in uncontended time are skipped, so B's count is exact: on the 48K
// every IN from &FE is contended in screen time, where the loop runs itself. That keeps it to about
// 1.5 times as fast; skipping through contention made it 2.2 times, and Robocop's count wrong.)
TEST_CASE("Loader acceleration: a loader Fuse doesn't list (Ballbreaker II, local)", "[zx][tape][accel][local]") {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/tapes/ballbreaker2/Ballbreaker II.tzx";
  if (!std::filesystem::exists(path)) {
    SKIP("Ballbreaker II not in tests/data/local/tapes/ballbreaker2");
  }
  std::ifstream in(path, std::ios::binary);
  const std::vector<std::uint8_t> tape((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  const auto frames_to_end = [&](bool accelerate) {
    auto s = boot(accelerate);
    const auto idle = s->make_input();
    for (int i = 0; i < 150; ++i) {
      s->run_frame(idle);
    }
    s->insert_media(0, tape, "bb2.tzx");
    press(*s, {"Key J"});
    press(*s, {"Key Symbol Shift", "Key P"});
    press(*s, {"Key Symbol Shift", "Key P"});
    press(*s, {"Key Return"});
    const auto* deck = s->core().service<emu::TapeDeckStatus>();
    bool in_last = false;
    for (int frame = 0; frame < 20000; ++frame) {
      s->run_frame(idle);
      const int block = deck->current_block();
      in_last = in_last || block == 4;
      if (block > 4 || (in_last && block < 4)) {
        return frame;  // past the last block (the 34K one)
      }
    }
    return -1;
  };
  const int plain = frames_to_end(false);
  const int fast = frames_to_end(true);
  INFO("frames: " << plain << " plain, " << fast << " accelerated");
  REQUIRE(plain > 0);
  REQUIRE(fast > 0);
  CHECK(fast * 4 < plain * 3);
}

// Robocop's own loader (128K, side A) comes back to its edge loop about 150 cycles after leaving it,
// against a 59-cycle pass. That way back once counted as a pass, so every skip gave B far too few
// passes: no pilot was long enough, and the 128 played the tape round and round. It now loads every
// level and stops the tape at the end, in far fewer frames than without acceleration.
TEST_CASE("Loader acceleration: a loader whose way back to its loop is short (Robocop, local)", "[zx][tape][accel][local]") {
  const auto path = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/tapes/Robocop - Side A.tzx";
  if (!std::filesystem::exists(path)) {
    SKIP("Robocop - Side A.tzx not in tests/data/local/tapes");
  }
  std::ifstream in(path, std::ios::binary);
  const std::vector<std::uint8_t> tape((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  const auto frames_to_end = [&](bool accelerate) {
    auto s = boot(accelerate, "ZXSpectrum128");
    const auto idle = s->make_input();
    for (int i = 0; i < 120; ++i) {
      s->run_frame(idle);
    }
    s->insert_media(0, tape, "robocop.tzx");
    press(*s, {"Key Return"});  // the 128's menu: Tape Loader
    const auto* deck = s->core().service<emu::TapeDeckStatus>();
    for (int frame = 0; frame < 30000; ++frame) {
      s->run_frame(idle);
      if (deck->current_block() == 57 && !deck->playing()) {
        return frame;  // stopped at the last block, the game loaded
      }
    }
    return -1;
  };
  const int fast = frames_to_end(true);
  const int plain = frames_to_end(false);
  INFO("frames: " << plain << " plain, " << fast << " accelerated");
  REQUIRE(fast > 0);
  REQUIRE(plain > 0);
  CHECK(fast * 2 < plain);
}
