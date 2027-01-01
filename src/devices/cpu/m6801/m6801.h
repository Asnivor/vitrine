// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Aaron Giles
// Derived from: MAME @ db241df3f0
//               src/devices/cpu/m6800/m6800.h, m6800.cpp, 6800ops.hxx, src/devices/cpu/m6800/m6801.h,
// m6801.cpp (the 6800/6801 instruction tables, flags, timer, ports and serial port)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors.
// A C++ class template over the machine's bus (no virtual calls), instruction-stepped, internal RAM and I/O
// registers at &0000-&00FF, savestates in Vitrine's archive.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <string>

namespace vitrine::devices {

// Motorola's MC6801 family, as the MC6803 (the MC6801 without its internal ROM; the Tandy MC-10's CPU).
// The 6800 instruction set plus the 6801's extras (LDD/STD, LDX/STX, ADDD/SUBD, CPX, JSR direct, MUL, ABX,
// LSRD/ASLD, PSHX/PULX), its 16-bit free-running timer with input capture and output compare, its four I/O
// ports with data-direction registers, and its serial communications interface.
//
// Link provides, called directly (no virtual dispatch):
//
//   std::uint8_t read(std::uint16_t address);
//   void write(std::uint16_t address, std::uint8_t value);
//   void instruction_start(std::uint16_t pc);          // before each instruction's opcode fetch
//   void interrupt_taken(std::uint16_t vector);        // as a vector is fetched (reset, NMI, IRQ, SWI, IRQ2)
//   int external_serial_divisor() const;                // optional: E cycles in a bit of the external serial clock
//   std::uint8_t port_in(int port);                    // external pin levels on port 0..3 (P1..P4)
//   void port_out(int port, std::uint8_t value, std::uint8_t ddr);  // the port's output pins changed
//   void io_write(std::uint16_t reg, std::uint8_t value);  // a write to an internal I/O register (for tools)
//
// `step()` runs one instruction (an interrupt entry, or one idle cycle in WAI) and returns the CPU cycles it
// took. The machine advances its clock by that many cycles (each CPU cycle is four E clocks of the crystal).
//
// With `Mc6800` it is the MC6800 they all descend from (alias M6800 below): Motorola's cycles for it, CPX setting N
// and V from the high bytes and leaving C, no 6801 instructions, and none of the memory, ports, timer and serial port
// inside: every address is the Link's, which needs only read, write, instruction_start and interrupt_taken.
//
// With `ExtendedIo` (alias Hd6303x below) it is the HD6301X0 or HD6303X: 192 bytes of RAM from &0040, a second output
// compare, an 8-bit timer, ports 5 and 6 (port_in() and port_out() number them 4 and 5) and a second interrupt line.
// Ports 1, 3, 4 and 7 are its buses: &0004 to &0007 and &0018 aren't modelled as the machine's.
//
// With `ThreeCompares` (alias Mc6801u4 below) it is the MC6801U4: 192 bytes of RAM from &0040, and two output compares
// more, which interrupt as the first does.
//
// With `FujitsuExtras` too it is Fujitsu's MB8861 (alias Mb8861 below): the MC6800 with six more instructions.
template <class Link, bool Hd6301 = false, bool Mc6800 = false, bool FujitsuExtras = false,
          bool ExtendedIo = false, bool ThreeCompares = false>
class M6801 {
  static_assert(!(Hd6301 && Mc6800));
  static_assert(Mc6800 || !FujitsuExtras);
  static_assert(Hd6301 || !ExtendedIo);
  static_assert(!ThreeCompares || !(Hd6301 || Mc6800));

public:
  static constexpr std::uint16_t kVecSci = 0xFFF0, kVecToi = 0xFFF2, kVecOci = 0xFFF4, kVecIci = 0xFFF6,
                                 kVecIrq = 0xFFF8, kVecSwi = 0xFFFA, kVecNmi = 0xFFFC, kVecReset = 0xFFFE;
  static constexpr std::uint16_t kVecIrq2 = 0xFFEA, kVecCmi = 0xFFEC; // (ExtendedIo)
  static constexpr std::uint16_t kRamStart = ExtendedIo || ThreeCompares ? 0x40 : 0x80;
  static constexpr std::uint8_t CC_H = 0x20, CC_I = 0x10, CC_N = 0x08, CC_Z = 0x04, CC_V = 0x02, CC_C = 0x01;
  // A Link with these two hooks gets cycle-timestamped serial transmissions and deferred serial samples, so
  // devices on a shared serial line exchange bits at exact times despite instruction-stepped CPUs.
  static constexpr bool kTimedSerial = requires(Link& l, bool high, std::int64_t time) {
    l.serial_tx_event(high, time);
    l.serial_rx_at(time);
  };
  static constexpr int kRxQueueSize = 256;
  // A Link with `static constexpr bool kStartBitSync = true` has the receiver of the real chip: it looks at the line
  // eight times a bit, starts at the start bit's edge and takes every bit in its middle. Otherwise a bit is taken
  // where the transmitter's clock happens to tick, which is safe only for a sender on that same clock.
  static constexpr bool kStartBitSync = [] {
    if constexpr (requires { Link::kStartBitSync; }) {
      return Link::kStartBitSync;
    }
    return false;
  }();
  // A Link with `static constexpr bool kExternalPage = true` answers &0020-&007F too: in its expanded modes the chip
  // leaves them to the machine (the Epson HX-20's ports and clock are there). Otherwise they read &FF.
  static constexpr std::uint16_t kInternalEnd = requires { requires Link::kExternalPage; } ? 0x20 : kRamStart;

  // Whether the 6801 added this instruction (and 9Dh, its JSR direct: a 6800 stops there; here it does nothing).
  static constexpr bool added_by_6801(std::uint8_t op) {
    if (op >= 0x80) {
      const int low = op & 0x0F;
      return low == 0x03 || op == 0x9D || (op >= 0xC0 && (low == 0x0C || low == 0x0D));
    }
    return op == 0x04 || op == 0x05 || op == 0x38 || op == 0x3A || op == 0x3C || op == 0x3D;
  }

  // The machine calls power_on() once it is ready to be read: the reset vector's fetch goes through the link, which
  // can't be used while the machine that holds this CPU is still being built.
  explicit M6801(Link& link) : link_(link) {
    internal_ram_.fill(0);
    power_on_registers();
  }

  // ---- the registers ----
  std::uint8_t A = 0, B = 0, CC = 0;
  std::uint16_t X = 0, S = 0, PC = 0;
  [[nodiscard]] std::uint16_t d() const { return static_cast<std::uint16_t>((A << 8) | B); }
  void set_d(std::uint16_t v) {
    A = static_cast<std::uint8_t>(v >> 8);
    B = static_cast<std::uint8_t>(v);
  }

  // ---- the lines ----
  void set_irq(bool level) { irq_ = level; }
  // ExtendedIo: the IRQ2 pin, P51.
  void set_irq2(bool level) { irq2_ = level; }
  void set_nmi(bool level) {
    if (level && !nmi_level_) {
      nmi_pending_ = true;
    }
    nmi_level_ = level;
  }
  // TIN: the timer's input-capture pin (the selected edge latches the counter and sets ICF).
  void set_tin(bool level) {
    if (level != tin_level_) {
      const bool rising = level;
      const bool edge_select = (tcsr_ & kTcsrIedg) != 0;  // IEDG=1: rising edge, 0: falling edge
      tin_level_ = level;
      if (rising == edge_select) {
        input_capture_ = counter_;
        tcsr_ |= kTcsrIcf;
        pending_tcsr_ |= kTcsrIcf;
      }
    }
  }
  // IS3: the external port-3 strobe line (the Adam's master 6801's DMA completion): a rising edge latches
  // port 3 into the input latch when the latch enable (P3CSR's LE) is set and raises the IS3 flag. Like
  // MAME's queued input-line change, the latch takes effect after the instruction that raised the edge, so
  // the strobe a port 3 write itself causes does not get overwritten by that write's data.
  void set_is3(bool level) {
    if (!is3_level_ && level) {
      is3_pending_ = true;
    }
    is3_level_ = level;
  }
  [[nodiscard]] bool waiting() const { return waiting_; }
  [[nodiscard]] std::int64_t cycles() const { return cycles_total_; }
  // MC6800: how many cycles the instruction being run takes in all, for a machine that places its accesses (a store's
  // is in the last of them).
  [[nodiscard]] int instruction_cycles() const { return instruction_cycles_; }
  // The time of the receiver's oldest pending sample (or the maximum int64 when none): the machine's serial
  // timeline keeps the events at or before it.
  [[nodiscard]] std::int64_t pending_serial_time() const {
    if constexpr (kTimedSerial) {
      if (rx_queue_count_ > 0) {
        return rx_queue_[static_cast<std::size_t>(rx_queue_head_)];
      }
    }
    return std::numeric_limits<std::int64_t>::max();
  }
  // Feed the serial receiver's pending samples up to cycle time `up_to` (the machine's bus answers them with
  // the line's level at each sample's exact time).
  void flush_serial_rx(std::int64_t up_to) {
    if constexpr (!kTimedSerial) {
      return;
    }
    while (rx_queue_count_ > 0) {
      const std::int64_t time = rx_queue_[static_cast<std::size_t>(rx_queue_head_)];
      if (time > up_to) {
        break;
      }
      rx_queue_head_ = (rx_queue_head_ + 1) % kRxQueueSize;
      --rx_queue_count_;
      process_serial_rx_bit(link_.serial_rx_at(time));
    }
  }
  // True while the opcode fetch of an instruction is on the bus (for the data-access hook).
  [[nodiscard]] bool opcode_fetch() const { return opcode_fetch_; }

  // Power on: all state cleared and the reset sequence run; the internal RAM is zeroed.
  void power_on() {
    internal_ram_.fill(0);
    A = B = CC = 0;
    X = S = PC = 0;
    power_on_registers();
    reset();
  }
  // RES: the registers other than PC and CC keep their values (a warm reset); RAM is kept.
  void reset() {
    reset_io();
    irq_ = false;
    irq2_ = false;
    nmi_pending_ = false;
    nmi_level_ = false;
    tin_level_ = false;
    waiting_ = false;
    sleeping_ = false;
    unmasked_late_ = false;
    CC = 0xD0;  // MAME's m6800 reset: 0xC0 then SEI
    link_.interrupt_taken(kVecReset);
    PC = read16(kVecReset);
  }

  // Peek of the CPU's internal address space (I/O and the 128-byte RAM), no side effects. Returns false if
  // the address is external (the machine answers it).
  // Writes the CPU's internal RAM (for the debugger's System Bus); I/O and external addresses are ignored.
  bool poke_internal(std::uint16_t a, std::uint8_t value) {
    if constexpr (Mc6800) {
      return false;
    }
    if (a >= kRamStart && a <= 0xFF) {
      internal_ram_[static_cast<std::size_t>(a - kRamStart)] = value;
      return true;
    }
    return false;
  }
  [[nodiscard]] bool peek_internal(std::uint16_t a, std::uint8_t& value) const {
    if constexpr (Mc6800) {
      return false;
    }
    if (a < 0x20) {
      value = io_read_peek(a);
      return true;
    }
    if (a >= kRamStart && a <= 0xFF) {
      value = internal_ram_[static_cast<std::size_t>(a - kRamStart)];
      return true;
    }
    if (a < kInternalEnd) {
      value = 0xFF;  // unmapped in the MC6803's internal map
      return true;
    }
    return false;
  }

