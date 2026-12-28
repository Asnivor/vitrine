// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/devices/cpu/amis2000/amis2000.cpp and amis2000op.cpp (BSD-3-Clause)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Rewritten for Vitrine as a template on the
// machine, with the sound's timer counted in machine cycles.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace vitrine::devices {

// AMI's S2152, of the S2000 family of 4-bit controllers: 1.5 KB of program, 80 digits of memory, eight outputs D with a
// decoder for figures in front of them, thirteen strobes A, four inputs I, and an output F whose frequency the program
// sets. (The S2000 and S2150 have inputs K in place of that.)
//
// The machine gives:
//
//   std::uint8_t i_in();
//   std::uint8_t d_in();                  // what is on D while the chip doesn't drive it
//   void d_out(std::uint8_t value);
//   void a_out(std::uint16_t value);
//   void f_out(bool level);
//   void instruction(std::uint16_t pc);   // before each that isn't skipped, for debugging
template <class Link>
class AmiS2152 {
public:
  static constexpr int kPeriods = 4; // of the clock, to a cycle
  static constexpr std::size_t kRomBytes = 0x600;
  static constexpr std::uint16_t kPcMask = 0x7FF;
  // What the decoder shows for each digit: bit 0 for the segment a, to bit 6 for g.
  using Figures = std::array<std::uint8_t, 16>;
  static constexpr Figures kFigures = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07,
                                       0x7F, 0x6F, 0x77, 0x7C, 0x39, 0x5E, 0x79, 0x71};

  explicit AmiS2152(Link link, const Figures& figures = kFigures) : link_(link), figures_(figures) {}

  // `rom` has kRomBytes and has to outlive this. Its last 512 are at $600.
  void set_rom(std::span<const std::uint8_t> rom) { rom_ = rom; }
  [[nodiscard]] std::uint8_t rom_byte(std::uint32_t address) const {
    constexpr std::uint32_t kGap = 0x400;
    constexpr std::uint32_t kLast = 0x600;
    address &= kPcMask;
    return address < kGap ? rom_[address] : address >= kLast ? rom_[address - (kLast - kGap)] : std::uint8_t{0};
  }

  void reset() {
    pc_ = 0;
    opcode_ = 0;
    skip_ = false;
    a_ = kStrobes;
    link_.a_out(a_);
    polarity_ = 0;
    d_ = 0;
    drive(false);
    level_ = false;
    link_.f_out(false);
    until_edge_ = sound_time();
  }

  // One instruction, or one that is skipped. Returns its cycles.
  int step() {
    previous_ = opcode_;
    if (!skip_) {
      link_.instruction(pc_);
    }
    opcode_ = rom_byte(pc_);
    pc_ = (pc_ + 1) & kPcMask;
    cycles_ = 1;
    if (skip_) {
      skip_ = is(opcode_, kPage); // a page and the jump that it is for go together
      opcode_ = 0;
    }
    execute();
    until_edge_ -= cycles_;
    if (until_edge_ <= 0) {
      until_edge_ += sound_time();
      level_ = !level_;
      link_.f_out(level_);
    }
    return cycles_;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("amis2000", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("stack", std::span(stack_));
      archive.sync("pc", pc_);
      archive.sync("opcode", opcode_);
      archive.sync("previous", previous_);
      archive.sync("skip", skip_);
      archive.sync("page", page_);
      archive.sync("bank", bank_);
      archive.sync("flags", flags_);
      archive.sync("carry", carry_);
      archive.sync("bl", bl_);
      archive.sync("bu", bu_);
      archive.sync("acc", acc_);
      archive.sync("e", e_);
      archive.sync("chosen", chosen_);
      archive.sync("d", d_);
      archive.sync("driving", driving_);
      archive.sync("polarity", polarity_);
      archive.sync("a", a_);
      archive.sync("pitch", pitch_);
      archive.sync("level", level_);
      archive.sync("until_edge", until_edge_);
    });
    bu_ &= kFiles;
  }

  // A digit to a byte: eight files of sixteen, of which the last three aren't there.
  [[nodiscard]] std::span<std::uint8_t> ram() { return std::span(ram_).first(kRam); }
  [[nodiscard]] std::uint16_t pc() const { return pc_; }
  [[nodiscard]] std::uint8_t acc() const { return acc_; }
  [[nodiscard]] std::uint8_t e() const { return e_; }
  [[nodiscard]] std::uint8_t b() const { return static_cast<std::uint8_t>(bu_ << 4 | bl_); }
  [[nodiscard]] bool carry() const { return carry_ != 0; }
  void set_pc(std::uint16_t value) { pc_ = static_cast<std::uint16_t>(value & kPcMask); }
  void set_acc(std::uint8_t value) { acc_ = value & kDigit; }
  void set_e(std::uint8_t value) { e_ = value & kDigit; }
  void set_b(std::uint8_t value) {
    bu_ = value >> 4 & kFiles;
    bl_ = value & kDigit;
  }
  void set_carry(bool value) { carry_ = value ? 1 : 0; }

