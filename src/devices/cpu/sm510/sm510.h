// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/devices/cpu/sm510/ (sm510base, sm510, sm511, sm500 and sm5a)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew as one C++ class template over
// the machine's pins (no virtual calls), a whole instruction at a time with the divider counted after it; the display
// is read from the chip and not sent out; savestates go in Vitrine's archive.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

namespace vitrine::devices {

enum class Sm510Model { Sm5a, Sm510, Sm511, Sm512 };

// Sharp's four-bit processors for watches and games with a liquid crystal display, which they drive themselves: the
// SM5A, SM510, SM511 and SM512.
//
// They run on a watch's crystal, 32768 Hz. A divider of 15 bits counts it down to a second, wakes the chip from its
// halt, and gives the SM5A and SM510 their sound; the SM511 and SM512 have a melody from a ROM of its own. The program
// counter is a shift register with feedback, so that instructions which follow each other lie scattered over their page
// of 64.
//
// Link is the machine around the chip, called directly (no virtual dispatch):
//
//   void instruction_start(std::uint16_t address);  // before each opcode's fetch
//   std::uint8_t read_k();                          // K1 to K4
//   bool read_ba();                                 // the pins BA (alpha) and B (beta), high when nothing pulls them
//   bool read_b();
//   void write_s(std::uint8_t lines);               // the strobes S (SM510 and later)
//   void write_r(std::uint8_t lines);               // the outputs R, called when they change
//   void tick();                                    // after every period of the oscillator, with the outputs set
template <class Link>
class Sm510 {
public:
  static constexpr int kClockHz = 32768;
  // The periods of the oscillator from one count of the divider that sounds to the next: R by the program alone, or
  // through this bit of the divider. The customer chose.
  static constexpr int kDirect = -1;

  // `melody` is the SM511's and SM512's second ROM.
  Sm510(Link& link, Sm510Model model, std::vector<std::uint8_t> rom, std::vector<std::uint8_t> melody, int sound_bit)
      : link_(link), model_(model), rom_(std::move(rom)), melody_(std::move(melody)), sound_bit_(sound_bit) {
    if (rom_.size() != rom_size(model) || melody_.size() != melody_size(model)) {
      throw std::runtime_error("The program for this chip has the wrong size.");
    }
    rom_.resize(kProgram, 0);
    if (model_ == Sm510Model::Sm5a) {
      for (std::size_t copy = 1; copy < 4; ++copy) { // its last page is there four times
        for (std::size_t at = 0; at < kPage; ++at) {
          rom_[0x700 + copy * kPage + at] = rom_[0x700 + at];
        }
      }
    }
  }

  // Of the files as they are known: the SM510's has holes, which are in the file.
  [[nodiscard]] static constexpr std::size_t rom_size(Sm510Model model) {
    return model == Sm510Model::Sm5a ? 0x740 : 0x1000;
  }
  [[nodiscard]] static constexpr std::size_t melody_size(Sm510Model model) {
    return model == Sm510Model::Sm511 || model == Sm510Model::Sm512 ? 0x100 : 0;
  }

  // The battery goes in.
  void power_on() {
    ram_.fill(0);
    stack_ = {};
    accumulator_ = bl_ = bm_ = strobes_ = 0;
    carry_ = false;
    divider_ = 0;
    second_ = false;
    lcd_l_ = lcd_x_ = 0;
    shifting_ = {};
    shown_ = {};
    digit_flag_ = 0;
    melody_flags_ = 0;
    melody_steps_ = melody_count_ = melody_phase_ = melody_address_ = 0;
    outputs_ = 0;
    slow_ = false;
    reset();
  }
  // The pin ACL. The memory and most registers keep what they had.
  void reset() {
    skip_ = halted_ = false;
    bm_high_ = 0;
    previous_ = 0;
    display_on_ = 1;
    bleeder_off_ = false;
    lcd_y_ = 0;
    r_ = 0;
    if (model_ == Sm510Model::Sm5a) {
      go(0, 0xF, 0);
      push();
      divider_ &= kDividerKept;
      second_ = true;
      upper_ = 0;
      in_call_ = false;
      r_ = 0xF;
    } else {
      go(3, 7, 0);
    }
    if (has_melody()) {
      melody_flags_ &= static_cast<std::uint8_t>(~kMelodyOn);
      slow_ = true;
    }
    if (outputs_ != 0) {
      outputs_ = 0;
      link_.write_r(0);
    }
  }