  // One instruction (or an interrupt entry, or one idle cycle in WAI), returning the cycles it took.
  int step() {
    if constexpr (Hd6301) {
      // SLP stops instruction fetch without stacking the registers as WAI does.
      if (sleeping_ && !interrupt_requested() && !nmi_pending_ && irq2_vector() == 0) {
        advance_cycles(1);
        return 1;
      }
      sleeping_ = false;
    }
    if (waiting_) {
      if (take_pending_interrupt(true)) {
        advance_cycles(4);
        return 4;
      }
      advance_cycles(1);
      return 1;
    }
    if (unmasked_late_) {
      unmasked_late_ = false;
    } else if (take_pending_interrupt(false)) {
      advance_cycles(12);
      return 12;
    }
    const std::uint16_t start_pc = PC;
    link_.instruction_start(start_pc);
    opcode_fetch_ = true;
    const std::uint8_t op = fetch8();
    opcode_fetch_ = false;
    const int cycles = execute(op);
    advance_cycles(cycles);
    if constexpr (!Mc6800) {
      process_is3();
    }
    return cycles;
  }

  void sync_state(emu::StateArchive& ar) {
    if constexpr (Mc6800) {
      ar.section("M6800", 2, [&] {
        ar.sync("a", A);
        ar.sync("b", B);
        ar.sync("cc", CC);
        ar.sync("x", X);
        ar.sync("s", S);
        ar.sync("pc", PC);
        ar.sync("waiting", waiting_);
        ar.sync("irq", irq_);
        ar.sync("nmi_level", nmi_level_);
        ar.sync("nmi_pending", nmi_pending_);
        ar.sync("cycles_total", cycles_total_);
        if (ar.section_version() >= 2) {
          ar.sync("unmasked_late", unmasked_late_);
        }
      });
    } else {
      sync_family_state(ar);
    }
  }

private:
  void sync_family_state(emu::StateArchive& ar) {
    ar.section("M6801", 2, [&] {
      ar.sync("a", A);
      ar.sync("b", B);
      ar.sync("cc", CC);
      ar.sync("x", X);
      ar.sync("s", S);
      ar.sync("pc", PC);
      ar.sync("waiting", waiting_);
      if constexpr (Hd6301) {
        ar.sync("Sleeping", sleeping_);
      }
      if constexpr (ExtendedIo) {
        ar.sync("irq2", irq2_);
        ar.sync("tcsr2", tcsr2_);
        ar.sync("pending_tcsr2", pending_tcsr2_);
        ar.sync("output_compare_2", output_compare_2_);
        ar.sync("tcsr3", tcsr3_);
        ar.sync("timer_2", timer_2_);
        ar.sync("timer_2_limit", timer_2_limit_);
      }
      if constexpr (ThreeCompares) {
        ar.sync_array("more_compares", std::span(more_compares_));
        ar.sync("tcr2", tcr2_);
        ar.sync("tsr", tsr_);
        ar.sync("pending_tsr", pending_tsr_);
      }
      ar.sync("irq", irq_);
      ar.sync("nmi_level", nmi_level_);
      ar.sync("nmi_pending", nmi_pending_);
      ar.sync("tin_level", tin_level_);
      ar.sync("is3_level", is3_level_);
      ar.sync("is3_pending", is3_pending_);
      ar.sync_array("internal_ram", std::span(internal_ram_));
      ar.sync_array("port_ddr", std::span(port_ddr_));
      ar.sync_array("port_data", std::span(port_data_));
      ar.sync("port2_written", port2_written_);
      ar.sync("p3csr", p3csr_);
      ar.sync("pending_isf_clear", pending_isf_clear_);
      ar.sync("port3_latched", port3_latched_);
      ar.sync("tcsr", tcsr_);
      ar.sync("pending_tcsr", pending_tcsr_);
      ar.sync("counter", counter_);
      ar.sync("output_compare", output_compare_);
      ar.sync("input_capture", input_capture_);
      ar.sync("latch09", latch09_);
      ar.sync("ram_ctrl", ram_ctrl_);
      ar.sync("rmcr", rmcr_);
      ar.sync("trcsr", trcsr_);
      ar.sync("rdr", rdr_);
      ar.sync("tdr", tdr_);
      ar.sync("rsr", rsr_);
      ar.sync("tshr", tshr_);
      ar.sync("rxbits", rxbits_);
      ar.sync("txbits", txbits_);
      ar.sync("txstate", txstate_);
      ar.sync("trcsr_read_tdre", trcsr_read_tdre_);
      ar.sync("trcsr_read_orfe", trcsr_read_orfe_);
      ar.sync("trcsr_read_rdrf", trcsr_read_rdrf_);
      ar.sync("tx", tx_);
      ar.sync("sci_clocks", sci_clocks_);
      ar.sync("sci_divisor", sci_divisor_);
      ar.sync("cycles_total", cycles_total_);
      ar.sync("last_txd", last_txd_);
      if constexpr (kStartBitSync) {
        ar.sync("rx_clocks", rx_clocks_);
        ar.sync("rx_wait", rx_wait_);
      }
      ar.sync("rx_queue_head", rx_queue_head_);
      ar.sync("rx_queue_count", rx_queue_count_);
      {
        // The queued sample times are stored in order; reconstruct the ring at its saved head on a read and leave
        // the head alone, so saving and loading never move the live ring.
        const int head = rx_queue_head_;
        const int count = rx_queue_count_;
        std::array<std::int64_t, kRxQueueSize> pending{};
        for (int i = 0; i < count && i < kRxQueueSize; ++i) {
          pending[static_cast<std::size_t>(i)] = rx_queue_[static_cast<std::size_t>((head + i) % kRxQueueSize)];
        }
        for (int i = 0; i < count; ++i) {
          const std::string n = "serial_rx_" + std::to_string(i);
          ar.sync(n, pending[static_cast<std::size_t>(i)]);
        }
        if (ar.is_reading()) {
          rx_queue_head_ = head;
          rx_queue_count_ = count;
          for (int i = 0; i < count && i < kRxQueueSize; ++i) {
            rx_queue_[static_cast<std::size_t>((head + i) % kRxQueueSize)] = pending[static_cast<std::size_t>(i)];
          }
        }
      }
      if (ar.section_version() >= 2) {
        ar.sync("unmasked_late", unmasked_late_);
      }
    });
  }

  // ---- timer/serial bits ----
  static constexpr std::uint8_t kTcsrOlvl = 0x01, kTcsrIedg = 0x02, kTcsrEtoi = 0x04, kTcsrEoci = 0x08,
                                kTcsrEici = 0x10, kTcsrTof = 0x20, kTcsrOcf = 0x40, kTcsrIcf = 0x80;
  static constexpr std::uint8_t kTrcsrRdrf = 0x80, kTrcsrOrfe = 0x40, kTrcsrTdre = 0x20, kTrcsrRie = 0x10,
                                kTrcsrRe = 0x08, kTrcsrTie = 0x04, kTrcsrTe = 0x02, kTrcsrWu = 0x01;
  static constexpr std::uint8_t kP3csrLe = 0x08, kP3csrOss = 0x10, kP3csrIs3Enable = 0x40, kP3csrIs3Flag = 0x80;
  // ExtendedIo: the second compare, the 8-bit timer and the RAM control register's interrupt enables.
  static constexpr std::uint8_t kTcsr2Oe1 = 0x01, kTcsr2Oe2 = 0x02, kTcsr2Olvl2 = 0x04, kTcsr2Eoci2 = 0x08,
                                kTcsr2Ocf2 = 0x20;
  // ThreeCompares: the second and third compare's bits in the second control register and in the status register, where
  // the first timer's flags show too.
  static constexpr std::uint8_t kTcr2Eoci2 = 0x10, kTcr2Unused = 0x03;
  static constexpr std::uint8_t kTsrTof = 0x04, kTsrOcf1 = 0x08, kTsrOcf2 = 0x10, kTsrIcf1 = 0x40, kTsrUnused = 0x03;
  static constexpr std::uint8_t kTcsr3Clock = 0x03, kTcsr3Output = 0x0C, kTcsr3Enable = 0x10, kTcsr3Ecmi = 0x40,
                                kTcsr3Cmf = 0x80;
  static constexpr std::uint8_t kRcrIrq1Enable = 0x01, kRcrIrq2Enable = 0x02;
  static constexpr std::uint8_t kRmcrTimer2 = 0x20; // the serial port is clocked by the 8-bit timer
  static constexpr int kTxStateInit = 0, kTxStateReady = 1;
  static constexpr int kSerialStart = 0, kSerialStop = 9;

  // MAME's m6803 cycle table (cycles per opcode, from src/devices/cpu/m6800/m6801.cpp).
  // MAME m6801.cpp cycles_63701, also used by the HD6301V1.
  static constexpr std::array<std::uint8_t, 256> kHitachiCycles = {
      4, 1, 4, 4, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 4, 4, 4, 4, 1,  1, 2, 2, 4,  1, 4, 4, 4, 4, 3, 3, 3, 3, 3,
      3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 3, 3, 1, 1, 4, 4, 4, 5, 1, 10, 5, 7, 9, 12, 1, 4, 4, 1, 1, 4, 1, 1, 1, 1,
      1, 4, 1, 1, 4, 1, 1, 4, 4, 1, 1, 4, 1, 1, 1, 1, 1, 4, 1, 1, 4, 1, 6,  7, 7, 6, 6,  7, 6, 6, 6, 6, 6, 5, 6, 4, 3,
      5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 4, 6, 4, 3, 5, 2, 2, 2, 3, 2, 2,  2, 4, 2, 2,  2, 2, 3, 5, 3, 4, 3, 3, 3, 4,
      3, 3, 3, 3, 3, 3, 3, 3, 4, 5, 4, 4, 4, 4, 4, 5, 4, 4, 4, 4, 4, 4, 4,  4, 5, 5, 5,  5, 4, 4, 4, 5, 4, 4, 4, 4, 4,
      4, 4, 4, 5, 6, 5, 5, 2, 2, 2, 3, 2, 2, 2, 4, 2, 2, 2, 2, 3, 4, 3, 4,  3, 3, 3, 4,  3, 3, 3, 3, 3, 3, 3, 3, 4, 4,
      4, 4, 4, 4, 4, 5, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5, 4, 4, 4, 5, 4,  4, 4, 4, 4,  4, 4, 4, 5, 5, 5, 5};

  static constexpr std::array<std::uint8_t, 256> kCycles = {
      /* 0  1  2  3  4  5  6  7  8  9  A  B  C  D  E  F */
      /*0*/ 4, 2, 4, 4, 3, 3, 2, 2, 3, 3, 2, 2, 2, 2, 2, 2,
      /*1*/ 2, 2, 4, 4, 4, 4, 2, 2, 4, 2, 4, 2, 4, 4, 4, 4,
      /*2*/ 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3,
      /*3*/ 3, 3, 4, 4, 3, 3, 3, 3, 5, 5, 3, 10, 4, 10, 9, 12,
      /*4*/ 2, 4, 4, 2, 2, 4, 2, 2, 2, 2, 2, 4, 2, 2, 4, 2,
      /*5*/ 2, 4, 4, 2, 2, 4, 2, 2, 2, 2, 2, 4, 2, 2, 4, 2,
      /*6*/ 6, 4, 4, 6, 6, 4, 6, 6, 6, 6, 6, 4, 6, 6, 3, 6,
      /*7*/ 6, 4, 4, 6, 6, 4, 6, 6, 6, 6, 6, 4, 6, 6, 3, 6,
      /*8*/ 2, 2, 2, 4, 2, 2, 2, 2, 2, 2, 2, 2, 4, 6, 3, 3,
      /*9*/ 3, 3, 3, 5, 3, 3, 3, 3, 3, 3, 3, 3, 5, 5, 4, 4,
      /*A*/ 4, 4, 4, 6, 4, 4, 4, 4, 4, 4, 4, 4, 6, 6, 5, 5,
      /*B*/ 4, 4, 4, 6, 4, 4, 4, 4, 4, 4, 4, 4, 6, 6, 5, 5,
      /*C*/ 2, 2, 2, 4, 2, 2, 2, 2, 2, 2, 2, 2, 3, 4, 3, 3,
      /*D*/ 3, 3, 3, 5, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4,
      /*E*/ 4, 4, 4, 6, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5,
      /*F*/ 4, 4, 4, 6, 4, 4, 4, 4, 4, 4, 4, 4, 5, 5, 5, 5};

