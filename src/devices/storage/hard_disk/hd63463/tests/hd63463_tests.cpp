// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/hard_disk/hd63463/hd63463.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace {
using vitrine::devices::Hd63463;

constexpr std::int64_t kHz = 8'000'000;
constexpr int kBytes = 256;

struct Drive final : Hd63463::Disk {
  [[nodiscard]] int cylinders() const override { return 100; }
  [[nodiscard]] int heads() const override { return 4; }
  [[nodiscard]] int sectors() const override { return 32; }
  [[nodiscard]] int sector_bytes() const override { return kBytes; }
  void read(int cylinder, int head, int sector, std::span<std::uint8_t> out) override {
    std::ranges::copy_n(place(cylinder, head, sector), kBytes, out.begin());
  }
  void write(int cylinder, int head, int sector, std::span<const std::uint8_t> in) override {
    std::ranges::copy(in, place(cylinder, head, sector));
  }
  std::vector<std::uint8_t>::iterator place(int cylinder, int head, int sector) {
    return data.begin() + ((cylinder * heads() + head) * sectors() + sector) * kBytes;
  }
  std::vector<std::uint8_t> data = std::vector<std::uint8_t>(100 * 4 * 32 * kBytes);
};

// A chip with a drive as unit 1, set up as RISC OS does it.
struct Rig {
  Rig() {
    chip.connect(1, &drive);
    for (std::size_t i = 0; i < drive.data.size(); ++i) {
      drive.data[i] = static_cast<std::uint8_t>(i / kBytes + i);
    }
    give(0xE8, {0x1FC3, 0x1602, 0xFC63, 0x031F, 0xA90A, 0x0D0C, 0, 0});
    finish();
  }
  void give(std::uint8_t code, std::initializer_list<int> parameters) {
    chip.command(0x08, now);
    for (const int word : parameters) {
      chip.write_data(static_cast<std::uint16_t>(word));
    }
    chip.command(code, now);
  }
  // Moves the data that the chip asks for until the command has ended.
  void finish() {
    for (int i = 0; i < 80'000 && (chip.status() & (Hd63463::kParametersRejected)) == 0; ++i) {
      now += 100;
      chip.run_to(now);
      for (int word = 0; chip.data_request() && word < kBytes / 2; ++word) {
        if (sending) {
          chip.write_dma(static_cast<std::uint16_t>(0x5500 + sent++), now);
        } else {
          const auto value = chip.read_dma(now);
          received.push_back(static_cast<std::uint8_t>(value >> 8));
          received.push_back(static_cast<std::uint8_t>(value));
        }
      }
    }
    REQUIRE((chip.status() & Hd63463::kParametersRejected) != 0);
  }
  int error() { return chip.read_data() & 0xFF; }

  Drive drive;
  Hd63463 chip{kHz};
  std::int64_t now = 0;
  bool sending = false;
  int sent = 0;
  std::vector<std::uint8_t> received;
};
} // namespace

TEST_CASE("HD63463: a read of several sectors goes on to the next head", "[hd63463]") {
  Rig rig;
  rig.give(0xC0, {0x0100, 5}); // Seek, then Read Data from head 1, sector 30, of four sectors
  rig.finish();
  CHECK((rig.chip.status() & Hd63463::kSeekEnd) == 0); // the arm goes by itself, and Polling waits for it
  CHECK(rig.chip.interrupt());
  rig.give(0x10, {});
  rig.finish();
  CHECK((rig.chip.status() & Hd63463::kSeekEnd) != 0);
  rig.give(0x40, {0x0101, 5, 0x011E, 4});
  rig.finish();
  CHECK(rig.chip.status() == (Hd63463::kParametersRejected | Hd63463::kCommandEnd));
  CHECK(rig.error() == Hd63463::kNone);
  REQUIRE(rig.received.size() == 4 * kBytes);
  CHECK(std::ranges::equal(rig.received, std::span(rig.drive.data).subspan(((5 * 4 + 1) * 32 + 30) * kBytes, 4 * kBytes)));
  // the results: unit and head, cylinder, head and sector after the last, and no sectors left
  CHECK(rig.chip.read_data() == 0x0102);
  CHECK(rig.chip.read_data() == 5);
  CHECK(rig.chip.read_data() == 0x0202);
  CHECK(rig.chip.read_data() == 0);
}

