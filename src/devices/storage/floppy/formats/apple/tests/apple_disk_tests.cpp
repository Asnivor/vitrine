// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/apple/apple_disk.h"
#include "devices/storage/floppy/formats/apple/two_img.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

using vitrine::devices::apple_disk::Image;
using vitrine::devices::apple_disk::Medium;
using vitrine::devices::apple_disk::TwoImg;
using vitrine::emu::StateArchive;

namespace {

struct A2rBuilder {
  std::vector<std::uint8_t> bytes;
  void text(std::string_view text) { bytes.insert(bytes.end(), text.begin(), text.end()); }
  void number(std::uint32_t value, unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
      bytes.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
    }
  }
  void chunk(std::string_view tag, const A2rBuilder& data) {
    text(tag);
    number(static_cast<std::uint32_t>(data.bytes.size()), 4);
    bytes.insert(bytes.end(), data.bytes.begin(), data.bytes.end());
  }
};

A2rBuilder a2r_track(const Image& source, unsigned location, unsigned drive, unsigned ticks_per_cell) {
  A2rBuilder file;
  file.text("A2R");
  file.bytes.push_back(static_cast<std::uint8_t>('2'));
  file.number(0x0a0d0aff, 4);
  A2rBuilder info;
  info.number(1, 1);
  info.text("Vitrine                         ");
  info.number(drive, 1);
  info.number(0, 1);
  file.chunk("INFO", info);
  A2rBuilder stream;
  stream.number(location, 1);
  stream.number(1, 1);
  const auto* track = source.track(0);
  REQUIRE(track != nullptr);
  std::vector<std::uint8_t> flux;
  std::uint32_t interval = 0;
  for (std::uint32_t at = 0; at < track->cells; ++at) {
    ++interval;
    if (track->bit(at)) {
      interval *= ticks_per_cell;
      while (interval >= 255) {
        flux.push_back(255);
        interval -= 255;
      }
      if (interval != 0) {
        flux.push_back(static_cast<std::uint8_t>(interval));
      }
      interval = 0;
    }
  }
  stream.number(static_cast<std::uint32_t>(flux.size()), 4);
  stream.number(0, 4);
  stream.bytes.insert(stream.bytes.end(), flux.begin(), flux.end());
  stream.bytes.push_back(255);
  file.chunk("STRM", stream);
  return file;
}

std::vector<std::uint8_t> woz(bool v2) {
  const auto append = [](auto& out, std::string_view chunk, unsigned size) {
    out.insert(out.end(), chunk.begin(), chunk.end());
    for (unsigned i = 0; i < 4; ++i)
      out.push_back(static_cast<std::uint8_t>(size >> (8 * i)));
    const auto offset = out.size();
    out.resize(offset + size);
    return offset;
  };
  std::vector<std::uint8_t> bytes{'W', 'O', 'Z', static_cast<std::uint8_t>(v2 ? '2' : '1'), 255, 10, 13, 10, 0,
                                  0,   0,   0};
  const auto info = append(bytes, "INFO", 60);
  bytes[info] = v2 ? 2 : 1;
  bytes[info + 1] = 1;
  bytes[info + 39] = 30;
  const auto map = append(bytes, "TMAP", 160);
  std::fill_n(bytes.begin() + map, 160, 255);
  bytes[map + 1] = 0;
  const auto tracks = append(bytes, "TRKS", v2 ? 1792 : 6656);
  if (v2) {
    bytes[tracks] = 3;
    bytes[tracks + 2] = 1;
    bytes[tracks + 4] = 9;
    bytes[1536] = 0x9a;
  } else {
    bytes[tracks] = 0x9a;
    bytes[tracks + 6646] = 2;
    bytes[tracks + 6648] = 9;
  }
  return bytes;
}

} // namespace

TEST_CASE("Apple sector images preserve both 6-and-2 sector orders through reassembly", "[apple2][apple-disk]") {
  auto raw = std::vector<std::uint8_t>(35 * 16 * 256);
  std::uint32_t noise = 7;
  for (auto& value : raw) {
    noise = 1664525u * noise + 1013904223u;
    value = static_cast<std::uint8_t>(noise >> 24);
  }
  for (const auto* format : {"do", "po"}) {
    auto disk = Image::load(raw, format);
    REQUIRE(disk.track(0));
    REQUIRE(disk.track(0)->cells >= 50000);
    CHECK(disk.track(0)->bytes.front() == 0xff);
    CHECK_FALSE(disk.export_image());
    disk.write(0, 0, false); // in the sync field, outside any sector
    const auto roundtrip = disk.export_image();
    REQUIRE(roundtrip);
    CHECK(*roundtrip == raw);
  }
}