  // Motorola's data sheet for the MC6800. A code without an instruction takes 2, as a NOP; the stores to an immediate
  // operand take what their shape would.
  static constexpr std::array<std::uint8_t, 256> kMc6800Cycles = {
      /* 0  1  2  3  4  5  6  7  8  9  A  B  C  D  E  F */
      /*0*/ 2, 2, 2, 2, 2, 2, 2, 2, 4, 4, 2, 2, 2, 2, 2, 2,
      /*1*/ 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2,
      /*2*/ 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4,
      /*3*/ 4, 4, 4, 4, 4, 4, 4, 4, 2, 5, 2, 10, 2, 2, 9, 12,
      /*4*/ 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2,
      /*5*/ 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2,
      /*6*/ 7, 2, 2, 7, 7, 2, 7, 7, 7, 7, 7, 2, 7, 7, 4, 7,
      /*7*/ 6, 2, 2, 6, 6, 2, 6, 6, 6, 6, 6, 2, 6, 6, 3, 6,
      /*8*/ 2, 2, 2, 2, 2, 2, 2, 3, 2, 2, 2, 2, 3, 8, 3, 4,
      /*9*/ 3, 3, 3, 2, 3, 3, 3, 4, 3, 3, 3, 3, 4, 2, 4, 5,
      /*A*/ 5, 5, 5, 2, 5, 5, 5, 6, 5, 5, 5, 5, 6, 8, 6, 7,
      /*B*/ 4, 4, 4, 2, 4, 4, 4, 5, 4, 4, 4, 4, 5, 9, 5, 6,
      /*C*/ 2, 2, 2, 2, 2, 2, 2, 3, 2, 2, 2, 2, 2, 2, 3, 4,
      /*D*/ 3, 3, 3, 2, 3, 3, 3, 4, 3, 3, 3, 3, 2, 2, 4, 5,
      /*E*/ 5, 5, 5, 2, 5, 5, 5, 6, 5, 5, 5, 5, 2, 2, 6, 7,
      /*F*/ 4, 4, 4, 2, 4, 4, 4, 5, 4, 4, 4, 4, 2, 2, 5, 6};

  static constexpr std::uint8_t kCcAlwaysSet = Mc6800 ? 0xC0 : 0;

  // ---- resets ----
  void power_on_registers() {
    port_ddr_.fill(0);
    port_data_.fill(0);
    port2_written_ = false;
    p3csr_ = 0;
    pending_isf_clear_ = false;
    port3_latched_ = false;
    is3_level_ = false;
    is3_pending_ = false;
    tcsr_ = 0;
    pending_tcsr_ = 0;
    counter_ = 0;
    output_compare_ = 0xFFFF;
    input_capture_ = 0;
    latch09_ = 0;
    ram_ctrl_ = 0;
    rmcr_ = 0;
    trcsr_ = 0;
    rdr_ = 0;
    tdr_ = 0;
    rsr_ = 0;
    tshr_ = 0;
    rxbits_ = 0;
    txbits_ = 0;
    txstate_ = kTxStateInit;
    trcsr_read_tdre_ = false;
    trcsr_read_orfe_ = false;
    trcsr_read_rdrf_ = false;
    tx_ = 1;
    sci_clocks_ = 0;
    sci_divisor_ = 0;
    cycles_total_ = 0;
    last_txd_ = 1;
    rx_clocks_ = 0;
    rx_wait_ = 0;
    rx_queue_head_ = 0;
    rx_queue_count_ = 0;
    reset_extended_io();
  }
  void reset_extended_io() {
    tcsr2_ = 0;
    pending_tcsr2_ = 0;
    output_compare_2_ = 0xFFFF;
    tcsr3_ = 0;
    timer_2_ = 0;
    timer_2_limit_ = 0xFF;
    more_compares_.fill(0xFFFF);
    tcr2_ = 0;
    tsr_ = 0;
    pending_tsr_ = 0;
  }
  void reset_io() {
    port_ddr_.fill(0);
    p3csr_ = 0;
    pending_isf_clear_ = false;
    port2_written_ = false;
    port3_latched_ = false;
    is3_level_ = false;
    is3_pending_ = false;
    tcsr_ = 0;
    pending_tcsr_ = 0;
    counter_ = 0;
    output_compare_ = 0xFFFF;
    input_capture_ = 0;
    if constexpr (ExtendedIo) {
      ram_ctrl_ = static_cast<std::uint8_t>((ram_ctrl_ & 0x80) | 0x7C);
      rmcr_ = 0;
    } else {
      ram_ctrl_ |= 0x40;
    }
    reset_extended_io();
    latch09_ = 0;
    trcsr_ = kTrcsrTdre;
    txstate_ = kTxStateInit;
    txbits_ = rxbits_ = 0;
    tx_ = 1;
    trcsr_read_tdre_ = trcsr_read_orfe_ = trcsr_read_rdrf_ = false;
    sci_clocks_ = 0;
    sci_divisor_ = 0;
    last_txd_ = 1;
    rx_clocks_ = 0;
    rx_wait_ = 0;
    rx_queue_head_ = 0;
    rx_queue_count_ = 0;
  }

  // ---- the bus ----
  std::uint8_t fetch8() { return read8(PC++); }
  std::uint16_t fetch16() {
    const std::uint16_t hi = read8(PC++);
    return static_cast<std::uint16_t>((hi << 8) | read8(PC++));
  }
  std::uint8_t read8(std::uint16_t a) {
    if constexpr (Mc6800) {
      return link_.read(a);
    } else {
      return read_family(a);
    }
  }
  std::uint8_t read_family(std::uint16_t a) {
    if (a < 0x20) {
      return io_read(a, true);
    }
    if (a >= kRamStart && a <= 0xFF) {
      return internal_ram_[static_cast<std::size_t>(a - kRamStart)];
    }
    if (a < kInternalEnd) {
      return 0xFF;
    }
    return link_.read(a);
  }
  void write8(std::uint16_t a, std::uint8_t v) {
    if constexpr (Mc6800) {
      link_.write(a, v);
    } else {
      write_family(a, v);
    }
  }
  void write_family(std::uint16_t a, std::uint8_t v) {
    if (a < 0x20) {
      io_write(a, v);
      return;
    }
    if (a >= kRamStart && a <= 0xFF) {
      internal_ram_[static_cast<std::size_t>(a - kRamStart)] = v;
      return;
    }
    if (a < kInternalEnd) {
      return;
    }
    link_.write(a, v);
  }
  std::uint16_t read16(std::uint16_t a) {
    const std::uint16_t hi = read8(a);
    return static_cast<std::uint16_t>((hi << 8) | read8(static_cast<std::uint16_t>(a + 1)));
  }
  void write16(std::uint16_t a, std::uint16_t v) {
    write8(a, static_cast<std::uint8_t>(v >> 8));
    write8(static_cast<std::uint16_t>(a + 1), static_cast<std::uint8_t>(v));
  }
  void push8(std::uint8_t v) {
    write8(S, v);
    --S;
  }
  std::uint8_t pull8() {
    ++S;
    return read8(S);
  }
  void push16(std::uint16_t v) {
    write8(S, static_cast<std::uint8_t>(v));
    --S;
    write8(S, static_cast<std::uint8_t>(v >> 8));
    --S;
  }
  std::uint16_t pull16() {
    ++S;
    const std::uint16_t hi = read8(S);
    ++S;
    return static_cast<std::uint16_t>((hi << 8) | read8(S));
  }

  // ---- condition codes (MAME's SET_FLAGS8/16 macros) ----
  void clr(std::uint8_t mask) { CC = static_cast<std::uint8_t>(CC & ~mask); }
  void set_n8(std::uint32_t r) { if ((r & 0x80) != 0) { CC |= CC_N; } }
  void set_z8(std::uint32_t r) { if ((r & 0xFF) == 0) { CC |= CC_Z; } }
  void set_n16(std::uint32_t r) { if ((r & 0x8000) != 0) { CC |= CC_N; } }
  void set_z16(std::uint32_t r) { if ((r & 0xFFFF) == 0) { CC |= CC_Z; } }
  void set_c8(std::uint32_t r) { if ((r & 0x100) != 0) { CC |= CC_C; } }
  void set_v8(std::uint32_t a, std::uint32_t b, std::uint32_t r) {
    if (((a ^ b ^ r ^ (r >> 1)) & 0x80) != 0) { CC |= CC_V; }
  }
  void set_v16(std::uint32_t a, std::uint32_t b, std::uint32_t r) {
    if (((a ^ b ^ r ^ (r >> 1)) & 0x8000) != 0) { CC |= CC_V; }
  }
  void set_c16(std::uint32_t r) { if ((r & 0x10000) != 0) { CC |= CC_C; } }
  void set_h(std::uint32_t a, std::uint32_t b, std::uint32_t r) {
    if (((a ^ b ^ r) & 0x10) != 0) { CC |= CC_H; }
  }
  void set_flags8(std::uint32_t a, std::uint32_t b, std::uint32_t r) {
    set_n8(r);
    set_z8(r);
    set_v8(a, b, r);
    set_c8(r);
  }
  void set_flags16(std::uint32_t a, std::uint32_t b, std::uint32_t r) {
    set_n16(r);
    set_z16(r);
    set_v16(a, b, r);
    set_c16(r);
  }
  void set_nz8(std::uint32_t r) {
    set_n8(r);
    set_z8(r);
  }
  void set_nz16(std::uint32_t r) {
    set_n16(r);
    set_z16(r);
  }
  [[nodiscard]] bool nxorv() const { return ((CC & 0x08) ^ ((CC & 0x02) << 2)) != 0; }
  [[nodiscard]] bool nxorc() const { return ((CC & 0x08) ^ ((CC & 0x01) << 3)) != 0; }

