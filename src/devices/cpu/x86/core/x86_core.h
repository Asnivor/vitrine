// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/x86/x86_common.h"
#include "devices/cpu/x87/x87.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <type_traits>

namespace vitrine::devices {

namespace x86_detail {

// Twice as wide, for products and dividends.
template <class T>
using Double =
    std::conditional_t<sizeof(T) == 1, std::uint16_t, std::conditional_t<sizeof(T) == 2, std::uint32_t, std::uint64_t>>;

} // namespace x86_detail

enum class X86Model : std::uint8_t { k80186, k80188, k80286, k80386Sx, k80386Dx, k80486 };

// A page of 4096 bytes of ordinary memory, for Link::page(). Null pointers send the accesses to the Link's functions.
struct X86Page {
  const std::uint8_t* read = nullptr;
  std::uint8_t* write = nullptr;
  std::uint8_t wait_states = 0; // of each bus cycle there
};

// The x86 processors after the 8086, an instruction at a time: 80186 to 80486, real mode, protected mode, paging and
// virtual 8086 mode. The model is a template parameter, so what a processor doesn't have costs it nothing. The names of
// the processors are in cpu/i80186, cpu/i80286 and cpu/i80386.
//
// Link is the machine's bus, called directly (no virtual dispatch), with physical addresses:
//
//   std::uint8_t read8(std::uint32_t address);     std::uint16_t read16(...);     std::uint32_t read32(...);
//   void write8(std::uint32_t address, std::uint8_t value);     write16, write32
//   std::uint8_t in8(std::uint16_t port);     in16, in32;     void out8(std::uint16_t port, std::uint8_t value);  ...
//   std::uint8_t interrupt_acknowledge();          // the vector, from the PIC
//
// The 32-bit functions are only used where the bus is 32 bits wide, but have to exist from the 80386SX on. A transfer
// that isn't aligned to its size, or is wider than the bus, comes in the pieces the bus makes of it. Optional:
//
//   X86Page page(std::uint32_t address);           // memory that can be used without asking; see flush_pages()
//   std::uint32_t peek32(std::uint32_t address);   // for peek_translate(): read32() without time or side effects
//   void instruction_start(std::uint16_t cs, std::uint32_t ip, bool interrupt);
//   void shutdown();                               // a fault while handling a double fault: the machine resets the CPU
//   X87* coprocessor();                            // or null; without this function there is none
//   void processor_extension_error();              // an x87 exception, where the machine turns it into an interrupt of
//                                                  // its own: IRQ 13 on an AT. Otherwise, and on an 80486 with CR0.NE
//                                                  // set, it is exception 16 at the next ESC or WAIT.
//
// Inside them cycles() is the time the instruction began, plus what the bus has taken since, so a machine can bring its
// other chips up to it there.
// A function that needs wait states calls stall().
//
// A fault puts back the registers and EIP, as on the chip. The body of an instruction doesn't stop at one: from then on
// its reads give 0 and its writes do nothing, and step() delivers the fault at the end.
template <class Link, X86Model kModel>
class X86Core {
public:
  static constexpr bool kProtected = kModel >= X86Model::k80286;
  static constexpr bool k32 = kModel >= X86Model::k80386Sx;
  static constexpr bool k486 = kModel >= X86Model::k80486;
  static constexpr bool k186 = kModel <= X86Model::k80188;
  static constexpr bool k286 = kModel == X86Model::k80286;
  static constexpr bool k386 = k32 && !k486;
  static constexpr bool kBitwiseDivider = k286 || (k32 && !k486); // IDIV with the divider's own mistakes
  static constexpr int kBusBytes = kModel == X86Model::k80188 ? 1 : kModel >= X86Model::k80386Dx ? 4 : 2;
  static constexpr std::uint32_t kAddressMask = k186                                   ? 0xFFFFF
                                                : k286 || kModel == X86Model::k80386Sx ? 0xFFFFFF
                                                                                       : 0xFFFFFFFF;

