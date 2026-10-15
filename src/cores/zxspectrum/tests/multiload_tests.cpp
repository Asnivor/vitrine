// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "cores/zxspectrum/tools/multiload.h"
#include "cores/zxspectrum/tools/z80_asm.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/movie/movie.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <filesystem>
#include <string>
#include <vector>

using namespace vitrine;
using cores::zx::Snapshot;

namespace {

constexpr int kLevels = 10;     // 160K: more than side 1 of a 3" disk
constexpr int kBigLevels = 36;  // 576K: onto the second side of a 3.5" disk
constexpr int kLevelBytes = 16000;
constexpr int kCount = 0x9000;    // levels loaded so far
constexpr int kDone = 0x9001;     // &AA when every load is done
constexpr int kResults = 0x9010;  // each load's 16-bit sum

std::string level_name(int i) {
  std::string n = "LEVEL" + std::to_string(i);
  n.resize(10, ' ');
  return n;
}

std::vector<std::uint8_t> level_data(int i) {
  std::vector<std::uint8_t> d(kLevelBytes);
  for (int k = 0; k < kLevelBytes; ++k) {
    d[static_cast<std::size_t>(k)] = static_cast<std::uint8_t>((k * (i + 7) + i * 31 + (k >> 8)) & 0xFF);
  }
  return d;
}

int sum16(const std::vector<std::uint8_t>& d) {
  int s = 0;
  for (const auto v : d) {
    s = (s + v) & 0xFFFF;
  }
  return s;
}

void tap_block(std::vector<std::uint8_t>& tap, std::vector<std::uint8_t> body) {
  std::uint8_t x = 0;
  for (const auto b : body) {
    x ^= b;
  }
  body.push_back(x);
  tap.push_back(static_cast<std::uint8_t>(body.size() & 0xFF));
  tap.push_back(static_cast<std::uint8_t>(body.size() >> 8));
  tap.insert(tap.end(), body.begin(), body.end());
}

void tap_file(std::vector<std::uint8_t>& tap, int type, const std::string& name, const std::vector<std::uint8_t>& data,
              int p1) {
  std::vector<std::uint8_t> h{0x00, static_cast<std::uint8_t>(type)};
  auto n = name;
  n.resize(10, ' ');
  h.insert(h.end(), n.begin(), n.end());
  for (const int v : {static_cast<int>(data.size()), p1, 32768}) {
    h.push_back(static_cast<std::uint8_t>(v & 0xFF));
    h.push_back(static_cast<std::uint8_t>(v >> 8));
  }
  tap_block(tap, h);
  std::vector<std::uint8_t> body{0xFF};
  body.insert(body.end(), data.begin(), data.end());
  tap_block(tap, body);
}

// The tape: a loader and the game (already in memory when it is captured), then the levels.
std::vector<std::uint8_t> tape(int levels = kLevels) {
  std::vector<std::uint8_t> tap;
  tap_file(tap, 0, "loader", std::vector<std::uint8_t>(20, 0x0D), 10);
  tap_file(tap, 3, "game", std::vector<std::uint8_t>(100, 0), 32768);
  for (int i = 1; i <= levels; ++i) {
    tap_file(tap, 3, level_name(i), level_data(i), 0xC000);
  }
  return tap;
}

// The game, at &8000: loads LEVEL1..LEVEL10 and then LEVEL1 again (the tape rewinds) by name, as
// multi-load games do (headers through LD-BYTES until the name matches, then the data where the
// header says, through &0562 inside LD-BYTES), summing each load.
Snapshot game(int levels = kLevels) {
  using cores::zx::tools::Asm;
  Asm a(0x8000);
  a.b({0x21}).addr("names").b({0x22}).addr("ptr");               // LD HL,names : LD (ptr),HL
  a.ld_hl(kResults).b({0x22}).addr("resp");
  a.label("loop").b({0x2A}).addr("ptr").b({0x7E, 0xFE, 0xFF}).jr(0x28, "finished");
  a.label("search").b({0xAF, 0x37, 0xDD, 0x21}).addr("hdr").ld_de(17).call(0x0556).jr(0x30, "search");
  a.b({0x2A}).addr("ptr").b({0x11}).addr("hdr", 1).b({0x06, 0x0A});
  a.label("cmp").b({0x1A, 0xBE}).jr(0x20, "search").b({0x23, 0x13}).jr(0x10, "cmp");  // DJNZ
  // the data through &0562, with LD-BYTES's preamble done here, as some games do
  a.b({0xED, 0x5B}).addr("hdr", 11).b({0xDD, 0x2A}).addr("hdr", 13).b({0x3E, 0xFF, 0x37});
  a.b({0x14, 0x08, 0x15, 0xF3}).call(0x0562);                  // INC D : EX AF,AF' : DEC D : DI
  a.b({0x2A}).addr("hdr", 13).b({0xED, 0x4B}).addr("hdr", 11).ld_de(0);
  a.label("sum").b({0x7E, 0x83, 0x5F}).jr(0x30, "nc").b({0x14});
  a.label("nc").b({0x23, 0x0B, 0x78, 0xB1}).jr(0x20, "sum");
  a.b({0x2A}).addr("resp").b({0x73, 0x23, 0x72, 0x23, 0x22}).addr("resp");
  a.ld_hl(kCount).b({0x34});                                     // INC (HL)
  a.b({0x2A}).addr("ptr").ld_de(10).b({0x19, 0x22}).addr("ptr").jr(0x18, "loop");
  a.label("finished").ld_a(0xAA).b({0x32}).w(kDone).jr(0x18, "finished");
  a.label("ptr").w(0);
  a.label("resp").w(0);
  a.label("hdr");
  for (int i = 0; i < 17; ++i) {
    a.b({0});
  }
  a.label("names");
  for (int i = 1; i <= levels; ++i) {
    for (const char c : level_name(i)) {
      a.b({c});
    }
  }
  for (const char c : level_name(1)) {
    a.b({c});
  }
  a.b({0xFF});
  const auto code = a.finish();

  Snapshot s;
  s.machine = Snapshot::Machine::K128;
  for (std::size_t i = 0; i < 8; ++i) {
    s.banks[i] = std::vector<std::uint8_t>(0x4000, 0);
  }
  std::ranges::copy(code, s.banks[2]->begin());
  // the screen: something to see, and a routine-sized run of one value past it
  std::fill(s.banks[5]->begin() + 0x1800, s.banks[5]->begin() + 0x1B00, 0x38);
  s.port_7ffd = 0x10;  // RAM 0 at &C000, 48 BASIC
  s.pc = 0x8000;
  s.sp = 0x7F00;
  s.iy = 0x5C3A;
  s.im = 1;
  s.iff1 = s.iff2 = false;
  s.border = 1;
  return s;
}

cores::zx::MultiloadOptions options(bool three_and_a_half, int tape_block) {
  cores::zx::MultiloadOptions o;
  o.three_and_a_half = three_and_a_half;
  o.tape_block = tape_block;
  return o;
}

} // namespace

