// SPDX-License-Identifier: ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ e4500a5579214f1236e09016e2267b181cdbb859 ares/n64/rsp/{rsp.hpp,rsp.cpp,decoder.cpp}
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstdint>

namespace vitrine::devices::rsp {

struct Pending {
  std::uint32_t scalar = 0, vector = 0;
  bool load = false;
  bool operator==(const Pending&) const = default;
};

struct Access {
  Pending writes;
  std::uint32_t scalar = 0, vector = 0, extra = 0;
  unsigned control = 0, control_write = 0;
  bool vu = false, store = false, branch = false, vnop = false, check_nop = false;

  bool pairs(const Access& other) const {
    if (vu == other.vu || branch || (control_write & other.control)) {
      return false;
    }
    const auto extra_reads = check_nop || !other.vnop ? other.extra : 0;
    return !(writes.vector & (other.vector | other.writes.vector | extra_reads));
  }
};

// Scalar ALU results bypass the register file. Only loads and moves to
// scalar registers need a pending destination in the dependency history.
constexpr Access access(unsigned op, unsigned rs, unsigned rt, unsigned rd, unsigned vd, unsigned fn) {
  Access a;
  const auto s = 1u << rs, t = 1u << rt, d = 1u << rd;
  if (op == 18 && rs >= 16) {
    a.vu = true;
    if (fn == 55 || fn == 63) {
      a.vnop = fn == 55;
      a.extra = a.vnop ? 1u << vd : 0;
      return a;
    }
    a.writes.vector = 1u << vd;
    if (fn != 29) {
      a.vector = t;
      if (fn >= 48 && fn <= 54) {
        a.extra = d;
      } else {
        a.vector |= d;
      }
    }
    if (fn == 16 || fn == 17 || fn == 20 || fn == 21) {
      a.control = 1;
    } else if (fn >= 32 && fn <= 39) {
      a.control = fn >= 36 && fn <= 38 ? 7 : 3;
    }
    a.control_write = a.control;
  } else if (op == 16 || op == 18) {
    a.writes.load = a.store = true;
    if (rs & 4) {
      a.scalar = t;
    } else {
      a.writes.scalar = t & ~1u;
    }
    if (op == 18) {
      if (rs == 0) {
        a.vector = d;
      } else if (rs == 4) {
        a.writes.vector = d;
        a.check_nop = true;
      } else {
        a.control = 1u << (rd & 3);
        a.control_write = rs == 6 ? a.control : 0;
      }
    }
  } else if (op == 50 || op == 58) {
    a.scalar = s;
    const auto group = rd == 11 ? 255u << (rt & 24) : t;
    if (op == 50) {
      a.writes.load = true;
      a.writes.vector = group;
      a.check_nop = rd == 11;
    } else {
      a.store = true;
      a.vector = group;
    }
  } else if (op >= 32 && op <= 39) {
    a.scalar = s;
    a.writes.scalar = t & ~1u;
    a.writes.load = true;
  } else if (op == 40 || op == 41 || op == 43) {
    a.scalar = s | t;
    a.store = true;
  } else if ((op >= 2 && op <= 7) || op == 72 || op == 73 || op == 77 || op >= 128) {
    a.branch = true;
    if (op != 2 && op != 3 && op != 77) {
      a.scalar = op == 4 || op == 5 ? s | t : s;
    }
  } else if (op >= 64) {
    a.scalar = op < 68 ? t : s | t;
  } else if (op != 15) {
    a.scalar = s;
  }
  return a;
}

struct Pipeline {
  std::array<Pending, 3> history{};
  bool single = false, taken = false, redirect = false;
  bool operator==(const Pipeline&) const = default;

  bool blocked(const Access& op) const {
    const auto scalar = history[0].scalar | history[1].scalar;
    const auto vector = history[0].vector | history[1].vector | history[2].vector;
    return (op.scalar & scalar) || (op.vector & vector) || (op.store && history[1].load);
  }

  void advance(Pending next = {}) {
    history[2] = history[1];
    history[1] = history[0];
    history[0] = next;
  }
};

} // namespace vitrine::devices::rsp