  enum Register { kAx, kCx, kDx, kBx, kSp, kBp, kSi, kDi };
  enum Segment : std::uint8_t { kEs, kCs, kSs, kDs, kFs, kGs, kSegments };

  // A segment register with the descriptor behind it.
  struct SegmentState {
    std::uint16_t selector = 0;
    std::uint32_t base = 0;
    std::uint32_t limit = 0xFFFF;
    std::uint8_t access = 0x93; // the descriptor's sixth byte: P, DPL, S and the type
    bool big = false;           // D or B: 32-bit code, or a 32-bit stack pointer
    bool usable = true;         // false after a null selector
    // For the common case, set by update_segment(): which accesses need no more than a comparison with the limit.
    bool fast_read = true;
    bool fast_write = true;
  };
  // GDTR and IDTR; and LDTR and TR, which have a selector too.
  struct TableState {
    std::uint32_t base = 0;
    std::uint32_t limit = 0;
    std::uint16_t selector = 0;
    std::uint8_t access = 0;
  };

  explicit X86Core(Link& link) : link_(link) { reset(); }

  std::array<std::uint32_t, 8> regs{}; // EAX ECX EDX EBX ESP EBP ESI EDI; bits 31-16 stay 0 before the 80386

  void reset();
  // One instruction, a turn of a repeated one, an interrupt's entry, or a clock of a HLT.
  void step();
  // Steps until cycles() reaches `until`.
  void run(std::uint64_t until);

  [[nodiscard]] std::uint64_t cycles() const { return cycles_; }
  // Clocks that the bus takes away: wait states, DMA and refresh.
  void stall(int clocks) { cycles_ += static_cast<std::uint64_t>(clocks); }
  // Moves the clock on while the CPU is halted, to the machine's next event.
  void skip_to(std::uint64_t cycle) {
    if (cycle > cycles_) {
      cycles_ = cycle;
    }
  }

  void set_intr(bool level) { intr_pin_ = level; }
  void set_nmi(bool level) {
    nmi_pending_ = nmi_pending_ || (level && !nmi_pin_);
    nmi_pin_ = level;
  }

  // Forgets the TLB: after the machine's A20 gate, or a reset.
  void flush_pages();
  // Asks Link::page() again for the pages in the TLB, which keeps its entries, as the processor doesn't know that the
  // machine has put other memory there. sync_state() does it too, so a machine syncs its memory map first.
  void refresh_pages();

  [[nodiscard]] bool halted() const { return halted_; }
  [[nodiscard]] bool shut_down() const { return shut_down_; }

  [[nodiscard]] std::uint32_t ip() const { return eip_; }
  // For a coprocessor with a clock of its own: `ours` clocks of the CPU are `its` clocks there.
  void set_coprocessor_clock(int ours, int its) { coprocessor_ratio_ = ours * 256 / its; }
  void set_ip(std::uint32_t value) {
    eip_ = value;
    queued_ = 0;
    flush_lead_ = 0;
    restart_prefetch(value);
  }
  [[nodiscard]] std::uint32_t flags() const;
  void set_flags(std::uint32_t value);

  [[nodiscard]] const SegmentState& segment(int index) const { return segments_[static_cast<std::size_t>(index)]; }
  // Loads a segment register as real mode does.
  void set_real_segment(int index, std::uint16_t selector);
  // Sets a segment register with everything behind it, as LOADALL does.
  void set_segment(int index, const SegmentState& state);
  [[nodiscard]] const TableState& gdt() const { return gdt_; }
  [[nodiscard]] const TableState& idt() const { return idt_; }
  [[nodiscard]] const TableState& ldt() const { return ldt_; }
  [[nodiscard]] const TableState& task() const { return task_; }
  [[nodiscard]] std::uint32_t cr0() const { return cr0_; } // the MSW, on an 80286
  [[nodiscard]] std::uint32_t cr2() const { return cr2_; }
  [[nodiscard]] std::uint32_t cr3() const { return cr3_; }
  [[nodiscard]] std::uint32_t debug_register(int index) const { return dr_[static_cast<std::size_t>(index)]; }
  void set_control(std::uint32_t cr0, std::uint32_t cr3);
  void set_debug_register(int index, std::uint32_t value);
  [[nodiscard]] int privilege() const { return cpl_; }
  [[nodiscard]] bool protected_mode() const {
    if constexpr (!kProtected) {
      return false;
    } else {
      return (cr0_ & kCr0Protection) != 0 && !virtual_mode();
    }
  }
  [[nodiscard]] bool virtual_mode() const {
    if constexpr (!k32) {
      return false;
    } else {
      return (system_flags_ & x86::kVirtual86) != 0;
    }
  }
  // The default size of the code segment's operands and addresses, for a disassembler.
  [[nodiscard]] bool code_is_32bit() const { return k32 && segments_[kCs].big; }

