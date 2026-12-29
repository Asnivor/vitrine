// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/recompiler/code_memory.h"
#include "devices/cpu/recompiler/code_pages.h"
#include "devices/cpu/recompiler/emitter.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <random>
#include <vector>

using namespace vitrine::devices::recompiler;

namespace {

constexpr std::size_t kCodeBytes = std::size_t{1} << 18;

struct State {
  std::uint64_t a = 0, b = 0, result = 0, flag = 0;
  std::array<std::uint32_t, 16> table{};
};
constexpr int kA = 0, kB = 8, kResult = 16, kFlag = 24, kTable = 32;

// Runs one piece of code that `make` writes, for many numbers, beside `expected`.
class Bench {
public:
  template <class Make>
  explicit Bench(Make make) {
    emitter_.begin(true);
    make(emitter_, Emitter::saved(0));
    emitter_.leave();
    code_ = reinterpret_cast<Frame>(emitter_.finish(memory_));
  }
  State run(std::uint64_t a, std::uint64_t b) const {
    State state{.a = a, .b = b};
    for (std::uint32_t index = 0; index < state.table.size(); ++index) {
      state.table[index] = index * 0x01020304;
    }
    REQUIRE(code_ != nullptr);
    code_(&state, nullptr);
    return state;
  }
  template <class Expected>
  void check(Expected expected) const {
    std::mt19937_64 numbers(1);
    constexpr std::array<std::uint64_t, 7> kCorners = {0,          1,          0x7FFFFFFF, 0x80000000,
                                                       0xFFFFFFFF, 0x80000001, 0xFFFFFFFFFFFFFFFFull};
    int wrong = 0;
    const auto one = [&](std::uint64_t a, std::uint64_t b) {
      const State state = run(a, b);
      wrong += expected(a, b, state) ? 0 : 1;
    };
    for (const std::uint64_t a : kCorners) {
      for (const std::uint64_t b : kCorners) {
        one(a, b);
      }
    }
    for (int count = 0; count < 2000; ++count) {
      const std::uint64_t a = numbers();
      const std::uint64_t b = numbers();
      one(a, b);
    }
    CHECK(wrong == 0);
  }

private:
  CodeMemory memory_{kCodeBytes};
  Emitter emitter_;
  Frame code_ = nullptr;
};

std::uint32_t low(std::uint64_t value) { return static_cast<std::uint32_t>(value); }
std::int32_t sign(std::uint64_t value) { return static_cast<std::int32_t>(static_cast<std::uint32_t>(value)); }

std::intptr_t helper(std::intptr_t a, std::intptr_t b, std::intptr_t c, std::intptr_t d) {
  return a + 2 * b + 3 * c + 4 * d;
}

} // namespace

TEST_CASE("Recompiler: sums and their flags are the ones of C++", "[recompiler]") {
  if (!Emitter::supported()) {
    SKIP("no code generator for this processor");
  }
  using enum Math;
  const auto both = [](Math math, When when) {
    return [math, when](Emitter& e, Operand state) {
      e.move(Size::k32, Emitter::scratch(0), Emitter::at(state, kA));
      e.math(math, Width::k32, Emitter::scratch(1), Emitter::scratch(0), Emitter::at(state, kB), when);
      e.set(Emitter::at(state, kFlag), when);
      e.move(Size::k32, Emitter::at(state, kResult), Emitter::scratch(1));
    };
  };
  Bench(both(kAdd, When::kCarry)).check([](auto a, auto b, const State& s) {
    const std::uint64_t sum = std::uint64_t{low(a)} + low(b);
    return low(s.result) == low(sum) && low(s.flag) == sum >> 32;
  });
  Bench(both(kAdd, When::kOverflow)).check([](auto a, auto b, const State& s) {
    const std::int64_t sum = std::int64_t{sign(a)} + sign(b);
    return low(s.flag) == (sum != sign(static_cast<std::uint64_t>(sum)) ? 1U : 0U);
  });
  Bench(both(kSubtract, When::kBelow)).check([](auto a, auto b, const State& s) {
    return low(s.result) == low(a) - low(b) && low(s.flag) == (low(a) < low(b) ? 1U : 0U);
  });
  Bench(both(kSubtract, When::kLess)).check([](auto a, auto b, const State& s) {
    return low(s.flag) == (sign(a) < sign(b) ? 1U : 0U);
  });
  Bench(both(kSubtract, When::kGreater)).check([](auto a, auto b, const State& s) {
    return low(s.flag) == (sign(a) > sign(b) ? 1U : 0U);
  });
  Bench(both(kAnd, When::kNotEqual)).check([](auto a, auto b, const State& s) {
    return low(s.result) == (low(a) & low(b)) && low(s.flag) == ((low(a) & low(b)) != 0 ? 1U : 0U);
  });
  Bench(both(kMultiply, When::kOverflow)).check([](auto a, auto b, const State& s) {
    const std::int64_t product = std::int64_t{sign(a)} * sign(b);
    return low(s.result) == low(static_cast<std::uint64_t>(product)) &&
           low(s.flag) == (product != sign(static_cast<std::uint64_t>(product)) ? 1U : 0U);
  });
}

