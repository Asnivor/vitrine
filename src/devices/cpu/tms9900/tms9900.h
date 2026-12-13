// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstdint>
#include <string>

namespace vitrine::devices {

// TI's 16-bit processor in the TI-99/4A. Written from the TMS9900 Data Manual,
// sections 3.5 and 3.6. Only WP, PC and ST live on the chip. Even register
// operands go through the bus, so a workspace in slow memory costs extra time.
class Tms9900State {
public:
  enum Status {
    kStatusLogicalGreater = 0x8000,    // LGT, unsigned
    kStatusArithmeticGreater = 0x4000, // AGT, signed
    kStatusEqual = 0x2000,             // EQ
    kStatusCarry = 0x1000,             // C, also the last bit shifted out
    kStatusOverflow = 0x0800,          // OV
    kStatusParity = 0x0400,            // OP, odd byte parity
    kStatusXop = 0x0200,               // X, extended operation in progress
    kInterruptMask = 0x000f            // highest permitted level number
  };

  std::uint16_t workspace_pointer_ = 0;
  std::uint16_t program_counter_ = 0;
  std::uint16_t status_ = 0;
  bool idle_ = false;
  bool inhibit_ = false; // one instruction after a context switch

  void sync_state(emu::StateArchive& archive);
  static std::string disassemble(std::uint16_t address, std::uint16_t instruction, std::uint16_t first,
                                 std::uint16_t second, int& length);

protected:
  enum Opcode {
    kIllegal,
    kLi = 0x0200,
    kAi = 0x0220,
    kAndi = 0x0240,
    kOri = 0x0260,
    kCi = 0x0280,
    kStwp = 0x02a0,
    kStst = 0x02c0,
    kLwpi = 0x02e0,
    kLimi = 0x0300,
    kIdle = 0x0340,
    kRset = 0x0360,
    kRtwp = 0x0380,
    kCkon = 0x03a0,
    kCkof = 0x03c0,
    kLrex = 0x03e0,
    kBlwp = 0x0400,
    kB = 0x0440,
    kX = 0x0480,
    kClr = 0x04c0,
    kNeg = 0x0500,
    kInv = 0x0540,
    kInc = 0x0580,
    kInct = 0x05c0,
    kDec = 0x0600,
    kDect = 0x0640,
    kBl = 0x0680,
    kSwpb = 0x06c0,
    kSeto = 0x0700,
    kAbs = 0x0740,
    kSra = 0x0800,
    kSrl = 0x0900,
    kSla = 0x0a00,
    kSrc = 0x0b00,
    kJmp = 0x1000,
    kJlt = 0x1100,
    kJle = 0x1200,
    kJeq = 0x1300,
    kJhe = 0x1400,
    kJgt = 0x1500,
    kJne = 0x1600,
    kJnc = 0x1700,
    kJoc = 0x1800,
    kJno = 0x1900,
    kJl = 0x1a00,
    kJh = 0x1b00,
    kJop = 0x1c00,
    kSbo = 0x1d00,
    kSbz = 0x1e00,
    kTb = 0x1f00,
    kCoc = 0x2000,
    kCzc = 0x2400,
    kXor = 0x2800,
    kXop = 0x2c00,
    kLdcr = 0x3000,
    kStcr = 0x3400,
    kMpy = 0x3800,
    kDiv = 0x3c00,
    kSzc = 0x4000,
    kSzcb = 0x5000,
    kS = 0x6000,
    kSb = 0x7000,
    kC = 0x8000,
    kCb = 0x9000,
    kA = 0xa000,
    kAb = 0xb000,
    kMov = 0xc000,
    kMovb = 0xd000,
    kSoc = 0xe000,
    kSocb = 0xf000
  };
  enum AddressMode { kRegister, kIndirect, kIndexed, kAutoIncrement };
  static Opcode decode(std::uint16_t instruction);
  bool jump(Opcode opcode) const;
  void flag(int mask, bool value);
  void compare(int left, int right = 0, bool byte = false);
  int arithmetic(int left, int right, bool subtract, bool byte = false);
};

// step returns processor clocks, excluding READY waits charged by Link.
// Link supplies aligned read(address, fetch), write(address, word), single-bit
// cru_read/cru_write (bit addresses) and external for the external instructions.
template <class Link>
class Tms9900 final : public Tms9900State {
public:
  explicit Tms9900(Link& link) : link_(link) {}
  int reset();
  int step(int interrupt_level = 16);

private:
  Link& link_;
  int clocks_ = 0;
  std::uint16_t read(int address);
  void write(int address, int value);
  std::uint16_t fetch();
  int workspace(int number) const;
  int operand(int field, bool byte);
  void context(int vector, int extended_address = -1);
  int execute(std::uint16_t instruction);
  int single(Opcode opcode, int address);
  int shift(Opcode opcode, int address, int count);
  int general(Opcode opcode, int address, int field);
  int dual(Opcode opcode, std::uint16_t instruction);
};

} // namespace vitrine::devices

#include "devices/cpu/tms9900/execute.inl"