  // Carries out an instruction, or lets a period go by in the halt.
  void step() {
    if (halted_) {
      if (link_.read_k() == 0 && !second_) {
        count(1);
        return;
      }
      halted_ = false;
      if (model_ == Sm510Model::Sm5a) {
        upper_ = 0;
        go(0, 0, 0);
      } else {
        go(1, 0, 0);
      }
      count(period());
      return;
    }
    fetched_at_ = pc_;
    link_.instruction_start(pc_);
    const std::uint8_t opcode = fetch();
    int cycles = 1;
    std::uint8_t operand = 0;
    if (has_operand(opcode)) {
      operand = fetch();
      ++cycles;
    }
    if (skip_) {
      skip_ = false;
      previous_ = 0;
    } else {
      cycles += model_ == Sm510Model::Sm5a ? execute_sm5a(opcode, operand) : execute_sm51x(opcode, operand);
      previous_ = opcode;
    }
    count(cycles * period());
  }

  [[nodiscard]] bool has_operand(std::uint8_t opcode) const {
    switch (model_) {
    case Sm510Model::Sm5a:
      return opcode == 0x5E || opcode == 0x5F;
    case Sm510Model::Sm510:
      return opcode == 0x5F || (opcode & 0xF0) == 0x70;
    case Sm510Model::Sm511:
    case Sm510Model::Sm512:
      break;
    }
    return (opcode >= 0x5F && opcode <= 0x61) || (opcode & 0xF0) == 0x70 || (opcode & 0xFC) == 0x68;
  }

  // ---- the display ----
  // The SM5A: the four segments of an O output for one of the two backplanes.
  static constexpr std::size_t kOutputs = 9;
  [[nodiscard]] std::uint8_t segments_o(std::size_t output, int backplane) const {
    return (display_on_ & 1) == 0 ? std::uint8_t{0} : backplane != 0 ? shifting_[output] : shown_[output];
  }
  // The others: sixteen segments for one of the four backplanes, in group a, b or c, and those of the pins bs.
  [[nodiscard]] std::uint16_t segments(char group, int backplane) const {
    if (bleeder_off_ || (display_on_ & 1) == 0) {
      return 0;
    }
    if (group == 's') {
      const std::uint8_t blinking = (divider_ & kSecondHalf) != 0 ? lcd_y_ : std::uint8_t{0};
      return static_cast<std::uint16_t>((((lcd_l_ & ~blinking) >> backplane) & 1) | (((lcd_x_ * 2) >> backplane) & 2));
    }
    if (group == 'c' && model_ != Sm510Model::Sm512) {
      return 0;
    }
    const std::size_t base = group == 'a' ? 0x60 : group == 'b' ? 0x70 : 0x50;
    std::uint16_t row = 0;
    for (std::size_t segment = 0; segment < 16; ++segment) {
      row = static_cast<std::uint16_t>(row | (((ram_[base + segment] >> backplane) & 1) << segment));
    }
    return row;
  }

  // ---- for the debugger ----
  [[nodiscard]] std::uint16_t next_address() const { return pc_; }
  void set_next_address(std::uint16_t address) { pc_ = static_cast<std::uint16_t>(address & program_mask()); }
  [[nodiscard]] std::uint8_t accumulator() const { return accumulator_; }
  void set_accumulator(std::uint8_t value) { accumulator_ = value & kNibble; }
  [[nodiscard]] std::uint8_t ram_address() const { return static_cast<std::uint8_t>((bm_ << 4 | bl_) & kRamMask); }
  [[nodiscard]] bool carry() const { return carry_; }
  void set_carry(bool carry) { carry_ = carry; }
  [[nodiscard]] std::uint16_t divider() const { return divider_; }
  [[nodiscard]] bool halted() const { return halted_; }
  [[nodiscard]] std::uint8_t peek_rom(std::uint16_t address) const { return rom_[address & (kProgram - 1)]; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }

  void sync_state(emu::StateArchive& archive) {
    archive.section("SM510", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("pc", pc_);
      archive.sync_array("stack", std::span(stack_));
      archive.sync("previous", previous_);
      archive.sync("accumulator", accumulator_);
      archive.sync("bl", bl_);
      archive.sync("bm", bm_);
      archive.sync("bm_high", bm_high_);
      archive.sync("carry", carry_);
      archive.sync("skip", skip_);
      archive.sync("halted", halted_);
      archive.sync("slow", slow_);
      archive.sync("strobes", strobes_);
      archive.sync("r", r_);
      archive.sync("outputs", outputs_);
      archive.sync("divider", divider_);
      archive.sync("second", second_);
      archive.sync("display_on", display_on_);
      archive.sync("bleeder_off", bleeder_off_);
      archive.sync("lcd_l", lcd_l_);
      archive.sync("lcd_x", lcd_x_);
      archive.sync("lcd_y", lcd_y_);
      archive.sync_array("shifting", std::span(shifting_));
      archive.sync_array("shown", std::span(shown_));
      archive.sync("digit_flag", digit_flag_);
      archive.sync("upper", upper_);
      archive.sync("in_call", in_call_);
      archive.sync("melody_flags", melody_flags_);
      archive.sync("melody_steps", melody_steps_);
      archive.sync("melody_count", melody_count_);
      archive.sync("melody_phase", melody_phase_);
      archive.sync("melody_address", melody_address_);
    });
  }

private:
  static constexpr std::uint8_t kNibble = 0x0F;
  static constexpr std::size_t kProgram = 0x1000;
  static constexpr std::size_t kPage = 0x40;
  static constexpr std::uint16_t kPlace = 0x3F;
  static constexpr std::uint8_t kRamMask = 0x7F;
  static constexpr std::uint16_t kDividerMask = 0x7FFF;
  static constexpr std::uint16_t kSecondHalf = 0x4000; // the divider's last stage, F1
  static constexpr std::uint16_t kEighth = 0x0800;     // F4
  static constexpr std::uint16_t kDividerKept = 0x3F;  // what the SM5A's IDIV leaves
  static constexpr std::uint16_t kMelodyStep = 0x7F;
  static constexpr std::uint8_t kMelodyOn = 1;
  static constexpr std::uint8_t kMelodyStopped = 2;

  [[nodiscard]] bool has_melody() const { return melody_size(model_) != 0; }
  [[nodiscard]] int period() const { return slow_ ? 4 : 2; }
  [[nodiscard]] std::uint16_t program_mask() const { return model_ == Sm510Model::Sm5a ? 0x7FF : 0xFFF; }

  [[nodiscard]] std::uint8_t fetch() {
    const std::uint8_t byte = rom_[pc_];
    const bool alike = ((pc_ >> 1 ^ pc_) & 1) == 0;
    pc_ = static_cast<std::uint16_t>((pc_ & ~kPlace) | ((pc_ & kPlace) >> 1) | (alike ? 0x20 : 0));
    return byte;
  }
  void go(unsigned upper, unsigned page, unsigned place) {
    pc_ = static_cast<std::uint16_t>((upper << 10 | (page & 0xF) << 6 | (place & kPlace)) & program_mask());
  }
  void push() {
    if (model_ != Sm510Model::Sm5a) { // whose stack has one place
      stack_[1] = stack_[0];
    }
    stack_[0] = pc_;
  }
  void pop() {
    pc_ = static_cast<std::uint16_t>(stack_[0] & program_mask());
    if (model_ != Sm510Model::Sm5a) {
      stack_[0] = stack_[1];
    }
  }

