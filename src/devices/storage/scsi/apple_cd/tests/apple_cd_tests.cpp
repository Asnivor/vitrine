// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/scsi/apple_cd/apple_cd.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::uint32_t kClock = 1000000;
constexpr int kId = 3;
constexpr int kDataSectors = 300;
constexpr int kAudioSectors = 150; // two seconds

using Bytes = std::vector<std::uint8_t>;

// A disc of a data track, whose sectors are full of their own number, and an audio track of a steady level.
optical::CdImage disc() {
  constexpr std::string_view kCue = "FILE \"data\" BINARY\n  TRACK 01 MODE1/2048\n    INDEX 01 00:00:00\n"
                                    "FILE \"music\" BINARY\n  TRACK 02 AUDIO\n    INDEX 01 00:00:00\n";
  return optical::CdImage::from_cue(kCue, [](std::string_view name) -> std::optional<Bytes> {
    Bytes bytes;
    if (name == "data") {
      for (int sector = 0; sector < kDataSectors; ++sector) {
        bytes.insert(bytes.end(), optical::kDataSectorBytes, static_cast<std::uint8_t>(sector));
        bytes[bytes.size() - optical::kDataSectorBytes + 512] = 0xa5; // the second small block's first byte
      }
    } else {
      for (int i = 0; i < kAudioSectors * 588; ++i) {
        bytes.insert(bytes.end(), {0x00, 0x10, 0x00, 0x20}); // left 1000h, right 2000h
      }
    }
    return bytes;
  });
}

// The computer's side, by the bus's lines.
struct Bench {
  AppleCd drive{kId, kClock};
  ScsiInitiatorLines bus;
  std::uint64_t now = 0;
  std::uint64_t waited = 0; // for the last command's first byte of data or status

  void step() {
    ++now;
    drive.update(bus, now);
  }
  struct Answer {
    int status = -1;
    Bytes data;
  };
  Answer command(const Bytes& bytes, const Bytes& parameters = {}) {
    Answer answer;
    bus.select = true;
    bus.data = 1 << kId;
    step();
    REQUIRE(drive.lines().busy);
    bus.select = false;
    step();
    std::size_t sent = 0;
    std::size_t given = 0;
    std::uint64_t asked = 0;
    while (drive.lines().busy) {
      while (drive.lines().busy && !drive.lines().request) {
        step();
      }
      if (!drive.lines().busy) {
        break;
      }
      const int phase = drive.lines().phase();
      if (phase != 2 && asked != 0) {
        waited = now - asked;
        asked = 0;
      }
      const std::uint8_t value = drive.lines().data;
      if (phase == 2) {
        bus.data = bytes.at(sent++);
        asked = now;
      } else if (phase == 0) {
        bus.data = parameters.at(given++);
      } else if (phase == 1) {
        answer.data.push_back(value);
      } else if (phase == 3) {
        answer.status = value;
      }
      bus.acknowledge = true;
      step();
      bus.acknowledge = false;
      step();
    }
    CHECK(sent == bytes.size());
    return answer;
  }
  int sense_code() { return command({0x03, 0, 0, 0, 18, 0}).data.at(12); }
};

TEST_CASE("Apple CD: it names itself, and says when it has no disc", "[scsi][applecd]") {
  Bench bench;
  const auto name = bench.command({0x12, 0, 0, 0, 54, 0});
  CHECK(name.status == 0);
  REQUIRE(name.data.size() == 54);
  CHECK(name.data[0] == 5);
  CHECK(std::string(name.data.begin() + 8, name.data.begin() + 32) == "SONY    CD-ROM CDU-8002 ");
  CHECK(bench.command({0, 0, 0, 0, 0, 0}).status == 2);
  CHECK(bench.sense_code() == 0xb0);

  const auto image = disc();
  bench.drive.set_disc(&image);
  CHECK(bench.command({0, 0, 0, 0, 0, 0}).status == 0);
}

TEST_CASE("Apple CD: blocks of 2048 bytes, and of 512 once asked", "[scsi][applecd]") {
  Bench bench;
  const auto image = disc();
  bench.drive.set_disc(&image);
  CHECK(bench.command({0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0}).data == Bytes{0, 0, 0x01, 0xc1, 0, 0, 8, 0});
  auto read = bench.command({0x08, 0, 0, 7, 2, 0});
  CHECK(read.status == 0);
  REQUIRE(read.data.size() == 4096);
  CHECK(read.data[0] == 7);
  CHECK(read.data[2048] == 8);
  CHECK(bench.waited > kClock * 3 / 10);

  // the next ones are nearer, and after a while in the drive's buffer
  CHECK(bench.command({0x08, 0, 0, 9, 1, 0}).data[0] == 9);
  CHECK(bench.waited <= kClock / 70);
  bench.now += kClock;
  CHECK(bench.command({0x08, 0, 0, 10, 16, 0}).data[0] == 10);
  CHECK(bench.waited <= kClock / 500);

  CHECK(bench.command({0x15, 0, 0, 0, 12, 0}, {0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 2, 0}).status == 0);
  read = bench.command({0x28, 0, 0, 0, 0, 29, 0, 0, 1, 0});
  REQUIRE(read.data.size() == 512);
  CHECK(read.data[0] == 0xa5);
  CHECK(read.data[1] == 7);
  // the audio track is not data
  CHECK(bench.command({0x28, 0, 0, 0, 0x04, 0xc0, 0, 0, 1, 0}).status == 2);
}

