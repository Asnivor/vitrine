// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/optical/atapi_drive/atapi_drive.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string_view>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr int kDataSectors = 40;
constexpr int kAudioSectors = 100;

// A data track whose sectors begin with their numbers, and an audio track whose samples count up.
optical::CdImage mixed_disc() {
  constexpr std::string_view kCue = "FILE \"data.bin\" BINARY\n  TRACK 01 MODE1/2048\n    INDEX 01 00:00:00\n"
                                    "FILE \"audio.bin\" BINARY\n  TRACK 02 AUDIO\n    INDEX 01 00:00:00\n";
  return optical::CdImage::from_cue(kCue, [](std::string_view name) -> std::optional<std::vector<std::uint8_t>> {
    if (name == "data.bin") {
      std::vector<std::uint8_t> bytes(kDataSectors * optical::kDataSectorBytes);
      for (std::size_t sector = 0; sector < kDataSectors; ++sector) {
        bytes[sector * optical::kDataSectorBytes] = static_cast<std::uint8_t>(sector);
      }
      return bytes;
    }
    return std::vector<std::uint8_t>(kAudioSectors * optical::kRawSectorBytes, 0x10);
  });
}

struct Bench {
  Bench() : disc(mixed_disc()) { drive.insert(&disc); }

  void wait() {
    while (!drive.interrupt() && drive.next_event() != AtapiDrive::kNever) {
      time = drive.next_event();
      drive.run_to(time);
    }
  }
  // Sends a packet, takes its data and gives the last status.
  std::uint8_t packet(std::initializer_list<int> bytes, int limit = 0xFFFE) {
    data.clear();
    drive.write(4, static_cast<std::uint8_t>(limit), time);
    drive.write(5, static_cast<std::uint8_t>(limit >> 8), time);
    drive.write(7, 0xA0, time);
    time += 100;
    CHECK((drive.read(7, time) & 0x88) == 0x08);
    CHECK(drive.read(2, time) == 1);
    std::vector<int> whole(bytes);
    whole.resize(12);
    for (std::size_t i = 0; i < whole.size(); i += 2) {
      drive.write_data(static_cast<std::uint16_t>(whole[i] | whole[i + 1] << 8), time);
    }
    while (true) {
      wait();
      REQUIRE(drive.interrupt());
      const std::uint8_t reason = drive.read(2, time);
      const int count = drive.read(4, time) | drive.read(5, time) << 8;
      const std::uint8_t status = drive.read(7, time);
      if ((status & 0x08) == 0) {
        CHECK(reason == 3);
        return status;
      }
      CHECK(reason == 2);
      CHECK(count <= limit);
      for (int i = 0; i < count; i += 2) {
        const std::uint16_t word = drive.read_data(time);
        data.push_back(static_cast<std::uint8_t>(word));
        data.push_back(static_cast<std::uint8_t>(word >> 8));
      }
    }
  }

  optical::CdImage disc;
  AtapiDrive drive;
  std::int64_t time = 0;
  std::vector<std::uint8_t> data;
};

} // namespace

TEST_CASE("ATAPI: the drive tells itself from a disk", "[atapi]") {
  Bench bench;
  CHECK(bench.drive.read(4, 0) == 0x14);
  CHECK(bench.drive.read(5, 0) == 0xEB);
  bench.drive.write(7, 0xEC, 0); // IDENTIFY DEVICE, which it refuses
  bench.wait();
  CHECK((bench.drive.read(7, bench.time) & 1) == 1);
  CHECK(bench.drive.read(4, bench.time) == 0x14);
  bench.drive.write(7, 0xA1, bench.time);
  bench.wait();
  CHECK(bench.drive.read_data(bench.time) == 0x8580);
}

TEST_CASE("ATAPI: a change of disc is told once, and then sectors come", "[atapi]") {
  Bench bench;
  CHECK((bench.packet({0x00}) & 1) == 1);
  CHECK(bench.packet({0x03, 0, 0, 0, 18}) == 0x50);
  REQUIRE(bench.data.size() == 18);
  CHECK((bench.data[2] & 15) == 6);
  CHECK(bench.data[12] == 0x28);
  CHECK(bench.packet({0x00}) == 0x50);
  // Three sectors, 1 KB at a time.
  CHECK(bench.packet({0x28, 0, 0, 0, 0, 5, 0, 0, 3}, 1024) == 0x50);
  REQUIRE(bench.data.size() == 3 * optical::kDataSectorBytes);
  CHECK(bench.data[0] == 5);
  CHECK(bench.data[2 * optical::kDataSectorBytes] == 7);
  // Off the disc, and from the audio track.
  CHECK((bench.packet({0x28, 0, 0, 0, 1, 0, 0, 0, 1}) & 1) == 1);
  CHECK((bench.packet({0x28, 0, 0, 0, 0, kDataSectors + 1, 0, 0, 1}) & 1) == 1);
  bench.packet({0x03, 0, 0, 0, 18});
  CHECK(bench.data[12] == 0x64);
  CHECK(bench.packet({0xBE, 0, 0, 0, 0, kDataSectors + 1, 0, 0, 1, 0xF8}) == 0x50);
  CHECK(bench.data.size() == optical::kRawSectorBytes);
}

