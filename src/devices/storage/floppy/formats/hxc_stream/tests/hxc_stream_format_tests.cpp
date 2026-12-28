// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/disk_formats.h"

#include <catch2/catch_test_macros.hpp>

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

} // namespace vitrine::devices
