// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/x86/tests/flat_bench.h"

#include <cstdint>
#include <initializer_list>

namespace vitrine::x86_tests {

// A FlatBench with a small 16-bit protected mode set up: a GDT, an IDT of which every gate leads to a HLT, two task
// state segments, and segments of rings 0 and 3. The code of ring 0 is at 10000h and of ring 3 at 20000h.
template <devices::X86Model kModel>
class ProtectedBench : public FlatBench<kModel> {
public:
  static constexpr std::uint16_t kCode0 = 0x08;
  static constexpr std::uint16_t kData0 = 0x10;
  static constexpr std::uint16_t kStack0 = 0x18;
  static constexpr std::uint16_t kCode3 = 0x23;
  static constexpr std::uint16_t kData3 = 0x2B;
  static constexpr std::uint16_t kStack3 = 0x33;
  static constexpr std::uint16_t kTask = 0x38;
  static constexpr std::uint16_t kTask2 = 0x40;
  static constexpr std::uint16_t kReadOnly = 0x48;
  static constexpr std::uint16_t kAbsent = 0x50;
  static constexpr std::uint16_t kConforming = 0x58;
  static constexpr std::uint16_t kGate = 0x60;  // for the tests to fill in
  static constexpr std::uint16_t kExtra = 0x68; // likewise
  static constexpr std::uint16_t kExecuteOnly = 0x70;
  static constexpr std::uint32_t kGdt = 0x1000;
  static constexpr std::uint32_t kIdt = 0x2000;
  static constexpr std::uint32_t kTss = 0x3000;
  static constexpr std::uint32_t kTss2 = 0x3100;
  static constexpr std::uint32_t kCode0Base = 0x10000;
  static constexpr std::uint32_t kCode3Base = 0x20000;
  static constexpr std::uint32_t kDataBase = 0x30000;
  static constexpr std::uint32_t kStack0Base = 0x40000;
  static constexpr std::uint32_t kStack3Base = 0x50000;
  static constexpr std::uint16_t kHandlers = 0xF000; // vector n's HLT is at n * 2

  ProtectedBench() {
    descriptor(kCode0, kCode0Base, 0xFFFF, 0x9A);
    descriptor(kData0, kDataBase, 0x7FFF, 0x92);
    descriptor(kStack0, kStack0Base, 0x0FFF, 0x92);
    descriptor(kCode3, kCode3Base, 0xFFFF, 0xFA);
    descriptor(kData3, kDataBase, 0x7FFF, 0xF2);
    descriptor(kStack3, kStack3Base, 0x0FFF, 0xF2);
    descriptor(kTask, kTss, 0x2B, 0x81);
    descriptor(kTask2, kTss2, 0x2B, 0x81);
    descriptor(kReadOnly, kDataBase, 0x7FFF, 0xF0);
    descriptor(kAbsent, kDataBase, 0x7FFF, 0x12);
    descriptor(kConforming, kCode0Base, 0xFFFF, 0x9E);
    descriptor(kExecuteOnly, kCode0Base, 0xFFFF, 0xF8);
    for (std::uint32_t vector = 0; vector < 32; ++vector) {
      gate(kIdt + vector * 8, kCode0, static_cast<std::uint16_t>(kHandlers + vector * 2), 0x86);
      this->memory[kCode0Base + kHandlers + vector * 2] = 0xF4;
    }
    task_segment(kTss, 0, 0, 0, 0, 0);
    this->write16(0x600, 0x7F);
    this->write32(0x602, kGdt);
    this->write16(0x606, 0xFF);
    this->write32(0x608, kIdt);
    this->place(0x500, {
                           0x0F, 0x01, 0x16, 0x00, 0x06, // LGDT [600h]
                           0x0F, 0x01, 0x1E, 0x06, 0x06, // LIDT [606h]
                           0xB8, 0x01, 0x00,             // MOV AX,1
                           0x0F, 0x01, 0xF0,             // LMSW AX
                           0xEA, 0x00, 0x01, 0x08, 0x00, // JMP 8:100h
                       });
    this->place(kCode0Base + 0x100, {
                                        0xB8, 0x10, 0x00, // MOV AX,10h
                                        0x8E, 0xD8,       // MOV DS,AX
                                        0x8E, 0xC0,       // MOV ES,AX
                                        0xB8, 0x18, 0x00, // MOV AX,18h
                                        0x8E, 0xD0,       // MOV SS,AX
                                        0xBC, 0x00, 0x08, // MOV SP,800h
                                        0xB8, 0x38, 0x00, // MOV AX,38h
                                        0x0F, 0x00, 0xD8, // LTR AX
                                    });
    auto& cpu = this->cpu;
    for (int segment = 0; segment < 4; ++segment) {
      cpu.set_real_segment(segment, 0);
    }
    cpu.set_ip(0x500);
    for (int i = 0; i < 13; ++i) {
      cpu.step();
    }
  }

