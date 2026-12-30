// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/cpu/recompiler/emitter.h"

#include "devices/cpu/recompiler/code_memory.h"

#include <array>

#if VITRINE_HAS_SLJIT
#include <sljitLir.h>
#endif

namespace vitrine::devices::recompiler {

// The code generator's memory: in one piece, and given back all at once.
struct ArenaAccess {
  static void* take(Emitter::Arena& arena, std::size_t size) {
    constexpr std::size_t kAlign = 16;
    size = (size + kAlign - 1) & ~(kAlign - 1);
    if (Emitter::kMemory - arena.used < size) {
      return nullptr;
    }
    void* const place = arena.memory.get() + arena.used;
    arena.used += size;
    return place;
  }
  static void* take_for(void* arena, std::size_t size) { return take(*static_cast<Emitter::Arena*>(arena), size); }
};

#if VITRINE_HAS_SLJIT

extern "C" void* vitrine_sljit_malloc(size_t size, void* allocator_data) {
  return ArenaAccess::take_for(allocator_data, size);
}
extern "C" void vitrine_sljit_free(void* /*memory*/, void* /*allocator_data*/) {}

namespace {

constexpr sljit_s32 kSaved = SLJIT_NUMBER_OF_REGISTERS - Emitter::kScratchCount < SLJIT_NUMBER_OF_SAVED_REGISTERS
                                 ? SLJIT_NUMBER_OF_REGISTERS - Emitter::kScratchCount
                                 : SLJIT_NUMBER_OF_SAVED_REGISTERS;
static_assert(kSaved >= 6);

constexpr sljit_s32 width_bit(Width width) { return width == Width::k32 ? SLJIT_32 : 0; }

constexpr sljit_s32 move_code(Size size) {
  constexpr std::array<sljit_s32, 8> kCodes = {SLJIT_MOV32,   SLJIT_MOV,     SLJIT_MOV_U8,  SLJIT_MOV_S8,
                                               SLJIT_MOV_U16, SLJIT_MOV_S16, SLJIT_MOV_U32, SLJIT_MOV_S32};
  return kCodes[static_cast<std::size_t>(size)];
}
constexpr sljit_s32 math_code(Math math) {
  constexpr std::array<sljit_s32, 12> kCodes = {SLJIT_ADD, SLJIT_ADDC, SLJIT_SUB, SLJIT_SUBC, SLJIT_MUL,  SLJIT_AND,
                                                SLJIT_OR,  SLJIT_XOR,  SLJIT_SHL, SLJIT_LSHR, SLJIT_ASHR, SLJIT_ROTL};
  return kCodes[static_cast<std::size_t>(math)];
}
constexpr sljit_s32 when_code(When when) {
  constexpr std::array<sljit_s32, 14> kCodes = {
      SLJIT_EQUAL,        SLJIT_NOT_EQUAL,     SLJIT_LESS,           SLJIT_GREATER_EQUAL, SLJIT_GREATER,
      SLJIT_LESS_EQUAL,   SLJIT_SIG_LESS,      SLJIT_SIG_GREATER_EQUAL, SLJIT_SIG_GREATER,   SLJIT_SIG_LESS_EQUAL,
      SLJIT_OVERFLOW,     SLJIT_NOT_OVERFLOW,  SLJIT_CARRY,          SLJIT_NOT_CARRY};
  return kCodes[static_cast<std::size_t>(when)];
}
constexpr sljit_s32 flag_code(When when) {
  const sljit_s32 code = when_code(when) & ~1; // a condition and its opposite need the same
  return code == SLJIT_EQUAL ? SLJIT_SET_Z : SLJIT_SET(code);
}

} // namespace

Emitter::Emitter() { arena_.memory = std::make_unique<std::uint8_t[]>(kMemory); }
Emitter::~Emitter() = default;

bool Emitter::supported() { return true; }
int Emitter::saved_count() { return kSaved; }
Operand Emitter::scratch(int index) { return {SLJIT_R(index), 0}; }
Operand Emitter::saved(int index) { return {SLJIT_S(index), 0}; }
Operand Emitter::number(std::intptr_t value) { return {SLJIT_IMM, value}; }
Operand Emitter::at(Operand base, std::intptr_t distance) { return {SLJIT_MEM1(base.kind), distance}; }
Operand Emitter::at(Operand base, Operand index, int shift) { return {SLJIT_MEM2(base.kind, index.kind), shift}; }
Operand Emitter::address(const void* place) { return {SLJIT_MEM0(), reinterpret_cast<std::intptr_t>(place)}; }
Operand Emitter::local(int distance) { return {SLJIT_MEM1(SLJIT_SP), distance}; }

void Emitter::begin(bool frame) {
  arena_.used = 0; // what was there goes, the last compiler with it
  compiler_ = sljit_create_compiler(&arena_);
  constexpr sljit_s32 kArguments = SLJIT_ARGS2(W, P, P);
  if (frame) {
    sljit_emit_enter(compiler_, 0, kArguments, kScratchCount, kSaved, kLocalBytes);
  } else {
    sljit_set_context(compiler_, 0, kArguments, kScratchCount, kSaved, kLocalBytes);
  }
}

const void* Emitter::finish(CodeMemory& memory) {
  sljit_generate_code_buffer room{memory.room(), memory.left(), memory.offset()};
  memory.begin_writing();
  const void* const code = sljit_generate_code(compiler_, SLJIT_GENERATE_CODE_BUFFER, &room);
  memory.end_writing();
  if (code != nullptr) {
    memory.take(sljit_get_generated_code_size(compiler_));
  }
  return code;
}

const void* Emitter::address_of(Label label) const {
  return reinterpret_cast<const void*>(sljit_get_label_addr(label.at));
}

void Emitter::move(Size size, Operand to, Operand from) {
  sljit_emit_op1(compiler_, move_code(size), to.kind, to.value, from.kind, from.value);
}
void Emitter::math(Math math, Width width, Operand to, Operand a, Operand b) {
  sljit_emit_op2(compiler_, math_code(math) | width_bit(width), to.kind, to.value, a.kind, a.value, b.kind, b.value);
}
void Emitter::math(Math math, Width width, Operand to, Operand a, Operand b, When when) {
  sljit_emit_op2(compiler_, math_code(math) | width_bit(width) | flag_code(when), to.kind, to.value, a.kind, a.value,
                 b.kind, b.value);
}
void Emitter::test(Math math, Width width, Operand a, Operand b, When when) {
  sljit_emit_op2u(compiler_, math_code(math) | width_bit(width) | flag_code(when), a.kind, a.value, b.kind, b.value);
}
void Emitter::compare(Width width, Operand a, Operand b, When when) {
  sljit_emit_op2u(compiler_, SLJIT_SUB | width_bit(width) | SLJIT_SET_Z | flag_code(when), a.kind, a.value, b.kind,
                  b.value);
}
void Emitter::set(Operand to, When when) {
  sljit_emit_op_flags(compiler_, SLJIT_MOV32, to.kind, to.value, when_code(when));
}
void Emitter::select(When when, Operand to, Operand a, Operand b) {
  sljit_emit_select(compiler_, when_code(when) | SLJIT_32, to.kind, a.kind, a.value, b.kind);
}
void Emitter::leading_zeros(Operand to, Operand from) {
  sljit_emit_op1(compiler_, SLJIT_CLZ32, to.kind, to.value, from.kind, from.value);
}
void Emitter::turn_bytes(Size size, Operand to, Operand from) {
  const sljit_s32 code = size == Size::k64    ? SLJIT_REV
                         : size == Size::kU16 ? SLJIT_REV32_U16
                         : size == Size::kS16 ? SLJIT_REV32_S16
                                              : SLJIT_REV32;
  sljit_emit_op1(compiler_, code, to.kind, to.value, from.kind, from.value);
}
void Emitter::high_product(bool is_signed, Operand to, Operand a, Operand b) {
  constexpr int kHalf = 32;
  const Size size = is_signed ? Size::kS32 : Size::kU32;
  move(size, scratch(0), a);
  move(size, scratch(1), b);
  math(Math::kMultiply, Width::k64, scratch(0), scratch(0), scratch(1));
  math(Math::kShiftRight, Width::k64, scratch(0), scratch(0), number(kHalf));
  move(Size::k32, to, scratch(0));
}

Jump Emitter::jump() { return {sljit_emit_jump(compiler_, SLJIT_JUMP)}; }
Jump Emitter::jump_if(When when) { return {sljit_emit_jump(compiler_, when_code(when))}; }
Jump Emitter::jump_if(When when, Width width, Operand a, Operand b) {
  return {sljit_emit_cmp(compiler_, when_code(when) | width_bit(width), a.kind, a.value, b.kind, b.value)};
}
void Emitter::here(Jump jump) { to(jump, label()); }
Label Emitter::label() { return {sljit_emit_label(compiler_)}; }
void Emitter::to(Jump jump, Label label) { // NOLINT(readability-convert-member-functions-to-static)
  sljit_set_label(jump.at, label.at);
}
void Emitter::to(Jump jump, const void* code) { sljit_set_target(jump.at, reinterpret_cast<sljit_uw>(code)); }
void Emitter::go(Operand target) { sljit_emit_ijump(compiler_, SLJIT_JUMP, target.kind, target.value); }
void Emitter::call(const void* function, int arguments) {
  sljit_s32 types = SLJIT_ARG_RETURN(SLJIT_ARG_TYPE_W);
  for (int index = 1; index <= arguments; ++index) {
    types |= SLJIT_ARG_VALUE(SLJIT_ARG_TYPE_W, index);
  }
  sljit_emit_icall(compiler_, SLJIT_CALL, types, SLJIT_IMM, reinterpret_cast<sljit_sw>(function));
}
void Emitter::enter_near(Operand return_address) {
  sljit_emit_op_dst(compiler_, SLJIT_FAST_ENTER, return_address.kind, return_address.value);
}
void Emitter::leave_near(Operand return_address) {
  sljit_emit_op_src(compiler_, SLJIT_FAST_RETURN, return_address.kind, return_address.value);
}
void Emitter::call_near(const void* code) {
  sljit_set_target(sljit_emit_jump(compiler_, SLJIT_FAST_CALL), reinterpret_cast<sljit_uw>(code));
}
void Emitter::leave() { sljit_emit_return(compiler_, SLJIT_MOV, SLJIT_R0, 0); }

#else // a host without a code generator: supported() says so, and nobody comes further

// NOLINTBEGIN(readability-convert-member-functions-to-static)
Emitter::Emitter() = default;
Emitter::~Emitter() = default;
bool Emitter::supported() { return false; }
int Emitter::saved_count() { return 6; }
Operand Emitter::scratch(int /*index*/) { return {}; }
Operand Emitter::saved(int /*index*/) { return {}; }
Operand Emitter::number(std::intptr_t /*value*/) { return {}; }
Operand Emitter::at(Operand /*base*/, std::intptr_t /*distance*/) { return {}; }
Operand Emitter::at(Operand /*base*/, Operand /*index*/, int /*shift*/) { return {}; }
Operand Emitter::address(const void* /*place*/) { return {}; }
Operand Emitter::local(int /*distance*/) { return {}; }
void Emitter::begin(bool /*frame*/) {}
const void* Emitter::finish(CodeMemory& /*memory*/) { return nullptr; }
const void* Emitter::address_of(Label /*label*/) const { return nullptr; }
void Emitter::move(Size /*size*/, Operand /*to*/, Operand /*from*/) {}
void Emitter::math(Math /*math*/, Width /*width*/, Operand /*to*/, Operand /*a*/, Operand /*b*/) {}
void Emitter::math(Math /*math*/, Width /*width*/, Operand /*to*/, Operand /*a*/, Operand /*b*/, When /*when*/) {}
void Emitter::test(Math /*math*/, Width /*width*/, Operand /*a*/, Operand /*b*/, When /*when*/) {}
void Emitter::compare(Width /*width*/, Operand /*a*/, Operand /*b*/, When /*when*/) {}
void Emitter::set(Operand /*to*/, When /*when*/) {}
void Emitter::select(When /*when*/, Operand /*to*/, Operand /*a*/, Operand /*b*/) {}
void Emitter::leading_zeros(Operand /*to*/, Operand /*from*/) {}
void Emitter::turn_bytes(Size /*size*/, Operand /*to*/, Operand /*from*/) {}
void Emitter::high_product(bool /*is_signed*/, Operand /*to*/, Operand /*a*/, Operand /*b*/) {}
Jump Emitter::jump() { return {}; }
Jump Emitter::jump_if(When /*when*/) { return {}; }
Jump Emitter::jump_if(When /*when*/, Width /*width*/, Operand /*a*/, Operand /*b*/) { return {}; }
void Emitter::here(Jump /*jump*/) {}
Label Emitter::label() { return {}; }
void Emitter::to(Jump /*jump*/, Label /*label*/) {}
void Emitter::to(Jump /*jump*/, const void* /*code*/) {}
void Emitter::go(Operand /*target*/) {}
void Emitter::call(const void* /*function*/, int /*arguments*/) {}
void Emitter::enter_near(Operand /*return_address*/) {}
void Emitter::leave_near(Operand /*return_address*/) {}
void Emitter::call_near(const void* /*code*/) {}
void Emitter::leave() {}
// NOLINTEND(readability-convert-member-functions-to-static)

#endif

} // namespace vitrine::devices::recompiler
