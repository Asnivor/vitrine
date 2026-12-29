// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Arithmetic and the flags, the ones Intel leaves undefined included where the chips are known. Included by x86_core.h.

#pragma once

#include <bit>
#include <limits>

namespace vitrine::devices {

namespace x86_detail {

template <class T>
inline constexpr int kBits = static_cast<int>(sizeof(T) * 8);

template <class T>
using Signed = std::make_signed_t<T>;

template <class T>
constexpr std::uint32_t top_bit(T value) {
  return static_cast<std::uint32_t>(value >> (kBits<T> - 1)) & 1;
}

template <class T>
constexpr std::uint32_t sign_extend(T value) {
  return static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<Signed<T>>(value)));
}

// Of a signed value.
template <class T>
constexpr std::uint32_t magnitude(T value) {
  return top_bit(value) != 0 ? static_cast<T>(T{0} - value) : value;
}

} // namespace x86_detail

template <class Link, X86Model kModel>
std::uint32_t X86Core<Link, kModel>::flags() const {
  constexpr std::uint32_t kFixed = k186 ? 0xF002 : 0x0002;
  return kFixed | system_flags_ | status_.carry | (status_.overflow << 11) | (status_.auxiliary << 4) |
         (status_.zero == 0 ? x86::kZero : 0U) | ((status_.sign >> 31) << 7) | x86::kParityFlag[status_.parity & 0xFF];
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::set_flags(std::uint32_t value) {
  constexpr std::uint32_t kControl = x86::kTrap | x86::kInterrupt | x86::kDirection;
  constexpr std::uint32_t kSystem = kControl | (kProtected ? x86::kIoPrivilege | x86::kNestedTask : 0U) |
                                    (k32 ? x86::kResume | x86::kVirtual86 : 0U) |
                                    (k486 ? x86::kAlignment | x86::kIdentify : 0U);
  const bool was_virtual = virtual_mode();
  system_flags_ = value & kSystem;
  status_.carry = value & 1;
  status_.overflow = (value >> 11) & 1;
  status_.auxiliary = (value >> 4) & 1;
  status_.zero = (value & x86::kZero) != 0 ? 0 : 1;
  status_.sign = (value & x86::kSign) << 24;
  status_.parity = (value & x86::kParity) != 0 ? 0 : 1;
  if (was_virtual != virtual_mode()) {
    update_segments();
  }
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::set_result(T value) {
  status_.zero = value;
  status_.sign = x86_detail::sign_extend(value);
  status_.parity = value;
}

template <class Link, X86Model kModel>
template <class T>
T X86Core<Link, kModel>::add(T a, T b, std::uint32_t carry) {
  const std::uint64_t sum = static_cast<std::uint64_t>(a) + b + carry;
  const T value = static_cast<T>(sum);
  status_.carry = static_cast<std::uint32_t>(sum >> x86_detail::kBits<T>) & 1;
  status_.overflow = x86_detail::top_bit<T>(static_cast<T>((a ^ value) & (b ^ value)));
  status_.auxiliary = (static_cast<std::uint32_t>(a ^ b ^ value) >> 4) & 1;
  set_result(value);
  return value;
}

template <class Link, X86Model kModel>
template <class T>
T X86Core<Link, kModel>::subtract(T a, T b, std::uint32_t borrow) {
  const std::uint64_t difference = static_cast<std::uint64_t>(a) - b - borrow;
  const T value = static_cast<T>(difference);
  status_.carry = static_cast<std::uint32_t>(difference >> 63);
  status_.overflow = x86_detail::top_bit<T>(static_cast<T>((a ^ b) & (a ^ value)));
  status_.auxiliary = (static_cast<std::uint32_t>(a ^ b ^ value) >> 4) & 1;
  set_result(value);
  return value;
}

template <class Link, X86Model kModel>
template <class T>
T X86Core<Link, kModel>::logic(T value) {
  status_.carry = status_.overflow = status_.auxiliary = 0;
  set_result(value);
  return value;
}

template <class Link, X86Model kModel>
template <class T>
T X86Core<Link, kModel>::increment(T value) {
  const std::uint32_t carry = status_.carry;
  const T sum = add<T>(value, 1);
  status_.carry = carry;
  return sum;
}

template <class Link, X86Model kModel>
template <class T>
T X86Core<Link, kModel>::decrement(T value) {
  const std::uint32_t carry = status_.carry;
  const T difference = subtract<T>(value, 1);
  status_.carry = carry;
  return difference;
}

// ADD OR ADC SBB AND SUB XOR CMP
template <class Link, X86Model kModel>
template <class T>
T X86Core<Link, kModel>::arithmetic(int operation, T a, T b) {
  switch (operation) {
  case 0:
    return add<T>(a, b);
  case 1:
    return logic<T>(static_cast<T>(a | b));
  case 2:
    return add<T>(a, b, status_.carry);
  case 3:
    return subtract<T>(a, b, status_.carry);
  case 4:
    return logic<T>(static_cast<T>(a & b));
  case 6:
    return logic<T>(static_cast<T>(a ^ b));
  default:
    return subtract<T>(a, b);
  }
}

// ROL ROR RCL RCR SHL SHR SHL SAR. OF is what the last turn of a one-bit shifter leaves.
template <class Link, X86Model kModel>
template <class T>
T X86Core<Link, kModel>::shift(int operation, T value, int count) {
  constexpr int kBits = x86_detail::kBits<T>;
  count &= 31;
  if (count == 0) {
    return value;
  }
  const std::uint64_t wide = value;
  T shifted = value;
  switch (operation) {
  case 0: {
    const int turn = count % kBits;
    shifted = turn == 0 ? value : static_cast<T>((wide << turn) | (wide >> (kBits - turn)));
    status_.carry = shifted & 1;
    status_.overflow = x86_detail::top_bit(shifted) ^ status_.carry;
    return shifted;
  }
  case 1: {
    const int turn = count % kBits;
    shifted = turn == 0 ? value : static_cast<T>((wide >> turn) | (wide << (kBits - turn)));
    status_.carry = x86_detail::top_bit(shifted);
    status_.overflow = x86_detail::top_bit<T>(static_cast<T>(shifted ^ (shifted << 1)));
    return shifted;
  }
  case 2: {
    for (int turn = count % (kBits + 1); turn > 0; --turn) {
      const std::uint32_t out = x86_detail::top_bit(shifted);
      shifted = static_cast<T>((shifted << 1) | status_.carry);
      status_.carry = out;
    }
    status_.overflow = x86_detail::top_bit(shifted) ^ status_.carry;
    return shifted;
  }
  case 3: {
    for (int turn = count % (kBits + 1); turn > 0; --turn) {
      const std::uint32_t out = shifted & 1;
      shifted = static_cast<T>((shifted >> 1) | (static_cast<T>(status_.carry) << (kBits - 1)));
      status_.carry = out;
    }
    status_.overflow = x86_detail::top_bit<T>(static_cast<T>(shifted ^ (shifted << 1)));
    return shifted;
  }
  case 5:
    shifted = count >= kBits ? T{0} : static_cast<T>(wide >> count);
    // Past the operand's width the 80386's count wraps as far as CF is concerned.
    status_.carry = count <= kBits              ? static_cast<std::uint32_t>(wide >> (count - 1)) & 1
                    : k32 && count % kBits == 0 ? x86_detail::top_bit(value)
                                                : 0;
    status_.overflow = x86_detail::top_bit<T>(static_cast<T>(shifted ^ (shifted << 1)));
    break;
  case 7: {
    const auto extended = static_cast<std::int64_t>(static_cast<x86_detail::Signed<T>>(value));
    shifted = static_cast<T>(extended >> count);
    status_.carry = static_cast<std::uint32_t>(extended >> (count - 1)) & 1;
    status_.overflow = 0;
    break;
  }
  default:
    shifted = count >= kBits ? T{0} : static_cast<T>(wide << count);
    status_.carry = count <= kBits              ? static_cast<std::uint32_t>(wide >> (kBits - count)) & 1
                    : k32 && count % kBits == 0 ? value & 1
                                                : 0;
    status_.overflow = x86_detail::top_bit(shifted) ^ status_.carry;
    break;
  }
  if constexpr (k286) { // a shift to the left is an addition
    status_.auxiliary = operation == 5 || operation == 7 ? 1 : (static_cast<std::uint32_t>(shifted) >> 4) & 1;
  } else {
    status_.auxiliary = k32 ? 1 : 0;
  }
  set_result(shifted);
  return shifted;
}

// SHLD and SHRD.
template <class Link, X86Model kModel>
template <class T>
T X86Core<Link, kModel>::shift_double(bool right, T value, T filler, int count) {
  count &= 31;
  if (count == 0) {
    return value;
  }
  T shifted = 0;
  if constexpr (sizeof(T) == 4) {
    const std::uint64_t both =
        right ? (static_cast<std::uint64_t>(filler) << 32) | value : (static_cast<std::uint64_t>(value) << 32) | filler;
    shifted = static_cast<T>(right ? both >> count : both >> (32 - count));
    status_.carry = static_cast<std::uint32_t>(both >> (right ? count - 1 : 64 - count)) & 1;
  } else {
    // Counts over 16 go on into the filler again.
    const std::uint64_t v = value;
    const std::uint64_t f = filler;
    const std::uint64_t all = right ? (f << 32) | (f << 16) | v : (v << 32) | (f << 16) | f;
    shifted = static_cast<T>(right ? all >> count : all >> (32 - count));
    status_.carry = static_cast<std::uint32_t>(all >> (right ? count - 1 : 48 - count)) & 1;
  }
  status_.overflow = right ? x86_detail::top_bit<T>(static_cast<T>(shifted ^ (shifted << 1)))
                           : x86_detail::top_bit(shifted) ^ status_.carry;
  status_.auxiliary = 1;
  set_result(shifted);
  return shifted;
}

// ---- multiplication and division, of the accumulator ----

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::set_product_flags(T high, bool overflow) {
  if constexpr (k286) { // from the last addition, into the product's high half
    set_result(high);
    status_.auxiliary = 1;
  }
  status_.carry = status_.overflow = overflow ? 1 : 0;
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::multiply(T value) {
  charge_multiplier(value);
  using Wide = x86_detail::Double<T>;
  const Wide product = static_cast<Wide>(static_cast<Wide>(reg<T>(kAx)) * value);
  const T high = static_cast<T>(product >> x86_detail::kBits<T>);
  if constexpr (sizeof(T) == 1) {
    set_reg<std::uint16_t>(kAx, product);
  } else {
    set_reg<T>(kAx, static_cast<T>(product));
    set_reg<T>(kDx, high);
  }
  set_product_flags<T>(high, high != 0);
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::multiply_signed(T value) {
  charge_multiplier(x86_detail::magnitude(value));
  using Wide = x86_detail::Double<T>;
  using SignedWide = std::make_signed_t<Wide>;
  using S = x86_detail::Signed<T>;
  const auto product =
      static_cast<SignedWide>(static_cast<SignedWide>(static_cast<S>(reg<T>(kAx))) * static_cast<S>(value));
  if constexpr (sizeof(T) == 1) {
    set_reg<std::uint16_t>(kAx, static_cast<std::uint16_t>(product));
  } else {
    set_reg<T>(kAx, static_cast<T>(product));
    set_reg<T>(kDx, static_cast<T>(static_cast<Wide>(product) >> x86_detail::kBits<T>));
  }
  set_product_flags<T>(static_cast<T>(static_cast<Wide>(product) >> x86_detail::kBits<T>),
                       product != static_cast<S>(product));
}

template <class Link, X86Model kModel>
template <class T>
T X86Core<Link, kModel>::multiply_signed(T a, T b) {
  charge_multiplier(x86_detail::magnitude(b));
  using S = x86_detail::Signed<T>;
  const std::int64_t product = static_cast<std::int64_t>(static_cast<S>(a)) * static_cast<S>(b);
  set_product_flags<T>(static_cast<T>(product >> x86_detail::kBits<T>), product != static_cast<S>(product));
  return static_cast<T>(product);
}

template <class Link, X86Model kModel>
template <class T>
x86_detail::Double<T> X86Core<Link, kModel>::dividend() const {
  using Wide = x86_detail::Double<T>;
  if constexpr (sizeof(T) == 1) {
    return reg<std::uint16_t>(kAx);
  } else {
    return static_cast<Wide>((static_cast<Wide>(reg<T>(kDx)) << x86_detail::kBits<T>) | reg<T>(kAx));
  }
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::set_quotient(T quotient, T remainder) {
  if constexpr (sizeof(T) == 1) {
    set_reg<std::uint8_t>(0, quotient);
    set_reg<std::uint8_t>(4, remainder);
  } else {
    set_reg<T>(kAx, quotient);
    set_reg<T>(kDx, remainder);
  }
}

// The flags that the 80286 pushes for a division that doesn't fit: those of its last trial subtraction. This and the
// other flags of its divisions follow 286_DIVISION.md of the SingleStepTests suite.
template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::set_division_fault_flags(x86_detail::Double<T> value, T divisor) {
  constexpr int kBits = x86_detail::kBits<T>;
  std::uint64_t partial = value >> kBits;
  for (int bit = kBits - 1; bit > 0; --bit) {
    if (partial >= divisor) {
      partial -= divisor;
    }
    partial = ((partial << 1) | ((value >> bit) & 1)) & ((std::uint64_t{2} << kBits) - 1);
  }
  static_cast<void>(subtract<T>(static_cast<T>(partial), divisor));
  saved_status_ = status_;
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::divide(T divisor) {
  using Wide = x86_detail::Double<T>;
  if (faulted_) {
    return;
  }
  const Wide value = dividend<T>();
  if (static_cast<T>(value >> x86_detail::kBits<T>) >= divisor) {
    if constexpr (kBitwiseDivider) {
      set_division_fault_flags<T>(value, divisor);
    }
    raise(kDivideError);
    return;
  }
  const T quotient = static_cast<T>(value / divisor);
  const T remainder = static_cast<T>(value % divisor);
  set_quotient<T>(quotient, remainder);
  if constexpr (k286) {
    set_result(remainder);
    status_.auxiliary = 1;
    const bool carries = static_cast<Wide>(static_cast<Wide>(remainder) + divisor) > std::numeric_limits<T>::max();
    status_.carry = status_.overflow = (quotient & 1) == 0 || carries ? 1 : 0;
  }
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::divide_signed(T divisor) {
  using Wide = x86_detail::Double<T>;
  if (faulted_) {
    return;
  }
  if constexpr (kBitwiseDivider) {
    divide_signed_bitwise<T>(divisor);
  } else {
    // By magnitudes, so that the most negative dividend is no special case.
    const Wide value = dividend<T>();
    const bool negative_dividend = x86_detail::top_bit(value) != 0;
    const bool negative_divisor = x86_detail::top_bit(divisor) != 0;
    const bool negative_quotient = negative_dividend != negative_divisor;
    const std::uint64_t magnitude = negative_dividend ? static_cast<Wide>(Wide{0} - value) : value;
    const std::uint64_t by = negative_divisor ? static_cast<T>(T{0} - divisor) : divisor;
    constexpr std::uint64_t kLimit = std::uint64_t{1} << (x86_detail::kBits<T> - 1);
    if (by == 0) {
      raise(kDivideError);
      return;
    }
    const std::uint64_t quotient = magnitude / by;
    const std::uint64_t remainder = magnitude % by;
    const bool fits = quotient < kLimit || (negative_quotient && quotient == kLimit);
    if (!fits) {
      raise(kDivideError);
      return;
    }
    const T signed_remainder = static_cast<T>(negative_dividend ? 0 - remainder : remainder);
    set_quotient<T>(static_cast<T>(negative_quotient ? 0 - quotient : quotient), signed_remainder);
  }
}

// The 80286's and 80386's IDIV a bit at a time, as the divider does it. The remainder loses its top bit in every
// shift, so some quotients that don't fit come out as -128 (or -32768) without a fault. The flags come from the same
// steps.
// Derived from: SingleStepTests/80286 @ 9cfe9fa10a reference_impl/division286.py (MIT)
template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::divide_signed_bitwise(T divisor) {
  constexpr int kBits = x86_detail::kBits<T>;
  constexpr std::uint64_t kMask = std::numeric_limits<T>::max();
  const auto value = dividend<T>();
  const bool negative = x86_detail::top_bit(value) != 0;
  const bool negative_divisor = x86_detail::top_bit(divisor) != 0;
  const bool subtracts = negative == negative_divisor;
  const std::uint64_t addend = subtracts ? kMask + 1 - divisor : divisor;
  auto remainder = static_cast<std::uint64_t>(value >> kBits);
  std::uint64_t quotient = 0;
  for (int bit = kBits - 1; bit >= 0; --bit) {
    remainder = ((remainder << 1) & kMask) | (static_cast<std::uint64_t>(value >> bit) & 1);
    const std::uint64_t trial = remainder + addend;
    const bool accepted = (trial > kMask) != negative;
    if (accepted) {
      remainder = trial & kMask;
    }
    quotient = (quotient << 1) | (accepted ? 1 : 0);
  }
  // One more trial corrects the remainder of a negative dividend.
  const std::uint64_t trial = remainder + addend;
  if ((trial & kMask) == 0) {
    remainder = 0;
    ++quotient;
  }
  set_result(static_cast<T>(remainder));
  status_.auxiliary = 1;
  status_.carry = status_.overflow = (trial > kMask) != subtracts ? 1 : 0;
  const std::uint64_t largest = (std::uint64_t{1} << (kBits - 1)) - (subtracts ? 1 : 0);
  if (divisor == 0 || quotient > largest) {
    saved_status_ = status_;
    raise(kDivideError);
    return;
  }
  set_quotient<T>(static_cast<T>(subtracts ? quotient : 0 - quotient), static_cast<T>(remainder));
}

// ---- decimal ----

// DAA and DAS.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::adjust_decimal(bool subtraction) {
  const auto before = reg<std::uint8_t>(0);
  const bool low = (before & 0x0F) > 9 || status_.auxiliary != 0;
  const bool high = before > 0x99 || status_.carry != 0;
  const auto correction = static_cast<std::uint8_t>((low ? 0x06 : 0) | (high ? 0x60 : 0));
  const std::uint8_t after =
      subtraction ? subtract<std::uint8_t>(before, correction) : add<std::uint8_t>(before, correction);
  // A borrow or carry out of the low correction alone counts too.
  const bool low_carry = subtraction ? low && before < 6 : low && before > 0xF9;
  status_.carry = high || low_carry ? 1 : 0;
  status_.auxiliary = low ? 1 : 0;
  set_reg<std::uint8_t>(0, after);
}

// AAA and AAS. From the 80286 on the correction works on all of AX.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::adjust_ascii(bool subtraction) {
  const auto before = reg<std::uint16_t>(kAx);
  const bool adjust = (before & 0x0F) > 9 || status_.auxiliary != 0;
  std::uint16_t after = before;
  if (adjust) {
    if constexpr (k186) {
      const auto low = static_cast<std::uint8_t>(subtraction ? before - 6 : before + 6);
      const auto high = static_cast<std::uint8_t>((before >> 8) + (subtraction ? -1 : 1));
      after = static_cast<std::uint16_t>((high << 8) | low);
    } else {
      after = static_cast<std::uint16_t>(subtraction ? before - 0x106 : before + 0x106);
    }
  }
  const auto low = static_cast<std::uint8_t>(before);
  const auto correction = static_cast<std::uint8_t>(adjust ? 6 : 0);
  static_cast<void>(subtraction ? subtract<std::uint8_t>(low, correction) : add<std::uint8_t>(low, correction));
  status_.carry = status_.auxiliary = adjust ? 1 : 0;
  set_reg<std::uint16_t>(kAx, static_cast<std::uint16_t>(after & 0xFF0F));
}

template <class Link, X86Model kModel>
bool X86Core<Link, kModel>::condition(int code) const {
  const bool sign = (status_.sign >> 31) != 0;
  const bool overflow = status_.overflow != 0;
  const bool zero = status_.zero == 0;
  bool met = false;
  switch (code >> 1) {
  case 0:
    met = overflow;
    break;
  case 1:
    met = status_.carry != 0;
    break;
  case 2:
    met = zero;
    break;
  case 3:
    met = status_.carry != 0 || zero;
    break;
  case 4:
    met = sign;
    break;
  case 5:
    met = x86::kParityFlag[status_.parity & 0xFF] != 0;
    break;
  case 6:
    met = sign != overflow;
    break;
  default:
    met = zero || sign != overflow;
    break;
  }
  return met != ((code & 1) != 0);
}

} // namespace vitrine::devices
