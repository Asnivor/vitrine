// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// HxC stream: synthetic CHKH chunks, LZ4 literal blocks and packed pulse intervals.

#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

using namespace vitrine::devices;

namespace {

void put_le32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
  bytes[offset] = static_cast<std::uint8_t>(value);
  bytes[offset + 1] = static_cast<std::uint8_t>(value >> 8);
  bytes[offset + 2] = static_cast<std::uint8_t>(value >> 16);
  bytes[offset + 3] = static_cast<std::uint8_t>(value >> 24);
}

void add_le32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
  bytes.resize(bytes.size() + 4);
  put_le32(bytes, bytes.size() - 4, value);
}

std::vector<std::uint8_t> lz4_literal_block(std::span<const std::uint8_t> raw) {
  std::vector<std::uint8_t> block;
  std::size_t literals = raw.size();
  if (literals < 15) {
    block.push_back(static_cast<std::uint8_t>(literals << 4));
  } else {
    block.push_back(0xF0);
    std::size_t remaining = literals - 15;
    while (remaining >= 255) {
      block.push_back(255);
      remaining -= 255;
    }
    if (remaining != 0) {
      block.push_back(static_cast<std::uint8_t>(remaining));
    }
  }
  block.insert(block.end(), raw.begin(), raw.end());
  return block;
}

std::vector<std::uint8_t> encode_pulses(const std::vector<std::int64_t>& pulse_ticks) {
  std::vector<std::uint8_t> raw;
  for (const std::int64_t tick : pulse_ticks) {
    if (tick < 128) {
      raw.push_back(static_cast<std::uint8_t>(tick));
    } else if (tick < (1 << 14)) {
      raw.push_back(static_cast<std::uint8_t>(0x80 | ((tick >> 8) & 0x3F)));
      raw.push_back(static_cast<std::uint8_t>(tick));
    } else if (tick < (1 << 21)) {
      raw.push_back(static_cast<std::uint8_t>(0xC0 | ((tick >> 16) & 0x1F)));
      raw.push_back(static_cast<std::uint8_t>(tick >> 8));
      raw.push_back(static_cast<std::uint8_t>(tick));
    } else {
      raw.push_back(static_cast<std::uint8_t>(0xE0 | ((tick >> 24) & 0x0F)));
      raw.push_back(static_cast<std::uint8_t>(tick >> 16));
      raw.push_back(static_cast<std::uint8_t>(tick >> 8));
      raw.push_back(static_cast<std::uint8_t>(tick));
    }
  }
  return raw;
}

std::vector<std::uint8_t> make_hxc_stream(const MfmTrack& source) {
  std::vector<std::int64_t> pulse_ticks;
  int previous = -1;
  for (int i = 0; i < source.cell_count(); ++i) {
    if (source.cell(i)) {
      pulse_ticks.push_back(static_cast<std::int64_t>((i - previous) * 100));
      previous = i;
    }
  }
  const auto pulse_raw = encode_pulses(pulse_ticks);
  const auto pulse_block = lz4_literal_block(pulse_raw);

  std::vector<std::uint8_t> chunk;
  chunk.insert(chunk.end(), {'C', 'H', 'K', 'H'});
  chunk.resize(12);
  put_le32(chunk, 8, 0);

  const std::string_view metadata = "sample_rate_hz 50000000";
  chunk.resize(chunk.size() + 8);
  put_le32(chunk, 12, 0);
  put_le32(chunk, 16, static_cast<std::uint32_t>(metadata.size()));
  chunk.insert(chunk.end(), metadata.begin(), metadata.end());

  const std::size_t pulse_header = chunk.size();
  chunk.resize(pulse_header + 20);
  put_le32(chunk, pulse_header, 2);
  put_le32(chunk, pulse_header + 4, static_cast<std::uint32_t>(12 + pulse_block.size()));
  put_le32(chunk, pulse_header + 8, static_cast<std::uint32_t>(pulse_block.size()));
  put_le32(chunk, pulse_header + 12, static_cast<std::uint32_t>(pulse_raw.size()));
  put_le32(chunk, pulse_header + 16, static_cast<std::uint32_t>(pulse_ticks.size()));
  chunk.insert(chunk.end(), pulse_block.begin(), pulse_block.end());

  chunk.resize(chunk.size() + 4);
  put_le32(chunk, 4, static_cast<std::uint32_t>(chunk.size()));
  put_le32(chunk, chunk.size() - 4, 0);
  return chunk;
}