TEST_CASE("Apple sector images of ProDOS and SOS volumes are read in the order that their directory shows",
          "[apple2][apple3][apple-disk]") {
  // The same volume in both orders: the first bytes of block 2, and a mark in block 2's second half.
  const auto volume = [](std::size_t directory, std::size_t second_half) {
    std::vector<std::uint8_t> raw(35 * 16 * 256);
    raw[directory + 2] = 3;
    raw[directory + 4] = 0xF4;
    raw[directory + 0x23] = 39;
    raw[directory + 0x24] = 13;
    raw[second_half] = 0x5A;
    return raw;
  };
  const auto blocks = volume(0x400, 0x500);
  const auto dos = volume(0xB00, 0xA00);
  const auto right = Image::load(blocks, "po");
  const auto track = [](const Image& image) { return image.track(0)->bytes; };
  CHECK(track(Image::load(dos, "dsk")) == track(right));
  CHECK(track(Image::load(blocks, "dsk")) == track(right));
  CHECK(track(Image::load(blocks, "do")) == track(right));
  CHECK(track(Image::load(dos, "po")) == track(right));
  // Without a directory the name decides.
  auto other = blocks;
  other[0x404] = 0;
  CHECK(track(Image::load(other, "dsk")) != track(Image::load(other, "po")));
}

TEST_CASE("Apple WOZ 1 and 2 preserve the quarter-track map, cell count, timing and writes", "[apple2][apple-disk]") {
  for (bool v2 : {false, true}) {
    const auto raw = woz(v2);
    auto disk = Image::load(raw, "woz");
    REQUIRE(disk.track(1));
    CHECK(disk.track(0) == nullptr);
    CHECK(disk.track(1)->cells == 9);
    CHECK(disk.bit_time() == (v2 ? 30u : 32u));

    std::vector<std::byte> saved;
    auto writer = StateArchive::writer(saved);
    disk.sync_state(writer);
    disk.write(1, 1, true);
    auto updated = disk.export_image();
    REQUIRE(updated);
    auto reloaded = Image::load(*updated, "woz");
    REQUIRE(reloaded.track(1));
    CHECK(reloaded.track(1)->bytes[0] == 0xda);

    auto reader = StateArchive::reader(saved);
    disk.sync_state(reader);
    reader.finish();
    CHECK(disk.track(1)->bytes[0] == 0x9a);
    CHECK_FALSE(disk.export_image());
  }
}

TEST_CASE("Apple 5.25-inch A2R flux becomes the known nibble track", "[apple2][apple-disk]") {
  std::vector<std::uint8_t> raw(35 * 6656);
  for (std::size_t at = 0; at < raw.size(); ++at) {
    raw[at] = static_cast<std::uint8_t>((at * 37 + at / 256) & 0xff);
  }
  const Image nibble = Image::load(raw, "nib");
  const A2rBuilder file = a2r_track(nibble, 0, 1, 32);
  const Image flux = Image::load(file.bytes, "a2r", Medium::Inch525);
  REQUIRE(flux.track(0));
  // flux says nothing of the empty cells after the last reversal
  REQUIRE(flux.track(0)->cells <= nibble.track(0)->cells);
  CHECK(nibble.track(0)->cells - flux.track(0)->cells < 8);
  bool same = true;
  for (std::uint32_t at = 0; at < flux.track(0)->cells; ++at) {
    same = same && flux.track(0)->bit(at) == nibble.track(0)->bit(at);
  }
  CHECK(same);
  CHECK(flux.bit_time() == 32);
  CHECK(flux.cylinders() == 1);
}