  // ---- the ALU ----
  std::uint8_t op_sub8(std::uint8_t a, std::uint8_t b, bool with_carry) {
    const std::uint32_t r = static_cast<std::uint32_t>(a) - b - (with_carry && (CC & CC_C) != 0 ? 1u : 0u);
    clr(CC_N | CC_Z | CC_V | CC_C);
    set_flags8(a, b, r);
    return static_cast<std::uint8_t>(r);
  }
  void op_cmp8(std::uint8_t a, std::uint8_t b) {
    const std::uint32_t r = static_cast<std::uint32_t>(a) - b;
    clr(CC_N | CC_Z | CC_V | CC_C);
    set_flags8(a, b, r);
  }
  std::uint8_t op_add8(std::uint8_t a, std::uint8_t b, bool with_carry) {
    const std::uint32_t r = static_cast<std::uint32_t>(a) + b + (with_carry && (CC & CC_C) != 0 ? 1u : 0u);
    clr(CC_H | CC_N | CC_Z | CC_V | CC_C);
    set_flags8(a, b, r);
    set_h(a, b, r);
    return static_cast<std::uint8_t>(r);
  }
  void op_and8(std::uint8_t& dst, std::uint8_t v) {
    dst = static_cast<std::uint8_t>(dst & v);
    clr(CC_N | CC_Z | CC_V);
    set_nz8(dst);
  }
  void op_bit8(std::uint8_t a, std::uint8_t b) {
    const std::uint32_t r = a & b;
    clr(CC_N | CC_Z | CC_V);
    set_nz8(r);
  }
  void op_ld8(std::uint8_t& dst, std::uint8_t v) {
    dst = v;
    clr(CC_N | CC_Z | CC_V);
    set_nz8(dst);
  }
  void op_eor8(std::uint8_t& dst, std::uint8_t v) {
    dst = static_cast<std::uint8_t>(dst ^ v);
    clr(CC_N | CC_Z | CC_V);
    set_nz8(dst);
  }
  void op_or8(std::uint8_t& dst, std::uint8_t v) {
    dst = static_cast<std::uint8_t>(dst | v);
    clr(CC_N | CC_Z | CC_V);
    set_nz8(dst);
  }
  std::uint8_t op_neg8(std::uint8_t v) {
    const std::uint32_t r = static_cast<std::uint16_t>(-static_cast<int>(v));
    clr(CC_N | CC_Z | CC_V | CC_C);
    set_flags8(0, v, r);
    return static_cast<std::uint8_t>(r);
  }
  std::uint8_t op_com8(std::uint8_t v) {
    const std::uint8_t r = static_cast<std::uint8_t>(~v);
    clr(CC_N | CC_Z | CC_V);
    set_nz8(r);
    CC |= CC_C;
    return r;
  }
  std::uint8_t op_lsr8(std::uint8_t v) {
    clr(CC_N | CC_Z | CC_V | CC_C);
    if ((v & 0x01) != 0) { CC |= CC_C; }
    const std::uint8_t r = static_cast<std::uint8_t>(v >> 1);
    set_z8(r);
    if (nxorc()) { CC |= CC_V; }
    return r;
  }
  std::uint8_t op_ror8(std::uint8_t v) {
    const std::uint8_t r = static_cast<std::uint8_t>(((CC & CC_C) << 7) | (v >> 1));
    clr(CC_N | CC_Z | CC_V | CC_C);
    if ((v & 0x01) != 0) { CC |= CC_C; }
    set_nz8(r);
    if (nxorc()) { CC |= CC_V; }
    return r;
  }
  std::uint8_t op_asr8(std::uint8_t v) {
    clr(CC_N | CC_Z | CC_V | CC_C);
    if ((v & 0x01) != 0) { CC |= CC_C; }
    std::uint8_t r = static_cast<std::uint8_t>(v >> 1);
    r = static_cast<std::uint8_t>(r | ((r & 0x40) << 1));
    set_nz8(r);
    if (nxorc()) { CC |= CC_V; }
    return r;
  }
  std::uint8_t op_lsl8(std::uint8_t v) {
    const std::uint32_t r = static_cast<std::uint32_t>(v) << 1;
    clr(CC_N | CC_Z | CC_V | CC_C);
    set_flags8(v, v, r);
    return static_cast<std::uint8_t>(r);
  }
  std::uint8_t op_rol8(std::uint8_t v) {
    const std::uint32_t r = (static_cast<std::uint32_t>(v) << 1) | (CC & CC_C);
    clr(CC_N | CC_Z | CC_V | CC_C);
    set_flags8(v, v, r);
    return static_cast<std::uint8_t>(r);
  }
  std::uint8_t op_dec8(std::uint8_t v) {
    const std::uint8_t r = static_cast<std::uint8_t>(v - 1);
    clr(CC_N | CC_Z | CC_V);
    set_n8(r);
    set_z8(r);
    if (r == 0x7F) { CC |= CC_V; }
    return r;
  }
  std::uint8_t op_inc8(std::uint8_t v) {
    const std::uint8_t r = static_cast<std::uint8_t>(v + 1);
    clr(CC_N | CC_Z | CC_V);
    set_n8(r);
    set_z8(r);
    if (r == 0x80) { CC |= CC_V; }
    return r;
  }
  void op_tst8(std::uint8_t v) {
    clr(CC_N | CC_Z | CC_V | CC_C);
    set_nz8(v);
  }
  void op_daa() {
    const std::uint8_t msn = static_cast<std::uint8_t>(A & 0xF0);
    const std::uint8_t lsn = static_cast<std::uint8_t>(A & 0x0F);
    std::uint16_t cf = 0;
    if (lsn > 0x09 || (CC & CC_H) != 0) { cf |= 0x06; }
    if (msn > 0x80 && lsn > 0x09) { cf |= 0x60; }
    if (msn > 0x90 || (CC & CC_C) != 0) { cf |= 0x60; }
    const std::uint32_t t = cf + A;
    clr(CC_N | CC_Z | CC_V);
    set_nz8(t);
    set_c8(t);
    A = static_cast<std::uint8_t>(t);
  }

  // ---- effective addresses ----
  [[nodiscard]] static std::uint16_t sign_extend8(std::uint8_t v) {
    return static_cast<std::uint16_t>(((v & 0x80) != 0) ? (v | 0xFF00) : v);
  }
  std::uint16_t ea_direct() { return fetch8(); }
  std::uint16_t ea_indexed() { return static_cast<std::uint16_t>(X + fetch8()); }
  std::uint16_t ea_extended() { return fetch16(); }
  std::uint16_t memory_ea(unsigned mode) {
    switch (mode & 3u) {
    case 1: return ea_direct();
    case 2: return ea_indexed();
    default: return ea_extended();
    }
  }

  // ---- interrupts ----
  [[nodiscard]] bool interrupt_requested() const {
    if constexpr (ExtendedIo) {
      return irq_ && (ram_ctrl_ & kRcrIrq1Enable) != 0;
    }
    return irq_;
  }
  bool take_pending_interrupt(bool from_wai) {
    if (nmi_pending_) {
      nmi_pending_ = false;
      enter_interrupt(kVecNmi, from_wai);
      return true;
    }
    if (interrupt_requested()) {
      if ((CC & CC_I) == 0) {
        enter_interrupt(kVecIrq, from_wai);
        return true;
      }
      return false;  // MAME: an asserted external IRQ diverts the check from IRQ2
    }
    if constexpr (Mc6800) {
      return false;
    }
    const std::uint16_t vector = irq2_vector();
    if (vector != 0 && (CC & CC_I) == 0) {
      enter_interrupt(vector, from_wai);
      return true;
    }
    return false;
  }
  [[nodiscard]] std::uint16_t irq2_vector() const {
    if ((p3csr_ & (kP3csrIs3Enable | kP3csrIs3Flag)) == (kP3csrIs3Enable | kP3csrIs3Flag)) {
      return kVecIrq;
    }
    if ((tcsr_ & (kTcsrEici | kTcsrIcf)) == (kTcsrEici | kTcsrIcf)) {
      return kVecIci;
    }
    if ((tcsr_ & (kTcsrEoci | kTcsrOcf)) == (kTcsrEoci | kTcsrOcf)) {
      return kVecOci;
    }
    if constexpr (ExtendedIo) {
      if ((tcsr2_ & (kTcsr2Eoci2 | kTcsr2Ocf2)) == (kTcsr2Eoci2 | kTcsr2Ocf2)) {
        return kVecOci;
      }
    }
    if constexpr (ThreeCompares) {
      if ((tcr2_ & tsr_) != 0) {
        return kVecOci;
      }
    }
    if ((tcsr_ & (kTcsrEtoi | kTcsrTof)) == (kTcsrEtoi | kTcsrTof)) {
      return kVecToi;
    }
    if constexpr (ExtendedIo) {
      if ((tcsr3_ & (kTcsr3Ecmi | kTcsr3Cmf)) == (kTcsr3Ecmi | kTcsr3Cmf)) {
        return kVecCmi;
      }
      if (irq2_ && (ram_ctrl_ & kRcrIrq2Enable) != 0) {
        return kVecIrq2;
      }
    }
    if (((trcsr_ & (kTrcsrRie | kTrcsrRdrf)) == (kTrcsrRie | kTrcsrRdrf)) ||
        ((trcsr_ & (kTrcsrRie | kTrcsrOrfe)) == (kTrcsrRie | kTrcsrOrfe)) ||
        ((trcsr_ & (kTrcsrTie | kTrcsrTdre)) == (kTrcsrTie | kTrcsrTdre))) {
      return kVecSci;
    }
    return 0;
  }
  void enter_interrupt(std::uint16_t vector, bool from_wai) {
    if (!from_wai) {
      push16(PC);
      push16(X);
      push8(A);
      push8(B);
      push8(CC);
    } else {
      waiting_ = false;
    }
    CC |= CC_I;
    link_.interrupt_taken(vector);
    PC = read16(vector);
  }

  void process_is3() {
    if (!is3_pending_) {
      return;
    }
    is3_pending_ = false;
    if (!port3_latched_ && (p3csr_ & kP3csrLe) != 0) {
      const std::uint8_t ddr = port_ddr_[2];
      port_data_[2] = static_cast<std::uint8_t>((link_.port_in(2) & ~ddr) | (port_data_[2] & ddr));
      port3_latched_ = true;
      p3csr_ |= kP3csrIs3Flag;
    }
  }

  // ---- the timer ----
  void advance_cycles(int cycles) {
    if constexpr (Mc6800) {
      cycles_total_ += cycles;
    } else {
      advance_timer(cycles);
    }
  }
  void advance_timer(int cycles) {
    for (int i = 0; i < cycles; ++i) {
      ++cycles_total_;
      const bool wrapped = counter_ == 0xFFFF;
      counter_ = static_cast<std::uint16_t>(counter_ + 1);
      if (counter_ == output_compare_) {
        tcsr_ |= kTcsrOcf;
        pending_tcsr_ |= kTcsrOcf;
        output_compare_changed();
      }
      if constexpr (ExtendedIo) {
        check_second_compare();
        clock_timer_2();
      }
      if constexpr (ThreeCompares) {
        check_more_compares();
      }
      if (wrapped) {
        tcsr_ |= kTcsrTof;
        pending_tcsr_ |= kTcsrTof;
      }
      if (sci_divisor_ > 0) {
        ++sci_clocks_;
        if (sci_clocks_ >= sci_divisor_) {
          sci_clocks_ = 0;
          sci_tick();
        }
        if constexpr (kStartBitSync) {
          clock_receiver();
        }
      }
    }
  }
  void clock_receiver() {
    constexpr int kLooks = 8; // in a bit
    if (++rx_clocks_ < sci_divisor_ / kLooks) {
      return;
    }
    rx_clocks_ = 0;
    if ((trcsr_ & kTrcsrRe) == 0) {
      rx_wait_ = 0;
      return;
    }
    const auto bit = serial_rx();
    if (rx_wait_ == 0) { // between bytes
      if (bit == 0 || (trcsr_ & kTrcsrWu) != 0) {
        rx_wait_ = kLooks / 2;
      }
      return;
    }
    if (--rx_wait_ == 0) {
      process_serial_rx_bit(bit);
      rx_wait_ = rxbits_ != kSerialStart || (trcsr_ & kTrcsrWu) != 0 ? kLooks : 0;
    }
  }
  void check_second_compare() {
    if (counter_ != output_compare_2_) {
      return;
    }
    tcsr2_ |= kTcsr2Ocf2;
    pending_tcsr2_ |= kTcsr2Ocf2;
    if ((tcsr2_ & kTcsr2Oe2) != 0) {
      set_port2_bit(0x20, (tcsr2_ & kTcsr2Olvl2) != 0);
    }
  }
  void check_more_compares() {
    for (std::size_t which = 0; which < more_compares_.size(); ++which) {
      if (counter_ == more_compares_[which]) {
        const auto flag = static_cast<std::uint8_t>(kTsrOcf2 << which);
        tsr_ |= flag;
        pending_tsr_ |= flag;
      }
    }
  }
  // The 8-bit timer counts E, E/8 or E/128 up to its constant.
  void clock_timer_2() {
    static constexpr std::array<std::int64_t, 4> kPrescaler = {0, 7, 127, -1}; // 3: the external clock, not modelled
    const std::int64_t mask = kPrescaler[tcsr3_ & kTcsr3Clock];
    if ((tcsr3_ & kTcsr3Enable) == 0 || mask < 0 || (cycles_total_ & mask) != 0) {
      return;
    }
    if (timer_2_ != timer_2_limit_) {
      ++timer_2_;
      return;
    }
    timer_2_ = 0;
    tcsr3_ |= kTcsr3Cmf;
    switch ((tcsr3_ & kTcsr3Output) >> 2) {
    case 1: set_port2_bit(0x40, (port_data_[1] & 0x40) == 0); break;
    case 2: set_port2_bit(0x40, false); break;
    case 3: set_port2_bit(0x40, true); break;
    default: break;
    }
    constexpr int kSerialPeriods = 32;
    if ((rmcr_ & kRmcrTimer2) != 0 && (trcsr_ & (kTrcsrTe | kTrcsrRe)) != 0) {
      ++sci_clocks_;
      if (sci_clocks_ >= kSerialPeriods) {
        sci_clocks_ = 0;
        sci_tick();
      }
    }
  }
  void set_port2_bit(std::uint8_t bit, bool high) {
    port_data_[1] = static_cast<std::uint8_t>(high ? port_data_[1] | bit : port_data_[1] & ~bit);
    port2_written_ = true;
    write_port2();
  }
  void output_compare_changed() {
    if constexpr (ExtendedIo) {
      if ((tcsr2_ & kTcsr2Oe1) != 0) {
        set_port2_bit(0x02, (tcsr_ & kTcsrOlvl) != 0);
      }
    } else if ((port_ddr_[1] & 0x02) != 0) {
      port_data_[1] = static_cast<std::uint8_t>((port_data_[1] & ~0x02) | ((tcsr_ & kTcsrOlvl) << 1));
      port2_written_ = true;
      write_port2();
    }
  }
  void check_compare_after_write() {
    if (counter_ == output_compare_) {
      tcsr_ |= kTcsrOcf;
      pending_tcsr_ |= kTcsrOcf;
      output_compare_changed();
    }
  }