std::vector<std::uint8_t> make_hxc_revolutions(const MfmTrack& first, const MfmTrack& second) {
  std::vector<std::int64_t> pulse_ticks;
  std::int64_t first_ticks = 0;
  std::int64_t all_ticks = 0;
  const auto add_revolution = [&](const MfmTrack& source, bool add_to_first) {
    int previous = -1;
    for (int i = 0; i < source.cell_count(); ++i) {
      if (source.cell(i)) {
        const std::int64_t pulse = static_cast<std::int64_t>((i - previous) * 100);
        pulse_ticks.push_back(pulse);
        all_ticks += pulse;
        if (add_to_first) {
          first_ticks += pulse;
        }
        previous = i;
      }
    }
  };
  add_revolution(first, true);
  add_revolution(second, false);

  // the index at the start, between the two and at the end
  std::vector<std::uint16_t> io(static_cast<std::size_t>(all_ticks / 16) + 1);
  io[0] = 1;
  io[static_cast<std::size_t>(first_ticks / 16)] = 1;
  io.back() = 1;
  std::vector<std::uint8_t> io_raw;
  for (const std::uint16_t word : io) {
    io_raw.push_back(static_cast<std::uint8_t>(word));
    io_raw.push_back(static_cast<std::uint8_t>(word >> 8));
  }
  const auto io_block = lz4_literal_block(io_raw);
  const auto pulse_raw = encode_pulses(pulse_ticks);
  const auto pulse_block = lz4_literal_block(pulse_raw);

  std::vector<std::uint8_t> chunk;
  chunk.insert(chunk.end(), {'C', 'H', 'K', 'H'});
  chunk.resize(12);
  put_le32(chunk, 8, 0);

  const std::string_view metadata = "sample_rate_hz 50000000";
  chunk.resize(chunk.size() + 8);
  put_le32(chunk, 12, 0);
  put_le32(chunk, 16, static_cast<std::uint32_t>(metadata.size()));
  chunk.insert(chunk.end(), metadata.begin(), metadata.end());

  const std::size_t io_header = chunk.size();
  chunk.resize(io_header + 16);
  put_le32(chunk, io_header, 1);
  put_le32(chunk, io_header + 4, static_cast<std::uint32_t>(8 + io_block.size()));
  put_le32(chunk, io_header + 8, static_cast<std::uint32_t>(io_block.size()));
  put_le32(chunk, io_header + 12, static_cast<std::uint32_t>(io_raw.size()));
  chunk.insert(chunk.end(), io_block.begin(), io_block.end());

  const std::size_t pulse_header = chunk.size();
  chunk.resize(pulse_header + 20);
  put_le32(chunk, pulse_header, 2);
  put_le32(chunk, pulse_header + 4, static_cast<std::uint32_t>(12 + pulse_block.size()));
  put_le32(chunk, pulse_header + 8, static_cast<std::uint32_t>(pulse_block.size()));
  put_le32(chunk, pulse_header + 12, static_cast<std::uint32_t>(pulse_raw.size()));
  put_le32(chunk, pulse_header + 16, static_cast<std::uint32_t>(pulse_ticks.size()));
  chunk.insert(chunk.end(), pulse_block.begin(), pulse_block.end());

  chunk.resize(chunk.size() + 4);
  put_le32(chunk, 4, static_cast<std::uint32_t>(chunk.size()));
  put_le32(chunk, chunk.size() - 4, 0);
  return chunk;
}

} // namespace

TEST_CASE("HxC stream: a packed one-sector track decodes with good CRC", "[hxcstream]") {
  TrackSector sector;
  sector.c = 2;
  sector.h = 0;
  sector.r = 1;
  sector.n = 2;
  sector.data.resize(512);
  for (std::size_t i = 0; i < sector.data.size(); ++i) {
    sector.data[i] = static_cast<std::uint8_t>(0x40 + i);
  }
  const auto source = mfm_format::build_standard_track({sector}, 35);
  const auto stream = make_hxc_stream(*source);

  REQUIRE(is_hxc_stream(stream));
  const auto decoded = decode_hxc_stream_track(stream);
  REQUIRE(decoded);
  CHECK(decoded->cell_count() > 1000);

  WeakBitRng rng;
  const auto sectors = mfm_format::decode_sectors(*decoded, rng);
  const auto found = std::find_if(sectors.begin(), sectors.end(), [](const DecodedSector& s) {
    return s.c == 2 && s.h == 0 && s.r == 1 && s.n == 2;
  });
  REQUIRE(found != sectors.end());
  CHECK(found->id_crc_ok);
  CHECK(found->data_crc_ok);
  CHECK(found->data.size() == 512);
}

TEST_CASE("HxC stream: several revolutions mark differing bad-sector bytes weak", "[hxcstream]") {
  std::vector<TrackSector> sectors;
  for (int i = 0; i < 9; ++i) {
    TrackSector sector;
    sector.c = 2;
    sector.h = 0;
    sector.r = static_cast<std::uint8_t>(i + 1);
    sector.n = 2;
    sector.data.resize(512, static_cast<std::uint8_t>(0x40 + i));
    sectors.push_back(std::move(sector));
  }
  sectors[1].data_crc_error = true;
  const auto first = mfm_format::build_standard_track(sectors, 35);

  sectors[1].data[0] ^= 0xFF;
  sectors[1].data[1] = 0;
  const auto second = mfm_format::build_standard_track(sectors, 35);

  const auto stream = make_hxc_revolutions(*first, *second);
  REQUIRE(is_hxc_stream(stream));
  const auto decoded = decode_hxc_stream_track(stream);
  REQUIRE(decoded);

  int weak = 0;
  for (int i = 0; i < decoded->cell_count(); ++i) {
    weak += decoded->weak(i) ? 1 : 0;
  }
  CHECK(weak > 0);
  CHECK(weak <= 512);

  WeakBitRng rng;
  int good = 0;
  for (const auto& sector : mfm_format::decode_sectors(*decoded, rng)) {
    good += sector.id_crc_ok && sector.data_crc_ok ? 1 : 0;
  }
  CHECK(good == 8);
}

TEST_CASE("HxC stream: bad signature and truncated streams are rejected", "[hxcstream]") {
  std::vector<std::uint8_t> bad(16, 0);
  CHECK_FALSE(is_hxc_stream(bad));

  std::vector<std::uint8_t> truncated(16, 0);
  truncated[0] = 'C';
  truncated[1] = 'H';
  truncated[2] = 'K';
  truncated[3] = 'H';
  put_le32(truncated, 4, 100);
  put_le32(truncated, 8, 0);
  CHECK(is_hxc_stream(truncated));
  CHECK(decode_hxc_stream_track(truncated) == nullptr);
}
