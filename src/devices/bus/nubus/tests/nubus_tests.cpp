// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/bus/nubus/nubus.h"

#include <catch2/catch_test_macros.hpp>

namespace vitrine::devices {
namespace {
using Bytes = std::vector<std::uint8_t>;
} // namespace

TEST_CASE("A NuBus declaration ROM is shown on the lanes it names", "[nubus][mac]") {
  CHECK(nubus_declaration_rom(Bytes{0x11, 0x22, 0x00, 0x0f}, false) == Bytes{0x11, 0x22, 0x00, 0x0f});
  // lane 3 only
  CHECK(nubus_declaration_rom(Bytes{0x00, 0x78}, false, 0xff) ==
        Bytes{0xff, 0xff, 0xff, 0x00, 0xff, 0xff, 0xff, 0x78});
  // lanes 0 and 1
  CHECK(nubus_declaration_rom(Bytes{0x11, 0x22, 0x00, 0xc3}, false) == Bytes{0x11, 0x22, 0, 0, 0x00, 0xc3, 0, 0});
  // lane 0, inverted and backwards, as on the Macintosh II Video Card
  CHECK(nubus_declaration_rom(Bytes{0x1e, 0xff}, true) == Bytes{0x00, 0, 0, 0, 0xe1, 0, 0, 0});
  CHECK(nubus_declaration_rom(Bytes{0x00, 0x12}, false).empty());
}

TEST_CASE("NuBus accesses take their bytes from the lanes of a longword", "[nubus][mac]") {
  CHECK(nubus_lanes(0x11223344, 0, 4) == 0x11223344);
  CHECK(nubus_lanes(0x11223344, 2, 2) == 0x3344);
  CHECK(nubus_lanes(0x11223344, 1, 1) == 0x22);
  CHECK(nubus_smear(0xab, 1) == 0xabababab);
  CHECK(nubus_smear(0x1234, 2) == 0x12341234);
  Bytes memory(8);
  nubus_store(memory, 1, 0xaabbccdd, 4);
  CHECK(memory == Bytes{0, 0xaa, 0xbb, 0xcc, 0xdd, 0, 0, 0});
  CHECK(nubus_load(memory, 2, 2) == 0xbbcc);
}

} // namespace vitrine::devices
