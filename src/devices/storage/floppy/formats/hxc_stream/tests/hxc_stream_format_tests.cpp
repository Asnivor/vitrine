// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/disk_formats.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <span>
#include <stdexcept>
#include <vector>

namespace vitrine::devices {

TEST_CASE("HxC LZ4 output sizes are bounded", "[hxc-stream][malformed]") {
  // The stream says it will unpack one byte, but names a 4 GiB output.
  const std::vector<std::uint8_t> packed{0};
  CHECK_THROWS_AS(lz4_block_decode(packed, 0xFFFFFFFFu), DiskFormatError);
}

TEST_CASE("HxC LZ4 literals decode to the exact output", "[hxc-stream]") {
  // Literal length 3 uses a 0x30 token; ABC follow it.
  const std::vector<std::uint8_t> packed{0x30, 'A', 'B', 'C'};
  const auto output = lz4_block_decode(packed, 3);

  const std::vector<std::uint8_t> expected{'A', 'B', 'C'};
  CHECK(output == expected);
}

TEST_CASE("HxC LZ4 overlapping matches fill from the matched prefix", "[hxc-stream]") {
  // One literal A, then a 4-byte match with offset 1.
  const std::vector<std::uint8_t> packed{0x10, 'A', 1, 0};
  const auto output = lz4_block_decode(packed, 5);

  const std::vector<std::uint8_t> expected{'A', 'A', 'A', 'A', 'A'};
  CHECK(output == expected);
}

TEST_CASE("HxC LZ4 zero offsets are rejected", "[hxc-stream][malformed]") {
  // One literal A, followed by match offset 0 and 4-byte match length.
  const std::vector<std::uint8_t> packed{0x10, 'A', 0, 0};
  CHECK_THROWS_AS(lz4_block_decode(packed, 5), DiskFormatError);
}

TEST_CASE("HxC LZ4 offsets must not reach before the output", "[hxc-stream][malformed]") {
  // With no literal output, an offset of 1 is invalid.
  const std::vector<std::uint8_t> packed{0x00, 1, 0};
  CHECK_THROWS_AS(lz4_block_decode(packed, 4), DiskFormatError);
}

TEST_CASE("HxC LZ4 255-byte match lengths extend correctly", "[hxc-stream]") {
  // The low match nibble is 15. One 255 extension and one 4-byte match base
  // produce a match length of 274.
  const std::vector<std::uint8_t> packed{0x1F, 'A', 1, 0, 255};
  const auto output = lz4_block_decode(packed, 275);

  CHECK(output.size() == 275);
  CHECK(output.front() == 'A');
  CHECK(output.back() == 'A');
}

TEST_CASE("HxC stream damage: every short prefix is harmless or is a format error", "[hxc-stream][damage]") {
  std::vector<std::uint8_t> stream(32, 0);
  stream[0] = 'C';
  stream[1] = 'H';
  stream[2] = 'K';
  stream[3] = 'H';
  stream[4] = 32;

  for (std::size_t length = 0; length <= stream.size(); ++length) {
    const auto prefix = std::span(stream).first(length);
    if (is_hxc_stream(prefix)) {
      const auto track = decode_hxc_stream_track(prefix);
      CHECK(track == nullptr);
    } else {
      CHECK(decode_hxc_stream_track(prefix) == nullptr);
    }
  }
}

TEST_CASE("HxC stream damage: empty, FF and 00 inputs are not tracks", "[hxc-stream][damage]") {
  const std::vector<std::uint8_t> empty;
  const std::vector<std::uint8_t> all_ff(32, 0xFF);
  const std::vector<std::uint8_t> all_zero(32, 0);

  CHECK_FALSE(is_hxc_stream(empty));
  CHECK_FALSE(is_hxc_stream(all_ff));
  CHECK_FALSE(is_hxc_stream(all_zero));
  CHECK(decode_hxc_stream_track(empty) == nullptr);
  CHECK(decode_hxc_stream_track(all_ff) == nullptr);
  CHECK(decode_hxc_stream_track(all_zero) == nullptr);
}

TEST_CASE("HxC stream damage: a huge unpacked size is rejected without allocation", "[hxc-stream][damage]") {
  std::vector<std::uint8_t> stream(32, 0);
  stream[0] = 'C';
  stream[1] = 'H';
  stream[2] = 'K';
  stream[3] = 'H';
  stream[4] = 32;
  stream[12] = 1;  // block type 1
  stream[16] = 16; // payload size
  stream[20] = 0;
  stream[24] = 0xFF;
  stream[25] = 0xFF;
  stream[26] = 0xFF;
  stream[27] = 0xFF;

  CHECK(is_hxc_stream(stream));
  CHECK_THROWS_AS(decode_hxc_stream_track(stream), DiskFormatError);
}

TEST_CASE("HxC LZ4 damage: cuts during literals and matches are safe", "[hxc-stream][damage]") {
  const std::vector<std::uint8_t> packed{0x10, 'A', 1, 0, 255};
  for (std::size_t length = 0; length <= packed.size(); ++length) {
    try {
      const auto output = lz4_block_decode(std::span(packed).first(length), 5);
      CHECK(output.size() == 5);
    } catch (const DiskFormatError&) {
    } catch (const std::exception& error) {
      FAIL(error.what());
    }
  }

  try {
    const auto output = lz4_block_decode(packed, 5);
    CHECK(output.size() == 5);
  } catch (const DiskFormatError&) {
  } catch (const std::exception& error) {
    FAIL(error.what());
  }
}

TEST_CASE("HxC stream damage: a zero pulse repeat count gives no track", "[hxc-stream][damage]") {
  std::vector<std::uint8_t> stream(32, 0);
  stream[0] = 'C';
  stream[1] = 'H';
  stream[2] = 'K';
  stream[3] = 'H';
  stream[4] = 32;
  stream[12] = 2;
  stream[16] = 12;
  stream[20] = 1;
  stream[24] = 1;
  stream[28] = 0;
  stream[29] = 0;

  CHECK(is_hxc_stream(stream));
  CHECK(decode_hxc_stream_track(stream) == nullptr);
}

} // namespace vitrine::devices
