// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// step() and the instructions that don't belong to protected mode. Included by x86_core.h.

#pragma once

#include <bit>

namespace vitrine::devices {

// ---- an instruction ----

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::step() {
  slice_end_ = cycles_; // a repeated string instruction makes one turn
  run_instruction();
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::run(std::uint64_t until) {
  slice_end_ = until;
  while (cycles_ < until) {
    run_instruction();
  }
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::run_instruction() {
  if (nmi_pending_ || intr_pin_ || halted_) {
    if (take_interrupts()) {
      return;
    }
    if (halted_) {
      ++cycles_;
      return;
    }
  }
  const bool continued = repeating_;
  if constexpr (requires { link_.instruction_start(std::uint16_t{}, std::uint32_t{}, true); }) {
    if (!continued) {
      link_.instruction_start(segments_[kCs].selector, eip_, interrupt_taken_);
    }
  }
  interrupt_taken_ = false;
  instruction_start_ = cycles_;
  data_clocks_ = 0;
  length_ = 0;

  saved_ip_ = eip_;
  saved_regs_ = regs;
  saved_status_ = status_;
  saved_system_flags_ = system_flags_;
  inhibit_ = inhibit_all_ = false;
  if (continued) {
    fetch_ip_ = next_turn_ip_;
    finish_instruction(opcode_, true);
    return;
  }
  override_ = kSegments;
  repeat_ = 0;
  locked_ = false;
  modrm_ = 0xC0;
  address_parts_ = 0;
  accesses_ = 0;
  operand32_ = address32_ = k32 && segments_[kCs].big;

  if constexpr (k32) {
    if (code_breakpoints_ && !continued) {
      if ((system_flags_ & x86::kResume) == 0) {
        const std::uint32_t linear = segments_[kCs].base + eip_;
        for (int i = 0; i < 4; ++i) {
          if ((dr_[7] >> (i * 2) & 3) != 0 && (dr_[7] >> (16 + i * 4) & 3) == 0 &&
              dr_[static_cast<std::size_t>(i)] == linear) {
            dr_[6] |= 1U << i;
            raise(kDebug);
          }
        }
        if (faulted_) {
          deliver_fault();
          return;
        }
      }
    }
    system_flags_ &= ~x86::kResume;
  }

  begin_fetch();
  std::uint8_t opcode = fetch8();
  for (bool prefix = true; prefix;) {
    switch (opcode) {
    case 0x26:
    case 0x2E:
    case 0x36:
    case 0x3E:
      override_ = static_cast<std::uint8_t>((opcode >> 3) & 3);
      break;
    case 0x64:
    case 0x65:
      prefix = k32;
      override_ = k32 ? static_cast<std::uint8_t>(opcode - 0x60) : override_;
      break;
    case 0x66:
      prefix = k32;
      operand32_ = k32 && !segments_[kCs].big;
      break;
    case 0x67:
      prefix = k32;
      address32_ = k32 && !segments_[kCs].big;
      break;
    case 0xF1:
      prefix = !k32; // LOCK's other opcode; ICEBP on the 80386
      locked_ = locked_ || !k32;
      break;
    case 0xF0:
      locked_ = true;
      break;
    case 0xF2:
    case 0xF3:
      repeat_ = opcode;
      break;
    default:
      prefix = false;
      break;
    }
    if (prefix) {
      charge_by_model(2, 0, 0, 1); // on the 80386 it is a component to decode, and no more
      opcode = fetch8();
      prefix = !faulted_;
    }
  }

  if (!faulted_ && locked_) {
    lock_allowed(opcode);
  }
  opcode_ = opcode;
  finish_instruction(opcode, false);
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::finish_instruction(std::uint8_t opcode, bool continued) {
  if (!faulted_) {
    const bool traced = (saved_system_flags_ & x86::kTrap) != 0;
    if (k32 && operand32_) {
      execute<std::uint32_t>(opcode);
    } else {
      execute<std::uint16_t>(opcode);
    }
    if (k386 && faulted_) {
      charge_fault(opcode);
    } else {
      charge_opcode(opcode, continued);
      if (k286 && faulted_) {
        charge_early_fault(opcode);
      }
    }
    charge_fetch(continued);
    if (!faulted_) {
      eip_ = k32 ? fetch_ip_ : fetch_ip_ & 0xFFFF;
      if (traced && !inhibit_all_ && !interrupt_taken_) {
        debug_status_ |= 0x4000;
      }
      if (debug_status_ == 0) {
        return;
      }
      // Traps, taken between this instruction and the next.
      dr_[6] |= debug_status_;
      debug_status_ = 0;
      saved_ip_ = eip_;
      saved_regs_ = regs;
      saved_status_ = status_;
      saved_system_flags_ = system_flags_;
      repeating_ = false;
      interrupt(kDebug, InterruptSource::kHardware);
      if (!faulted_) {
        restart_prefetch(eip_);
        return;
      }
    }
  } else if constexpr (k386) {
    charge_fault(opcode);
    charge_fetch(continued);
  }
  deliver_fault();
}

template <class Link, X86Model kModel>
bool X86Core<Link, kModel>::take_interrupts() {
  if (shut_down_ && (!nmi_pending_ || nmi_blocked_)) {
    return false; // only an NMI or a reset ends it
  }
  int vector = -1;
  if (nmi_pending_ && !nmi_blocked_ && !inhibit_all_) {
    nmi_pending_ = false;
    nmi_blocked_ = kProtected;
    vector = kNmi;
  } else if (intr_pin_ && (system_flags_ & x86::kInterrupt) != 0 && !inhibit_) {
    bus_cycles(0, 1, 0, x86::BusCycle::kInterruptAcknowledge);
    vector = link_.interrupt_acknowledge();
  } else {
    return false;
  }
  halted_ = shut_down_ = false;
  repeating_ = false;
  saved_ip_ = eip_;
  saved_regs_ = regs;
  saved_status_ = status_;
  saved_system_flags_ = system_flags_;
  interrupt(vector, InterruptSource::kHardware);
  if (faulted_) {
    deliver_fault();
  } else {
    restart_prefetch(eip_);
  }
  interrupt_taken_ = true;
  return true;
}

// LOCK before anything that doesn't change memory is undefined from the 80386 on. (A register operand is found later.)
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::lock_allowed(std::uint8_t opcode) {
  if constexpr (kProtected && !k32) {
    if (protected_mode() && cpl_ > io_privilege()) {
      raise(kProtectionFault);
    }
  }
  if constexpr (k32) {
    const bool arithmetic = opcode < 0x38 && (opcode & 7) < 2;
    if (!arithmetic && !(opcode >= 0x80 && opcode <= 0x83) && opcode != 0x86 && opcode != 0x87 && opcode != 0x0F &&
        opcode != 0xF6 && opcode != 0xF7 && opcode != 0xFE && opcode != 0xFF) {
      undefined();
    }
  }
}

// Reads the operand, changes it and writes it back.
template <class Link, X86Model kModel>
template <class T, class Body>
void X86Core<Link, kModel>::modify_rm(Body body) {
  if (rm_is_register()) {
    if (k32 && locked_) {
      undefined();
      return;
    }
    set_reg<T>(modrm_rm(), body(reg<T>(modrm_rm())));
    return;
  }
  const T value = read<T>(ea_segment_, ea_offset_, Access::kModify);
  write<T>(ea_segment_, ea_offset_, body(value));
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::execute(std::uint8_t opcode) {
  using Byte = std::uint8_t;
  constexpr bool kWide = sizeof(T) == 4;
  if (faulted_) {
    return;
  }

  if (opcode < 0x40 && (opcode & 7) < 6) {
    const int operation = opcode >> 3;
    switch (opcode & 7) {
    case 0:
      decode_modrm();
      if (operation == 7) {
        static_cast<void>(subtract<Byte>(read_rm<Byte>(), reg<Byte>(modrm_reg())));
      } else {
        modify_rm<Byte>([&](Byte value) { return arithmetic<Byte>(operation, value, reg<Byte>(modrm_reg())); });
      }
      return;
    case 1:
      decode_modrm();
      if (operation == 7) {
        static_cast<void>(subtract<T>(read_rm<T>(), reg<T>(modrm_reg())));
      } else {
        modify_rm<T>([&](T value) { return arithmetic<T>(operation, value, reg<T>(modrm_reg())); });
      }
      return;
    case 2: {
      decode_modrm();
      const Byte value = arithmetic<Byte>(operation, reg<Byte>(modrm_reg()), read_rm<Byte>());
      if (operation != 7) {
        set_reg<Byte>(modrm_reg(), value);
      }
      return;
    }
    case 3: {
      decode_modrm();
      const T value = arithmetic<T>(operation, reg<T>(modrm_reg()), read_rm<T>());
      if (operation != 7) {
        set_reg<T>(modrm_reg(), value);
      }
      return;
    }
    case 4: {
      const Byte value = arithmetic<Byte>(operation, reg<Byte>(0), fetch8());
      if (operation != 7) {
        set_reg<Byte>(0, value);
      }
      return;
    }
    default: {
      const T value = arithmetic<T>(operation, reg<T>(kAx), fetch<T>());
      if (operation != 7) {
        set_reg<T>(kAx, value);
      }
      return;
    }
    }
  }

  switch (opcode) {
  case 0x06:
  case 0x0E:
  case 0x16:
  case 0x1E:
    push_segment<T>(opcode >> 3);
    return;
  case 0x07:
  case 0x17:
  case 0x1F: {
    const int segment = opcode >> 3;
    pop_segment<T>(segment);
    if (segment == kSs) {
      inhibit_ = inhibit_all_ = true;
    }
    return;
  }
  case 0x0F:
    if constexpr (kProtected) {
      execute_extended<T>();
    } else {
      undefined();
    }
    return;
  case 0x27:
    adjust_decimal(false);
    return;
  case 0x2F:
    adjust_decimal(true);
    return;
  case 0x37:
    adjust_ascii(false);
    return;
  case 0x3F:
    adjust_ascii(true);
    return;

  case 0x60:
    push_all<T>();
    return;
  case 0x61:
    pop_all<T>();
    return;
  case 0x62:
    bound<T>();
    return;
  case 0x63:
    if constexpr (kProtected) {
      execute_adjust_rpl();
    } else {
      undefined();
    }
    return;
  case 0x68:
    push<T>(fetch<T>());
    return;
  case 0x69: {
    decode_modrm();
    const T value = read_rm<T>();
    set_reg<T>(modrm_reg(), multiply_signed<T>(value, fetch<T>()));
    return;
  }
  case 0x6A:
    push<T>(static_cast<T>(static_cast<std::int8_t>(fetch8())));
    return;
  case 0x6B: {
    decode_modrm();
    const T value = read_rm<T>();
    set_reg<T>(modrm_reg(), multiply_signed<T>(value, static_cast<T>(static_cast<std::int8_t>(fetch8()))));
    return;
  }
  case 0x6C:
  case 0x6E:
  case 0xA4:
  case 0xA6:
  case 0xAA:
  case 0xAC:
  case 0xAE:
    string_instruction<Byte>(opcode);
    return;
  case 0x6D:
  case 0x6F:
  case 0xA5:
  case 0xA7:
  case 0xAB:
  case 0xAD:
  case 0xAF:
    string_instruction<T>(opcode);
    return;

  case 0x80:
  case 0x82: {
    decode_modrm();
    arithmetic_group<Byte>(fetch8());
    return;
  }
  case 0x81: {
    decode_modrm();
    if (k32 && locked_ && modrm_reg() == 7) {
      undefined();
      return;
    }
    arithmetic_group<T>(fetch<T>());
    return;
  }
  case 0x83: {
    decode_modrm();
    arithmetic_group<T>(static_cast<T>(static_cast<std::int8_t>(fetch8())));
    return;
  }
  case 0x84:
    decode_modrm();
    static_cast<void>(logic<Byte>(static_cast<Byte>(read_rm<Byte>() & reg<Byte>(modrm_reg()))));
    return;
  case 0x85:
    decode_modrm();
    static_cast<void>(logic<T>(static_cast<T>(read_rm<T>() & reg<T>(modrm_reg()))));
    return;
  case 0x86: {
    decode_modrm();
    const Byte other = reg<Byte>(modrm_reg());
    modify_rm<Byte>([&](Byte value) {
      set_reg<Byte>(modrm_reg(), value);
      return other;
    });
    return;
  }
  case 0x87: {
    decode_modrm();
    const T other = reg<T>(modrm_reg());
    modify_rm<T>([&](T value) {
      set_reg<T>(modrm_reg(), value);
      return other;
    });
    return;
  }
  case 0x88:
    decode_modrm();
    write_rm<Byte>(reg<Byte>(modrm_reg()));
    return;
  case 0x89:
    decode_modrm();
    write_rm<T>(reg<T>(modrm_reg()));
    return;
  case 0x8A:
    decode_modrm();
    set_reg<Byte>(modrm_reg(), read_rm<Byte>());
    return;
  case 0x8B:
    decode_modrm();
    set_reg<T>(modrm_reg(), read_rm<T>());
    return;
  case 0x8C: {
    decode_modrm();
    const int segment = k186 ? modrm_reg() & 3 : modrm_reg();
    if (segment >= (k32 ? 6 : 4)) {
      undefined();
      return;
    }
    const std::uint16_t selector = segments_[static_cast<std::size_t>(segment)].selector;
    if (rm_is_register()) {
      set_reg<T>(modrm_rm(), selector); // zero-extended
    } else {
      write_rm<std::uint16_t>(selector);
    }
    return;
  }
  case 0x8D:
    decode_modrm();
    if (rm_is_register()) {
      undefined();
      return;
    }
    set_reg<T>(modrm_reg(), static_cast<T>(ea_offset_));
    return;
  case 0x8E: {
    decode_modrm();
    const int segment = k186 ? modrm_reg() & 3 : modrm_reg();
    if (segment >= (k32 ? 6 : 4) || (segment == kCs && !k186)) {
      undefined();
      return;
    }
    load_segment(segment, read_rm<std::uint16_t>());
    if (segment == kSs) {
      inhibit_ = inhibit_all_ = true;
    }
    return;
  }
  case 0x8F: {
    // The address is worked out with the stack pointer already moved.
    const std::uint32_t pointer = regs[kSp] & stack_mask();
    set_stack_pointer(regs[kSp] + sizeof(T));
    decode_modrm();
    if (modrm_reg() != 0 && !k186) {
      undefined();
      return;
    }
    const T value = read<T>(kSs, pointer);
    const bool popped = !faulted_;
    write_rm<T>(value);
    if (k286 && popped && faulted_) {
      saved_regs_[kSp] = regs[kSp]; // the 80286 doesn't put the stack pointer back
    }
    return;
  }

  case 0x90:
    return;
  case 0x98:
    if constexpr (kWide) {
      regs[kAx] = x86_detail::sign_extend(reg<std::uint16_t>(kAx));
    } else {
      set_reg<T>(kAx, static_cast<T>(static_cast<std::int8_t>(reg<Byte>(0))));
    }
    return;
  case 0x99:
    set_reg<T>(kDx, static_cast<T>(x86_detail::top_bit(reg<T>(kAx)) != 0 ? ~T{0} : T{0}));
    return;
  case 0x9A: {
    const std::uint32_t offset = fetch<T>();
    const std::uint16_t selector = fetch16();
    if (!faulted_) {
      far_transfer(Transfer::kCall, selector, offset, kWide);
    }
    return;
  }
  case 0x9B:
    if constexpr (kProtected) {
      if ((cr0_ & (kCr0Monitor | kCr0TaskSwitched)) == (kCr0Monitor | kCr0TaskSwitched)) {
        raise(kNoExtension);
        return;
      }
    }
    wait_for_fpu();
    return;
  case 0x9C:
    push_flags<T>();
    return;
  case 0x9D:
    pop_flags<T>();
    return;
  case 0x9E: {
    const std::uint32_t kept = flags() & ~0xFFU;
    set_flags(kept | reg<Byte>(4));
    return;
  }
  case 0x9F:
    set_reg<Byte>(4, static_cast<Byte>(flags()));
    return;

  case 0xA0:
  case 0xA1:
  case 0xA2:
  case 0xA3: {
    const std::uint32_t offset = k32 && address32_ ? fetch32() : fetch16();
    switch (opcode & 3) {
    case 0:
      set_reg<Byte>(0, read<Byte>(data_segment(), offset));
      return;
    case 1:
      set_reg<T>(kAx, read<T>(data_segment(), offset));
      return;
    case 2:
      write<Byte>(data_segment(), offset, reg<Byte>(0));
      return;
    default:
      write<T>(data_segment(), offset, reg<T>(kAx));
      return;
    }
  }
  case 0xA8:
    static_cast<void>(logic<Byte>(static_cast<Byte>(reg<Byte>(0) & fetch8())));
    return;
  case 0xA9:
    static_cast<void>(logic<T>(static_cast<T>(reg<T>(kAx) & fetch<T>())));
    return;

  case 0xC0:
    decode_modrm();
    shift_group<Byte>(fetch8());
    return;
  case 0xC1:
    decode_modrm();
    shift_group<T>(fetch8());
    return;
  case 0xC2: {
    const std::uint16_t release = fetch16();
    const T target = pop<T>();
    set_stack_pointer(regs[kSp] + release);
    jump_near<T>(target);
    return;
  }
  case 0xC3:
    jump_near<T>(pop<T>());
    return;
  case 0xC4:
    load_far_pointer<T>(kEs);
    return;
  case 0xC5:
    load_far_pointer<T>(kDs);
    return;
  case 0xC6:
    decode_modrm();
    if (modrm_reg() != 0 && !k186) {
      undefined();
      return;
    }
    {
      const Byte value = fetch8();
      write_rm<Byte>(value);
    }
    return;
  case 0xC7:
    decode_modrm();
    if (modrm_reg() != 0 && !k186) {
      undefined();
      return;
    }
    {
      const T value = fetch<T>();
      write_rm<T>(value);
    }
    return;
  case 0xC8:
    enter<T>();
    return;
  case 0xC9: {
    const std::uint32_t frame = regs[kBp];
    const T value = read<T>(kSs, frame & stack_mask());
    set_stack_pointer(frame + sizeof(T));
    set_reg<T>(kBp, value);
    return;
  }
  case 0xCA: {
    const std::uint16_t release = fetch16();
    far_return(kWide, release);
    return;
  }
  case 0xCB:
    far_return(kWide, 0);
    return;
  case 0xCC:
    eip_ = next_ip();
    interrupt(kBreakpoint, InterruptSource::kSoftware);
    return;
  case 0xCD: {
    const Byte vector = fetch8();
    if (faulted_) {
      return;
    }
    if (virtual_mode() && io_privilege() < 3) {
      raise(kProtectionFault);
      return;
    }
    eip_ = next_ip();
    interrupt(vector, InterruptSource::kSoftware);
    return;
  }
  case 0xCE:
    if (status_.overflow != 0) {
      eip_ = next_ip();
      charge_by_model(44, 21, 33, 25);
      interrupt(kOverflowTrap, InterruptSource::kSoftware);
    }
    return;
  case 0xCF:
    interrupt_return(kWide);
    return;

  case 0xD0:
    decode_modrm();
    shift_group<Byte>(1);
    return;
  case 0xD1:
    decode_modrm();
    shift_group<T>(1);
    return;
  case 0xD2:
    decode_modrm();
    shift_group<Byte>(reg<Byte>(1));
    return;
  case 0xD3:
    decode_modrm();
    shift_group<T>(reg<Byte>(1));
    return;
  case 0xD4: {
    const Byte base = fetch8();
    if (faulted_) {
      return;
    }
    const Byte value = reg<Byte>(0);
    if (base == 0) {
      if constexpr (kBitwiseDivider) {
        set_division_fault_flags<Byte>(value, 0);
      }
      raise(kDivideError);
      return;
    }
    set_reg<Byte>(4, static_cast<Byte>(value / base));
    set_reg<Byte>(0, logic<Byte>(static_cast<Byte>(value % base)));
    return;
  }
  case 0xD5: {
    const Byte base = fetch8();
    const auto product = static_cast<Byte>(reg<Byte>(4) * base);
    charge_multiplier(base);
    const Byte value = add<Byte>(reg<Byte>(0), product);
    if constexpr (k286) { // like a multiplication
      status_.overflow = status_.carry;
    }
    set_reg<std::uint16_t>(kAx, value);
    return;
  }
  case 0xD6:
    set_reg<Byte>(0, status_.carry != 0 ? 0xFF : 0x00);
    return; // SALC
  case 0xD7: {
    const std::uint32_t offset = (regs[kBx] + reg<Byte>(0)) & address_mask();
    set_reg<Byte>(0, read<Byte>(data_segment(), offset));
    return;
  }
  case 0xD8:
  case 0xD9:
  case 0xDA:
  case 0xDB:
  case 0xDC:
  case 0xDD:
  case 0xDE:
  case 0xDF:
    execute_escape(opcode);
    return;

  case 0xE0:
  case 0xE1:
  case 0xE2: {
    const auto displacement = static_cast<std::uint32_t>(static_cast<std::int8_t>(fetch8()));
    const std::uint32_t count = (address_reg(kCx) - 1) & address_mask();
    set_address_reg(kCx, count);
    const bool zero = status_.zero == 0;
    if (count != 0 && (opcode == 0xE2 || zero == (opcode == 0xE1))) {
      jump_relative<T>(displacement);
      charge_by_model(10, 4, -3, 1);
    }
    return;
  }
  case 0xE3: {
    const auto displacement = static_cast<std::uint32_t>(static_cast<std::int8_t>(fetch8()));
    if (address_reg(kCx) == 0) {
      jump_relative<T>(displacement);
      charge_by_model(10, 4, 5, 3);
    }
    return;
  }
  case 0xE4:
  case 0xE5:
  case 0xE6:
  case 0xE7:
  case 0xEC:
  case 0xED:
  case 0xEE:
  case 0xEF: {
    const std::uint16_t port = (opcode & 8) != 0 ? reg<std::uint16_t>(kDx) : fetch8();
    const bool byte = (opcode & 1) == 0;
    if (faulted_ || !port_allowed(port, byte ? 1 : static_cast<int>(sizeof(T)))) {
      return;
    }
    if ((opcode & 2) == 0) {
      if (byte) {
        set_reg<Byte>(0, read_port<Byte>(port));
      } else {
        set_reg<T>(kAx, read_port<T>(port));
      }
    } else if (byte) {
      write_port<Byte>(port, reg<Byte>(0));
    } else {
      write_port<T>(port, reg<T>(kAx));
    }
    return;
  }
  case 0xE8: {
    const T displacement = fetch<T>();
    const std::uint32_t target = next_ip() + displacement;
    push<T>(static_cast<T>(next_ip()));
    jump_near<T>(target);
    return;
  }
  case 0xE9: {
    const T displacement = fetch<T>();
    jump_relative<T>(displacement);
    return;
  }
  case 0xEA: {
    const std::uint32_t offset = fetch<T>();
    const std::uint16_t selector = fetch16();
    if (!faulted_) {
      far_transfer(Transfer::kJump, selector, offset, kWide);
    }
    return;
  }
  case 0xEB:
    jump_relative<T>(static_cast<std::uint32_t>(static_cast<std::int8_t>(fetch8())));
    return;

  case 0xF1: // ICEBP
    if constexpr (k32) {
      eip_ = next_ip();
      interrupt(kDebug, InterruptSource::kHardware);
    }
    return;
  case 0xF4:
    if (privileged()) {
      halted_ = true;
    }
    return;
  case 0xF5:
    status_.carry ^= 1;
    return;
  case 0xF6:
    decode_modrm();
    unary_group<Byte>();
    return;
  case 0xF7:
    decode_modrm();
    unary_group<T>();
    return;
  case 0xF8:
    status_.carry = 0;
    return;
  case 0xF9:
    status_.carry = 1;
    return;
  case 0xFA:
  case 0xFB:
    if ((protected_mode() || virtual_mode()) && cpl_ > io_privilege()) {
      raise(kProtectionFault);
      return;
    }
    if (opcode == 0xFA) {
      system_flags_ &= ~x86::kInterrupt;
    } else {
      inhibit_ = (system_flags_ & x86::kInterrupt) == 0;
      system_flags_ |= x86::kInterrupt;
    }
    return;
  case 0xFC:
    system_flags_ &= ~x86::kDirection;
    return;
  case 0xFD:
    system_flags_ |= x86::kDirection;
    return;
  case 0xFE:
    decode_modrm();
    if (modrm_reg() > 1) {
      undefined();
      return;
    }
    step_group<Byte>();
    return;
  case 0xFF:
    decode_modrm();
    step_group<T>();
    return;
  default:
    break;
  }

  const int index = opcode & 7;
  switch (opcode & 0xF8) {
  case 0x40:
    set_reg<T>(index, increment<T>(reg<T>(index)));
    return;
  case 0x48:
    set_reg<T>(index, decrement<T>(reg<T>(index)));
    return;
  case 0x50:
    if constexpr (k186) {
      if (index == kSp) { // these push the new value of SP
        push<std::uint16_t>(static_cast<std::uint16_t>(regs[kSp] - 2));
        return;
      }
    }
    push<T>(reg<T>(index));
    return;
  case 0x58: {
    const T value = pop<T>();
    set_reg<T>(index, value);
    return;
  }
  case 0x70:
  case 0x78: {
    const auto displacement = static_cast<std::uint32_t>(static_cast<std::int8_t>(fetch8()));
    if (condition(opcode & 15)) {
      jump_relative<T>(displacement);
      charge_by_model(9, 4, 4, 2);
    }
    return;
  }
  case 0x90: {
    const T value = reg<T>(index);
    set_reg<T>(index, reg<T>(kAx));
    set_reg<T>(kAx, value);
    return;
  }
  case 0xB0:
    set_reg<Byte>(index, fetch8());
    return;
  case 0xB8:
    set_reg<T>(index, fetch<T>());
    return;
  default:
    undefined();
    return;
  }
}

// ---- groups ----

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::arithmetic_group(T immediate) {
  const int operation = modrm_reg();
  if (operation == 7) {
    if (k32 && locked_) {
      undefined();
      return;
    }
    static_cast<void>(subtract<T>(read_rm<T>(), immediate));
    return;
  }
  modify_rm<T>([&](T value) { return arithmetic<T>(operation, value, immediate); });
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::unary_group() {
  const int operation = modrm_reg();
  if (k32 && locked_ && operation != 2 && operation != 3) {
    undefined();
    return;
  }
  switch (operation) {
  case 0:
  case 1: {
    const T immediate = fetch<T>();
    static_cast<void>(logic<T>(static_cast<T>(read_rm<T>() & immediate)));
    return;
  }
  case 2:
    modify_rm<T>([](T value) { return static_cast<T>(~value); });
    return;
  case 3:
    modify_rm<T>([this](T value) { return subtract<T>(0, value); });
    return;
  case 4:
    multiply<T>(read_rm<T>());
    return;
  case 5:
    multiply_signed<T>(read_rm<T>());
    return;
  case 6:
    divide<T>(read_rm<T>());
    return;
  default:
    divide_signed<T>(read_rm<T>());
    return;
  }
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::step_group() {
  constexpr bool kWide = sizeof(T) == 4;
  const int operation = modrm_reg();
  if (k32 && locked_ && operation > 1) {
    undefined();
    return;
  }
  if (operation == 0) {
    modify_rm<T>([this](T value) { return increment<T>(value); });
    return;
  }
  if (operation == 1) {
    modify_rm<T>([this](T value) { return decrement<T>(value); });
    return;
  }
  if constexpr (sizeof(T) > 1) {
    switch (operation) {
    case 2: {
      const T target = read_rm<T>();
      push<T>(static_cast<T>(next_ip()));
      jump_near<T>(target);
      return;
    }
    case 3:
    case 5: {
      if (rm_is_register()) {
        undefined();
        return;
      }
      const T offset = read<T>(ea_segment_, ea_offset_);
      const auto selector = read<std::uint16_t>(ea_segment_, (ea_offset_ + sizeof(T)) & address_mask());
      if (!faulted_) {
        far_transfer(operation == 3 ? Transfer::kCall : Transfer::kJump, selector, offset, kWide);
      }
      return;
    }
    case 4:
      jump_near<T>(read_rm<T>());
      return;
    case 6: {
      const T value = read_rm<T>();
      push<T>(value);
      return;
    }
    default:
      undefined();
      return;
    }
  }
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::shift_group(int count) {
  const int operation = modrm_reg();
  shift_count_ = count & 31;
  modify_rm<T>([&](T value) { return shift<T>(operation, value, count); });
}

// ---- the stack ----

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::push_all() {
  const T original = reg<T>(kSp);
  bool faulted = false;
  for (int i = 0; i < 8; ++i) {
    push<T>(i == kSp ? original : reg<T>(i));
    if constexpr (k32) {
      // The 80386 goes on to the last register after a push that doesn't fit, and takes the fault then.
      if (faulted_ && fault_vector_ == kStackFault) {
        faulted = true;
        faulted_ = false;
      }
    }
  }
  if (faulted) {
    raise(kStackFault);
  }
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::pop_all() {
  for (int i = 7; i >= 0; --i) {
    const T value = pop<T>();
    if (i != kSp) {
      set_reg<T>(i, value);
      if (k32 && !faulted_) { // stays if a later one faults
        saved_regs_[static_cast<std::size_t>(i)] = regs[static_cast<std::size_t>(i)];
      }
    } else if (sizeof(T) == 4 && stack_mask() == 0xFFFF) {
      // On a 16-bit stack only the lower half of ESP is left out.
      regs[kSp] = (static_cast<std::uint32_t>(value) & 0xFFFF0000) | (regs[kSp] & 0xFFFF);
    }
  }
}

// Only a word is written, whatever the stack pointer moves by.
template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::push_segment(int segment) {
  const std::uint32_t pointer = (regs[kSp] - sizeof(T)) & stack_mask();
  write<std::uint16_t>(kSs, pointer, segments_[static_cast<std::size_t>(segment)].selector);
  set_stack_pointer(pointer);
}

// Only a word is read, whatever the stack pointer moves by.
template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::pop_segment(int segment) {
  const auto selector = read<std::uint16_t>(kSs, regs[kSp] & stack_mask());
  const std::uint32_t pointer = regs[kSp];
  set_stack_pointer(pointer + sizeof(T));
  load_segment(segment, selector);
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::enter() {
  const std::uint16_t size = fetch16();
  const int level = fetch8() & 31;
  push<T>(reg<T>(kBp));
  const std::uint32_t frame = regs[kSp];
  if (level > 0) {
    std::uint32_t pointer = regs[kBp];
    for (int i = 1; i < level; ++i) {
      pointer -= sizeof(T);
      push<T>(read<T>(kSs, pointer & stack_mask()));
    }
    push<T>(static_cast<T>(frame));
    charge_by_model(10 + (level - 1) * 16, 4 + (level - 1) * 4, level == 1 ? 2 : 2 + level * 4, 3 + (level - 1) * 3);
  }
  set_reg<T>(kBp, static_cast<T>(frame));
  set_stack_pointer(regs[kSp] - size);
  if constexpr (k32) {
    if ((regs[kSp] & 3) + sizeof(T) > 4) {
      charge_by_model(0, 0, 6, 0); // the 80386 tries the stack's new end, here in two dwords
    }
    // The new end of the stack has to be writable already.
    if (!faulted_ && (cr0_ & kCr0Paging) != 0) {
      static_cast<void>(find_page(segments_[kSs].base + (regs[kSp] & stack_mask()), true, user_mode()));
    }
  }
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::bound() {
  decode_modrm();
  if (rm_is_register()) {
    undefined();
    return;
  }
  using S = x86_detail::Signed<T>;
  const auto index = static_cast<S>(reg<T>(modrm_reg()));
  const auto lower = static_cast<S>(read<T>(ea_segment_, ea_offset_));
  const auto upper = static_cast<S>(read<T>(ea_segment_, (ea_offset_ + sizeof(T)) & address_mask()));
  if (index < lower || index > upper) {
    raise(kBoundsCheck);
  }
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::push_flags() {
  if (virtual_mode() && io_privilege() < 3) {
    raise(kProtectionFault);
    return;
  }
  push<T>(static_cast<T>(flags() & ~(x86::kResume | x86::kVirtual86)));
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::pop_flags() {
  if (virtual_mode() && io_privilege() < 3) {
    raise(kProtectionFault);
    return;
  }
  const T value = pop<T>();
  if (faulted_) {
    return;
  }
  std::uint32_t mask = sizeof(T) == 4 ? 0xFFFFFFFF & ~(x86::kResume | x86::kVirtual86) : 0xFFFF;
  if constexpr (kProtected) {
    if (protected_mode() || virtual_mode()) {
      if (cpl_ != 0) {
        mask &= ~x86::kIoPrivilege;
      }
      if (cpl_ > io_privilege()) {
        mask &= ~x86::kInterrupt;
      }
    } else if constexpr (!k32) {
      mask &= ~(x86::kIoPrivilege | x86::kNestedTask); // the 80286 keeps them 0 in real mode
    }
  }
  write_flags(value, mask);
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::write_flags(std::uint32_t value, std::uint32_t mask) {
  set_flags((flags() & ~mask) | (value & mask));
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::jump_near(std::uint32_t target) {
  if constexpr (sizeof(T) == 2) {
    target &= 0xFFFF;
  }
  if constexpr (!k186) {
    if (!faulted_ && target > segments_[kCs].limit) {
      raise(kProtectionFault);
      return;
    }
  }
  jump_to(target);
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::load_far_pointer(int segment) {
  decode_modrm();
  if (rm_is_register()) {
    undefined();
    return;
  }
  const T offset = read<T>(ea_segment_, ea_offset_);
  const auto selector = read<std::uint16_t>(ea_segment_, (ea_offset_ + sizeof(T)) & address_mask());
  load_segment(segment, selector);
  set_reg<T>(modrm_reg(), offset);
  if (segment == kSs) {
    inhibit_ = inhibit_all_ = true;
  }
}

// ---- strings ----

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::string_turn(std::uint8_t opcode) {
  const std::uint32_t step = string_step(static_cast<int>(sizeof(T)));
  const auto advance = [&](int index) { set_address_reg(index, address_reg(index) + step); };
  // A fault leaves the 80286's index registers and count as far on as its microcode had got: the registers used so far
  // have moved, and the count is one ahead after a read and two after a write.
  const auto keep = [&]([[maybe_unused]] std::initializer_list<int> indexes, [[maybe_unused]] std::uint32_t ahead) {
    if constexpr (k286) {
      for (const int index : indexes) {
        advance(index);
        saved_regs_[static_cast<std::size_t>(index)] = regs[static_cast<std::size_t>(index)];
      }
      if (repeat_ != 0) {
        saved_regs_[kCx] = (regs[kCx] - ahead) & 0xFFFF;
      }
    }
  };
  switch (opcode & 0xFE) {
  case 0x6C: {
    const auto port = reg<std::uint16_t>(kDx);
    // The destination is checked before the port is read.
    if (!port_allowed(port, static_cast<int>(sizeof(T)))) {
      return;
    }
    if (!check_segment(kEs, address_reg(kDi), sizeof(T), Access::kWrite)) {
      keep({kDi}, 2);
      return;
    }
    write<T>(kEs, address_reg(kDi), read_port<T>(port));
    advance(kDi);
    return;
  }
  case 0x6E: {
    const auto port = reg<std::uint16_t>(kDx);
    if (!port_allowed(port, static_cast<int>(sizeof(T)))) {
      return;
    }
    const T value = read<T>(data_segment(), address_reg(kSi));
    if (faulted_) {
      keep({kSi}, 1);
      return;
    }
    write_port<T>(port, value);
    advance(kSi);
    return;
  }
  case 0xA4: {
    const T value = read<T>(data_segment(), address_reg(kSi));
    if (faulted_) {
      keep({kSi}, 1);
      return;
    }
    write<T>(kEs, address_reg(kDi), value);
    if (faulted_) {
      keep({kSi, kDi}, 2);
      return;
    }
    advance(kSi);
    advance(kDi);
    return;
  }
  case 0xA6: {
    T first = 0;
    T second = 0;
    if constexpr (!k186) { // the destination comes first
      second = read<T>(kEs, address_reg(kDi));
      if (faulted_) {
        if constexpr (k286) {
          keep({kDi}, 0);
        }
        return;
      }
      first = read<T>(data_segment(), address_reg(kSi));
      if (faulted_) {
        if constexpr (k286) {
          keep({kSi, kDi}, 1);
        }
        return;
      }
    } else {
      first = read<T>(data_segment(), address_reg(kSi));
      second = read<T>(kEs, address_reg(kDi));
      if (faulted_) {
        return;
      }
    }
    static_cast<void>(subtract<T>(first, second));
    advance(kSi);
    advance(kDi);
    return;
  }
  case 0xAA:
    write<T>(kEs, address_reg(kDi), reg<T>(kAx));
    if (faulted_) {
      keep({kDi}, 2);
      return;
    }
    advance(kDi);
    return;
  case 0xAC: {
    const T value = read<T>(data_segment(), address_reg(kSi));
    if (faulted_) {
      keep({kSi}, 1);
      return;
    }
    set_reg<T>(kAx, value);
    advance(kSi);
    return;
  }
  default: {
    const T value = read<T>(kEs, address_reg(kDi));
    if (faulted_) {
      keep({kDi}, 1);
      return;
    }
    static_cast<void>(subtract<T>(reg<T>(kAx), value));
    advance(kDi);
    return;
  }
  }
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::string_instruction(std::uint8_t opcode) {
  if (repeat_ == 0) {
    string_turn<T>(opcode);
    return;
  }
  const bool compares = (opcode & 0xFE) == 0xA6 || (opcode & 0xFE) == 0xAE;
  if (address_reg(kCx) == 0) {
    repeating_ = false;
    return;
  }
  for (;;) {
    string_turn<T>(opcode);
    if (faulted_) {
      return;
    }
    const std::uint32_t count = (address_reg(kCx) - 1) & address_mask();
    set_address_reg(kCx, count);
    charge_string(opcode);
    if (count == 0 || (compares && (status_.zero == 0) != (repeat_ == 0xF3))) {
      repeating_ = false;
      return;
    }
    // A fault from here on goes back to this turn, not to the first.
    saved_regs_ = regs;
    saved_status_ = status_;
    repeating_ = true;
    if (cycles_ >= slice_end_ || intr_pin_ || nmi_pending_ || debug_status_ != 0 || (system_flags_ & x86::kTrap) != 0) {
      next_turn_ip_ = fetch_ip_;
      fetch_ip_ = saved_ip_;
      return;
    }
  }
}

// ---- the coprocessor ----

template <class Link, X86Model kModel>
X87* X86Core<Link, kModel>::find_coprocessor() {
  if constexpr (requires { link_.coprocessor(); }) {
    return link_.coprocessor();
  } else {
    return nullptr;
  }
}

// WAIT, and what every ESC but the "no wait" ones begins with.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::wait_for_fpu() {
  const X87* coprocessor = find_coprocessor();
  if (coprocessor == nullptr) {
    return;
  }
  if (coprocessor_ready_ > cycles_) {
    cycles_ = coprocessor_ready_;
  }
  if constexpr (kProtected) {
    constexpr bool kOwnInterrupt = requires { link_.processor_extension_error(); };
    if (coprocessor->error() && (k486 ? (cr0_ & kCr0NumericError) != 0 || !kOwnInterrupt : !kOwnInterrupt)) {
      raise(kExtensionError);
    }
  }
}

// By dwords or words, as the bus does. Stores nothing once there has been a fault.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::transfer_coprocessor_operand(X87::Buffer& buffer, int bytes, bool store) {
  using Unit = std::conditional_t<k32, std::uint32_t, std::uint16_t>;
  const auto move = [&]<class T>(T, int at) {
    const std::uint32_t offset = (ea_offset_ + static_cast<std::uint32_t>(at)) & address_mask();
    const auto first = static_cast<std::size_t>(at);
    if (store) {
      T value = 0;
      for (std::size_t i = 0; i < sizeof(T); ++i) {
        value = static_cast<T>(value | static_cast<T>(buffer[first + i]) << (8 * i));
      }
      write<T>(ea_segment_, offset, value);
    } else {
      const T value = read<T>(ea_segment_, offset);
      for (std::size_t i = 0; i < sizeof(T); ++i) {
        buffer[first + i] = static_cast<std::uint8_t>(value >> (8 * i));
      }
    }
  };
  int at = 0;
  for (; at + static_cast<int>(sizeof(Unit)) <= bytes && !faulted_; at += static_cast<int>(sizeof(Unit))) {
    move(Unit{}, at);
  }
  if (at < bytes && !faulted_) {
    move(std::uint16_t{}, at);
  }
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::execute_escape(std::uint8_t opcode) {
  decode_modrm();
  if constexpr (kProtected) {
    if ((cr0_ & (kCr0Emulate | kCr0TaskSwitched)) != 0) {
      raise(kNoExtension);
      return;
    }
  }
  X87* coprocessor = find_coprocessor();
  if (coprocessor == nullptr) {
    // Nothing answers, but the operand's address is still checked.
    if (!rm_is_register()) {
      static_cast<void>(read<std::uint16_t>(ea_segment_, ea_offset_));
    }
    return;
  }
  if (!X87::without_wait(opcode, modrm_)) {
    wait_for_fpu();
  }
  if (faulted_) {
    return;
  }

  X87::Buffer buffer{};
  const X87::Operand operand = X87::operand(opcode, modrm_, operand32_);
  X87::Pointers pointers;
  pointers.code_selector = segments_[kCs].selector;
  pointers.code_offset = saved_ip_;
  pointers.code_linear = segments_[kCs].base + saved_ip_;
  if (!rm_is_register()) {
    pointers.data_selector = segments_[ea_segment_].selector;
    pointers.data_offset = ea_offset_;
    pointers.data_linear = segments_[ea_segment_].base + ea_offset_;
  }
  if (operand.bytes != 0 && !operand.store) {
    transfer_coprocessor_operand(buffer, operand.bytes, false);
    if (faulted_) {
      return;
    }
  }
  const X87 before = *coprocessor;
  const bool stores = coprocessor->execute(opcode, modrm_, buffer, pointers, {protected_mode(), operand32_});
  if (stores) {
    transfer_coprocessor_operand(buffer, operand.bytes, true);
    if (faulted_) {
      *coprocessor = before; // to be done again
      return;
    }
  }
  if (opcode == 0xDF && modrm_ == 0xE0 && !k186) {
    set_reg<std::uint16_t>(kAx, coprocessor->status_word());
  }
  if constexpr (requires { link_.processor_extension_error(); }) {
    if (coprocessor->error() && !before.error() && !(k486 && (cr0_ & kCr0NumericError) != 0)) {
      link_.processor_extension_error();
    }
  }
  // The CPU goes on while the coprocessor works, unless it waits for the result.
  const int clocks = coprocessor->clocks() * coprocessor_ratio_ / 256;
  if (operand.store) {
    charge(clocks);
  } else {
    coprocessor_ready_ = cycles_ + static_cast<std::uint64_t>(clocks);
  }
}

// ---- 0Fh ----

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::execute_extended() {
  using Byte = std::uint8_t;
  const std::uint8_t opcode = fetch8();
  if (faulted_) {
    return;
  }
  second_opcode_ = opcode;
  if constexpr (k32) {
    const bool bit_change = opcode == 0xAB || opcode == 0xB3 || opcode == 0xBB || opcode == 0xBA;
    const bool exchange = k486 && (opcode == 0xB0 || opcode == 0xB1 || opcode == 0xC0 || opcode == 0xC1);
    if (locked_ && !bit_change && !exchange) {
      undefined();
      return;
    }
  }
  switch (opcode) {
  case 0x00:
    execute_table_group();
    return;
  case 0x01:
    execute_system_group();
    return;
  case 0x02:
    execute_load_rights();
    return;
  case 0x03:
    execute_load_limit();
    return;
  case 0x05:
    if constexpr (k286) {
      execute_loadall286();
    } else {
      undefined();
    }
    return;
  case 0x06:
    if (privileged()) {
      set_cr0(cr0_ & ~kCr0TaskSwitched);
    }
    return;
  default:
    break;
  }
  if constexpr (!k32) {
    undefined();
    return;
  } else {
    if (opcode >= 0x80 && opcode < 0x90) {
      const T displacement = fetch<T>();
      if (condition(opcode & 15)) {
        jump_relative<T>(displacement);
        charge_by_model(0, 0, 4, 2);
      }
      return;
    }
    if (opcode >= 0x90 && opcode < 0xA0) {
      decode_modrm();
      write_rm<Byte>(condition(opcode & 15) ? 1 : 0);
      return;
    }
    switch (opcode) {
    case 0x07:
      if constexpr (!k486) {
        execute_loadall386();
      } else {
        undefined();
      }
      return;
    case 0x08: // INVD
    case 0x09: // WBINVD
      if (!k486) {
        undefined();
      } else {
        static_cast<void>(privileged());
      }
      return;
    case 0x20:
    case 0x21:
    case 0x22:
    case 0x23:
    case 0x24:
    case 0x26:
      ea_offset_ = opcode;
      execute_move_control();
      return;
    case 0xA0:
      push_segment<T>(kFs);
      return;
    case 0xA8:
      push_segment<T>(kGs);
      return;
    case 0xA1:
      pop_segment<T>(kFs);
      return;
    case 0xA9:
      pop_segment<T>(kGs);
      return;
    case 0xA2:
      if constexpr (k486) { // CPUID, on the later 80486s: a DX2's signature
        if (regs[kAx] == 0) {
          regs = {1, 0x6C65746E, 0x49656E69, 0x756E6547, regs[kSp], regs[kBp], regs[kSi], regs[kDi]};
        } else {
          regs[kAx] = 0x435;
          regs[kBx] = regs[kCx] = 0;
          regs[kDx] = 2;
        }
      } else {
        undefined();
      }
      return;
    case 0xA3:
    case 0xAB:
    case 0xB3:
    case 0xBB: {
      decode_modrm();
      const auto bit = static_cast<std::int32_t>(x86_detail::sign_extend(reg<T>(modrm_reg())));
      bit_test<T>((opcode >> 3) & 3, bit, false);
      return;
    }
    case 0xBA: {
      decode_modrm();
      if (modrm_reg() < 4) {
        undefined();
        return;
      }
      const int bit = fetch8();
      bit_test<T>(modrm_reg() & 3, bit, true);
      return;
    }
    case 0xA4:
    case 0xA5:
    case 0xAC:
    case 0xAD: {
      decode_modrm();
      const int count = (opcode & 1) != 0 ? reg<Byte>(1) : fetch8();
      const bool right = (opcode & 8) != 0;
      modify_rm<T>([&](T value) { return shift_double<T>(right, value, reg<T>(modrm_reg()), count); });
      return;
    }
    case 0xAF:
      decode_modrm();
      set_reg<T>(modrm_reg(), multiply_signed<T>(reg<T>(modrm_reg()), read_rm<T>()));
      return;
    case 0xB2:
      load_far_pointer<T>(kSs);
      return;
    case 0xB4:
      load_far_pointer<T>(kFs);
      return;
    case 0xB5:
      load_far_pointer<T>(kGs);
      return;
    case 0xB6:
      decode_modrm();
      set_reg<T>(modrm_reg(), read_rm<Byte>());
      return;
    case 0xB7:
      decode_modrm();
      set_reg<T>(modrm_reg(), static_cast<T>(read_rm<std::uint16_t>()));
      return;
    case 0xBE:
      decode_modrm();
      set_reg<T>(modrm_reg(), static_cast<T>(static_cast<std::int8_t>(read_rm<Byte>())));
      return;
    case 0xBF:
      decode_modrm();
      set_reg<T>(modrm_reg(), static_cast<T>(static_cast<std::int16_t>(read_rm<std::uint16_t>())));
      return;
    case 0xBC:
    case 0xBD: {
      decode_modrm();
      const T value = read_rm<T>();
      status_.zero = value;
      if (value != 0) {
        const auto wide = static_cast<std::uint32_t>(value);
        const int bit = opcode == 0xBC ? std::countr_zero(wide) : 31 - std::countl_zero(wide);
        set_reg<T>(modrm_reg(), static_cast<T>(bit));
        const int from_top = static_cast<int>(sizeof(T) * 8) - 1 - static_cast<int>(bit);
        if (opcode == 0xBC) {
          charge_by_model(0, 0, bit == 0 ? 0 : bit * 3 + 1, bit);
        } else {
          charge_by_model(0, 0, from_top * 3 - 1, from_top * 3);
        }
      } else if (!faulted_) {
        charge_by_model(0, 0, -4, 0);
      }
      return;
    }
    default:
      break;
    }
    if constexpr (k486) {
      if (opcode >= 0xC8 && opcode < 0xD0) { // BSWAP; of a 16-bit register, 0
        const std::uint32_t value = regs[static_cast<std::size_t>(opcode & 7)];
        if constexpr (sizeof(T) == 4) {
          regs[static_cast<std::size_t>(opcode & 7)] =
              (value >> 24) | ((value >> 8) & 0xFF00) | ((value << 8) & 0xFF0000) | (value << 24);
        } else {
          set_reg<T>(opcode & 7, 0);
        }
        return;
      }
      switch (opcode) {
      case 0xB0:
        compare_exchange<Byte>();
        return;
      case 0xB1:
        compare_exchange<T>();
        return;
      case 0xC0:
        exchange_add<Byte>();
        return;
      case 0xC1:
        exchange_add<T>();
        return;
      default:
        break;
      }
    }
    undefined();
  }
}

// BT BTS BTR BTC. A bit number in a register can reach memory a long way from the operand.
template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::bit_test(int operation, std::int32_t bit, bool immediate) {
  constexpr int kBits = x86_detail::kBits<T>;
  if (!rm_is_register() && !immediate) {
    const std::int32_t words = bit >> (sizeof(T) == 4 ? 5 : 4);
    ea_offset_ = (ea_offset_ + static_cast<std::uint32_t>(words) * sizeof(T)) & address_mask();
  }
  const int number = bit & (kBits - 1);
  const T mask = static_cast<T>(T{1} << number);
  // The bit comes out of a rotation to the right, and OF is that rotation's.
  const auto set_flags = [&](T value) {
    status_.carry = (value & mask) != 0 ? 1 : 0;
    const auto rotated = static_cast<std::uint32_t>(std::rotr(value, number));
    status_.overflow = ((rotated >> (kBits - 1)) ^ (rotated >> (kBits - 2))) & 1;
  };
  if (operation == 0) {
    if (locked_) {
      undefined();
      return;
    }
    set_flags(read_rm<T>());
    return;
  }
  modify_rm<T>([&](T value) {
    set_flags(value);
    return static_cast<T>(operation == 1 ? value | mask : operation == 2 ? value & ~mask : value ^ mask);
  });
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::compare_exchange() {
  decode_modrm();
  const T source = reg<T>(modrm_reg());
  const T accumulator = reg<T>(kAx); // AL's number is AX's
  bool equal = false;
  T seen = 0;
  modify_rm<T>([&](T value) {
    seen = value;
    static_cast<void>(subtract<T>(accumulator, value));
    equal = status_.zero == 0;
    return equal ? source : value; // memory is written either way
  });
  if (!equal) {
    set_reg<T>(kAx, seen);
  }
}

template <class Link, X86Model kModel>
template <class T>
void X86Core<Link, kModel>::exchange_add() {
  decode_modrm();
  const T source = reg<T>(modrm_reg());
  T seen = 0;
  if (rm_is_register()) {
    if (locked_) {
      undefined();
      return;
    }
    seen = reg<T>(modrm_rm());
    const T sum = add<T>(seen, source);
    set_reg<T>(modrm_reg(), seen);
    set_reg<T>(modrm_rm(), sum);
    return;
  }
  modify_rm<T>([&](T value) {
    seen = value;
    return add<T>(value, source);
  });
  set_reg<T>(modrm_reg(), seen);
}

} // namespace vitrine::devices
