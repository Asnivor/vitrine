// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/drives/twiggy/twiggy.h"

#include "devices/storage/floppy/controllers/lisa_fdc/lisa_fdc.h"
#include "devices/storage/floppy/formats/twiggy/twiggy_image.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::uint32_t kClock = LisaDiskController::kDriveClock;
constexpr std::uint64_t kStepTime = kClock / 400;

std::vector<std::uint8_t> read_all(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

// Steps as the controller's program does: two phases at a time, then one to rest on.
class Stepper {
public:
  explicit Stepper(TwiggyDrive& drive) : drive_(drive) { drive_.set_enabled(time, true); }
  void go(int steps) {
    constexpr std::array<std::uint8_t, 4> kPairs = {0x03, 0x06, 0x0c, 0x09};
    for (int i = 0; i < std::abs(steps); ++i) {
      const int from = steps > 0 ? step_ : step_ - 1;
      hold(kPairs[static_cast<std::size_t>(from & 3)]);
      step_ += steps > 0 ? 1 : -1;
    }
    hold(static_cast<std::uint8_t>(1 << (step_ & 3)));
    drive_.set_phases(time, 0);
  }
  std::uint64_t time = 0;

private:
  void hold(std::uint8_t phases) {
    drive_.set_phases(time, phases);
    time += kStepTime;
  }
  TwiggyDrive& drive_;
  int step_ = 16;  // where the carriage starts
};

} // namespace

TEST_CASE("Twiggy drive: the carriage, the home switch and the clamp", "[twiggy]") {
  TwiggyDrive drive(kClock);
  auto disk = std::make_shared<TwiggyDisk>();
  drive.insert(disk, 0);
  Stepper stepper(drive);
  const auto home = [&] {
    drive.set_side(0);
    drive.set_phases(stepper.time, 1);
    const bool closed = drive.sense(stepper.time);
    drive.set_phases(stepper.time, 0);
    return closed;
  };
  CHECK(drive.place() == 1);
  CHECK_FALSE(home());
  stepper.go(-8);
  CHECK(home());
  CHECK(drive.place() == 0);
  stepper.go(8 * 46);
  CHECK(drive.place() == 46);
  CHECK(drive.disk() == disk);
  CHECK_FALSE(drive.take_ejected());
  // a pulse too short for the motor
  drive.set_phases(stepper.time, 2);
  drive.set_phases(stepper.time + 50, 0);
  CHECK(drive.place() == 46);
  stepper.go(100);
  CHECK(drive.disk() == nullptr);
  CHECK(drive.take_ejected());
}

TEST_CASE("Twiggy drive: the speed goes in a bit at a time, the lowest first", "[twiggy]") {
  TwiggyDrive drive(kClock);
  const auto send = [&](unsigned code) {
    for (int bit = 0; bit < 8; ++bit) {
      drive.set_motor(false, false, 0);
      drive.set_motor(true, ((code >> bit) & 1) != 0, 0);
    }
  };
  // the controller's own code for each zone, and the speed at which its sectors fit
  constexpr std::array<unsigned, 8> kCodes = {0xdc, 0xcc, 0xb8, 0xa4, 0x8e, 0x75, 0x59, 0x38};
  constexpr std::array<int, 8> kTracks = {0, 4, 11, 17, 23, 29, 35, 42};
  for (std::size_t zone = 0; zone < kCodes.size(); ++zone) {
    CAPTURE(zone);
    send(kCodes[zone]);
    const auto wanted = static_cast<int>(TwiggyDisk::nominal_speed(kTracks[zone]));
    CHECK(std::abs(static_cast<int>(drive.speed()) - wanted) < wanted / 100);
  }
  CHECK(drive.motor_on());
}

