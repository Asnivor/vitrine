// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/drive_sounds.h"

#include "support/temp_path.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using vitrine::emu::DriveActivity;
using vitrine::frontend::DriveSounds;

namespace {

void write_wav(const std::filesystem::path& path, const std::vector<std::int16_t>& samples) {
  std::ofstream out(path, std::ios::binary);
  const auto put32 = [&](std::uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
  const auto put16 = [&](std::uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
  const auto bytes = static_cast<std::uint32_t>(samples.size() * 2);
  out.write("RIFF", 4);
  put32(36 + bytes);
  out.write("WAVEfmt ", 8);
  put32(16);
  put16(1);  // PCM
  put16(1);  // mono
  put32(48000);
  put32(96000);
  put16(2);
  put16(16);
  out.write("data", 4);
  put32(bytes);
  out.write(reinterpret_cast<const char*>(samples.data()), bytes);
}

// The test sounds alternate in sign every sample (the highest frequency there is), so the drive
// sounds' 200 Hz low cut passes them whole, and their size says which are playing.
std::vector<std::int16_t> tone(std::size_t n, std::int16_t level) {
  std::vector<std::int16_t> v(n);
  for (std::size_t i = 0; i < n; ++i) {
    v[i] = static_cast<std::int16_t>(i % 2 == 0 ? level : -level);
  }
  return v;
}

// sounds/3inch with recognisable levels: start 1000, loop 500, stop 2000 (the motor plays them at
// 0.4: 400, 200, 800), step 5000 (10 samples)
std::filesystem::path make_sounds(const std::string& name = "vitrine_drive_sounds_tests") {
  const auto dir = vitrine::test::temp_path(name);
  std::filesystem::create_directories(dir / "3inch");
  write_wav(dir / "3inch/motor_start.wav", tone(400, 1000));
  write_wav(dir / "3inch/motor_loop.wav", tone(300, 500));
  write_wav(dir / "3inch/motor_stop.wav", tone(200, 2000));
  write_wav(dir / "3inch/step.wav", tone(10, 5000));
  return dir;
}

std::vector<std::int16_t> run(DriveSounds& sounds, const DriveActivity::Drive& drive) {
  std::vector<std::int16_t> frame(960 * 2, 0);  // 20 ms of stereo silence
  const std::vector<DriveActivity::Drive> drives{drive};
  sounds.frame(frame, drives, 1.0f);
  return frame;
}

// the size of the sample, within the filter's few percent
bool near(std::int16_t sample, int expected) {
  return std::abs(std::abs(sample) - expected) <= expected / 20 + 20;
}

} // namespace

TEST_CASE("Drive sounds: spin-up into the motor loop, steps at the step rate, spin-down", "[frontend][drive-sounds]") {
  DriveSounds sounds(make_sounds());
  DriveActivity::Drive d{"3inch", false, true, 0, 6};
  CHECK(run(sounds, d)[0] == 0);  // first sight, motor off: silence

  d.motor = true;
  const auto start = run(sounds, d);
  CHECK(near(start[2 * 10], 400));        // the spin-up, below the head
  CHECK(near(start[2 * 350], 400 + 200)); // the loop joins at three quarters of it
  CHECK(near(start[2 * 500], 200));       // then the loop alone
  CHECK(start[1] == start[0]);            // both channels

  d.steps = 3;  // three steps, 6 ms (288 samples) apart
  const auto steps = run(sounds, d);
  CHECK(near(steps[2 * 2], 5200));
  CHECK(near(steps[2 * 288], 5200));
  CHECK(near(steps[2 * 576], 5200));
  CHECK(near(steps[2 * 100], 200));

  d.motor = false;
  const auto stop = run(sounds, d);
  CHECK(std::abs(stop[2 * 2]) > 800);  // the spin-down, over the loop fading out (20 ms)
  CHECK(std::abs(stop[2 * 500]) > 0);
  CHECK(std::abs(stop[2 * 500]) < 200);
  CHECK(std::abs(run(sounds, d)[0]) < 20);  // the next frame: both done
}

TEST_CASE("Drive sounds keep up silently, so steps don't burst out later", "[frontend][drive-sounds]") {
  DriveSounds sounds(make_sounds());
  DriveActivity::Drive d{"3inch", true, true, 0, 6};
  run(sounds, d);
  d.steps = 30;
  const std::vector<DriveActivity::Drive> drives{d};
  sounds.frame({}, drives, 1.0f);  // a fast-forwarded frame
  for (int i = 0; i < 10; ++i) {  // the seek: 30 steps x 6 ms
    sounds.frame({}, drives, 1.0f);
  }
  const auto later = run(sounds, d);
  CHECK(near(later[2 * 10], 200));  // only the motor: the steps were heard (silently) when they happened
}

TEST_CASE("Drive sounds lose their bass below 200 Hz", "[frontend][drive-sounds]") {
  const auto dir = make_sounds("vitrine_drive_sounds_lowcut");
  write_wav(dir / "3inch/step.wav", std::vector<std::int16_t>(960, 5000));  // a 20 ms push of DC
  DriveSounds sounds(dir);
  DriveActivity::Drive d{"3inch", false, true, 0, 6};
  run(sounds, d);
  d.steps = 1;
  const auto frame = run(sounds, d);
  CHECK(std::abs(frame[0]) > 4000);         // the edge gets through
  CHECK(std::abs(frame[2 * 800]) < 250);    // the steady part does not
}

TEST_CASE("Drive sounds without the motor: the head alone", "[frontend][drive-sounds]") {
  DriveSounds sounds(make_sounds("vitrine_drive_sounds_nomotor"));
  DriveActivity::Drive d{"3inch", false, true, 0, 6};
  const std::vector<std::int16_t> silence(960 * 2, 0);
  const auto quiet = [&](const DriveActivity::Drive& drive) {
    auto frame = silence;
    const std::vector<DriveActivity::Drive> drives{drive};
    sounds.frame(frame, drives, 1.0f, false);
    return frame;
  };
  quiet(d);
  d.motor = true;
  CHECK(quiet(d)[2 * 500] == 0);  // spinning up and running, unheard
  d.steps = 1;
  CHECK(near(quiet(d)[2 * 2], 5000));  // the step, without the loop under it
  d.motor = false;
  CHECK(std::abs(quiet(d)[2 * 100]) < 20);  // nor the spin-down
}

TEST_CASE("Drive sounds: a bump (the head against its stop) plays bump.wav, else the step", "[frontend][drive-sounds]") {
  const auto dir = make_sounds("vitrine_drive_sounds_bump");
  std::filesystem::create_directories(dir / "1541");
  for (const char* f : {"motor_start.wav", "motor_loop.wav", "motor_stop.wav", "step.wav"}) {
    std::filesystem::copy_file(dir / "3inch" / f, dir / "1541" / f, std::filesystem::copy_options::overwrite_existing);
  }
  write_wav(dir / "1541/bump.wav", tone(10, 9000));
  DriveSounds sounds(dir);
  DriveActivity::Drive d{"1541", false, true, 0, 6};
  run(sounds, d);
  d.steps = 3;  // three steps, the last two against the stop
  d.bumps = 2;
  const auto f = run(sounds, d);
  CHECK(near(f[2 * 2], 5000));
  CHECK(near(f[2 * 288], 9000));
  CHECK(near(f[2 * 576], 9000));
  // a drive without bump.wav knocks with its step
  DriveSounds plain(make_sounds("vitrine_drive_sounds_nobump"));
  DriveActivity::Drive p{"3inch", false, true, 0, 6};
  run(plain, p);
  p.steps = 1;
  p.bumps = 1;
  CHECK(near(run(plain, p)[2 * 2], 5000));
}

TEST_CASE("Drive sounds: a quick seek is a train of clicks, not its steps piled up", "[frontend][drive-sounds]") {
  // a 50 ms step recording and a drive that steps every 5 ms (the Atari 810's rate): played whole, ten would sound at
  // once, ten times as loud
  const auto dir = vitrine::test::temp_path("vitrine_drive_sounds_seek");
  std::filesystem::create_directories(dir / "3inch");
  write_wav(dir / "3inch/motor_start.wav", tone(400, 0));
  write_wav(dir / "3inch/motor_loop.wav", tone(300, 0));
  write_wav(dir / "3inch/motor_stop.wav", tone(200, 0));
  write_wav(dir / "3inch/step.wav", tone(2400, 3000));
  DriveSounds sounds(dir);
  DriveActivity::Drive d{"3inch", true, true, 0, 5};
  run(sounds, d);  // first sight
  d.steps = 10;
  int peak = 0;
  int sounding = 0;
  for (int f = 0; f < 6; ++f) {
    for (const auto sample : run(sounds, d)) {
      peak = std::max(peak, std::abs(static_cast<int>(sample)));
      sounding += sample != 0 ? 1 : 0;
    }
  }
  CHECK(peak < 3000 * 3 / 2);       // one click at a time
  CHECK(sounding > 2 * 2400 * 9 / 10);  // and the last rings out in full: 45 ms of clicks, then 50 ms of the last
}
