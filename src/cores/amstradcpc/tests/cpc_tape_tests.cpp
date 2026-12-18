// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Ported from CPCHawk's CpcTapeTests: a CDT's pulses scaled from 3.5 MHz to the CPC's 4 MHz, the motor
// line (PPI port C bit 4) gating the signal and, with auto start/stop, driving the transport (which runs
// down for a tenth of a second), Turbo loading skipping a tape's leading silence but no other, and the
// firmware asking for the tape and starting the motor.

#include "cores/amstradcpc/tests/cpc_test_support.h"
#include "cores/amstradcpc/tests/cpcec_loaders.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>

using namespace cpc_test;
using cores::cpc::Model;

namespace {

constexpr int kPilot = 2168;

void add_data(std::vector<std::uint8_t>& t) {
  const std::vector<std::uint8_t> payload = {0x00, 0xDE, 0xAD, 0xBE, 0xEF, 0x11};
  t.insert(t.end(), {0x10, 0x00, 0x00, static_cast<std::uint8_t>(payload.size()), 0x00});
  t.insert(t.end(), payload.begin(), payload.end());
}
void add_pause(std::vector<std::uint8_t>& t, int ms) {
  t.insert(t.end(), {0x20, static_cast<std::uint8_t>(ms & 0xFF), static_cast<std::uint8_t>(ms >> 8)});
}
std::vector<std::uint8_t> cdt_header() { return {'Z', 'X', 'T', 'a', 'p', 'e', '!', 0x1A, 0x01, 0x14}; }

std::vector<std::uint8_t> synthetic_cdt() {
  auto t = cdt_header();
  add_data(t);
  return t;
}
std::vector<std::uint8_t> cdt_with_pauses() {
  auto t = cdt_header();
  add_pause(t, 16674);  // the leading silence
  add_data(t);
  add_pause(t, 8095);   // a mid-tape pause, which is not dead time
  add_data(t);
  return t;
}

std::unique_ptr<cores::cpc::Machine> machine_with(bool auto_tape, bool turbo, const std::vector<std::uint8_t>& tape) {
  auto c = config_for(Model::Cpc464);
  c.auto_tape = auto_tape;
  c.turbo_tape = turbo;
  auto m = std::make_unique<cores::cpc::Machine>(std::move(c));
  m->deck.load(devices::read_tape(tape));
  return m;
}

// The motor through the PPI, as the firmware drives it.
void motor(cores::cpc::Machine& m, bool on) {
  m.write_port(0xF782, 0x82);  // port C output
  m.write_port(0xF600, on ? 0x10 : 0x00);
}

} // namespace

TEST_CASE("CPC tape: the signal is scaled to the CPC's clock", "[amstradcpc][tape]") {
  auto m = machine_with(false, false, synthetic_cdt());
  m->deck.play();
  std::vector<std::int64_t> edges;
  bool last = m->deck.ear_bit(0);
  for (std::int64_t c = 1; c < 60'000 && edges.size() < 12; ++c) {
    const bool now = m->deck.ear_bit(c);
    if (now != last) {
      edges.push_back(c);
    }
    last = now;
  }
  REQUIRE(edges.size() >= 6);
  const int expected = static_cast<int>(kPilot * 4'000'000.0 / 3'500'000.0);  // 2477
  for (std::size_t i = 1; i < edges.size(); ++i) {
    INFO("interval " << edges[i] - edges[i - 1]);
    CHECK(std::abs(static_cast<int>(edges[i] - edges[i - 1]) - expected) <= 2);
  }
}

TEST_CASE("CPC tape: the motor gates the signal", "[amstradcpc][tape]") {
  auto m = machine_with(false, false, synthetic_cdt());
  m->deck.play();
  motor(*m, false);
  bool any = false;
  for (int i = 0; i < 500; ++i) {
    m->cpu.TotalExecutedCycles += 37;
    any |= (m->read_port(0xF500) & 0x80) != 0;
  }
  CHECK_FALSE(any);
  motor(*m, true);
  for (int i = 0; i < 2000 && !any; ++i) {
    m->cpu.TotalExecutedCycles += 37;
    any |= (m->read_port(0xF500) & 0x80) != 0;
  }
  CHECK(any);
}

