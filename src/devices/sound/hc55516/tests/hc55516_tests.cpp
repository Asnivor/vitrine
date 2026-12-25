// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/hc55516/hc55516.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>

using vitrine::devices::Hc55516;

namespace {

void send(Hc55516& codec, bool bit) {
  codec.set_clock(true, bit);
  codec.set_clock(false, bit);
}

} // namespace

TEST_CASE("HC-55516: a run of the same bit moves the output faster and faster", "[hc55516]") {
  Hc55516 codec;
  codec.reset();
  int before = codec.sample();
  int first = 0;
  int last = 0;
  for (int bit = 0; bit < 20; ++bit) {
    send(codec, false);
    last = codec.sample() - before;
    first = bit == 0 ? last : first;
    before = codec.sample();
  }
  CHECK(first > 0);
  CHECK(last > first);
  CHECK(codec.sample() < 512);
}

TEST_CASE("HC-55516: a one takes the output down", "[hc55516]") {
  Hc55516 codec;
  codec.reset();
  for (int bit = 0; bit < 10; ++bit) {
    send(codec, true);
  }
  CHECK(codec.sample() < 0);
}

TEST_CASE("HC-55516: alternate bits are silence", "[hc55516]") {
  Hc55516 codec;
  codec.reset();
  for (int bit = 0; bit < 200; ++bit) {
    send(codec, bit < 40);
  }
  for (int bit = 0; bit < 2000; ++bit) {
    send(codec, bit % 2 == 0);
  }
  CHECK(std::abs(codec.sample()) < 32);
}
