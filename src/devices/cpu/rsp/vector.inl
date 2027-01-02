// SPDX-License-Identifier: ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ e4500a5579214f1236e09016e2267b181cdbb859 ares/n64/rsp/{interpreter-vpu,rsp}.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

namespace vitrine::devices::rsp {

inline std::int64_t wrap48(std::int64_t value) {
  constexpr auto kSign = std::int64_t{1} << 47;
  return ((value + kSign) & (2 * kSign - 1)) - kSign;
}

inline std::uint16_t saturate(std::int64_t value) {
  return static_cast<std::uint16_t>(std::clamp<std::int64_t>(value, -32768, 32767));
}

template <unsigned op>
std::uint16_t product(unsigned vs, std::uint16_t a, std::uint16_t b, std::int64_t& acc) {
  const auto x = static_cast<std::int64_t>(static_cast<std::int16_t>(a));
  const auto y = static_cast<std::int64_t>(static_cast<std::int16_t>(b));
  constexpr bool add = op >= 8;
  constexpr unsigned kind = op & 7;
  if (kind <= 1) {
    acc = wrap48((add ? acc : 0x8000) + 2 * x * y);
    if (kind == 1) {
      return acc < 0 ? 0 : acc >= 0x80000000LL ? 65535 : static_cast<std::uint16_t>(acc >> 16);
    }
  } else if (kind == 2) {
    if ((acc < 0) == add) {
      acc = wrap48(acc + y * ((vs & 1) ? 65536 : 1));
    }
  } else if (kind == 3) {
    auto q = add ? acc >> 16 : x * y;
    if (add) {
      if ((q & 32) == 0) {
        q += q < 0 ? 32 : q >= 32 ? -32 : 0;
      }
    } else if (q < 0) {
      q += 31;
    }
    acc = q * 65536 + (add ? acc & 65535 : 0);
    return saturate(q >> 1) & 0xfff0;
  } else {
    std::int64_t term = 0;
    switch (kind) {
    case 4: term = (std::uint32_t{a} * b) >> 16; break;
    case 5: term = x * b; break;
    case 6: term = a * y; break;
    case 7: term = x * y * 65536; break;
    }
    acc = wrap48((add ? acc : 0) + term);
    if (kind == 4 || kind == 6) {
      if (add && acc != static_cast<std::int32_t>(acc)) {
        return acc < 0 ? 0 : 65535;
      }
      return static_cast<std::uint16_t>(acc);
    }
  }
  return saturate(acc >> 16);
}

// The two 512-entry ROMs use integer arithmetic only. Find the greatest
// square strictly below the threshold by testing one bit at a time.
struct DivisionTables {
  std::array<std::uint16_t, 512> reciprocal{}, root{};
  DivisionTables() {
    for (unsigned n = 0; n < 512; ++n) {
      const auto divisor = n + 512;
      reciprocal[n] = n == 0 ? 65535 : static_cast<std::uint16_t>((((1ULL << 34) / divisor) + 1) >> 8);
      const auto factor = divisor >> (n & 1);
      std::uint64_t value = 0;
      for (unsigned bit = 1 << 17; bit; bit >>= 1) {
        const auto trial = value | bit;
        if (trial * trial * factor < (1ULL << 44)) {
          value = trial;
        }
      }
      root[n] = static_cast<std::uint16_t>(value >> 1);
    }
  }
};

inline const DivisionTables kDivision;

inline void Processor::single_lane(const Instruction& i, const Vector& selected) {
  const unsigned lane = i.rd & 7;
  const auto source = state_.v[i.rt][i.rs & 7];
  auto& dest = state_.v[i.shift][lane];
  for (unsigned n = 0; n < 8; ++n) {
    auto& acc = state_.accumulator[n];
    acc = (acc & ~65535LL) | selected[n];
  }
  const auto op = i.immediate & 7;
  if (op == 3) {
    dest = selected[lane];
  } else if (op == 2 || op == 6) {
    state_.input = source;
    state_.double_precision = true;
    dest = state_.output;
  } else {
    const auto input = static_cast<std::int32_t>((op & 1) && state_.double_precision
        ? (std::uint32_t{state_.input} << 16) | source : extend(source, 0x8000));
    const unsigned mask = input < 0 ? 0xffffffff : 0;
    const unsigned magnitude = (static_cast<unsigned>(input) ^ mask) - (input > -32768 ? mask : 0);
    unsigned result = 0x7fffffff;
    if (input == -32768) {
      result = 0xffff0000;
    } else if (magnitude) {
      const unsigned shift = std::countl_zero(magnitude);
      const unsigned index = ((magnitude << shift) >> 22) & 511;
      const auto entry = op < 4 ? kDivision.reciprocal[index] : kDivision.root[(index & 510) | (shift & 1)];
      const unsigned exponent = op < 4 ? 31 - shift : (31 - shift) / 2;
      result = (((65536u | entry) << 14) >> exponent) ^ mask;
    }
    state_.double_precision = false;
    state_.output = static_cast<std::uint16_t>(result >> 16);
    dest = static_cast<std::uint16_t>(result);
  }
}

// One function for each operation, so that none is chosen anew for every lane.
inline void Processor::compute(const Instruction& i) {
  static constexpr auto kOperations = []<std::size_t... op>(std::index_sequence<op...>) {
    return std::array<void (Processor::*)(const Instruction&), 64>{&Processor::operate<op>...};
  }(std::make_index_sequence<64>{});
  (this->*kOperations[i.immediate & 63])(i);
}

template <unsigned op>
void Processor::operate(const Instruction& i) {
  if constexpr (op == 0x37 || op == 0x3f) {
    return;
  }
  const auto e = i.rs & 15;
  const unsigned mask = e < 2 ? 0 : e < 4 ? 1 : e < 8 ? 3 : 7;
  Vector selected{};
  for (unsigned n = 0; n < 8; ++n) {
    selected[n] = state_.v[i.rt][(n & ~mask) | (e & mask)];
  }
  if constexpr (op >= 0x30 && op <= 0x36) {
    single_lane(i, selected);
    return;
  }
  auto& dest = state_.v[i.shift];
  unsigned carry = 0, compare = 0, extension = 0;
  for (unsigned n = 0; n < 8; ++n) {
    const auto a = state_.v[i.rd][n], b = selected[n];
    auto& acc = state_.accumulator[n];
    if constexpr (op < 16) {
      dest[n] = product<op>(i.rd, a, b, acc);
      continue;
    }
    if constexpr (op == 0x1d) {
      dest[n] = e >= 8 && e <= 10 ? static_cast<std::uint16_t>(acc >> (16 * (10 - e))) : 0;
      continue;
    }
    const int x = static_cast<std::int16_t>(a), y = static_cast<std::int16_t>(b);
    const unsigned bit = 1u << n, high = bit << 8;
    const bool c = (state_.vco & bit) != 0, ne = (state_.vco & high) != 0;
    bool le = (state_.vcc & bit) != 0, ge = (state_.vcc & high) != 0;
    int value = 0;
    switch (op) {
    case 0x10: value = x + y + c; break;
    case 0x11: value = x - y - c; break;
    case 0x13: value = x < 0 ? -y : x > 0 ? y : 0; break;
    case 0x14:
      value = a + b;
      carry |= value > 65535 ? bit : 0;
      break;
    case 0x15:
      value = a - b;
      carry |= (a < b ? bit : 0) | (a != b ? high : 0);
      break;
    case 0x20:
    case 0x21:
    case 0x22:
    case 0x23: {
      const bool less = x < y || (x == y && c && ne);
      const bool equal = x == y && !ne;
      le = op == 0x20 ? less : op == 0x21 ? equal : op == 0x22 ? !equal : !less;
      ge = false;
      value = le ? a : b;
      break;
    }
    case 0x24:
      if (c) {
        if (!ne) {
          le = (state_.vce & bit) ? a + b <= 65536 : a + b == 0;
        }
        value = le ? -b : a;
      } else {
        if (!ne) {
          ge = a >= b;
        }
        value = ge ? b : a;
      }
      break;
    case 0x25:
    case 0x26: {
      const bool opposite = (x < 0) != (y < 0);
      const int diff = opposite ? x + y : x - y;
      le = opposite ? diff <= (op == 0x25 ? 0 : -1) : y < 0;
      ge = opposite ? y < 0 : diff >= 0;
      value = opposite ? (le ? (op == 0x25 ? -y : ~y) : x) : (ge ? y : x);
      if (op == 0x25) {
        carry |= (opposite ? bit : 0) | (diff != 0 && x != ~y ? high : 0);
        extension |= opposite && diff == -1 ? bit : 0;
      }
      break;
    }
    case 0x27: value = le ? a : b; break;
    case 0x28: value = a & b; break;
    case 0x29: value = ~(a & b); break;
    case 0x2a: value = a | b; break;
    case 0x2b: value = ~(a | b); break;
    case 0x2c: value = a ^ b; break;
    case 0x2d: value = ~(a ^ b); break;
    default:
      acc = (acc & ~65535LL) | static_cast<std::uint16_t>(x + y);
      dest[n] = 0;
      continue;
    }
    compare |= (le ? bit : 0) | (ge ? high : 0);
    acc = (acc & ~65535LL) | static_cast<std::uint16_t>(value);
    dest[n] = op <= 0x13 ? saturate(value) : static_cast<std::uint16_t>(value);
  }
  if (op == 0x10 || op == 0x11 || op == 0x14 || op == 0x15 || (op >= 0x20 && op <= 0x27)) {
    state_.vco = static_cast<std::uint16_t>(carry);
  }
  if (op >= 0x20 && op <= 0x26) {
    state_.vcc = static_cast<std::uint16_t>(compare);
  }
  if (op >= 0x24 && op <= 0x26) {
    state_.vce = static_cast<std::uint16_t>(extension);
  }
}

} // namespace vitrine::devices::rsp
