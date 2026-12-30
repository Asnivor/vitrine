// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/registry.h"
#include "cores/zxspectrum/media/rzx.h"
#include "emu/services.h"
#include "host/firmware/firmware_manager.h"
#include "host/session.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using namespace vitrine;

namespace {

const emu::CoreFactory& zx() {
  const auto* f = cores::find_core("zxspectrum");
  REQUIRE(f != nullptr);
  return *f;
}

std::unique_ptr<host::Session> boot(const std::string& model) {
  static host::FirmwareManager fw({}, std::filesystem::path(VITRINE_SOURCE_DIR) / "firmware");
  const auto& f = zx();
  emu::SettingsValues sync(f.sync_schema());
  sync.set("machine", model);
  host::SessionOptions o;
  o.firmware = fw.provider(f.firmware());
  return std::make_unique<host::Session>(f, sync, emu::SettingsValues(f.settings_schema()), o);
}

emu::InputRecording& recording(host::Session& s) {
  auto* r = s.core().service<emu::InputRecording>();
  REQUIRE(r != nullptr);
  return *r;
}

// Runs a frame, typing a key now and then (so the recording has port values that vary).
void run_typing(host::Session& s, int frames, int& clock) {
  const auto& def = s.controller();
  const char* keys[] = {"Key A", "Key S", "Key D", "Key Space", "Key Q"};
  for (int i = 0; i < frames; ++i, ++clock) {
    auto in = s.make_input();
    if (clock % 20 < 4) {
      for (std::size_t b = 0; b < def.buttons().size(); ++b) {
        if (def.buttons()[b].name == keys[(clock / 20) % 5]) {
          in.set_pressed(b, true);
        }
      }
    }
    s.run_frame(in);
  }
}

void run(host::Session& s, int frames) {
  const auto idle = s.make_input();
  for (int i = 0; i < frames; ++i) {
    s.run_frame(idle);
  }
}

} // namespace

TEST_CASE("RZX input frame count cannot exceed the frame payload", "[zx][rzx]") {
  std::vector<std::uint8_t> file{'R', 'X', 'Z', '!', 0, 13, 0, 0, 0, 0};
  file.push_back(0x80); // input block
  for (const std::uint8_t byte : {18, 0, 0, 0}) {
    file.push_back(byte);
  }
  file.insert(file.end(), {0xFF, 0xFF, 0xFF, 0xFF}); // count
  file.insert(file.end(), {0, 0, 0, 0});             // tstates
  file.insert(file.end(), {0, 0, 0, 0});             // flags
  file.insert(file.end(), {0, 0, 0, 0});             // one 4-byte frame header
  // The count still lies about 0xFFFFFFFF frames.
  CHECK_THROWS_AS(cores::zx::read_rzx(file), cores::zx::RzxError);
}

TEST_CASE("RZX files write and read back, repeated frames and segments included", "[zx][rzx]") {
  cores::zx::Rzx rzx;
  rzx.creator = "Vitrine";
  rzx.creator_minor = 1;
  rzx.inputs = {0xBF, 0xFE, 0xBF, 0xFE, 0x1F};
  cores::zx::RzxSegment a;
  a.snapshot_ext = "z80";
  a.snapshot = std::vector<std::uint8_t>(1000, 0x5A);
  a.frames = {{100, 0, 2}, {200, 2, 2}, {300, 4, 0}};  // the second repeats the first's values
  cores::zx::RzxSegment b;
  b.snapshot_ext = "sna";
  b.snapshot = {1, 2, 3};
  b.frames = {{4, 4, 1}};
  rzx.segments = {a, b};

  const auto file = cores::zx::write_rzx(rzx);
  REQUIRE(cores::zx::is_rzx(file));
  const auto back = cores::zx::read_rzx(file);
  CHECK(back.creator == "Vitrine");
  CHECK(back.creator_minor == 1);
  REQUIRE(back.segments.size() == 2);
  CHECK(back.frame_count() == 4);
  CHECK(back.segments[0].snapshot == a.snapshot);
  CHECK(back.segments[1].snapshot_ext == "sna");
  const auto values = [&](const cores::zx::Rzx& r, std::size_t seg, std::size_t frame) {
    const auto& f = r.segments[seg].frames[frame];
    return std::vector<std::uint8_t>(r.inputs.begin() + f.in_offset, r.inputs.begin() + f.in_offset + f.in_count);
  };
  for (std::size_t seg = 0; seg < 2; ++seg) {
    for (std::size_t f = 0; f < rzx.segments[seg].frames.size(); ++f) {
      CHECK(back.segments[seg].frames[f].fetches == rzx.segments[seg].frames[f].fetches);
      CHECK(values(back, seg, f) == values(rzx, seg, f));
    }
  }
  // the repeat is stored once
  CHECK(back.inputs.size() == 3);
}

