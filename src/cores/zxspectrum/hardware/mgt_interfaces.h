// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/io/mc6821/mc6821.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::cores::zx {

// Miles Gordon Technology's disk interfaces (docs/plusd.md, docs/disciple.md): an 8K ROM and 8K RAM
// over the Spectrum ROM's first 16K while paged in, a WD1772 with two drives, a printer port and the
// snapshot button (the Z80's NMI, which pages the interface in at &0066). Written from the PAL
// equations ("The MGT Disciple and Plus D PALS, finally unveiled", 2024) and Ramsoft's technical guide.
//
// +D: pages in on any memory read of &0008, &003A or &0066, or IN from &E7; out with OUT to &E7. Ports
// &E3/&EB/&F3/&FB the FDC, &EF the control latch (b0 drive 1, b1 drive 2, b6 printer strobe, b7 side;
// cleared on reset, the paging not), &F7 the printer (out: data; in: b7 busy). A7 is not decoded.
//
// DISCiPLE: pages in on an opcode fetch (M1) at &0001, &0008, &0066 or &028E (the 48K ROM's KEY-SCAN),
// or IN from &BB; out with OUT to &BB or a reset. The boot flip-flop (IN &7B resets it, OUT &7B sets
// it) chooses ROM at &0000 and RAM at &2000 (reset), or RAM at &0000 and ROM at &2000 (set). Ports
// &1B/&5B/&9B/&DB the FDC, &1F the control latch (b0 drive: 1 = drive 1, b1 side, b2 density,
// b3 ROM bank, b4 inhibit, b6 printer strobe, b7 network) and, in, joystick 1 (Kempston) with b6
// printer busy, &FB the printer data, &3B the network (not modelled: a lone Spectrum is never kept
// waiting). Joystick 2 (Sinclair, port &FE) is the machine's own joystick setting.
//
// Opus Discovery (not MGT's, but the same shape: ROM, RAM and a WD177x paged over the Spectrum's ROM; MAME's
// bus/spectrum/opus.cpp read for the wiring): pages in after an opcode fetch from &0008, &0048 or &1708 (the fetch
// itself reads the Spectrum's ROM), out after one from &1748. Paged in, &0000-&1FFF its 8K ROM, &2000-&27FF its 2K
// RAM, &2800-&2FFF the WD1770's registers, &3000-&37FF a 6821 PIA (port A: b0 drive 2 and b1 drive 1, low to select,
// b4 side, b5 single density, b6 the printer's BUSY in, b7 the joystick off; port B the printer's data, CB2 its
// strobe), &3800-&3FFF 2K more RAM. Nothing on I/O ports. The WD1770's DRQ is the Z80's NMI: the ROM moves each
// byte in its NMI handler.
//
// Didaktik 40/80 (Didaktik Skalica, 1991; MDOS; Fuse's didaktik.c read for the wiring): pages in on an opcode fetch
// from &0000 or &0008, out on one from &1700 (before the fetch reads, as the Interface 1 does). Paged in, &0000-&37FF
// its 14K ROM and &3800-&3FFF its 2K RAM. A WD2797 at ports &81, &83, &85 and &87 (status/command, track, sector,
// data; A0-A7 decoded); a latch at &89 (A1 and A2 not decoded): b0 selects drive 1, b1 drive 2, b2 and b3 their
// motors, b6 lets DRQ and b7 INTRQ through to the Z80's NMI. The 2797 picks the side itself (its SSO). Its 8255
// (joystick and printer) is not modelled. Answers on its ports whether paged or not. Its snapshot button is the NMI
// too: pressed while MDOS is paged out, the Spectrum ROM's NMI fetch at &0066 reads RST 0 (as Fuse does it), which
// pages MDOS in at &0000 and so into its snapshot menu (MDOS's own &0066 is the disk's byte mover, JP (IX)).
//
// The Didaktik 80 with MDOS 2 (1993; MAME's bus/spectrum/d40.cpp, BSD-3-Clause, read for the wiring): a later board,
// the same paging and memory, but a WD37C65B (an 8272/765 with a PC-style digital output register) in place of the
// 2797, polled rather than on the NMI. &81/&83 its main status register, &85/&87 its data; &89-&8F (A1, A2 not decoded)
// its DOR: b2 low holds the controller in reset, b4 and b5 the drives' motors. The drive is the command's own unit.
// Its fetch from &0066 pages MDOS 2 in too (no RST 0: MDOS 2 has its own NMI handler there), so the snapshot button's
// NMI goes straight to it.

class MgtInterface {
public:
  enum class Kind { PlusD, Disciple, Opus, Didaktik };