TEST_CASE("Multi-load: a game loading levels through the ROM is found and planned", "[zx][multiload]") {
  const auto t = tape();
  const auto plan = cores::zx::plan_multiload(game(), t, options(false, 4));
  INFO(plan.notes.size());
  for (const auto& n : plan.notes) {
    UNSCOPED_INFO(n);
  }
  REQUIRE(plan.possible);
  CHECK(plan.call_sites == 2);
  CHECK(plan.blocks == 4 + 2 * kLevels);
  CHECK(plan.disks == 2);  // 160K of levels: more than side 1 has room for
  const auto big = cores::zx::plan_multiload(game(), t, options(true, 4));
  REQUIRE(big.possible);
  CHECK(big.disks == 1);
}

TEST_CASE("Multi-load: a game with no ROM loads isn't converted", "[zx][multiload]") {
  auto s = game();
  std::fill(s.banks[2]->begin(), s.banks[2]->end(), 0);
  const auto plan = cores::zx::plan_multiload(s, tape(), options(false, 0));
  CHECK_FALSE(plan.possible);
  CHECK(plan.call_sites == 0);
}

TEST_CASE("Multi-load: the levels load from disk, across sides, and the tape rewinds", "[zx][multiload]") {
  const bool big = GENERATE(false, true);
  INFO((big ? "3.5\" drive" : "3\" sides"));
  const int levels = big ? kBigLevels : kLevels;
  const auto disks = cores::zx::make_multiload_disks(game(levels), tape(levels), options(big, 4));
  REQUIRE(disks.size() == (big ? 1u : 2u));

  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", "ZXSpectrum128Plus3");
  // drive A stays set to 3": the 80-track image of the 3.5" case makes it a 3.5" drive by itself
  sync.set("plus3_drive", "Drive3Inch");
  host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), o);
  s.insert_media(1, disks[0], "game-1.dsk");
  auto* memory = s.core().service<emu::MemoryDomains>()->find("System Bus");
  REQUIRE(memory != nullptr);
  const auto peek = [&](int address) { return memory->peek(static_cast<std::uint64_t>(address)); };

  const auto idle = s.make_input();
  for (int i = 0; i < 150; ++i) {
    s.run_frame(idle);
  }
  auto enter = s.make_input();
  const auto buttons = s.controller().buttons();
  for (std::size_t i = 0; i < buttons.size(); ++i) {
    if (buttons[i].name == "Key Return") {
      enter.set_pressed(i, true);
    }
  }
  for (int i = 0; i < 3; ++i) {
    s.run_frame(enter);
  }
  // run until every load is done; when the count stops moving, the game is asking for another side
  // (side 2 for the later levels, side 1 again when the tape rewinds): put the next one in
  std::size_t in_drive = 0;
  int swaps = 0;
  int last_count = -1;
  int still = 0;
  for (int frame = 0; frame < 40000 && peek(kDone) != 0xAA; ++frame) {
    s.run_frame(idle);
    const int count = peek(kCount);
    still = count == last_count ? still + 1 : 0;
    last_count = count;
    if (still > 600 && count > 0 && disks.size() > 1) {
      in_drive = (in_drive + 1) % disks.size();
      s.insert_media(1, disks[in_drive], "game-" + std::to_string(in_drive + 1) + ".dsk");
      ++swaps;
      still = 0;
    }
  }
  CHECK(swaps == (big ? 0 : 2));  // to side 2 for the later levels, back to side 1 for the rewind
  REQUIRE(peek(kDone) == 0xAA);
  CHECK(peek(kCount) == levels + 1);
  for (int i = 0; i <= levels; ++i) {
    INFO("load " << i + 1);
    const int level = i < levels ? i + 1 : 1;
    const int got = peek(kResults + 2 * i) | (peek(kResults + 2 * i + 1) << 8);
    CHECK(got == sum16(level_data(level)));
  }
}