private:
  static constexpr std::uint8_t kDigit = 0x0F;
  static constexpr std::uint8_t kFiles = 7;
  static constexpr std::size_t kRam = 0x50;
  static constexpr std::uint16_t kStrobes = 0x1FFF;
  static constexpr unsigned kPointers = 0x40; // LBZ, LBF, LBE and LBEP
  static constexpr unsigned kPage = 0x60;     // PP
  static constexpr unsigned kLoad = 0x70;     // LAI

  [[nodiscard]] static bool is(std::uint8_t opcode, unsigned group) { return (opcode & 0xF0u) == group; }
  [[nodiscard]] int sound_time() const { return (16 - pitch_) * 64; } // a guess, as in MAME

  [[nodiscard]] std::uint8_t memory() const {
    const std::size_t address = b();
    return address < kRam ? ram_[address] : std::uint8_t{0};
  }
  void set_memory(unsigned value) {
    const std::size_t address = b();
    if (address < kRam) {
      ram_[address] = static_cast<std::uint8_t>(value & kDigit);
    }
  }
  void drive(bool on) {
    driving_ = on;
    link_.d_out(static_cast<std::uint8_t>(on ? d_ ^ polarity_ : 0));
  }

  void execute() {
    const unsigned number = opcode_ & kDigit;
    switch (opcode_ >> 4) {
    case 0x0:
      on_registers();
      break;
    case 0x1:
      on_outputs();
      break;
    case 0x2:
      on_flags();
      break;
    case 0x3:
      exchange();
      break;
    case 0x4:
      point();
      break;
    case 0x5: { // ADIS
      const unsigned sum = acc_ + number;
      skip_ = sum <= kDigit;
      acc_ = static_cast<std::uint8_t>(sum & kDigit);
      break;
    }
    case 0x6: // PP
      if (is(previous_, kPage)) {
        bank_ = static_cast<std::uint8_t>(~number & 7);
      } else {
        page_ = static_cast<std::uint8_t>(~number & kDigit);
      }
      break;
    case 0x7: // LAI; only the first of a row counts
      if (!is(previous_, kLoad)) {
        acc_ = static_cast<std::uint8_t>(number);
        chosen_ = acc_;
      }
      break;
    default:
      jump();
      break;
    }
  }

  // JMS below $C0, JMP from there on.
  void jump() {
    constexpr unsigned kPlaces = 0x3F;
    constexpr unsigned kSubroutines = 0x3C0; // the page 15
    const bool call = opcode_ < 0xC0;
    const bool elsewhere = is(previous_, kPage);
    if (call) {
      ++cycles_;
      stack_[2] = stack_[1];
      stack_[1] = stack_[0];
      stack_[0] = pc_;
    }
    unsigned to = (pc_ & ~kPlaces) | (opcode_ & kPlaces);
    if (elsewhere) {
      to = unsigned{bank_} << 10 | unsigned{page_} << 6 | (opcode_ & kPlaces);
    } else if (call) {
      to |= kSubroutines;
    }
    pc_ = static_cast<std::uint16_t>(to & kPcMask);
  }
  void come_back() {
    pc_ = stack_[0];
    stack_[0] = stack_[1];
    stack_[1] = stack_[2];
  }

  void point() {
    if (is(previous_, kPointers)) { // likewise
      return;
    }
    bu_ = opcode_ & 3;
    switch (opcode_ >> 2 & 3) {
    case 0: // LBZ
      bl_ = 0;
      break;
    case 1: // LBF
      bl_ = kDigit;
      break;
    case 2: // LBE
      bl_ = e_;
      break;
    default: // LBEP
      bl_ = (e_ + 1) & kDigit;
      break;
    }
  }
  void exchange() {
    const std::uint8_t before = acc_;
    acc_ = memory();
    const unsigned kind = opcode_ >> 2 & 3;
    if (kind != 3) { // not LAM
      set_memory(before);
    }
    bu_ = static_cast<std::uint8_t>(bu_ ^ (~opcode_ & 3));
    if (kind == 0) { // XCI
      bl_ = (bl_ + 1) & kDigit;
      skip_ = bl_ == 0;
    } else if (kind == 1) { // XCD
      bl_ = (bl_ - 1) & kDigit;
      skip_ = bl_ == kDigit;
    }
  }

  void on_registers() {
    switch (opcode_) {
    case 0x02: // RT
      come_back();
      break;
    case 0x03: // RTS
      come_back();
      skip_ = true;
      break;
    case 0x04: // PSH and PSL
    case 0x05:
      strobe(opcode_ == 0x04);
      break;
    case 0x06: // AND
      acc_ = static_cast<std::uint8_t>(acc_ & memory());
      break;
    case 0x08: // SBE
      skip_ = bl_ == e_;
      break;
    case 0x09: // SZC
      skip_ = carry_ == 0;
      break;
    case 0x0A: // STC and RSC
    case 0x0B:
      carry_ = opcode_ == 0x0A ? 1 : 0;
      break;
    case 0x0C: // LAE
      acc_ = e_;
      break;
    case 0x0D: // XAE
      std::swap(acc_, e_);
      break;
    case 0x0E: { // INP
      const std::uint8_t in = driving_ ? d_ : link_.d_in();
      acc_ = in & kDigit;
      set_memory(in >> 4);
      break;
    }
    case 0x0F: // EUR
      polarity_ = (acc_ & 1) != 0 ? 0x00 : 0xFF;
      drive(driving_);
      break;
    default: // NOP, HALT, SOS
      break;
    }
  }

  void on_outputs() {
    switch (opcode_) {
    case 0x10: // CMA
      acc_ ^= kDigit;
      break;
    case 0x11: { // XABU
      const std::uint8_t before = acc_;
      acc_ = static_cast<std::uint8_t>((acc_ & ~kFiles) | bu_);
      bu_ = before & kFiles;
      break;
    }
    case 0x12: // LAB
      acc_ = bl_;
      break;
    case 0x13: // XAB
      std::swap(acc_, bl_);
      break;
    case 0x14: { // ADCS
      const unsigned sum = unsigned{acc_} + memory() + carry_;
      carry_ = sum > kDigit ? 1 : 0;
      skip_ = carry_ == 0;
      acc_ = static_cast<std::uint8_t>(sum & kDigit);
      break;
    }
    case 0x15: // XOR
      acc_ = static_cast<std::uint8_t>(acc_ ^ memory());
      break;
    case 0x16: // ADD
      acc_ = (acc_ + memory()) & kDigit;
      break;
    case 0x17: // SAM
      skip_ = acc_ == memory();
      break;
    case 0x18: // DISB
      d_ = static_cast<std::uint8_t>(acc_ | memory() << 4);
      drive(true);
      break;
    case 0x19: // MVS
      drive(false);
      link_.a_out(a_);
      break;
    case 0x1B: { // DISN: the segments go out from g to a, and the carry after them
      const unsigned figure = figures_[acc_];
      unsigned turned = carry_ != 0 ? 0x80u : 0u;
      for (unsigned segment = 0; segment < 7; ++segment) {
        turned |= (figure >> segment & 1u) << (6 - segment);
      }
      d_ = static_cast<std::uint8_t>(turned);
      drive(true);
      break;
    }
    case 0x1C: // SZM
    case 0x1D:
    case 0x1E:
    case 0x1F:
      skip_ = (memory() >> (opcode_ & 3) & 1) == 0;
      break;
    default: // OUT
      break;
    }
  }
  void strobe(bool high) {
    constexpr std::uint8_t kOperation = 13; // multiplexed or static, which nothing here depends on
    constexpr std::uint8_t kFloating = 14;
    if (bl_ == kDigit) {
      a_ = high ? kStrobes : std::uint16_t{0};
    } else if (bl_ == kFloating) {
      drive(high);
    } else if (bl_ != kOperation) {
      const unsigned pin = 1u << bl_;
      a_ = static_cast<std::uint16_t>(high ? a_ | pin : a_ & ~pin);
    }
  }

  void on_flags() {
    const unsigned bit = 1u << (opcode_ & 3);
    switch (opcode_) {
    case 0x20: // STM
    case 0x21:
    case 0x22:
    case 0x23:
      set_memory(memory() | bit);
      break;
    case 0x24: // RSM
    case 0x25:
    case 0x26:
    case 0x27:
      set_memory(memory() & ~bit);
      break;
    case 0x28: // what sets the pitch, where the others have SZK
      pitch_ = acc_;
      break;
    case 0x29: // SZI
      skip_ = (~unsigned{link_.i_in()} & chosen_) != 0;
      break;
    case 0x2A: // RF1, SF1, RF2 and SF2
    case 0x2B:
    case 0x2C:
    case 0x2D: {
      const unsigned flag = opcode_ < 0x2C ? 1u : 2u;
      flags_ = static_cast<std::uint8_t>((opcode_ & 1) != 0 ? flags_ | flag : flags_ & ~flag);
      break;
    }
    default: // TF1 and TF2
      skip_ = (flags_ & (opcode_ == 0x2E ? 1 : 2)) != 0;
      break;
    }
  }

  Link link_;
  Figures figures_;
  std::span<const std::uint8_t> rom_;
  std::array<std::uint8_t, 0x80> ram_{};
  std::array<std::uint16_t, 3> stack_{};
  std::uint16_t pc_ = 0;
  std::uint8_t opcode_ = 0;
  std::uint8_t previous_ = 0;
  bool skip_ = false;
  std::uint8_t page_ = 0;
  std::uint8_t bank_ = 0;
  std::uint8_t flags_ = 0;
  std::uint8_t carry_ = 0;
  std::uint8_t bl_ = 0;
  std::uint8_t bu_ = 0;
  std::uint8_t acc_ = 0;
  std::uint8_t e_ = 0;
  std::uint8_t chosen_ = 0; // which of the inputs SZI looks at
  std::uint8_t d_ = 0;
  bool driving_ = false;
  std::uint8_t polarity_ = 0;
  std::uint16_t a_ = kStrobes; // MVS puts it on the pins
  std::uint8_t pitch_ = 0;
  bool level_ = false; // of F
  int until_edge_ = 0; // in cycles
  int cycles_ = 0;
};

} // namespace vitrine::devices
