// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/mm57109/mm57109.h"

#include <catch2/catch_test_macros.hpp>

#include <initializer_list>
#include <string>

using namespace vitrine::devices;

namespace {

// Gives the chip its words one by one, as a computer does, and reads what it puts out.
class Calculator {
public:
  Calculator() {
    chip_.set_reset(true);
    chip_.set_reset(false);
    wait();
    give(Mm57109::kNoOperation); // the two words after a reset that it doesn't look at
    give(Mm57109::kAdd);
  }

  void give(int word) {
    REQUIRE(chip_.ready());
    chip_.write(static_cast<std::uint8_t>(word));
    CHECK_FALSE(chip_.ready());
    wait();
  }
  // A number such as "-1.5E-3", then the instructions.
  void enter(const std::string& number) {
    bool negative = false;
    for (const char c : number) {
      if (c == '-') {
        negative = true;
        continue;
      }
      give(c == '.' ? Mm57109::kPoint : c == 'E' ? Mm57109::kEnterExponent : c - '0');
      if (negative && c != '.') {
        give(Mm57109::kChangeSign);
        negative = false;
      }
    }
  }
  std::string calculate(std::initializer_list<const char*> numbers, std::initializer_list<int> words) {
    give(Mm57109::kMasterClear);
    for (const char* number : numbers) {
      enter(number);
      give(Mm57109::kNoOperation);
    }
    for (const int word : words) {
      give(word);
    }
    return out();
  }
  // The digits of an OUT, in hexadecimal.
  std::string out() {
    give(Mm57109::kOut);
    chip_.write(Mm57109::kOut);
    std::string digits;
    for (int cycle = 0; cycle < 2000 && !chip_.ready(); ++cycle) {
      chip_.run(1);
      if (chip_.strobed()) {
        chip_.clear_strobe();
        digits += "0123456789ABCDEF"[chip_.output()];
      }
    }
    return digits;
  }
  int wait() {
    int cycles = 0;
    while (!chip_.ready() && cycles < 200'000) {
      chip_.run(1);
      ++cycles;
    }
    return cycles;
  }
  Mm57109 chip_;
};

} // namespace

TEST_CASE("MM57109: numbers and arithmetic", "[mm57109]") {
  Calculator c;
  // sign, decimal point (B: behind the first digit) and eight digits
  CHECK(c.calculate({"123"}, {}) == "0912300000");
  CHECK(c.calculate({"-0.05"}, {}) == "8B00500000");
  CHECK(c.calculate({"1234567899"}, {}) == "0412345678"); // digits after the eighth don't count
  CHECK(c.calculate({"123", "22"}, {Mm57109::kMultiply}) == "0827060000");
  CHECK(c.calculate({"2134", "12.25"}, {Mm57109::kAdd}) == "0821462500");
  CHECK(c.calculate({"1", "3"}, {Mm57109::kDivide}) == "0B03333333");
  CHECK(c.calculate({"2", "3"}, {Mm57109::kSubtract}) == "8B10000000");
  CHECK_FALSE(c.chip_.error());

  // in scientific notation: exponent, signs, a point, digits
  CHECK(c.calculate({"-1.5E-3"}, {Mm57109::kToggleMode}) == "039B15000000");
  CHECK(c.calculate({"2", "3"}, {Mm57109::kDivide, Mm57109::kToggleMode}) == "011B66666667");
  CHECK(c.calculate({"9E60", "2E20"}, {Mm57109::kMultiply, Mm57109::kToggleMode}) == "810B18000000");
}