  // `mdos2`: the Didaktik's later board (its WD37C65B)
  MgtInterface(Kind kind, std::function<std::int64_t()> cycles, std::int64_t clock_hz, std::vector<std::uint8_t> rom,
               bool mdos2 = false);

  [[nodiscard]] Kind kind() const { return kind_; }
  [[nodiscard]] bool mdos2() const { return upd_ != nullptr; }
  [[nodiscard]] bool paged() const { return paged_; }
  // The DISCiPLE's &1F as read: its joystick port's lines (the machine's Kempston reading, `joystick`) with bit 6 the
  // printer's BUSY, high while the printer is ready (GDOS 3d waits while it is low: IN A,(&1F) : BIT 6,A : JR Z;
  // Fuse reads it high too). A printer is always there, as the +D's &F7 is never busy. The +D, or an inhibited
  // DISCiPLE, leaves the port as it was.
  [[nodiscard]] std::uint8_t joystick_port(std::uint8_t joystick) const {
    return kind_ == Kind::Disciple && !inhibited() ? static_cast<std::uint8_t>(joystick | 0x40) : joystick;
  }

  // ---- memory: the CPU's reads and writes go here while the interface is fitted ----
  // A read the +D's PAL watches for (&0008, &003A, &0066); true if it paged the interface in.
  // An opcode fetch the PALs watch for; true if it paged in. The +D: &0008 (RST 8), &003A (two instructions into the
  // maskable interrupt), &0066 (NMI). Only an opcode fetch: the 128's own reset code reads &0008 as data (the JR at
  // &0007's operand, some 27,000 times in its delay loop), and MGT listed the 128 as working with the +D, so a data
  // read there can't page it in (Fuse pages on opcode fetches too). The DISCiPLE: &0001, &0008, &0066, &028E.
  bool on_fetch(std::uint16_t addr) {
    if (kind_ == Kind::Didaktik) {
      if (upd_ != nullptr && addr == 0x0066) {
        const bool changed = !paged_;
        paged_ = true;
        return changed;
      }
      if (addr == 0x0066 && snap_ && !paged_) {
        snap_ = false;
        rst0_ = true;  // (the fetch under way reads RST 0: rst0_now)
        return false;
      }
      if (addr == 0x0000 || addr == 0x0008) {
        const bool changed = !paged_;
        paged_ = true;
        return changed;
      }
      if (addr == 0x1700 && paged_) {
        paged_ = false;
        return true;
      }
      return false;
    }
    if (kind_ == Kind::Opus) {
      // (after the fetch: after_fetch)
      if (addr == 0x0008 || addr == 0x0048 || addr == 0x1708) {
        pending_ = 1;
      } else if (addr == 0x1748) {
        pending_ = 2;
      }
      return false;
    }
    if (kind_ == Kind::PlusD) {
      if (!paged_ && (addr == 0x0008 || (addr == 0x003A && !no_irq_paging_) || addr == 0x0066)) {
        paged_ = true;
        return true;
      }
      return false;
    }
    if (paged_ || inhibited()) {
      return false;
    }
    if (addr == 0x0001 && after_reset_) {
      after_reset_ = false;  // the first &0001 after a reset doesn't page (a race with RESET, per the PALs)
      return false;
    }
    if (addr == 0x0001 || addr == 0x0008 || addr == 0x0066 || addr == 0x028E) {
      paged_ = true;
      return true;
    }
    return false;
  }
  // The Opus: the paging an opcode fetch from one of its addresses asked for, done once the fetch has read.
  [[nodiscard]] bool fetch_pending() const { return pending_ != 0; }
  void after_fetch() {
    paged_ = pending_ == 1;
    pending_ = 0;
  }
  // The Didaktik: the opcode fetch under way, from &0066 after its snapshot button, reads RST 0 (asked once).
  [[nodiscard]] bool rst0_now() {
    const bool r = rst0_;
    rst0_ = false;
    return r;
  }
  // The Didaktik's snapshot button, held or not: the NMI while held, and the next NMI fetch from the Spectrum's ROM
  // is turned into RST 0.
  void set_button(bool pressed) {
    if (pressed && !button_) {
      snap_ = true;
    }
    button_ = pressed;
  }

  // The NMI line, brought up to the CPU's time (asked after each instruction): the Opus's WD1770 DRQ, or the
  // Didaktik's DRQ and INTRQ as its latch lets them through.
  [[nodiscard]] bool nmi_now() {
    catch_up();
    if (upd_ != nullptr) {
      return button_ && !paged_;  // (only the button: the WD37C65B is polled)
    }
    if (kind_ == Kind::Didaktik) {
      return button_ || (fdc_.drq() && (control_ & 0x40) != 0) || (fdc_.intrq() && (control_ & 0x80) != 0);
    }
    return fdc_.drq();
  }