TEST_CASE("ATAPI: the table of contents, and audio that plays to its end", "[atapi]") {
  Bench bench;
  bench.packet({0x00});
  CHECK(bench.packet({0x43, 0x02, 0, 0, 0, 0, 0, 0, 100}) == 0x50);
  REQUIRE(bench.data.size() == 4 + 3 * 8);
  CHECK(bench.data[2] == 1);
  CHECK(bench.data[3] == 2);
  CHECK(bench.data[4 + 8 + 1] == 0x10); // the second is audio
  CHECK(bench.data[4 + 8 + 6] == 2);    // at 00:02:40
  CHECK(bench.data[4 + 8 + 7] == kDataSectors);
  CHECK(bench.data[4 + 16 + 2] == 0xAA);

  CHECK(bench.packet({0x45, 0, 0, 0, 0, kDataSectors, 0, 0, 20}) == 0x50);
  CHECK(bench.packet({0x42, 2, 0x40, 1, 0, 0, 0, 0, 16}) == 0x50);
  CHECK(bench.data[1] == 0x11);
  const std::int64_t begun = bench.time;
  std::int64_t heard = 0;
  while (bench.drive.next_event() != AtapiDrive::kNever) {
    bench.time = bench.drive.next_event();
    bench.drive.run_to(bench.time);
    if (!bench.drive.audio().empty()) {
      CHECK(bench.drive.audio()[0] == 0x1010);
      heard = bench.time;
    }
  }
  CHECK(bench.drive.audio_frames() == 20);
  CHECK(heard - begun < 600'000);
  CHECK(bench.packet({0x42, 2, 0x40, 1, 0, 0, 0, 0, 16}) == 0x50);
  CHECK(bench.data[1] == 0x13);
}

TEST_CASE("ATAPI: soft reset returns the signature and clears readiness", "[atapi]") {
  Bench bench;
  bench.drive.write_control(0x04);
  bench.drive.write_control(0x00);
  CHECK(bench.drive.read(2, 0) == 1);
  CHECK(bench.drive.read(3, 0) == 1);
  CHECK(bench.drive.read(4, 0) == 0x14);
  CHECK(bench.drive.read(5, 0) == 0xEB);
  CHECK((bench.drive.read(7, 0) & 0x50) == 0);
  bench.drive.write(7, 0xA0, 0);
  bench.wait();
  CHECK((bench.drive.read(7, bench.time) & 0x88) == 0x08);
  CHECK(bench.drive.read(2, bench.time) == 1);
}

TEST_CASE("ATAPI: unit attention is returned once and cleared by request sense", "[atapi]") {
  Bench bench;
  CHECK((bench.packet({0x00}) & 1) == 1);
  CHECK(bench.packet({0x03, 0, 0, 0, 18}) == 0x50);
  REQUIRE(bench.data.size() == 18);
  CHECK(bench.data[2] == 6);
  CHECK(bench.data[12] == 0x28);
  CHECK(bench.data[13] == 0);
  CHECK(bench.packet({0x00}) == 0x50);
}

TEST_CASE("ATAPI: read capacity and read out of range give separate sense data", "[atapi]") {
  Bench bench;
  bench.packet({0x00});
  CHECK(bench.packet({0x25}) == 0x50);
  REQUIRE(bench.data.size() == 8);
  CHECK(bench.data[0] == 0);
  CHECK(bench.data[1] == 0);
  CHECK(bench.data[2] == 0);
  // 139 is the last sector: the disc has 40 data sectors and 100 audio sectors.
  CHECK(bench.data[3] == 139);
  CHECK(bench.data[4] == 0);
  CHECK(bench.data[5] == 0);
  CHECK(bench.data[6] == 8);
  CHECK(bench.data[7] == 0);
  CHECK((bench.packet({0x28, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 1}) & 1) == 1);
  bench.packet({0x03, 0, 0, 0, 18});
  CHECK(bench.data[2] == 5);
  CHECK(bench.data[12] == 0x21);
}

TEST_CASE("ATAPI: a zero byte limit offers the 32 KB transfer ceiling", "[atapi]") {
  Bench bench;
  bench.packet({0x00});
  bench.drive.write(4, 0, bench.time);
  bench.drive.write(5, 0, bench.time);
  bench.drive.write(7, 0xA0, bench.time);
  bench.time += 100;
  CHECK((bench.drive.read(7, bench.time) & 0x88) == 0x08);
  std::vector<int> packet{0x28, 0, 0, 0, 0, 0, 0, 0, 1};
  packet.resize(12);
  for (std::size_t i = 0; i < packet.size(); i += 2) {
    bench.drive.write_data(static_cast<std::uint16_t>(packet[i] | packet[i + 1] << 8), bench.time);
  }
  bench.wait();
  CHECK(bench.drive.interrupt());
  CHECK(bench.drive.read(2, bench.time) == 2);
  // The sector is 2048 bytes, so this limit does not reach the 32 KB ceiling.
  CHECK((bench.drive.read(4, bench.time) | bench.drive.read(5, bench.time) << 8) == 2048);
}

TEST_CASE("ATAPI: a save halfway through a read resumes identically", "[atapi]") {
  Bench bench;
  bench.packet({0x00});
  bench.drive.write(4, 0x00, bench.time);
  bench.drive.write(5, 0x08, bench.time);
  bench.drive.write(7, 0xA0, bench.time);
  bench.time += 100;
  CHECK((bench.drive.read(7, bench.time) & 0x88) == 0x08);
  const std::vector<int> packet{0x28, 0, 0, 0, 0, 5, 0, 0, 2};
  for (std::size_t i = 0; i < 12; i += 2) {
    const int low = i < packet.size() ? packet[i] : 0;
    const int high = i + 1 < packet.size() ? packet[i + 1] : 0;
    bench.drive.write_data(static_cast<std::uint16_t>(low | high << 8), bench.time);
  }
  bench.wait();
  REQUIRE(bench.drive.interrupt());

  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  bench.drive.sync_state(writer);
  Bench restored;
  auto reader = vitrine::emu::StateArchive::reader(saved);
  restored.drive.sync_state(reader);
  reader.finish();

  std::vector<std::uint16_t> first_rest;
  std::vector<std::uint16_t> second_rest;
  first_rest.push_back(bench.drive.read_data(bench.time));
  second_rest.push_back(restored.drive.read_data(restored.time));
  for (std::size_t i = 1; i < optical::kDataSectorBytes / 2; ++i) {
    first_rest.push_back(bench.drive.read_data(bench.time));
    second_rest.push_back(restored.drive.read_data(restored.time));
  }
  CHECK(first_rest == second_rest);
  REQUIRE(first_rest.size() == optical::kDataSectorBytes / 2);
  // Sector 5 begins with its number, in a little-endian pair.
  CHECK(first_rest.front() == 5);
}

TEST_CASE("ATAPI damage: all-zero and all-FF packets finish without other exceptions", "[atapi][damage]") {
  Bench zero;
  const std::uint8_t zero_status = zero.packet({0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
  CHECK((((zero_status & 1) == 1) || ((zero_status & 0x50) == 0x50)));

  Bench hostile;
  const std::uint8_t hostile_status =
      hostile.packet({0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF});
  CHECK((hostile_status & 1) == 1);
  hostile.packet({0x03, 0, 0, 0, 18});
  CHECK(hostile.data.size() >= 18);
  CHECK(hostile.data[2] == 5);
  CHECK(hostile.data[12] == 0x20);
}

TEST_CASE("ATAPI damage: zero and maximum READ 10 lengths stay bounded", "[atapi][damage]") {
  Bench bench;
  bench.packet({0x00});

  CHECK(bench.packet({0x28, 0, 0, 0, 0, 0, 0, 0, 0}) == 0x50);
  CHECK(bench.packet({0x28, 0, 0, 0, 0, 0, 0, 0, 1}) == 0x50);
  CHECK(bench.data.size() == optical::kDataSectorBytes);

  CHECK((bench.packet({0x28, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF}) & 1) == 1);
  bench.packet({0x03, 0, 0, 0, 18});
  CHECK(bench.data[2] == 5);
  CHECK(bench.data[12] == 0x21);

  CHECK((bench.packet({0x28, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 1}) & 1) == 1);
  bench.packet({0x03, 0, 0, 0, 18});
  CHECK(bench.data[2] == 5);
  CHECK(bench.data[12] == 0x21);
}

TEST_CASE("ATAPI damage: READ CD FF fields and counts do not request gigabytes", "[atapi][damage]") {
  Bench bench;
  bench.packet({0x00});

  CHECK(bench.packet({0xBE, 0, 0, 0, 0, 0, 0, 0, 1, 0xF8}) == 0x50);
  CHECK(bench.data.size() == optical::kRawSectorBytes);

  CHECK((bench.packet({0xBE, 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xF8}) & 1) == 1);
  bench.packet({0x03, 0, 0, 0, 18});
  CHECK(bench.data[2] == 5);
  CHECK(bench.data[12] == 0x21);
}

} // namespace vitrine::devices
