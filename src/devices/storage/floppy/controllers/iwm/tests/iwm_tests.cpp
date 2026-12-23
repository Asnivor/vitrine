// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/iwm/iwm.h"

#include <catch2/catch_test_macros.hpp>

#include <vector>

namespace vitrine::devices {
namespace {

// The addresses, by the line and its level.
constexpr int kMotorOff = 8;
constexpr int kMotorOn = 9;
constexpr int kDrive2 = 11;
constexpr int kQ6Low = 12;
constexpr int kQ6High = 13;
constexpr int kQ7Low = 14;
constexpr int kQ7High = 15;

constexpr std::uint8_t kMacMode = 0x1f; // 8 MHz, fast, no timer, asynchronous, latched
constexpr unsigned kCell = 16;

// A drive with a list of flux changes, that remembers what is asked of it.
class TapeDrive final : public IwmDrive {
public:
  std::vector<std::uint64_t> flux;
  std::vector<bool> written;
  std::vector<std::uint64_t> written_at;
  bool enabled = false;
  bool gate = false;
  bool sense_level = false;
  std::uint8_t lines = 0;

  void play(std::uint64_t start, const std::vector<std::uint8_t>& bytes) {
    for (std::size_t bit = 0; bit < bytes.size() * 8; ++bit) {
      if (((bytes[bit / 8] >> (7 - bit % 8)) & 1) != 0) {
        flux.push_back(start + bit * kCell);
      }
    }
  }
  std::uint64_t next_flux(std::uint64_t time, std::uint64_t) override {
    for (const std::uint64_t change : flux) {
      if (change >= time) {
        return change;
      }
    }
    return kNever;
  }
  void begin_write(std::uint64_t) override { gate = true; }
  void write_cell(std::uint64_t time, bool on) override {
    written.push_back(on);
    written_at.push_back(time);
  }
  void end_write(std::uint64_t) override { gate = false; }
  bool sense(std::uint64_t) override { return sense_level; }
  void set_phases(std::uint64_t, std::uint8_t phases) override { lines = phases; }
  void set_enabled(std::uint64_t, bool on) override { enabled = on; }
};

struct Bench {
  Iwm iwm;
  TapeDrive drive;
  std::uint64_t now = 1000;

