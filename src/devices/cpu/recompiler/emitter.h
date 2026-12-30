// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

struct sljit_compiler;
struct sljit_jump;
struct sljit_label;

namespace vitrine::devices::recompiler {

class CodeMemory;

// A register of the host, a number, or a place in memory.
struct Operand {
  std::int32_t kind = 0;
  std::intptr_t value = 0;
};

enum class Width : std::uint8_t { k32, k64 };
// What is moved: a narrower value fills the whole register, with zeros (U) or its sign (S).
enum class Size : std::uint8_t { k32, k64, kU8, kS8, kU16, kS16, kU32, kS32 };
enum class Math : std::uint8_t {
  kAdd,
  kAddCarry, // with the carry of the operation just before
  kSubtract,
  kSubtractBorrow,
  kMultiply,
  kAnd,
  kOr,
  kXor,
  kShiftLeft, // by less than the width
  kShiftRight,
  kShiftRightSigned,
  kRotateLeft,
};
enum class When : std::uint8_t {
  kEqual,
  kNotEqual,
  kBelow, // unsigned
  kNotBelow,
  kAbove,
  kNotAbove,
  kLess, // signed
  kNotLess,
  kGreater,
  kNotGreater,
  kOverflow,
  kNoOverflow,
  kCarry,
  kNoCarry,
};

struct Jump {
  sljit_jump* at = nullptr;
};
struct Label {
  sljit_label* at = nullptr;
};

// What leaves with leave() returns scratch(0).
using Frame = std::intptr_t (*)(void* state, const void* code);
[[nodiscard]] inline Frame as_frame(const void* code) { return reinterpret_cast<Frame>(const_cast<void*>(code)); }

// Writes the host's instructions, for x86-64 and ARM64 alike: a layer on sljit that knows what our recompilers need. All
// code has the same frame, so that it can jump from one piece to another: begun with one it can be called from C++ as a
// Frame, and has its arguments in saved(0) and saved(1); begun without, it is jumped to.
//
// Scratch registers don't survive a call; the saved ones do. The upper half of a register is unknown after an operation
// of 32 bits: move it with kU32 before it is part of an address.
//
// It takes its memory when it is made, and none afterwards.
class Emitter {
public:
  Emitter();
  ~Emitter();
  Emitter(const Emitter&) = delete;
  Emitter& operator=(const Emitter&) = delete;

  // Whether there is a code generator for this host.
  [[nodiscard]] static bool supported();
  [[nodiscard]] static int saved_count(); // at least 6
  static constexpr int kScratchCount = 7;
  static constexpr int kLocalBytes = 64;

  [[nodiscard]] static Operand scratch(int index);
  [[nodiscard]] static Operand saved(int index);
  [[nodiscard]] static Operand number(std::intptr_t value);
  [[nodiscard]] static Operand at(Operand base, std::intptr_t distance);
  [[nodiscard]] static Operand at(Operand base, Operand index, int shift);
  [[nodiscard]] static Operand address(const void* place);
  [[nodiscard]] static Operand local(int distance); // memory of the frame, which a call leaves alone

  // ---- one piece of code ----
  void begin(bool frame = false);
  // Puts it into the memory. Its address, or null if there is no room, or something was wrong: then nothing is there.
  const void* finish(CodeMemory& memory);
  [[nodiscard]] const void* address_of(Label label) const; // after finish()

  void move(Size size, Operand to, Operand from);
  void math(Math math, Width width, Operand to, Operand a, Operand b);
  // And keeps what `when` needs, for set(), select(), jump_if() or a sum with carry straight after.
  void math(Math math, Width width, Operand to, Operand a, Operand b, When when);
  // The same without the result.
  void test(Math math, Width width, Operand a, Operand b, When when);
  // Compares: then kEqual and kNotEqual may be used as well as `when`.
  void compare(Width width, Operand a, Operand b, When when);
  void set(Operand to, When when);                          // 0 or 1
  void select(When when, Operand to, Operand a, Operand b); // 32 bits, to registers; b in one
  void leading_zeros(Operand to, Operand from);             // of 32 bits
  void turn_bytes(Size size, Operand to, Operand from);     // k32, k64, kU16 or kS16
  // The upper 32 of 64 bits. In scratch(0) and scratch(1), where b must not be in the first.
  void high_product(bool is_signed, Operand to, Operand a, Operand b);

  Jump jump();
  Jump jump_if(When when);
  Jump jump_if(When when, Width width, Operand a, Operand b);
  void here(Jump jump); // the jump leads to what comes next
  Label label();
  void to(Jump jump, Label label);
  static void to(Jump jump, const void* code);
  void go(Operand target);
  // A C++ function with up to four arguments, in scratch(0) and on, each a whole register; the result is in scratch(0).
  void call(const void* function, int arguments);
  // A small function of our own, which keeps the return address where it says. It may call().
  void enter_near(Operand return_address);
  void leave_near(Operand return_address);
  void call_near(const void* code);
  void leave(); // back to C++

private:
  static constexpr std::size_t kMemory = std::size_t{1} << 20;

  struct Arena {
    std::unique_ptr<std::uint8_t[]> memory;
    std::size_t used = 0;
  };
  friend struct ArenaAccess;

  Arena arena_;
  sljit_compiler* compiler_ = nullptr;
};

} // namespace vitrine::devices::recompiler