  // For a debugger: a linear address's byte and physical address, without faults, clocks or accessed bits.
  [[nodiscard]] bool peek_translate(std::uint32_t linear, std::uint32_t& physical);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint32_t kCr0Protection = 0x00000001;
  static constexpr std::uint32_t kCr0Monitor = 0x00000002;
  static constexpr std::uint32_t kCr0Emulate = 0x00000004;
  static constexpr std::uint32_t kCr0TaskSwitched = 0x00000008;
  static constexpr std::uint32_t kCr0ExtensionType = 0x00000010;
  static constexpr std::uint32_t kCr0NumericError = 0x00000020;  // 80486
  static constexpr std::uint32_t kCr0WriteProtect = 0x00010000;  // 80486
  static constexpr std::uint32_t kCr0AlignmentMask = 0x00040000; // 80486
  static constexpr std::uint32_t kCr0Paging = 0x80000000;
  // The bits that aren't there read as ones on the 80286 and the 80386 (the latter's are the hardware recordings'), and
  // BIOSes tell an 80486 by it.
  static constexpr std::uint32_t kCr0ReadAsOnes = k286 ? 0xFFF0 : k32 && !k486 ? 0x7FFEFFF0 : 0;

  enum Vector : std::uint8_t {
    kDivideError = 0,
    kDebug = 1,
    kNmi = 2,
    kBreakpoint = 3,
    kOverflowTrap = 4,
    kBoundsCheck = 5,
    kInvalidOpcode = 6,
    kNoExtension = 7,
    kDoubleFault = 8,
    kExtensionOverrun = 9,
    kInvalidTss = 10,
    kNotPresent = 11,
    kStackFault = 12,
    kProtectionFault = 13,
    kPageFault = 14,
    kExtensionError = 16,
    kAlignmentCheck = 17,
  };

  // What a segment access is for.
  enum class Access : std::uint8_t { kRead, kWrite, kModify };
  enum class InterruptSource : std::uint8_t { kSoftware, kHardware, kException };
  enum class Transfer : std::uint8_t { kJump, kCall, kReturn };

  struct Descriptor {
    std::uint32_t low = 0, high = 0;
    [[nodiscard]] std::uint8_t access() const { return static_cast<std::uint8_t>(high >> 8); }
    [[nodiscard]] int type() const { return static_cast<int>((high >> 8) & 15); }
    [[nodiscard]] int privilege() const { return static_cast<int>((high >> 13) & 3); }
    [[nodiscard]] bool present() const { return (high & 0x8000) != 0; }
    [[nodiscard]] bool is_segment() const { return (high & 0x1000) != 0; } // code or data, not a system descriptor
    [[nodiscard]] bool is_code() const { return (high & 0x1800) == 0x1800; }
    [[nodiscard]] bool conforming() const { return (high & 0x0400) != 0; }    // code
    [[nodiscard]] bool read_or_write() const { return (high & 0x0200) != 0; } // readable code, writable data
    [[nodiscard]] std::uint32_t base() const {
      const std::uint32_t base24 = (low >> 16) | ((high & 0xFF) << 16);
      return k32 ? base24 | (high & 0xFF000000) : base24;
    }
    [[nodiscard]] std::uint32_t limit() const {
      if (!k32) {
        return low & 0xFFFF;
      }
      const std::uint32_t limit20 = (low & 0xFFFF) | (high & 0xF0000);
      return (high & 0x800000) != 0 ? (limit20 << 12) | 0xFFF : limit20;
    }
    [[nodiscard]] bool big() const { return k32 && (high & 0x400000) != 0; }
    // A gate's.
    [[nodiscard]] std::uint16_t gate_selector() const { return static_cast<std::uint16_t>(low >> 16); }
    [[nodiscard]] bool gate_is_32bit() const { return (high & 0x0800) != 0; }
    [[nodiscard]] std::uint32_t gate_offset() const {
      return (low & 0xFFFF) | (gate_is_32bit() ? high & 0xFFFF0000 : 0);
    }
  };