  // ---- the oscillator ----
  void count(int periods) {
    for (int left = periods; left > 0; --left) {
      divider_ = (divider_ + 1) & kDividerMask;
      if (divider_ == 0) {
        second_ = true;
      }
      sound();
      link_.tick();
    }
  }
  void sound() {
    std::uint8_t out = 0;
    if (has_melody()) {
      out = play();
    } else if (model_ == Sm510Model::Sm5a) {
      const unsigned first = sound_bit_ == kDirect ? 1u : (static_cast<unsigned>(divider_) >> sound_bit_) & 1u;
      out = static_cast<std::uint8_t>((first | 0xE) & ~unsigned{r_});
    } else if (sound_bit_ == kDirect) {
      out = r_ & 3;
    } else { // R2 is R1 the other way round
      out = static_cast<std::uint8_t>(r_ & (((divider_ >> sound_bit_) & 1) != 0 ? 1 : 2));
    }
    if (out != outputs_) {
      outputs_ = out;
      link_.write_r(out);
    }
  }
  // The melody: a note's four parts last as many periods as this says, so that its average is in tune.
  [[nodiscard]] std::uint8_t play() {
    static constexpr std::array<std::array<std::uint8_t, 16>, 4> kParts = {{
        {0, 0, 7, 8, 8, 9, 9, 10, 11, 11, 12, 13, 14, 14, 0, 0},
        {0, 0, 8, 8, 9, 9, 10, 11, 11, 12, 13, 13, 14, 15, 0, 0},
        {0, 0, 8, 8, 9, 9, 10, 10, 11, 12, 12, 13, 14, 15, 0, 0},
        {0, 0, 8, 9, 9, 10, 10, 11, 11, 12, 13, 14, 14, 15, 0, 0},
    }};
    const std::uint8_t step = melody_[melody_address_] & 0x3F;
    const std::uint8_t note = step & kNibble;
    std::uint8_t out = 0;
    if (note >= 2 && note <= 13) {
      out = melody_phase_ & melody_flags_ & 1;
      ++melody_count_;
      const int octave = (step & 0x10) != 0 ? 0 : 1;
      if (melody_count_ >= kParts[melody_phase_][note] << octave) {
        melody_count_ = 0;
        melody_phase_ = (melody_phase_ + 1) & 3;
      }
    } else if (note == 1) {
      melody_flags_ |= kMelodyStopped;
    }
    if ((divider_ & kMelodyStep) == 0) {
      const unsigned length = (step & 0x20) != 0 ? 0x1Fu : 0x0Fu;
      melody_steps_ = static_cast<std::uint8_t>((melody_steps_ + 1u) & length);
      if (melody_steps_ == 0) {
        ++melody_address_;
      }
    }
    return out;
  }

  // ---- the memory ----
  [[nodiscard]] std::size_t cell() const {
    const unsigned address = (bm_high_ | static_cast<unsigned>(bm_) << 4 | bl_) & kRamMask;
    if (model_ == Sm510Model::Sm5a) { // five rows of thirteen; those after the last are the last again
      const unsigned row = address >> 4;
      const unsigned column = address & kNibble;
      return (row >= 4 ? 4u : row) << 4 | (column > 0xC ? 0xCu : column);
    }
    return address;
  }
  [[nodiscard]] std::uint8_t load() const { return ram_[cell()]; }
  void store(unsigned value) { ram_[cell()] = static_cast<std::uint8_t>(value & kNibble); }
  [[nodiscard]] static std::uint8_t bit(std::uint8_t opcode) { return static_cast<std::uint8_t>(1u << (opcode & 3)); }