TEST_CASE("HD63463: what is written is there, and compares as equal", "[hd63463]") {
  Rig rig;
  rig.give(0xC8, {0x0100});
  rig.finish();
  rig.sending = true;
  rig.give(0x87, {0x0102, 0, 0x0203, 2});
  rig.finish();
  CHECK(rig.error() == Hd63463::kNone);
  CHECK(rig.sent == kBytes);
  const auto written = rig.drive.place(0, 2, 3);
  CHECK(written[0] == 0x55);
  CHECK(written[3] == 0x01);
  CHECK(written[kBytes + 1] == 0x80);

  rig.sent = 0;
  rig.give(0x88, {0x0102, 0, 0x0203, 2});
  rig.finish();
  CHECK(rig.error() == Hd63463::kNone);
  rig.sent = 1;
  rig.give(0x88, {0x0102, 0, 0x0203, 2});
  rig.finish();
  CHECK(rig.error() == Hd63463::kNotHit);
}

TEST_CASE("HD63463: a command that can't be done says why", "[hd63463]") {
  Rig rig;
  rig.give(0x40, {0x0200, 0, 0, 1}); // no drive
  rig.finish();
  CHECK(rig.error() == Hd63463::kNotReady);
  CHECK((rig.chip.status() & (Hd63463::kDriveError | Hd63463::kAbnormalEnd)) != 0);
  rig.give(0xC0, {0x0100, 100}); // past the last cylinder
  rig.finish();
  CHECK(rig.error() == Hd63463::kInvalidCylinder);
  rig.give(0x40, {0x0100, 7, 0, 1}); // the arm is on another cylinder
  rig.finish();
  CHECK(rig.error() == Hd63463::kTimeOver);
  rig.give(0x40, {0x0103, 0, 0x031F, 2}); // past the last head
  rig.finish();
  CHECK(rig.error() == Hd63463::kInvalidHead);
  CHECK(rig.received.size() == kBytes);
  Rig fresh;
  fresh.chip.reset();
  fresh.give(0xC8, {0x0100});
  fresh.finish();
  CHECK(fresh.error() == Hd63463::kNotInitialised);
}

TEST_CASE("HD63463: a track is formatted from the IDs given, and they can be read back", "[hd63463]") {
  Rig rig;
  rig.give(0xC0, {0x0100, 9});
  rig.finish();
  std::vector<std::uint16_t> ids;
  for (int sector = 0; sector < 32; ++sector) {
    ids.push_back(9);
    ids.push_back(static_cast<std::uint16_t>(3 << 8 | sector));
  }
  rig.give(0xA3, {0x0103, 32});
  for (int i = 0; i < 100 && !rig.chip.data_request(); ++i) {
    rig.chip.run_to(rig.now += 100);
  }
  for (int word = 0; word < kBytes / 2; ++word) {
    rig.chip.write_dma(word < static_cast<int>(ids.size()) ? ids[static_cast<std::size_t>(word)] : 0, rig.now);
  }
  CHECK_FALSE(rig.chip.data_request());
  rig.finish();
  CHECK(rig.error() == Hd63463::kNone);
  CHECK(rig.drive.place(9, 3, 31)[0] == 0x4E);
  rig.give(0x60, {0x0103, 0, 32});
  rig.finish();
  CHECK(rig.error() == Hd63463::kNone);
  REQUIRE(rig.received.size() >= 128);
  CHECK(rig.received[1] == 9);
  CHECK(rig.received[127] == 31);
}

TEST_CASE("HD63463: the buffers can be used as memory", "[hd63463]") {
  Rig rig;
  rig.give(0x38, {0x8010}); // Open Buffer Write, the second one
  rig.chip.run_to(rig.now += 1000);
  CHECK((rig.chip.status() & Hd63463::kBusy) == 0);
  rig.chip.write_data(0x1234);
  rig.chip.write_data(0x5678);
  rig.give(0x30, {0x8012});
  rig.chip.run_to(rig.now += 1000);
  CHECK(rig.chip.read_data() == 0x5678);
}

TEST_CASE("HD63463: reset and recall leave no status or interrupt", "[hd63463]") {
  Rig rig;
  rig.chip.reset();

  CHECK(rig.chip.status() == 0);
  CHECK_FALSE(rig.chip.interrupt());
  CHECK_FALSE(rig.chip.data_request());

  rig.give(0xE8, {0x1FC3, 0x1602, 0xFC63, 0x031F, 0xA90A, 0x0D0C, 0, 0});
  rig.finish();
  rig.chip.command(0x08, rig.now); // Recall
  CHECK(rig.chip.status() == 0);
  CHECK_FALSE(rig.chip.interrupt());
}

