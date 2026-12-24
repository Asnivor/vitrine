// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/trs80/trs80_formats.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <vector>

using namespace vitrine::devices;

namespace {

using Bytes = std::vector<std::uint8_t>;

std::uint16_t crc_of(const Bytes& b, std::size_t from) {
  std::uint16_t c = 0xFFFF;
  for (std::size_t i = from; i < b.size(); ++i) {
    c = static_cast<std::uint16_t>(c ^ (b[i] << 8));
    for (int k = 0; k < 8; ++k) {
      c = static_cast<std::uint16_t>((c & 0x8000) != 0 ? (c << 1) ^ 0x1021 : c << 1);
    }
  }
  return c;
}

// A field as a DMK has it before single density's bytes are doubled: from its syncs to its sum.
Bytes field(bool mfm, int zeros, std::uint8_t mark, const Bytes& body) {
  Bytes b(static_cast<std::size_t>(zeros), 0);
  const auto from = b.size();
  if (mfm) {
    b.insert(b.end(), {0xA1, 0xA1, 0xA1});
  }
  b.push_back(mark);
  b.insert(b.end(), body.begin(), body.end());
  const auto crc = crc_of(b, from);
  b.push_back(static_cast<std::uint8_t>(crc >> 8));
  b.push_back(static_cast<std::uint8_t>(crc));
  return b;
}

struct Dump {
  Bytes track = Bytes(128, 0);
  int ids = 0;

  void put(const Bytes& b, bool mfm) {
    for (const auto x : b) {
      track.insert(track.end(), mfm ? 1 : 2, x);
    }
  }
  void sector(bool mfm, int sync, std::uint8_t r, std::uint8_t mark, std::uint8_t fill) {
    const auto id = field(mfm, mfm ? 12 : 6, 0xFE, {0, 0, r, 1});
    const auto at = track.size() + (mfm ? 15 : 12);
    track[static_cast<std::size_t>(ids * 2)] = static_cast<std::uint8_t>(at);
    track[static_cast<std::size_t>(ids * 2 + 1)] = static_cast<std::uint8_t>(at >> 8 | (mfm ? 0x80 : 0));
    ++ids;
    put(id, mfm);
    put(Bytes(mfm ? 22 : 11, mfm ? 0x4E : 0xFF), mfm);
    put(field(mfm, sync, mark, Bytes(256, fill)), mfm);
    put(Bytes(20, mfm ? 0x4E : 0xFF), mfm);
  }
};

} // namespace

TEST_CASE("TRS-80 disks: a DMK track of both densities, as it was on the disk", "[floppy][trs80]") {
  Dump dump;
  dump.put(Bytes(16, 0xFF), false);
  dump.sector(false, 6, 0, 0xFB, 0x11);
  dump.sector(false, 5, 3, 0xFA, 0x22); // some systems put down five zeros, not six
  dump.sector(true, 12, 7, 0xFB, 0x33);
  dump.sector(true, 12, 5, 0xF8, 0x44);
  dump.track.resize(0x1900, 0x4E);
  Bytes image(16, 0);
  image[1] = 1;
  image[2] = static_cast<std::uint8_t>(dump.track.size());
  image[3] = static_cast<std::uint8_t>(dump.track.size() >> 8);
  image[4] = 0x10;
  image.insert(image.end(), dump.track.begin(), dump.track.end());
  REQUIRE(is_dmk(image));
  const auto disk = load_trs80_disk(image, "a.dmk");
  const auto track = disk.track(0, 0);
  REQUIRE(track);
  WeakBitRng rng(1);
  const auto single = fm_format::decode_sectors(*track, rng);
  REQUIRE(single.size() == 2);
  CHECK(single[0].r == 0);
  CHECK(single[1].r == 3);
  CHECK(single[1].deleted);
  const auto twice = mfm_format::decode_sectors(*track, rng);
  REQUIRE(twice.size() == 2);
  CHECK(twice[0].r == 7);
  CHECK(twice[1].r == 5);
  CHECK(twice[1].deleted);
  std::uint8_t fill = 0x11;
  for (const auto* list : {&single, &twice}) {
    for (const auto& s : *list) {
      CHECK(s.id_crc_ok);
      CHECK(s.data_crc_ok);
      CHECK(s.data == Bytes(256, fill));
      fill = static_cast<std::uint8_t>(fill + 0x11);
    }
  }
}

TEST_CASE("TRS-80 disks: a DMK whose reader found its place late in the bytes before a mark", "[floppy][trs80]") {
  const auto shift_before_marks = [](Bytes& track) {
    const Bytes was = track;
    for (std::size_t i = 128 + 8; i < was.size(); ++i) {
      if (was[i] == 0xFE || was[i] == 0xFB) {
        if (was[i - 1] == 0xA1 && was[i - 3] == 0xA1) {
          track[i - 3] = 0x68;
          track[i - 4] = 0x28;
        } else if (was[i - 1] == 0 && was[i - 2] == 0 && was[i - 3] == 0) {
          track[i - 1] = track[i - 2] = 0x3F;
        }
      }
    }
  };
  Dump dump;
  dump.put(Bytes(16, 0xFF), false);
  dump.sector(false, 6, 0, 0xFB, 0x11);
  dump.sector(true, 12, 7, 0xFB, 0x33);
  dump.track.resize(0x1900, 0x4E);
  shift_before_marks(dump.track);
  Bytes image(16, 0);
  image[1] = 1;
  image[2] = static_cast<std::uint8_t>(dump.track.size());
  image[3] = static_cast<std::uint8_t>(dump.track.size() >> 8);
  image[4] = 0x10;
  image.insert(image.end(), dump.track.begin(), dump.track.end());
  const auto disk = load_trs80_disk(image, "a.dmk");
  const auto track = disk.track(0, 0);
  REQUIRE(track);
  WeakBitRng rng(1);
  const auto single = fm_format::decode_sectors(*track, rng);
  const auto twice = mfm_format::decode_sectors(*track, rng);
  REQUIRE(single.size() == 1);
  REQUIRE(twice.size() == 1);
  CHECK((single[0].id_crc_ok && single[0].data_crc_ok && single[0].data == Bytes(256, 0x11)));
  CHECK((twice[0].id_crc_ok && twice[0].data_crc_ok && twice[0].data == Bytes(256, 0x33)));
}

TEST_CASE("TRS-80 disks: a JV3's sectors are those it lists, in their order", "[floppy][trs80]") {
  Bytes image(8704, 0xFF), data;
  const std::vector<std::uint8_t> order{1, 4, 2, 5, 3};
  for (std::size_t i = 0; i < order.size(); ++i) {
    image[i * 3] = 0;
    image[i * 3 + 1] = order[i];
    image[i * 3 + 2] = order[i] == 5 ? 0x88 : order[i] == 2 ? 0xA0 : 0x80; // a bad sum; a deleted mark
    data.insert(data.end(), 256, order[i]);
  }
  image.insert(image.end(), data.begin(), data.end());
  const auto track = load_trs80_disk(image, "a.jv3").track(0, 0);
  REQUIRE(track);
  WeakBitRng rng(1);
  const auto sectors = mfm_format::decode_sectors(*track, rng);
  REQUIRE(sectors.size() == order.size());
  for (std::size_t i = 0; i < order.size(); ++i) {
    CHECK(sectors[i].r == order[i]);
    CHECK(sectors[i].data == Bytes(256, order[i]));
    CHECK(sectors[i].data_crc_ok == (order[i] != 5));
    CHECK(sectors[i].deleted == (order[i] == 2));
  }
}
