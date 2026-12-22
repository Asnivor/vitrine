// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/x87/x87.h"

#include "devices/cpu/x87/float80_internal.h"
#include "emu/state_archive.h"

#include <span>
#include <utility>

namespace vitrine::devices {

using x87::Float80;
using x87::FloatContext;
using x87::Order;
using x87::Rounding;

// ---- clocks ----

namespace {

enum TimingRow : int {
  kAddTime,
  kMultiplyTime,
  kCompareTime,
  kDivideTime,
  kLoadTime,
  kLoadIntegerTime,
  kStoreTime,
  kStoreIntegerTime,
  kDecimalTime,
  kConstantTime,
  kSignTime,
  kTestTime,
  kExchangeTime,
  kSquareRootTime,
  kScaleTime,
  kRemainderTime,
  kNearestRemainderTime,
  kRoundTime,
  kExtractTime,
  kTangentTime,
  kArctangentTime,
  kSineTime,
  kSineCosineTime,
  kExponentialTime,
  kLogarithmTime,
  kLogarithmPlus1Time,
  kControlTime,
  kInitializeTime,
  kEnvironmentTime,
  kSaveTime,
};

} // namespace

struct X87::Timing {
  // For 8087 and 80287, 80387, 80486. The columns: of a register; of 32 bits, 64 bits (or a first and second variant).
  std::array<std::array<std::uint16_t, 5>, 3> clocks;
};

const X87::Timing X87::kTimings[] = {
    // register, 32-bit real, 64-bit real, 16-bit integer, 32-bit integer
    {{{{85, 105, 110, 120, 125}, {26, 28, 32, 78, 64}, {10, 10, 10, 24, 22}}}},
    {{{{138, 118, 161, 130, 136}, {45, 31, 44, 81, 71}, {16, 11, 14, 25, 24}}}},
    {{{{45, 65, 70, 80, 85}, {24, 26, 31, 73, 60}, {4, 4, 4, 18, 16}}}},
    {{{{198, 220, 225, 230, 236}, {90, 89, 94, 138, 124}, {73, 73, 73, 89, 87}}}},
    // register, 32, 64, 80 bits
    {{{{20, 43, 46, 57, 0}, {14, 20, 25, 44, 0}, {4, 3, 3, 6, 0}}}},
    // -, 16, 32, 64 bits
    {{{{0, 50, 56, 64, 0}, {0, 63, 49, 61, 0}, {0, 14, 10, 15, 0}}}},
    {{{{18, 87, 100, 55, 0}, {11, 44, 45, 53, 0}, {3, 7, 8, 6, 0}}}},
    {{{{0, 86, 88, 100, 0}, {0, 89, 86, 88, 0}, {0, 33, 32, 28, 0}}}},
    {{{{300, 530, 0, 0, 0}, {270, 523, 0, 0, 0}, {75, 175, 0, 0, 0}}}}, // FBLD, FBSTP
    {{{{14, 19, 0, 0, 0}, {20, 40, 0, 0, 0}, {4, 8, 0, 0, 0}}}},        // FLDZ, the others
    {{{{15, 14, 0, 0, 0}, {25, 22, 0, 0, 0}, {6, 3, 0, 0, 0}}}},        // FCHS, FABS
    {{{{42, 17, 0, 0, 0}, {28, 34, 0, 0, 0}, {4, 8, 0, 0, 0}}}},        // FTST, FXAM
    {{{{12, 11, 9, 13, 0}, {18, 18, 21, 12, 0}, {4, 3, 3, 3, 0}}}},     // FXCH, FFREE, FINCSTP, FNOP
    {{{{183, 0, 0, 0, 0}, {125, 0, 0, 0, 0}, {85, 0, 0, 0, 0}}}},
    {{{{35, 0, 0, 0, 0}, {76, 0, 0, 0, 0}, {31, 0, 0, 0, 0}}}},
    {{{{125, 0, 0, 0, 0}, {114, 0, 0, 0, 0}, {84, 0, 0, 0, 0}}}},
    {{{{125, 0, 0, 0, 0}, {140, 0, 0, 0, 0}, {94, 0, 0, 0, 0}}}},
    {{{{45, 0, 0, 0, 0}, {73, 0, 0, 0, 0}, {29, 0, 0, 0, 0}}}},
    {{{{50, 0, 0, 0, 0}, {73, 0, 0, 0, 0}, {19, 0, 0, 0, 0}}}},
    {{{{450, 0, 0, 0, 0}, {344, 0, 0, 0, 0}, {244, 0, 0, 0, 0}}}},
    {{{{650, 0, 0, 0, 0}, {400, 0, 0, 0, 0}, {289, 0, 0, 0, 0}}}},
    {{{{0, 0, 0, 0, 0}, {447, 0, 0, 0, 0}, {241, 0, 0, 0, 0}}}},
    {{{{0, 0, 0, 0, 0}, {500, 0, 0, 0, 0}, {291, 0, 0, 0, 0}}}},
    {{{{500, 0, 0, 0, 0}, {344, 0, 0, 0, 0}, {242, 0, 0, 0, 0}}}},
    {{{{950, 0, 0, 0, 0}, {329, 0, 0, 0, 0}, {311, 0, 0, 0, 0}}}},
    {{{{850, 0, 0, 0, 0}, {402, 0, 0, 0, 0}, {313, 0, 0, 0, 0}}}},
    {{{{10, 15, 15, 5, 0}, {19, 15, 15, 11, 0}, {4, 3, 3, 7, 0}}}}, // FLDCW, FSTCW, FSTSW, FCLEX
    {{{{5, 0, 0, 0, 0}, {33, 0, 0, 0, 0}, {17, 0, 0, 0, 0}}}},
    {{{{40, 45, 0, 0, 0}, {71, 103, 0, 0, 0}, {44, 67, 0, 0, 0}}}},      // FLDENV, FSTENV
    {{{{200, 200, 0, 0, 0}, {308, 375, 0, 0, 0}, {131, 154, 0, 0, 0}}}}, // FRSTOR, FSAVE
};

void X87::set_clocks(int timing, int column) {
  const std::size_t model = old() ? 0 : model_ == X87Model::k80387 ? 1 : 2;
  clocks_ = kTimings[timing].clocks[model][static_cast<std::size_t>(column)];
}

// ---- what the processor needs to know ----

X87::Operand X87::operand(std::uint8_t opcode, std::uint8_t modrm, bool wide) {
  if (modrm >= 0xC0) {
    return {};
  }
  const int operation = (modrm >> 3) & 7;
  const bool store = operation == 2 || operation == 3 || operation >= 6;
  switch (opcode & 7) {
  case 0:
  case 2:
    return {4, false};
  case 4:
    return {8, false};
  case 6:
    return {2, false};
  case 1:
    switch (operation) {
    case 1:
      return {};
    case 4:
    case 6:
      return {environment_bytes(wide), store};
    case 5:
    case 7:
      return {2, store};
    default:
      return {4, store};
    }
  case 3:
    switch (operation) {
    case 0:
    case 2:
    case 3:
      return {4, store};
    case 5:
    case 7:
      return {10, store};
    default:
      return {};
    }
  case 5:
    switch (operation) {
    case 0:
    case 2:
    case 3:
      return {8, store};
    case 4:
    case 6:
      return {environment_bytes(wide) + 80, store};
    case 7:
      return {2, store};
    default:
      return {};
    }
  default:
    switch (operation) {
    case 1:
      return {};
    case 4:
    case 6:
      return {10, store};
    case 5:
    case 7:
      return {8, store};
    default:
      return {2, store};
    }
  }
}

bool X87::without_wait(std::uint8_t opcode, std::uint8_t modrm) {
  const int operation = (modrm >> 3) & 7;
  if (modrm < 0xC0) {
    // FNSTENV, FNSTCW; FNSAVE, FNSTSW
    return (opcode == 0xD9 || opcode == 0xDD) && operation >= 6;
  }
  return (opcode == 0xDB && operation == 4) || (opcode == 0xDF && modrm == 0xE0);
}

bool X87::error() const {
  return (status_ & kErrorSummary) != 0 && (model_ != X87Model::k8087 || (control_ & 0x80) == 0);
}

// ---- the registers ----

void X87::initialize() {
  control_ = model_ == X87Model::k8087 ? 0x03FF : 0x037F;
  status_ = 0;
  top_ = 0;
  occupied_ = 0;
  protected_287_ = false;
  pointers_ = {};
  last_opcode_ = 0;
}

std::uint16_t X87::status_word() const { return static_cast<std::uint16_t>(status_ | (top_ << 11)); }

std::uint16_t X87::tag_word() const {
  int tags = 0;
  for (std::size_t i = 0; i < registers_.size(); ++i) {
    const Float80& value = registers_[i];
    int tag = 0;
    if ((occupied_ >> i & 1) == 0) {
      tag = 3;
    } else if (value.is_zero()) {
      tag = 1;
    } else if (value.exponent() == 0x7FFF || value.is_denormal() || value.is_unnormal()) {
      tag = 2;
    }
    tags |= tag << (2 * i);
  }
  return static_cast<std::uint16_t>(tags);
}

void X87::set_control(std::uint16_t value) {
  control_ = old() ? value : static_cast<std::uint16_t>((value & 0x1F3F) | 0x40);
  update_summary();
}

void X87::update_summary() {
  const bool pending = (status_ & ~control_ & 0x3F) != 0;
  constexpr std::uint16_t kBits = kErrorSummary | kBusy;
  status_ = static_cast<std::uint16_t>(pending ? status_ | kBits : status_ & ~kBits);
  if (model_ == X87Model::k8087) {
    status_ &= static_cast<std::uint16_t>(~kBusy); // it is no longer busy by the time anyone can look
  }
}

FloatContext X87::context() const {
  FloatContext context;
  context.rounding = static_cast<Rounding>((control_ >> 10) & 3);
  const int precision = (control_ >> 8) & 3;
  context.precision = precision == 0 ? 24 : precision == 2 ? 53 : 64;
  context.masks = static_cast<std::uint8_t>(control_ & 0x3F);
  context.old_numbers = old();
  return context;
}

void X87::set_condition(std::uint16_t bits, std::uint16_t mask) {
  status_ = static_cast<std::uint16_t>((status_ & ~mask) | bits);
}

bool X87::raise(std::uint8_t exceptions) {
  status_ |= exceptions;
  update_summary();
  return masked(exceptions);
}

bool X87::stack_underflow() {
  if (!old()) {
    status_ = static_cast<std::uint16_t>((status_ | kStackFault) & ~kC1);
  }
  return raise(x87::kInvalid);
}

bool X87::stack_overflow() {
  if (!old()) {
    status_ |= kStackFault | kC1;
  }
  return raise(x87::kInvalid);
}

bool X87::finish(const FloatContext& context) {
  if (!old()) {
    set_condition((context.flags & x87::kPrecision) != 0 && context.rounded_up ? kC1 : 0, kC1);
  }
  raise(context.flags);
  return masked(context.flags & (x87::kInvalid | x87::kDenormal | x87::kZeroDivide));
}

void X87::set(int index, Float80 value) {
  registers_[physical(index)] = value;
  occupied_ |= static_cast<std::uint8_t>(1 << physical(index));
}

void X87::push(Float80 value) {
  top_ = (top_ + 7) & 7;
  set(0, value);
}

void X87::pop() {
  occupied_ &= static_cast<std::uint8_t>(~(1 << physical(0)));
  top_ = (top_ + 1) & 7;
}

void X87::push_checked(Float80 value, const FloatContext& context) {
  if (!empty(7)) {
    if (stack_overflow()) {
      push(Float80::indefinite());
    }
    return;
  }
  if (finish(context)) {
    push(value);
  }
}

// ---- execution ----

bool X87::execute(std::uint8_t opcode, std::uint8_t modrm, Buffer& buffer, const Pointers& pointers, Mode mode) {
  const bool in_memory = modrm < 0xC0;
  const int operation = (modrm >> 3) & 7;
  // The pointers stay with the last instruction that isn't one of the control ones.
  const bool control = without_wait(opcode, modrm) || (in_memory && (opcode == 0xD9 || opcode == 0xDD) &&
                                                       (operation == 4 || (opcode == 0xD9 && operation == 5)));
  if (!control) {
    last_opcode_ = static_cast<std::uint16_t>((opcode & 7) << 8 | modrm);
    const Pointers last = pointers_;
    pointers_ = pointers;
    if (!in_memory) {
      pointers_.data_selector = last.data_selector;
      pointers_.data_offset = last.data_offset;
      pointers_.data_linear = last.data_linear;
    }
  }
  set_clocks(kExchangeTime, 3);
  return in_memory ? execute_memory(opcode, operation, buffer, mode) : execute_register(opcode, modrm);
}

// 0 add, 1 multiply, 4 and 5 subtract, 6 and 7 divide.
void X87::arithmetic(int operation, Float80 operand, int destination, bool operand_missing, bool pop_after,
                     FloatContext context) {
  if (operand_missing || empty(0)) {
    if (stack_underflow()) {
      set(destination, Float80::indefinite());
      if (pop_after) {
        pop();
      }
    }
    return;
  }
  const Float80 top = stack(0);
  Float80 result;
  switch (operation) {
  case 0:
    result = x87::add(top, operand, context);
    break;
  case 1:
    result = x87::multiply(top, operand, context);
    break;
  case 4:
    result = x87::subtract(top, operand, context);
    break;
  case 5:
    result = x87::subtract(operand, top, context);
    break;
  case 6:
    result = x87::divide(top, operand, context);
    break;
  default:
    result = x87::divide(operand, top, context);
    break;
  }
  if (finish(context)) {
    set(destination, result);
    if (pop_after) {
      pop();
    }
  }
}

void X87::compare(Float80 operand, bool operand_missing, bool quiet, int pops, FloatContext context) {
  constexpr std::uint16_t kAll = kC0 | kC2 | kC3;
  Order order = Order::kUnordered;
  bool done = false;
  if (operand_missing || empty(0)) {
    done = stack_underflow();
  } else {
    const Float80 top = stack(0);
    const bool projective = old() && (control_ & 0x1000) == 0;
    if (projective && top.is_infinity() && operand.is_infinity()) {
      order = Order::kEqual; // there is only one infinity
    } else if (projective && (top.is_infinity() || operand.is_infinity()) && !top.is_nan() && !operand.is_nan()) {
      context.flags |= x87::kInvalid;
    } else {
      order = x87::compare(top, operand, quiet, context);
    }
    done = finish(context);
  }
  static constexpr std::array<std::uint16_t, 4> kConditions = {kC0, kC3, 0, kAll};
  if (!old() || done) {
    set_condition(kConditions[static_cast<std::size_t>(order)], kAll);
  }
  if (done) {
    for (int i = 0; i < pops; ++i) {
      pop();
    }
  }
}

void X87::store_register(int index, bool pop_after) {
  set_clocks(kStoreTime);
  Float80 value = Float80::indefinite();
  if (empty(0)) {
    if (!stack_underflow()) {
      return;
    }
  } else {
    set_condition(0, old() ? 0 : kC1);
    value = stack(0);
  }
  set(index, value);
  if (pop_after) {
    pop();
  }
}

void X87::exchange(int index) {
  set_clocks(kExchangeTime);
  if (empty(0) || empty(index)) {
    if (!stack_underflow()) {
      return;
    }
    for (const int i : {0, index}) {
      if (empty(i)) {
        set(i, Float80::indefinite());
      }
    }
  } else {
    set_condition(0, old() ? 0 : kC1);
  }
  std::swap(registers_[physical(0)], registers_[physical(index)]);
}

void X87::examine() {
  set_clocks(kTestTime, 1);
  const Float80 value = stack(0);
  std::uint16_t bits = value.negative() ? kC1 : 0;
  if (empty(0)) {
    bits |= kC3 | kC0;
  } else if (value.is_unnormal()) {
    bits |= 0;
  } else if (value.is_nan()) {
    bits |= kC0;
  } else if (value.is_infinity()) {
    bits |= kC2 | kC0;
  } else if (value.is_zero()) {
    bits |= kC3;
  } else if (value.is_denormal()) {
    bits |= kC3 | kC2;
  } else {
    bits |= kC2;
  }
  set_condition(bits, kC0 | kC1 | kC2 | kC3);
}

void X87::load_constant(int index) {
  // 1, log2 10, log2 e, pi, log10 2, ln 2, 0; the next 64 bits are for the rounding, which the 80387 has here too.
  static constexpr std::array<x87::Wide, 6> kConstants = {{
      {false, 0, {0x8000000000000000, 0}},
      {false, 1, {0xD49A784BCD1B8AFE, 0x492BF6FF4DAFDB4D}},
      {false, 0, {0xB8AA3B295C17F0BB, 0xBE87FED0691D3E89}},
      {false, 1, {0xC90FDAA22168C234, 0xC4C6628B80DC1CD1}},
      {false, -2, {0x9A209A84FBCFF798, 0x8F8959AC0B7C9178}},
      {false, -1, {0xB17217F7D1CF79AB, 0xC9E3B39803F2F6AF}},
  }};
  FloatContext context = this->context();
  context.precision = 64;
  if (old()) {
    context.rounding = Rounding::kNearest;
  }
  Float80 value;
  if (index < 6) {
    value = x87::round(kConstants[static_cast<std::size_t>(index)], context);
  }
  set_clocks(kConstantTime, index == 6 ? 0 : 1);
  push_checked(value, {}); // (without the precision exception)
}

void X87::one_operand(int operation) {
  if (empty(0)) {
    if (stack_underflow()) {
      set(0, Float80::indefinite());
    }
    return;
  }
  FloatContext context = this->context();
  Float80 result;
  switch (operation) {
  case 0x30:
    set_clocks(kExponentialTime);
    result = x87::exponential(stack(0), context);
    break;
  case 0x3A:
    set_clocks(kSquareRootTime);
    result = x87::square_root(stack(0), context);
    break;
  default:
    set_clocks(kRoundTime);
    result = x87::round_to_integer(stack(0), context);
    break;
  }
  if (finish(context)) {
    set(0, result);
  }
}

void X87::remainder(bool to_nearest) {
  set_clocks(to_nearest ? kNearestRemainderTime : kRemainderTime);
  set_condition(0, kC2);
  if (empty(0) || empty(1)) {
    if (stack_underflow()) {
      set(0, Float80::indefinite());
    }
    return;
  }
  FloatContext context = this->context();
  const x87::Remainder result = x87::partial_remainder(stack(0), stack(1), to_nearest, context);
  if (!finish(context)) {
    return;
  }
  set(0, result.value);
  if (result.value.is_nan()) {
    return; // C0 and C3 stay as they were
  }
  std::uint16_t bits = 0;
  if (!result.complete) {
    bits = kC2;
  } else {
    bits |= (result.quotient & 4) != 0 ? kC0 : 0;
    bits |= (result.quotient & 2) != 0 ? kC3 : 0;
    bits |= (result.quotient & 1) != 0 ? kC1 : 0;
  }
  set_condition(bits, kC0 | kC1 | kC2 | kC3);
}

// 32h FPTAN, 3Bh FSINCOS, 3Eh FSIN, 3Fh FCOS.
void X87::trigonometry(int operation) {
  const bool two_results = operation == 0x32 || operation == 0x3B;
  set_clocks(operation == 0x32 ? kTangentTime : two_results ? kSineCosineTime : kSineTime);
  status_ &= static_cast<std::uint16_t>(~kC2);
  if (empty(0) || (two_results && !empty(7))) {
    if (empty(0) ? stack_underflow() : stack_overflow()) {
      set(0, Float80::indefinite());
      if (two_results) {
        push(Float80::indefinite());
      }
    }
    return;
  }
  const Float80 value = stack(0);
  constexpr int kLimit = Float80::kBias + 63;
  if (value.exponent() >= kLimit && value.exponent() != 0x7FFF && !value.is_unnormal()) {
    set_condition(kC2, kC1 | kC2); // too large: nothing is done
    return;
  }
  FloatContext context = this->context();
  Float80 result;
  Float80 second = Float80::one();
  if (operation == 0x32) {
    result = x87::tangent(value, context);
  } else if (operation == 0x3F) {
    result = x87::cosine(value, context);
  } else {
    result = x87::sine(value, context);
    if (two_results) {
      second = x87::cosine(value, context);
    }
  }
  if ((context.flags & x87::kInvalid) != 0 || value.is_nan()) {
    second = result;
  }
  if (finish(context)) {
    set(0, result);
    if (two_results) {
      push(second);
    }
  }
}

// FYL2X 31h, FPATAN 33h, FYL2XP1 39h, FSCALE 3Dh: all but the last leave the result in ST(1) and pop.
void X87::two_operands(int operation) {
  const bool scale = operation == 0x3D;
  if (empty(0) || empty(1)) {
    if (stack_underflow()) {
      set(scale ? 0 : 1, Float80::indefinite());
      if (!scale) {
        pop();
      }
    }
    return;
  }
  FloatContext context = this->context();
  const Float80 x = stack(0);
  const Float80 y = stack(1);
  Float80 result;
  switch (operation) {
  case 0x31:
    set_clocks(kLogarithmTime);
    result = x87::logarithm(x, y, context);
    break;
  case 0x33:
    set_clocks(kArctangentTime);
    result = x87::arctangent(y, x, context);
    break;
  case 0x39:
    set_clocks(kLogarithmPlus1Time);
    result = x87::logarithm_plus_1(x, y, context);
    break;
  default:
    set_clocks(kScaleTime);
    result = x87::scale(x, y, context);
    break;
  }
  if (!finish(context)) {
    return;
  }
  set(scale ? 0 : 1, result);
  if (!scale) {
    pop();
  }
}

void X87::execute_d9(std::uint8_t modrm) {
  const int index = modrm & 7;
  const int operation = modrm & 0x3F;
  switch (operation) {
  case 0x20: // FCHS
  case 0x21: // FABS
    set_clocks(kSignTime, operation & 1);
    if (empty(0)) {
      if (stack_underflow()) {
        set(0, Float80::indefinite());
      }
      return;
    }
    set_condition(0, old() ? 0 : kC1);
    set(0, stack(0).with_sign(operation == 0x20 && !stack(0).negative()));
    return;
  case 0x24: // FTST
    compare(Float80::zero(), false, false, 0, context());
    set_clocks(kTestTime);
    return;
  case 0x25:
    examine();
    return;
  case 0x28:
  case 0x29:
  case 0x2A:
  case 0x2B:
  case 0x2C:
  case 0x2D:
  case 0x2E:
    load_constant(index);
    return;
  case 0x32:
    trigonometry(operation);
    return;
  case 0x3B:
  case 0x3E:
  case 0x3F:
    if (!old()) {
      trigonometry(operation);
    }
    return;
  case 0x34: { // FXTRACT
    set_clocks(kExtractTime);
    if (empty(0) || !empty(7)) {
      if (empty(0) ? stack_underflow() : stack_overflow()) {
        set(0, Float80::indefinite());
        push(Float80::indefinite());
      }
      return;
    }
    FloatContext context = this->context();
    Float80 significand;
    const Float80 exponent = x87::extract(stack(0), significand, context);
    if (finish(context)) {
      set(0, exponent);
      push(significand);
    }
    return;
  }
  case 0x35:
    if (!old()) {
      remainder(true);
    }
    return;
  case 0x38:
    remainder(false);
    return;
  case 0x36: // FDECSTP
  case 0x37: // FINCSTP
    set_clocks(kExchangeTime, 2);
    top_ = (top_ + (operation == 0x36 ? 7 : 1)) & 7;
    set_condition(0, old() ? 0 : kC1);
    return;
  case 0x30:
  case 0x3A:
  case 0x3C:
    one_operand(operation);
    return;
  case 0x31:
  case 0x33:
  case 0x39:
  case 0x3D:
    two_operands(operation);
    return;
  default:
    return;
  }
}

bool X87::execute_register(std::uint8_t opcode, std::uint8_t modrm) {
  const int index = modrm & 7;
  const int operation = (modrm >> 3) & 7;
  const auto arithmetic_time = [this](int which) {
    set_clocks(which == 1 ? kMultiplyTime : which >= 6 ? kDivideTime : kAddTime);
  };
  switch (opcode & 7) {
  case 0:
  case 4:
  case 6: {
    const bool pops = (opcode & 7) == 6;
    if (operation == 2 || operation == 3) {
      set_clocks(kCompareTime);
      const int count = operation == 2 ? (pops ? 1 : 0) : pops ? 2 : 1; // DE: FCOMPP
      compare(stack(index), empty(index), false, count, context());
      return false;
    }
    arithmetic_time(operation);
    arithmetic(operation, stack(index), (opcode & 7) == 0 ? 0 : index, empty(index), pops, context());
    return false;
  }
  case 1:
    if (operation == 0) { // FLD ST(i)
      set_clocks(kLoadTime);
      if (empty(index)) {
        if (stack_underflow()) {
          push(Float80::indefinite());
        }
        return false;
      }
      push_checked(stack(index), {});
    } else if (operation == 1) {
      exchange(index);
    } else if (operation == 3) {
      if (empty(0)) { // Unlike FSTP proper, this other name for it doesn't mind.
        occupied_ &= static_cast<std::uint8_t>(~(1 << physical(index)));
        set_condition(0, old() ? 0 : kC1);
        pop();
      } else {
        store_register(index, true);
      }
    } else if (operation >= 4) {
      execute_d9(modrm);
    }
    return false;
  case 2:
    if (modrm == 0xE9 && !old()) { // FUCOMPP
      set_clocks(kCompareTime);
      compare(stack(1), empty(1), true, 2, context());
    }
    return false;
  case 3:
    switch (modrm) {
    case 0xE0: // FENI
      if (model_ == X87Model::k8087) {
        control_ &= static_cast<std::uint16_t>(~0x80);
      }
      return false;
    case 0xE1: // FDISI
      if (model_ == X87Model::k8087) {
        control_ |= 0x80;
      }
      return false;
    case 0xE2: // FCLEX
      set_clocks(kControlTime, 3);
      status_ &= kC0 | kC1 | kC2 | kC3;
      return false;
    case 0xE3:
      initialize();
      set_clocks(kInitializeTime);
      return false;
    case 0xE4: // FSETPM
      protected_287_ = model_ == X87Model::k80287;
      return false;
    default:
      return false;
    }
  case 5:
    switch (operation) {
    case 0: // FFREE
      set_clocks(kExchangeTime, 1);
      occupied_ &= static_cast<std::uint8_t>(~(1 << physical(index)));
      set_condition(0, old() ? 0 : kC1);
      return false;
    case 1:
      exchange(index);
      return false;
    case 2:
    case 3:
      store_register(index, operation == 3);
      return false;
    case 4:
    case 5:
      if (!old()) { // FUCOM, FUCOMP
        set_clocks(kCompareTime);
        compare(stack(index), empty(index), true, operation - 4, context());
      }
      return false;
    default:
      return false;
    }
  default:
    // DF: other names for FFREE with a pop, FXCH and FSTP. FNSTSW AX is the processor's to finish.
    if (modrm == 0xE0) {
      set_clocks(kControlTime, 2);
    } else if (operation == 0) {
      occupied_ &= static_cast<std::uint8_t>(~(1 << physical(index)));
      set_condition(0, old() ? 0 : kC1);
      pop();
    } else if (operation == 1) {
      exchange(index);
    } else if (operation <= 3) {
      store_register(index, true);
    }
    return false;
  }
}

// ---- memory ----

namespace {

template <class T>
T load(const X87::Buffer& buffer, std::size_t at = 0) {
  T value = 0;
  for (std::size_t i = 0; i < sizeof(T); ++i) {
    value = static_cast<T>(value | static_cast<T>(buffer[at + i]) << (8 * i));
  }
  return value;
}

template <class T>
void store(X87::Buffer& buffer, T value, std::size_t at = 0) {
  for (std::size_t i = 0; i < sizeof(T); ++i) {
    buffer[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
  }
}

Float80 load_register(const X87::Buffer& buffer, std::size_t at = 0) {
  return {load<std::uint64_t>(buffer, at), load<std::uint16_t>(buffer, at + 8)};
}

void store_whole(X87::Buffer& buffer, Float80 value, std::size_t at = 0) {
  store(buffer, value.significand, at);
  store(buffer, value.sign_exponent, at + 8);
}

} // namespace

bool X87::execute_memory(std::uint8_t opcode, int operation, Buffer& buffer, Mode mode) {
  const int group = opcode & 7;
  if ((group & 1) == 0) { // arithmetic with a number in memory
    FloatContext context = this->context();
    Float80 value;
    int column = 0;
    switch (group) {
    case 0:
      value = x87::from_float32(load<std::uint32_t>(buffer), context);
      column = 1;
      break;
    case 2:
      value = x87::from_integer(static_cast<std::int32_t>(load<std::uint32_t>(buffer)));
      column = 4;
      break;
    case 4:
      value = x87::from_float64(load<std::uint64_t>(buffer), context);
      column = 2;
      break;
    default:
      value = x87::from_integer(static_cast<std::int16_t>(load<std::uint16_t>(buffer)));
      column = 3;
      break;
    }
    if (operation == 2 || operation == 3) {
      set_clocks(kCompareTime, column);
      compare(value, false, false, operation - 2, context);
    } else {
      set_clocks(operation == 1 ? kMultiplyTime : operation >= 6 ? kDivideTime : kAddTime, column);
      arithmetic(operation, value, 0, false, false, context);
    }
    return false;
  }

  if (operation == 2 || operation == 3 || (operation >= 6 && group == 7) || (group == 3 && operation == 7)) {
    return store_number(opcode, operation, buffer);
  }
  FloatContext context = this->context();
  if (group == 1 && operation >= 4) {
    switch (operation) {
    case 4:
      set_clocks(kEnvironmentTime);
      load_environment(buffer, mode);
      return false;
    case 5:
      set_clocks(kControlTime);
      set_control(load<std::uint16_t>(buffer));
      return false;
    case 6:
      set_clocks(kEnvironmentTime, 1);
      store_environment(buffer, mode);
      control_ |= 0x3F; // all exceptions are masked from here on
      update_summary();
      return true;
    default:
      set_clocks(kControlTime, 1);
      store(buffer, control_);
      return true;
    }
  }
  if (group == 5 && operation >= 4) {
    const auto registers = static_cast<std::size_t>(environment_bytes(mode.wide));
    switch (operation) {
    case 4:
      load_environment(buffer, mode);
      for (int i = 0; i < 8; ++i) {
        registers_[physical(i)] = load_register(buffer, registers + static_cast<std::size_t>(i) * 10);
      }
      set_clocks(kSaveTime);
      return false;
    case 6:
      store_environment(buffer, mode);
      for (int i = 0; i < 8; ++i) {
        store_whole(buffer, stack(i), registers + static_cast<std::size_t>(i) * 10);
      }
      {
        const bool protected_287 = protected_287_;
        initialize();
        protected_287_ = protected_287;
      }
      set_clocks(kSaveTime, 1);
      return true;
    case 7:
      set_clocks(kControlTime, 2);
      store(buffer, status_word());
      return true;
    default:
      return false;
    }
  }

  Float80 value;
  if (group == 1 && operation == 0) {
    set_clocks(kLoadTime, 1);
    value = x87::make_quiet(x87::from_float32(load<std::uint32_t>(buffer), context), context);
  } else if (group == 5 && operation == 0) {
    set_clocks(kLoadTime, 2);
    value = x87::make_quiet(x87::from_float64(load<std::uint64_t>(buffer), context), context);
  } else if (group == 3 && operation == 5) {
    set_clocks(kLoadTime, 3);
    value = load_register(buffer);
  } else if (group == 3 && operation == 0) {
    set_clocks(kLoadIntegerTime, 2);
    value = x87::from_integer(static_cast<std::int32_t>(load<std::uint32_t>(buffer)));
  } else if (group == 7 && operation == 0) {
    set_clocks(kLoadIntegerTime, 1);
    value = x87::from_integer(static_cast<std::int16_t>(load<std::uint16_t>(buffer)));
  } else if (group == 7 && operation == 4) {
    set_clocks(kDecimalTime);
    value = x87::from_decimal(buffer.data(), context);
  } else if (group == 7 && operation == 5) {
    set_clocks(kLoadIntegerTime, 3);
    value = x87::from_integer(static_cast<std::int64_t>(load<std::uint64_t>(buffer)));
  } else {
    return false;
  }
  // A denormal number is loaded even if that exception isn't masked, which then waits for the next instruction.
  const bool room = empty(7);
  push_checked(value, context);
  if (context.denormal_operand && room) {
    raise(x87::kDenormal);
  }
  return false;
}

bool X87::store_number(std::uint8_t opcode, int operation, Buffer& buffer) {
  const int group = opcode & 7;
  const bool pops = operation != 2;
  FloatContext context = this->context();
  Float80 value = Float80::indefinite();
  if (empty(0)) {
    if (!stack_underflow()) {
      return false;
    }
    context.flags = 0;
  } else {
    value = stack(0);
  }
  const bool missing = empty(0);
  if (group == 1) {
    set_clocks(kStoreTime, 1);
    store(buffer, x87::to_float32(value, context));
  } else if (group == 5) {
    set_clocks(kStoreTime, 2);
    store(buffer, x87::to_float64(value, context));
  } else if (operation == 7 && group == 3) {
    set_clocks(kStoreTime, 3);
    store_whole(buffer, value);
  } else if (operation == 6) {
    set_clocks(kDecimalTime, 1);
    x87::to_decimal(value, buffer.data(), context);
  } else if (group == 3) {
    set_clocks(kStoreIntegerTime, 2);
    store(buffer, static_cast<std::uint32_t>(x87::to_integer(value, 32, context)));
  } else if (operation == 7) {
    set_clocks(kStoreIntegerTime, 3);
    store(buffer, static_cast<std::uint64_t>(x87::to_integer(value, 64, context)));
  } else {
    set_clocks(kStoreIntegerTime, 1);
    store(buffer, static_cast<std::uint16_t>(x87::to_integer(value, 16, context)));
  }
  if (!missing) {
    finish(context);
    if (context.unmasked(x87::kInvalid | x87::kOverflow | x87::kUnderflow)) {
      return false;
    }
  }
  if (pops) {
    pop();
  }
  return true;
}

// ---- the environment ----

bool X87::protected_format(Mode mode) const {
  return model_ == X87Model::k80287 ? protected_287_ : model_ != X87Model::k8087 && mode.protected_mode;
}

void X87::store_environment(Buffer& buffer, Mode mode) const {
  const bool selectors = protected_format(mode);
  std::array<std::uint32_t, 7> fields = {control_, status_word(), tag_word()};
  if (selectors) {
    fields[3] = pointers_.code_offset;
    fields[4] = pointers_.code_selector | (mode.wide ? static_cast<std::uint32_t>(last_opcode_) << 16 : 0);
    fields[5] = pointers_.data_offset;
    fields[6] = pointers_.data_selector;
  } else {
    fields[3] = pointers_.code_linear & 0xFFFF;
    fields[4] = (pointers_.code_linear >> 16) << 12 | last_opcode_;
    fields[5] = pointers_.data_linear & 0xFFFF;
    fields[6] = (pointers_.data_linear >> 16) << 12;
  }
  for (std::size_t i = 0; i < fields.size(); ++i) {
    if (mode.wide) {
      const bool half = i < 3 || i == 6 || (!selectors && (i == 3 || i == 5));
      const bool upper_part = !selectors && i == 6;
      store(buffer, half && !upper_part ? fields[i] | 0xFFFF0000U : fields[i], i * 4);
    } else {
      store(buffer, static_cast<std::uint16_t>(fields[i]), i * 2);
    }
  }
}

void X87::load_environment(const Buffer& buffer, Mode mode) {
  std::array<std::uint32_t, 7> fields{};
  for (std::size_t i = 0; i < fields.size(); ++i) {
    fields[i] = mode.wide ? load<std::uint32_t>(buffer, i * 4) : load<std::uint16_t>(buffer, i * 2);
  }
  status_ = static_cast<std::uint16_t>(fields[1] & ~0x3800U);
  top_ = static_cast<int>(fields[1] >> 11 & 7);
  occupied_ = 0;
  for (int i = 0; i < 8; ++i) {
    if ((fields[2] >> (2 * i) & 3) != 3) {
      occupied_ |= static_cast<std::uint8_t>(1 << i);
    }
  }
  pointers_ = {};
  if (protected_format(mode)) {
    pointers_.code_offset = fields[3];
    pointers_.code_selector = static_cast<std::uint16_t>(fields[4]);
    pointers_.data_offset = fields[5];
    pointers_.data_selector = static_cast<std::uint16_t>(fields[6]);
    last_opcode_ = static_cast<std::uint16_t>(fields[4] >> 16 & 0x7FF);
  } else {
    pointers_.code_linear = (fields[3] & 0xFFFF) | (fields[4] >> 12) << 16;
    pointers_.data_linear = (fields[5] & 0xFFFF) | (fields[6] >> 12) << 16;
    last_opcode_ = static_cast<std::uint16_t>(fields[4] & 0x7FF);
  }
  set_control(static_cast<std::uint16_t>(fields[0]));
}

void X87::sync_state(emu::StateArchive& archive) {
  archive.section("X87", 1, [&] {
    for (Float80& value : registers_) {
      archive.sync("significand", value.significand);
      archive.sync("sign_exponent", value.sign_exponent);
    }
    archive.sync("top", top_);
    archive.sync("occupied", occupied_);
    archive.sync("control", control_);
    archive.sync("status", status_);
    archive.sync("protected_287", protected_287_);
    archive.sync("code_selector", pointers_.code_selector);
    archive.sync("code_offset", pointers_.code_offset);
    archive.sync("code_linear", pointers_.code_linear);
    archive.sync("data_selector", pointers_.data_selector);
    archive.sync("data_offset", pointers_.data_offset);
    archive.sync("data_linear", pointers_.data_linear);
    archive.sync("last_opcode", last_opcode_);
    archive.sync("clocks", clocks_);
  });
}

} // namespace vitrine::devices
