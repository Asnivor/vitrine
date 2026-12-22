// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/formats/x68000/x68000_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <memory>
#include <string_view>

using namespace vitrine;
using namespace vitrine::devices;

namespace {

constexpr int kClock = 8'000'000;

std::vector<std::uint8_t> raw_disk() {
  std::vector<std::uint8_t> image(kX68000DiskBytes);
  for (std::size_t i = 0; i < image.size(); ++i) {
    image[i] = static_cast<std::uint8_t>(i / 1024 * 7 + i % 251);
  }
  return image;
}

std::vector<std::uint8_t> dim_disk() {
  std::vector<std::uint8_t> image(256);
  std::fill_n(image.begin() + 1, 154, std::uint8_t{1});
  constexpr std::string_view kText = "DIFC HEADER  ";
  std::copy(kText.begin(), kText.end(), image.begin() + 0xAB);
  const auto raw = raw_disk();
  image.insert(image.end(), raw.begin(), raw.end());
  return image;
}

struct Rig {
  FloppyDrive drive{FloppyDriveProfile::kFloppy2Hd};
  Upd765 fdc;

  Rig() {
    drive.disk = std::make_shared<FluxDisk>(flux_from_xdf(raw_disk()));
    drive.motor_on = true;
    fdc.clock_8mhz = true;
    fdc.upd72065 = true;
    fdc.ready_change_irq = false;
    fdc.drives[0] = &drive;
    fdc.configure_timing(kClock);
    fdc.reset();
    send({0x03, 0xDF, 0x02});
    fdc.clock(kClock); // at speed
  }

  void send(std::initializer_list<int> bytes) {
    for (const int value : bytes) {
      fdc.write_data(static_cast<std::uint8_t>(value));
    }
  }

  // Moves bytes by DMA, TC with the last; the clocks from the first to the last.
  int transfer(std::vector<std::uint8_t>& data, bool write) {
    int clocks = 0;
    int first = 0;
    std::size_t at = 0;
    while (at < data.size()) {
      fdc.clock(8);
      clocks += 8;
      REQUIRE(clocks < 20'000'000);
      if (!fdc.data_request()) {
        continue;
      }
      if (write) {
        fdc.dma_write(data[at]);
      } else {
        data[at] = fdc.dma_read();
      }
      if (at == 0) {
        first = clocks;
      }
      ++at;
    }
    const int last = clocks;
    fdc.terminal_count();
    while (!fdc.int_pending()) {
      fdc.clock(8);
      clocks += 8;
      REQUIRE(clocks < 20'000'000);
    }
    return last - first;
  }

  std::array<int, 7> result() {
    std::array<int, 7> bytes{};
    for (int& value : bytes) {
      value = fdc.read_data();
    }
    return bytes;
  }
};

} // namespace

TEST_CASE("X68000 disk images come back as they went in", "[x68000][floppy]") {
  const auto raw = raw_disk();
  CHECK(xdf_from_flux(flux_from_xdf(raw)) == raw);
  const auto dim = dim_disk();
  REQUIRE(is_dim(dim));
  const FluxDisk disk = flux_from_dim(dim);
  CHECK(dim_from_flux(disk, dim) == dim);
  CHECK(disk.track(76, 1)->cell_count() == 166'656);
  CHECK_FALSE(is_dim(raw));
  auto unknown = dim;
  unknown[0] = 0x55;
  CHECK_THROWS_AS(flux_from_dim(unknown), DiskFormatError);
}

TEST_CASE("uPD72065 reads a 2HD track at 500 kbit/s by DMA", "[x68000][upd765]") {
  Rig rig;
  rig.send({0x46, 0, 0, 0, 1, 3, 8, 0x35, 0xFF});
  std::vector<std::uint8_t> data(8 * 1024);
  const int clocks = rig.transfer(data, false);
  const auto raw = raw_disk();
  CHECK(std::equal(data.begin(), data.end(), raw.begin()));
  // 16 us a byte, and seven gaps of 178 bytes.
  CHECK(clocks > (8191 + 7 * 178) * 127);
  CHECK(clocks < (8191 + 7 * 178) * 129);
  CHECK(rig.result() == std::array<int, 7>{0, 0, 0, 1, 0, 1, 3});
}

TEST_CASE("uPD765 multi-track transfers go on to side 1", "[x68000][upd765]") {
  Rig rig;
  const auto raw = raw_disk();
  rig.send({0xC6, 0, 0, 0, 8, 3, 8, 0x35, 0xFF});
  std::vector<std::uint8_t> data(2048);
  rig.transfer(data, false);
  CHECK(std::equal(data.begin(), data.end(), raw.begin() + 7 * 1024));
  CHECK(rig.result() == std::array<int, 7>{4, 0, 0, 0, 1, 2, 3});

  // TC with side 0's last byte: the head changes but nothing more moves.
  rig.send({0xC6, 0, 0, 0, 8, 3, 8, 0x35, 0xFF});
  data.resize(1024);
  rig.transfer(data, false);
  CHECK(rig.result() == std::array<int, 7>{0, 0, 0, 0, 1, 1, 3});

  std::vector<std::uint8_t> written(2048);
  std::fill_n(written.begin(), 1024, std::uint8_t{0x5A});
  std::fill_n(written.begin() + 1024, 1024, std::uint8_t{0xA5});
  rig.send({0xC5, 0, 0, 0, 8, 3, 8, 0x35, 0xFF});
  rig.transfer(written, true);
  CHECK(rig.result()[4] == 1);
  const auto after = xdf_from_flux(*rig.drive.disk);
  CHECK(std::equal(written.begin(), written.end(), after.begin() + 7 * 1024));
  CHECK(after[9 * 1024] == raw[9 * 1024]);
  CHECK(rig.drive.disk->track(0, 0)->cell_count() == 166'656);
}

TEST_CASE("uPD72065 takes its standby and reset commands", "[x68000][upd765]") {
  Rig rig;
  for (const int command : {0x35, 0x34, 0x36}) {
    rig.send({command});
    CHECK(rig.fdc.read_status() == 0x80);
  }
}

TEST_CASE("uPD765 raises INT for a seek but not for Sense Drive Status's result", "[x68000][upd765]") {
  Rig rig;
  CHECK_FALSE(rig.fdc.int_pending());
  rig.send({0x04, 0});
  rig.fdc.clock(1000);
  CHECK(rig.fdc.read_status() == 0xD0); // the result waits, with the line down
  CHECK_FALSE(rig.fdc.int_pending());
  CHECK((rig.fdc.read_data() & 0x20) != 0);

  rig.send({0x0F, 0, 2});
  for (int i = 0; i < 1000 && !rig.fdc.int_pending(); ++i) {
    rig.fdc.clock(1000);
  }
  REQUIRE(rig.fdc.int_pending());

  // Another command takes the line down; the seek is still to be sensed, so it comes back afterwards.
  rig.send({0x04, 0});
  CHECK_FALSE(rig.fdc.int_pending());
  rig.fdc.clock(1000);
  rig.fdc.read_data();
  rig.fdc.clock(1000);
  CHECK(rig.fdc.int_pending());
  rig.send({0x08});
  CHECK(rig.fdc.read_data() == 0x20);
  CHECK(rig.fdc.read_data() == 2);
  rig.fdc.clock(1000);
  CHECK_FALSE(rig.fdc.int_pending());
}
