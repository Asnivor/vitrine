// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "host/input_generator.h"
#include "host/rewind/rewinder.h"
#include "host/session.h"
#include "host/state/codec.h"
#include "host/state/savestate_file.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <random>
#include <vector>

using namespace vitrine;
using Catch::Matchers::ContainsSubstring;
namespace fs = std::filesystem;

namespace {

const emu::CoreFactory& testcore() { return *cores::find_core("testcore"); }

host::Session make_session(std::initializer_list<const char*> sync = {}) {
  emu::SettingsValues values(testcore().sync_schema());
  for (const char* a : sync) {
    values.set_assignment(a);
  }
  return host::Session(testcore(), values, emu::SettingsValues(testcore().settings_schema()));
}

void run(host::Session& s, int frames, std::vector<host::FrameDigest>* digests = nullptr) {
  const host::RandomInput gen(s.controller(), 11);
  auto in = s.make_input();
  for (int i = 0; i < frames; ++i) {
    gen.fill(in, s.core().counters().frame);
    s.run_frame(in);
    if (digests != nullptr) {
      digests->push_back(s.digest());
    }
  }
}

std::vector<std::byte> bytes(std::string_view s) {
  const auto b = host::as_bytes(s);
  return {b.begin(), b.end()};
}

} // namespace

TEST_CASE("zstd round-trips and rejects garbage", "[host][state]") {
  std::vector<std::byte> data(10000);
  for (std::size_t i = 0; i < data.size(); ++i) {
    data[i] = static_cast<std::byte>(i % 7);
  }
  const auto packed = host::zstd_compress(data, 3);
  CHECK(packed.size() < data.size() / 10);
  CHECK(host::zstd_decompress(packed) == data);
  CHECK_THROWS(host::zstd_decompress(bytes("not zstd at all")));
}

TEST_CASE("Zip archives round-trip stored and deflated entries", "[host][state]") {
  host::ZipWriter w;
  w.add_text("a.txt", "hello hello hello hello");
  w.add("b.bin", bytes("\x01\x02\x03"), false);
  const auto zip = w.finish();

  const host::ZipReader r(zip);
  CHECK(r.names() == std::vector<std::string>{"a.txt", "b.bin"});
  CHECK(host::to_string(*r.read("a.txt")) == "hello hello hello hello");
  CHECK(*r.read("b.bin") == bytes("\x01\x02\x03"));
  CHECK_FALSE(r.read("missing").has_value());
  CHECK_THROWS(host::ZipReader(bytes("PK nope")));
}

TEST_CASE("A savestate file restores the exact machine in a fresh session", "[host][state]") {
  auto a = make_session();
  run(a, 120);
  const auto file = host::write_savestate(a);
  std::vector<host::FrameDigest> expected;
  run(a, 60, &expected);

  auto b = make_session();
  const auto loaded = host::read_savestate(b, file);
  CHECK(loaded.warnings.empty());
  CHECK(loaded.info.core == "testcore");
  CHECK(loaded.info.frame == 120);
  CHECK_FALSE(loaded.info.saved_at.empty());
  CHECK(loaded.framebuffer_png.size() > 8);
  std::vector<host::FrameDigest> actual;
  run(b, 60, &actual);
  CHECK(actual == expected);
}

TEST_CASE("A savestate file has BizHawk's container layout", "[host][state]") {
  auto s = make_session();
  run(s, 5);
  const host::ZipReader zip(host::write_savestate(s));
  CHECK(host::to_string(*zip.read("BizState 1.0")) == "3");
  CHECK(host::to_string(*zip.read("BizVersion.txt")).starts_with("Vitrine "));
  CHECK(zip.read("Core.bin.zst").has_value());
  CHECK(zip.read("SyncSettings.json").has_value());
  CHECK(zip.read("Framebuffer.png").has_value());
  CHECK(zip.read("Info.json").has_value());
}

TEST_CASE("Loading a savestate is refused with a clear reason", "[host][state]") {
  auto s = make_session({"seed=2"});
  run(s, 10);
  const auto before = s.save_state();

  SECTION("not a state at all") {
    CHECK_THROWS_WITH(host::read_savestate(s, bytes("hello")), ContainsSubstring("not a savestate"));
  }
  SECTION("different machine settings") {
    auto other = make_session({"seed=3"});
    run(other, 10);
    CHECK_THROWS_WITH(host::read_savestate(s, host::write_savestate(other)),
                      ContainsSubstring("different machine settings"));
  }
  SECTION("a damaged core lump") {
    host::ZipWriter w;
    w.add_text("BizState 1.0", "3");
    w.add_text("SyncSettings.json", s.sync_settings().to_json());
    w.add("Core.bin.zst", bytes("garbage"), false);
    CHECK_THROWS_WITH(host::read_savestate(s, w.finish()), ContainsSubstring("damaged"));
  }
  CHECK(s.save_state() == before);  // untouched by any failure
}

