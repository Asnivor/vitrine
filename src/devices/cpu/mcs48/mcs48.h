// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Intel's MCS-48 microcontrollers (the 8048 and 8049, their ROM-less 8035/8039, the 8748/8749): Vitrine's own,
// written from Intel's "MCS-48 Family of Single Chip Microcomputers User's Manual" (1980): the instruction set and
// its cycle counts, the register banks and the stack in the internal RAM, the timer/event counter with its
// prescaler, the external and timer interrupts, the quasi-bidirectional ports. A keyboard controller in many
// machines (the Amstrad PCW's keyboard is an 8048).
//
// Each step() runs one instruction (or takes an interrupt) and returns the machine cycles it took (1 or 2; one
// machine cycle is 15 clock periods). The UPI-41 (the 8041 and 8741, the Amstrad PCW's printer controller) is the
// same core with a host interface in place of the bus (Intel's "UPI-41A/41AH/42/42AH User's Manual"): the data bus
// buffer in and out (DBB, IBF and OBF), the status register (STS: OBF, IBF, F0, F1 and four bits of its own), F1 set
// from the host's A0 on a write, OUT DBB,A, IN A,DBB, MOV STS,A, JOBF, JNIBF, EN DMA, EN FLAGS, and the IBF
// interrupt in place of /INT. The 8243 port expander's instructions (MOVD, ORLD, ANLD) put their code and data on P2's low
// half with the PROG strobe for a Link that has prog(); for one without it they read 0 and write nowhere.
//
// The 8021, with fewer pins and instructions, is there too: its port 0 is what bus_in and bus_out reach.
//
// Link is the machine's wiring, called directly (no virtual dispatch):
//   std::uint8_t port_in(int port);            // P1 (1) or P2 (2): the pins as the outside world drives them
//   void port_out(int port, std::uint8_t v);   // the port's latch changed (or was rewritten)
//   std::uint8_t bus_in();                     // INS A,BUS and MOVX (with /RD)
//   void bus_out(std::uint8_t v);              // OUTL BUS,A and MOVX (with /WR)
//   bool t0();  bool t1();                     // the test inputs' levels
//   bool irq();                                // the /INT pin is low (asserted)
//   void prog(bool level);                     // optional: the PROG pin, low while an expander's data is on P2
//   std::uint8_t external_in(std::uint8_t a);  // optional: MOVX with the address that R0 or R1 latched, for a
//   void external_out(std::uint8_t a, std::uint8_t v);  // board that decodes it; without them MOVX is bus_in/bus_out
//   bool irq_sampled();                        // optional: /INT as the last instruction's last cycle found it, by which
//                                              // the interrupt is taken; without it, irq() as the next one starts
// (A UPI-41 calls neither bus function nor irq().)
template <class Link>
class Mcs48 {
public:
  enum class Variant { I8048, Upi41, I8021 };

  Mcs48(Link link, std::span<const std::uint8_t> rom, int ram_bytes = 64, Variant variant = Variant::I8048)
      : link_(link), rom_(rom), upi_(variant == Variant::Upi41), small_(variant == Variant::I8021) {
    ram_.assign(static_cast<std::size_t>(ram_bytes), 0);
    rom_mask_ = rom.empty() ? 0 : static_cast<std::uint16_t>(rom.size() - 1);
  }

  // MOV A,T reads the timer at the end of its cycle, so that it can see the 0 of an overflow before the interrupt is
  // taken. Off: at the start. The Kaypro's keyboard waits for any value but FF, and the interrupt's routine lasts for
  // all of the FE.
  void set_timer_read_late(bool on) { timer_read_late_ = on; }

  void set_rom(std::span<const std::uint8_t> rom) {
    rom_ = rom;
    rom_mask_ = rom.empty() ? 0 : static_cast<std::uint16_t>(rom.size() - 1);
  }

  // /RESET: PC 0, PSW 0 (bank 0, SP 0), the timer stopped, interrupts disabled, both ports and the bus high.
  void reset() {
    pc_ = 0;
    psw_ = 0;
    a11_ = a11_pending_ = false;
    f1_ = false;
    int_enabled_ = tcnti_enabled_ = false;
    in_irq_ = false;
    timer_running_ = counter_running_ = false;
    timer_flag_ = timer_irq_ = false;
    prescaler_ = 0;
    obf_ = ibf_ = ibf_irq_ = false;
    sts_ = 0;
    flags_enabled_ = false;
    p1_ = p2_ = 0xFF;
    link_.port_out(1, p1_);
    link_.port_out(2, p2_);
    if (small_) {
      bus_ = 0xFF; // port 0
      link_.bus_out(bus_);
    }
  }