  void descriptor(std::uint16_t selector, std::uint32_t base, std::uint16_t limit, std::uint8_t access,
                  std::uint8_t high = 0) {
    const std::uint32_t address = kGdt + (selector & 0xFFF8U);
    this->write16(address, limit);
    this->write32(address + 2, (base & 0xFFFFFF) | (static_cast<std::uint32_t>(access) << 24));
    this->write8(address + 6, high);
    this->write8(address + 7, static_cast<std::uint8_t>(base >> 24));
  }
  // A call, interrupt, trap or task gate.
  void gate(std::uint32_t address, std::uint16_t selector, std::uint16_t offset, std::uint8_t access,
            std::uint8_t parameters = 0) {
    this->write16(address, offset);
    this->write16(address + 2, selector);
    this->write8(address + 4, parameters);
    this->write8(address + 5, access);
    this->write16(address + 6, 0);
  }
  // An 80286 task state segment, with ring 0's stack.
  void task_segment(std::uint32_t address, std::uint16_t cs, std::uint16_t ip, std::uint16_t ss, std::uint16_t sp,
                    std::uint16_t ds) {
    this->write16(address + 0x02, 0x0800);
    this->write16(address + 0x04, kStack0);
    this->write16(address + 0x0E, ip);
    this->write16(address + 0x10, 0x0002);
    this->write16(address + 0x1A, sp);
    this->write16(address + 0x22, ds);
    this->write16(address + 0x24, cs);
    this->write16(address + 0x26, ss);
    this->write16(address + 0x28, ds);
  }

  // Runs code of ring 0, or of ring 3 with SP at 800h in its own stack segment, until the CPU halts.
  void run0(std::initializer_list<int> code) {
    this->place(kCode0Base + 0x200, code);
    this->cpu.set_ip(0x200);
    finish();
  }
  void run3(std::initializer_list<int> code, std::uint16_t flags = 0x0202) {
    this->place(kCode3Base + 0x200, code);
    // An IRET from ring 0 gets there.
    this->write16(kStack0Base + 0x7F6, 0x0200);
    this->write16(kStack0Base + 0x7F8, kCode3);
    this->write16(kStack0Base + 0x7FA, flags);
    this->write16(kStack0Base + 0x7FC, 0x0800);
    this->write16(kStack0Base + 0x7FE, kStack3);
    this->place(kCode0Base + 0x1F0, {0xB8, 0x2B, 0x00, 0x8E, 0xD8, 0x8E, 0xC0, 0xBC, 0xF6, 0x07, 0xCF});
    this->cpu.set_ip(0x1F0);
    finish();
  }
  void finish() {
    for (int i = 0; i < 1000 && !this->cpu.halted(); ++i) {
      this->cpu.step();
    }
  }

  // The vector of the handler in which the CPU has halted, or -1.
  [[nodiscard]] int vector() const {
    const std::uint32_t ip = this->cpu.ip();
    if (!this->cpu.halted() || this->cpu.segment(1).base != kCode0Base || ip < kHandlers || ip > kHandlers + 0x40) {
      return -1;
    }
    return static_cast<int>(ip - kHandlers - 1) / 2;
  }
  // A word of the current stack.
  [[nodiscard]] std::uint16_t stacked(int index) {
    return this->read16(this->cpu.segment(2).base + (this->cpu.regs[4] & 0xFFFF) +
                        static_cast<std::uint32_t>(index) * 2);
  }
  [[nodiscard]] std::uint16_t ax() const { return static_cast<std::uint16_t>(this->cpu.regs[0]); }
};

} // namespace vitrine::x86_tests