TEST_CASE("Savestate files on disk keep a backup", "[host][state]") {
  std::random_device rd;
  const auto dir = fs::temp_directory_path() / ("vitrine-state-" + std::to_string(rd()));
  const auto file = dir / "slot1.State";
  auto s = make_session();
  run(s, 10);
  host::save_state_file(s, file);
  run(s, 10);
  host::save_state_file(s, file);
  CHECK(fs::exists(file));
  CHECK(fs::exists(dir / "slot1.State.bak"));

  auto fresh = make_session();
  CHECK(host::load_state_file(fresh, file).info.frame == 20);
  const auto info = host::peek_savestate(host::read_file(dir / "slot1.State.bak"));
  REQUIRE(info.has_value());
  CHECK(info->frame == 10);
  std::error_code ec;
  fs::remove_all(dir, ec);
}

TEST_CASE("Rewinder keeps states newest-last and evicts the oldest", "[host][rewind]") {
  const bool compress = GENERATE(false, true);
  // Room for roughly 20 of the 1000-byte states below.
  host::Rewinder r({.buffer_bytes = 20 * 1050, .target_frames = 600, .fixed_interval = 1, .compress = compress});
  std::vector<std::byte> state(1000);
  std::uint32_t lcg = 1;
  for (std::uint64_t f = 0; f < 50; ++f) {
    for (auto& b : state) {  // pseudo-random, so compression can't shrink it much
      lcg = lcg * 1664525u + 1013904223u;
      b = static_cast<std::byte>(lcg >> 24);
    }
    state[1] = static_cast<std::byte>(f);  // a marker to identify the state
    r.capture(f, state);
  }
  CHECK(r.newest_frame() == 49);
  CHECK(r.oldest_frame() >= 25);  // older ones were evicted to make room
  CHECK(r.oldest_frame() <= 35);
  CHECK(r.used_bytes() <= 20 * 1050);

  std::uint64_t frame = 0;
  const auto got = r.newest_before(40, &frame);
  REQUIRE_FALSE(got.empty());
  CHECK(frame == 39);
  CHECK(got[1] == static_cast<std::byte>(39));
  CHECK(r.newest_frame() == 39);  // newer states were dropped
}

TEST_CASE("Rewinder adapts its interval to the state size", "[host][rewind]") {
  host::Rewinder r({.buffer_bytes = 100 * 1000, .target_frames = 600, .fixed_interval = 0, .compress = false});
  CHECK(r.interval() == 1);
  r.capture(0, std::vector<std::byte>(1000));  // 100 states fit -> every 6 frames covers 600
  CHECK(r.interval() == 6);
  CHECK_FALSE(r.should_capture(5));
  CHECK(r.should_capture(6));
  r.capture(6, std::vector<std::byte>(1000));
  CHECK_FALSE(r.should_capture(6));  // already stored
  CHECK(r.should_capture(3));        // going back in time starts a new timeline
}

TEST_CASE("Rewinder keeps slow captures within their share of the frame time", "[host][rewind]") {
  host::Rewinder r({.buffer_bytes = 100 * 1000 * 1000, .target_frames = 600, .fixed_interval = 0, .compress = false});
  r.capture(0, std::vector<std::byte>(1000));
  CHECK(r.interval() == 1);
  // an Amiga-sized capture: 5 ms against a 20 ms frame is 25%; at most 10% means every third frame
  r.note_capture_cost(0.005, 0.020);
  CHECK(r.interval() == 3);
  CHECK_FALSE(r.should_capture(2));
  CHECK(r.should_capture(3));
  // smoothed: one quick capture brings it down only part of the way
  r.note_capture_cost(0.0001, 0.020);
  CHECK(r.interval() == 2);
  for (int i = 0; i < 20; ++i) {
    r.note_capture_cost(0.0001, 0.020);
  }
  CHECK(r.interval() == 1);
  // 0 turns the limit off
  host::Rewinder off({.buffer_bytes = 100 * 1000 * 1000, .max_capture_share = 0});
  off.note_capture_cost(1.0, 0.020);
  CHECK(off.interval() == 1);
}