  // One instruction (or an interrupt's call); the machine cycles it took.
  int step() {
    // interrupts are taken between instructions: the external one first, then the timer's
    if (!in_irq_) {
      if (upi_ ? int_enabled_ && ibf_irq_ : int_enabled_ && interrupt_pin()) {
        ibf_irq_ = false;
        return take_interrupt(3);
      }
      if (timer_irq_) {
        timer_irq_ = false;
        return take_interrupt(7);
      }
    }
    const std::uint8_t op = fetch();
    if (op == kMoveTimer && timer_read_late_) {
      clock_timer(1);
      a_ = timer_;
      return 1;
    }
    const int cycles = execute(op);
    clock_timer(cycles);
    return cycles;
  }

  // ---- inspection ----
  [[nodiscard]] std::uint16_t pc() const { return pc_; }
  [[nodiscard]] std::uint8_t a() const { return a_; }
  [[nodiscard]] std::uint8_t psw() const { return static_cast<std::uint8_t>(psw_ | 0x08); }
  [[nodiscard]] std::uint8_t timer() const { return timer_; }
  [[nodiscard]] std::uint8_t p1() const { return p1_; }
  [[nodiscard]] std::uint8_t p2() const { return p2_; }
  [[nodiscard]] std::span<const std::uint8_t> ram() const { return ram_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::uint8_t reg(int r) const { return ram_[reg_addr(r)]; }
  void set_pc(std::uint16_t pc) { pc_ = pc & 0xFFF; }

  // ---- the UPI-41's host interface: A0 low the data bus buffer, high the status (reads) or a command (writes) ----
  std::uint8_t host_read(bool a0) {
    if (a0) {
      return status();
    }
    obf_ = false;
    return dbb_out_;
  }
  void host_write(bool a0, std::uint8_t v) {
    dbb_in_ = v;
    ibf_ = true;
    ibf_irq_ = true;
    f1_ = a0;
  }
  [[nodiscard]] std::uint8_t status() const {
    return static_cast<std::uint8_t>((sts_ & 0xF0) | (f1_ ? 0x08 : 0) | ((psw_ & kF0) ? 0x04 : 0) | (ibf_ ? 0x02 : 0) |
                                     (obf_ ? 0x01 : 0));
  }
  void set_a(std::uint8_t a) { a_ = a; }
  // Port 2's pins: once EN FLAGS has run, P24 is OBF and P25 the opposite of IBF, each only while its latch is high.
  [[nodiscard]] std::uint8_t p2_pins() const {
    constexpr int kObfPin = 0x10;
    constexpr int kIbfPin = 0x20;
    const int low = flags_enabled_ ? (obf_ ? 0 : kObfPin) | (ibf_ ? kIbfPin : 0) : 0;
    return static_cast<std::uint8_t>(p2_ & ~low);
  }

  void sync_state(emu::StateArchive& ar) {
    ar.section("Mcs48", 2, [&] {
      ar.sync("pc", pc_);
      ar.sync("a", a_);
      ar.sync("psw", psw_);
      ar.sync("f1", f1_);
      ar.sync("a11", a11_);
      ar.sync("a11_pending", a11_pending_);
      ar.sync("int_enabled", int_enabled_);
      ar.sync("tcnti_enabled", tcnti_enabled_);
      ar.sync("in_irq", in_irq_);
      ar.sync("timer", timer_);
      ar.sync("prescaler", prescaler_);
      ar.sync("timer_running", timer_running_);
      ar.sync("counter_running", counter_running_);
      ar.sync("timer_flag", timer_flag_);
      ar.sync("timer_irq", timer_irq_);
      ar.sync("t1_last", t1_last_);
      ar.sync("p1", p1_);
      ar.sync("p2", p2_);
      ar.sync("bus", bus_);
      ar.sync("dbb_in", dbb_in_);
      ar.sync("dbb_out", dbb_out_);
      ar.sync("sts", sts_);
      ar.sync("obf", obf_);
      ar.sync("ibf", ibf_);
      ar.sync("ibf_irq", ibf_irq_);
      ar.sync_vector("ram", ram_);
      if (ar.section_version() >= 2) {
        ar.sync("flags_enabled", flags_enabled_);
      }
    });
  }

private:
  [[nodiscard]] bool interrupt_pin() {
    if constexpr (requires { link_.irq_sampled(); }) {
      return link_.irq_sampled();
    } else {
      return link_.irq();
    }
  }

  static constexpr std::uint8_t kMoveTimer = 0x42; // MOV A,T
  static constexpr std::uint8_t kCarry = 0x80, kAux = 0x40, kF0 = 0x20, kBank = 0x10;

  [[nodiscard]] std::uint8_t rom(std::uint16_t a) const { return rom_.empty() ? 0xFF : rom_[a & rom_mask_]; }
  std::uint8_t fetch() {
    const auto v = rom(pc_);
    pc_ = static_cast<std::uint16_t>((pc_ & 0x800) | ((pc_ + 1) & 0x7FF)); // (the counter wraps within its 2K bank)
    return v;
  }
  [[nodiscard]] std::size_t ram_addr(std::uint8_t a) const { return a & (ram_.size() - 1); }
  [[nodiscard]] std::size_t reg_addr(int r) const { return ram_addr(static_cast<std::uint8_t>(((psw_ & kBank) ? 24 : 0) + r)); }
  std::uint8_t& R(int r) { return ram_[reg_addr(r)]; }
  std::uint8_t& at(int r) { return ram_[ram_addr(R(r))]; } // @R0, @R1

  void push() {
    const int sp = psw_ & 7;
    ram_[ram_addr(static_cast<std::uint8_t>(8 + 2 * sp))] = static_cast<std::uint8_t>(pc_ & 0xFF);
    ram_[ram_addr(static_cast<std::uint8_t>(9 + 2 * sp))] = static_cast<std::uint8_t>((psw_ & 0xF0) | ((pc_ >> 8) & 0x0F));
    psw_ = static_cast<std::uint8_t>((psw_ & 0xF8) | ((sp + 1) & 7));
  }
  void pull(bool restore_psw) {
    const int sp = (psw_ - 1) & 7;
    const auto lo = ram_[ram_addr(static_cast<std::uint8_t>(8 + 2 * sp))];
    const auto hi = ram_[ram_addr(static_cast<std::uint8_t>(9 + 2 * sp))];
    pc_ = static_cast<std::uint16_t>(((hi & 0x0F) << 8) | lo);
    psw_ = static_cast<std::uint8_t>((psw_ & 0xF8) | sp);
    if (restore_psw) {
      psw_ = static_cast<std::uint8_t>((hi & 0xF0) | (psw_ & 0x0F));
    }
  }

  int take_interrupt(std::uint16_t vector) {
    in_irq_ = true;
    push();
    pc_ = vector; // (A11 is held low while the routine runs)
    clock_timer(2);
    return 2;
  }

  void clock_timer(int cycles) {
    if (counter_running_) {
      // the event counter: T1's high-to-low edges (sampled once an instruction)
      const bool t1 = link_.t1();
      if (t1_last_ && !t1) {
        tick_timer();
      }
      t1_last_ = t1;
      return;
    }
    if (!timer_running_) {
      return;
    }
    prescaler_ += cycles;
    while (prescaler_ >= 32) {
      prescaler_ -= 32;
      tick_timer();
    }
  }
  void tick_timer() {
    if (++timer_ == 0) {
      timer_flag_ = true;
      if (tcnti_enabled_) {
        timer_irq_ = true;
      }
    }
  }

  void add(std::uint8_t v, bool with_carry) {
    const int c = with_carry && (psw_ & kCarry) ? 1 : 0;
    const int r = a_ + v + c;
    const int h = (a_ & 0x0F) + (v & 0x0F) + c;
    psw_ = static_cast<std::uint8_t>((psw_ & ~(kCarry | kAux)) | (r > 0xFF ? kCarry : 0) | (h > 0x0F ? kAux : 0));
    a_ = static_cast<std::uint8_t>(r);
  }

  std::uint8_t port_read(int port) {
    const auto latch = port == 1 ? p1_ : p2_;
    return static_cast<std::uint8_t>(link_.port_in(port) & latch);
  }
  void port_write(int port, std::uint8_t v) {
    (port == 1 ? p1_ : p2_) = v;
    link_.port_out(port, v);
  }

  // The 8243's instructions: the operation and the port go out on P2's low half before PROG falls, the data while it
  // is low.
  static constexpr std::uint8_t kExpanderRead = 0x00;
  static constexpr std::uint8_t kExpanderWrite = 0x04;
  static constexpr std::uint8_t kExpanderOr = 0x08;
  static constexpr std::uint8_t kExpanderAnd = 0x0C;
  int expander(std::uint8_t op, std::uint8_t operation) {
    if constexpr (requires { link_.prog(true); }) {
      port_write(2, static_cast<std::uint8_t>((p2_ & 0xF0) | operation | (op & 3)));
      link_.prog(false);
      if (operation == kExpanderRead) {
        port_write(2, static_cast<std::uint8_t>(p2_ | 0x0F));
        a_ = static_cast<std::uint8_t>(port_read(2) & 0x0F);
      } else {
        port_write(2, static_cast<std::uint8_t>((p2_ & 0xF0) | (a_ & 0x0F)));
      }
      link_.prog(true);
    } else if (operation == kExpanderRead) {
      a_ = 0;
    }
    return 2;
  }

  // A conditional jump within the page of its address byte.
  int jump_if(bool cond) {
    const auto page = static_cast<std::uint16_t>(pc_ & 0xF00);
    const auto target = fetch();
    if (cond) {
      pc_ = static_cast<std::uint16_t>(page | target);
    }
    return 2;
  }
  int jmp(std::uint8_t op) {
    const auto lo = fetch();
    pc_ = static_cast<std::uint16_t>((in_irq_ ? 0 : (a11_pending_ ? 0x800 : 0)) | ((op & 0xE0) << 3) | lo);
    return 2;
  }
  int call(std::uint8_t op) {
    const auto lo = fetch();
    push();
    pc_ = static_cast<std::uint16_t>((in_irq_ ? 0 : (a11_pending_ ? 0x800 : 0)) | ((op & 0xE0) << 3) | lo);
    return 2;
  }

  // The UPI-41's own instructions, where the 8048 has its bus and memory bank ones.
  int execute_upi(std::uint8_t op, bool& done) {
    done = true;
    switch (op) {
    case 0x02: dbb_out_ = a_; obf_ = true; return 1; // OUT DBB,A
    case 0x22: a_ = dbb_in_; ibf_ = false; return 1; // IN A,DBB
    case 0x90: sts_ = static_cast<std::uint8_t>(a_ & 0xF0); return 1; // MOV STS,A
    case 0x86: return jump_if(obf_); // JOBF
    case 0xD6: return jump_if(!ibf_); // JNIBF
    case 0xE5: return 1; // EN DMA (no DMA here)
    case 0xF5: flags_enabled_ = true; return 1; // EN FLAGS (see p2_pins())
    case 0x08: case 0x80: case 0x81: case 0x91: return 1; // (no bus, no external memory)
    case 0x88: case 0x98: fetch(); return 2;
    default: done = false; return 0;
    }
  }

  // The 8021's: a port 0 in place of the bus, one register bank, no interrupts, no flags, no T0 and no constants for
  // the ports. Its cycle is 30 clock periods.
  int execute_small(std::uint8_t op, bool& done) {
    done = true;
    switch (op) {
    case 0x08: a_ = static_cast<std::uint8_t>(link_.bus_in() & bus_); return 2; // IN A,P0
    case 0x90: bus_ = a_; link_.bus_out(a_); return 2; // OUTL P0,A
    case 0x02: case 0x05: case 0x15: case 0x25: case 0x35: case 0x26: case 0x36: case 0x75: case 0x76: case 0x80:
    case 0x81: case 0x85: case 0x86: case 0x88: case 0x89: case 0x8A: case 0x91: case 0x93: case 0x95: case 0x98:
    case 0x99: case 0x9A: case 0xA5: case 0xB5: case 0xB6: case 0xC5: case 0xC7: case 0xD5: case 0xD7: case 0xE3:
    case 0xE5: case 0xF5: return 1;
    default: break;
    }
    if ((op & 0x1F) == 0x12 || (op & 0xF8) == 0xC8) { // JBb, DEC Rr
      return 1;
    }
    done = false;
    return 0;
  }

  int execute(std::uint8_t op) {
    const int r = op & 7;
    if (small_) {
      bool done = false;
      const int c = execute_small(op, done);
      if (done) {
        return c;
      }
    }
    if (upi_) {
      bool done = false;
      const int c = execute_upi(op, done);
      if (done) {
        return c;
      }
    }
    switch (op) {
    case 0x00: return 1; // NOP
    case 0x02: bus_ = a_; link_.bus_out(a_); return 2; // OUTL BUS,A
    case 0x03: add(fetch(), false); return 2; // ADD A,#
    case 0x05: int_enabled_ = true; return 1; // EN I
    case 0x07: --a_; return 1; // DEC A
    case 0x08: a_ = link_.bus_in(); return 2; // INS A,BUS
    case 0x09: a_ = port_read(1); return 2; // IN A,P1
    case 0x0A: a_ = port_read(2); return 2; // IN A,P2
    case 0x0C: case 0x0D: case 0x0E: case 0x0F: return expander(op, kExpanderRead); // MOVD A,Pp
    case 0x10: case 0x11: ++at(op & 1); return 1; // INC @Rr
    case 0x13: add(fetch(), true); return 2; // ADDC A,#
    case 0x15: int_enabled_ = false; return 1; // DIS I
    case 0x16: { // JTF: jump if the timer flag is set, which it clears
      const bool f = timer_flag_;
      timer_flag_ = false;
      return jump_if(f);
    }
    case 0x17: ++a_; return 1; // INC A
    case 0x20: case 0x21: { // XCH A,@Rr
      auto& m = at(op & 1);
      const auto t = m; m = a_; a_ = t;
      return 1;
    }
    case 0x23: a_ = fetch(); return 2; // MOV A,#
    case 0x25: tcnti_enabled_ = true; return 1; // EN TCNTI
    case 0x26: return jump_if(!link_.t0()); // JNT0
    case 0x27: a_ = 0; return 1; // CLR A
    case 0x30: case 0x31: { // XCHD A,@Rr
      auto& m = at(op & 1);
      const auto t = m;
      m = static_cast<std::uint8_t>((m & 0xF0) | (a_ & 0x0F));
      a_ = static_cast<std::uint8_t>((a_ & 0xF0) | (t & 0x0F));
      return 1;
    }
    case 0x35: tcnti_enabled_ = false; timer_irq_ = false; return 1; // DIS TCNTI
    case 0x36: return jump_if(link_.t0()); // JT0
    case 0x37: a_ = static_cast<std::uint8_t>(~a_); return 1; // CPL A
    case 0x39: port_write(1, a_); return 2; // OUTL P1,A
    case 0x3A: port_write(2, a_); return 2; // OUTL P2,A
    case 0x3C: case 0x3D: case 0x3E: case 0x3F: return expander(op, kExpanderWrite); // MOVD Pp,A
    case 0x40: case 0x41: a_ |= at(op & 1); return 1; // ORL A,@Rr
    case 0x42: a_ = timer_; return 1; // MOV A,T
    case 0x43: a_ |= fetch(); return 2; // ORL A,#
    case 0x45: counter_running_ = true; timer_running_ = false; t1_last_ = link_.t1(); return 1; // STRT CNT
    case 0x46: return jump_if(!link_.t1()); // JNT1
    case 0x47: a_ = static_cast<std::uint8_t>((a_ << 4) | (a_ >> 4)); return 1; // SWAP A
    case 0x50: case 0x51: a_ &= at(op & 1); return 1; // ANL A,@Rr
    case 0x53: a_ &= fetch(); return 2; // ANL A,#
    case 0x55: timer_running_ = true; counter_running_ = false; prescaler_ = 0; return 1; // STRT T
    case 0x56: return jump_if(link_.t1()); // JT1
    case 0x57: { // DA A
      int v = a_;
      if ((v & 0x0F) > 9 || (psw_ & kAux)) {
        v += 6;
        if (v > 0xFF) {
          psw_ |= kCarry;
        }
        v &= 0xFF;
      }
      if ((v >> 4) > 9 || (psw_ & kCarry)) {
        v += 0x60;
        psw_ |= kCarry;
      }
      a_ = static_cast<std::uint8_t>(v);
      return 1;
    }
    case 0x60: case 0x61: add(at(op & 1), false); return 1; // ADD A,@Rr
    case 0x62: timer_ = a_; return 1; // MOV T,A
    case 0x65: timer_running_ = counter_running_ = false; return 1; // STOP TCNT
    case 0x67: { // RRC A
      const bool c = (psw_ & kCarry) != 0;
      psw_ = static_cast<std::uint8_t>((psw_ & ~kCarry) | ((a_ & 1) ? kCarry : 0));
      a_ = static_cast<std::uint8_t>((a_ >> 1) | (c ? 0x80 : 0));
      return 1;
    }
    case 0x70: case 0x71: add(at(op & 1), true); return 1; // ADDC A,@Rr
    case 0x75: return 1; // ENT0 CLK (the clock on T0: nothing here)
    case 0x76: return jump_if(f1_); // JF1
    case 0x77: a_ = static_cast<std::uint8_t>((a_ >> 1) | (a_ << 7)); return 1; // RR A
    case 0x80: case 0x81: // MOVX A,@Rr (the address on the bus first)
      if constexpr (requires { link_.external_in(std::uint8_t{0}); }) {
        a_ = link_.external_in(reg(op & 1));
      } else {
        a_ = link_.bus_in();
      }
      return 2;
    case 0x83: pull(false); return 2; // RET
    case 0x85: psw_ &= static_cast<std::uint8_t>(~kF0); return 1; // CLR F0
    case 0x86: return jump_if(link_.irq()); // JNI: jump while /INT is low
    case 0x88: bus_ |= fetch(); link_.bus_out(bus_); return 2; // ORL BUS,#
    case 0x89: port_write(1, static_cast<std::uint8_t>(p1_ | fetch())); return 2; // ORL P1,#
    case 0x8A: port_write(2, static_cast<std::uint8_t>(p2_ | fetch())); return 2; // ORL P2,#
    case 0x8C: case 0x8D: case 0x8E: case 0x8F: return expander(op, kExpanderOr); // ORLD Pp,A
    case 0x90: case 0x91: // MOVX @Rr,A
      if constexpr (requires { link_.external_out(std::uint8_t{0}, std::uint8_t{0}); }) {
        link_.external_out(reg(op & 1), a_);
      } else {
        link_.bus_out(a_);
      }
      return 2;
    case 0x93: pull(true); in_irq_ = false; return 2; // RETR
    case 0x95: psw_ ^= kF0; return 1; // CPL F0
    case 0x96: return jump_if(a_ != 0); // JNZ
    case 0x97: psw_ &= static_cast<std::uint8_t>(~kCarry); return 1; // CLR C
    case 0x98: bus_ &= fetch(); link_.bus_out(bus_); return 2; // ANL BUS,#
    case 0x99: port_write(1, static_cast<std::uint8_t>(p1_ & fetch())); return 2; // ANL P1,#
    case 0x9A: port_write(2, static_cast<std::uint8_t>(p2_ & fetch())); return 2; // ANL P2,#
    case 0x9C: case 0x9D: case 0x9E: case 0x9F: return expander(op, kExpanderAnd); // ANLD Pp,A
    case 0xA0: case 0xA1: at(op & 1) = a_; return 1; // MOV @Rr,A
    case 0xA3: a_ = rom(static_cast<std::uint16_t>((pc_ & 0xF00) | a_)); return 2; // MOVP A,@A
    case 0xA5: f1_ = false; return 1; // CLR F1
    case 0xA7: psw_ ^= kCarry; return 1; // CPL C
    case 0xB0: case 0xB1: { // MOV @Rr,#
      const auto v = fetch();
      at(op & 1) = v;
      return 2;
    }
    case 0xB3: pc_ = static_cast<std::uint16_t>((pc_ & 0xF00) | rom(static_cast<std::uint16_t>((pc_ & 0xF00) | a_))); return 2; // JMPP @A
    case 0xB5: f1_ = !f1_; return 1; // CPL F1
    case 0xB6: return jump_if((psw_ & kF0) != 0); // JF0
    case 0xC5: psw_ &= static_cast<std::uint8_t>(~kBank); return 1; // SEL RB0
    case 0xC6: return jump_if(a_ == 0); // JZ
    case 0xC7: a_ = static_cast<std::uint8_t>(psw_ | 0x08); return 1; // MOV A,PSW
    case 0xD0: case 0xD1: a_ ^= at(op & 1); return 1; // XRL A,@Rr
    case 0xD3: a_ ^= fetch(); return 2; // XRL A,#
    case 0xD5: psw_ |= kBank; return 1; // SEL RB1
    case 0xD7: psw_ = static_cast<std::uint8_t>(a_ & 0xF7); return 1; // MOV PSW,A
    case 0xE3: a_ = rom(static_cast<std::uint16_t>(0x300 | a_)); return 2; // MOVP3 A,@A
    case 0xE5: a11_pending_ = false; return 1; // SEL MB0
    case 0xE6: return jump_if((psw_ & kCarry) == 0); // JNC
    case 0xE7: a_ = static_cast<std::uint8_t>((a_ << 1) | (a_ >> 7)); return 1; // RL A
    case 0xF0: case 0xF1: a_ = at(op & 1); return 1; // MOV A,@Rr
    case 0xF5: a11_pending_ = true; return 1; // SEL MB1
    case 0xF6: return jump_if((psw_ & kCarry) != 0); // JC
    case 0xF7: { // RLC A
      const bool c = (psw_ & kCarry) != 0;
      psw_ = static_cast<std::uint8_t>((psw_ & ~kCarry) | ((a_ & 0x80) ? kCarry : 0));
      a_ = static_cast<std::uint8_t>((a_ << 1) | (c ? 1 : 0));
      return 1;
    }
    default: break;
    }
    switch (op & 0x1F) {
    case 0x04: return jmp(op);  // JMP
    case 0x14: return call(op); // CALL
    case 0x12: return jump_if((a_ & (1u << (op >> 5))) != 0); // JBb
    default: break;
    }
    switch (op & 0xF8) {
    case 0x18: ++R(r); return 1; // INC Rr
    case 0x28: { // XCH A,Rr
      const auto t = R(r); R(r) = a_; a_ = t;
      return 1;
    }
    case 0x48: a_ |= R(r); return 1; // ORL A,Rr
    case 0x58: a_ &= R(r); return 1; // ANL A,Rr
    case 0x68: add(R(r), false); return 1; // ADD A,Rr
    case 0x78: add(R(r), true); return 1; // ADDC A,Rr
    case 0xA8: R(r) = a_; return 1; // MOV Rr,A
    case 0xB8: R(r) = fetch(); return 2; // MOV Rr,#
    case 0xC8: --R(r); return 1; // DEC Rr
    case 0xD8: a_ ^= R(r); return 1; // XRL A,Rr
    case 0xE8: return jump_if(--R(r) != 0); // DJNZ Rr
    case 0xF8: a_ = R(r); return 1; // MOV A,Rr
    default: break;
    }
    return 1; // (an unused opcode: nothing, as a NOP)
  }

  Link link_;
  std::span<const std::uint8_t> rom_;
  std::uint16_t rom_mask_ = 0;
  std::vector<std::uint8_t> ram_;
  std::uint16_t pc_ = 0;
  std::uint8_t a_ = 0, psw_ = 0, timer_ = 0;
  bool f1_ = false;
  bool a11_ = false, a11_pending_ = false;
  bool int_enabled_ = false, tcnti_enabled_ = false, in_irq_ = false;
  int prescaler_ = 0;
  bool timer_running_ = false, counter_running_ = false;
  bool timer_flag_ = false, timer_irq_ = false;
  bool timer_read_late_ = false; // (configuration, not state)
  bool t1_last_ = true;
  std::uint8_t p1_ = 0xFF, p2_ = 0xFF, bus_ = 0xFF;
  // the UPI-41's host interface
  bool upi_ = false;
  bool small_ = false; // the 8021
  std::uint8_t dbb_in_ = 0, dbb_out_ = 0, sts_ = 0;
  bool obf_ = false, ibf_ = false, ibf_irq_ = false;
  bool flags_enabled_ = false;
};

} // namespace vitrine::devices