  // The arithmetic flags, as the values they come from: ZF is zero == 0, SF the sign bit of `sign`, PF the parity of
  // the low byte of `parity`. The others are 0 or 1.
  struct Status {
    std::uint32_t carry = 0, overflow = 0, auxiliary = 0;
    std::uint32_t zero = 1, sign = 0, parity = 1;
  };

  struct Tlb {
    std::uint32_t read_tag = kNoPage, write_tag = kNoPage; // the linear page if it may be read or written
    std::uint32_t physical = 0;
    X86Page page;
  };
  static constexpr std::uint32_t kNoPage = 0xFFFFFFFF;
  static constexpr std::size_t kTlbEntries = 256;
  static constexpr bool pages_available() {
    return requires(Link& link) { link.page(std::uint32_t{}); };
  }

  // ---- faults (x86_core_system.inl) ----
  void raise(int vector, std::uint32_t error = 0) {
    if (!faulted_) {
      faulted_ = true;
      fault_vector_ = static_cast<std::uint8_t>(vector);
      // An error code has its lowest bit set when the fault came of delivering an interrupt or another fault.
      const bool names_selector = vector >= kInvalidTss && vector <= kProtectionFault;
      fault_error_ = names_selector ? error | external_ : error;
    }
  }
  // The 80486's #AC, for programs only.
  template <class T>
  [[nodiscard]] bool misaligned(std::uint32_t linear) const {
    return k486 && alignment_checked_ && cpl_ == 3 && (system_flags_ & x86::kAlignment) != 0 &&
           (linear & (sizeof(T) - 1)) != 0;
  }
  void undefined() { raise(kInvalidOpcode); }
  [[nodiscard]] static bool pushes_error(int vector) {
    return vector == kDoubleFault || (vector >= kInvalidTss && vector <= kPageFault) || vector == kAlignmentCheck;
  }
  void deliver_fault();
  void restore_registers();

  // ---- memory (x86_core_memory.inl) ----
  void update_segment(int index);
  void update_segments();
  [[nodiscard]] bool check_segment(int segment, std::uint32_t offset, std::uint32_t size, Access access);
  template <class T>
  [[nodiscard]] T read(int segment, std::uint32_t offset, Access access = Access::kRead);
  template <class T>
  void write(int segment, std::uint32_t offset, T value);
  template <class T>
  [[nodiscard]] T read_linear(std::uint32_t linear, bool user, bool modify = false);
  template <class T>
  void write_linear(std::uint32_t linear, T value, bool user);
  template <class T>
  [[nodiscard]] T read_system(std::uint32_t linear) {
    return read_linear<T>(linear, false);
  }
  template <class T>
  void write_system(std::uint32_t linear, T value) {
    write_linear<T>(linear, value, false);
  }
  [[nodiscard]] const Tlb* find_page(std::uint32_t linear, bool write, bool user);
  [[nodiscard]] bool walk_pages(std::uint32_t linear, bool write, bool user, std::uint32_t& physical, bool& writable);
  template <class T>
  [[nodiscard]] T read_physical(std::uint32_t address);
  template <class T>
  void write_physical(std::uint32_t address, T value);
  template <class T, bool kPort>
  [[nodiscard]] T transfer_in(std::uint32_t address);
  template <class T, bool kPort>
  void transfer_out(std::uint32_t address, T value);
  void bus_cycles(std::uint32_t address, int bytes, int wait_states, x86::BusCycle kind);
  void check_data_breakpoints(std::uint32_t linear, int bytes, bool write);
  [[nodiscard]] bool user_mode() const { return cpl_ == 3; }

