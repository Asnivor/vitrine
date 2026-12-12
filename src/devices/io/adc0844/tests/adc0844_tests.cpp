// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The ADC0844: the multiplexer's addresses (the data sheet's table), the 40 us conversion and INTR.

#include "devices/io/adc0844/adc0844.h"

#include <catch2/catch_test_macros.hpp>

using vitrine::devices::Adc0844;

namespace {

int convert(Adc0844& adc, std::uint8_t mux) {
  adc.write(mux);
  for (int i = 0; i < Adc0844::kConversionUs; ++i) {
    adc.tick();
  }
  REQUIRE(adc.ready());
  return adc.read();
}

} // namespace

TEST_CASE("ADC0844: single-ended inputs, 40 us a conversion, INTR", "[adc0844]") {
  Adc0844 adc;
  adc.inputs = {10, 20, 30, 40};
  adc.write(0x04);
  for (int i = 0; i < Adc0844::kConversionUs - 1; ++i) {
    adc.tick();
    CHECK_FALSE(adc.ready());
  }
  adc.tick();
  CHECK(adc.ready());
  CHECK(adc.read() == 10);
  CHECK_FALSE(adc.ready());  // reading the result takes INTR high again
  CHECK(convert(adc, 0x05) == 20);
  CHECK(convert(adc, 0x06) == 30);
  CHECK(convert(adc, 0x07) == 40);
}

TEST_CASE("ADC0844: differential and pseudo-differential addresses", "[adc0844]") {
  Adc0844 adc;
  adc.inputs = {200, 100, 50, 60};
  CHECK(convert(adc, 0x00) == 255);  // 255 - (CH2 - CH1), clamped
  CHECK(convert(adc, 0x01) == 155);  // 255 - (CH1 - CH2)
  CHECK(convert(adc, 0x0A) == 245);  // as 0x02: 255 - (CH4 - CH3)
  CHECK(convert(adc, 0x0C) == 255);  // 255 - (CH4 - CH1), clamped
  CHECK(convert(adc, 0x0E) == 245);  // 255 - (CH4 - CH3)
  CHECK(convert(adc, 0x0F) == 0);    // undefined
}

TEST_CASE("ADC0844: a new address restarts the conversion", "[adc0844]") {
  Adc0844 adc;
  adc.inputs = {1, 2, 3, 4};
  adc.write(0x04);
  for (int i = 0; i < 20; ++i) adc.tick();
  adc.write(0x07);
  for (int i = 0; i < 20; ++i) adc.tick();
  CHECK_FALSE(adc.ready());
  for (int i = 0; i < 20; ++i) adc.tick();
  CHECK(adc.ready());
  CHECK(adc.read() == 4);
}