  // ---- the ports ----
  void update_port(unsigned port, std::uint8_t value) {
    link_.port_out(static_cast<int>(port), value, port_ddr_[port]);
  }
  std::uint8_t p1_data_r() const {
    const std::uint8_t ddr = port_ddr_[0];
    if (ddr == 0xFF) {
      return port_data_[0];
    }
    return static_cast<std::uint8_t>((link_.port_in(0) & ~ddr) | (port_data_[0] & ddr));
  }
  void p1_data_w(std::uint8_t data) {
    port_data_[0] = data;
    update_port(0, static_cast<std::uint8_t>((port_data_[0] & port_ddr_[0]) | (port_ddr_[0] ^ 0xFF)));
  }
  std::uint8_t p2_data_r() const {
    const std::uint8_t ddr = port_ddr_[1];
    if (ddr == 0xFF) {
      return port_data_[1];
    }
    return static_cast<std::uint8_t>((link_.port_in(1) & ~ddr) | (port_data_[1] & ddr));
  }
  void p2_data_w(std::uint8_t data) {
    port_data_[1] = data;
    port2_written_ = true;
    write_port2();
  }
  void write_port2() {
    if (!port2_written_) {
      return;
    }
    std::uint8_t data = port_data_[1];
    constexpr std::uint8_t kPins = ExtendedIo ? 0xFF : 0x1F;
    std::uint8_t ddr = static_cast<std::uint8_t>(port_ddr_[1] & kPins);
    if (ddr != kPins && ddr != 0) {
      data = static_cast<std::uint8_t>((port_data_[1] & ddr) | (ddr ^ 0xFF));
    }
    if ((trcsr_ & kTrcsrTe) != 0) {
      data = static_cast<std::uint8_t>((data & 0xEF) | (tx_ << 4));
      ddr = static_cast<std::uint8_t>(ddr | 0x10);
    }
    data = static_cast<std::uint8_t>(data & kPins);
    if constexpr (kTimedSerial) {
      const bool high = (data & 0x10) != 0;
      if (static_cast<int>(high) != last_txd_) {
        last_txd_ = high ? 1 : 0;
        link_.serial_tx_event(high, cycles_total_);
      }
    }
    link_.port_out(1, data, ddr);
  }
  std::uint8_t p3_data_r(bool effects) {
    if (effects) {
      if (pending_isf_clear_) {
        p3csr_ = static_cast<std::uint8_t>(p3csr_ & ~kP3csrIs3Flag);
        pending_isf_clear_ = false;
      }
      if ((p3csr_ & kP3csrOss) == 0) {
        os3(true); // OSS clear: a port 3 read strikes OS3 (MAME's p3_data_r)
      }
    }
    const std::uint8_t ddr = port_ddr_[2];
    std::uint8_t data;
    if ((p3csr_ & kP3csrLe) != 0 || ddr == 0xFF) {
      data = port_data_[2];
    } else {
      data = static_cast<std::uint8_t>((link_.port_in(2) & ~ddr) | (port_data_[2] & ddr));
    }
    if (effects) {
      port3_latched_ = false;
      if ((p3csr_ & kP3csrOss) == 0) {
        os3(false);
      }
    }
    return data;
  }
  void p3_data_w(std::uint8_t data) {
    if (pending_isf_clear_) {
      p3csr_ = static_cast<std::uint8_t>(p3csr_ & ~kP3csrIs3Flag);
      pending_isf_clear_ = false;
    }
    if ((p3csr_ & kP3csrOss) != 0) {
      os3(true); // OSS set: a port 3 write strikes OS3 (MAME's p3_data_w)
    }
    port_data_[2] = data;
    update_port(2, static_cast<std::uint8_t>((port_data_[2] & port_ddr_[2]) | (port_ddr_[2] ^ 0xFF)));
    if ((p3csr_ & kP3csrOss) != 0) {
      os3(false);
    }
  }
  // OS3 (the OS3 strobe on SC2) to a Link that wires it (the Adam's master 6801 DMA); other Links have none.
  void os3(bool level) {
    if constexpr (requires(Link& l, bool b) { l.os3(b); }) {
      link_.os3(level);
    }
  }
  std::uint8_t p3_csr_r(bool effects) {
    if (effects && (p3csr_ & kP3csrIs3Flag) != 0) {
      pending_isf_clear_ = true;
    }
    return p3csr_;
  }
  void p3_csr_w(std::uint8_t data) {
    p3csr_ = static_cast<std::uint8_t>((p3csr_ & kP3csrIs3Flag) | (data & ~kP3csrIs3Flag));
  }
  std::uint8_t p4_data_r() const {
    const std::uint8_t ddr = port_ddr_[3];
    if (ddr == 0xFF) {
      return port_data_[3];
    }
    return static_cast<std::uint8_t>((link_.port_in(3) & ~ddr) | (port_data_[3] & ddr));
  }
  void p4_data_w(std::uint8_t data) {
    port_data_[3] = data;
    update_port(3, static_cast<std::uint8_t>((port_data_[3] & port_ddr_[3]) | (port_ddr_[3] ^ 0xFF)));
  }

  // ---- the timer registers ----
  std::uint8_t tcsr_r(bool effects) {
    if (effects) {
      pending_tcsr_ = 0;
    }
    return tcsr_;
  }
  // ExtendedIo: it shows the first timer's capture and compare flags too, and a look at them counts here as there.
  std::uint8_t tcsr2_r(bool effects) {
    if (effects) {
      pending_tcsr_ = static_cast<std::uint8_t>(pending_tcsr_ & ~(kTcsrIcf | kTcsrOcf));
      pending_tcsr2_ = 0;
    }
    return peek_tcsr2();
  }
  [[nodiscard]] std::uint8_t peek_tcsr2() const {
    return static_cast<std::uint8_t>(tcsr2_ | (tcsr_ & (kTcsrIcf | kTcsrOcf)) | 0x10);
  }
  void write_second_compare(std::uint16_t value) {
    if ((pending_tcsr2_ & kTcsr2Ocf2) == 0) {
      tcsr2_ = static_cast<std::uint8_t>(tcsr2_ & ~kTcsr2Ocf2);
    }
    output_compare_2_ = value;
  }
  // ThreeCompares: a look at the status register counts for the first timer's flags too.
  std::uint8_t tsr_r(bool effects) {
    if (effects) {
      pending_tcsr_ = 0;
      pending_tsr_ = 0;
    }
    return peek_tsr();
  }
  [[nodiscard]] std::uint8_t peek_tsr() const {
    return static_cast<std::uint8_t>(tsr_ | kTsrUnused | ((tcsr_ & kTcsrTof) != 0 ? kTsrTof : 0) |
                                     ((tcsr_ & kTcsrOcf) != 0 ? kTsrOcf1 : 0) |
                                     ((tcsr_ & kTcsrIcf) != 0 ? kTsrIcf1 : 0));
  }
  void write_more_compares(std::uint16_t a, std::uint8_t value) {
    const std::size_t which = (a - 0x1Au) / 2;
    const auto flag = static_cast<std::uint8_t>(kTsrOcf2 << which);
    if ((pending_tsr_ & flag) == 0) {
      tsr_ = static_cast<std::uint8_t>(tsr_ & ~flag);
    }
    std::uint16_t& compare = more_compares_[which];
    compare = static_cast<std::uint16_t>((a & 1) == 0 ? (value << 8) | (compare & 0xFF) : (compare & 0xFF00) | value);
    if (counter_ == compare) {
      tsr_ |= flag;
      pending_tsr_ |= flag;
    }
  }
  // Its flag can only be cleared.
  void tcsr3_w(std::uint8_t data) {
    tcsr3_ = static_cast<std::uint8_t>((data & 0x7F) | (tcsr3_ & data & kTcsr3Cmf));
  }
  void tcsr_w(std::uint8_t data) {
    data = static_cast<std::uint8_t>(data & 0x1F);
    tcsr_ = static_cast<std::uint8_t>(data | (tcsr_ & 0xE0));
    pending_tcsr_ = static_cast<std::uint8_t>(pending_tcsr_ & tcsr_);
  }
  std::uint8_t ch_r(bool effects) {
    if (effects && (pending_tcsr_ & kTcsrTof) == 0) {
      tcsr_ = static_cast<std::uint8_t>(tcsr_ & ~kTcsrTof);
    }
    return static_cast<std::uint8_t>(counter_ >> 8);
  }
  std::uint8_t cl_r() const { return static_cast<std::uint8_t>(counter_ & 0xFF); }
  void ch_w(std::uint8_t data) {
    latch09_ = data;
    counter_ = 0xFFF8;
  }
  void cl_w(std::uint8_t data) {
    counter_ = static_cast<std::uint16_t>((latch09_ << 8) | data);
    check_compare_after_write();
  }
  std::uint8_t ocrh_r() const { return static_cast<std::uint8_t>(output_compare_ >> 8); }
  std::uint8_t ocrl_r() const { return static_cast<std::uint8_t>(output_compare_ & 0xFF); }
  void ocrh_w(std::uint8_t data) {
    if ((pending_tcsr_ & kTcsrOcf) == 0) {
      tcsr_ = static_cast<std::uint8_t>(tcsr_ & ~kTcsrOcf);
    }
    output_compare_ = static_cast<std::uint16_t>((data << 8) | (output_compare_ & 0xFF));
    check_compare_after_write();
  }
  void ocrl_w(std::uint8_t data) {
    if ((pending_tcsr_ & kTcsrOcf) == 0) {
      tcsr_ = static_cast<std::uint8_t>(tcsr_ & ~kTcsrOcf);
    }
    output_compare_ = static_cast<std::uint16_t>((output_compare_ & 0xFF00) | data);
    check_compare_after_write();
  }
  std::uint8_t icrh_r(bool effects) {
    if (effects && (pending_tcsr_ & kTcsrIcf) == 0) {
      tcsr_ = static_cast<std::uint8_t>(tcsr_ & ~kTcsrIcf);
    }
    return static_cast<std::uint8_t>(input_capture_ >> 8);
  }
  std::uint8_t icrl_r() const { return static_cast<std::uint8_t>(input_capture_ & 0xFF); }