  template <class T>
  [[nodiscard]] T read_port(std::uint16_t port);
  template <class T>
  void write_port(std::uint16_t port, T value);
  [[nodiscard]] bool port_allowed(std::uint16_t port, int bytes);

  // ---- the instruction stream ----
  void begin_fetch();
  [[nodiscard]] std::uint8_t fetch_byte();
  [[nodiscard]] std::uint8_t fetch8();
  [[nodiscard]] std::uint16_t fetch16();
  [[nodiscard]] std::uint32_t fetch32();
  template <class T>
  [[nodiscard]] T fetch() {
    if constexpr (sizeof(T) == 1) {
      return fetch8();
    } else if constexpr (sizeof(T) == 2) {
      return fetch16();
    } else {
      return fetch32();
    }
  }
  void jump_to(std::uint32_t offset);

  // ---- the stack ----
  [[nodiscard]] std::uint32_t stack_mask() const { return k32 && segments_[kSs].big ? 0xFFFFFFFF : 0xFFFF; }
  void set_stack_pointer(std::uint32_t value) {
    const std::uint32_t mask = stack_mask();
    regs[kSp] = (regs[kSp] & ~mask) | (value & mask);
  }
  template <class T>
  void push(T value);
  template <class T>
  [[nodiscard]] T pop();
  template <class T>
  [[nodiscard]] T stack_word(int index); // without popping
  void push_sized(std::uint32_t value, bool wide);
  [[nodiscard]] std::uint32_t pop_sized(bool wide);

  // ---- registers and operands ----
  template <class T>
  [[nodiscard]] T reg(int index) const {
    if constexpr (sizeof(T) == 1) {
      return static_cast<T>(regs[static_cast<std::size_t>(index & 3)] >> ((index & 4) != 0 ? 8 : 0));
    } else {
      return static_cast<T>(regs[static_cast<std::size_t>(index)]);
    }
  }
  template <class T>
  void set_reg(int index, T value) {
    if constexpr (sizeof(T) == 1) {
      std::uint32_t& target = regs[static_cast<std::size_t>(index & 3)];
      target = (index & 4) != 0 ? (target & 0xFFFF00FF) | (static_cast<std::uint32_t>(value) << 8)
                                : (target & 0xFFFFFF00) | value;
    } else if constexpr (sizeof(T) == 2) {
      std::uint32_t& target = regs[static_cast<std::size_t>(index)];
      target = (target & 0xFFFF0000) | value;
    } else {
      regs[static_cast<std::size_t>(index)] = value;
    }
  }
  void decode_modrm();
  void decode_address16(int mode);
  void decode_address32(int mode);
  [[nodiscard]] bool rm_is_register() const { return modrm_ >= 0xC0; }
  [[nodiscard]] int modrm_reg() const { return (modrm_ >> 3) & 7; }
  [[nodiscard]] int modrm_rm() const { return modrm_ & 7; }
  template <class T>
  [[nodiscard]] T read_rm(Access access = Access::kRead) {
    return rm_is_register() ? reg<T>(modrm_rm()) : read<T>(ea_segment_, ea_offset_, access);
  }
  template <class T>
  void write_rm(T value) {
    if (rm_is_register()) {
      set_reg<T>(modrm_rm(), value);
    } else {
      write<T>(ea_segment_, ea_offset_, value);
    }
  }
  [[nodiscard]] std::uint32_t address_mask() const { return address32_ ? 0xFFFFFFFF : 0xFFFF; }
  // An index register, wrapped at the address size.
  [[nodiscard]] std::uint32_t address_reg(int index) const {
    return regs[static_cast<std::size_t>(index)] & address_mask();
  }
  void set_address_reg(int index, std::uint32_t value) {
    std::uint32_t& target = regs[static_cast<std::size_t>(index)];
    target = (target & ~address_mask()) | (value & address_mask());
  }
  [[nodiscard]] int data_segment() const { return override_ != kSegments ? override_ : kDs; }

