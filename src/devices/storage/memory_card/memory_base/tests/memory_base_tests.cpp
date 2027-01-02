// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/memory_card/memory_base/memory_base.h"

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <vector>

using vitrine::devices::MemoryBase;

namespace {

struct Console {
  std::unique_ptr<MemoryBase> base = std::make_unique<MemoryBase>();

  unsigned send(bool bit) {
    base->write(false, bit);
    base->write(true, bit);
    const unsigned lines = base->answers() ? base->lines() : 15;
    base->write(false, bit);
    return lines;
  }
  void send(unsigned value, int bits) {
    for (int i = 0; i < bits; ++i) {
      send((value >> i & 1) != 0);
    }
  }
  bool call() {
    send(0xA8, 8);
    const unsigned first = send(false);
    return first == 0 && send(true) == 4;
  }
  void request(bool read, unsigned unit, unsigned bytes, unsigned bits) {
    REQUIRE(call());
    send(read);
    send(unit, 10);
    send(bits, 3);
    send(bytes, 17);
  }
  void store(unsigned unit, const std::vector<std::uint8_t>& data, unsigned bits = 0) {
    request(false, unit, static_cast<unsigned>(data.size()) - (bits != 0 ? 1 : 0), bits);
    for (std::size_t i = 0; i < data.size(); ++i) {
      send(data[i], bits != 0 && i + 1 == data.size() ? static_cast<int>(bits) : 8);
    }
    send(0, 5);
    CHECK_FALSE(base->answers());
  }
  std::vector<std::uint8_t> fetch(unsigned unit, unsigned bytes) {
    request(true, unit, bytes, 0);
    std::vector<std::uint8_t> data(bytes);
    for (auto& byte : data) {
      for (int i = 0; i < 8; ++i) {
        byte = static_cast<std::uint8_t>(byte | (send(false) & 1) << i);
      }
    }
    send(0, 3);
    CHECK_FALSE(base->answers());
    return data;
  }
};

} // namespace

TEST_CASE("The Memory Base 128 keeps what it is sent, and answers only when it is called", "[memorybase]") {
  Console console;
  for (const unsigned value : {0x00U, 0xFFU, 0x54U, 0xA9U}) { // what reading a controller may look like
    console.send(value, 8);
    CHECK_FALSE(console.base->answers());
  }
  console.store(0, {0x12, 0x34, 0x56});
  console.store(1023, {0x9A, 0xBC});
  CHECK(console.fetch(0, 3) == std::vector<std::uint8_t>{0x12, 0x34, 0x56});
  CHECK(console.fetch(1023, 2) == std::vector<std::uint8_t>{0x9A, 0xBC});
  CHECK(console.base->memory()[1] == 0x34);
  CHECK(console.base->memory()[1023 * 128] == 0x9A);
}

TEST_CASE("The Memory Base 128 writes part of a byte and leaves the rest of it", "[memorybase]") {
  Console console;
  console.store(2, {0xFF, 0xFF});
  console.store(2, {0x00, 0x00}, 3);
  CHECK(console.fetch(2, 2) == std::vector<std::uint8_t>{0x00, 0xF8});
}