  // ---- the serial port (MAME's simplified clocked model) ----
  void set_rmcr(std::uint8_t data) {
    rmcr_ = data;
    switch ((rmcr_ & 0x0C) >> 2) {
    case 1:
    case 2: {
      static constexpr int kDivisors[4] = {16, 128, 1024, 4096};
      sci_divisor_ = kDivisors[rmcr_ & 0x03];
      break;
    }
    default:
      sci_divisor_ = 0;
      if constexpr (requires { link_.external_serial_divisor(); }) {
        if ((rmcr_ & 0x0C) == 0x0C) { // clocked from outside, eight pulses a bit
          sci_divisor_ = link_.external_serial_divisor();
        }
      }
      break;
    }
    if constexpr (ExtendedIo) {
      if ((rmcr_ & kRmcrTimer2) != 0) {
        sci_divisor_ = 0;
      }
    }
    sci_clocks_ = 0;
  }
  [[nodiscard]] std::uint8_t serial_rx() const {
    return static_cast<std::uint8_t>((link_.port_in(1) & 0x08) >> 3);
  }
  void sci_tick() {
    serial_transmit();
    if constexpr (kTimedSerial) {
      if ((trcsr_ & kTrcsrRe) != 0) {
        if (rx_queue_count_ < kRxQueueSize) {
          rx_queue_[static_cast<std::size_t>((rx_queue_head_ + rx_queue_count_) % kRxQueueSize)] = cycles_total_;
          ++rx_queue_count_;
        }
        return;
      }
    }
    if constexpr (!kStartBitSync) {
      serial_receive();
    }
  }
  void serial_transmit() {
    if ((trcsr_ & kTrcsrTe) == 0) {
      return;
    }
    const int old_tx = tx_;
    port_ddr_[1] = static_cast<std::uint8_t>(port_ddr_[1] | 0x10);
    switch (txstate_) {
    case kTxStateInit:
      tx_ = 1;
      ++txbits_;
      if (txbits_ == 10) {
        txstate_ = kTxStateReady;
        txbits_ = kSerialStart;
      }
      break;
    case kTxStateReady:
      if (txbits_ == kSerialStart) {
        if ((trcsr_ & kTrcsrTdre) != 0) {
          return;
        }
        tshr_ = tdr_;
        trcsr_ |= kTrcsrTdre;
        tx_ = 0;
        ++txbits_;
      } else if (txbits_ == kSerialStop) {
        tx_ = 1;
        txbits_ = kSerialStart;
      } else {
        tx_ = tshr_ & 0x01;
        tshr_ >>= 1;
        ++txbits_;
      }
      break;
    default:
      break;
    }
    if (old_tx != tx_) {
      port2_written_ = true;
      write_port2();
    }
  }
  void serial_receive() { process_serial_rx_bit(serial_rx()); }
  void process_serial_rx_bit(std::uint8_t bit) {
    if ((trcsr_ & kTrcsrRe) == 0) {
      return;
    }
    if ((trcsr_ & kTrcsrWu) != 0) {
      if (bit == 1) {
        ++rxbits_;
        if (rxbits_ == 10) {
          trcsr_ = static_cast<std::uint8_t>(trcsr_ & ~kTrcsrWu);
          rxbits_ = kSerialStart;
        }
      } else {
        rxbits_ = kSerialStart;
      }
      return;
    }
    if (rxbits_ == kSerialStart) {
      if (bit == 0) {
        ++rxbits_;
      }
    } else if (rxbits_ == kSerialStop) {
      if (bit == 1) {
        if ((trcsr_ & kTrcsrRdrf) != 0) {
          trcsr_ |= kTrcsrOrfe;
        } else if ((trcsr_ & kTrcsrOrfe) == 0) {
          rdr_ = rsr_;
          trcsr_ |= kTrcsrRdrf;
        }
      } else {
        if ((trcsr_ & kTrcsrOrfe) == 0) {
          rdr_ = rsr_;
        }
        trcsr_ = static_cast<std::uint8_t>((trcsr_ | kTrcsrOrfe) & ~kTrcsrRdrf);
      }
      rxbits_ = kSerialStart;
    } else {
      rsr_ = static_cast<std::uint8_t>((rsr_ >> 1) | (bit << 7));
      ++rxbits_;
    }
  }
  std::uint8_t sci_rmcr_r() const { return rmcr_; }
  void sci_rmcr_w(std::uint8_t data) { set_rmcr(data); }
  std::uint8_t sci_trcsr_r(bool effects) {
    if (effects) {
      if ((trcsr_ & kTrcsrTdre) != 0) { trcsr_read_tdre_ = true; }
      if ((trcsr_ & kTrcsrOrfe) != 0) { trcsr_read_orfe_ = true; }
      if ((trcsr_ & kTrcsrRdrf) != 0) { trcsr_read_rdrf_ = true; }
    }
    return trcsr_;
  }
  void sci_trcsr_w(std::uint8_t data) {
    if ((data & kTrcsrTe) != 0 && (trcsr_ & kTrcsrTe) == 0) {
      txstate_ = kTxStateInit;
      txbits_ = 0;
      tx_ = 1;
    }
    if ((data & kTrcsrRe) != 0 && (trcsr_ & kTrcsrRe) == 0) {
      rxbits_ = 0;
    }
    trcsr_ = static_cast<std::uint8_t>((trcsr_ & 0xE0) | (data & 0x1F));
  }
  std::uint8_t sci_rdr_r(bool effects) {
    if (effects) {
      if (trcsr_read_orfe_) {
        trcsr_read_orfe_ = false;
        trcsr_ = static_cast<std::uint8_t>(trcsr_ & ~kTrcsrOrfe);
      }
      if (trcsr_read_rdrf_) {
        trcsr_read_rdrf_ = false;
        trcsr_ = static_cast<std::uint8_t>(trcsr_ & ~kTrcsrRdrf);
      }
    }
    return rdr_;
  }
  void sci_tdr_w(std::uint8_t data) {
    if (trcsr_read_tdre_) {
      trcsr_read_tdre_ = false;
      trcsr_ = static_cast<std::uint8_t>(trcsr_ & ~kTrcsrTdre);
    }
    tdr_ = data;
  }

  // ---- the I/O registers (MAME's m6803 map) ----
  std::uint8_t io_read(std::uint16_t a, bool effects) {
    if constexpr (ExtendedIo) {
      switch (a) {
      case 0x0F: return tcsr2_r(effects);
      case 0x15: return link_.port_in(4);
      case 0x17: return static_cast<std::uint8_t>((link_.port_in(5) & ~port_ddr_[5]) | (port_data_[5] & port_ddr_[5]));
      default: break;
      }
      if (std::uint8_t value = 0; peek_extended_io(a, value)) {
        return value;
      }
    }
    if constexpr (ThreeCompares) {
      switch (a) {
      case 0x15: return ch_r(effects);
      case 0x19: return tsr_r(effects);
      default: break;
      }
      if (std::uint8_t value = 0; peek_more_compares(a, value)) {
        return value;
      }
    }
    switch (a) {
    case 0x00: return 0xFF;  // port 1 DDR is write-only
    case 0x01: return 0xFF;  // port 2 DDR
    case 0x02: return p1_data_r();
    case 0x03: return p2_data_r();
    case 0x04: return 0xFF;  // port 3 DDR
    case 0x05: return 0xFF;  // port 4 DDR
    case 0x06: return p3_data_r(effects);
    case 0x07: return p4_data_r();
    case 0x08: return tcsr_r(effects);
    case 0x09: return ch_r(effects);
    case 0x0A: return cl_r();
    case 0x0B: return ocrh_r();
    case 0x0C: return ocrl_r();
    case 0x0D: return icrh_r(effects);
    case 0x0E: return icrl_r();
    case 0x0F: return p3_csr_r(effects);
    case 0x10: return sci_rmcr_r();
    case 0x11: return sci_trcsr_r(effects);
    case 0x12: return sci_rdr_r(effects);
    case 0x13: return 0xFF;  // TDR is write-only
    case 0x14: return static_cast<std::uint8_t>(ram_ctrl_ | 0x3F);
    default: return 0xFF;
    }
  }
  // The ThreeCompares registers that a read doesn't change.
  [[nodiscard]] bool peek_more_compares(std::uint16_t a, std::uint8_t& value) const {
    if (a >= 0x1A && a <= 0x1D) {
      const std::uint16_t compare = more_compares_[(a - 0x1Au) / 2];
      value = static_cast<std::uint8_t>((a & 1) == 0 ? compare >> 8 : compare);
      return true;
    }
    switch (a) {
    case 0x16: value = cl_r(); return true;
    case 0x18: value = static_cast<std::uint8_t>(tcr2_ | kTcr2Unused); return true;
    default: return false;
    }
  }
  // The ExtendedIo registers that a read doesn't change.
  [[nodiscard]] bool peek_extended_io(std::uint16_t a, std::uint8_t& value) const {
    switch (a) {
    case 0x14: value = static_cast<std::uint8_t>(ram_ctrl_ | 0x30); return true;
    case 0x19: value = static_cast<std::uint8_t>(output_compare_2_ >> 8); return true;
    case 0x1A: value = static_cast<std::uint8_t>(output_compare_2_ & 0xFF); return true;
    case 0x1B: value = tcsr3_; return true;
    case 0x1D: value = timer_2_; return true;
    default: return false;
    }
  }
  [[nodiscard]] std::uint8_t io_read_peek(std::uint16_t a) const {
    if constexpr (ExtendedIo) {
      if (a == 0x0F) {
        return peek_tcsr2();
      }
      if (a == 0x17) {
        return port_data_[5];
      }
      if (std::uint8_t value = 0; peek_extended_io(a, value)) {
        return value;
      }
    }
    if constexpr (ThreeCompares) {
      if (a == 0x15) {
        return static_cast<std::uint8_t>(counter_ >> 8);
      }
      if (a == 0x19) {
        return peek_tsr();
      }
      if (std::uint8_t value = 0; peek_more_compares(a, value)) {
        return value;
      }
    }
    switch (a) {
    case 0x02: return static_cast<std::uint8_t>((port_data_[0] & port_ddr_[0]) | (port_ddr_[0] ^ 0xFF));
    case 0x03: return static_cast<std::uint8_t>((port_data_[1] & port_ddr_[1]) | (port_ddr_[1] ^ 0xFF));
    case 0x06: return port_data_[2];
    case 0x07: return port_data_[3];
    case 0x08: return tcsr_;
    case 0x09: return static_cast<std::uint8_t>(counter_ >> 8);
    case 0x0A: return static_cast<std::uint8_t>(counter_ & 0xFF);
    case 0x0B: return static_cast<std::uint8_t>(output_compare_ >> 8);
    case 0x0C: return static_cast<std::uint8_t>(output_compare_ & 0xFF);
    case 0x0D: return static_cast<std::uint8_t>(input_capture_ >> 8);
    case 0x0E: return static_cast<std::uint8_t>(input_capture_ & 0xFF);
    case 0x0F: return p3csr_;
    case 0x10: return rmcr_;
    case 0x11: return trcsr_;
    case 0x12: return rdr_;
    case 0x14: return static_cast<std::uint8_t>(ram_ctrl_ | 0x3F);
    default: return 0xFF;
    }
  }
  void io_write(std::uint16_t a, std::uint8_t v) {
    link_.io_write(a, v);
    if constexpr (ExtendedIo) {
      if (write_extended_io(a, v)) {
        return;
      }
    }
    if constexpr (ThreeCompares) {
      if (a >= 0x1A && a <= 0x1D) {
        write_more_compares(a, v);
        return;
      }
      switch (a) {
      case 0x15: ch_w(v); return;
      case 0x16: cl_w(v); return;
      case 0x18: tcr2_ = static_cast<std::uint8_t>(v & ~kTcr2Unused); return;
      default: break;
      }
    }
    switch (a) {
    case 0x00:
      if (port_ddr_[0] != v) {
        port_ddr_[0] = v;
        update_port(0, static_cast<std::uint8_t>((port_data_[0] & port_ddr_[0]) | (port_ddr_[0] ^ 0xFF)));
      }
      break;
    case 0x01:
      if (port_ddr_[1] != v) {
        port_ddr_[1] = v;
        write_port2();
      }
      break;
    case 0x02: p1_data_w(v); break;
    case 0x03: p2_data_w(v); break;
    case 0x04:
      if (port_ddr_[2] != v) {
        port_ddr_[2] = v;
        update_port(2, static_cast<std::uint8_t>((port_data_[2] & port_ddr_[2]) | (port_ddr_[2] ^ 0xFF)));
      }
      break;
    case 0x05:
      if (port_ddr_[3] != v) {
        port_ddr_[3] = v;
        update_port(3, static_cast<std::uint8_t>((port_data_[3] & port_ddr_[3]) | (port_ddr_[3] ^ 0xFF)));
      }
      break;
    case 0x06: p3_data_w(v); break;
    case 0x07: p4_data_w(v); break;
    case 0x08: tcsr_w(v); break;
    case 0x09: ch_w(v); break;
    case 0x0A: cl_w(v); break;
    case 0x0B: ocrh_w(v); break;
    case 0x0C: ocrl_w(v); break;
    case 0x0F: p3_csr_w(v); break;
    case 0x10: sci_rmcr_w(v); break;
    case 0x11: sci_trcsr_w(v); break;
    case 0x13: sci_tdr_w(v); break;
    case 0x14: ram_ctrl_ = v; break;
    default: break;
    }
  }

