// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>
#include <cstdlib>
#include <limits>

namespace vitrine::cores::zx {

// .NET's seeded System.Random (Knuth's subtractive generator, as .NET keeps it for seeded use),
// so the 48K's power-on screen garbage, which ZXHawk draws from `new Random(4)`, is identical.
class NetRandom {
public:
  explicit NetRandom(int seed) {
    constexpr int kMSeed = 161803398;
    const int subtraction = seed == std::numeric_limits<int>::min() ? kMBig : std::abs(seed);
    int mj = kMSeed - subtraction;
    seed_[55] = mj;
    int mk = 1;
    for (int i = 1; i < 55; ++i) {
      const int ii = (21 * i) % 55;
      seed_[static_cast<std::size_t>(ii)] = mk;
      mk = mj - mk;
      if (mk < 0) {
        mk += kMBig;
      }
      mj = seed_[static_cast<std::size_t>(ii)];
    }
    for (int k = 1; k < 5; ++k) {
      for (int i = 1; i < 56; ++i) {
        auto& s = seed_[static_cast<std::size_t>(i)];
        s -= seed_[static_cast<std::size_t>(1 + (i + 30) % 55)];
        if (s < 0) {
          s += kMBig;
        }
      }
    }
  }

  // Next(maxValue): [0, maxValue)
  int next(int max_value) { return static_cast<int>(sample() * max_value); }

private:
  static constexpr int kMBig = std::numeric_limits<int>::max();

  double sample() { return internal_sample() * (1.0 / kMBig); }
  int internal_sample() {
    if (++inext_ >= 56) {
      inext_ = 1;
    }
    if (++inextp_ >= 56) {
      inextp_ = 1;
    }
    int ret = seed_[static_cast<std::size_t>(inext_)] - seed_[static_cast<std::size_t>(inextp_)];
    if (ret == kMBig) {
      --ret;
    }
    if (ret < 0) {
      ret += kMBig;
    }
    seed_[static_cast<std::size_t>(inext_)] = ret;
    return ret;
  }

  std::array<int, 56> seed_{};
  int inext_ = 0;
  int inextp_ = 21;
};

} // namespace vitrine::cores::zx