TEST_CASE("CPC tape: with auto start, the motor drives the transport, which runs down", "[amstradcpc][tape]") {
  auto m = machine_with(true, false, synthetic_cdt());
  CHECK_FALSE(m->deck.playing());
  motor(*m, true);
  CHECK(m->deck.playing());
  motor(*m, false);
  CHECK(m->deck.playing());  // still running down
  motor(*m, true);           // back on before it stopped: it never stopped
  CHECK(m->deck.playing());
  motor(*m, false);
  // the machine runs the deck down
  frames(*m, 10, false);
  CHECK_FALSE(m->deck.playing());

  auto off = machine_with(false, false, synthetic_cdt());
  motor(*off, true);
  CHECK_FALSE(off->deck.playing());  // auto start is off: the motor doesn't press Play
}

TEST_CASE("CPC tape: Turbo skips the leading silence only; Accurate plays it", "[amstradcpc][tape]") {
  using devices::TapeBlockType;
  auto turbo = machine_with(false, true, cdt_with_pauses());
  turbo->tape_play();
  const auto& blocks = turbo->deck.blocks();
  REQUIRE(turbo->deck.current_block() > 0);
  const auto landed = blocks[static_cast<std::size_t>(turbo->deck.current_block())].type;
  CHECK(landed != TapeBlockType::Pause);
  CHECK(landed != TapeBlockType::PauseOrStop);

  auto accurate = machine_with(false, false, cdt_with_pauses());
  accurate->tape_play();
  CHECK(accurate->deck.current_block() == 0);

  // a pause between data blocks is played in Turbo too
  auto mid = machine_with(false, true, cdt_with_pauses());
  int pause = -1;
  for (std::size_t i = 1; i < mid->deck.blocks().size(); ++i) {
    const auto t = mid->deck.blocks()[i].type;
    if (t == TapeBlockType::Pause || t == TapeBlockType::PauseOrStop) {
      pause = static_cast<int>(i);
      break;
    }
  }
  REQUIRE(pause > 0);
  mid->deck.set_current_block(pause);
  mid->tape_play();
  CHECK(mid->deck.current_block() == pause);
}

TEST_CASE("CPC tape: a machine with a tape keeps its frame length", "[amstradcpc][tape]") {
  auto m = machine_with(true, false, synthetic_cdt());
  frames(*m, 100, false);
  frames(*m, 1, false);
  CHECK(m->last_frame_cycles() > 78'000);
  CHECK(m->last_frame_cycles() < 82'000);
}

TEST_CASE("CPC tape: the firmware asks for the tape and starts the motor", "[amstradcpc][tape]") {
  auto s = boot("CPC464");
  const auto slots = s->core().service<emu::MediaBay>()->slots();
  std::size_t tape = 0;
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].id == "tape") {
      tape = i;
    }
  }
  s->insert_media(tape, synthetic_cdt(), "test.cdt");
  run(*s, 250);
  type(*s, "run\"");
  run(*s, 20);
  const auto os = read_file(firmware_dir() / "os464.rom");
  {
    const auto ram = ram_of(*s);
    INFO(screen_dump(ram, os));
    CHECK(screen_contains(ram, os, "Press PLAY then any key"));
  }
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  REQUIRE(deck != nullptr);
  CHECK_FALSE(deck->playing());  // waiting for the key
  press(*s, {"Key SPACE"});
  bool played = false;
  for (int i = 0; i < 300 && !played; ++i) {
    run(*s, 1);
    played = deck->playing();
  }
  CHECK(played);
}