  // The registers that only the ExtendedIo chips have, or that differ there.
  bool write_extended_io(std::uint16_t a, std::uint8_t v) {
    switch (a) {
    case 0x01: { // one bit for port 2's bit 0, one for all the others
      const auto direction = static_cast<std::uint8_t>(((v & 1) != 0 ? 0x01 : 0) | ((v & 2) != 0 ? 0xFE : 0));
      if (port_ddr_[1] != direction) {
        port_ddr_[1] = direction;
        port2_written_ = true;
        write_port2();
      }
      return true;
    }
    case 0x0F:
      tcsr2_ = static_cast<std::uint8_t>((v & 0x0F) | (tcsr2_ & kTcsr2Ocf2));
      pending_tcsr2_ = static_cast<std::uint8_t>(pending_tcsr2_ & tcsr2_);
      return true;
    case 0x16:
      port_ddr_[5] = v;
      write_port_6();
      return true;
    case 0x17:
      port_data_[5] = v;
      write_port_6();
      return true;
    case 0x19: write_second_compare(static_cast<std::uint16_t>((v << 8) | (output_compare_2_ & 0xFF))); return true;
    case 0x1A: write_second_compare(static_cast<std::uint16_t>((output_compare_2_ & 0xFF00) | v)); return true;
    case 0x1B: tcsr3_w(v); return true;
    case 0x1C: timer_2_limit_ = v; return true;
    case 0x1D: timer_2_ = v; return true;
    default: return false;
    }
  }
  void write_port_6() {
    const std::uint8_t direction = port_ddr_[5];
    link_.port_out(5, static_cast<std::uint8_t>((port_data_[5] & direction) | ~direction), direction);
  }

  // ---- the instructions ----
  int execute(std::uint8_t op) {
    if constexpr (FujitsuExtras) {
      if (const int cycles = execute_mb8861(op); cycles != 0) {
        instruction_cycles_ = cycles;
        return cycles;
      }
    }
    const int cycles = Hd6301 ? kHitachiCycles[op] : Mc6800 ? kMc6800Cycles[op] : kCycles[op];
    if constexpr (Mc6800) {
      instruction_cycles_ = cycles;
      if (added_by_6801(op)) {
        return cycles;
      }
    }
    if constexpr (Hd6301) {
      if (op == 0x18) { // XGDX
        const auto previous = X;
        X = d();
        set_d(previous);
        return cycles;
      }
      if (op == 0x1a) { // SLP
        sleeping_ = true;
        return cycles;
      }
      // Hitachi bit operations use a mask before the indexed or direct address.
      const int operation = op & 15;
      if ((op & 0xe0) == 0x60 && (operation == 1 || operation == 2 || operation == 5 || operation == 11)) {
        const auto mask = fetch8();
        const auto address = op < 0x70 ? ea_indexed() : ea_direct();
        auto value = read8(address);
        if (operation == 2) { // OIM
          value |= mask;
        } else if (operation == 5) { // EIM
          value ^= mask;
        } else { // AIM or TIM
          value &= mask;
        }
        CC &= ~(CC_N | CC_Z | CC_V);
        set_nz8(value);
        if (operation != 11) {
          write8(address, value);
        }
        return cycles;
      }
    }
    if (op >= 0x80) {
      execute_alu_group(op);
      return cycles;
    }
    if (op >= 0x60) {
      execute_rmw_memory(op);
      return cycles;
    }
    if (op >= 0x40) {
      execute_accumulator(op);
      return cycles;
    }
    if (op >= 0x20 && op <= 0x2F) {
      execute_branch(op);
      return cycles;
    }
    execute_inherent(op);
    return cycles;
  }

  // The six instructions Fujitsu added, after its data sheet's table: NIM, OIM, XIM and TMM work on an indexed byte
  // with an immediate one, and ADX adds to the index register. Returns the cycles, or 0 for any other code.
  int execute_mb8861(std::uint8_t op) {
    constexpr std::uint8_t kNim = 0x71, kOim = 0x72, kXim = 0x75, kTmm = 0x7B, kAdxImmediate = 0xEC,
                           kAdxExtended = 0xFC;
    switch (op) {
    case kNim:
    case kOim:
    case kXim: {
      const std::uint8_t mask = fetch8();
      const std::uint16_t address = ea_indexed();
      const std::uint8_t old = read8(address);
      const int result = op == kNim ? old & mask : op == kOim ? old | mask : old ^ mask;
      write8(address, static_cast<std::uint8_t>(result));
      // N is set by any result but zero, and XIM leaves V
      clr(op == kXim ? CC_N | CC_Z : CC_N | CC_Z | CC_V);
      CC |= result == 0 ? CC_Z : CC_N;
      return 8;
    }
    case kTmm: {
      // The data sheet's table leaves the flags out; these are those of the IBM 370's instruction of the same name.
      const std::uint8_t mask = fetch8();
      const int tested = read8(ea_indexed()) & mask;
      clr(CC_N | CC_Z | CC_V);
      CC |= tested == 0 ? CC_Z : tested == mask ? CC_V : CC_N;
      return 7;
    }
    case kAdxImmediate:
    case kAdxExtended: {
      const std::uint32_t term = op == kAdxImmediate ? fetch8() : read16(ea_extended());
      const std::uint32_t left = X;
      const std::uint32_t sum = left + term;
      clr(CC_N | CC_Z | CC_V | CC_C);
      set_flags16(left, term, sum);
      X = static_cast<std::uint16_t>(sum);
      return op == kAdxImmediate ? 4 : 7;
    }
    default:
      return 0;
    }
  }

  void execute_branch(std::uint8_t op) {
    const std::uint8_t offset = fetch8();
    bool cond;
    const bool invert = (op & 1) != 0;
    switch ((op >> 1) & 0x07) {
    case 0: cond = true; break;                          // BRA / BRN
    case 1: cond = (CC & (CC_Z | CC_C)) == 0; break;     // BHI / BLS
    case 2: cond = (CC & CC_C) == 0; break;              // BCC / BCS
    case 3: cond = (CC & CC_Z) == 0; break;              // BNE / BEQ
    case 4: cond = (CC & CC_V) == 0; break;              // BVC / BVS
    case 5: cond = (CC & CC_N) == 0; break;              // BPL / BMI
    case 6: cond = !nxorv(); break;                      // BGE / BLT
    default: cond = !nxorv() && (CC & CC_Z) == 0; break; // BGT / BLE
    }
    if (cond != invert) {
      PC = static_cast<std::uint16_t>(PC + sign_extend8(offset));
    }
  }

  void execute_accumulator(std::uint8_t op) {
    const unsigned low = op & 0x0F;
    std::uint8_t& reg = (op < 0x50) ? A : B;
    switch (low) {
    case 0x0: reg = op_neg8(reg); break;
    case 0x3: reg = op_com8(reg); break;
    case 0x4: reg = op_lsr8(reg); break;
    case 0x6: reg = op_ror8(reg); break;
    case 0x7: reg = op_asr8(reg); break;
    case 0x8: reg = op_lsl8(reg); break;
    case 0x9: reg = op_rol8(reg); break;
    case 0xA: reg = op_dec8(reg); break;
    case 0xC: reg = op_inc8(reg); break;
    case 0xD: op_tst8(reg); break;
    case 0xF:
      reg = 0;
      clr(CC_N | CC_Z | CC_V | CC_C);
      CC |= CC_Z;
      break;
    default: break;  // illegal opcodes do nothing (4 cycles)
    }
  }

  void execute_inherent(std::uint8_t op) {
    switch (op) {
    case 0x01: break;  // NOP
    case 0x04: {       // LSRD
      const std::uint16_t t = d();
      clr(CC_N | CC_Z | CC_V | CC_C);
      if ((t & 0x0001) != 0) { CC |= CC_C; }
      const std::uint16_t r = static_cast<std::uint16_t>(t >> 1);
      set_z16(r);
      if (nxorc()) { CC |= CC_V; }
      set_d(r);
      break;
    }
    case 0x05: {  // ASLD
      const std::uint16_t t = d();
      const std::uint32_t r = static_cast<std::uint32_t>(t) << 1;
      clr(CC_N | CC_Z | CC_V | CC_C);
      set_flags16(t, t, r);
      set_d(static_cast<std::uint16_t>(r));
      break;
    }
    case 0x06: {  // TAP
      const bool masked = (CC & CC_I) != 0;
      CC = static_cast<std::uint8_t>(A | kCcAlwaysSet);
      unmasked_late_ = masked && (CC & CC_I) == 0;
      break;
    }
    case 0x07: A = CC; break;  // TPA
    case 0x08: {               // INX
      ++X;
      clr(CC_Z);
      set_z16(X);
      break;
    }
    case 0x09: {  // DEX
      --X;
      clr(CC_Z);
      set_z16(X);
      break;
    }
    case 0x0A: clr(CC_V); break;   // CLV
    case 0x0B: CC |= CC_V; break;  // SEV
    case 0x0C: clr(CC_C); break;   // CLC
    case 0x0D: CC |= CC_C; break;  // SEC
    case 0x0E:  // CLI
      unmasked_late_ = (CC & CC_I) != 0;
      clr(CC_I);
      break;
    case 0x0F: CC |= CC_I; break;  // SEI
    case 0x10: A = op_sub8(A, B, false); break;  // SBA
    case 0x11: op_cmp8(A, B); break;             // CBA
    case 0x16:
      B = A;
      clr(CC_N | CC_Z | CC_V);
      set_nz8(B);
      break;  // TAB
    case 0x17:
      A = B;
      clr(CC_N | CC_Z | CC_V);
      set_nz8(A);
      break;  // TBA
    case 0x19: op_daa(); break;
    case 0x1B: A = op_add8(A, B, false); break;  // ABA
    case 0x30: X = static_cast<std::uint16_t>(S + 1); break;  // TSX
    case 0x31: ++S; break;  // INS
    case 0x32: A = pull8(); break;
    case 0x33: B = pull8(); break;
    case 0x34: --S; break;  // DES
    case 0x35: S = static_cast<std::uint16_t>(X - 1); break;  // TXS
    case 0x36: push8(A); break;
    case 0x37: push8(B); break;
    case 0x38: X = pull16(); break;
    case 0x39: PC = pull16(); break;  // RTS
    case 0x3A: X = static_cast<std::uint16_t>(X + B); break;  // ABX
    case 0x3B: {  // RTI
      CC = static_cast<std::uint8_t>(pull8() | kCcAlwaysSet);
      B = pull8();
      A = pull8();
      X = pull16();
      PC = pull16();
      break;
    }
    case 0x3C: push16(X); break;
    case 0x3D: {  // MUL
      const std::uint16_t t = static_cast<std::uint16_t>(A * B);
      clr(CC_C);
      if ((t & 0x0080) != 0) { CC |= CC_C; }
      set_d(t);
      break;
    }
    case 0x3E: {  // WAI: stack the state, then wait for an interrupt
      push16(PC);
      push16(X);
      push8(A);
      push8(B);
      push8(CC);
      waiting_ = true;
      (void)take_pending_interrupt(true);
      break;
    }
    case 0x3F: {  // SWI
      push16(PC);
      push16(X);
      push8(A);
      push8(B);
      push8(CC);
      CC |= CC_I;
      link_.interrupt_taken(kVecSwi);
      PC = read16(kVecSwi);
      break;
    }
    default: break;  // illegal opcodes do nothing (4 cycles)
    }
  }