TEST_CASE("Apple IIGS 3.5-inch A2R flux becomes its 2 microsecond bittrack", "[apple2gs][apple-disk]") {
  std::vector<std::uint8_t> sectors(819'200);
  std::uint32_t seed = 1;
  for (auto& byte : sectors) {
    seed = seed * 1'103'515'245u + 12'345u;
    byte = static_cast<std::uint8_t>(seed >> 16);
  }
  const Image sony = Image::load(sectors, "po", Medium::Inch35);
  const A2rBuilder file = a2r_track(sony, 0, 2, 16);
  const Image flux = Image::load(file.bytes, "a2r", Medium::Inch35);
  REQUIRE(flux.track(0));
  CHECK(flux.track(0)->cells == sony.track(0)->cells);
  CHECK(flux.track(0)->bytes == sony.track(0)->bytes);
  CHECK(flux.bit_time() == 16);
  CHECK(flux.cylinders() == 1);
  CHECK(flux.sides() == 1);
}

TEST_CASE("Apple 3.5-inch sector images are zoned GCR tracks that decode to the same sectors", "[apple-disk][apple2gs]") {
  using vitrine::devices::apple_disk::Medium;
  std::vector<std::uint8_t> sectors(819'200);
  std::uint32_t seed = 1;
  for (auto& byte : sectors) {
    seed = seed * 1'103'515'245u + 12'345u;
    byte = static_cast<std::uint8_t>(seed >> 16);
  }
  auto image = Image::load(sectors, "po", Medium::Inch35);
  CHECK(image.cylinders() == 80);
  CHECK(image.sides() == 2);
  CHECK(image.bit_time() == 16);
  CHECK(image.track(0)->cells == 76'142);
  CHECK(image.track(159)->cells == 50'847);
  CHECK_FALSE(image.export_image().has_value());

  // Swap two whole tracks of the same zone's data by writing their cells, address fields and all: refused, as their
  // addresses are another cylinder's.
  const auto* other = image.track(2);
  const auto copy = *other;
  for (std::uint32_t cell = 0; cell < copy.cells; ++cell) {
    image.write(0, cell, copy.bit(cell));
  }
  CHECK_FALSE(image.export_image().has_value());

  // A track rewritten with the cells of the same place on another disk comes back as that disk's sectors.
  auto changed = sectors;
  for (std::size_t at = 0; at < 12 * 512; ++at) {
    changed[at] = static_cast<std::uint8_t>(at * 7);
  }
  const auto second = Image::load(changed, "po", Medium::Inch35);
  auto third = Image::load(sectors, "po", Medium::Inch35);
  for (std::uint32_t cell = 0; cell < second.track(0)->cells; ++cell) {
    third.write(0, cell, second.track(0)->bit(cell));
  }
  const auto result = third.export_image();
  REQUIRE(result.has_value());
  CHECK(*result == changed);
}

TEST_CASE("Apple 2MG images keep their header, order and write protection", "[apple-disk][apple2gs]") {
  using vitrine::devices::apple_disk::Medium;
  std::vector<std::uint8_t> file(64 + 819'200 + 7, 0);
  const auto put = [&](std::size_t at, std::uint32_t value) {
    for (std::size_t byte = 0; byte < 4; ++byte) {
      file[at + byte] = static_cast<std::uint8_t>(value >> (8 * byte));
    }
  };
  file[0] = '2', file[1] = 'I', file[2] = 'M', file[3] = 'G';
  put(12, 1);
  put(16, 0x80000000u);
  put(24, 64);
  put(28, 819'200);
  file[64] = 0x55;
  file.back() = 0x77;
  auto image = Image::load(file, "2mg", Medium::Inch35);
  CHECK(image.write_protected());
  image.set_write_protected(false);
  // The first byte's code is changed and changed back, which marks the track as written.
  image.write(0, 100, !image.track(0)->bit(100));
  image.write(0, 100, !image.track(0)->bit(100));
  CHECK(image.export_image() == file);
  put(28, 819'200 + 512);
  CHECK_THROWS(Image::load(file, "2mg", Medium::Inch35));
  CHECK_THROWS(Image::load(std::span(file).subspan(1), "2mg", Medium::Inch35));
}

TEST_CASE("Apple disk track cells use most-significant-first storage", "[apple-disk][apple2]") {
  using vitrine::devices::apple_disk::Track;
  Track track{{0}, 8};
  track.set(0, true);
  track.set(7, true);
  CHECK(track.bytes[0] == 0x81);
  track.set(4, false);
  CHECK(track.bytes[0] == 0x81);
  CHECK(track.bit(0));
  CHECK_FALSE(track.bit(4));
  CHECK(track.bit(7));
}

TEST_CASE("Apple write-protected disks reject track edits", "[apple-disk][apple2]") {
  std::vector<std::uint8_t> raw(35 * 16 * 256);
  raw[0] = 0x55;
  auto image = Image::load(raw, "do");
  image.set_write_protected(true);

  for (std::uint32_t cell = 0; cell < image.track(0)->cells; ++cell) {
    image.write(0, cell, !image.track(0)->bit(cell));
  }
  CHECK_FALSE(image.export_image().has_value());
}

TEST_CASE("Apple 3.5-inch disk state restores a track edit and continues alike", "[apple-disk][apple2gs]") {
  using vitrine::devices::apple_disk::Medium;
  std::vector<std::uint8_t> sectors(819'200);
  std::uint32_t seed = 1;
  for (auto& byte : sectors) {
    seed = seed * 1'103'515'245u + 12'345u;
    byte = static_cast<std::uint8_t>(seed >> 16);
  }

  auto first = Image::load(sectors, "po", Medium::Inch35);
  first.write(0, 100, !first.track(0)->bit(100));

  std::vector<std::byte> saved;
  auto writer = StateArchive::writer(saved);
  first.sync_state(writer);

  first.write(0, 101, !first.track(0)->bit(101));
  auto second = Image::load(sectors, "po", Medium::Inch35);
  auto reader = StateArchive::reader(saved);
  second.sync_state(reader);
  reader.finish();

  second.write(0, 101, !second.track(0)->bit(101));
  CHECK(first.track(0)->bit(100) == second.track(0)->bit(100));
  CHECK(first.track(0)->bit(101) == second.track(0)->bit(101));
  const auto first_export = first.export_image();
  const auto second_export = second.export_image();
  REQUIRE(first_export);
  REQUIRE(second_export);
  CHECK(*first_export == *second_export);
}

TEST_CASE("Apple 2MG: every short header prefix is rejected or left absent", "[apple-disk][apple2gs][damage]") {
  std::vector<std::uint8_t> file(64 + 819'200);
  file[0] = '2';
  file[1] = 'I';
  file[2] = 'M';
  file[3] = 'G';
  const auto put = [&file](std::size_t at, std::uint32_t value) {
    for (std::size_t byte = 0; byte < 4; ++byte) {
      file[at + byte] = static_cast<std::uint8_t>(value >> (8 * byte));
    }
  };
  put(12, 1);
  put(24, 64);
  put(28, 819'200);

  for (std::size_t length = 0; length < 300; ++length) {
    const auto prefix = std::span<const std::uint8_t>(file).first(length);
    try {
      const auto header = TwoImg::parse(prefix);
      if (header) {
        CHECK(header->start <= prefix.size());
      }
    } catch (const std::runtime_error&) {
    }
  }
  CHECK_FALSE(TwoImg::parse(std::vector<std::uint8_t>{}).has_value());
}

TEST_CASE("Apple 2MG: hostile offsets, lengths and sector orders are refused", "[apple-disk][apple2gs][damage]") {
  std::vector<std::uint8_t> file(64 + 512);
  file[0] = '2';
  file[1] = 'I';
  file[2] = 'M';
  file[3] = 'G';
  const auto put = [&file](std::size_t at, std::uint32_t value) {
    for (std::size_t byte = 0; byte < 4; ++byte) {
      file[at + byte] = static_cast<std::uint8_t>(value >> (8 * byte));
    }
  };

  put(12, 0xFFFFFFFFu);
  put(24, 64);
  put(28, 512);
  CHECK_THROWS_AS(TwoImg::parse(file), std::runtime_error);

  put(12, 0);
  put(24, 0xFFFFFFFFu);
  put(28, 512);
  CHECK_THROWS_AS(TwoImg::parse(file), std::runtime_error);

  put(24, 64);
  put(28, 0xFFFFFFFFu);
  CHECK_THROWS_AS(TwoImg::parse(file), std::runtime_error);

  put(24, 64);
  put(28, 0);
  put(20, 0);
  const auto zero_length = TwoImg::parse(file);
  REQUIRE(zero_length);
  CHECK(zero_length->length == 0);
}

TEST_CASE("Apple WOZ: every short prefix is refused or leaves a usable disk", "[apple-disk][damage]") {
  for (bool v2 : {false, true}) {
    const auto image = woz(v2);
    for (std::size_t length = 0; length < 300; ++length) {
      const auto prefix = std::span<const std::uint8_t>(image).first(length);
      try {
        const auto disk = Image::load(prefix, "woz");
        CHECK(disk.cylinders() >= 1);
      } catch (const std::runtime_error&) {
      }
    }
  }
}

TEST_CASE("Apple sector and 3.5-inch sizes reject zero, FF and unsupported counts", "[apple-disk][damage]") {
  const std::vector<std::uint8_t> empty;
  CHECK_THROWS_AS(Image::load(empty, "do"), std::runtime_error);
  CHECK_THROWS_AS(Image::load(empty, "woz"), std::runtime_error);

  for (std::uint8_t byte : {std::uint8_t{0}, std::uint8_t{0xFF}}) {
    std::vector<std::uint8_t> size_35(35 * 16 * 256, byte);
    CHECK_NOTHROW(Image::load(size_35, "do"));

    std::vector<std::uint8_t> size_36(36 * 16 * 256, byte);
    CHECK_NOTHROW(Image::load(size_36, "do"));

    std::vector<std::uint8_t> size_40(40 * 16 * 256, byte);
    CHECK_NOTHROW(Image::load(size_40, "do"));

    std::vector<std::uint8_t> size_34(34 * 16 * 256, byte);
    CHECK_THROWS_AS(Image::load(size_34, "do"), std::runtime_error);

    std::vector<std::uint8_t> size_41(41 * 16 * 256, byte);
    CHECK_THROWS_AS(Image::load(size_41, "do"), std::runtime_error);

    std::vector<std::uint8_t> sony_400K(400'000, byte);
    CHECK_THROWS_AS(Image::load(sony_400K, "po", Medium::Inch35), std::runtime_error);
  }
}