  Bench() {
    iwm.connect(0, &drive, now);
    // the mode register: Q6 and Q7 high with the motor off
    iwm.read(kQ6High, now);
    iwm.write(kQ7High, kMacMode, now);
    iwm.read(kQ7Low, now);
    iwm.read(kQ6Low, now);
  }
};

} // namespace

TEST_CASE("IWM: the mode register is written with the motor off and read in the status", "[iwm]") {
  Bench bench;
  CHECK(bench.iwm.mode() == kMacMode);
  bench.drive.sense_level = true;
  CHECK(bench.iwm.read(kQ6High, bench.now) == (0x80 | kMacMode));
  bench.iwm.read(kMotorOn, bench.now);
  bench.drive.sense_level = false;
  CHECK(bench.iwm.read(kQ6High, bench.now) == (0x20 | kMacMode));
}

TEST_CASE("IWM: the phase and enable lines reach the drive selected", "[iwm]") {
  Bench bench;
  TapeDrive second;
  bench.iwm.connect(1, &second, bench.now);
  bench.iwm.read(1, bench.now);
  bench.iwm.read(5, bench.now);
  CHECK(bench.drive.lines == 5);
  CHECK_FALSE(bench.drive.enabled);
  bench.iwm.read(kMotorOn, bench.now);
  CHECK(bench.drive.enabled);
  bench.iwm.read(kDrive2, bench.now);
  CHECK_FALSE(bench.drive.enabled);
  CHECK(second.enabled);
  CHECK(second.lines == 5);
  bench.iwm.read(kMotorOff, bench.now);
  CHECK_FALSE(second.enabled);
}

TEST_CASE("IWM: a drive that isn't enabled still follows the phase lines", "[iwm]") {
  // They run to both connectors. The Macintosh Plus sets them, then selects and enables the second drive and asks its
  // first question at once: with old lines it gets the wrong answer, and ejects the disk.
  Bench bench;
  TapeDrive second;
  bench.iwm.connect(1, &second, bench.now);
  bench.iwm.read(1, bench.now);
  bench.iwm.read(3, bench.now);
  bench.iwm.read(5, bench.now);
  CHECK(second.lines == 7);
  bench.iwm.read(kDrive2, bench.now);
  bench.iwm.read(kMotorOn, bench.now);
  CHECK(second.enabled);
  CHECK(second.lines == 7);
}

TEST_CASE("IWM: with its timer the motor stays on a second after it is let go", "[iwm]") {
  Bench bench;
  bench.iwm.read(kQ6High, bench.now);
  bench.iwm.write(kQ7High, kMacMode & ~0x04, bench.now);
  bench.iwm.read(kQ7Low, bench.now);
  bench.iwm.read(kMotorOn, bench.now);
  bench.iwm.read(kMotorOff, bench.now);
  CHECK(bench.drive.enabled);
  bench.iwm.sync(bench.now + 8388607);
  CHECK(bench.drive.enabled);
  bench.iwm.sync(bench.now + 8388608);
  CHECK_FALSE(bench.drive.enabled);
}

TEST_CASE("IWM: bytes are framed by their top bit, and each is read once", "[iwm]") {
  Bench bench;
  const std::vector<std::uint8_t> bytes = {0xff, 0xd5, 0xaa, 0x96, 0xed, 0xff, 0xff};
  bench.iwm.read(kMotorOn, bench.now);
  bench.drive.play(bench.now + 200, bytes);
  std::vector<std::uint8_t> read;
  for (int poll = 0; poll < 70; ++poll) {
    bench.now += 18;
    if (const std::uint8_t value = bench.iwm.read(kQ6Low, bench.now); (value & 0x80) != 0) {
      read.push_back(value);
    }
  }
  REQUIRE(read.size() >= 5);
  read.resize(5);
  CHECK(read == std::vector<std::uint8_t>{0xff, 0xd5, 0xaa, 0x96, 0xed});
}

TEST_CASE("IWM: a cell a tenth too long or too short still reads", "[iwm]") {
  for (const int cell : {144, 160, 176}) { // tenths of a clock
    Bench bench;
    bench.iwm.read(kMotorOn, bench.now);
    const std::uint64_t start = bench.now + 200;
    const std::vector<std::uint8_t> bytes = {0xff, 0x96, 0xd5, 0xaa, 0xb5, 0xff};
    for (std::size_t bit = 0; bit < bytes.size() * 8; ++bit) {
      if (((bytes[bit / 8] >> (7 - bit % 8)) & 1) != 0) {
        bench.drive.flux.push_back(start + bit * static_cast<std::size_t>(cell) / 10);
      }
    }
    std::vector<std::uint8_t> read;
    for (int poll = 0; poll < 60; ++poll) {
      bench.now += 18;
      if (const std::uint8_t value = bench.iwm.read(kQ6Low, bench.now); (value & 0x80) != 0) {
        read.push_back(value);
      }
    }
    REQUIRE(read.size() >= 5);
    read.resize(5);
    CHECK(read == std::vector<std::uint8_t>{0xff, 0x96, 0xd5, 0xaa, 0xb5});
  }
}

TEST_CASE("IWM: bytes written come out a cell at a time, and running dry ends the write", "[iwm]") {
  Bench bench;
  const std::vector<std::uint8_t> bytes = {0xd5, 0xaa, 0xad};
  bench.iwm.read(kMotorOn, bench.now);
  bench.iwm.read(kQ6High, bench.now);
  bench.iwm.write(kQ7High, bytes[0], bench.now); // the first byte, and into write mode
  CHECK(bench.drive.gate);
  for (std::size_t i = 1; i < bytes.size(); ++i) {
    // the handshake: bit 7 when the buffer can take another
    bench.iwm.read(kQ6Low, bench.now);
    int polls = 0;
    while ((bench.iwm.read(kQ6Low, bench.now) & 0x80) == 0 && polls < 100) {
      bench.now += 10;
      ++polls;
    }
    CHECK(polls < 100);
    bench.iwm.write(kQ6High, bytes[i], bench.now);
  }
  bench.now += 1000;
  CHECK((bench.iwm.read(kQ6Low, bench.now) & 0x40) == 0); // it ran dry
  CHECK_FALSE(bench.drive.gate);
  REQUIRE(bench.drive.written.size() == bytes.size() * 8);
  for (std::size_t bit = 0; bit < bench.drive.written.size(); ++bit) {
    CHECK(bench.drive.written[bit] == (((bytes[bit / 8] >> (7 - bit % 8)) & 1) != 0));
    if (bit > 0) {
      CHECK(bench.drive.written_at[bit] - bench.drive.written_at[bit - 1] == kCell);
    }
  }
}

TEST_CASE("IWM: a state in the middle of a byte reads on the same", "[iwm]") {
  Bench bench;
  bench.iwm.read(kMotorOn, bench.now);
  bench.drive.play(bench.now + 100, {0xff, 0xd5, 0xaa, 0x96, 0xed, 0xb5, 0xff});
  bench.now += 500;
  bench.iwm.sync(bench.now);
  std::vector<std::byte> state;
  auto out = emu::StateArchive::writer(state);
  bench.iwm.sync_state(out);
  const auto run = [&](Iwm& iwm) {
    std::vector<std::uint8_t> read;
    for (int poll = 1; poll < 40; ++poll) {
      read.push_back(iwm.read(kQ6Low, bench.now + static_cast<std::uint64_t>(poll) * 18));
    }
    return read;
  };
  Iwm other;
  other.connect(0, &bench.drive, bench.now);
  auto in = emu::StateArchive::reader(state);
  other.sync_state(in);
  in.finish();
  CHECK(run(other) == run(bench.iwm));
}

} // namespace vitrine::devices