  void next_column() {
    bl_ = (bl_ + 1) & kNibble;
    skip_ = bl_ == (model_ == Sm510Model::Sm5a ? 8 : 0);
  }
  void previous_column() {
    bl_ = (bl_ - 1) & kNibble;
    skip_ = bl_ == kNibble;
  }
  void exchange(std::uint8_t opcode) {
    const std::uint8_t old = accumulator_;
    accumulator_ = load();
    store(old);
    bm_ ^= opcode & 3;
  }
  void load_address(std::uint8_t opcode) {
    const unsigned column = (opcode >> 2) & 3u;
    if (model_ == Sm510Model::Sm5a) {
      bm_ = opcode & 3;
      bl_ = static_cast<std::uint8_t>(column | (column != 0 ? 8u : 0u));
    } else {
      bm_ = static_cast<std::uint8_t>((bm_ & 4) | (opcode & 3));
      bl_ = static_cast<std::uint8_t>(column | (column != 0 ? 0xCu : 0u));
    }
  }

  // The instructions that all four chips have under the same opcodes. False: not one of them.
  bool execute_common(std::uint8_t opcode, std::uint8_t operand) {
    switch (opcode & 0xF0) {
    case 0x20: // LAX: a row of them loads only the first
      if ((previous_ & 0xF0) != 0x20) {
        accumulator_ = opcode & kNibble;
      }
      return true;
    case 0x30: { // ADX
      const unsigned sum = static_cast<unsigned>(accumulator_) + (opcode & kNibble);
      skip_ = (opcode & kNibble) != 10 && sum > kNibble;
      accumulator_ = sum & kNibble;
      return true;
    }
    case 0x40:
      load_address(opcode);
      return true;
    default:
      break;
    }
    switch (opcode & 0xFC) {
    case 0x04: // RM
      store(load() & ~unsigned{bit(opcode)});
      return true;
    case 0x0C: // SM
      store(load() | bit(opcode));
      return true;
    case 0x10: // EXC
      exchange(opcode);
      return true;
    case 0x14: // EXCI
      exchange(opcode);
      next_column();
      return true;
    case 0x18: // LDA
      accumulator_ = load();
      bm_ ^= opcode & 3;
      return true;
    case 0x1C: // EXCD
      exchange(opcode);
      previous_column();
      return true;
    case 0x54: // TMI
      skip_ = (load() & bit(opcode)) != 0;
      return true;
    default:
      break;
    }
    switch (opcode) {
    case 0x08: // ADD
      accumulator_ = (accumulator_ + load()) & kNibble;
      return true;
    case 0x09: { // ADD11
      const unsigned sum = static_cast<unsigned>(accumulator_) + load() + (carry_ ? 1u : 0u);
      carry_ = sum > kNibble;
      skip_ = carry_;
      accumulator_ = sum & kNibble;
      return true;
    }
    case 0x0A: // COMA
      accumulator_ ^= kNibble;
      return true;
    case 0x0B: // EXBLA
      std::swap(accumulator_, bl_);
      return true;
    case 0x51: // TB
      skip_ = link_.read_b();
      return true;
    case 0x52: // TC
      skip_ = !carry_;
      return true;
    case 0x53: // TAM
      skip_ = accumulator_ == load();
      return true;
    case 0x58: // TIS
      skip_ = !second_;
      second_ = false;
      return true;
    case 0x5A: // TA0
      skip_ = accumulator_ == 0;
      return true;
    case 0x5B: // TABL
      skip_ = accumulator_ == bl_;
      return true;
    case 0x5F: // LBL
      bl_ = operand & kNibble;
      bm_ = (operand >> 4) & 7;
      return true;
    case 0x64: // INCB
      next_column();
      return true;
    case 0x65: // IDIV
      divider_ &= model_ == Sm510Model::Sm5a ? kDividerKept : std::uint16_t{0};
      return true;
    case 0x66: // RC
      carry_ = false;
      return true;
    case 0x67: // SC
      carry_ = true;
      return true;
    case 0x6C: // DECB
      previous_column();
      return true;
    case 0x6E: // RTN0
      pop();
      in_call_ = false;
      return true;
    case 0x6F: // RTN1
      pop();
      in_call_ = false;
      skip_ = true;
      return true;
    default:
      return false;
    }
  }

