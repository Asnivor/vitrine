// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/microdrive/microdrive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <numeric>
#include <sstream>

using namespace vitrine;
using devices::MicrodriveChain;
using devices::MicrodriveTape;

namespace {

constexpr std::size_t kSector = 686;

std::uint16_t checksum(const std::uint8_t* bytes, std::size_t count) {
  return static_cast<std::uint16_t>(std::accumulate(bytes, bytes + count, 0x0f0f));
}

// A QLAY image with `count` good sectors, numbered downwards.
std::vector<std::uint8_t> qlay(int count) {
  std::vector<std::uint8_t> image(255 * kSector);
  for (int i = 0; i < 255; ++i) {
    auto* s = image.data() + static_cast<std::size_t>(i) * kSector;
    std::fill_n(s + 566, 120, std::uint8_t{0x5a});
    if (i >= count) {
      continue;
    }
    for (const int sync : {10, 38, 50}) {
      s[sync] = s[sync + 1] = 0xff;
    }
    s[12] = 0xff;
    s[13] = static_cast<std::uint8_t>((count - i) % count);
    std::copy_n("TESTTAPE  ", 10, s + 14);
    s[24] = 0x12;
    s[25] = 0x34;
    s[40] = static_cast<std::uint8_t>(i & 3);
    s[41] = static_cast<std::uint8_t>(i);
    for (int b = 0; b < 512; ++b) {
      s[52 + b] = static_cast<std::uint8_t>(b * 7 + i);
    }
    const auto put = [&](int at, int length) {
      const auto sum = checksum(s + at, static_cast<std::size_t>(length));
      s[at + length] = static_cast<std::uint8_t>(sum);
      s[at + length + 1] = static_cast<std::uint8_t>(sum >> 8);
    };
    put(12, 14);
    put(40, 2);
    put(52, 512);
  }
  return image;
}

void select(MicrodriveChain& chain, int drive) {
  for (int i = 0; i <= drive; ++i) {
    chain.set_select_data(i == 0);
    chain.set_select_clock(true);
    chain.set_select_clock(false);
  }
}

} // namespace

TEST_CASE("Microdrive: a QLAY image survives the trip through the tape", "[ql][microdrive]") {
  const auto image = qlay(200);
  const MicrodriveTape tape(image);
  CHECK(tape.image() == image);
  CHECK(tape.name() == "TESTTAPE");
  CHECK_FALSE(tape.written());
}

TEST_CASE("Microdrive: MDI and Mdump images make the same tape", "[ql][microdrive]") {
  const auto image = qlay(255);
  const MicrodriveTape tape(image);

  std::vector<std::uint8_t> mdi(255 * 534);
  std::vector<std::uint8_t> dump(46 + 255 * 528);
  std::copy_n("Mdv*Dump", 8, dump.begin());
  dump[11] = 34;
  dump[15] = 46;
  dump[16] = 2;
  dump[17] = 0x10;
  dump[18] = 255;
  for (int i = 0; i < 255; ++i) {
    const auto* s = image.data() + static_cast<std::size_t>(i) * kSector;
    auto* m = mdi.data() + s[13] * 534;
    std::copy_n(s + 12, 16, m);
    std::copy_n(s + 40, 4, m + 16);
    std::copy_n(s + 52, 514, m + 20);
    auto* d = dump.data() + 46 + i * 528;
    std::copy_n(s + 12, 14, d);
    std::copy_n(s + 40, 2, d + 14);
    std::copy_n(s + 52, 512, d + 16);
  }
  CHECK(MicrodriveTape(mdi).image() == image);
  CHECK(MicrodriveTape(dump).image() == image);

  dump.resize(dump.size() - 1);
  CHECK_THROWS_AS(MicrodriveTape(dump), std::runtime_error);
  CHECK_THROWS_AS(MicrodriveTape(std::vector<std::uint8_t>(1000)), std::runtime_error);
}

TEST_CASE("Microdrive: only the drive holding the select bit turns", "[ql][microdrive]") {
  MicrodriveChain chain;
  chain.tapes[0] = std::make_shared<MicrodriveTape>(qlay(10));
  chain.tapes[1] = std::make_shared<MicrodriveTape>(qlay(10));
  select(chain, 1);
  CHECK_FALSE(chain.running(0));
  CHECK(chain.running(1));
  for (int i = 0; i < 80; ++i) {
    chain.tick(0);
  }
  CHECK(chain.position(0) == 0);
  CHECK(chain.position(1) == 10);
  // The pair at position 5 is the sync: both tracks read ones for eight bits, then the header.
  const auto& sync = chain.tapes[1]->at(5);
  CHECK(sync.left == 0xff);
  CHECK(sync.right == 0xff);
  // The longest tape is 255 sectors of 378 pairs of 80 us.
  CHECK(MicrodriveTape::kLongest * 8 * 10 / 1000 == 7711);
}