  // &0000-&3FFF while paged in (the Opus's controller and PIA there too).
  [[nodiscard]] std::uint8_t read(std::uint16_t addr);
  [[nodiscard]] std::uint8_t peek(std::uint16_t addr) const;  // the same, without a read's side effects
  void write(std::uint16_t addr, std::uint8_t value);

  // ---- ports: true if the interface answered (`paging_changed` set when it paged in or out) ----
  bool read_port(std::uint16_t port, std::uint8_t& value, bool& paging_changed);
  bool write_port(std::uint16_t port, std::uint8_t value, bool& paging_changed);

  // The machine's reset line: the FDC and the control latch are cleared; the +D stays paged as it
  // was, the DISCiPLE pages out and its boot flip-flop resets.
  void reset();
  // The inhibit button (DISCiPLE): pressed, the interface neither pages nor answers.
  void set_inhibit_button(bool pressed) { inhibit_button_ = pressed; }

  // The drives (D1, D2): 3.5", 80 tracks, two sides.
  void insert(int drive, std::shared_ptr<devices::FluxDisk> disk);
  void eject(int drive);
  [[nodiscard]] const devices::FloppyDrive& drive(int index) const { return drives_[static_cast<std::size_t>(index & 1)]; }
  [[nodiscard]] devices::FluxDisk* disk(int index) { return drives_[static_cast<std::size_t>(index & 1)].disk.get(); }
  [[nodiscard]] bool busy() const { return upd_ != nullptr ? upd_->active() : fdc_.busy(); }
  [[nodiscard]] bool motor() const {
    return upd_ != nullptr ? drives_[0].motor_on || drives_[1].motor_on : fdc_.motor_on();
  }

  // Brings the controller and drives up to the CPU's time (also at the end of each frame).
  void catch_up();

  // The printer port: the bytes strobed out this frame (the machine's emu::Printer; output only). The port reads
  // never busy, as if a printer is always there.
  [[nodiscard]] std::span<const std::uint8_t> printed() const { return printed_; }
  // the interface's own memory, for the core's memory domains (the DOS runs from the RAM)
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<std::uint8_t> rom() { return rom_; }
  void clear_printed() { printed_.clear(); }

  // The +D as a snapshot keeps it, and put back from one.
  struct PlusDRegisters {
    bool paged = false;
    std::uint8_t control = 0, track = 0, sector = 0, data = 0;
  };
  [[nodiscard]] PlusDRegisters plus_d_registers();
  void restore_plus_d(const PlusDRegisters& registers, std::span<const std::uint8_t> ram);
  // While some of Spectaculator's recordings play: the +D doesn't page in at &003A, as it didn't there.
  void set_no_irq_paging(bool on) { no_irq_paging_ = on; }

  void sync_state(emu::StateArchive& ar);

private:
  [[nodiscard]] bool inhibited() const { return inhibit_button_ && (control_ & 0x10) != 0; }
  void apply_control();

  Kind kind_;
  std::function<std::int64_t()> cycles_;
  std::int64_t last_cycle_ = 0;
  std::array<devices::FloppyDrive, 2> drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35),
                                              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35)};
  devices::Wd1772 fdc_;
  std::unique_ptr<devices::Upd765> upd_;  // the Didaktik's MDOS 2 board: its WD37C65B (the 2797's place)
  std::uint8_t dor_ = 0;                  // and its digital output register
  void write_dor(std::uint8_t value);
  std::vector<std::uint8_t> rom_;  // 8K (the Didaktik's 14K)
  std::array<std::uint8_t, 0x2000> ram_{};
  bool paged_ = false;
  std::uint8_t control_ = 0;
  bool boot_ = false;              // DISCiPLE: RAM at &0000, ROM at &2000
  bool inhibit_button_ = false;
  bool no_irq_paging_ = false;     // +D: a recording made without its paging at &003A plays
  bool after_reset_ = true;        // DISCiPLE: the fetch from &0001 that follows a reset
  std::uint8_t pending_ = 0;       // Opus: 1 page in, 2 page out, once the fetch under way has read
  devices::Mc6821 pia_;            // Opus: drives, side, density, printer
  bool button_ = false;            // Didaktik: the snapshot button held
  bool snap_ = false;              // Didaktik: pressed, the NMI fetch from &0066 not yet made
  bool rst0_ = false;              // Didaktik: the fetch under way reads RST 0
  // the printer port: its data latch, and what was strobed out this frame (room reserved; output only)
  std::uint8_t printer_data_ = 0;
  std::vector<std::uint8_t> printed_;
  static constexpr std::size_t kPrintedRoom = 32768;
  void strobe(std::uint8_t old_control);
};

} // namespace vitrine::cores::zx