TEST_CASE("MM57109: the functions", "[mm57109]") {
  Calculator c;
  CHECK(c.calculate({"30"}, {Mm57109::kSine}) == "0B05000000");
  CHECK(c.calculate({"-240"}, {Mm57109::kCosine}) == "8B05000000");
  CHECK(c.calculate({"45"}, {Mm57109::kTangent}) == "0B10000000");
  CHECK(c.calculate({"1"}, {Mm57109::kInverse, Mm57109::kSine}) == "0A90000000");
  CHECK(c.calculate({"-0.5"}, {Mm57109::kInverse, Mm57109::kCosine}) == "0912000000");
  CHECK(c.calculate({"2"}, {Mm57109::kInverse, Mm57109::kTangent}) == "0A63434949");
  CHECK(c.calculate({"2"}, {Mm57109::kSquareRoot}) == "0B14142136");
  CHECK(c.calculate({"2"}, {Mm57109::kNaturalLog}) == "0B06931471"); // OUT cuts what doesn't fit
  CHECK(c.calculate({"0.001"}, {Mm57109::kLog}) == "8B30000000");
  CHECK(c.calculate({"1"}, {Mm57109::kExponential}) == "0B27182818");
  CHECK(c.calculate({"2", "10"}, {Mm57109::kPower}) == "0810240000");
  CHECK(c.calculate({"180"}, {Mm57109::kToRadians}) == "0B31415927");
  CHECK(c.calculate({"5"}, {Mm57109::kSquare, Mm57109::kReciprocal}) == "0B00400000");
  CHECK_FALSE(c.chip_.error());
}

TEST_CASE("MM57109: the stack, the memory and the tests", "[mm57109]") {
  Calculator c;
  CHECK(c.calculate({"1", "2", "3", "4"}, {Mm57109::kRoll}) == "0B30000000");
  CHECK(c.out() == "0B30000000");
  c.give(Mm57109::kPop);
  CHECK(c.out() == "0B20000000");
  CHECK(c.calculate({"7"}, {Mm57109::kMemoryStore, Mm57109::kInverse, Mm57109::kMultiply, Mm57109::kMemoryRecall}) ==
        "0A49000000");
  c.give(Mm57109::kExchangeY); // the recall pushed the 7
  CHECK(c.out() == "0B70000000");

  // after ENTER a number takes X's place
  CHECK(c.calculate({"5"}, {Mm57109::kEnter, 6, Mm57109::kAdd}) == "0A11000000");
  CHECK(c.calculate({"5"}, {Mm57109::kEnter, Mm57109::kAdd}) == "0A10000000");

  CHECK(c.calculate({"1.2345678"}, {Mm57109::kLeftShift}) == "0B23456780");
  c.give(Mm57109::kRightShift);
  CHECK(c.out() == "0B12345678");

  c.calculate({"-2"}, {Mm57109::kTestNegative, 0});
  CHECK(c.chip_.branch());
  c.calculate({"-2"}, {Mm57109::kTestFraction, 0});
  CHECK_FALSE(c.chip_.branch());
  CHECK(c.calculate({"2", "3"}, {Mm57109::kDivide, Mm57109::kSetDigitCount, 3}) == "0B066");
}

TEST_CASE("MM57109: errors and time", "[mm57109]") {
  Calculator c;
  CHECK(c.calculate({"123456789E3"}, {}).empty()); // too long for the eight digits
  CHECK(c.chip_.error());
  c.give(Mm57109::kClearError);
  CHECK_FALSE(c.chip_.error());
  for (const auto& [number, word] : std::initializer_list<std::pair<const char*, int>>{
           {"0", Mm57109::kReciprocal}, {"-1", Mm57109::kSquareRoot}, {"0", Mm57109::kLog}, {"90", Mm57109::kTangent},
           {"9000", Mm57109::kSine}, {"100", Mm57109::kTenToX}, {"5E99", Mm57109::kSquare}}) {
    INFO(number << " " << word);
    c.calculate({number}, {word});
    CHECK(c.chip_.error());
  }
  c.give(Mm57109::kMasterClear);
  CHECK_FALSE(c.chip_.error());

  // a digit that starts a number, and one more
  c.chip_.write(5);
  CHECK(c.wait() == 238 + 282);
  c.chip_.write(5);
  CHECK(c.wait() == 238);
  c.chip_.write(Mm57109::kSine);
  CHECK(c.wait() == 56200 + 1003);
}