TEST_CASE("Rewinder spaces captures further apart when scaled", "[host][rewind]") {
  host::Rewinder r({.buffer_bytes = 100 * 1000, .target_frames = 600, .fixed_interval = 2, .compress = false});
  r.capture(0, std::vector<std::byte>(1000));
  r.set_interval_scale(4);  // e.g. fast-forward at 400%
  CHECK(r.interval() == 2);
  CHECK_FALSE(r.should_capture(7));
  CHECK(r.should_capture(8));
  r.set_interval_scale(0);  // treated as 1
  CHECK(r.interval_scale() == 1);
  CHECK(r.should_capture(2));
}

TEST_CASE("Rewinder survives a state bigger than the whole buffer", "[host][rewind]") {
  host::Rewinder r({.buffer_bytes = 100, .target_frames = 600, .fixed_interval = 1, .compress = false});
  r.capture(0, std::vector<std::byte>(1000));
  CHECK(r.count() == 0);
}

TEST_CASE("Rewinding a session replays the same frames", "[host][rewind]") {
  auto s = make_session();
  s.enable_rewind({.buffer_bytes = 64u * 1024 * 1024, .target_frames = 600, .fixed_interval = 1, .compress = true});
  std::vector<host::FrameDigest> history;
  run(s, 200, &history);  // history[i] = digest after the frame that made the counter i+1

  // Each step: load the state from before the previous frame, then run one frame with the same
  // input; the result must match what was seen at that point the first time.
  const host::RandomInput gen(s.controller(), 11);
  auto in = s.make_input();
  for (int step = 0; step < 50; ++step) {
    REQUIRE(s.rewind_step());
    gen.fill(in, s.core().counters().frame);
    s.run_frame(in);
    const auto frame = s.core().counters().frame;
    REQUIRE(frame == 199 - static_cast<std::uint64_t>(step));
    CHECK(s.digest() == history[frame - 1]);
  }
}

TEST_CASE("Suspending rewind stops captures but keeps the buffer", "[host][rewind]") {
  auto s = make_session();
  s.enable_rewind({.buffer_bytes = 64u * 1024 * 1024, .target_frames = 600, .fixed_interval = 1, .compress = true});
  run(s, 20);
  const auto before = s.rewinder()->count();
  s.set_rewind_suspended(true);
  run(s, 20);
  CHECK(s.rewinder()->count() == before);
  s.set_rewind_suspended(false);
  run(s, 5);
  CHECK(s.rewinder()->count() > before);
}

TEST_CASE("Loading a state empties the rewind buffer", "[host][rewind]") {
  auto s = make_session();
  s.enable_rewind({});
  run(s, 30);
  const auto state = s.save_state();
  run(s, 30);
  REQUIRE(s.rewinder()->count() > 0);
  s.load_state(state);
  CHECK(s.rewinder()->count() == 0);
  CHECK_FALSE(s.rewind_step());
}

// Large states are packed by another thread, which must be the same to who asks for them.
TEST_CASE("Rewinder packs large states aside and gives back the same", "[host][rewind]") {
  constexpr std::size_t kSize = 400'000, kStates = 40;
  const auto state_at = [](std::uint64_t frame) {
    std::vector<std::byte> state(kSize);
    for (std::size_t at = 0; at < kSize; ++at) {
      state[at] = static_cast<std::byte>((at * (frame + 1)) >> 7 & 0xFF);
    }
    return state;
  };
  host::Rewinder aside({.buffer_bytes = 64u * 1024 * 1024, .fixed_interval = 1, .aside_bytes = 1000});
  host::Rewinder here({.buffer_bytes = 64u * 1024 * 1024, .fixed_interval = 1, .aside_bytes = 10'000'000});
  std::vector<std::byte> buffer;
  for (std::uint64_t frame = 0; frame < kStates; ++frame) {
    for (host::Rewinder* rewinder : {&aside, &here}) {
      REQUIRE(rewinder->should_capture(frame));
      buffer = state_at(frame);
      rewinder->capture(frame, buffer);
    }
  }
  CHECK(aside.count() == kStates);
  CHECK(aside.used_bytes() == here.used_bytes());
  for (std::uint64_t frame = kStates; frame-- > 0;) {
    std::uint64_t found = 0;
    const auto state = aside.newest_before(frame + 1, &found);
    REQUIRE(found == frame);
    REQUIRE(std::ranges::equal(state, state_at(frame)));
  }
}