  // ---- the ALU (x86_core_alu.inl) ----
  template <class T>
  void set_result(T value);
  template <class T>
  [[nodiscard]] T add(T a, T b, std::uint32_t carry = 0);
  template <class T>
  [[nodiscard]] T subtract(T a, T b, std::uint32_t borrow = 0);
  template <class T>
  [[nodiscard]] T logic(T value);
  template <class T>
  [[nodiscard]] T increment(T value);
  template <class T>
  [[nodiscard]] T decrement(T value);
  template <class T>
  [[nodiscard]] T arithmetic(int operation, T a, T b);
  template <class T>
  [[nodiscard]] T shift(int operation, T value, int count);
  template <class T>
  [[nodiscard]] T shift_double(bool right, T value, T filler, int count);
  template <class T>
  void set_product_flags(T high, bool overflow);
  template <class T>
  void multiply(T value);
  template <class T>
  void multiply_signed(T value);
  template <class T>
  [[nodiscard]] T multiply_signed(T a, T b);
  template <class T>
  void set_division_fault_flags(x86_detail::Double<T> dividend, T divisor);
  template <class T>
  [[nodiscard]] x86_detail::Double<T> dividend() const;
  template <class T>
  void set_quotient(T quotient, T remainder);
  template <class T>
  void divide(T value);
  template <class T>
  void divide_signed(T value);
  template <class T>
  void divide_signed_bitwise(T value);
  void adjust_decimal(bool subtraction);
  void adjust_ascii(bool subtraction);
  [[nodiscard]] bool condition(int code) const;

  // ---- the instructions (x86_core_execute.inl) ----
  template <class T>
  void execute(std::uint8_t opcode);
  template <class T>
  void execute_extended();
  template <class T, class Body>
  void modify_rm(Body body);
  template <class T>
  void arithmetic_group(T immediate);
  template <class T>
  void unary_group();
  template <class T>
  void step_group();
  template <class T>
  void shift_group(int count);
  template <class T>
  void bit_test(int operation, std::int32_t bit, bool immediate);
  template <class T>
  void string_instruction(std::uint8_t opcode);
  template <class T>
  void string_turn(std::uint8_t opcode);
  [[nodiscard]] std::uint32_t string_step(int bytes) const {
    return (system_flags_ & x86::kDirection) != 0 ? static_cast<std::uint32_t>(-bytes)
                                                  : static_cast<std::uint32_t>(bytes);
  }
  template <class T>
  void push_all();
  template <class T>
  void pop_all();
  template <class T>
  void push_segment(int segment);
  template <class T>
  void pop_segment(int segment);
  template <class T>
  void enter();
  template <class T>
  void bound();
  template <class T>
  void push_flags();
  template <class T>
  void pop_flags();
  template <class T>
  void jump_near(std::uint32_t target);
  template <class T>
  void jump_relative(std::uint32_t displacement) {
    jump_near<T>(next_ip() + displacement);
  }
  template <class T>
  void load_far_pointer(int segment);
  void execute_escape(std::uint8_t opcode);
  [[nodiscard]] X87* find_coprocessor();
  void transfer_coprocessor_operand(X87::Buffer& buffer, int bytes, bool store);
  void wait_for_fpu();
  template <class T>
  void compare_exchange();
  template <class T>
  void exchange_add();
  void lock_allowed(std::uint8_t opcode);
  [[nodiscard]] std::uint32_t next_ip() const { return fetch_ip_; }