TEST_CASE("Recompiler: a carry goes from one sum into the next", "[recompiler]") {
  if (!Emitter::supported()) {
    SKIP("no code generator for this processor");
  }
  // Two halves make a sum of 64 bits.
  Bench([](Emitter& e, Operand state) {
    e.move(Size::k32, Emitter::scratch(0), Emitter::at(state, kA));
    e.math(Math::kAdd, Width::k32, Emitter::scratch(0), Emitter::scratch(0), Emitter::at(state, kB), When::kCarry);
    e.move(Size::k32, Emitter::scratch(1), Emitter::at(state, kA + 4));
    e.math(Math::kAddCarry, Width::k32, Emitter::scratch(1), Emitter::scratch(1), Emitter::at(state, kB + 4),
           When::kCarry);
    e.set(Emitter::at(state, kFlag), When::kCarry);
    e.move(Size::k32, Emitter::at(state, kResult), Emitter::scratch(0));
    e.move(Size::k32, Emitter::at(state, kResult + 4), Emitter::scratch(1));
  }).check([](auto a, auto b, const State& s) { return s.result == a + b && low(s.flag) == (a + b < a ? 1U : 0U); });
}

TEST_CASE("Recompiler: shifts, bytes, products and choices are the ones of C++", "[recompiler]") {
  if (!Emitter::supported()) {
    SKIP("no code generator for this processor");
  }
  const auto shift = [](Math math) {
    return [math](Emitter& e, Operand state) {
      e.move(Size::k32, Emitter::scratch(0), Emitter::at(state, kA));
      e.math(Math::kAnd, Width::k32, Emitter::scratch(3), Emitter::at(state, kB), Emitter::number(31));
      e.math(math, Width::k32, Emitter::scratch(0), Emitter::scratch(0), Emitter::scratch(3));
      e.move(Size::k32, Emitter::at(state, kResult), Emitter::scratch(0));
    };
  };
  Bench(shift(Math::kShiftLeft)).check([](auto a, auto b, const State& s) {
    return low(s.result) == low(a) << (b & 31);
  });
  Bench(shift(Math::kShiftRight)).check([](auto a, auto b, const State& s) {
    return low(s.result) == low(a) >> (b & 31);
  });
  Bench(shift(Math::kShiftRightSigned)).check([](auto a, auto b, const State& s) {
    return sign(s.result) == sign(a) >> (b & 31);
  });
  Bench(shift(Math::kRotateLeft)).check([](auto a, auto b, const State& s) {
    return low(s.result) == std::rotl(low(a), static_cast<int>(b & 31));
  });
  for (const bool is_signed : {false, true}) {
    Bench([is_signed](Emitter& e, Operand state) {
      e.high_product(is_signed, Emitter::at(state, kResult), Emitter::at(state, kA), Emitter::at(state, kB));
    }).check([is_signed](auto a, auto b, const State& s) {
      const std::uint64_t product = is_signed ? static_cast<std::uint64_t>(std::int64_t{sign(a)} * sign(b))
                                              : std::uint64_t{low(a)} * low(b);
      return low(s.result) == low(product >> 32);
    });
  }
  Bench([](Emitter& e, Operand state) {
    e.move(Size::k32, Emitter::scratch(0), Emitter::at(state, kA));
    e.turn_bytes(Size::k32, Emitter::scratch(1), Emitter::scratch(0));
    e.move(Size::k32, Emitter::at(state, kResult), Emitter::scratch(1));
    e.turn_bytes(Size::kS16, Emitter::scratch(1), Emitter::scratch(0));
    e.move(Size::k32, Emitter::at(state, kFlag), Emitter::scratch(1));
  }).check([](auto a, auto /*b*/, const State& s) {
    const std::uint32_t v = low(a);
    const std::uint32_t half = (v & 0xFF) << 8 | (v >> 8 & 0xFF);
    return low(s.result) == (v >> 24 | (v >> 8 & 0xFF00) | (v << 8 & 0xFF0000) | v << 24) &&
           low(s.flag) == ((half & 0x8000) != 0 ? half | 0xFFFF0000 : half);
  });
  Bench([](Emitter& e, Operand state) {
    e.move(Size::k32, Emitter::scratch(0), Emitter::at(state, kA));
    e.move(Size::k32, Emitter::scratch(1), Emitter::at(state, kB));
    e.test(Math::kSubtract, Width::k32, Emitter::scratch(0), Emitter::scratch(1), When::kAbove);
    e.select(When::kAbove, Emitter::scratch(2), Emitter::scratch(0), Emitter::scratch(1));
    e.move(Size::k32, Emitter::at(state, kResult), Emitter::scratch(2));
    e.leading_zeros(Emitter::scratch(2), Emitter::scratch(0));
    e.move(Size::k32, Emitter::at(state, kFlag), Emitter::scratch(2));
  }).check([](auto a, auto b, const State& s) {
    return low(s.result) == std::max(low(a), low(b)) &&
           low(s.flag) == static_cast<std::uint32_t>(std::countl_zero(low(a)));
  });
}