TEST_CASE("Amstrad CPC: a BASIC SAVE to a blank tape loads back on a fresh machine (local)",
          "[amstradcpc][tape][local]") {
  auto source = boot("CPC464", {{"auto_tape", "false"}});
  run(*source, 250);
  type(*source, "10 PRINT 42");
  run(*source, 30);

  auto* deck = source->core().service<emu::TapeDeckStatus>();
  auto* bay = source->core().service<emu::MediaBay>();
  REQUIRE(deck != nullptr);
  REQUIRE(bay != nullptr);
  const auto blank = deck->blank_tape();
  REQUIRE(blank.has_value());
  source->insert_media(deck->media_slot(), blank->image, "blank.csw");
  press(*source, {"Record Tape"});
  REQUIRE(deck->tape_recording());
  type(*source, "SAVE\"T\"");
  run(*source, 20);
  press(*source, {"Key SPACE"});

  const auto os = read_file(firmware_dir() / "os464.rom");
  for (int frame = 0; frame < 6000; ++frame) {
    run(*source, 1);
  }
  INFO(screen_dump(ram_of(*source), os));
  press(*source, {"Stop Tape"});
  REQUIRE_FALSE(deck->tape_recording());

  const auto recorded = bay->written(deck->media_slot(), bay->current(deck->media_slot()).value_or(0));
  REQUIRE(recorded.has_value());

  auto fresh = boot("CPC464", {{"auto_tape", "false"}});
  run(*fresh, 250);
  fresh->insert_media(deck->media_slot(), recorded->image, "saved.csw");
  type(*fresh, "LOAD\"T\"");
  run(*fresh, 20);
  press(*fresh, {"Key SPACE"});
  press(*fresh, {"Play Tape"});

  bool loaded = false;
  for (int frame = 0; frame < 6000 && !loaded; ++frame) {
    run(*fresh, 1);
    loaded = screen_contains(ram_of(*fresh), os, "Ready");
  }
  REQUIRE(loaded);
  type(*fresh, "RUN");
  run(*fresh, 200);
  const auto screen = screen_dump(ram_of(*fresh), os);
  INFO(screen);
  CHECK(screen.find("42") != std::string::npos);
}

namespace {

struct LoadResult {
  int frames = -1;  // when the deck stopped at the block wanted (-1: it didn't)
  std::vector<std::uint8_t> ram;
  std::vector<std::string> blocks;
  int block = 0;         // where the tape was at the end
  bool playing = false;  // and whether it was still playing
};

// LOADs a tape on a 464 (RUN" and a key) and runs until the deck has stopped at block `until` or later (by
// default its last), or for `limit` frames.
LoadResult load_tape(const std::filesystem::path& file, bool accelerate, int limit, int until = -1) {
  auto s = boot("CPC464", {{"accelerate_loaders", accelerate ? "true" : "false"}});
  const auto slots = s->core().service<emu::MediaBay>()->slots();
  std::size_t tape = 0;
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].id == "tape") {
      tape = i;
    }
  }
  s->insert_media(tape, read_file(file), file.filename().string());
  run(*s, 250);
  type(*s, "run\"");
  run(*s, 20);
  press(*s, {"Key SPACE"});
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  LoadResult r;
  r.blocks = deck->blocks();
  const int last = until >= 0 ? until : static_cast<int>(r.blocks.size()) - 1;
  for (int f = 0; f < limit; ++f) {
    run(*s, 1);
    if (!deck->playing() && deck->current_block() >= last) {
      r.frames = f;
      break;
    }
  }
  r.block = deck->current_block();
  r.playing = deck->playing();
  r.ram = ram_of(*s);
  return r;
}

} // namespace

TEST_CASE("CPC tape: the deck reads the firmware's headers and checks their CRCs", "[amstradcpc][tape]") {
  const auto file = local_dir() / "amstradcpc" / "tape" / "Stardust__RERELEASE_KIXX.cdt";
  if (!std::filesystem::exists(file)) {
    SKIP("local test media absent");
  }
  auto s = boot("CPC464");
  const auto slots = s->core().service<emu::MediaBay>()->slots();
  for (std::size_t i = 0; i < slots.size(); ++i) {
    if (slots[i].id == "tape") {
      s->insert_media(i, read_file(file), "Stardust.cdt");
    }
  }
  auto* deck = s->core().service<emu::TapeDeckStatus>();
  // the data blocks (the tape opens with a pause)
  std::vector<emu::TapeDeckStatus::Block> blocks;
  for (const auto& b : deck->block_details()) {
    if (b.title.rfind("Header", 0) == 0 || b.title.rfind("Data", 0) == 0) {
      blocks.push_back(b);
    }
  }
  REQUIRE(blocks.size() >= 4);
  CHECK(blocks[0].title == "Header: STARDUST, block 1");
  CHECK(blocks[0].starts_program);
  CHECK(blocks[0].checksum_ok == std::optional<bool>(true));
  CHECK(blocks[1].title.rfind("Data, ", 0) == 0);
  CHECK(blocks[1].checksum_ok == std::optional<bool>(true));
  CHECK(blocks[2].title == "Header: LOADER, block 1");
  CHECK(blocks[2].starts_program);
  CHECK(blocks[2].program == blocks[0].program + 1);
  CHECK(blocks[2].program_name == "LOADER");
}