TEST_CASE("An RZX recording plays back in step to the same picture", "[zx][rzx]") {
  for (const char* model : {"ZXSpectrum48", "ZXSpectrum128"}) {
    INFO(model);
    auto rec = boot(model);
    int clock = 0;
    run(*rec, 100);
    REQUIRE(recording(*rec).start_recording());
    run_typing(*rec, 150, clock);
    // a state loaded while recording winds the recording back to it
    const auto state = rec->save_state();
    const auto frames_then = recording(*rec).recorded_frames();
    run_typing(*rec, 40, clock);
    rec->load_state(state);
    CHECK(recording(*rec).recorded_frames() == frames_then);
    run_typing(*rec, 150, clock);
    const auto frames = recording(*rec).recorded_frames();
    const auto done = recording(*rec).finish_recording();
    REQUIRE(done.error.empty());
    const auto parsed = cores::zx::read_rzx(done.file);
    CHECK(parsed.frame_count() == frames);
    CHECK(parsed.inputs.size() > 100);

    auto play = boot(model);
    play->insert_media(recording(*play).recording_slot(), done.file, "test.rzx");
    std::vector<std::byte> mid;
    host::FrameDigest at_mid;
    for (std::uint64_t i = 0; i < frames; ++i) {
      run(*play, 1);
      if (i == frames / 2) {
        mid = play->save_state();
      }
      if (i == frames / 2 + 50) {
        at_mid = play->digest();
      }
    }
    const auto p = recording(*play).playback();
    CHECK(p.frame == frames);
    CHECK_FALSE(p.out_of_step);
    CHECK(play->digest().video == rec->digest().video);

    // a state taken while playing replays the same way
    play->load_state(mid);
    run(*play, 50);
    CHECK(play->digest().video == at_mid.video);
    CHECK(recording(*play).playback().playing);
  }
}