TEST_CASE("Recompiler: a call keeps the saved registers and a table is read by an index", "[recompiler]") {
  if (!Emitter::supported()) {
    SKIP("no code generator for this processor");
  }
  Bench([](Emitter& e, Operand state) {
    const int last = Emitter::saved_count() - 1;
    for (int index = 1; index <= last; ++index) {
      e.move(Size::k64, Emitter::saved(index), Emitter::number(index));
    }
    e.move(Size::kU8, Emitter::scratch(0), Emitter::at(state, kA));
    e.move(Size::kS16, Emitter::scratch(1), Emitter::at(state, kB));
    e.move(Size::k64, Emitter::scratch(2), Emitter::number(1000));
    e.move(Size::k64, Emitter::scratch(3), Emitter::number(-5));
    e.call(reinterpret_cast<const void*>(&helper), 4);
    for (int index = 1; index <= last; ++index) {
      e.math(Math::kAdd, Width::k64, Emitter::scratch(0), Emitter::scratch(0), Emitter::saved(index));
    }
    e.move(Size::k64, Emitter::at(state, kResult), Emitter::scratch(0));
    e.math(Math::kAnd, Width::k32, Emitter::scratch(1), Emitter::at(state, kA), Emitter::number(15));
    e.move(Size::kU32, Emitter::scratch(1), Emitter::scratch(1));
    e.math(Math::kAdd, Width::k64, Emitter::scratch(2), state, Emitter::number(kTable));
    e.move(Size::k32, Emitter::scratch(0), Emitter::at(Emitter::scratch(2), Emitter::scratch(1), 2));
    e.move(Size::k32, Emitter::at(state, kFlag), Emitter::scratch(0));
  }).check([](auto a, auto b, const State& s) {
    const int last = Emitter::saved_count() - 1;
    const auto half = static_cast<std::int16_t>(static_cast<std::uint16_t>(b));
    const std::int64_t sum = helper(static_cast<std::intptr_t>(a & 0xFF), half, 1000, -5) + last * (last + 1) / 2;
    return static_cast<std::int64_t>(s.result) == sum && low(s.flag) == static_cast<std::uint32_t>(a & 15) * 0x01020304;
  });
}

