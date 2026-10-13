// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/drive_sounds.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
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

// sounds/3inch with recognisable levels: start 1000, loop 100, stop 2000, step 5000 (10 samples)
std::filesystem::path make_sounds() {
  const auto dir = std::filesystem::temp_directory_path() / "vitrine_drive_sounds_tests";
  std::filesystem::create_directories(dir / "3inch");
  write_wav(dir / "3inch/motor_start.wav", std::vector<std::int16_t>(400, 1000));
  write_wav(dir / "3inch/motor_loop.wav", std::vector<std::int16_t>(300, 100));
  write_wav(dir / "3inch/motor_stop.wav", std::vector<std::int16_t>(200, 2000));
  write_wav(dir / "3inch/step.wav", std::vector<std::int16_t>(10, 5000));
  return dir;
}

std::vector<std::int16_t> run(DriveSounds& sounds, const DriveActivity::Drive& drive) {
  std::vector<std::int16_t> frame(960 * 2, 0);  // 20 ms of stereo silence
  const std::vector<DriveActivity::Drive> drives{drive};
  sounds.frame(frame, drives, 1.0f);
  return frame;
}

} // namespace

TEST_CASE("Drive sounds: spin-up into the motor loop, steps at the step rate, spin-down", "[frontend][drive-sounds]") {
  DriveSounds sounds(make_sounds());
  DriveActivity::Drive d{"3inch", false, true, 0, 6};
  CHECK(run(sounds, d)[0] == 0);  // first sight, motor off: silence

  d.motor = true;
  const auto start = run(sounds, d);
  CHECK(start[0] == 1000);            // the spin-up
  CHECK(start[2 * 350] == 1000 + 100);  // the loop joins at three quarters of it
  CHECK(start[2 * 500] == 100);        // then the loop alone
  CHECK(start[1] == start[0]);         // both channels

  d.steps = 3;  // three steps, 6 ms (288 samples) apart
  const auto steps = run(sounds, d);
  CHECK(steps[0] == 5100);
  CHECK(steps[2 * 288] == 5100);
  CHECK(steps[2 * 576] == 5100);
  CHECK(steps[2 * 100] == 100);

  d.motor = false;
  const auto stop = run(sounds, d);
  CHECK(stop[0] > 2000);          // the spin-down, over the loop fading out (20 ms)
  CHECK(stop[2 * 500] > 0);
  CHECK(stop[2 * 500] < 100);
  CHECK(run(sounds, d)[0] == 0);  // the next frame: both done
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
  CHECK(later[0] == 100);  // only the motor: the steps were heard (silently) when they happened
}