TEST_CASE("An 80-track disk makes the +3's 3\" drive A a 3.5\" drive while it is in", "[zx][disk]") {
  const auto small = cores::zx::make_multiload_disks(game(kLevels), tape(kLevels), options(false, 4));
  const auto big = cores::zx::make_multiload_disks(game(kBigLevels), tape(kBigLevels), options(true, 4));
  REQUIRE(!small.empty());
  REQUIRE(big.size() == 1u);
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", "ZXSpectrum128Plus3");
  sync.set("plus3_drive", "Drive3Inch");
  host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), o);
  auto* drives = s.core().service<emu::DriveActivity>();
  REQUIRE(drives != nullptr);
  const auto kind = [&] { return drives->drives().at(0).kind; };
  CHECK(kind() == "3inch");
  s.insert_media(1, big[0], "big.dsk");
  CHECK(kind() == "3.5inch");
  s.insert_media(1, small[0], "small.dsk");
  CHECK(kind() == "3inch");
  // the setting itself is unchanged
  CHECK(s.sync_settings().get_string("plus3_drive") == "Drive3Inch");
}

TEST_CASE("A disk's write-protect tab is set through the Session and logged by a movie", "[zx][disk][movie]") {
  const auto disks = cores::zx::make_multiload_disks(game(kLevels), tape(kLevels), options(false, 4));
  REQUIRE(!disks.empty());
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  host::SessionOptions o;
  o.firmware = fw.provider(f->firmware());
  emu::SettingsValues sync(f->sync_schema());
  sync.set("machine", "ZXSpectrum128Plus3");
  host::Session s(*f, sync, emu::SettingsValues(f->settings_schema()), o);
  const auto* bay = s.core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  CHECK_FALSE(bay->write_protected(1).has_value());  // nothing in
  CHECK_FALSE(bay->write_protected(0).has_value());  // a tape has no tab
  s.insert_media(1, disks[0], "game.dsk");
  REQUIRE(bay->write_protected(1).has_value());
  CHECK_FALSE(*bay->write_protected(1));
  s.start_recording("tester");
  const auto idle = s.make_input();
  for (int i = 0; i < 5; ++i) {
    s.run_frame(idle);
  }
  s.set_write_protected(1, true);
  CHECK(*bay->write_protected(1));
  CHECK(s.core().service<emu::DriveActivity>() != nullptr);
  const auto movie = host::Movie::from_bytes(s.movie()->movie().to_bytes());
  REQUIRE(movie.media.size() == 2u);
  CHECK(movie.media[1].action == host::MediaEvent::Action::WriteProtect);
  CHECK(movie.media[1].frame == 5);
  CHECK(movie.media[1].index == 1);
  CHECK(s.media_history().back().action == host::MediaEvent::Action::WriteProtect);  // states re-apply it
  s.set_write_protected(1, false);
  CHECK_FALSE(*bay->write_protected(1));
}