TEST_CASE("Twiggy drive: the Lisa 1's controller clamps a disk, reads and writes it, and lets it go (local)", "[twiggy]") {
  const auto folder = std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/data/local/firmware/lisa";
  const auto rom = read_all(folder / "341-0138-f");
  const auto sequencer = read_all(folder / "341-0172-a");
  if (rom.size() != LisaDiskController::kRomBytes || sequencer.size() != LisaDiskController::kSequencerBytes) {
    SKIP("No local ROM of the Lisa 1's disk controller");
  }
  constexpr std::uint32_t kMachineClock = 5'093'760;
  constexpr std::size_t kSectorTag = 0x1f4;
  constexpr std::size_t kSectorData = 0x200;
  LisaDiskController board(LisaDiskController::Board::kTwiggy, rom, sequencer, kMachineClock);
  std::array<TwiggyDrive, 2> drives = {TwiggyDrive(kClock), TwiggyDrive(kClock)};
  board.connect(0, &drives[0]);
  board.connect(1, &drives[1]);
  std::uint64_t now = 0;
  const auto run = [&](int milliseconds) {
    now += static_cast<std::uint64_t>(milliseconds) * kMachineClock / 1000;
    board.run_to(now);
  };
  run(2000);
  REQUIRE(board.ready());

  // each sector's bytes all say which it is
  constexpr std::size_t kSectors = 1702;
  std::vector<std::uint8_t> image(84 + kSectors * 524);
  image[0x41] = 0x0d;
  image[0x42] = 0x4c;
  image[0x46] = 0x4f;
  image[0x47] = 0xc8;
  image[0x52] = 1;
  for (std::size_t sector = 0; sector < kSectors; ++sector) {
    std::fill_n(image.begin() + 84 + static_cast<std::ptrdiff_t>(sector * 512), 512, static_cast<std::uint8_t>(sector));
    std::fill_n(image.begin() + 84 + static_cast<std::ptrdiff_t>(kSectors * 512 + sector * 12), 12,
                static_cast<std::uint8_t>(sector >> 8));
  }
  auto disk = std::make_shared<TwiggyImage>(load_twiggy_image(image));
  drives[1].insert(std::shared_ptr<TwiggyDisk>(disk, &disk->disk), board.drive_time());
  run(6000);

  // the order, in the shared memory: the command, drive, side, sector and track, and then that there is one
  constexpr std::uint8_t kRead = 0;
  constexpr std::uint8_t kWrite = 1;
  constexpr std::uint8_t kUnclamp = 2;
  constexpr std::uint8_t kLowerDrive = 0x80;
  const auto start = [&](std::uint8_t kind) {
    board.write(0, kind);
    for (int i = 0; i < 100 && board.read(0) != 0; ++i) {
      run(100);
    }
  };
  // it takes orders only for a drive whose interrupts are enabled, and none while one waits to be seen
  constexpr std::uint8_t kExecute = 0x81;
  constexpr std::uint8_t kSeen = 0x85;
  constexpr std::uint8_t kEnable = 0x86;
  board.write(1, kLowerDrive);
  start(kEnable);
  const auto order = [&](std::uint8_t command, int side, int sector, int track) {
    board.write(1, command);
    board.write(2, kLowerDrive);
    board.write(3, static_cast<std::uint8_t>(side));
    board.write(4, static_cast<std::uint8_t>(sector));
    board.write(5, static_cast<std::uint8_t>(track));
    board.write(6, 0);
    start(kExecute);
    const int error = board.read(8);
    board.write(1, 0xff);
    start(kSeen);
    return error;
  };
  struct Sector {
    int side;
    int track;
    int sector;
    int number;
  };
  for (const Sector& sector : {Sector{0, 0, 0, 0}, Sector{0, 1, 3, 25}, Sector{0, 45, 14, 850}, Sector{1, 0, 21, 872},
                               Sector{1, 45, 0, 1687}}) {
    CAPTURE(sector.side, sector.track, sector.sector);
    CHECK(order(kRead, sector.side, sector.sector, sector.track) == 0);
    CHECK(board.read(kSectorTag) == sector.number >> 8);
    CHECK(board.read(kSectorData) == (sector.number & 0xff));
    CHECK(board.read(kSectorData + 511) == (sector.number & 0xff));
  }
  // a sector written on each side, then found again between its neighbours
  constexpr std::uint8_t kPattern = 0x5a;
  for (const Sector& sector : {Sector{0, 1, 3, 25}, Sector{1, 45, 1, 1688}}) {
    CAPTURE(sector.side, sector.track, sector.sector);
    for (std::size_t i = 0; i < 512; ++i) {
      board.write(kSectorData + i, static_cast<std::uint8_t>(kPattern + i));
    }
    CHECK(order(kWrite, sector.side, sector.sector, sector.track) == 0);
    for (std::size_t i = 0; i < 512; ++i) {
      board.write(kSectorData + i, 0);
    }
    CHECK(order(kRead, sector.side, sector.sector, sector.track) == 0);
    CHECK(board.read(kSectorData) == kPattern);
    CHECK(board.read(kSectorData + 511) == static_cast<std::uint8_t>(kPattern + 511));
    CHECK(order(kRead, sector.side, sector.sector + 1, sector.track) == 0);
    CHECK(board.read(kSectorData) == ((sector.number + 1) & 0xff));
  }
  CHECK(order(kUnclamp, 0, 0, 0) == 0);
  CHECK(drives[1].take_ejected());
  CHECK(drives[1].disk() == nullptr);
}

