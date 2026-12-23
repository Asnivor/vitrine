// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Reset, faults, interrupts, protected mode, tasks and the system instructions. Included by x86_core.h.

#pragma once

#include <bit>

namespace vitrine::devices {

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::reset() {
  regs = {};
  if constexpr (k32) {
    // The processor and its stepping: a 386SX, a 386DX (B1 and later), a 486DX2.
    regs[kDx] = kModel == X86Model::k80386Sx ? 0x2308 : k486 ? 0x0435 : 0x0308;
  }
  status_ = {};
  system_flags_ = 0;
  cr0_ = kModel == X86Model::k80386Dx || kModel == X86Model::k80386Sx ? 0 : k486 ? kCr0ExtensionType : 0;
  cr2_ = cr3_ = 0;
  dr_ = {};
  if constexpr (k32) {
    dr_[6] = 0xFFFF0FF0;
    dr_[7] = 0x400;
  }
  tr_ = {};
  cpl_ = 0;
  gdt_ = {0, 0xFFFF, 0, 0};
  idt_ = {0, k186 ? 0xFFFFU : 0x3FFU, 0, 0};
  ldt_ = {0, 0xFFFF, 0, 0x82};
  task_ = {0, 0xFFFF, 0, 0x83};
  segments_ = {};
  segments_[kCs].selector = k186 ? 0xFFFF : 0xF000;
  segments_[kCs].base = k186 ? 0xFFFF0 : k286 ? 0xFF0000 : 0xFFFF0000; // the top of memory, until the first far jump
  eip_ = k186 ? 0x0000 : 0xFFF0;
  update_segments();
  flush_pages();
  code_breakpoints_ = data_breakpoints_ = alignment_checked_ = false;
  halted_ = shut_down_ = false;
  nmi_pending_ = nmi_blocked_ = false;
  inhibit_ = inhibit_all_ = interrupt_taken_ = repeating_ = false;
  faulted_ = false;
  external_ = 0;
  debug_status_ = 0;
  queued_ = 0;
  coprocessor_ready_ = 0;
  posted_ = 0;
  flush_lead_ = 0;
  restart_prefetch(eip_);
}

// ---- faults and interrupts ----

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::restore_registers() {
  const bool was_virtual = virtual_mode();
  regs = saved_regs_;
  status_ = saved_status_;
  system_flags_ = saved_system_flags_;
  if (was_virtual != virtual_mode()) {
    update_segments();
  }
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::deliver_fault() {
  const auto contributes = [](int vector) {
    return vector == kDivideError || (vector >= kInvalidTss && vector <= kProtectionFault);
  };
  int vector = fault_vector_;
  std::uint32_t error = fault_error_;
  repeating_ = false;
  halted_ = false;
  for (;;) {
    restore_registers();
    // The 8086 and 80186 return from a division error to the next instruction, later ones to the division itself.
    eip_ = k186 && vector == kDivideError ? fetch_ip_ : saved_ip_;
    faulted_ = false;
    debug_status_ = 0;
    interrupt(vector, InterruptSource::kException, error);
    if (!faulted_) {
      restart_prefetch(eip_);
      return;
    }
    const int second = fault_vector_;
    if (vector == kDoubleFault) {
      enter_shutdown();
      return;
    }
    const bool double_fault = (contributes(vector) && contributes(second)) ||
                              (vector == kPageFault && (contributes(second) || second == kPageFault)) ||
                              (!protected_mode() && !virtual_mode());
    vector = double_fault ? kDoubleFault : second;
    error = double_fault ? 0 : fault_error_;
  }
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::enter_shutdown() {
  restore_registers();
  eip_ = saved_ip_;
  faulted_ = false;
  halted_ = shut_down_ = true;
  if constexpr (requires { link_.shutdown(); }) {
    link_.shutdown();
  }
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::interrupt(int vector, InterruptSource source, std::uint32_t error) {
  external_ = source == InterruptSource::kSoftware ? 0 : 1;
  if (source != InterruptSource::kSoftware) {
    charge_by_model(45, 23, 36, 26);
  }
  flush_lead_ = 7; // the target's first word is fetched before the pushes
  if (protected_mode() || virtual_mode()) {
    interrupt_protected(vector, source, source == InterruptSource::kException && pushes_error(vector), error);
  } else {
    interrupt_real(vector);
  }
  external_ = 0;
  if (!faulted_) {
    interrupt_taken_ = true;
    jump_to(eip_);
  }
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::interrupt_real(int vector) {
  const auto entry = static_cast<std::uint32_t>(vector) * 4;
  if (!k186 && entry + 3 > idt_.limit) {
    raise(kProtectionFault);
    return;
  }
  // The vector comes first, which shows when the stack is on top of it.
  const auto offset = read_system<std::uint16_t>(idt_.base + entry);
  const auto selector = read_system<std::uint16_t>(idt_.base + entry + 2);
  push<std::uint16_t>(static_cast<std::uint16_t>(flags()));
  push<std::uint16_t>(segments_[kCs].selector);
  push<std::uint16_t>(static_cast<std::uint16_t>(eip_));
  if (faulted_) {
    return;
  }
  system_flags_ &= ~(x86::kTrap | x86::kInterrupt | x86::kAlignment);
  set_real_segment(kCs, selector);
  eip_ = offset;
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::interrupt_protected(int vector, InterruptSource source, bool has_error,
                                                std::uint32_t error) {
  const auto offset = static_cast<std::uint32_t>(vector) * 8;
  const std::uint32_t gate_error = offset + 2;
  if (offset + 7 > idt_.limit) {
    raise(kProtectionFault, gate_error);
    return;
  }
  Descriptor gate;
  gate.low = read_system<std::uint32_t>(idt_.base + offset);
  gate.high = read_system<std::uint32_t>(idt_.base + offset + 4);
  if (faulted_) {
    return;
  }
  const int type = gate.is_segment() ? 0 : gate.type();
  const bool is_task = type == 5;
  if (!is_task && (type & 7) != 6 && (type & 7) != 7) {
    raise(kProtectionFault, gate_error);
    return;
  }
  if (!k32 && (type & 8) != 0) {
    raise(kProtectionFault, gate_error);
    return;
  }
  if (source == InterruptSource::kSoftware && gate.privilege() < cpl_) {
    raise(kProtectionFault, gate_error);
    return;
  }
  if (!gate.present()) {
    raise(kNotPresent, gate_error);
    return;
  }

  const std::uint16_t selector = gate.gate_selector();
  Descriptor target;
  if (is_task) {
    if ((selector & 4) != 0 || !read_descriptor(selector, target)) {
      raise(kInvalidTss, selector & 0xFFFCU);
      return;
    }
    if (target.is_segment() || (target.type() & 7) != 1) {
      raise(kProtectionFault, selector & 0xFFFCU);
      return;
    }
    if (!target.present()) {
      raise(kNotPresent, selector & 0xFFFCU);
      return;
    }
    switch_task(selector, target, Transfer::kCall, true, has_error, error);
    return;
  }

  if ((selector & 0xFFFC) == 0) {
    raise(kProtectionFault);
    return;
  }
  if (!read_descriptor(selector, target)) {
    return;
  }
  const bool from_virtual = virtual_mode();
  if (!target.is_code() || target.privilege() > cpl_ ||
      (from_virtual && (target.conforming() || target.privilege() != 0))) {
    raise(kProtectionFault, selector & 0xFFFCU);
    return;
  }
  if (!target.present()) {
    raise(kNotPresent, selector & 0xFFFCU);
    return;
  }

  const bool wide = gate.gate_is_32bit();
  const bool inward = !target.conforming() && target.privilege() < cpl_;
  // A fault pushes RF set, so that its instruction doesn't meet the same breakpoint again.
  const bool resumes = k32 && source == InterruptSource::kException && vector != kDoubleFault;
  const std::uint32_t old_flags = flags() | (resumes ? x86::kResume : 0U);
  const SegmentState old_stack = segments_[kSs];
  const std::uint8_t old_privilege = cpl_;
  const std::uint32_t old_pointer = regs[kSp];
  if (inward) {
    std::uint16_t stack_selector = 0;
    std::uint32_t stack_offset = 0;
    SegmentState stack;
    read_inner_stack(target.privilege(), stack_selector, stack_offset);
    if (faulted_ || !check_stack_segment(stack_selector, target.privilege(), kInvalidTss, stack)) {
      return;
    }
    system_flags_ &= ~x86::kVirtual86;
    cpl_ = static_cast<std::uint8_t>(target.privilege());
    segments_[kSs] = stack;
    update_segment(kSs);
    regs[kSp] = 0;
    set_stack_pointer(stack_offset);
    if (from_virtual) {
      for (const int segment : {kGs, kFs, kDs, kEs}) {
        push_sized(segments_[static_cast<std::size_t>(segment)].selector, wide);
      }
    }
    push_sized(old_stack.selector, wide);
    push_sized(old_pointer, wide);
  }
  push_sized(old_flags, wide);
  push_sized(segments_[kCs].selector, wide);
  push_sized(eip_, wide);
  if (has_error) {
    push_sized(error, wide);
  }
  const std::uint32_t target_offset = gate.gate_offset();
  if (!faulted_ && target_offset > target.limit()) {
    raise(kProtectionFault);
  }
  if (faulted_) {
    system_flags_ = saved_system_flags_;
    cpl_ = old_privilege;
    segments_[kSs] = old_stack;
    update_segments();
    return;
  }

  if (inward) {
    mark_accessed(segments_[kSs].selector, {0, static_cast<std::uint32_t>(segments_[kSs].access & 0xFE) << 8});
    if (from_virtual) {
      for (const int segment : {kGs, kFs, kDs, kEs}) {
        segments_[static_cast<std::size_t>(segment)] = {.selector = 0, .limit = 0, .usable = false};
      }
    }
  }
  load_code_segment(selector, target, cpl_, target_offset);
  eip_ = fetch_ip_;
  system_flags_ &= ~(x86::kTrap | x86::kNestedTask | x86::kResume | x86::kVirtual86);
  if ((type & 1) == 0) {
    system_flags_ &= ~x86::kInterrupt;
  }
  update_segments();
}

// SS and ESP for a more privileged level, from the task's TSS.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::read_inner_stack(int privilege, std::uint16_t& selector, std::uint32_t& offset) {
  const bool wide = (task_.access & 8) != 0;
  const auto level = static_cast<std::uint32_t>(privilege);
  const std::uint32_t at = wide ? 4 + level * 8 : 2 + level * 4;
  if (at + (wide ? 5U : 3U) > task_.limit) {
    raise(kInvalidTss, task_.selector & 0xFFFCU);
    return;
  }
  if (wide) {
    offset = read_system<std::uint32_t>(task_.base + at);
    selector = read_system<std::uint16_t>(task_.base + at + 4);
  } else {
    offset = read_system<std::uint16_t>(task_.base + at);
    selector = read_system<std::uint16_t>(task_.base + at + 2);
  }
}

// ---- descriptors ----

// Reads a descriptor from the GDT or LDT. A selector past the table's end faults.
template <class Link, X86Model kModel>
bool X86Core<Link, kModel>::read_descriptor(std::uint16_t selector, Descriptor& descriptor, int vector) {
  const bool local = (selector & 4) != 0;
  const TableState& table = local ? ldt_ : gdt_;
  const std::uint32_t offset = selector & 0xFFF8;
  if ((local && (table.selector & 0xFFFC) == 0) || offset + 7 > table.limit) {
    raise(vector, selector & 0xFFFCU);
    return false;
  }
  descriptor.low = read_system<std::uint32_t>(table.base + offset);
  descriptor.high = read_system<std::uint32_t>(table.base + offset + 4);
  return !faulted_;
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::mark_accessed(std::uint16_t selector, const Descriptor& descriptor) {
  if ((descriptor.high & 0x100) != 0 || (selector & 0xFFFC) == 0) {
    return;
  }
  const TableState& table = (selector & 4) != 0 ? ldt_ : gdt_;
  write_system<std::uint8_t>(table.base + (selector & 0xFFF8U) + 5, static_cast<std::uint8_t>(descriptor.access() | 1));
}

template <class Link, X86Model kModel>
typename X86Core<Link, kModel>::SegmentState X86Core<Link, kModel>::make_segment(std::uint16_t selector,
                                                                                 const Descriptor& descriptor) const {
  SegmentState state;
  state.selector = selector;
  state.base = descriptor.base();
  state.limit = descriptor.limit();
  state.access = static_cast<std::uint8_t>(descriptor.access() | 1);
  state.big = descriptor.big();
  return state;
}

// MOV and POP to a segment register, and LDS and its kin.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::load_segment(int index, std::uint16_t selector) {
  if (faulted_) {
    return;
  }
  if (!protected_mode()) {
    set_real_segment(index, selector);
    return;
  }
  charge_by_model(0, 15, 16, 6);
  if (index == kSs) {
    SegmentState stack;
    if ((selector & 0xFFFC) == 0) {
      raise(kProtectionFault);
      return;
    }
    if (check_stack_segment(selector, cpl_, kProtectionFault, stack)) {
      set_segment(kSs, stack);
    }
    return;
  }
  if ((selector & 0xFFFC) == 0) {
    set_segment(index, {.selector = selector, .limit = 0, .usable = false});
    return;
  }
  Descriptor descriptor;
  if (!read_descriptor(selector, descriptor)) {
    return;
  }
  const bool readable = descriptor.is_segment() && (!descriptor.is_code() || descriptor.read_or_write());
  const bool checked = !descriptor.is_code() || !descriptor.conforming();
  if (!readable || (checked && descriptor.privilege() < std::max<int>(cpl_, selector & 3))) {
    raise(kProtectionFault, selector & 0xFFFCU);
    return;
  }
  if (!descriptor.present()) {
    raise(kNotPresent, selector & 0xFFFCU);
    return;
  }
  mark_accessed(selector, descriptor);
  if (!faulted_) {
    set_segment(index, make_segment(selector, descriptor));
  }
}

// Whether a selector can be the stack at a privilege level. The descriptor is marked as accessed.
template <class Link, X86Model kModel>
bool X86Core<Link, kModel>::check_stack_segment(std::uint16_t selector, int privilege, int vector,
                                                SegmentState& state) {
  const std::uint32_t error = selector & 0xFFFCU;
  if (error == 0) {
    raise(vector, 0);
    return false;
  }
  Descriptor descriptor;
  if (!read_descriptor(selector, descriptor, vector)) {
    return false;
  }
  if ((selector & 3) != privilege || !descriptor.is_segment() || descriptor.is_code() || !descriptor.read_or_write() ||
      descriptor.privilege() != privilege) {
    raise(vector, error);
    return false;
  }
  if (!descriptor.present()) {
    raise(kStackFault, error);
    return false;
  }
  mark_accessed(selector, descriptor);
  state = make_segment(selector, descriptor);
  return !faulted_;
}

// The checks are done. CPL becomes `privilege`.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::load_code_segment(std::uint16_t selector, const Descriptor& descriptor, int privilege,
                                              std::uint32_t offset) {
  if (offset > descriptor.limit()) {
    raise(kProtectionFault);
  }
  mark_accessed(selector, descriptor);
  if (faulted_) {
    return;
  }
  cpl_ = static_cast<std::uint8_t>(privilege);
  set_segment(kCs, make_segment(static_cast<std::uint16_t>((selector & 0xFFFC) | privilege), descriptor));
  jump_to(offset);
}

// ---- far jumps, calls and returns ----

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::far_transfer(Transfer kind, std::uint16_t selector, std::uint32_t offset, bool wide) {
  const bool call = kind == Transfer::kCall;
  if (!protected_mode()) {
    if (!k186 && offset > (virtual_mode() ? 0xFFFFU : segments_[kCs].limit)) {
      raise(kProtectionFault);
      return;
    }
    if (call) {
      push_sized(segments_[kCs].selector, wide);
      push_sized(next_ip(), wide);
    }
    if (!faulted_) {
      set_real_segment(kCs, selector);
      jump_to(offset);
    }
    return;
  }

  charge_by_model(0, 13, call ? 14 : 10, 14);
  const std::uint32_t error = selector & 0xFFFCU;
  if (error == 0) {
    raise(kProtectionFault);
    return;
  }
  Descriptor descriptor;
  if (!read_descriptor(selector, descriptor)) {
    return;
  }
  if (descriptor.is_code()) {
    const bool allowed = descriptor.conforming() ? descriptor.privilege() <= cpl_
                                                 : (selector & 3) <= cpl_ && descriptor.privilege() == cpl_;
    if (!allowed) {
      raise(kProtectionFault, error);
      return;
    }
    if (!descriptor.present()) {
      raise(kNotPresent, error);
      return;
    }
    if (offset > descriptor.limit()) {
      raise(kProtectionFault);
      return;
    }
    if (call) {
      push_sized(segments_[kCs].selector, wide);
      push_sized(next_ip(), wide);
    }
    load_code_segment(selector, descriptor, cpl_, offset);
    return;
  }
  const int type = descriptor.type();
  const bool gate = type == 4 || (k32 && type == 12);
  const bool tss = type == 1 || (k32 && type == 9);
  if (descriptor.is_segment() || !(gate || tss || type == 5) ||
      descriptor.privilege() < std::max<int>(cpl_, selector & 3) || (tss && (selector & 4) != 0)) {
    raise(kProtectionFault, error);
    return;
  }
  if (!descriptor.present()) {
    raise(kNotPresent, error);
    return;
  }
  if (gate) {
    call_gate(kind, descriptor);
    return;
  }
  std::uint16_t task = selector;
  if (type == 5) {
    task = descriptor.gate_selector();
    if ((task & 4) != 0 || !read_descriptor(task, descriptor) || descriptor.is_segment() ||
        (descriptor.type() & 7) != 1) {
      raise(kProtectionFault, task & 0xFFFCU);
      return;
    }
    if (!descriptor.present()) {
      raise(kNotPresent, task & 0xFFFCU);
      return;
    }
  }
  eip_ = next_ip();
  switch_task(task, descriptor, kind, false);
}

// The gate's own size decides the size of what it pushes.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::call_gate(Transfer kind, const Descriptor& gate) {
  const bool call = kind == Transfer::kCall;
  const bool wide = gate.gate_is_32bit();
  const std::uint16_t selector = gate.gate_selector();
  const std::uint32_t error = selector & 0xFFFCU;
  if (error == 0) {
    raise(kProtectionFault);
    return;
  }
  Descriptor target;
  if (!read_descriptor(selector, target)) {
    return;
  }
  const bool inward = call && !target.conforming() && target.privilege() < cpl_;
  if (!target.is_code() || target.privilege() > cpl_ || (!call && !target.conforming() && target.privilege() != cpl_)) {
    raise(kProtectionFault, error);
    return;
  }
  if (!target.present()) {
    raise(kNotPresent, error);
    return;
  }
  const std::uint32_t offset = gate.gate_offset();
  if (offset > target.limit()) {
    raise(kProtectionFault);
    return;
  }
  if (!inward) {
    if (call) {
      push_sized(segments_[kCs].selector, wide);
      push_sized(next_ip(), wide);
    }
    load_code_segment(selector, target, cpl_, offset);
    return;
  }

  // To a more privileged level: a new stack, with the parameters copied to it.
  std::uint16_t stack_selector = 0;
  std::uint32_t stack_offset = 0;
  SegmentState stack;
  read_inner_stack(target.privilege(), stack_selector, stack_offset);
  if (faulted_ || !check_stack_segment(stack_selector, target.privilege(), kInvalidTss, stack)) {
    return;
  }
  const int parameters = static_cast<int>(gate.high & 31);
  std::array<std::uint32_t, 32> values{};
  for (int i = 0; i < parameters; ++i) {
    values[static_cast<std::size_t>(i)] = wide ? stack_word<std::uint32_t>(i) : stack_word<std::uint16_t>(i);
  }
  if (faulted_) {
    return;
  }
  const SegmentState old_stack = segments_[kSs];
  const std::uint8_t old_privilege = cpl_;
  const std::uint32_t old_pointer = regs[kSp];
  cpl_ = static_cast<std::uint8_t>(target.privilege());
  set_segment(kSs, stack);
  regs[kSp] = 0;
  set_stack_pointer(stack_offset);
  push_sized(old_stack.selector, wide);
  push_sized(old_pointer, wide);
  for (int i = parameters - 1; i >= 0; --i) {
    push_sized(values[static_cast<std::size_t>(i)], wide);
  }
  push_sized(segments_[kCs].selector, wide);
  push_sized(next_ip(), wide);
  if (faulted_) {
    cpl_ = old_privilege;
    set_segment(kSs, old_stack);
    return;
  }
  charge_by_model(0, 82 - 41 + parameters * 4, 86 - 52 + parameters * 4, 69 - 35 + parameters * 4);
  load_code_segment(selector, target, cpl_, offset);
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::far_return(bool wide, std::uint32_t release) {
  if (!protected_mode()) {
    const std::uint32_t offset = pop_sized(wide);
    const auto selector = static_cast<std::uint16_t>(pop_sized(wide));
    set_stack_pointer(regs[kSp] + release);
    if (!k186 && !faulted_ && offset > (virtual_mode() ? 0xFFFFU : segments_[kCs].limit)) {
      raise(kProtectionFault);
    }
    if (!faulted_) {
      set_real_segment(kCs, selector);
      jump_to(offset);
    }
    return;
  }

  charge_by_model(0, 10, 11, 5);
  const std::uint32_t size = wide ? 4 : 2;
  const std::uint32_t offset = wide ? stack_word<std::uint32_t>(0) : stack_word<std::uint16_t>(0);
  const auto selector = static_cast<std::uint16_t>(wide ? stack_word<std::uint32_t>(1) : stack_word<std::uint16_t>(1));
  Descriptor code;
  if (faulted_ || !check_return(selector, code)) {
    return;
  }
  if ((selector & 3) != cpl_) {
    return_outward(selector, code, offset, wide, size * 2 + release);
    if (!faulted_) {
      set_stack_pointer(regs[kSp] + release);
    }
    return;
  }
  load_code_segment(selector, code, cpl_, offset);
  if (!faulted_) {
    set_stack_pointer(regs[kSp] + size * 2 + release);
  }
}

// A code segment that a far return or IRET finds on the stack.
template <class Link, X86Model kModel>
bool X86Core<Link, kModel>::check_return(std::uint16_t selector, Descriptor& code) {
  const std::uint32_t error = selector & 0xFFFCU;
  const int privilege = selector & 3;
  if (error == 0) {
    raise(kProtectionFault);
    return false;
  }
  if (!read_descriptor(selector, code)) {
    return false;
  }
  if (privilege < cpl_ || !code.is_code() ||
      (code.conforming() ? code.privilege() > privilege : code.privilege() != privilege)) {
    raise(kProtectionFault, error);
    return false;
  }
  if (!code.present()) {
    raise(kNotPresent, error);
    return false;
  }
  return true;
}

// To a less privileged level, whose stack pointer is `stack_offset` into this one's stack.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::return_outward(std::uint16_t selector, const Descriptor& code, std::uint32_t offset,
                                           bool wide, std::uint32_t stack_offset) {
  const std::uint32_t at = regs[kSp] + stack_offset;
  const std::uint32_t pointer =
      wide ? read<std::uint32_t>(kSs, at & stack_mask()) : read<std::uint16_t>(kSs, at & stack_mask());
  const auto stack_selector = read<std::uint16_t>(kSs, (at + (wide ? 4 : 2)) & stack_mask());
  const int privilege = selector & 3;
  SegmentState stack;
  if (faulted_ || !check_stack_segment(stack_selector, privilege, kProtectionFault, stack)) {
    return;
  }
  load_code_segment(selector, code, privilege, offset);
  if (faulted_) {
    return;
  }
  set_segment(kSs, stack);
  set_stack_pointer(pointer);
  if (wide && !stack.big) {
    regs[kSp] = pointer;
  }
  drop_privileged_segments();
}

// Data segments that the new, lower privilege may not use become null.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::drop_privileged_segments() {
  for (const int index : {kEs, kDs, kFs, kGs}) {
    const SegmentState& segment = segments_[static_cast<std::size_t>(index)];
    const bool conforming_code = (segment.access & 0x0C) == 0x0C;
    if (segment.usable && !conforming_code && ((segment.access >> 5) & 3) < cpl_) {
      set_segment(index, {.selector = 0, .limit = 0, .usable = false});
    }
  }
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::interrupt_return(bool wide) {
  nmi_blocked_ = false;
  if (!protected_mode()) {
    if (virtual_mode() && io_privilege() < 3) {
      raise(kProtectionFault);
      return;
    }
    const std::uint32_t offset = pop_sized(wide);
    const auto selector = static_cast<std::uint16_t>(pop_sized(wide));
    const std::uint32_t value = pop_sized(wide);
    if (!k186 && !faulted_ && offset > (virtual_mode() ? 0xFFFFU : segments_[kCs].limit)) {
      raise(kProtectionFault);
    }
    if (faulted_) {
      return;
    }
    charge_by_model(0, 0, wide ? -3 : 0, 0);
    set_real_segment(kCs, selector);
    jump_to(offset);
    std::uint32_t mask = wide ? 0xFFFFFFFF & ~x86::kVirtual86 : 0xFFFF;
    if (virtual_mode() || k286) {
      mask &= ~x86::kIoPrivilege;
    }
    if constexpr (k286) {
      mask &= ~x86::kNestedTask;
    }
    write_flags(value, mask);
    return;
  }

  charge_by_model(0, 14, 11, 0);
  if ((system_flags_ & x86::kNestedTask) != 0) {
    const auto back = read_system<std::uint16_t>(task_.base);
    Descriptor descriptor;
    if (faulted_) {
      return;
    }
    if ((back & 4) != 0 || !read_descriptor(back, descriptor, kInvalidTss) || descriptor.is_segment() ||
        (descriptor.type() & 7) != 3) {
      raise(kInvalidTss, back & 0xFFFCU);
      return;
    }
    if (!descriptor.present()) {
      raise(kNotPresent, back & 0xFFFCU);
      return;
    }
    eip_ = next_ip();
    switch_task(back, descriptor, Transfer::kReturn, false);
    return;
  }

  const std::uint32_t size = wide ? 4 : 2;
  const std::uint32_t offset = wide ? stack_word<std::uint32_t>(0) : stack_word<std::uint16_t>(0);
  const auto selector = static_cast<std::uint16_t>(wide ? stack_word<std::uint32_t>(1) : stack_word<std::uint16_t>(1));
  const std::uint32_t value = wide ? stack_word<std::uint32_t>(2) : stack_word<std::uint16_t>(2);
  if (faulted_) {
    return;
  }
  if (k32 && wide && (value & x86::kVirtual86) != 0 && cpl_ == 0) {
    return_to_virtual_mode(offset, selector, value);
    return;
  }
  Descriptor code;
  if (!check_return(selector, code)) {
    return;
  }
  std::uint32_t mask = wide ? 0xFFFFFFFF & ~x86::kVirtual86 : 0xFFFF;
  if (cpl_ != 0) {
    mask &= ~x86::kIoPrivilege;
  }
  if (cpl_ > io_privilege()) {
    mask &= ~x86::kInterrupt;
  }
  if ((selector & 3) != cpl_) {
    return_outward(selector, code, offset, wide, size * 3);
  } else {
    load_code_segment(selector, code, cpl_, offset);
    if (!faulted_) {
      set_stack_pointer(regs[kSp] + size * 3);
    }
  }
  if (!faulted_) {
    write_flags(value, mask);
  }
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::return_to_virtual_mode(std::uint32_t offset, std::uint16_t selector, std::uint32_t value) {
  std::array<std::uint32_t, 6> values{}; // ESP SS ES DS FS GS
  for (int i = 0; i < 6; ++i) {
    values[static_cast<std::size_t>(i)] = stack_word<std::uint32_t>(3 + i);
  }
  if (!faulted_ && offset > 0xFFFF) {
    raise(kProtectionFault);
  }
  if (faulted_) {
    return;
  }
  write_flags(value, 0xFFFFFFFF);
  cpl_ = 3;
  set_real_segment(kCs, selector);
  set_real_segment(kSs, static_cast<std::uint16_t>(values[1]));
  set_real_segment(kEs, static_cast<std::uint16_t>(values[2]));
  set_real_segment(kDs, static_cast<std::uint16_t>(values[3]));
  set_real_segment(kFs, static_cast<std::uint16_t>(values[4]));
  set_real_segment(kGs, static_cast<std::uint16_t>(values[5]));
  regs[kSp] = values[0];
  jump_to(offset);
}

// ---- tasks ----

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::switch_task(std::uint16_t selector, const Descriptor& descriptor, Transfer kind,
                                        bool from_interrupt, bool has_error, std::uint32_t error) {
  const std::uint32_t tss_error = selector & 0xFFFCU;
  const bool wide = (descriptor.type() & 8) != 0;
  const std::uint32_t base = descriptor.base();
  if (descriptor.limit() < (wide ? 0x67U : 0x2BU)) {
    raise(kInvalidTss, tss_error);
    return;
  }
  charge_by_model(0, 170, 300, 199);

  // The new state is read first, so that a missing page faults in the old task.
  const auto field = [&](std::uint32_t at) {
    return wide ? read_system<std::uint32_t>(base + at) : read_system<std::uint16_t>(base + at);
  };
  const std::uint32_t new_cr3 = wide ? field(0x1C) : 0;
  const std::uint32_t new_ip = field(wide ? 0x20 : 0x0E);
  std::uint32_t new_flags = field(wide ? 0x24 : 0x10);
  std::array<std::uint32_t, 8> new_regs{};
  for (std::uint32_t i = 0; i < 8; ++i) {
    new_regs[i] = field(wide ? 0x28 + i * 4 : 0x12 + i * 2);
    if (k32 && !wide) {
      new_regs[i] |= 0xFFFF0000; // what the 80386 puts there
    }
  }
  std::array<std::uint16_t, 6> new_segments{};
  for (std::uint32_t i = 0; i < (wide ? 6U : 4U); ++i) {
    new_segments[i] = static_cast<std::uint16_t>(field(wide ? 0x48 + i * 4 : 0x22 + i * 2));
  }
  const auto new_ldt = static_cast<std::uint16_t>(field(wide ? 0x60 : 0x2A));
  const bool trap = wide && (read_system<std::uint16_t>(base + 0x64) & 1) != 0;

  // The old state.
  const bool old_wide = (task_.access & 8) != 0;
  const auto save = [&](std::uint32_t at, std::uint32_t value) {
    if (old_wide) {
      write_system<std::uint32_t>(task_.base + at, value);
    } else {
      write_system<std::uint16_t>(task_.base + at, static_cast<std::uint16_t>(value));
    }
  };
  std::uint32_t old_flags = flags();
  if (kind == Transfer::kReturn) {
    old_flags &= ~x86::kNestedTask;
  }
  save(old_wide ? 0x20 : 0x0E, eip_);
  save(old_wide ? 0x24 : 0x10, old_flags);
  for (std::uint32_t i = 0; i < 8; ++i) {
    save(old_wide ? 0x28 + i * 4 : 0x12 + i * 2, regs[i]);
  }
  for (std::uint32_t i = 0; i < (old_wide ? 6U : 4U); ++i) {
    const std::uint32_t at = old_wide ? 0x48 + i * 4 : 0x22 + i * 2;
    write_system<std::uint16_t>(task_.base + at, segments_[i].selector);
  }
  if (faulted_) {
    return;
  }

  // The busy bits, the way back and TR.
  const auto set_busy = [&](std::uint16_t which, bool busy) {
    const std::uint32_t at = gdt_.base + (which & 0xFFF8U) + 5;
    const auto access = read_system<std::uint8_t>(at);
    write_system<std::uint8_t>(at, static_cast<std::uint8_t>(busy ? access | 2 : access & ~2));
  };
  if (kind != Transfer::kCall) {
    set_busy(task_.selector, false);
  } else {
    write_system<std::uint16_t>(base, task_.selector);
    new_flags |= x86::kNestedTask;
  }
  if (kind != Transfer::kReturn) {
    set_busy(selector, true);
  }
  if (faulted_) {
    return;
  }
  task_ = {base, descriptor.limit(), selector, static_cast<std::uint8_t>(descriptor.access() | 2)};
  cr0_ |= kCr0TaskSwitched;
  if (k32 && wide && (cr0_ & kCr0Paging) != 0) {
    set_cr3(new_cr3);
  }

  // From here on a fault belongs to the new task.
  regs = new_regs;
  set_flags(new_flags);
  eip_ = new_ip;
  jump_to(new_ip);
  saved_ip_ = eip_;
  saved_regs_ = regs;
  saved_status_ = status_;
  saved_system_flags_ = system_flags_;
  dr_[7] &= ~0x155U; // the local breakpoints
  set_debug_register(7, dr_[7]);
  for (std::size_t i = 0; i < kSegments; ++i) {
    segments_[i] = {.selector = new_segments[i], .limit = 0, .usable = false};
  }
  ldt_ = {0, 0, new_ldt, 0};
  if ((new_ldt & 0xFFFC) != 0) {
    Descriptor table;
    if ((new_ldt & 4) != 0 || !read_descriptor(new_ldt, table, kInvalidTss) || table.is_segment() ||
        table.type() != 2 || !table.present()) {
      raise(kInvalidTss, new_ldt & 0xFFFCU);
      return;
    }
    ldt_ = {table.base(), table.limit(), new_ldt, table.access()};
  }
  if (virtual_mode()) {
    cpl_ = 3;
    for (int i = 0; i < kSegments; ++i) {
      set_real_segment(i, new_segments[static_cast<std::size_t>(i)]);
    }
  } else {
    const std::uint16_t cs = new_segments[kCs];
    const int privilege = cs & 3;
    cpl_ = static_cast<std::uint8_t>(privilege);
    SegmentState stack;
    if (!check_stack_segment(new_segments[kSs], privilege, kInvalidTss, stack)) {
      return;
    }
    set_segment(kSs, stack);
    for (const int index : {kEs, kDs, kFs, kGs}) {
      load_segment(index, new_segments[static_cast<std::size_t>(index)]);
      if (faulted_) {
        if (fault_vector_ == kProtectionFault) {
          fault_vector_ = kInvalidTss;
        }
        return;
      }
    }
    Descriptor code;
    if ((cs & 0xFFFC) == 0 || !read_descriptor(cs, code, kInvalidTss) || !code.is_code() ||
        (code.conforming() ? code.privilege() > privilege : code.privilege() != privilege)) {
      raise(kInvalidTss, cs & 0xFFFCU);
      return;
    }
    if (!code.present()) {
      raise(kNotPresent, cs & 0xFFFCU);
      return;
    }
    load_code_segment(cs, code, privilege, new_ip);
  }
  if (from_interrupt && has_error) {
    push_sized(error, wide);
  }
  if (trap) {
    debug_status_ |= 0x8000;
  }
}

// ---- ports ----

template <class Link, X86Model kModel>
bool X86Core<Link, kModel>::port_allowed(std::uint16_t port, int bytes) {
  if constexpr (!kProtected) {
    return true;
  } else {
    if ((cr0_ & kCr0Protection) == 0 || (cpl_ <= io_privilege() && !virtual_mode())) {
      return true;
    }
    if constexpr (k32) { // the task state segment's map can allow a port
      if ((task_.access & 8) != 0 && task_.limit >= 0x67) {
        const std::uint32_t map = read_system<std::uint16_t>(task_.base + 0x66);
        const std::uint32_t at = map + port / 8;
        if (at + 1 <= task_.limit) {
          const std::uint32_t bits = read_system<std::uint16_t>(task_.base + at) >> (port & 7);
          if (faulted_ || (bits & ((1U << bytes) - 1)) == 0) {
            return !faulted_;
          }
        }
      }
    }
    raise(kProtectionFault);
    return false;
  }
}

// ---- the control registers ----

template <class Link, X86Model kModel>
bool X86Core<Link, kModel>::privileged() {
  if (cpl_ != 0) {
    raise(kProtectionFault);
    return false;
  }
  return true;
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::set_cr0(std::uint32_t value) {
  const std::uint32_t changed = cr0_ ^ value;
  cr0_ = value;
  alignment_checked_ = k486 && (cr0_ & kCr0AlignmentMask) != 0;
  if ((changed & (kCr0Paging | kCr0WriteProtect | kCr0Protection)) != 0) {
    flush_pages();
    update_segments();
  }
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::set_cr3(std::uint32_t value) {
  cr3_ = value;
  flush_pages();
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::set_control(std::uint32_t cr0, std::uint32_t cr3) {
  set_cr3(cr3);
  set_cr0(cr0);
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::set_debug_register(int index, std::uint32_t value) {
  dr_[static_cast<std::size_t>(index)] = value;
  if (index == 7) {
    code_breakpoints_ = data_breakpoints_ = false;
    for (int i = 0; i < 4; ++i) {
      if ((value >> (i * 2) & 3) != 0) {
        const bool code = (value >> (16 + i * 4) & 3) == 0;
        code_breakpoints_ = code_breakpoints_ || code;
        data_breakpoints_ = data_breakpoints_ || !code;
      }
    }
  }
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::execute_move_control() {
  const auto opcode = static_cast<std::uint8_t>(ea_offset_);
  modrm_ = static_cast<std::uint8_t>(fetch8() | 0xC0); // memory forms are registers all the same
  const int index = modrm_reg();
  std::uint32_t& target = regs[static_cast<std::size_t>(modrm_rm())];
  if (faulted_) {
    return;
  }
  const bool moves_control = opcode < 0x24 && (index == 0 || index == 2 || index == 3);
  const bool moves_test = opcode >= 0x24 && index >= (k486 ? 3 : 6);
  const bool known = (opcode & 1) != 0 || moves_control || moves_test;
  if (!known) {
    undefined();
    return;
  }
  if (!privileged()) {
    return;
  }
  switch (opcode) {
  case 0x20:
    target = index == 0 ? cr0_ | kCr0ReadAsOnes : index == 2 ? cr2_ : cr3_;
    return;
  case 0x22:
    if (index == 0) {
      if ((target & (kCr0Paging | kCr0Protection)) == kCr0Paging) {
        raise(kProtectionFault);
        return;
      }
      constexpr std::uint32_t kKept = k486 ? 0xE005003F : 0x8000001F;
      set_cr0((target & kKept) | (k486 ? kCr0ExtensionType : 0));
    } else if (index == 2) {
      cr2_ = target;
    } else {
      set_cr3(target);
    }
    return;
  case 0x21:
  case 0x23: {
    if ((dr_[7] & 0x2000) != 0) { // GD: the registers are guarded
      dr_[6] |= 0x2000;
      dr_[7] &= ~0x2000U;
      raise(kDebug);
      return;
    }
    const int number = index == 4 || index == 5 ? index + 2 : index;
    if (opcode == 0x21) {
      target = dr_[static_cast<std::size_t>(number)];
    } else if (number == 6) {
      dr_[6] = (target & 0xE00F) | 0xFFFF0FF0;
    } else {
      set_debug_register(number, number == 7 ? (target & 0xFFFF2FFF) | 0x400 : target);
    }
    return;
  }
  case 0x24:
    target = tr_[static_cast<std::size_t>(index)];
    return;
  default:
    tr_[static_cast<std::size_t>(index)] = target;
    return;
  }
}

// ---- 0F 00 and 0F 01 ----

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::execute_table_group() {
  if (!protected_mode()) {
    undefined();
    return;
  }
  decode_modrm();
  switch (modrm_reg()) {
  case 0:   // SLDT
  case 1: { // STR
    const std::uint16_t selector = modrm_reg() == 0 ? ldt_.selector : task_.selector;
    if (rm_is_register() && operand32_) {
      regs[static_cast<std::size_t>(modrm_rm())] = selector;
    } else {
      write_rm<std::uint16_t>(selector);
    }
    return;
  }
  case 2:   // LLDT
  case 3: { // LTR
    const bool task = modrm_reg() == 3;
    const auto selector = read_rm<std::uint16_t>();
    const std::uint32_t error = selector & 0xFFFCU;
    if (faulted_ || !privileged()) {
      return;
    }
    if (error == 0) {
      if (task) {
        raise(kProtectionFault);
      } else {
        ldt_ = {0, 0, selector, 0};
      }
      return;
    }
    Descriptor descriptor;
    if ((selector & 4) != 0) {
      raise(kProtectionFault, error);
      return;
    }
    if (!read_descriptor(selector, descriptor)) {
      return;
    }
    if (descriptor.is_segment() || (task ? (descriptor.type() & 7) != 1 : descriptor.type() != 2)) {
      raise(kProtectionFault, error);
      return;
    }
    if (!descriptor.present()) {
      raise(kNotPresent, error);
      return;
    }
    TableState state{descriptor.base(), descriptor.limit(), selector, descriptor.access()};
    if (task) {
      state.access |= 2;
      write_system<std::uint8_t>(gdt_.base + (selector & 0xFFF8U) + 5, state.access);
      task_ = state;
    } else {
      ldt_ = state;
    }
    return;
  }
  case 4:
    execute_verify(false);
    return;
  case 5:
    execute_verify(true);
    return;
  default:
    undefined();
    return;
  }
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::execute_system_group() {
  decode_modrm();
  const int operation = modrm_reg();
  switch (operation) {
  case 0:   // SGDT
  case 1: { // SIDT
    if (rm_is_register()) {
      undefined();
      return;
    }
    const TableState& table = operation == 0 ? gdt_ : idt_;
    write<std::uint16_t>(ea_segment_, ea_offset_, static_cast<std::uint16_t>(table.limit));
    write<std::uint32_t>(ea_segment_, (ea_offset_ + 2) & address_mask(), table.base | (k286 ? 0xFF000000 : 0U));
    return;
  }
  case 2:   // LGDT
  case 3: { // LIDT
    if (rm_is_register()) {
      undefined();
      return;
    }
    if (!privileged()) {
      return;
    }
    const auto limit = read<std::uint16_t>(ea_segment_, ea_offset_);
    const auto base = read<std::uint32_t>(ea_segment_, (ea_offset_ + 2) & address_mask());
    if (!faulted_) {
      TableState& table = operation == 2 ? gdt_ : idt_;
      table.limit = limit;
      table.base = operand32_ ? base : base & 0xFFFFFF;
    }
    return;
  }
  case 4: // SMSW
    if (rm_is_register() && operand32_) {
      regs[static_cast<std::size_t>(modrm_rm())] = cr0_ | kCr0ReadAsOnes;
    } else {
      write_rm<std::uint16_t>(static_cast<std::uint16_t>(cr0_ | kCr0ReadAsOnes));
    }
    return;
  case 6: { // LMSW: protected mode can be entered, but not left
    const auto value = read_rm<std::uint16_t>();
    if (!faulted_ && privileged()) {
      set_cr0((cr0_ & 0xFFFFFFF1) | (value & 0xFU));
    }
    return;
  }
  case 7: // INVLPG
    if (k486 && !rm_is_register()) {
      if (privileged()) {
        const std::uint32_t linear = segments_[ea_segment_].base + ea_offset_;
        for (auto& table : tlb_) {
          Tlb& entry = table[(linear >> 12) % kTlbEntries];
          entry.read_tag = entry.write_tag = kNoPage;
        }
      }
      return;
    }
    undefined();
    return;
  default:
    undefined();
    return;
  }
}

// ---- LAR, LSL, VERR, VERW and ARPL ----

// Whether the segment can be seen from this privilege. ZF says so, and there is no fault for a bad selector.
template <class Link, X86Model kModel>
bool X86Core<Link, kModel>::find_visible(std::uint16_t selector, Descriptor& descriptor) {
  const TableState& table = (selector & 4) != 0 ? ldt_ : gdt_;
  if ((selector & 0xFFFC) == 0 || ((selector & 4) != 0 && (ldt_.selector & 0xFFFC) == 0) ||
      (selector & 0xFFF8U) + 7 > table.limit || !read_descriptor(selector, descriptor)) {
    return false;
  }
  return (descriptor.is_code() && descriptor.conforming()) ||
         descriptor.privilege() >= std::max<int>(cpl_, selector & 3);
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::execute_load_rights() {
  if (!protected_mode()) {
    undefined();
    return;
  }
  decode_modrm();
  const auto selector = read_rm<std::uint16_t>();
  if (faulted_) {
    return;
  }
  Descriptor descriptor;
  constexpr std::uint32_t kSystemTypes = k32 ? 0x1A3E : 0x003E; // TSSs, LDTs, call and task gates
  bool visible = find_visible(selector, descriptor);
  visible = visible && (descriptor.is_segment() || (kSystemTypes >> descriptor.type() & 1) != 0);
  status_.zero = visible ? 0 : 1;
  if (visible && !faulted_) {
    if (operand32_) {
      regs[static_cast<std::size_t>(modrm_reg())] = descriptor.high & 0x00FFFF00;
    } else {
      set_reg<std::uint16_t>(modrm_reg(), static_cast<std::uint16_t>(descriptor.high & 0xFF00));
    }
  }
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::execute_load_limit() {
  if (!protected_mode()) {
    undefined();
    return;
  }
  decode_modrm();
  const auto selector = read_rm<std::uint16_t>();
  if (faulted_) {
    return;
  }
  Descriptor descriptor;
  constexpr std::uint32_t kSystemTypes = k32 ? 0x0A0E : 0x000E; // TSSs and LDTs
  bool visible = find_visible(selector, descriptor);
  visible = visible && (descriptor.is_segment() || (kSystemTypes >> descriptor.type() & 1) != 0);
  status_.zero = visible ? 0 : 1;
  if (visible && !faulted_) {
    if (operand32_) {
      regs[static_cast<std::size_t>(modrm_reg())] = descriptor.limit();
    } else {
      set_reg<std::uint16_t>(modrm_reg(), static_cast<std::uint16_t>(descriptor.limit()));
    }
  }
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::execute_verify(bool write) {
  const auto selector = read_rm<std::uint16_t>();
  if (faulted_) {
    return;
  }
  Descriptor descriptor;
  bool usable = find_visible(selector, descriptor) && descriptor.is_segment();
  if (write) {
    usable = usable && !descriptor.is_code() && descriptor.read_or_write();
  } else {
    usable = usable && (!descriptor.is_code() || descriptor.read_or_write());
  }
  status_.zero = usable ? 0 : 1;
}

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::execute_adjust_rpl() {
  if (!protected_mode()) {
    undefined();
    return;
  }
  decode_modrm();
  const auto source = reg<std::uint16_t>(modrm_reg());
  const auto selector = read_rm<std::uint16_t>(); // only an ARPL that changes it needs a writable operand
  const bool lower = (selector & 3) < (source & 3);
  status_.zero = lower ? 0 : 1;
  if (lower) {
    write_rm<std::uint16_t>(static_cast<std::uint16_t>((selector & 0xFFFC) | (source & 3)));
  }
}

// ---- LOADALL ----

// The 80286's, from its table at 800h: HIMEM and OS/2 used it to reach extended memory from real mode.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::execute_loadall286() {
  if (!privileged()) {
    return;
  }
  const auto at = [this](std::uint32_t address) { return read_physical<std::uint16_t>(address); };
  const auto msw = at(0x806);
  constexpr std::array<int, 8> kOrder = {kDi, kSi, kBp, kSp, kBx, kDx, kCx, kAx};
  for (std::size_t i = 0; i < kOrder.size(); ++i) {
    regs[static_cast<std::size_t>(kOrder[i])] = at(0x826 + static_cast<std::uint32_t>(i) * 2);
  }
  set_flags(at(0x818));
  const auto table = [&](std::uint32_t address, std::uint16_t selector) {
    const std::uint16_t high = at(address + 2);
    return TableState{at(address) | (static_cast<std::uint32_t>(high & 0xFF) << 16), at(address + 4), selector,
                      static_cast<std::uint8_t>(high >> 8)};
  };
  const auto segment = [&](std::uint32_t address, std::uint16_t selector) {
    const TableState state = table(address, selector);
    return SegmentState{.selector = selector,
                        .base = state.base,
                        .limit = state.limit,
                        .access = state.access,
                        .usable = (state.access & 0x80) != 0};
  };
  set_cr0((cr0_ & 1) | (msw & 0xFU));
  segments_[kEs] = segment(0x836, at(0x824));
  segments_[kCs] = segment(0x83C, at(0x822));
  segments_[kSs] = segment(0x842, at(0x820));
  segments_[kDs] = segment(0x848, at(0x81E));
  gdt_ = table(0x84E, 0);
  ldt_ = table(0x854, at(0x81C));
  idt_ = table(0x85A, 0);
  task_ = table(0x860, at(0x816));
  cpl_ = static_cast<std::uint8_t>((cr0_ & 1) != 0 ? (segments_[kSs].access >> 5) & 3 : 0);
  update_segments();
  jump_to(at(0x81A));
}

// The 80386's, from ES:EDI.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::execute_loadall386() {
  if (!privileged()) {
    return;
  }
  const std::uint32_t start = segments_[kEs].base + address_reg(kDi);
  std::array<std::uint32_t, 51> words{};
  for (std::uint32_t i = 0; i < words.size(); ++i) {
    words[i] = read_system<std::uint32_t>(start + i * 4);
  }
  if (faulted_) {
    return;
  }
  const auto table = [&](std::size_t at, std::uint32_t selector) {
    return TableState{words[at + 1], words[at + 2], static_cast<std::uint16_t>(selector),
                      static_cast<std::uint8_t>(words[at] >> 8)};
  };
  const auto segment = [&](std::size_t at, std::uint32_t selector) {
    const TableState state = table(at, selector);
    return SegmentState{.selector = state.selector,
                        .base = state.base,
                        .limit = state.limit,
                        .access = state.access,
                        .big = (words[at] & 0x400000) != 0,
                        .usable = (state.access & 0x80) != 0};
  };
  set_flags(words[1]);
  for (std::size_t i = 0; i < 8; ++i) {
    regs[7 - i] = words[3 + i]; // EDI ESI EBP ESP EBX EDX ECX EAX
  }
  dr_[6] = words[11];
  set_debug_register(7, words[12]);
  set_cr0(words[0]);
  task_ = table(21, words[13]);
  idt_ = table(24, 0);
  gdt_ = table(27, 0);
  ldt_ = table(30, words[14]);
  segments_[kGs] = segment(33, words[15]);
  segments_[kFs] = segment(36, words[16]);
  segments_[kDs] = segment(39, words[17]);
  segments_[kSs] = segment(42, words[18]);
  segments_[kCs] = segment(45, words[19]);
  segments_[kEs] = segment(48, words[20]);
  cpl_ = static_cast<std::uint8_t>(virtual_mode() ? 3 : (cr0_ & 1) != 0 ? (segments_[kSs].access >> 5) & 3 : 0);
  update_segments();
  jump_to(words[2]);
}

// ---- savestates ----

template <class Link, X86Model kModel>
void X86Core<Link, kModel>::sync_state(emu::StateArchive& archive) {
  archive.section("X86Core", 1, [&] {
    archive.sync_array("regs", std::span(regs));
    archive.sync("eip", eip_);
    archive.sync("carry", status_.carry);
    archive.sync("overflow", status_.overflow);
    archive.sync("auxiliary", status_.auxiliary);
    archive.sync("zero", status_.zero);
    archive.sync("sign", status_.sign);
    archive.sync("parity", status_.parity);
    archive.sync("system_flags", system_flags_);
    for (SegmentState& segment : segments_) {
      archive.section("segment", 1, [&] {
        archive.sync("selector", segment.selector);
        archive.sync("base", segment.base);
        archive.sync("limit", segment.limit);
        archive.sync("access", segment.access);
        archive.sync("big", segment.big);
        archive.sync("usable", segment.usable);
      });
    }
    for (TableState* table : {&gdt_, &idt_, &ldt_, &task_}) {
      archive.section("table", 1, [&] {
        archive.sync("base", table->base);
        archive.sync("limit", table->limit);
        archive.sync("selector", table->selector);
        archive.sync("access", table->access);
      });
    }
    archive.sync("cr0", cr0_);
    archive.sync("cr2", cr2_);
    archive.sync("cr3", cr3_);
    archive.sync_array("dr", std::span(dr_));
    archive.sync_array("tr", std::span(tr_));
    archive.sync("cpl", cpl_);
    archive.sync("repeating", repeating_);
    archive.sync("opcode", opcode_);
    archive.sync("next_turn_ip", next_turn_ip_);
    archive.sync("override", override_);
    archive.sync("repeat", repeat_);
    archive.sync("address32", address32_);
    archive.sync("operand32", operand32_);
    archive.sync("halted", halted_);
    archive.sync("shut_down", shut_down_);
    archive.sync("intr_pin", intr_pin_);
    archive.sync("nmi_pin", nmi_pin_);
    archive.sync("nmi_pending", nmi_pending_);
    archive.sync("nmi_blocked", nmi_blocked_);
    archive.sync("inhibit", inhibit_);
    archive.sync("inhibit_all", inhibit_all_);
    archive.sync("interrupt_taken", interrupt_taken_);
    archive.sync("cycles", cycles_);
    archive.sync("queued", queued_);
    archive.sync("coprocessor_ready", coprocessor_ready_);
    if constexpr (k386) {
      archive.sync("bus_time", bus_time_);
      archive.sync("decode_time", decode_time_);
      archive.sync_array("dword_times", std::span(dword_times_));
      archive.sync_array("start_times", std::span(start_times_));
      archive.sync("start_index", start_index_);
      archive.sync("next_dword", next_dword_);
      archive.sync("decoded_dword", decoded_dword_);
      archive.sync("flush_lead", flush_lead_);
      archive.sync("posted", posted_);
    }
    // The TLB is part of what a program sees: a page table changed without a flush still has its old effect.
    for (auto& table : tlb_) {
      for (Tlb& entry : table) {
        archive.sync("read_tag", entry.read_tag);
        archive.sync("write_tag", entry.write_tag);
        archive.sync("physical", entry.physical);
      }
    }
  });
  if (archive.is_reading()) {
    alignment_checked_ = k486 && (cr0_ & kCr0AlignmentMask) != 0;
    update_segments();
    if constexpr (k32) {
      set_debug_register(7, dr_[7]);
    }
    refresh_pages();
  }
}

// The pages behind the TLB's entries, asked for again.
template <class Link, X86Model kModel>
void X86Core<Link, kModel>::refresh_pages() {
  for (auto& table : tlb_) {
    for (Tlb& entry : table) {
      entry.page = {};
      if constexpr (pages_available()) {
        if (entry.read_tag != kNoPage || entry.write_tag != kNoPage) {
          entry.page = link_.page(entry.physical);
        }
      }
    }
  }
}

} // namespace vitrine::devices
