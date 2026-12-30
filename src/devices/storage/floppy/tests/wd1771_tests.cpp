// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The FD1771 of the TRS-80 Model I's Expansion Interface (set_1771): single density only, the 1770's
// step rates, no side select, and the 2797's head-load and READY behaviour (the interface runs the
// drives' motors). MAME's wd_fdc.cpp is the reference for the behaviour.

#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>

using namespace vitrine;
using namespace vitrine::devices;

namespace {

constexpr std::int64_t kHz = 1'000'000; // the 1771's 4 MHz / 4
constexpr std::int64_t kRevolution = kHz * 60 / 300;
constexpr std::uint8_t kBusy = 0x01, kDrq = 0x02, kRnf = 0x10, kCrc = 0x08;

std::int64_t ms(double m) { return static_cast<std::int64_t>(static_cast<double>(kHz) * m / 1000.0); }

TrackSector make_sector(int c, int h, int r, int size) {
  TrackSector s;
  s.c = static_cast<std::uint8_t>(c);
  s.h = static_cast<std::uint8_t>(h);
  s.r = static_cast<std::uint8_t>(r);
  s.n = static_cast<std::uint8_t>(size == 128 ? 0 : size == 256 ? 1 : size == 512 ? 2 : 3);
  for (int i = 0; i < size; ++i) {
    s.data.push_back(static_cast<std::uint8_t>(c * 7 + r * 13 + i));
  }
  return s;
}

std::shared_ptr<FluxDisk> fm_disk() {
  auto disk = std::make_shared<FluxDisk>();
  for (int c = 0; c < 40; ++c) {
    std::vector<TrackSector> sectors;
    for (int r = 0; r < 10; ++r) {
      sectors.push_back(make_sector(c, 0, r, 256));
    }
    disk->set_track(c, 0, fm_format::build_standard_track(sectors, 21));
  }
  disk->declare_geometry(40, 1);
  return disk;
}

std::shared_ptr<FluxDisk> mfm_disk() {
  auto disk = std::make_shared<FluxDisk>();
  for (int c = 0; c < 40; ++c) {
    std::vector<TrackSector> sectors;
    for (int r = 1; r <= 10; ++r) {
      sectors.push_back(make_sector(c, 0, r, 512));
    }
    disk->set_track(c, 0, mfm_format::build_standard_track(sectors, 40));
  }
  disk->declare_geometry(40, 1);
  return disk;
}

struct Rig {
  FloppyDrive drive{FloppyDriveProfile::kFloppy525};
  Wd1772 fdc;
  std::int64_t now = 0;

  explicit Rig(std::shared_ptr<FluxDisk> disk) {
    drive.disk = std::move(disk);
    fdc.drives[0] = &drive;
    fdc.configure_timing(kHz);
    fdc.set_1771(true);
    fdc.reset();
    fdc.select(0, 0, false);
    drive.motor_on = true; // the interface's latch, not the chip, runs the motors
    run(kHz);              // the spindle comes up to speed
  }
  void run(std::int64_t cycles, int slice = 61) {
    while (cycles > 0) {
      const int step = static_cast<int>(std::min<std::int64_t>(cycles, slice));
      fdc.clock(step);
      now += step;
      cycles -= step;
    }
  }
  std::int64_t until_idle(std::int64_t limit = kHz * 20) {
    const auto start = now;
    while ((fdc.read(0) & kBusy) != 0) {
      run(61);
      REQUIRE(now - start < limit);
    }
    return now - start;
  }
};

} // namespace

TEST_CASE("FD1771: the 1770's step rates (6, 12, 20, 30 ms)", "[floppy][wd1771]") {
  for (int rate = 0; rate < 4; ++rate) {
    Rig rig(fm_disk());
    rig.fdc.write(0, static_cast<std::uint8_t>(0x50 | rate)); // step in, update the track register
    const auto took = rig.until_idle();
    const int expected = rate == 0 ? 6 : rate == 1 ? 12 : rate == 2 ? 20 : 30;
    INFO(rate);
    CHECK(took >= ms(expected * 0.85));
    CHECK(took <= ms(expected * 1.2));
  }
}

