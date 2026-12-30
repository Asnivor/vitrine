// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/mm57109/mm57109.h"

#include <algorithm>
#include <cstddef>
#include <span>
#include <utility>

namespace vitrine::devices {
namespace {

using mm57109::Decimal;

// After a reset, figure 6: two words that it doesn't look at, then what MCLR does.
constexpr int kFirstReady = 17;
constexpr int kSecondReady = 8;
constexpr int kInitialisation = 734;
constexpr int kStartEntry = 282;
constexpr int kStartEntryAfterEnter = 67;
constexpr int kEndEntry = 1003;
constexpr int kLargestExponent = 99;
constexpr int kExponentSpan = 100;

// Table V, in cycles: the averages where it has them, since the time depends on the numbers.
constexpr std::array<std::int32_t, 64> kTimes = {
    238,  238,   238,  238,  238,  238,   238,   238,  238,   238,   152,   151, 166,  1312, 284,  134,  //
    208,  278,   197,  277,  191,  186,   583,   395,  163,   2314,  2314,  812, 839,  1385, 168,  173,  //
    166,  552,   157,  905,  56200, 56200, 35000, 163, 185,   163,   185,   163, 9600, 9600, 448,  734,  //
    652,  30800, 27400, 3000, 7000, 24800, 30700, 4500, 55400, 2200, 2200, 3200, 7800, 130,  130,  122};
constexpr int kInverseSine = 54000;
constexpr int kInverseTangent = 30200;
constexpr int kMemoryAdd = 1700;
constexpr int kMemoryMultiply = 2700;
constexpr int kMemoryDivide = 7300;

// OUT's 583 cycles are its two words' and twelve digits'.
constexpr int kOutFirstWord = 122;
constexpr int kOutDigit = 38;

bool two_words(std::uint8_t word) {
  return (word >= Mm57109::kTestCondition && word <= Mm57109::kDecrementBranch) || word == Mm57109::kInverse;
}

const Decimal kOne = Decimal::of(1);

} // namespace

bool Mm57109::Number::zero() const {
  return std::ranges::all_of(digits, [](std::uint8_t digit) { return digit == 0; });
}

Decimal Mm57109::Number::value() const {
  std::uint64_t mantissa = 0;
  for (const std::uint8_t digit : digits) {
    mantissa = mantissa * 10 + digit;
  }
  Decimal value = Decimal::of(mantissa, exponent - (kDigits - 1));
  return negative ? -value : value;
}

void Mm57109::set_reset(bool level) {
  if (level && !reset_) {
    *this = Mm57109{};
  } else if (!level && reset_) {
    busy_ = kFirstReady;
    idle_words_ = 2;
  }
  reset_ = level;
}

void Mm57109::write(std::uint8_t word) {
  word_ = word & 0x3F;
  pending_ = true;
}

void Mm57109::run(int cycles) {
  while (!reset_) {
    if (waiting_) {
      if (!pending_) {
        return;
      }
      waiting_ = false;
      pending_ = false;
      take(word_);
    }
    const int step = std::min(cycles, busy_);
    busy_ -= step;
    cycles -= step;
    if (busy_ > 0) {
      return;
    }
    if (out_next_ < out_count_) {
      output_ = out_[static_cast<std::size_t>(out_next_)];
      strobe_ = true;
      busy_ = kOutDigit;
      ++out_next_;
      continue;
    }
    if (out_count_ > 0) {
      out_count_ = 0;
      output_ = 0;
    }
    waiting_ = true;
  }
}

void Mm57109::take(std::uint8_t word) {
  if (idle_words_ > 0) {
    --idle_words_;
    busy_ = idle_words_ > 0 ? kSecondReady : kInitialisation;
    return;
  }
  if (first_ != 0) {
    const std::uint8_t first = std::exchange(first_, std::uint8_t{0});
    second_word(first, word);
    return;
  }
  busy_ = kTimes[word];
  if (word > kHalt && entering_) {
    end_entry();
    busy_ += kEndEntry;
  }
  if (two_words(word)) {
    first_ = word;
    busy_ = word == kOut ? kOutFirstWord : busy_ - kTimes[kNoOperation] / 2;
    pushed_ = pushed_ && word == kIn;
    return;
  }
  execute(word);
  pushed_ = word == kEnter;
}

void Mm57109::second_word(std::uint8_t first, std::uint8_t word) {
  busy_ = kTimes[kNoOperation] / 2;
  Number& x = registers_[kX];
  switch (first) {
  case kTestCondition:
    branch_ = (word & 0x20) != 0; // JC shares I6
    break;
  case kTestZero:
    branch_ = x.zero();
    break;
  case kTestNegative:
    branch_ = x.negative;
    break;
  case kTestFraction:
    branch_ = x.exponent < 0 || x.zero();
    break;
  case kTestError:
    branch_ = error_;
    break;
  case kJump:
    branch_ = true;
    break;
  case kOut:
    start_output();
    break;
  case kIn: { // each digit from the lines, which a bus's latch holds as they are
    if (!std::exchange(pushed_, false)) {
      push();
    }
    const auto digit = static_cast<std::uint8_t>(word & 0x0F);
    x = {};
    x.negative = (digit & 8) != 0;
    std::fill_n(x.digits.begin(), digit_count_, digit);
    x.exponent = scientific_ ? digit * 11 : std::clamp(11 - digit, 0, kDigits - 1);
    break;
  }
  case kSetDigitCount:
    if ((word & 0x0F) >= 1 && (word & 0x0F) <= kDigits) {
      digit_count_ = word & 0x0F;
    }
    break;
  case kIncrementBranch:
  case kDecrementBranch: {
    const Decimal memory = registers_[kM].value();
    store(kM, first == kIncrementBranch ? memory + kOne : memory - kOne);
    branch_ = !registers_[kM].zero();
    break;
  }
  default:
    inverse(word);
    break;
  }
}

void Mm57109::inverse(std::uint8_t word) {
  const Decimal x = registers_[kX].value();
  const Decimal memory = registers_[kM].value();
  switch (word) {
  case kAdd:
    store(kM, memory + x);
    busy_ = kMemoryAdd;
    break;
  case kSubtract:
    store(kM, memory - x);
    busy_ = kMemoryAdd;
    break;
  case kMultiply:
    store(kM, memory * x);
    busy_ = kMemoryMultiply;
    break;
  case kDivide:
    busy_ = kMemoryDivide;
    if (x.zero()) {
      fail();
    } else {
      store(kM, memory / x);
    }
    break;
  case kSine:
  case kCosine: {
    busy_ = kInverseSine;
    constexpr int kSmallest = -50;
    if (x.magnitude() > kOne || (!x.zero() && x.exponent <= kSmallest)) {
      fail();
      break;
    }
    const Decimal other = square_root(kOne - x * x);
    const Decimal right_angle = Decimal::of(90);
    const Decimal angle = other.zero() ? (x.negative ? -right_angle : right_angle) : arctangent_in_degrees(x / other);
    store(kX, word == kSine ? angle : right_angle - angle);
    break;
  }
  case kTangent:
    busy_ = kInverseTangent;
    store(kX, arctangent_in_degrees(x));
    break;
  default: // INV means nothing to the others
    take(word);
    break;
  }
}

void Mm57109::execute(std::uint8_t word) {
  if (word <= kHalt) {
    enter(word);
    return;
  }
  Number& x = registers_[kX];
  switch (word) {
  case kExchangeMemory:
    std::swap(x, registers_[kM]);
    break;
  case kMemoryStore:
    registers_[kM] = x;
    break;
  case kMemoryRecall:
    push();
    x = registers_[kM];
    break;
  case kLeftShift:
    link_ = x.digits.front();
    std::ranges::rotate(x.digits, x.digits.begin() + 1);
    x.digits.back() = 0;
    break;
  case kRightShift:
    std::ranges::rotate(x.digits, x.digits.end() - 1);
    x.digits.front() = std::exchange(link_, std::uint8_t{0});
    break;
  case kEnter:
    push();
    break;
  case kToggleMode:
    scientific_ = !scientific_;
    break;
  case kRoll:
    std::rotate(registers_.begin(), registers_.begin() + 1, registers_.begin() + kM);
    break;
  case kSetFlag1:
  case kPulseFlag1: // which leaves it low
    flag1_ = word == kSetFlag1;
    break;
  case kSetFlag2:
  case kPulseFlag2:
    flag2_ = word == kSetFlag2;
    break;
  case kClearError:
    error_ = false;
    break;
  case kPop:
    x = registers_[kY];
    pop();
    break;
  case kMasterClear:
    master_clear();
    break;
  case kExchangeY:
    std::swap(x, registers_[kY]);
    break;
  case kPulseWrite1:
  case kPulseWrite2:
    strobe_ = true;
    break;
  case kNoOperation:
    break;
  default:
    function(word);
    break;
  }
}

void Mm57109::function(std::uint8_t word) {
  const Decimal x = registers_[kX].value();
  const Decimal y = registers_[kY].value();
  if (word >= kPower && word <= kDivide) {
    pop();
  }
  const Decimal degrees_per_radian = Decimal::of(180) / mm57109::kPi;
  switch (word) {
  case kSine:
  case kCosine:
  case kTangent: {
    if (x.magnitude() >= Decimal::of(9000)) {
      fail();
      break;
    }
    const Decimal sine = sine_of_degrees(x);
    const Decimal cosine = cosine_of_degrees(x);
    if (word != kTangent) {
      store(kX, word == kSine ? sine : cosine);
    } else if (cosine.zero()) {
      fail();
    } else {
      store(kX, sine / cosine);
    }
    break;
  }
  case kToDegrees:
    store(kX, x * degrees_per_radian);
    break;
  case kToRadians:
    store(kX, x / degrees_per_radian);
    break;
  case kExponential:
    store_power_of_ten(x / mm57109::kLn10);
    break;
  case kTenToX:
    store_power_of_ten(x);
    break;
  case kPower:
    if (y.zero() || y.negative) { // it goes by the logarithm
      fail();
    } else {
      store_power_of_ten(natural_log(y) * x / mm57109::kLn10);
    }
    break;
  case kSquare:
    store(kX, x * x);
    break;
  case kSquareRoot:
    if (x.negative) {
      fail();
    } else {
      store(kX, square_root(x));
    }
    break;
  case kNaturalLog:
  case kLog:
    if (x.zero() || x.negative) {
      fail();
    } else {
      store(kX, word == kLog ? natural_log(x) / mm57109::kLn10 : natural_log(x));
    }
    break;
  case kReciprocal:
  case kDivide:
    if (x.zero()) {
      fail();
    } else {
      store(kX, (word == kReciprocal ? kOne : y) / x);
    }
    break;
  case kAdd:
    store(kX, y + x);
    break;
  case kSubtract:
    store(kX, y - x);
    break;
  case kMultiply:
    store(kX, y * x);
    break;
  default:
    break;
  }
}

void Mm57109::start_output() {
  const Number& x = registers_[kX];
  std::fill(out_.begin(), out_.end(), std::uint8_t{0});
  constexpr std::uint8_t kFirstPoint = 11; // the decimal point is behind the first digit
  const auto sign = static_cast<std::uint8_t>(x.negative ? 8 : 0);
  int at = 0;
  const auto put = [&](int digit) { out_[static_cast<std::size_t>(at++)] = static_cast<std::uint8_t>(digit); };
  int zeros = 0;
  if (scientific_) {
    const int exponent = x.exponent < 0 ? -x.exponent : x.exponent;
    put(exponent / 10);
    put(exponent % 10);
    put(sign | (x.exponent < 0 ? 1 : 0));
    put(kFirstPoint);
  } else {
    if (x.exponent >= digit_count_) {
      fail();
      return; // no digits
    }
    put(sign);
    put(kFirstPoint - std::max(x.exponent, 0));
    zeros = std::min(-std::min(x.exponent, 0), digit_count_);
  }
  const int first = at;
  at += zeros;
  for (int digit = 0; at < first + digit_count_; ++digit) {
    put(x.digits[static_cast<std::size_t>(digit)]);
  }
  out_count_ = at;
  out_next_ = 0;
  busy_ = kOutDigit;
}

void Mm57109::master_clear() {
  registers_ = {};
  scientific_ = false;
  digit_count_ = kDigits;
  link_ = 0;
  output_ = 0;
  error_ = false;
  flag1_ = false;
  flag2_ = false;
}

// ---- number entry ----
void Mm57109::enter(std::uint8_t word) {
  if (word == kHalt) {
    return;
  }
  Number& x = registers_[kX];
  if (word == kChangeSign) {
    bool& sign = entering_ && exponent_entry_ ? exponent_negative_ : x.negative;
    sign = !sign && (entering_ || !x.zero());
    return;
  }
  if (!entering_) {
    entering_ = true;
    exponent_entry_ = false;
    exponent_negative_ = false;
    entered_exponent_ = 0;
    point_ = false;
    entered_ = 0;
    integers_ = 0;
    if (word == kEnterExponent) { // to the number in X
      entered_ = kDigits;
      integers_ = 1;
    } else {
      busy_ += pushed_ ? kStartEntryAfterEnter : kStartEntry;
      if (!pushed_) {
        push();
      }
      x = {};
    }
  }
  if (word <= 9) {
    enter_digit(word);
  } else if (word == kReadDigit) {
    enter_digit(word_ & 0x0F);
  } else if (word == kPoint) {
    point_ = true;
  } else if (word == kEnterExponent) {
    exponent_entry_ = true;
  } else {
    x.digits = {3, 1, 4, 1, 5, 9, 2, 7};
    entered_ = kDigits;
    integers_ = 1;
  }
}

void Mm57109::enter_digit(int digit) {
  if (exponent_entry_) {
    entered_exponent_ = (entered_exponent_ * 10 + digit) % kExponentSpan;
    return;
  }
  const bool leading_zero = digit == 0 && entered_ == 0 && !point_;
  if (leading_zero || entered_ == kDigits) {
    return;
  }
  registers_[kX].digits[static_cast<std::size_t>(entered_++)] = static_cast<std::uint8_t>(digit);
  if (!point_) {
    ++integers_;
  }
}

// Moves the decimal point behind the first digit that isn't zero.
void Mm57109::end_entry() {
  entering_ = false;
  Number& x = registers_[kX];
  if (x.zero()) {
    x = {};
    return;
  }
  x.exponent = integers_ - 1 + (exponent_negative_ ? -entered_exponent_ : entered_exponent_);
  store(kX, x.value());
}

// ---- the registers ----
void Mm57109::push() { std::copy_backward(registers_.begin(), registers_.begin() + kT, registers_.begin() + kM); }

// Y takes Z and Z takes T; X is the caller's.
void Mm57109::pop() {
  registers_[kY] = registers_[kZ];
  registers_[kZ] = registers_[kT];
  registers_[kT] = {};
}

void Mm57109::store(Register where, const Decimal& value) {
  // From nine digits to eight. What a number that is too large or too small leaves behind isn't documented.
  const Decimal rounded = value.rounded(kDigits);
  Number& number = registers_[where];
  number = {};
  if (rounded.zero()) {
    return;
  }
  if (rounded.exponent < -kLargestExponent) {
    fail();
    return;
  }
  number.negative = rounded.negative;
  if (rounded.exponent > kLargestExponent) {
    fail();
    number.digits.fill(9);
    number.exponent = kLargestExponent;
    return;
  }
  number.exponent = rounded.exponent;
  std::uint64_t mantissa = rounded.mantissa;
  for (int spare = kDigits; spare < Decimal::kDigits; ++spare) {
    mantissa /= 10;
  }
  for (std::size_t digit = kDigits; digit-- > 0;) {
    number.digits[digit] = static_cast<std::uint8_t>(mantissa % 10);
    mantissa /= 10;
  }
}

void Mm57109::store_power_of_ten(const Decimal& power) {
  constexpr int kBeyond = 200;
  const Decimal limit = Decimal::of(kBeyond);
  store(kX, power_of_ten(power > limit ? limit : power < -limit ? -limit : power));
}

void Mm57109::sync_state(emu::StateArchive& archive) {
  archive.section("mm57109", 1, [&] {
    for (Number& number : registers_) {
      archive.sync_array("digits", std::span(number.digits));
      archive.sync("exponent", number.exponent);
      archive.sync("negative", number.negative);
    }
    archive.sync("scientific", scientific_);
    archive.sync("digit_count", digit_count_);
    archive.sync("link", link_);
    archive.sync("entering", entering_);
    archive.sync("pushed", pushed_);
    archive.sync("exponent_entry", exponent_entry_);
    archive.sync("exponent_negative", exponent_negative_);
    archive.sync("entered_exponent", entered_exponent_);
    archive.sync("point", point_);
    archive.sync("entered", entered_);
    archive.sync("integers", integers_);
    archive.sync("reset", reset_);
    archive.sync("waiting", waiting_);
    archive.sync("pending", pending_);
    archive.sync("word", word_);
    archive.sync("first", first_);
    archive.sync("idle_words", idle_words_);
    archive.sync("busy", busy_);
    archive.sync_array("out", std::span(out_));
    archive.sync("out_count", out_count_);
    archive.sync("out_next", out_next_);
    archive.sync("output", output_);
    archive.sync("strobe", strobe_);
    archive.sync("error", error_);
    archive.sync("flag1", flag1_);
    archive.sync("flag2", flag2_);
    archive.sync("branch", branch_);
  });
}

} // namespace vitrine::devices