  // ---- the SM510, SM511 and SM512 ----
  int execute_sm51x(std::uint8_t opcode, std::uint8_t operand) {
    int more = 0;
    if (opcode >= 0xC0) { // TM: a call through the table in page 0
      push();
      const std::uint8_t entry = rom_[opcode & kPlace];
      go(entry >> 6, 4, entry);
      more = 1;
    } else if (opcode >= 0x80) { // T
      pc_ = static_cast<std::uint16_t>((pc_ & ~kPlace) | (opcode & kPlace));
    } else if (!execute_common(opcode, operand)) {
      if (model_ == Sm510Model::Sm510) {
        execute_sm510(opcode, operand);
      } else {
        execute_sm511(opcode, operand);
      }
    }
    bm_high_ = opcode == kSbm ? 0x40 : 0; // for the next instruction alone
    return more;
  }
  static constexpr std::uint8_t kSbm = 0x02;

  void jump_long(std::uint8_t opcode, std::uint8_t operand) { go(operand >> 6, opcode & kNibble, operand); }
  void call_long(std::uint8_t opcode, std::uint8_t operand) {
    push();
    go(operand >> 6, opcode & 3, operand);
  }
  void rotate() {
    const bool out = (accumulator_ & 1) != 0;
    accumulator_ = static_cast<std::uint8_t>(accumulator_ >> 1 | (carry_ ? 8 : 0));
    carry_ = out;
  }
  void shift_strobe(unsigned in) { strobes_ = static_cast<std::uint8_t>(strobes_ << 1 | in); }

  // What neither the SM510 nor the later two have under another opcode.
  void execute_sm51x_rest(std::uint8_t opcode) {
    switch (opcode) {
    case 0x03: // ATPL
      pc_ = static_cast<std::uint16_t>((fetched_at_ & ~unsigned{kNibble}) | accumulator_);
      break;
    case 0x59: // ATL
      lcd_l_ = accumulator_;
      break;
    case 0x5D: // CEND
      halted_ = true;
      break;
    case 0x5E: // TAL
      skip_ = link_.read_ba();
      break;
    default: // SBM, and what isn't an instruction
      break;
    }
  }

  void execute_sm510(std::uint8_t opcode, std::uint8_t operand) {
    if ((opcode & 0xF0) == 0x70) {
      if (opcode >= 0x7C) { // TML
        call_long(opcode, operand);
      } else { // TL
        jump_long(opcode, operand);
      }
      return;
    }
    switch (opcode) {
    case 0x01: // ATBP
      display_on_ = accumulator_;
      break;
    case 0x60: // ATFC
      lcd_y_ = accumulator_;
      break;
    case 0x61: // ATR
      r_ = accumulator_;
      break;
    case 0x62: // WR
    case 0x63: // WS
      shift_strobe(opcode & 1);
      link_.write_s(strobes_);
      break;
    case 0x68: // TF1
      skip_ = (divider_ & kSecondHalf) != 0;
      break;
    case 0x69: // TF4
      skip_ = (divider_ & kEighth) != 0;
      break;
    case 0x6A: // KTA
      accumulator_ = link_.read_k() & kNibble;
      break;
    case 0x6B: // ROT
      rotate();
      break;
    case 0x6D: // BDC
      bleeder_off_ = carry_;
      break;
    default:
      execute_sm51x_rest(opcode);
      break;
    }
  }

