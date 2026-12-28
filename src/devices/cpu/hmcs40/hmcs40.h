// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:hap
// Derived from: MAME @ db241df3f0 src/devices/cpu/hmcs40/ (hmcs40.cpp, hmcs40op.cpp)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Written anew as one C++ class template over
// the machine's pins (no virtual calls), a whole instruction at a time; the program is a table of words; savestates go
// in Vitrine's archive.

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

// The HMCS43, 44A, 45A, 46C and 47A. The later letters of a part's name (HD38800, HD44801) say only how it is made; the
// PMOS parts, of which the games are, read a port as high where the program or the machine makes it so, and the CMOS
// parts as low.
enum class Hmcs40Model { Hmcs43, Hmcs44, Hmcs45, Hmcs46, Hmcs47 };

// Hitachi's four-bit processors of the HMCS40 family, with instructions of ten bits.
//
// An instruction takes a machine cycle of four periods of the oscillator, and the pattern instruction P two. The low
// six bits of the program counter are a shift register with feedback, so that instructions which follow each other lie
// scattered over their page of 64.
//
// Link is the machine around the chip, called directly (no virtual dispatch):
//
//   void instruction_start(std::uint16_t address);   // before each opcode's fetch
//   std::uint8_t read_r(int port);                   // what the machine puts on a port R0 to R7
//   std::uint16_t read_d();                          // and on the pins D0 to D15
//   void write_r(int port, std::uint8_t lines);
//   void write_d(std::uint16_t lines);
//   void tick();                                     // a machine cycle goes by
template <class Link>
class Hmcs40 {
public:
  static constexpr int kPeriods = 4; // of the oscillator, to a machine cycle

  // `rom` is a file as it is known: words of ten bits, the low byte first. The user's program is its first half, or
  // all of it on the HMCS46 and 47. After it in the file comes what there is of patterns in the second half.
  Hmcs40(Link& link, Hmcs40Model model, bool cmos, std::span<const std::uint8_t> rom)
      : link_(link), model_(model), rest_(cmos ? std::uint16_t{0xFFFF} : std::uint16_t{0}), rom_(kWords) {
    if (rom.size() != rom_size(model)) {
      throw std::runtime_error("The program for this chip has the wrong size.");
    }
    const std::size_t user = has_banks() ? kWords : pc_mask() + std::size_t{1};
    const std::size_t patterns = small_ram() ? 0x780 : 0xF40; // page 30, or pages 61 and 62
    for (std::size_t at = 0; at + 1 < rom.size(); at += 2) {
      const std::size_t word = at / 2;
      rom_[word < user ? word : patterns + word - user] =
          static_cast<std::uint16_t>((rom[at] | rom[at + 1] << 8) & 0x3FF);
    }
  }

  [[nodiscard]] static constexpr std::size_t rom_size(Hmcs40Model model) {
    switch (model) {
    case Hmcs40Model::Hmcs43:
      return 0x880;
    case Hmcs40Model::Hmcs44:
    case Hmcs40Model::Hmcs45:
      return 0x1100;
    default:
      return 0x2000;
    }
  }

  // The battery goes in.
  void power_on() {
    ram_.fill(0);
    stack_ = {};
    a_ = b_ = x_ = spx_ = y_ = spy_ = 0;
    status_ = true;
    carry_ = false;
    timer_ = prescaler_ = 0;
    upper_ = 0;
    pins_ = {};
    reset();
  }
  void reset() {
    pc_ = pc_mask();
    page_waits_ = 0;
    hold_interrupts_ = false;
    counts_pin_ = enabled_ = false;
    pin_asks_ = timer_asks_ = false;
    pin_masked_ = {true, true};
    timer_masked_ = true;
    d_ = rest_;
    link_.write_d(d_);
    for (int port = 0; port < kPorts; ++port) {
      put_r(port, rest_ & 0xFu);
    }
    if (has_banks()) {
      r_[7] |= 1;
    }
  }