  // ---- protected mode (x86_core_system.inl) ----
  [[nodiscard]] bool read_descriptor(std::uint16_t selector, Descriptor& descriptor, int vector = kProtectionFault);
  void mark_accessed(std::uint16_t selector, const Descriptor& descriptor);
  [[nodiscard]] SegmentState make_segment(std::uint16_t selector, const Descriptor& descriptor) const;
  void load_segment(int segment, std::uint16_t selector);
  [[nodiscard]] bool check_return(std::uint16_t selector, Descriptor& code);
  [[nodiscard]] bool find_visible(std::uint16_t selector, Descriptor& descriptor);
  [[nodiscard]] bool check_stack_segment(std::uint16_t selector, int privilege, int vector, SegmentState& state);
  void load_code_segment(std::uint16_t selector, const Descriptor& descriptor, int privilege, std::uint32_t offset);
  void far_transfer(Transfer kind, std::uint16_t selector, std::uint32_t offset, bool wide);
  void call_gate(Transfer kind, const Descriptor& gate);
  void far_return(bool wide, std::uint32_t release);
  void interrupt_return(bool wide);
  void return_to_virtual_mode(std::uint32_t ip, std::uint16_t cs, std::uint32_t flags);
  void return_outward(std::uint16_t cs, const Descriptor& code, std::uint32_t ip, bool wide,
                      std::uint32_t stack_offset);
  void drop_privileged_segments();
  void interrupt(int vector, InterruptSource source, std::uint32_t error = 0);
  void interrupt_real(int vector);
  void interrupt_protected(int vector, InterruptSource source, bool has_error, std::uint32_t error);
  void read_inner_stack(int privilege, std::uint16_t& selector, std::uint32_t& offset);
  void switch_task(std::uint16_t selector, const Descriptor& descriptor, Transfer kind, bool from_interrupt,
                   bool has_error = false, std::uint32_t error = 0);
  void write_flags(std::uint32_t value, std::uint32_t mask);
  [[nodiscard]] int io_privilege() const { return static_cast<int>((system_flags_ >> 12) & 3); }
  [[nodiscard]] bool privileged(); // raises #GP unless CPL is 0
  void execute_table_group();      // 0F 00
  void execute_system_group();     // 0F 01
  void execute_load_rights();      // LAR
  void execute_load_limit();       // LSL
  void execute_verify(bool write); // VERR, VERW
  void execute_adjust_rpl();       // ARPL
  void execute_move_control();     // MOV to and from CR, DR and TR
  void execute_loadall286();
  void execute_loadall386();
  void set_cr0(std::uint32_t value);
  void set_cr3(std::uint32_t value);
  void enter_shutdown();

  bool take_interrupts(); // true if one was taken
  void run_instruction();
  void finish_instruction(std::uint8_t opcode, bool continued);
  void charge(int clocks) { cycles_ += static_cast<std::uint64_t>(static_cast<std::int64_t>(clocks)); }
  void charge_opcode(std::uint8_t opcode, bool continued);
  void charge_multiplier(std::uint32_t multiplier);
  void charge_second_operand();
  void charge_string(std::uint8_t opcode);
  void charge_fetch(bool continued);
  void charge_extended_memory();
  void charge_fault(std::uint8_t opcode);
  void charge_early_fault(std::uint8_t opcode);
  // The 80386's prefetcher and decoder.
  void begin_decoding();
  void decode_component();
  void fetch_dword();
  void wait_for_dword(std::uint32_t dword);
  void charge_decoding(bool continued);
  void restart_prefetch(std::uint32_t target);
  void charge_extended(std::uint8_t opcode);
  // Clocks by processor: 80186, 80286, 80386, 80486.
  void charge_by_model(int i186, int i286, int i386, int i486) {
    charge(k186 ? i186 : k286 ? i286 : k486 ? i486 : i386);
  }

  Link& link_;

  std::uint32_t eip_ = 0;
  Status status_;
  std::uint32_t system_flags_ = 0; // the rest of EFLAGS
  std::array<SegmentState, kSegments> segments_;
  TableState gdt_, idt_, ldt_, task_;
  std::uint32_t cr0_ = 0, cr2_ = 0, cr3_ = 0;
  std::array<std::uint32_t, 8> dr_{};
  std::array<std::uint32_t, 8> tr_{}; // the TLB's (and the 80486 cache's) test registers, which only hold values
  std::uint8_t cpl_ = 0;