  void execute_sm511(std::uint8_t opcode, std::uint8_t operand) {
    if ((opcode & 0xF0) == 0x70) { // TL
      jump_long(opcode, operand);
      return;
    }
    if ((opcode & 0xFC) == 0x68) { // TML
      call_long(opcode, operand);
      return;
    }
    switch (opcode) {
    case 0x00: // ROT
      rotate();
      break;
    case 0x01: // DTA
      accumulator_ = (divider_ >> 11) & kNibble;
      break;
    case 0x50: // KTA
      accumulator_ = link_.read_k() & kNibble;
      break;
    case 0x5C: // ATX
      lcd_x_ = accumulator_;
      break;
    case 0x60:
      execute_extended(operand);
      break;
    case 0x61: // PRE
      melody_address_ = operand;
      melody_steps_ = 0;
      break;
    case 0x62: // WR
    case 0x63: // WS
      shift_strobe(opcode & 1);
      break;
    case 0x6D: // PTW
      link_.write_s(strobes_);
      break;
    default:
      execute_sm51x_rest(opcode);
      break;
    }
  }
  void execute_extended(std::uint8_t operand) {
    switch (operand) {
    case 0x30: // RME
      melody_flags_ &= static_cast<std::uint8_t>(~kMelodyOn);
      break;
    case 0x31: // SME
      melody_flags_ |= kMelodyOn;
      break;
    case 0x32: // TMEL
      skip_ = (melody_flags_ & kMelodyStopped) != 0;
      melody_flags_ &= static_cast<std::uint8_t>(~kMelodyStopped);
      break;
    case 0x33: // ATFC
      lcd_y_ = accumulator_;
      break;
    case 0x34: // BDC
      bleeder_off_ = carry_;
      break;
    case 0x35: // ATBP
      display_on_ = accumulator_;
      break;
    case 0x36: // the instructions' speed, whose mnemonics aren't known: 16 kHz, and 8 kHz
      slow_ = false;
      break;
    case 0x37:
      slow_ = true;
      break;
    default:
      break;
    }
  }

  // ---- the SM5A ----
  int execute_sm5a(std::uint8_t opcode, std::uint8_t operand) {
    if (opcode >= 0xC0) {
      call_sm5a(opcode);
    } else if (opcode >= 0x80) { // TR, which is a long jump outside a subroutine
      if (in_call_) {
        pc_ = static_cast<std::uint16_t>((pc_ & ~kPlace) | (opcode & kPlace));
      } else {
        go(upper_, stack_page(), opcode);
      }
    } else if ((opcode & 0xF0) == 0x70) { // SSR
      stack_[0] = static_cast<std::uint16_t>((stack_[0] & ~0x3C0u) | (opcode & kNibble) << 6);
    } else if (!execute_common(opcode, operand)) {
      execute_sm5a_rest(opcode, operand);
    }
    return 0;
  }
  [[nodiscard]] unsigned stack_page() const { return (stack_[0] >> 6) & 0xFu; }
  // TRS
  void call_sm5a(std::uint8_t opcode) {
    if (in_call_) {
      pc_ = static_cast<std::uint16_t>((pc_ & ~0xFFu) | ((opcode << 2) & 0xC0) | (opcode & kNibble));
      return;
    }
    in_call_ = true;
    const unsigned page = stack_page();
    push();
    if ((previous_ & 0xF0) == 0x70) { // straight after SSR, whose page it then takes
      go(upper_, page, opcode);
    } else {
      go(1, 0, opcode);
    }
  }