TEST_CASE("Microdrive: gaps, reading and writing", "[ql][microdrive]") {
  MicrodriveChain chain;
  chain.tapes[0] = std::make_shared<MicrodriveTape>(qlay(10));
  select(chain, 0);
  int left = 0;
  for (int i = 0; i < 6 * 8; ++i) {
    const auto bit = chain.tick(0);
    REQUIRE_FALSE(bit.gap);
    left = ((left << 1) | (bit.left ? 1 : 0)) & 0xff;
  }
  CHECK(left == 0xff);
  for (int i = 0; i < 8 * 8; ++i) {
    chain.tick(0);
  }
  CHECK(chain.tick(0).gap); // the gap after the header

  for (int i = 0; i < 7; ++i) {
    chain.tick(0);
  }
  const int at = chain.position(0);
  chain.set_write(true);
  chain.set_erase(true);
  CHECK(chain.wants_pair());
  for (int i = 0; i < 8; ++i) {
    chain.tick(0xa55a);
  }
  chain.set_write(false);
  CHECK(chain.tapes[0]->at(at).left == 0xa5);
  CHECK(chain.tapes[0]->at(at).right == 0x5a);
  CHECK(chain.tapes[0]->at(at).recorded == 1);
  CHECK(chain.tapes[0]->written());

  // Without its tab a cartridge can't be written.
  chain.tapes[0] = std::make_shared<MicrodriveTape>(qlay(10));
  chain.tapes[0]->write_protected = true;
  chain.set_write(true);
  for (int i = 0; i < 80; ++i) {
    chain.tick(0xa55a);
  }
  CHECK_FALSE(chain.tapes[0]->written());
}

TEST_CASE("Microdrive: a cartridge with fewer sectors is a shorter loop", "[ql][microdrive]") {
  CHECK(MicrodriveTape(qlay(200)).pairs() == 200 * MicrodriveTape::kSectorPairs);
  CHECK(MicrodriveTape(qlay(0)).pairs() == MicrodriveTape::kLongest); // a blank one
}

TEST_CASE("Microdrive: checksums left behind by PC tools are put right, others are kept", "[ql][microdrive]") {
  const auto good = qlay(20);
  auto stale = good;
  auto damaged = good;
  // Sector 3's block still has the sum of an unused sector's.
  stale[3 * kSector + 42] = 0x0c;
  stale[3 * kSector + 43] = 0x10;
  // The cartridge was renamed: every header's sum is off by the same amount.
  for (std::size_t i = 0; i < 20; ++i) {
    stale[i * kSector + 26] = static_cast<std::uint8_t>(stale[i * kSector + 26] + 7);
  }
  CHECK(MicrodriveTape(stale).image() == good);
  damaged[3 * kSector + 26] ^= 0x40;
  damaged[4 * kSector + 42] ^= 0x40;
  damaged[5 * kSector + 564] ^= 0x40;
  CHECK(MicrodriveTape(damaged).image() == damaged);
}

TEST_CASE("Microdrive: a sector that was never formatted doesn't take the place of the one before it",
          "[ql][microdrive]") {
  // Real cartridges' images have them: syncs, and a header and a block of zeros. The last good sector was overwritten
  // by the empty block when the tape was written back.
  auto image = qlay(200);
  const auto good = std::vector(image.begin() + 99 * kSector, image.begin() + 100 * kSector);
  for (std::size_t i = 100; i < 104; ++i) {
    auto* s = image.data() + i * kSector;
    std::fill_n(s, 566, std::uint8_t{0});
    for (const int sync : {10, 38, 50}) {
      s[sync] = s[sync + 1] = 0xff;
    }
  }
  const auto back = MicrodriveTape(image).image();
  CHECK(std::equal(good.begin(), good.end(), back.begin() + 99 * kSector));
  // the next good one follows
  CHECK(std::equal(image.begin() + 104 * kSector, image.begin() + 105 * kSector, back.begin() + 100 * kSector));
}