TEST_CASE("RZX files from other emulators play in step", "[zx][rzx]") {
  const auto dir = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/rzx";
  struct File {
    const char* name;
    const char* model;
  };
  int played = 0;
  for (const auto& f : {File{"abbaye.rzx", "ZXSpectrum128"}, File{"exolon.rzx", "ZXSpectrum48"},
                        File{"head.rzx", "ZXSpectrum128"},
                        File{"myth.rzx", "ZXSpectrum128"}}) {  // six segments: the second starts at 2064
    std::ifstream in(dir / f.name, std::ios::binary);
    if (!in) {
      continue;
    }
    INFO(f.name);
    std::vector<std::uint8_t> image((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto s = boot(f.model);
    s->insert_media(recording(*s).recording_slot(), image, f.name);
    run(*s, 3000);
    const auto p = recording(*s).playback();
    CHECK_FALSE(p.out_of_step);
    CHECK(p.frame == 3000);
    ++played;
  }
  if (played == 0) {
    SKIP("no RZX files in tests/data/local/rzx");
  }
}

TEST_CASE("A snapshot applied mid-session keeps the frame's timing", "[zx][rzx]") {
  // A snapshot of the machine after a while, put back in later: the CPU is reset for it, but its
  // cycle count, which the frame is measured in, runs on.
  auto s = boot("ZXSpectrum128");
  run(*s, 120);
  auto* exporter = s->core().service<emu::SnapshotExport>();
  REQUIRE(exporter != nullptr);
  exporter->request_snapshot();
  run(*s, 1);
  const auto snap = exporter->take_snapshot();
  REQUIRE(snap.has_value());
  run(*s, 300);
  auto* bay = s->core().service<emu::MediaBay>();
  REQUIRE(bay != nullptr);
  std::size_t slot = 0;
  for (std::size_t i = 0; i < bay->slots().size(); ++i) {
    if (bay->slots()[i].id == "snapshot") {
      slot = i;
    }
  }
  s->insert_media(slot, *snap, "mid.z80");
  // each frame is still a whole frame of the 128's (70908 T-states), give or take an instruction
  const auto idle = s->make_input();
  for (int i = 0; i < 50; ++i) {
    const auto r = s->run_frame(idle);
    INFO("frame " << i);
    CHECK(r.cycles > 70908 - 64);
    CHECK(r.cycles < 70908 + 64);
  }
}

TEST_CASE("Taking over from a playing RZX keeps it and records on", "[zx][rzx]") {
  // a recording to play: Vitrine's own, made here
  auto rec = boot("ZXSpectrum48");
  int clock = 0;
  run(*rec, 60);
  REQUIRE(recording(*rec).start_recording());
  run_typing(*rec, 200, clock);
  const auto first = recording(*rec).finish_recording();
  REQUIRE(first.error.empty());

  // play half of it, take over, and play on live
  auto s = boot("ZXSpectrum48");
  s->insert_media(recording(*s).recording_slot(), first.file, "first.rzx");
  run(*s, 100);
  REQUIRE(recording(*s).take_over_recording());
  CHECK_FALSE(recording(*s).playback().playing);
  run_typing(*s, 150, clock);
  const auto frames = recording(*s).recorded_frames();
  const auto done = recording(*s).finish_recording();
  REQUIRE(done.error.empty());
  CHECK(frames >= 100 + 149);

  // the result: the first part and then the new play, in step to the same picture
  auto play = boot("ZXSpectrum48");
  play->insert_media(recording(*play).recording_slot(), done.file, "taken.rzx");
  run(*play, static_cast<int>(frames));
  CHECK(recording(*play).playback().frame == frames);
  CHECK_FALSE(recording(*play).playback().out_of_step);
  CHECK(play->digest().video == s->digest().video);
}

// Spectaculator before 6.25 had a CMOS Z80 and its recordings with it, from their first frame: OUT (C),0 sends &FF.
TEST_CASE("RZX: an old Spectaculator recording plays on a CMOS Z80", "[zx][rzx]") {
  const auto border = [](int major) {
    cores::zx::Snapshot snap;
    snap.pc = 0x8000;
    snap.sp = 0x7F00;
    snap.border = 2;
    for (const std::size_t bank : {5, 2, 0}) {
      snap.banks[bank] = std::vector<std::uint8_t>(0x4000, 0);
    }
    // DI : LD BC,&FE : OUT (C),0 : JR $
    const std::vector<std::uint8_t> code = {0xF3, 0x01, 0xFE, 0x00, 0xED, 0x71, 0x18, 0xFE};
    std::copy(code.begin(), code.end(), snap.banks[2]->begin());
    cores::zx::Rzx rzx;
    rzx.creator = "Spectaculator";
    rzx.creator_major = static_cast<decltype(rzx.creator_major)>(major);
    cores::zx::RzxSegment segment;
    segment.snapshot_ext = "szx";
    segment.snapshot = cores::zx::write_szx(snap);
    for (int i = 0; i < 5; ++i) {
      segment.frames.push_back({5000, 0, 0});
    }
    rzx.segments = {segment};
    auto s = boot("ZXSpectrum48");
    run(*s, 5);
    s->insert_media(recording(*s).recording_slot(), cores::zx::write_rzx(rzx), "test.rzx");
    run(*s, 4);
    return s->core().video().pixels[0] & 0xFFFFFF;
  };
  CHECK(border(60) != 0);
  CHECK(border(90) == 0);
}