  // Carries out an instruction, after an interrupt that waits.
  void step() {
    if (page_waits_ != 0 && --page_waits_ == 0) { // LPU's page counts from the instruction after the next
      pc_ = static_cast<std::uint16_t>((upper_ << 6 | (pc_ & 0x3F)) & pc_mask());
    }
    if (enabled_ && (pin_asks_ || timer_asks_) && !hold_interrupts_) {
      interrupt();
    }
    hold_interrupts_ = false;
    fetched_at_ = pc_;
    link_.instruction_start(pc_);
    const std::uint16_t opcode = rom_[pc_];
    pc_ = following(pc_);
    cycle();
    execute(opcode);
  }

  // The pins INT0 and INT1. A rising edge asks for an interrupt; INT1 can count the timer on.
  void set_interrupt(std::size_t pin, bool high) {
    if (high && !pins_[pin]) {
      if (!pin_masked_[pin]) {
        pin_asks_ = true;
        pin_masked_[pin] = true;
      }
      if (counts_pin_ && pin == 1) {
        count();
      }
    }
    pins_[pin] = high;
  }

  // ---- for the debugger ----
  [[nodiscard]] static constexpr std::uint16_t following(std::uint16_t address) {
    const unsigned low = address & 0x3Fu;
    bool in = ((low << 1 ^ low) & 0x20) == 0;
    if (low == 0x1F) {
      in = true;
    } else if (low == 0x3F) {
      in = false;
    }
    return static_cast<std::uint16_t>((address & ~0x3Fu) | ((low << 1 | (in ? 1u : 0u)) & 0x3Fu));
  }
  [[nodiscard]] std::size_t program_words() const { return static_cast<std::size_t>(pc_mask()) + 1; }
  [[nodiscard]] std::uint16_t opcode(std::uint16_t address) const { return rom_[address % kWords]; }
  [[nodiscard]] std::uint16_t next_address() const {
    return page_waits_ == 1 ? static_cast<std::uint16_t>((upper_ << 6 | (pc_ & 0x3F)) & pc_mask()) : pc_;
  }
  void set_next_address(std::uint16_t address) {
    pc_ = address & pc_mask();
    page_waits_ = 0;
  }
  [[nodiscard]] std::uint16_t fetched_at() const { return fetched_at_; }
  [[nodiscard]] std::uint8_t a() const { return a_; }
  [[nodiscard]] std::uint8_t b() const { return b_; }
  [[nodiscard]] std::uint8_t x() const { return x_; }
  [[nodiscard]] std::uint8_t y() const { return y_; }
  [[nodiscard]] std::uint8_t spx() const { return spx_; }
  [[nodiscard]] std::uint8_t spy() const { return spy_; }
  [[nodiscard]] std::uint8_t timer() const { return timer_; }
  [[nodiscard]] bool carry() const { return carry_; }
  [[nodiscard]] bool status() const { return status_; }
  void set_a(std::uint8_t value) { a_ = value & 0xF; }
  void set_b(std::uint8_t value) { b_ = value & 0xF; }
  void set_carry(bool carry) { carry_ = carry; }
  // A nibble to a byte. The files that a smaller chip doesn't have stay empty.
  [[nodiscard]] std::span<std::uint8_t> ram() { return std::span(ram_).first(small_ram() ? 0x80 : 0x100); }

  void sync_state(emu::StateArchive& archive) {
    archive.section("hmcs40", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("stack", std::span(stack_));
      archive.sync("pc", pc_);
      archive.sync("fetched_at", fetched_at_);
      archive.sync("upper", upper_);
      archive.sync("page_waits", page_waits_);
      archive.sync("a", a_);
      archive.sync("b", b_);
      archive.sync("x", x_);
      archive.sync("y", y_);
      archive.sync("spx", spx_);
      archive.sync("spy", spy_);
      archive.sync("status", status_);
      archive.sync("carry", carry_);
      archive.sync("timer", timer_);
      archive.sync("prescaler", prescaler_);
      archive.sync("counts_pin", counts_pin_);
      archive.sync("enabled", enabled_);
      archive.sync("hold_interrupts", hold_interrupts_);
      archive.sync("pin_asks", pin_asks_);
      archive.sync("timer_asks", timer_asks_);
      archive.sync("timer_masked", timer_masked_);
      archive.sync("int0", pins_[0]);
      archive.sync("int1", pins_[1]);
      archive.sync("int0_masked", pin_masked_[0]);
      archive.sync("int1_masked", pin_masked_[1]);
      archive.sync_array("r", std::span(r_));
      archive.sync("d", d_);
    });
  }