TEST_CASE("Twiggy drive: a phase pulse shorter than 50 microseconds does not step", "[twiggy]") {
  TwiggyDrive drive(kClock);
  drive.set_enabled(1'000, true);
  CHECK(drive.place() == 1);

  // kHoldPerSecond makes 50 microseconds equal 254 drive clocks.
  drive.set_phases(1'000, 2);
  drive.set_phases(1'249, 0);
  CHECK(drive.place() == 1);
  CHECK(drive.steps_taken() == 0);
}

TEST_CASE("Twiggy drive: write-protect stops all writes reaching a track", "[twiggy]") {
  TwiggyDrive drive(kClock);
  auto disk = std::make_shared<TwiggyDisk>();
  disk->write_protected = true;
  disk->seal();
  drive.insert(disk, 0);
  drive.set_enabled(0, true);
  drive.set_motor(true, false, 0);

  drive.begin_write(1'000);
  drive.write_cell(1'000, true);
  drive.end_write(1'000);

  CHECK_FALSE(disk->has_writes());
  CHECK_FALSE(disk->track(1, 0).cell(0));
}

TEST_CASE("Twiggy drive: the lowest speed bit is shifted in first and motor angle freezes off", "[twiggy]") {
  TwiggyDrive drive(kClock);
  const auto send = [&](std::uint8_t code) {
    for (int bit = 0; bit < 8; ++bit) {
      drive.set_motor(false, false, 0);
      drive.set_motor(true, ((code >> bit) & 1) != 0, 0);
    }
  };

  send(0x38);
  // 217187 + (220 - 56) * 618 = 318539 milli-rpm.
  CHECK(drive.speed() == 318'539U);
  CHECK(drive.motor_on());

  drive.set_motor(false, false, 1'000);
  CHECK(drive.motor_on() == false);
}

} // namespace vitrine::devices

namespace vitrine::devices {

TEST_CASE("Twiggy drive: a pulse shorter than the motor hold does not move the carriage", "[twiggy]") {
  TwiggyDrive drive(kClock);
  auto disk = std::make_shared<TwiggyDisk>();
  drive.insert(disk, 0);
  drive.set_enabled(0, true);

  CHECK(drive.place() == 1);
  drive.set_phases(0, 0x03);
  drive.set_phases(50, 0);
  CHECK(drive.place() == 1);
  CHECK(drive.disk() == disk);
}

TEST_CASE("Twiggy drive: side and phase select the four sense switches", "[twiggy]") {
  TwiggyDrive drive(kClock);
  auto disk = std::make_shared<TwiggyDisk>();
  drive.insert(disk, 0);
  Stepper stepper(drive);

  drive.set_side(1);
  drive.set_phases(stepper.time, 0x01);
  CHECK(drive.sense(stepper.time));
  drive.set_phases(stepper.time, 0);
  drive.set_button(false);
  CHECK_FALSE(drive.sense(stepper.time));
  drive.set_button(true);
  CHECK(drive.sense(stepper.time));

  drive.set_side(0);
  stepper.go(-8);
  drive.set_phases(stepper.time, 0x01);
  CHECK(drive.sense(stepper.time));
  drive.set_phases(stepper.time, 0);
  disk->write_protected = false;
  CHECK_FALSE(drive.sense(stepper.time));
  disk->write_protected = true;
  CHECK(drive.sense(stepper.time));
}

TEST_CASE("Twiggy drive: stopping and restarting shifts the next motor speed bit", "[twiggy]") {
  TwiggyDrive drive(kClock);
  auto disk = std::make_shared<TwiggyDisk>();
  drive.insert(disk, 0);
  drive.set_enabled(100, true);
  drive.set_motor(true, true, 100);
  CHECK(drive.motor_on());

  drive.set_motor(false, false, 1000);
  CHECK_FALSE(drive.motor_on());
  CHECK(drive.next_flux(1001, kClock) == IwmDrive::kNever);

  drive.set_motor(true, false, 2000);
  CHECK(drive.motor_on());
  // 0xdc is 220; with the first bit held, a second zero shifts 220 to 64.
  CHECK(drive.speed() == 313'595);
}

TEST_CASE("Twiggy drive: the released clamp ejects once", "[twiggy]") {
  TwiggyDrive drive(kClock);
  auto disk = std::make_shared<TwiggyDisk>();
  drive.insert(disk, 0);
  Stepper stepper(drive);

  stepper.go(8 * 46);
  CHECK(drive.place() == 46);
  CHECK(drive.disk() == disk);
  CHECK_FALSE(drive.take_ejected());

  stepper.go(100);
  CHECK(drive.disk() == nullptr);
  CHECK(drive.take_ejected());
  CHECK_FALSE(drive.take_ejected());
}

TEST_CASE("Twiggy drive: a write restores mid-track and both copies continue alike", "[twiggy]") {
  TwiggyDrive original(kClock);
  TwiggyDrive restored(kClock);
  auto original_disk = std::make_shared<TwiggyDisk>();
  auto restored_disk = std::make_shared<TwiggyDisk>();
  original.insert(original_disk, 0);
  restored.insert(restored_disk, 0);
  original.set_enabled(0, true);
  restored.set_enabled(0, true);
  original.set_motor(true, true, 0);
  restored.set_motor(true, true, 0);

  original.begin_write(1000);
  restored.begin_write(1000);
  for (std::uint32_t cell = 0; cell < 3; ++cell) {
    original.write_cell(1000, (cell & 1) != 0);
    restored.write_cell(1000, (cell & 1) != 0);
  }

  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  original.sync_state(writer);
  auto reader = emu::StateArchive::reader(state);
  restored.sync_state(reader);

  for (std::uint32_t cell = 0; cell < 16; ++cell) {
    original.write_cell(1000, (cell & 1) == 0);
    restored.write_cell(1000, (cell & 1) == 0);
  }
  original.end_write(1000);
  restored.end_write(1000);

  const TwiggyDisk::Track& original_track = original_disk->track(original.place(), 0);
  const TwiggyDisk::Track& restored_track = restored_disk->track(restored.place(), 0);
  REQUIRE(original_track.cell_count == restored_track.cell_count);
  for (std::uint32_t cell = 0; cell < original_track.cell_count; ++cell) {
    CHECK(original_track.cell(cell) == restored_track.cell(cell));
  }
  CHECK(original_disk->has_writes());
  CHECK(restored_disk->has_writes());
}

} // namespace vitrine::devices