TEST_CASE("Apple CD: the contents, playing and where it is", "[scsi][applecd]") {
  Bench bench;
  const auto image = disc();
  bench.drive.set_disc(&image);
  CHECK(bench.command({0xc1, 0, 0, 0, 0, 0, 0, 0, 4, 0}).data == Bytes{1, 2, 0, 0});
  CHECK(bench.command({0xc1, 0, 0, 0, 0, 0, 0, 0, 4, 0x40}).data == Bytes{0, 8, 0, 0});
  CHECK(bench.command({0xc1, 0, 0, 0, 0, 1, 0, 0, 8, 0x80}).data == Bytes{0x14, 0, 2, 0, 0x10, 0, 6, 0});

  constexpr int kNone = 5;
  constexpr int kPaused = 1;
  constexpr int kPlaying = 0;
  constexpr int kEnded = 3;
  const Bytes status = {0xcc, 0, 0, 0, 0, 0, 0, 0, 6, 0};
  CHECK(bench.command(status).data.at(0) == kNone);
  // find the second track and wait, then play to its end
  CHECK(bench.command({0xc8, 0, 0, 0, 0, 2, 0, 0, 0, 0x80}).status == 0);
  CHECK(bench.command(status).data == Bytes{kPaused, 0, 0, 0, 6, 0});
  CHECK(bench.drive.next_sample() == std::array<std::int16_t, 2>{0, 0});
  CHECK(bench.command({0xc9, 0x10, 0, 0, 0, 2, 0, 0, 0, 0x80}).status == 0);
  CHECK(bench.drive.next_sample() == std::array<std::int16_t, 2>{0x1000, 0x2000});
  for (int i = 0; i < 75 * 588; ++i) {
    bench.drive.next_sample();
  }
  CHECK(bench.command(status).data == Bytes{kPlaying, 0, 0, 0, 7, 0});
  const auto q = bench.command({0xc2, 0, 0, 0, 0, 0, 0, 0, 9, 0}).data;
  CHECK(q == Bytes{0, 2, 1, 0, 1, 0, 0, 7, 0});
  // a quieter left side
  CHECK(bench.command({0xce, 0, 0, 0, 0, 0, 0, 0, 2, 0}, {0, 0xff}).status == 0);
  CHECK(bench.drive.next_sample() == std::array<std::int16_t, 2>{0, 0x2000});
  while (bench.drive.playing()) {
    bench.drive.next_sample();
  }
  CHECK(bench.command(status).data.at(0) == kEnded);

  // the times for a play command, in either place
  CHECK(bench.command({0xc9, 0, 0, 0, 6, 0x10, 0, 0, 0, 0x40}).status == 0);
  CHECK(bench.command(status).data == Bytes{kPlaying, 0, 0, 0, 6, 0x10});
  CHECK(bench.command({0xc9, 0, 0, 0, 0, 0, 6, 0x20, 0, 0x40}).status == 0);
  CHECK(bench.command(status).data == Bytes{kPlaying, 0, 0, 0, 6, 0x20});
}

TEST_CASE("Apple CD: the computer sends the disc out, unless it holds it", "[scsi][applecd]") {
  Bench bench;
  const auto image = disc();
  bench.drive.set_disc(&image);
  const Bytes eject = {0xc0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  CHECK(bench.command({0x1e, 0, 0, 0, 1, 0}).status == 0);
  CHECK(bench.command(eject).status == 2);
  CHECK_FALSE(bench.drive.take_ejected());
  CHECK(bench.command({0x1e, 0, 0, 0, 0, 0}).status == 0);
  CHECK(bench.command(eject).status == 0);
  CHECK(bench.drive.take_ejected());
  CHECK(bench.command({0, 0, 0, 0, 0, 0}).status == 2);
}

TEST_CASE("Apple CD: pause resumes and stop ends audio", "[scsi][applecd]") {
  Bench bench;
  const auto image = disc();
  bench.drive.set_disc(&image);
  CHECK(bench.command({0xc9, 0, 0, 0, 0, 2, 0, 0, 0, 0x80}).status == 0);
  const Bytes status = {0xcc, 0, 0, 0, 0, 0, 0, 0, 6, 0};

  CHECK(bench.command({0xca, 0x10, 0, 0, 0, 0, 0, 0, 0, 0}).status == 0);
  CHECK(bench.command(status).data.at(0) == 1);
  CHECK(bench.command({0xca, 0, 0, 0, 0, 0, 0, 0, 0, 0}).status == 0);
  CHECK(bench.command(status).data.at(0) == 0);
  CHECK(bench.command({0xcb, 0, 0, 0, 0, 1, 0, 0, 0, 0x80}).status == 0);
  CHECK(bench.command(status).data.at(0) == 5);
}

TEST_CASE("Apple CD: state round-trip continues playback at the same sample", "[scsi][applecd]") {
  Bench bench;
  const auto image = disc();
  bench.drive.set_disc(&image);
  CHECK(bench.command({0xc9, 0, 0, 0, 0, 2, 0, 0, 0, 0x80}).status == 0);
  bench.drive.next_sample();
  bench.drive.next_sample();

  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  bench.drive.sync_state(writer);

  Bench restored;
  restored.drive.set_disc(&image);
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  restored.drive.sync_state(reader);

  for (int i = 0; i < 588; ++i) {
    CHECK(restored.drive.next_sample() == bench.drive.next_sample());
  }
  CHECK(restored.drive.playing() == bench.drive.playing());
}

} // namespace
} // namespace vitrine::devices