// Slow (minutes of tape twice): run it in a release build. Stardust's loader stops the tape in its 48K
// turbo block (block 6) and leaves the rest for later, accelerated or not, so the load is taken to there.
// Most of the time left is the loader's own work between edges, which runs as ever.
TEST_CASE("CPC tape: loader acceleration loads the same, sooner", "[amstradcpc][tape][.slow]") {
  const auto file = local_dir() / "amstradcpc" / "tape" / "Stardust__RERELEASE_KIXX.cdt";
  if (!std::filesystem::exists(file)) {
    SKIP("local test media absent");
  }
  const auto fast = load_tape(file, true, 30'000, 6);
  REQUIRE(fast.frames > 0);
  const auto slow = load_tape(file, false, 30'000, 6);
  REQUIRE(slow.frames > 0);
  INFO("accelerated " << fast.frames << " frames, real time " << slow.frames);
  CHECK(fast.frames * 2 < slow.frames);
  // What was loaded is the same: all of memory below the loader's stack (&BFC0). The stack and the screen
  // differ: the loader animates the loading screen as it goes, so they hold where it had got to.
  REQUIRE(fast.ram.size() == slow.ram.size());
  std::size_t differ = 0;
  std::string ranges;  // where they differ, to tell loader state from game data
  for (std::size_t i = 0; i < 0xBFC0; ++i) {
    if (fast.ram[i] != slow.ram[i]) {
      if (differ == 0 || fast.ram[i - 1] == slow.ram[i - 1]) {
        char b[16];
        std::snprintf(b, sizeof b, " &%04zX", i);
        ranges += b;
      }
      ++differ;
    }
  }
  INFO(differ << " bytes differ, from" << ranges);
  CHECK(differ == 0);
}

// The same on a folder of tapes (VITRINE_ACCEL_DIR): each loaded in real time until the tape stops for good
// (its last block, or a multiload waiting for the game), then with acceleration until it stops at the same
// block, and the RAM compared. For checking the accelerator on loaders the survey finds (docs/cpc-loaders.md).
TEST_CASE("CPC tape: loader acceleration loads a folder of tapes the same", "[.slow]") {
  const char* dir_env = std::getenv("VITRINE_ACCEL_DIR");
  if (dir_env == nullptr) {
    SKIP("VITRINE_ACCEL_DIR not set");
  }
  for (const auto& e : std::filesystem::directory_iterator(dir_env)) {
    if (!e.is_regular_file() || e.path().extension() != ".cdt") {
      continue;
    }
    const auto name = e.path().filename().string();
    INFO(name);
    auto slow = load_tape(e.path(), false, 90'000);
    if (slow.playing) {
      WARN(name << ": still loading after 90,000 frames in real time; not compared");
      continue;
    }
    // stopped short of the end (a multiload): the frame it stopped at, found again
    if (slow.frames < 0) {
      slow = load_tape(e.path(), false, 90'000, slow.block);
    }
    const auto fast = load_tape(e.path(), true, 90'000, slow.block);
    REQUIRE(fast.frames >= 0);
    std::size_t differ = 0;
    for (std::size_t i = 0; i < fast.ram.size(); ++i) {
      differ += fast.ram[i] != slow.ram[i] ? 1 : 0;
    }
    // where they differ, as ranges (the screen at &C000 animating while it loads is expected)
    std::string ranges;
    for (std::size_t i = 0; i < fast.ram.size();) {
      if (fast.ram[i] == slow.ram[i]) {
        ++i;
        continue;
      }
      std::size_t j = i;
      while (j < fast.ram.size() && fast.ram[j] != slow.ram[j]) {
        ++j;
      }
      char buf[32];
      std::snprintf(buf, sizeof buf, " &%05zX-&%05zX", i, j - 1);
      ranges += buf;
      i = j;
    }
    WARN(name << ": to block " << slow.block << ", accelerated " << fast.frames << " frames, real time "
              << slow.frames << ", " << differ << " bytes differ:" << ranges.substr(0, 600));
    CHECK(fast.frames < slow.frames);
    CHECK(differ < 64);
  }
}

// The loaders' edge loops on a folder of tapes (VITRINE_CDT_DIR, else the local test tapes): each
// tape LOADed on a 464 for VITRINE_SURVEY_FRAMES frames (default 3000) with acceleration, and every edge
// loop found reported with its code and whether it was accelerated. A tool for widening the
// accelerator (docs/cpc-loaders.md), not a check.
TEST_CASE("CPC tape: survey of the loaders' edge loops", "[.survey]") {
  const char* dir_env = std::getenv("VITRINE_CDT_DIR");
  const std::filesystem::path dir = dir_env != nullptr ? dir_env : (local_dir() / "amstradcpc").string();
  const char* frames_env = std::getenv("VITRINE_SURVEY_FRAMES");
  const int limit = frames_env != nullptr ? std::atoi(frames_env) : 3000;
  struct Seen {
    cores::cpc::LoaderAccel::LoopReport report;
    std::vector<std::string> tapes;
  };
  std::map<std::string, Seen> loops;  // by the loop's code
  for (const auto& e : std::filesystem::recursive_directory_iterator(dir)) {
    auto ext = e.path().extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (!e.is_regular_file() || ext != ".cdt") {
      continue;
    }
    std::map<std::uint16_t, cores::cpc::LoaderAccel::LoopReport> survey;
    cores::cpc::LoaderAccel::set_survey(&survey);
    try {
      auto s = boot("CPC464");
      const auto slots = s->core().service<emu::MediaBay>()->slots();
      for (std::size_t i = 0; i < slots.size(); ++i) {
        if (slots[i].id == "tape") {
          s->insert_media(i, read_file(e.path()), e.path().filename().string());
        }
      }
      run(*s, 250);
      type(*s, "run\"");
      run(*s, 20);
      press(*s, {"Key SPACE"});
      run(*s, limit);
    } catch (const std::exception& ex) {
      std::printf("%s: %s\n", e.path().filename().string().c_str(), ex.what());
    }
    cores::cpc::LoaderAccel::set_survey(nullptr);
    for (const auto& [pc, r] : survey) {
      std::string key;
      char hex[4];
      for (std::size_t k = 0; k < r.bytes.size(); ++k) {
        std::snprintf(hex, sizeof hex, "%02X", r.bytes[k]);
        key += hex;
        if (k + 1 < r.bytes.size()) {
          key += k + 1 == 32 ? " | " : " ";
        }
      }
      auto& seen = loops[key];
      if (seen.tapes.empty()) {
        seen.report = r;
      } else {
        seen.report.steady_passes += r.steady_passes;
        seen.report.skips += r.skips;
        seen.report.skipped_passes += r.skipped_passes;
      }
      seen.tapes.push_back(e.path().filename().string());
    }
  }
  for (const auto& [key, seen] : loops) {
    const auto& r = seen.report;
    const auto name = cpcec_loaders::name_of(r.pc, [&](std::uint16_t a) {
      const int k = static_cast<std::int16_t>(a - r.pc) + 32;
      return k >= 0 && k < static_cast<int>(r.bytes.size()) ? r.bytes[static_cast<std::size_t>(k)] : std::uint8_t{0};
    });
    std::printf("[%s] ", name.empty() ? "unlisted" : name.c_str());
    std::printf("loop at &%04X, %d cycles a pass: %s; %lld steady passes, %lld skips of %lld passes\n  %s\n  tapes:",
                r.pc, r.pass_cycles, r.verdict.c_str(), static_cast<long long>(r.steady_passes),
                static_cast<long long>(r.skips), static_cast<long long>(r.skipped_passes), key.c_str());
    for (const auto& t : seen.tapes) {
      std::printf(" %s;", t.c_str());
    }
    std::printf("\n");
  }
}