  // The instruction.
  std::uint32_t fetch_ip_ = 0;
  const std::uint8_t* fetch_pointer_ = nullptr; // where the code is, if all of a longest instruction is in a page
  std::uint32_t saved_ip_ = 0;
  std::array<std::uint32_t, 8> saved_regs_{};
  Status saved_status_;
  std::uint32_t saved_system_flags_ = 0;
  std::uint8_t modrm_ = 0;
  std::uint8_t ea_segment_ = kDs;
  std::uint32_t ea_offset_ = 0;
  bool address32_ = false, operand32_ = false;
  std::uint8_t override_ = kSegments;
  std::uint8_t repeat_ = 0; // F2h or F3h
  int shift_count_ = 0;     // for the timing
  // For the timing, two bits for each access, the last in bits 0 and 1: it lay in two dwords; it ended with two cycles.
  std::uint8_t accesses_ = 0;
  std::uint8_t second_opcode_ = 0; // after 0Fh, for the timing
  std::uint8_t address_parts_ = 0; // for the timing: 2 with a base and an index, 3 with a displacement too
  bool locked_ = false;
  bool repeating_ = false;  // a string instruction that has already made a turn
  std::uint8_t opcode_ = 0; // for its next turn, which isn't fetched again
  std::uint32_t next_turn_ip_ = 0;
  std::uint64_t slice_end_ = 0;

  bool faulted_ = false;
  std::uint8_t fault_vector_ = 0;
  std::uint32_t fault_error_ = 0;

  bool halted_ = false, shut_down_ = false;
  bool intr_pin_ = false, nmi_pin_ = false, nmi_pending_ = false;
  bool nmi_blocked_ = false; // until IRET
  bool inhibit_ = false;     // no interrupt after STI, and after a load of SS
  bool inhibit_all_ = false; // no NMI or single step either: a load of SS
  bool interrupt_taken_ = false;
  std::uint8_t external_ = 0;      // the EXT bit of an error code, while an interrupt or a fault is delivered
  std::uint32_t debug_status_ = 0; // the DR6 bits of the traps this instruction has met
  bool code_breakpoints_ = false, data_breakpoints_ = false, alignment_checked_ = false;

  std::uint64_t cycles_ = 0;
  // The prefetch queue, for the time it costs: how many clocks' worth of bus is in it (see x86_core_timing.inl).
  std::int32_t queued_ = 0;
  int length_ = 0;               // of an instruction that has jumped; otherwise 0
  std::int32_t data_clocks_ = 0; // of this instruction's own bus cycles
  std::uint64_t instruction_start_ = 0;
  std::uint8_t code_wait_states_ = 0;
  std::uint64_t coprocessor_ready_ = 0; // when it has done its instruction
  int coprocessor_ratio_ = 1 << 8;      // its clocks in ours, times 256
  // The 80386's front end (see x86_core_timing.inl). Times are values of cycles_; dwords are linear addresses / 4.
  std::uint64_t bus_time_ = 0;                 // when the prefetcher's last bus cycle ended
  std::uint64_t decode_time_ = 0;              // when the last component was decoded
  std::array<std::uint64_t, 8> dword_times_{}; // when the queue's dwords arrived, by the low bits of their number
  std::array<std::uint64_t, 3> start_times_{}; // of the last three instructions
  std::uint8_t start_index_ = 0;               // the oldest of them
  std::uint32_t next_dword_ = 0;               // that the prefetcher will fetch
  std::uint32_t decoded_dword_ = 0;            // that the last component ended in
  std::int8_t flush_lead_ = 0;                 // clocks between the start of a target's fetch and the jump's end
  std::uint8_t posted_ = 0;                    // clocks that the last write still needs the bus for

  std::array<std::array<Tlb, kTlbEntries>, 2> tlb_; // by privilege: [1] is the user's
};

} // namespace vitrine::devices

#include "devices/cpu/x86/core/x86_core_alu.inl"
#include "devices/cpu/x86/core/x86_core_execute.inl"
#include "devices/cpu/x86/core/x86_core_memory.inl"
#include "devices/cpu/x86/core/x86_core_system.inl"
#include "devices/cpu/x86/core/x86_core_timing.inl"
