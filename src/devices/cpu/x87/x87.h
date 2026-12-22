// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/x87/float80.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vitrine::emu {
class StateArchive;
}

namespace vitrine::devices {

enum class X87Model : std::uint8_t { k8087, k80287, k80387, k80486 };

// The x86 family's mathematics coprocessor: 8087, 80287, 80387 and the 80486's own. It does an instruction at a time
// and knows nothing of buses: the CPU (X86Core, or the machine of an 8086) asks operand() what an instruction moves,
// brings the bytes, and takes back what is to be stored. All arithmetic is with integers (float80.h), so that it is the
// same on every platform.
class X87 {
public:
  // What an instruction moves from or to memory.
  struct Operand {
    int bytes = 0;
    bool store = false;
  };

  // Where the instruction and its operand are, for the exception pointers. On the 8087 only the linear addresses count.
  struct Pointers {
    std::uint16_t code_selector = 0;
    std::uint32_t code_offset = 0;
    std::uint32_t code_linear = 0;
    std::uint16_t data_selector = 0;
    std::uint32_t data_offset = 0;
    std::uint32_t data_linear = 0;
  };

  // How the processor works, for FSTENV and its relatives.
  struct Mode {
    bool protected_mode = false; // (the 80287 goes by FSETPM instead)
    bool wide = false;           // 32-bit operands
  };

  static constexpr int kLongestOperand = 108;
  using Buffer = std::array<std::uint8_t, kLongestOperand>;

  explicit X87(X87Model model) : model_(model) { initialize(); }

  // `opcode` is D8h to DFh.
  [[nodiscard]] static Operand operand(std::uint8_t opcode, std::uint8_t modrm, bool wide);
  // The instructions that don't look at an earlier exception first: FNINIT, FNSTSW and so on.
  [[nodiscard]] static bool without_wait(std::uint8_t opcode, std::uint8_t modrm);

  // Carries an instruction out. `buffer` has the operand, or gets it. False if there is nothing to store because of an
  // unmasked exception.
  bool execute(std::uint8_t opcode, std::uint8_t modrm, Buffer& buffer, const Pointers& pointers, Mode mode);

  // The same for an 8087, which reads the bus beside the 8086 and takes it over for its operand. For the machine's
  // escape() (see i8086.h): `address` is the operand's, `instruction` that of the ESC, `read` and `write` move a byte.
  template <class Read, class Write>
  void execute_on_bus(std::uint8_t opcode, std::uint8_t modrm, std::uint32_t address, std::uint32_t instruction,
                      Read&& read, Write&& write) {
    Buffer buffer{};
    const Operand operand = X87::operand(opcode, modrm, false);
    for (int i = 0; i < operand.bytes && !operand.store; ++i) {
      buffer[static_cast<std::size_t>(i)] = read((address + static_cast<std::uint32_t>(i)) & 0xFFFFF);
    }
    Pointers pointers;
    pointers.code_linear = instruction;
    pointers.data_linear = address;
    if (execute(opcode, modrm, buffer, pointers, {})) {
      for (int i = 0; i < operand.bytes; ++i) {
        write((address + static_cast<std::uint32_t>(i)) & 0xFFFFF, buffer[static_cast<std::size_t>(i)]);
      }
    }
  }

  // An unmasked exception is waiting: the 8087's INT line, ERROR# or FERR# of the others.
  [[nodiscard]] bool error() const;
  // The clocks that the last instruction takes, of the coprocessor's own clock: typical figures from Intel's manuals.
  [[nodiscard]] int clocks() const { return clocks_; }

  void initialize(); // FNINIT, and the RESET line

  [[nodiscard]] X87Model model() const { return model_; }
  [[nodiscard]] std::uint16_t control_word() const { return control_; }
  [[nodiscard]] std::uint16_t status_word() const;
  [[nodiscard]] std::uint16_t tag_word() const;
  // ST(index), for a debugger.
  [[nodiscard]] x87::Float80 stack(int index) const { return registers_[physical(index)]; }
  [[nodiscard]] bool empty(int index) const { return (occupied_ >> physical(index) & 1) == 0; }

  void sync_state(emu::StateArchive& archive);

private:
  enum StatusBit : std::uint16_t {
    kStackFault = 0x40,
    kErrorSummary = 0x80,
    kC0 = 0x100,
    kC1 = 0x200,
    kC2 = 0x400,
    kC3 = 0x4000,
    kBusy = 0x8000,
  };

  struct Timing;
  static const Timing kTimings[];

  [[nodiscard]] bool old() const { return model_ == X87Model::k8087 || model_ == X87Model::k80287; }
  [[nodiscard]] std::size_t physical(int index) const { return static_cast<std::size_t>((top_ + index) & 7); }
  [[nodiscard]] x87::FloatContext context() const;
  [[nodiscard]] bool masked(std::uint8_t exceptions) const { return (exceptions & ~control_ & 0x3F) == 0; }

  bool execute_register(std::uint8_t opcode, std::uint8_t modrm);
  bool execute_memory(std::uint8_t opcode, int operation, Buffer& buffer, Mode mode);
  void execute_d9(std::uint8_t modrm);

  // The exceptions of an operation. False if one stops it from having a result.
  bool finish(const x87::FloatContext& context);
  bool raise(std::uint8_t exceptions);
  bool stack_underflow();
  bool stack_overflow();
  void set_condition(std::uint16_t bits, std::uint16_t mask);

  void push(x87::Float80 value);
  void pop();
  void set(int index, x87::Float80 value);
  void push_checked(x87::Float80 value, const x87::FloatContext& context);
  void arithmetic(int operation, x87::Float80 operand, int destination, bool operand_missing, bool pop_after,
                  x87::FloatContext context);
  void compare(x87::Float80 operand, bool operand_missing, bool quiet, int pops, x87::FloatContext context);
  void store_register(int index, bool pop_after);
  void exchange(int index);
  void examine();
  void load_constant(int index);
  void one_operand(int operation);
  void remainder(bool to_nearest);
  void trigonometry(int operation);
  void two_operands(int operation);
  bool store_number(std::uint8_t opcode, int operation, Buffer& buffer);

  void load_environment(const Buffer& buffer, Mode mode);
  void store_environment(Buffer& buffer, Mode mode) const;
  [[nodiscard]] bool protected_format(Mode mode) const;
  [[nodiscard]] static int environment_bytes(bool wide) { return wide ? 28 : 14; }
  void set_control(std::uint16_t value);
  void update_summary();
  void set_clocks(int timing, int column = 0);

  X87Model model_;
  std::array<x87::Float80, 8> registers_{}; // by number, not by place in the stack
  int top_ = 0;
  std::uint8_t occupied_ = 0; // a bit for each register that isn't empty
  std::uint16_t control_ = 0;
  std::uint16_t status_ = 0;   // without TOP
  bool protected_287_ = false; // after FSETPM

  Pointers pointers_;
  std::uint16_t last_opcode_ = 0; // eleven bits
  int clocks_ = 0;
};

} // namespace vitrine::devices