  void execute_sm5a_rest(std::uint8_t opcode, std::uint8_t operand) {
    constexpr std::size_t kLast = kOutputs - 1;
    switch (opcode) {
    case 0x01: // ATR
      r_ = accumulator_;
      break;
    case 0x02: // SBM
      bm_ |= 4;
      break;
    case 0x03: // ATBP
      display_on_ = accumulator_;
      break;
    case 0x50: // TAL
      skip_ = link_.read_ba();
      break;
    case 0x59: // PTW
      shown_[kLast] = shifting_[kLast];
      shown_[kLast - 1] = shifting_[kLast - 1];
      break;
    case 0x5C: // TW
      shown_ = shifting_;
      break;
    case 0x5D: // DTW
      shift_in(digit());
      break;
    case 0x5E:
      if (operand == 0x00) { // CEND
        halted_ = true;
      } else if (operand == 0x04) { // DTA
        accumulator_ = (divider_ >> 11) & kNibble;
      }
      break;
    case 0x60: // COMCN
      display_on_ ^= 8;
      break;
    case 0x61: // PDTW
      shifting_[kLast - 1] = shifting_[kLast];
      shifting_[kLast] = digit();
      break;
    case 0x62: // WR
      shift_in(accumulator_ & 7);
      break;
    case 0x63: // WS
      shift_in(accumulator_ | 8);
      break;
    case 0x68: // RMF
      digit_flag_ = 0;
      accumulator_ = 0;
      break;
    case 0x69: // SMF
      digit_flag_ = 1;
      break;
    case 0x6A: // KTA
      accumulator_ = link_.read_k() & kNibble;
      break;
    case 0x6B: // RBM
      bm_ &= 3;
      break;
    case 0x6D: // COMCB
      upper_ ^= 1;
      break;
    default: // SKIP, and what isn't an instruction
      break;
    }
  }
  void shift_in(unsigned segments) {
    for (std::size_t output = 0; output + 1 < kOutputs; ++output) {
      shifting_[output] = shifting_[output + 1];
    }
    shifting_[kOutputs - 1] = static_cast<std::uint8_t>(segments & kNibble);
  }
  // Half of a digit's segments, from the accumulator. The display flags' top bit chooses the half.
  [[nodiscard]] std::uint8_t digit() const {
    static constexpr std::array<std::uint8_t, 32> kHalves = {0xE, 0x0, 0xC, 0x8, 0x2, 0xA, 0xE, 0x2, 0xE, 0xA, 0x0,
                                                             0x0, 0x2, 0xA, 0x2, 0x2, 0xB, 0x9, 0x7, 0xF, 0xD, 0xE,
                                                             0xE, 0xB, 0xF, 0xF, 0x4, 0x0, 0xD, 0xE, 0x4, 0x0};
    const bool second_half = (display_on_ & 8) != 0;
    return static_cast<std::uint8_t>(kHalves[(second_half ? 16u : 0u) + accumulator_] |
                                     (second_half ? 0u : unsigned{digit_flag_}));
  }

  Link& link_;
  Sm510Model model_;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> melody_;
  int sound_bit_;

  std::array<std::uint8_t, 128> ram_{};
  std::uint16_t pc_ = 0;
  std::uint16_t fetched_at_ = 0; // within an instruction only
  std::array<std::uint16_t, 2> stack_{};
  std::uint8_t previous_ = 0; // the opcode before
  std::uint8_t accumulator_ = 0;
  std::uint8_t bl_ = 0; // the RAM's address: the column and the row
  std::uint8_t bm_ = 0;
  std::uint8_t bm_high_ = 0;
  bool carry_ = false;
  bool skip_ = false;
  bool halted_ = false;
  bool slow_ = false;
  std::uint8_t strobes_ = 0; // W
  std::uint8_t r_ = 0;
  std::uint8_t outputs_ = 0; // as R was last told
  std::uint16_t divider_ = 0;
  bool second_ = false;         // the flag gamma, or 1S
  std::uint8_t display_on_ = 0; // BP, whose lowest bit it is
  bool bleeder_off_ = false;
  std::uint8_t lcd_l_ = 0;
  std::uint8_t lcd_x_ = 0;
  std::uint8_t lcd_y_ = 0;
  std::array<std::uint8_t, kOutputs> shifting_{}; // W'
  std::array<std::uint8_t, kOutputs> shown_{};    // W
  std::uint8_t digit_flag_ = 0;                   // m'
  std::uint8_t upper_ = 0;                        // CB
  bool in_call_ = false;
  std::uint8_t melody_flags_ = 0;
  std::uint8_t melody_steps_ = 0;
  std::uint8_t melody_count_ = 0;
  std::uint8_t melody_phase_ = 0;
  std::uint8_t melody_address_ = 0;
};

} // namespace vitrine::devices
