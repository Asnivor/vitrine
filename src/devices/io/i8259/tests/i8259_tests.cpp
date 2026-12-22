// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/i8259/i8259.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

namespace {

// As the PC's BIOS sets it up: edge triggered, one chip, vectors from 08h.
I8259 single(std::uint8_t word1 = 0x13, std::uint8_t word4 = 0x09) {
  I8259 pic;
  pic.write(0, word1);
  pic.write(1, 0x08);
  pic.write(1, word4);
  return pic;
}

std::uint8_t acknowledge(I8259& pic) {
  (void)pic.inta();
  return pic.inta();
}

} // namespace

TEST_CASE("8259: priorities, nesting and end of interrupt", "[devices][i8259]") {
  I8259 pic = single();
  CHECK_FALSE(pic.interrupt());
  pic.set_request(5, true);
  REQUIRE(pic.interrupt());
  CHECK(acknowledge(pic) == 0x0D);
  CHECK_FALSE(pic.interrupt());

  pic.set_request(6, true); // lower: waits
  CHECK_FALSE(pic.interrupt());
  pic.set_request(1, true); // higher: nests
  REQUIRE(pic.interrupt());
  CHECK(acknowledge(pic) == 0x09);
  CHECK(pic.in_service() == 0x22);

  pic.write(0, 0x20); // ends 1, the highest
  CHECK(pic.in_service() == 0x20);
  CHECK_FALSE(pic.interrupt());
  pic.write(0, 0x65); // ends 5 by name
  REQUIRE(pic.interrupt());
  CHECK(acknowledge(pic) == 0x0E);
}

TEST_CASE("8259: an edge is served once, a level for as long as it lasts", "[devices][i8259]") {
  I8259 edge = single();
  edge.set_request(3, true);
  CHECK(acknowledge(edge) == 0x0B);
  edge.write(0, 0x20);
  CHECK_FALSE(edge.interrupt()); // still high, but no new edge
  edge.set_request(3, false);
  edge.set_request(3, true);
  CHECK(edge.interrupt());

  I8259 level = single(0x1B);
  level.set_request(3, true);
  CHECK(acknowledge(level) == 0x0B);
  level.write(0, 0x20);
  CHECK(level.interrupt());
}

TEST_CASE("8259: a request that goes away gives IR7, not in service", "[devices][i8259]") {
  I8259 pic = single();
  pic.set_request(2, true);
  REQUIRE(pic.interrupt());
  pic.set_request(2, false);
  CHECK_FALSE(pic.interrupt());
  CHECK(acknowledge(pic) == 0x0F);
  CHECK(pic.in_service() == 0);
}

TEST_CASE("8259: the mask and the registers read back", "[devices][i8259]") {
  I8259 pic = single();
  pic.write(1, 0xFE);
  CHECK(pic.read(1) == 0xFE);
  pic.set_request(4, true);
  CHECK_FALSE(pic.interrupt());
  CHECK(pic.read(0) == 0x10); // the request register shows masked requests
  pic.write(1, 0x00);
  CHECK(acknowledge(pic) == 0x0C);
  CHECK(pic.read(0) == 0x00);
  pic.write(0, 0x0B);
  CHECK(pic.read(0) == 0x10); // in service
  pic.write(0, 0x0A);
  CHECK(pic.read(0) == 0x00);
}

TEST_CASE("8259: rotation and special mask mode", "[devices][i8259]") {
  I8259 pic = single();
  pic.write(0, 0xC2); // IR2 lowest, so IR3 first
  pic.set_request(0, true);
  pic.set_request(3, true);
  CHECK(acknowledge(pic) == 0x0B);
  pic.write(0, 0xA0); // rotate on EOI: IR3 is now last
  CHECK(pic.in_service() == 0);
  pic.set_request(3, false);
  pic.set_request(3, true);
  CHECK(acknowledge(pic) == 0x08);
  pic.write(0, 0x20);

  I8259 special = single();
  special.set_request(1, true);
  CHECK(acknowledge(special) == 0x09);
  special.set_request(6, true);
  CHECK_FALSE(special.interrupt());
  special.write(1, 0x02);
  special.write(0, 0x68); // special mask mode: masked IR1 no longer blocks
  CHECK(special.interrupt());
  CHECK(acknowledge(special) == 0x0E);
  special.write(0, 0x20); // ends 6, not the masked 1
  CHECK(special.in_service() == 0x02);
}

TEST_CASE("8259: automatic end of interrupt and polling", "[devices][i8259]") {
  I8259 automatic = single(0x13, 0x03);
  automatic.set_request(4, true);
  CHECK(acknowledge(automatic) == 0x0C);
  CHECK(automatic.in_service() == 0);

  I8259 polled = single();
  polled.write(0, 0x0C);
  CHECK(polled.read(0) == 0x07);
  polled.set_request(5, true);
  polled.write(0, 0x0C);
  CHECK(polled.read(0) == 0x85);
  CHECK(polled.in_service() == 0x20);
}

TEST_CASE("8259: the AT's cascade", "[devices][i8259]") {
  I8259 master;
  I8259 slave(false);
  master.write(0, 0x11);
  master.write(1, 0x08);
  master.write(1, 0x04);
  master.write(1, 0x01);
  slave.write(0, 0x11);
  slave.write(1, 0x70);
  slave.write(1, 0x02);
  slave.write(1, 0x01);
  const auto acknowledge_both = [&] {
    std::uint8_t value = 0;
    for (int pulse = 0; pulse < 2; ++pulse) {
      value = master.inta();
      if (master.cascade() == 2) {
        value = slave.inta();
      }
      master.set_request(2, slave.interrupt());
    }
    return value;
  };
  slave.set_request(0, true);
  master.set_request(2, slave.interrupt());
  REQUIRE(master.interrupt());
  CHECK(acknowledge_both() == 0x70);
  CHECK(master.in_service() == 0x04);
  CHECK(slave.in_service() == 0x01);

  slave.set_request(6, true); // lower than the clock in service
  master.set_request(2, slave.interrupt());
  CHECK_FALSE(master.interrupt());
  slave.write(0, 0x20);
  master.write(0, 0x20);
  master.set_request(2, slave.interrupt());
  REQUIRE(master.interrupt());
  CHECK(acknowledge_both() == 0x76);
}

TEST_CASE("8259: the 8080's CALL", "[devices][i8259]") {
  I8259 pic;
  pic.write(0, 0x12 | 0x40); // eight bytes apart, A7-A6 = 01
  pic.write(1, 0x20);
  pic.set_request(3, true);
  CHECK(pic.inta() == 0xCD);
  CHECK(pic.inta() == 0x58);
  CHECK(pic.inta() == 0x20);
}

TEST_CASE("8259: savestates", "[devices][i8259]") {
  I8259 pic = single();
  pic.set_request(5, true);
  (void)pic.inta();
  std::vector<std::byte> state;
  auto writer = emu::StateArchive::writer(state);
  pic.sync_state(writer);
  I8259 copy;
  auto reader = emu::StateArchive::reader(state);
  copy.sync_state(reader);
  CHECK(copy.inta() == 0x0D);
  CHECK(copy.in_service() == 0x20);
}

} // namespace vitrine::devices