TEST_CASE("HD63463: abort ends with aborted and clears the data request", "[hd63463]") {
  Rig rig;
  rig.sending = true;
  rig.give(0x87, {0x0102, 0, 0x0203, 2});
  for (int step = 0; step < 80'000 && !rig.chip.data_request(); ++step) {
    rig.now += 100;
    rig.chip.run_to(rig.now);
  }
  REQUIRE(rig.chip.data_request());

  rig.chip.command(0xF0, rig.now);
  rig.finish();
  CHECK(rig.error() == Hd63463::kAborted);
  CHECK(rig.chip.status() == (Hd63463::kParametersRejected | Hd63463::kCommandEnd | Hd63463::kAbnormalEnd));
  CHECK_FALSE(rig.chip.data_request());
}

TEST_CASE("HD63463: a parameter write while busy is ignored", "[hd63463]") {
  Rig rig;
  rig.give(0x40, {0x0102, 0, 0x0203, 1});
  rig.chip.write_data(0x1234);
  rig.finish();

  CHECK(rig.error() == Hd63463::kNone);
  CHECK(rig.received.size() == kBytes);
}

TEST_CASE("HD63463: a read with a zero count ends without data", "[hd63463]") {
  Rig rig;
  rig.give(0x40, {0x0102, 0, 0x0203, 0});
  rig.finish();

  CHECK(rig.error() == Hd63463::kNone);
  CHECK(rig.received.empty());
  CHECK(rig.chip.status() == (Hd63463::kParametersRejected | Hd63463::kCommandEnd));
}

TEST_CASE("HD63463: polling disable clears polling and busy", "[hd63463]") {
  Rig rig;
  rig.give(0x10, {});
  REQUIRE((rig.chip.status() & (Hd63463::kBusy | Hd63463::kPolling)) != 0);

  rig.chip.command(0x18, rig.now);
  CHECK(rig.chip.status() == 0);
  CHECK_FALSE(rig.chip.interrupt());
  CHECK_FALSE(rig.chip.data_request());
}

TEST_CASE("HD63463: a read continues alike after a state reload", "[hd63463]") {
  Rig rig;
  rig.give(0xC8, {0x0100});
  rig.finish();
  rig.give(0x40, {0x0102, 0, 0x0203, 2});

  for (int step = 0; step < 80'000 && !rig.chip.data_request(); ++step) {
    rig.now += 100;
    rig.chip.run_to(rig.now);
  }
  REQUIRE(rig.chip.data_request());

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  rig.chip.sync_state(writer);
  Hd63463 loaded{kHz};
  loaded.connect(1, &rig.drive);
  auto reader = vitrine::emu::StateArchive::reader(state);
  loaded.sync_state(reader);

  std::vector<std::uint8_t> first;
  std::vector<std::uint8_t> second;
  for (int step = 0; step < 80'000; ++step) {
    rig.now += 100;
    rig.chip.run_to(rig.now);
    loaded.run_to(rig.now);
    while (rig.chip.data_request()) {
      const std::uint16_t a = rig.chip.read_dma(rig.now);
      first.push_back(static_cast<std::uint8_t>(a >> 8));
      first.push_back(static_cast<std::uint8_t>(a));
    }
    while (loaded.data_request()) {
      const std::uint16_t b = loaded.read_dma(rig.now);
      second.push_back(static_cast<std::uint8_t>(b >> 8));
      second.push_back(static_cast<std::uint8_t>(b));
    }
  }

  CHECK(first == second);
  CHECK(first.size() == 2 * kBytes);
  CHECK((rig.chip.status() & Hd63463::kParametersRejected) != 0);
  CHECK((loaded.status() & Hd63463::kParametersRejected) != 0);
  CHECK(rig.chip.status() == loaded.status());
}

TEST_CASE("HD63463: all-zero and all-FF parameters are rejected safely", "[hd63463][damage]") {
  for (const std::uint16_t value : {0x0000u, 0xffffu}) {
    Rig rig;
    rig.give(0xe8, {value, value, value, value, value, value, static_cast<int>(value), static_cast<int>(value)});
    rig.finish();
    CHECK(rig.chip.status() != 0);

    rig.give(0x40, {0x0000, 0xffff, 0xffff, 0xffff});
    rig.finish();
    CHECK(rig.error() == Hd63463::kNotReady);
  }
}

TEST_CASE("HD63463: zero and largest seek addresses are bounded", "[hd63463][damage]") {
  Rig rig;
  rig.give(0xc0, {0x0100, 0});
  rig.finish();
  CHECK(rig.error() == Hd63463::kNone);

  rig.give(0xc0, {0x0100, 0xffff});
  rig.finish();
  CHECK(rig.error() == Hd63463::kInvalidCylinder);
  CHECK_FALSE(rig.chip.data_request());
}
