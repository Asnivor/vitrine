// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/barcode/barcode.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>

using vitrine::devices::Barcode;
using vitrine::devices::BarcodeBattlerLine;

namespace {

std::string bars(std::string_view digits) {
  const auto code = Barcode::from_digits(digits);
  std::string out;
  for (int place = 0; code && place < code->width(); ++place) {
    out += code->dark(place) ? '1' : '0';
  }
  return out;
}

std::string whole(std::string_view digits) {
  const auto code = Barcode::from_digits(digits);
  return code ? std::string(code->digits()) : std::string("none");
}

} // namespace

TEST_CASE("Barcode: the last digit is a check sum", "[barcode]") {
  CHECK(whole("4006381333931") == "4006381333931");
  CHECK(whole("4006381333935") == "4006381333931");
  CHECK(whole("400638133393") == "4006381333931");
  CHECK(whole("73513537") == "73513537");
  CHECK(whole("7351353") == "73513537");
  CHECK(whole("036000291452") == "0036000291452"); // UPC-A
  CHECK(whole("123") == "none");
  CHECK(whole("12345678901234") == "none");
  CHECK(whole("400638133393x") == "none");
}

TEST_CASE("Barcode: the bars", "[barcode]") {
  // The example of the standard, and of every text on it: 4 003994 155486.
  CHECK(bars("4003994155486") == "101"
                                 "0001101"
                                 "0100111"
                                 "0111101"
                                 "0001011"
                                 "0010111"
                                 "0011101"
                                 "01010"
                                 "1100110"
                                 "1001110"
                                 "1001110"
                                 "1011100"
                                 "1001000"
                                 "1010000"
                                 "101");
  CHECK(bars("73513537") == "101"
                            "0111011"
                            "0111101"
                            "0110001"
                            "0011001"
                            "01010"
                            "1000010"
                            "1001110"
                            "1000010"
                            "1000100"
                            "101");
}

TEST_CASE("Barcode Battler: the letters on its lead", "[barcode]") {
  BarcodeBattlerLine line;
  CHECK_FALSE(line.active(0, 10));
  line.send(*Barcode::from_digits("73513537"), 1000);
  CHECK(line.letters() == "     73513537EPOCH\r\n");
  std::string got;
  for (int letter = 0; letter < 20; ++letter) {
    const auto active = [&](int bit) { return line.active(1000 + (letter * 10 + bit) * 10 + 5, 10); };
    CHECK(active(0));
    CHECK_FALSE(active(9));
    int value = 0;
    for (int bit = 0; bit < 8; ++bit) {
      value |= active(1 + bit) ? 0 : 1 << bit;
    }
    got += static_cast<char>(value);
  }
  CHECK(got == line.letters());
  CHECK_FALSE(line.active(1000 + 2000, 10));
}