TEST_CASE("FD1771: single density only, and a double-density track's marks are not found", "[floppy][wd1771]") {
  Rig fm(fm_disk());
  fm.fdc.write(0, 0x00); // restore
  fm.until_idle();
  fm.fdc.write(1, 0);
  fm.fdc.write(2, 0);
  fm.fdc.write(0, 0x88); // read sector
  const auto took = fm.until_idle();
  CHECK((fm.fdc.read(0) & kRnf) == 0);
  CHECK((fm.fdc.read(0) & kDrq) != 0);
  CHECK(took > 0);

  Rig mfm(mfm_disk());
  mfm.fdc.write(1, 0);
  mfm.fdc.write(2, 1);
  mfm.fdc.write(0, 0x88);
  mfm.until_idle();
  CHECK((mfm.fdc.read(0) & kRnf) != 0);
}

TEST_CASE("FD1771: Type II's bit 3 does not select a side", "[floppy][wd1771]") {
  Rig rig(fm_disk());
  rig.fdc.write(1, 0);
  rig.fdc.write(2, 3);
  rig.fdc.write(0, static_cast<std::uint8_t>(0x80 | 0x08)); // read sector with the side bit set
  rig.until_idle();
  CHECK(rig.fdc.selected_side() == 0);
  CHECK((rig.fdc.read(0) & kRnf) == 0);
}

TEST_CASE("FD1771: without the b flag a sector's length counts groups of 16 bytes", "[floppy][wd1771]") {
  const auto length = [](std::uint8_t code) {
    auto disk = std::make_shared<FluxDisk>();
    auto sector = make_sector(0, 0, 1, code == 0 ? 4096 : 16 * code);
    sector.n = code;
    sector.data_size_override = static_cast<int>(sector.data.size());
    disk->set_track(0, 0, fm_format::build_standard_track({sector}, 21));
    disk->declare_geometry(40, 1);
    Rig rig(disk);
    rig.fdc.write(1, 0);
    rig.fdc.write(2, 1);
    rig.fdc.write(0, 0x80);
    int bytes = 0;
    while ((rig.fdc.read(0) & kBusy) != 0) {
      if ((rig.fdc.read(0) & kDrq) != 0) {
        (void)rig.fdc.read(3);
        ++bytes;
      }
      rig.run(61);
    }
    CHECK((rig.fdc.read(0) & 0x5C) == 0); // no record not found, sum error or lost data
    return bytes;
  };
  CHECK(length(1) == 16);
  CHECK(length(10) == 160);
}

TEST_CASE("FD1771: tells the four data marks apart, and writes them", "[floppy][wd1771]") {
  auto disk = std::make_shared<FluxDisk>();
  std::vector<TrackSector> sectors;
  for (int r = 0; r < 4; ++r) {
    sectors.push_back(make_sector(0, 0, r, 256));
    sectors.back().fm_mark = static_cast<std::uint8_t>(0xFB - r);
  }
  disk->set_track(0, 0, fm_format::build_standard_track(sectors, 21));
  disk->declare_geometry(40, 1);
  Rig rig(disk);
  const auto kind = [&](int sector) { // what bits 6 and 5 say of a sector just read
    rig.fdc.write(2, static_cast<std::uint8_t>(sector));
    rig.fdc.write(0, 0x88);
    rig.until_idle();
    return (rig.fdc.read(0) & 0x60) >> 5;
  };
  rig.fdc.write(1, 0);
  for (int r = 0; r < 4; ++r) {
    CHECK(kind(r) == r);
  }
  for (int mark = 0; mark < 4; ++mark) {
    rig.fdc.write(2, 0);
    rig.fdc.write(0, static_cast<std::uint8_t>(0xA8 | mark));
    while ((rig.fdc.read(0) & kBusy) != 0) {
      if ((rig.fdc.read(0) & kDrq) != 0) {
        rig.fdc.write(3, 0x55);
      }
      rig.run(61);
    }
    CHECK(kind(0) == mark);
  }
}

TEST_CASE("FD1771: READY is tied high and there is no motor line", "[floppy][wd1771]") {
  Rig rig(fm_disk());
  CHECK((rig.fdc.read(0) & 0x80) == 0); // not the 1772's MO bit
  rig.fdc.write(0, 0x00);               // restore: no h bit to turn a motor on
  rig.until_idle();
  CHECK((rig.fdc.read(0) & 0x80) == 0);
}