  void execute_rmw_memory(std::uint8_t op) {
    const unsigned low = op & 0x0F;
    if (low == 0x1 || low == 0x2 || low == 0x5 || low == 0xB) {
      return;  // illegal on the 6803: 4 cycles, no operand read
    }
    const bool indexed = op < 0x70;
    const std::uint16_t ea = indexed ? ea_indexed() : ea_extended();
    if (low == 0xE) {  // JMP
      PC = ea;
      return;
    }
    if (low == 0xF) {  // CLR: reads the location, then writes 0
      (void)read8(ea);
      write8(ea, 0);
      clr(CC_N | CC_Z | CC_V | CC_C);
      CC |= CC_Z;
      return;
    }
    std::uint8_t v = read8(ea);
    switch (low) {
    case 0x0: v = op_neg8(v); break;
    case 0x3: v = op_com8(v); break;
    case 0x4: v = op_lsr8(v); break;
    case 0x6: v = op_ror8(v); break;
    case 0x7: v = op_asr8(v); break;
    case 0x8: v = op_lsl8(v); break;
    case 0x9: v = op_rol8(v); break;
    case 0xA: v = op_dec8(v); break;
    case 0xC: v = op_inc8(v); break;
    case 0xD: op_tst8(v); return;  // TST: no store
    default: return;
    }
    write8(ea, v);
  }

  void execute_alu_group(std::uint8_t op) {
    const bool bside = op >= 0xC0;
    const unsigned mode = (op >> 4) & 0x03u;
    const unsigned low = op & 0x0F;
    std::uint8_t& acc = bside ? B : A;

    const auto operand8 = [&]() -> std::uint8_t {
      if (mode == 0) {
        return fetch8();
      }
      return read8(memory_ea(mode));
    };
    const auto operand16 = [&]() -> std::uint16_t {
      if (mode == 0) {
        return fetch16();
      }
      return read16(memory_ea(mode));
    };

    if (!bside) {
      switch (low) {
      case 0x0: acc = op_sub8(acc, operand8(), false); break;
      case 0x1: op_cmp8(acc, operand8()); break;
      case 0x2: acc = op_sub8(acc, operand8(), true); break;
      case 0x3: {  // SUBD
        const std::uint16_t t = operand16();
        const std::uint32_t old_d = d();
        const std::uint32_t r = old_d - t;
        clr(CC_N | CC_Z | CC_V | CC_C);
        set_flags16(old_d, t, r);
        set_d(static_cast<std::uint16_t>(r));
        break;
      }
      case 0x4: op_and8(acc, operand8()); break;
      case 0x5: op_bit8(acc, operand8()); break;
      case 0x6: op_ld8(acc, operand8()); break;
      case 0x7: {  // STA
        const std::uint16_t ea = mode == 0 ? static_cast<std::uint16_t>(PC++) : memory_ea(mode);
        clr(CC_N | CC_Z | CC_V);
        set_nz8(A);
        write8(ea, A);
        break;
      }
      case 0x8: op_eor8(acc, operand8()); break;
      case 0x9: acc = op_add8(acc, operand8(), true); break;
      case 0xA: op_or8(acc, operand8()); break;
      case 0xB: acc = op_add8(acc, operand8(), false); break;
      case 0xC: {  // CPX (16-bit, all flags on the 6803)
        const std::uint16_t t = operand16();
        if constexpr (Mc6800) {
          const std::uint32_t left = X >> 8;
          const std::uint32_t right = t >> 8;
          clr(CC_N | CC_Z | CC_V);
          set_n8(left - right);
          set_v8(left, right, left - right);
          CC = static_cast<std::uint8_t>(CC | (X == t ? CC_Z : 0));
          break;
        }
        const std::uint32_t r = static_cast<std::uint32_t>(X) - t;
        clr(CC_N | CC_Z | CC_V | CC_C);
        set_flags16(X, t, r);
        break;
      }
      case 0xD:  // BSR (mode 0) or JSR (direct, indexed, extended)
        if (mode == 0) {
          const std::uint8_t offset = fetch8();
          push16(PC);
          PC = static_cast<std::uint16_t>(PC + sign_extend8(offset));
        } else {
          const std::uint16_t ea = memory_ea(mode);
          push16(PC);
          PC = ea;
        }
        break;
      case 0xE:  // LDS
        S = operand16();
        clr(CC_N | CC_Z | CC_V);
        set_nz16(S);
        break;
      case 0xF: {  // STS
        std::uint16_t ea;
        if (mode == 0) {
          ea = PC;
          PC = static_cast<std::uint16_t>(PC + 2);
        } else {
          ea = memory_ea(mode);
        }
        clr(CC_N | CC_Z | CC_V);
        set_nz16(S);
        write16(ea, S);
        break;
      }
      default: break;
      }
      return;
    }

    switch (low) {
    case 0x0: acc = op_sub8(acc, operand8(), false); break;
    case 0x1: op_cmp8(acc, operand8()); break;
    case 0x2: acc = op_sub8(acc, operand8(), true); break;
    case 0x3: {  // ADDD
      const std::uint16_t t = operand16();
      const std::uint32_t old_d = d();
      const std::uint32_t r = old_d + t;
      clr(CC_N | CC_Z | CC_V | CC_C);
      set_flags16(old_d, t, r);
      set_d(static_cast<std::uint16_t>(r));
      break;
    }
    case 0x4: op_and8(acc, operand8()); break;
    case 0x5: op_bit8(acc, operand8()); break;
    case 0x6: op_ld8(acc, operand8()); break;
    case 0x7: {  // STB
      const std::uint16_t ea = mode == 0 ? static_cast<std::uint16_t>(PC++) : memory_ea(mode);
      clr(CC_N | CC_Z | CC_V);
      set_nz8(B);
      write8(ea, B);
      break;
    }
    case 0x8: op_eor8(acc, operand8()); break;
    case 0x9: acc = op_add8(acc, operand8(), true); break;
    case 0xA: op_or8(acc, operand8()); break;
    case 0xB: acc = op_add8(acc, operand8(), false); break;
    case 0xC: {  // LDD
      set_d(operand16());
      clr(CC_N | CC_Z | CC_V);
      set_nz16(d());
      break;
    }
    case 0xD: {  // STD
      std::uint16_t ea;
      if (mode == 0) {
        ea = PC;
        PC = static_cast<std::uint16_t>(PC + 2);
      } else {
        ea = memory_ea(mode);
      }
      clr(CC_N | CC_Z | CC_V);
      set_nz16(d());
      write16(ea, d());
      break;
    }
    case 0xE: {  // LDX
      X = operand16();
      clr(CC_N | CC_Z | CC_V);
      set_nz16(X);
      break;
    }
    case 0xF: {  // STX
      std::uint16_t ea;
      if (mode == 0) {
        ea = PC;
        PC = static_cast<std::uint16_t>(PC + 2);
      } else {
        ea = memory_ea(mode);
      }
      clr(CC_N | CC_Z | CC_V);
      set_nz16(X);
      write16(ea, X);
      break;
    }
    default: break;
    }
  }

  Link& link_;
  std::array<std::uint8_t, 0x100 - kRamStart> internal_ram_{};
  bool waiting_ = false;
  bool unmasked_late_ = false;  // TAP or CLI has just let interrupts in: one more instruction comes first
  bool sleeping_ = false;
  bool opcode_fetch_ = false;
  bool irq_ = false;
  bool irq2_ = false; // (ExtendedIo)
  bool nmi_level_ = false, nmi_pending_ = false;
  bool tin_level_ = false;
  static constexpr std::size_t kPorts = ExtendedIo ? 6 : 4;
  std::array<std::uint8_t, kPorts> port_ddr_{};
  std::array<std::uint8_t, kPorts> port_data_{};
  bool port2_written_ = false;
  std::uint8_t p3csr_ = 0;
  bool pending_isf_clear_ = false, port3_latched_ = false;
  bool is3_level_ = false;
  bool is3_pending_ = false;
  std::uint8_t tcsr_ = 0, pending_tcsr_ = 0;
  std::uint16_t counter_ = 0, output_compare_ = 0xFFFF, input_capture_ = 0;
  std::uint8_t latch09_ = 0, ram_ctrl_ = 0;
  std::uint8_t tcsr2_ = 0, pending_tcsr2_ = 0, tcsr3_ = 0, timer_2_ = 0, timer_2_limit_ = 0xFF; // (ExtendedIo)
  std::uint16_t output_compare_2_ = 0xFFFF;
  std::array<std::uint16_t, 2> more_compares_{0xFFFF, 0xFFFF}; // (ThreeCompares)
  std::uint8_t tcr2_ = 0, tsr_ = 0, pending_tsr_ = 0;
  std::uint8_t rmcr_ = 0, trcsr_ = 0, rdr_ = 0, tdr_ = 0, rsr_ = 0, tshr_ = 0;
  int rxbits_ = 0, txbits_ = 0, txstate_ = kTxStateInit;
  bool trcsr_read_tdre_ = false, trcsr_read_orfe_ = false, trcsr_read_rdrf_ = false;
  int tx_ = 1;
  int sci_clocks_ = 0, sci_divisor_ = 0;
  std::int64_t cycles_total_ = 0;
  int instruction_cycles_ = 0; // (MC6800)
  int last_txd_ = 1;
  int rx_clocks_ = 0; // since the receiver last looked at the line, and the looks until its next bit (kStartBitSync)
  int rx_wait_ = 0;
  std::array<std::int64_t, kRxQueueSize> rx_queue_{};
  int rx_queue_head_ = 0, rx_queue_count_ = 0;
};

template <class Link>
using M6800 = M6801<Link, false, true>;

template <class Link>
using Mb8861 = M6801<Link, false, true, true>;

template <class Link>
using Hd6303x = M6801<Link, true, false, false, true>;

template <class Link>
using Mc6801u4 = M6801<Link, false, false, false, false, true>;

} // namespace vitrine::devices
