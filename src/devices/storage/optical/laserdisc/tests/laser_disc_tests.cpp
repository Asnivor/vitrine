// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The LaserDisc image, with the disc that tests/roms/megadrive/laserdisc.py writes, its packed pictures, and the
// mixing with a console's. The player that turns it is tested with the Mega Drive's core.

#include "devices/storage/optical/laserdisc/laser_disc.h"
#include "devices/storage/optical/laserdisc/laser_picture.h"
#include "devices/storage/optical/laserdisc/qoi2.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace vitrine::devices::optical;

namespace {

using Bytes = std::vector<std::uint8_t>;

DiscFile::Ptr test_image() {
  return DiscFile::open(std::filesystem::path(VITRINE_SOURCE_DIR) / "tests/roms/megadrive/laserdisc.mmi");
}

std::array<std::uint8_t, 3> dot_at(const Bytes& dots, int line, int dot) {
  const std::size_t at = static_cast<std::size_t>(line * 910 + dot) * 3;
  return {dots[at], dots[at + 1], dots[at + 2]};
}

} // namespace

TEST_CASE("Disc files: parts of others, and silence", "[laserdisc]") {
  const DiscFile::Ptr whole = DiscFile::of(Bytes{0, 1, 2, 3, 4, 5, 6, 7});
  const DiscFile::Ptr part = DiscFile::part(whole, 2, 4);
  CHECK(part->size() == 4);
  std::array<std::uint8_t, 3> out{9, 9, 9};
  CHECK(part->read(1, out));
  CHECK(out == std::array<std::uint8_t, 3>{3, 4, 5});
  out.fill(9);
  CHECK_FALSE(part->read(2, out)); // the third isn't the part's
  CHECK(out == std::array<std::uint8_t, 3>{4, 5, 9});
  const DiscFile::Ptr silence = DiscFile::zeros(100);
  CHECK(silence->size() == 100);
  CHECK(silence->read(50, out));
  CHECK(out == std::array<std::uint8_t, 3>{});
}

TEST_CASE("QOI2: every kind of code", "[laserdisc]") {
  const Bytes packed{
      0xFD,
      10,
      20,
      30,
      40,
      50,
      60,                         // two dots as they are
      0x40 | 3 << 4 | 1 << 2 | 3, // a small change: 1, -1, 1
      0x80 | 35,
      0x9 << 4 | 0x6,                             // green by 3, the others by that and 1, -2
      0xC2,                                       // three more of the same
      (10 * 3 + 20 * 5 + 30 * 7 + 255 * 11) % 64, // the first again
      0x6A,
      1,
      2,
      3,
      4, // one with its fourth part
  };
  Bytes out(9 * 3);
  REQUIRE(unpack_qoi2(packed, out));
  CHECK(out ==
        Bytes{10, 20, 30, 40, 50, 60, 41, 49, 61, 45, 52, 62, 45, 52, 62, 45, 52, 62, 45, 52, 62, 10, 20, 30, 1, 2, 3});
  Bytes longer(10 * 3);
  CHECK_FALSE(unpack_qoi2(packed, longer));
  Bytes run(100 * 3, 1);
  REQUIRE(unpack_qoi2(Bytes{0xE0, 0xE0}, run)); // 64 at a time, no more than there is room for
  CHECK(run == Bytes(100 * 3));
}