private:
  static constexpr std::size_t kWords = 0x1000;
  static constexpr int kPorts = 8;

  [[nodiscard]] bool has_banks() const { return model_ == Hmcs40Model::Hmcs46 || model_ == Hmcs40Model::Hmcs47; }
  [[nodiscard]] bool small_ram() const { return model_ == Hmcs40Model::Hmcs43; }
  [[nodiscard]] std::uint16_t pc_mask() const { return has_banks() ? 0xFFF : small_ram() ? 0x3FF : 0x7FF; }
  [[nodiscard]] std::uint16_t rom_mask() const { return small_ram() ? 0x7FF : 0xFFF; }

  // An immediate operand has its bits the other way round.
  [[nodiscard]] static constexpr std::uint8_t reversed(unsigned nibble) {
    return static_cast<std::uint8_t>((nibble & 1) << 3 | (nibble & 2) << 1 | (nibble & 4) >> 1 | (nibble & 8) >> 3);
  }

  // ---- time ----
  void cycle() {
    prescaler_ = (prescaler_ + 1) & 0x3F;
    if (prescaler_ == 0 && !counts_pin_) {
      count();
    }
    link_.tick();
  }
  void count() {
    timer_ = (timer_ + 1) & 0xF;
    if (timer_ == 0 && !timer_masked_) {
      timer_asks_ = true;
      timer_masked_ = true;
    }
  }
  void interrupt() {
    push();
    enabled_ = false;
    pc_ = pin_asks_ ? 0x7F : 0x3F; // the pins come first
    (pin_asks_ ? pin_asks_ : timer_asks_) = false;
    cycle();
  }

  // ---- the stack ----
  void push() {
    for (std::size_t at = stack_.size() - 1; at > 0; --at) {
      stack_[at] = stack_[at - 1];
    }
    stack_[0] = pc_;
  }
  void pop() {
    pc_ = stack_[0];
    for (std::size_t at = 0; at + 1 < stack_depth(); ++at) {
      stack_[at] = stack_[at + 1];
    }
  }
  [[nodiscard]] std::size_t stack_depth() const { return small_ram() ? 3 : 4; }

  // ---- the memory ----
  // The smaller chips have only the first files; what is above them is one file, or two, again and again.
  [[nodiscard]] std::size_t cell(unsigned file, unsigned place) const {
    unsigned address = file << 4 | place;
    if (small_ram()) {
      address &= 0x7F;
      return (address & 0x40) != 0 ? address & 0x4F : address;
    }
    if (!has_banks() && (address & 0x80) != 0) {
      address &= 0xCF;
    }
    return address;
  }
  [[nodiscard]] std::uint8_t load() const { return ram_[cell(x_, y_)]; }
  void store(unsigned value) { ram_[cell(x_, y_)] = static_cast<std::uint8_t>(value & 0xF); }
  [[nodiscard]] std::size_t memory_register(unsigned number) const {
    if (small_ram()) {
      return cell(number < 4 ? number : 4, number);
    }
    return cell(0xF, number);
  }

  // ---- the pins ----
  // R0 of the HMCS43 is only an input, and each chip lacks some of the later ports.
  [[nodiscard]] bool holds(int port) const {
    switch (model_) {
    case Hmcs40Model::Hmcs43:
      return port >= 1 && port <= 3;
    case Hmcs40Model::Hmcs44:
      return port <= 5;
    case Hmcs40Model::Hmcs45:
      return port <= 6;
    case Hmcs40Model::Hmcs46:
      return port != 6;
    default:
      return true;
    }
  }
  void put_r(int port, unsigned value) {
    if (holds(port)) {
      const auto lines = static_cast<std::uint8_t>(value & 0xF);
      r_[static_cast<std::size_t>(port)] = lines;
      link_.write_r(port, lines);
    }
  }
  [[nodiscard]] std::uint8_t take_r(int port) {
    const std::uint8_t held = r_[static_cast<std::size_t>(port)];
    const std::uint8_t outside = link_.read_r(port);
    return static_cast<std::uint8_t>((rest_ != 0 ? outside & held : outside | held) & 0xF);
  }
  void put_d(unsigned pin, bool high) {
    const unsigned mask = 1u << pin;
    d_ = static_cast<std::uint16_t>(high ? d_ | mask : d_ & ~mask);
    link_.write_d(d_);
  }
  [[nodiscard]] bool take_d(unsigned pin) {
    const std::uint16_t outside = link_.read_d();
    return ((rest_ != 0 ? outside & d_ : outside | d_) >> pin & 1) != 0;
  }

  // ---- the instructions ----
  void exchange_pointers(unsigned which) {
    if ((which & 1) != 0) {
      std::swap(x_, spx_);
    }
    if ((which & 2) != 0) {
      std::swap(y_, spy_);
    }
  }
  void next_y() {
    y_ = (y_ + 1) & 0xF;
    status_ = y_ != 0;
  }
  void previous_y() {
    y_ = (y_ - 1) & 0xF;
    status_ = y_ != 0xF;
  }
  void add(unsigned value) {
    const unsigned sum = a_ + value;
    a_ = sum & 0xF;
    status_ = sum > 0xF;
  }
  // The address of a table's entry: of a branch, or of a pattern.
  [[nodiscard]] unsigned table(unsigned page) const {
    return static_cast<unsigned>(a_) | static_cast<unsigned>(b_) << 4 | (carry_ ? 0x100u : 0u) | (page & 7) << 9 |
           (pc_ & ~0x3Fu);
  }
  void pattern(unsigned page) {
    cycle();
    const unsigned data = rom_[table(page) & rom_mask()];
    if ((data & 0x100) != 0) {
      a_ = reversed(data & 0xF);
      b_ = data >> 4 & 0xF;
    }
    if ((data & 0x200) != 0) {
      put_r(2, reversed(data >> 4 & 0xF));
      put_r(3, reversed(data & 0xF));
    }
  }

  void execute(std::uint16_t opcode) {
    const std::uint8_t immediate = reversed(opcode & 0xFu);
    switch (opcode & 0x3F0) {
    case 0x1C0:
    case 0x1D0:
    case 0x1E0:
    case 0x1F0: // BR
      if (status_) {
        pc_ = static_cast<std::uint16_t>((pc_ & ~0x3Fu) | (opcode & 0x3Fu));
      }
      status_ = true;
      return;
    case 0x3C0:
    case 0x3D0:
    case 0x3E0:
    case 0x3F0: // CAL
      if (status_) {
        hold_interrupts_ = true;
        push();
        pc_ = opcode & 0x3F;
      }
      status_ = true;
      return;
    case 0x340:
    case 0x350: // LPU
      if (status_) {
        hold_interrupts_ = true;
        page_waits_ = 2;
        upper_ = opcode & 0x1F;
        if (has_banks() && (r_[7] & 1) == 0) {
          upper_ |= 0x20;
        }
      }
      return;
    case 0x010: // LMIIY
      store(immediate);
      next_y();
      return;
    case 0x070: // LAI
      a_ = immediate;
      return;
    case 0x080: // AI
      add(immediate);
      return;
    case 0x0F0: // XAMR
      std::swap(a_, ram_[memory_register(opcode & 0xF)]);
      return;
    case 0x140: // LXI
      x_ = immediate;
      return;
    case 0x150: // LYI
      y_ = immediate;
      return;
    case 0x160: // LBI
      b_ = immediate;
      return;
    case 0x170: // LTI
      timer_ = immediate;
      prescaler_ = 0;
      return;
    case 0x210: // MNEI
      status_ = load() != immediate;
      return;
    case 0x270: // ALEI
      status_ = a_ <= immediate;
      return;
    case 0x280: // YNEI
      status_ = y_ != immediate;
      return;
    default:
      execute_by_eights(opcode);
      return;
    }
  }

  void execute_by_eights(std::uint16_t opcode) {
    const int port = opcode & 7;
    switch (opcode & 0x3F8) {
    case 0x0C0: // LAR
      a_ = take_r(port);
      return;
    case 0x0E0: // LBR
      b_ = take_r(port);
      return;
    case 0x2C0: // LRA
      put_r(port, a_);
      return;
    case 0x2E0: // LRB
      put_r(port, b_);
      return;
    case 0x360: // TBR
      pc_ = static_cast<std::uint16_t>(table(opcode) & pc_mask());
      return;
    case 0x368: // P
      pattern(opcode);
      return;
    default:
      break;
    }
    const unsigned which = opcode & 3u;
    switch (opcode & 0x3FC) {
    case 0x000: // XSP, and NOP
      exchange_pointers(which);
      return;
    case 0x004: // SEM
      store(load() | 1u << which);
      return;
    case 0x008: // LAM
      a_ = load();
      exchange_pointers(which);
      return;
    case 0x020: // LBM
      b_ = load();
      exchange_pointers(which);
      return;
    case 0x0D0: // SEDD
      put_d(which, true);
      return;
    case 0x200: // TM
      status_ = (load() >> which & 1) != 0;
      return;
    case 0x204: // REM
      store(load() & ~(1u << which));
      return;
    case 0x208: // XMA
      std::swap(a_, ram_[cell(x_, y_)]);
      exchange_pointers(which);
      return;
    case 0x220: // XMB
      std::swap(b_, ram_[cell(x_, y_)]);
      exchange_pointers(which);
      return;
    case 0x2D0: // REDD
      put_d(which, false);
      return;
    default:
      execute_single(opcode);
      return;
    }
  }

  void execute_single(std::uint16_t opcode) {
    switch (opcode) {
    case 0x024: // BLEM
      status_ = b_ <= load();
      return;
    case 0x030: // AMC
      add(load() + (carry_ ? 1u : 0u));
      carry_ = status_;
      return;
    case 0x034: // AM
      add(load());
      return;
    case 0x03C: // LTA
      timer_ = a_;
      prescaler_ = 0;
      return;
    case 0x040: // LXA
      x_ = a_;
      return;
    case 0x045: // DAS
      if (!carry_ || a_ > 9) {
        a_ = (a_ + 10) & 0xF;
        carry_ = false;
      }
      return;
    case 0x046: // DAA
      if (carry_ || a_ > 9) {
        a_ = (a_ + 6) & 0xF;
        carry_ = true;
      }
      return;
    case 0x04C: // REC
      carry_ = false;
      return;
    case 0x04F: // SEC
      carry_ = true;
      return;
    case 0x050: // LYA
      y_ = a_;
      return;
    case 0x054: // IY
      next_y();
      return;
    case 0x058: // AYY
      status_ = y_ + a_ > 0xF;
      y_ = (y_ + a_) & 0xF;
      return;
    case 0x060: // LBA
      b_ = a_;
      return;
    case 0x064: // IB
      b_ = (b_ + 1) & 0xF;
      status_ = b_ != 0;
      return;
    case 0x090: // SED
      put_d(y_, true);
      return;
    case 0x094: // TD
      status_ = take_d(y_);
      return;
    case 0x0A0: // SEIF1
      pin_masked_[1] = true;
      return;
    case 0x0A1: // SECF
      counts_pin_ = true;
      return;
    case 0x0A2: // SEIF0
      pin_masked_[0] = true;
      return;
    case 0x0A4: // SEIE
      enabled_ = true;
      return;
    case 0x0A5: // SETF
      timer_masked_ = true;
      return;
    case 0x110:
    case 0x111: // LMAIY
      store(a_);
      next_y();
      exchange_pointers(opcode & 1u);
      return;
    case 0x114:
    case 0x115: // LMADY
      store(a_);
      previous_y();
      exchange_pointers(opcode & 1u);
      return;
    case 0x118: // LAY
      a_ = y_;
      return;
    case 0x120: // OR
      a_ |= b_;
      return;
    case 0x124: // ANEM
      status_ = a_ != load();
      return;
    case 0x1A0: // TIF1
      status_ = pin_masked_[1];
      return;
    case 0x1A1: // TI1
      status_ = pins_[1];
      return;
    case 0x1A2: // TIF0
      status_ = pin_masked_[0];
      return;
    case 0x1A3: // TI0
      status_ = pins_[0];
      return;
    case 0x1A5: // TTF
      status_ = timer_masked_;
      return;
    case 0x224: { // ROTR
      const bool out = (a_ & 1) != 0;
      a_ = static_cast<std::uint8_t>(a_ >> 1 | (carry_ ? 8 : 0));
      carry_ = out;
      return;
    }
    case 0x225: { // ROTL
      const bool out = (a_ & 8) != 0;
      a_ = static_cast<std::uint8_t>((a_ << 1 & 0xF) | (carry_ ? 1 : 0));
      carry_ = out;
      return;
    }
    case 0x230: { // SMC
      const int left = load() - a_ - (carry_ ? 0 : 1);
      a_ = static_cast<std::uint8_t>(left & 0xF);
      carry_ = status_ = left >= 0;
      return;
    }
    case 0x234: // ALEM
      status_ = a_ <= load();
      return;
    case 0x23C: // LAT
      a_ = timer_;
      return;
    case 0x240: // LASPX
      a_ = spx_;
      return;
    case 0x244: // NEGA
      a_ = static_cast<std::uint8_t>(-a_ & 0xF);
      return;
    case 0x24F: // TC
      status_ = carry_;
      return;
    case 0x250: // LASPY
      a_ = spy_;
      return;
    case 0x254: // DY
      previous_y();
      return;
    case 0x258: // SYY
      status_ = y_ >= a_;
      y_ = (y_ - a_) & 0xF;
      return;
    case 0x260: // LAB
      a_ = b_;
      return;
    case 0x267: // DB
      b_ = (b_ - 1) & 0xF;
      status_ = b_ != 0xF;
      return;
    case 0x290: // RED
      put_d(y_, false);
      return;
    case 0x2A0: // REIF1
      pin_masked_[1] = false;
      return;
    case 0x2A1: // RECF
      counts_pin_ = false;
      return;
    case 0x2A2: // REIF0
      pin_masked_[0] = false;
      return;
    case 0x2A4: // REIE
      enabled_ = false;
      return;
    case 0x2A5: // RETF
      timer_masked_ = false;
      return;
    case 0x320: // COMB
      b_ ^= 0xF;
      return;
    case 0x324: // BNEM
      status_ = b_ != load();
      return;
    case 0x3A4: // RTNI
      enabled_ = true;
      pop();
      return;
    case 0x3A7: // RTN
      pop();
      return;
    default: // nothing known
      return;
    }
  }

  Link& link_;
  Hmcs40Model model_;
  std::uint16_t rest_; // what the pins are at rest
  std::vector<std::uint16_t> rom_;
  std::array<std::uint8_t, 0x100> ram_{};
  std::array<std::uint16_t, 4> stack_{};
  std::uint16_t pc_ = 0;
  std::uint16_t fetched_at_ = 0;
  std::uint8_t upper_ = 0;      // LPU's page
  std::uint8_t page_waits_ = 0; // instructions until it counts
  std::uint8_t a_ = 0;
  std::uint8_t b_ = 0;
  std::uint8_t x_ = 0;
  std::uint8_t y_ = 0;
  std::uint8_t spx_ = 0;
  std::uint8_t spy_ = 0;
  bool status_ = true;
  bool carry_ = false;
  std::uint8_t timer_ = 0;
  std::uint8_t prescaler_ = 0;
  bool counts_pin_ = false; // CF: the timer counts INT1's edges, not the cycles
  bool enabled_ = false;    // I/E
  bool hold_interrupts_ = false;
  bool pin_asks_ = false;
  bool timer_asks_ = false;
  bool timer_masked_ = true; // TF
  std::array<bool, 2> pins_{};
  std::array<bool, 2> pin_masked_{true, true}; // IF0 and IF1
  std::array<std::uint8_t, kPorts> r_{};
  std::uint16_t d_ = 0;
};

} // namespace vitrine::devices