TEST_CASE("Recompiler: pieces of code jump to each other through a page's entries", "[recompiler]") {
  if (!Emitter::supported()) {
    SKIP("no code generator for this processor");
  }
  CodeMemory memory(kCodeBytes);
  if (!memory.available()) {
    SKIP("this system doesn't allow code made at run time");
  }
  Emitter emitter;
  const Operand state = Emitter::saved(0);
  // The frame: goes to the code it is given, and has the way back.
  emitter.begin(true);
  emitter.go(Emitter::saved(1));
  const Label back = emitter.label();
  emitter.leave();
  const auto enter = reinterpret_cast<Frame>(emitter.finish(memory));
  REQUIRE(enter != nullptr);
  const void* const leave = emitter.address_of(back);
  memory.keep();

  using Pages = CodePages<2>;
  Pages pages(2, leave);
  alignas(16) static constexpr std::array<std::uint8_t, 16> kGuest{};
  Pages::Page* page = pages.take(kGuest.data(), 7);
  REQUIRE(page != nullptr);

  // Three blocks in a ring; the first counts down and ends it.
  const auto block = [&](std::size_t place, int adds, std::size_t next, bool counts) {
    emitter.begin();
    if (counts) {
      emitter.math(Math::kSubtract, Width::k64, Emitter::at(state, kA), Emitter::at(state, kA), Emitter::number(1),
                   When::kEqual);
      Emitter::to(emitter.jump_if(When::kEqual), leave);
    }
    emitter.math(Math::kAdd, Width::k64, Emitter::at(state, kResult), Emitter::at(state, kResult),
                 Emitter::number(adds));
    emitter.go(Emitter::address(&page->entries[next]));
    page->entries[place] = emitter.finish(memory);
    REQUIRE(page->entries[place] != nullptr);
    Pages::mark(*page, place, 4);
  };
  block(0, 1, 100, true);
  block(100, 10, 200, false);
  block(200, 100, 0, false);
  State run{.a = 1001};
  enter(&run, page->entries[0]);
  CHECK(run.result == 1000 * 111);

  // A write beside the blocks changes nothing, one into them drops the page's.
  CHECK_FALSE(pages.written(kGuest.data(), 50 * 4, 4));
  CHECK(page->entries[100] != leave);
  CHECK_FALSE(pages.written(kGuest.data() + 1, 0, 4));
  CHECK(pages.written(kGuest.data(), 102 * 4 + 3, 4));
  CHECK(page->entries[100] == leave);
  CHECK_FALSE(pages.written(kGuest.data(), 0, 4));
  // So does another key.
  page->entries[5] = kGuest.data();
  CHECK(pages.take(kGuest.data(), 7)->entries[5] == kGuest.data());
  CHECK(pages.take(kGuest.data(), 8)->entries[5] == leave);
  CHECK(pages.take(kGuest.data() + 1, 7) != nullptr);
  CHECK(pages.take(kGuest.data() + 2, 7) == nullptr);
  pages.clear();
  CHECK(pages.find(kGuest.data()) == nullptr);
  CHECK(pages.take(kGuest.data() + 2, 7) != nullptr);

  // Full memory is no accident: there is no code, and after a drop there is again.
  const std::size_t kept = memory.used();
  int made = 0;
  const auto fill = [&] {
    emitter.begin();
    for (int count = 0; count < 200; ++count) {
      emitter.math(Math::kAdd, Width::k64, Emitter::at(state, kResult), Emitter::at(state, kResult),
                   Emitter::number(1));
    }
    Emitter::to(emitter.jump(), leave);
    return emitter.finish(memory);
  };
  while (fill() != nullptr) {
    ++made;
    REQUIRE(made < 10000);
  }
  CHECK(made > 10);
  CHECK(memory.used() > kept);
  memory.drop();
  CHECK(memory.used() < kept);
  const void* const again = fill();
  REQUIRE(again != nullptr);
  State after{};
  enter(&after, again);
  CHECK(after.result == 200);
}