TEST_CASE("LaserDisc: an image's sides, pictures and sound", "[laserdisc]") {
  const LaserDisc disc(test_image());
  CHECK(disc.system() == "MegaLD");
  REQUIRE(disc.sides().size() == 2);
  const LaserSide& first = disc.sides()[0];
  const LaserSide& second = disc.sides()[1];
  CHECK(first.number() == 1);
  CHECK_FALSE(first.constant_linear());
  CHECK(first.has_digital());
  CHECK(first.frames() == 150);
  CHECK(first.width() == 910);
  REQUIRE(first.sectors().tracks().size() == 2);
  CHECK(first.sectors().tracks()[1].start == 100);
  CHECK(first.sectors().leadout() == 225);
  CHECK(second.number() == 2);
  CHECK(second.constant_linear());
  CHECK_FALSE(second.has_digital());
  CHECK(second.sectors().leadout() == LaserSide::sector_of(150) - 150);

  Bytes dots;
  first.read_frame(first.stored_frame(LaserSide::sector_of(20)), dots);
  REQUIRE(dots.size() == std::size_t{910} * 525 * 3);
  CHECK(dot_at(dots, 0, 0) == std::array<std::uint8_t, 3>{20, 0x40, 0x80});
  CHECK(dot_at(dots, 263, 909) == std::array<std::uint8_t, 3>{20, 0xC0, 0x80});
  CHECK(dot_at(dots, 105, 405) == std::array<std::uint8_t, 3>{255, 255, 255});
  CHECK_FALSE(first.stops_player(dots));
  first.read_frame(first.stored_frame(LaserSide::sector_of(100)), dots);
  CHECK(first.stops_player(dots));
  CHECK_FALSE(second.stops_player(dots)); // no pictures to stop at on a side that goes by time

  std::array<std::uint8_t, kRawSectorBytes> sound{};
  first.read_sound(LaserSide::sector_of(20) + 1, sound);
  CHECK((sound[0] | sound[1] << 8) == 2300); // three pictures of it are the lead-in's
}

TEST_CASE("LaserDisc: pictures and sectors tell the same time", "[laserdisc]") {
  for (const std::int32_t frame : {0, 1, 2, 3, 100, 29'969, 51'299}) {
    CHECK(LaserSide::frame_at(LaserSide::sector_of(frame)) == frame);
  }
  CHECK(LaserSide::sector_of(30'000) == 75'075); // 1001 seconds
  CHECK(LaserSide::frame_at(-150) < 0);
}

TEST_CASE("LaserDisc: what is no whole image is refused", "[laserdisc]") {
  const DiscFile::Ptr whole = test_image();
  Bytes head(4096);
  REQUIRE(whole->read(0, head));
  CHECK(LaserDisc::is_image(head));
  CHECK_FALSE(LaserDisc::is_image(Bytes{'P', 'K', 3, 4, 0, 0}));
  CHECK_THROWS_AS(LaserDisc(DiscFile::part(whole, 0, whole->size() / 2)), std::runtime_error);
  CHECK_THROWS_AS(LaserDisc(DiscFile::of(Bytes{})), std::runtime_error);
  CHECK_THROWS_AS(LaserDisc(DiscFile::of(head)), std::runtime_error);
}

TEST_CASE("LaserDisc: the picture behind a console's", "[laserdisc]") {
  Bytes dots(std::size_t{4} * 525 * 3);
  for (std::size_t dot = 0; dot < 4; ++dot) {
    dots[dot * 3] = static_cast<std::uint8_t>(dot * 64); // red, 0 to 192 along the first line
  }
  LaserPicture picture;
  picture.mixed = true;
  picture.dots = dots;
  picture.width = 4;
  picture.over_drawn = 63;
  picture.over_backdrop = 0;
  std::array<std::uint32_t, 4> row{0xFE0000FF, 0xFF0000FF, 0xFE0000FF, 0xFE0000FF};
  put_laser_behind(picture, {0, 0, 0x8000}, row); // each half as wide as the disc's
  CHECK(row == std::array<std::uint32_t, 4>{0xFF000000, 0xFF0000FF, 0xFF400000, 0xFF400000});
  row.fill(0xFE0000FF);
  put_laser_behind(picture, {0, 0x8000, 0x10000}, row); // between two of the disc's, and past its edge
  CHECK(row[0] == 0xFF200000);
  CHECK(row[1] == 0xFF600000);
  CHECK(row[3] == 0xFF000000);
  picture.dots = {};
  picture.over_backdrop = 63;
  row.fill(0xFE123456);
  put_laser_behind(picture, {0, 0, 0x8000}, row);
  CHECK(row[2] == 0xFF123456); // the console's alone
}
