// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/formats/disk_formats.h"

#include <catch2/catch_test_macros.hpp>

namespace vitrine::devices {

TEST_CASE("HxC LZ4 output sizes are bounded", "[hxc-stream][malformed]") {
  // The stream says it will unpack one byte, but names a 4 GiB output.
  const std::vector<std::uint8_t> packed{0};
  CHECK_THROWS_AS(lz4_block_decode(packed, 0xFFFFFFFFu), DiskFormatError);
}

} // namespace vitrine::devices
