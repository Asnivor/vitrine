// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2004-2019 Gergely Szasz, Philip Kendall
// Copyright (C) 2015 Stuart Brady
// Copyright (C) 2026 Vitrine contributors
// Derived from: Fuse @ be08653c4b
//               peripherals/if1.c (the Interface 1's paging, its ULA's ports and the Microdrives), GPL-2.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <vector>

namespace vitrine::cores::zx {

// A Microdrive cartridge as an MDR image holds it: up to 254 blocks of 543 bytes (a 15-byte header: flag, block
// number, two spare bytes, the cartridge's name and a checksum; then a 15-byte record descriptor, 512 bytes of data
// and its checksum), then a byte that is non-zero if the cartridge is write protected.
class MicrodriveCartridge {
public:
  static constexpr int kBlockLength = 543;
  static constexpr int kHeaderLength = 15;
  static constexpr int kDataLength = 512;
  static constexpr int kMaxBlocks = 254;
  static constexpr int kMinBlocks = 10;

  // An MDR image's bytes; throws std::runtime_error if it isn't one (fewer than 10 blocks, more than 254, or bytes
  // over a whole number of blocks beyond the write-protect byte).
  static MicrodriveCartridge from_mdr(std::span<const std::uint8_t> image);
  [[nodiscard]] std::vector<std::uint8_t> to_mdr() const;

  [[nodiscard]] int blocks() const { return blocks_; }
  [[nodiscard]] int length() const { return blocks_ * kBlockLength; }
  [[nodiscard]] std::uint8_t at(int pos) const { return data_[static_cast<std::size_t>(pos)]; }
  void set(int pos, std::uint8_t v) {
    data_[static_cast<std::size_t>(pos)] = v;
    dirty_ = true;
  }
  [[nodiscard]] bool write_protected() const { return write_protected_; }
  // written to since it went in
  [[nodiscard]] bool dirty() const { return dirty_; }

  // The machine's writes, for savestates: a written cartridge's bytes, or nothing while it is as it came (a state
  // from before the writes brings back the image's bytes).
  void sync_writes(emu::StateArchive& ar);

private:
  std::vector<std::uint8_t> data_;
  std::shared_ptr<const std::vector<std::uint8_t>> pristine_;
  int blocks_ = 0;
  bool write_protected_ = false;
  bool dirty_ = false;
};

// Sinclair's ZX Interface 1 (README.md): its 8K ROM paged over the Spectrum's, its ULA's ports, and eight Microdrives.
//
// - **Paging:** an opcode fetch (M1) from &0008 (RST 8, the error restart: the ROM's hook for the new commands) or
//   &1708 (CLOSE # on a stream the Spectrum doesn't know) pages the ROM in, the fetch reading from it; one from &0700
//   (its UNPAGE: a RET) pages it out after the fetch. The 8K shows twice over &0000-&3FFF.
// - **Ports** (A3 and A4 decoded): &E7 the Microdrive data, &EF the control (out: b0 COMMS DATA, b1 COMMS CLK,
//   b2 R/W, b3 ERASE, b4 CTS, b5 WAIT) and status (in: b0 write protect (low), b1 SYNC, b2 GAP, b3 DTR, b4 BUSY),
//   &F7 the network and RS232 lines.
// - **The Microdrives:** each COMMS CLK falling edge shifts the motor control a drive along, drive 1 taking
//   COMMS DATA (low: its motor on). As in Fuse, the tape moves as the Interface 1 reads or writes it: each byte of
//   &E7 is the next on the tape, a control or network port access brings the head to the start of the next block or
//   record, and the status port counts down the gap and then the sync while a formatted block is under the head.
//   (Fuse's model, not the tape's own speed: the ROM's routines read and write a block as the hardware's WAIT line
//   paces them.)
// - **The RS232 port**, with a printer on it (`printer`): DTR reads high (ready), and the bits the ROM puts out on
//   &F7 while COMMS DATA is high (a start bit, eight data bits and two stop bits, an OUT each, the line inverted) are
//   framed into bytes, as Fuse's decoder frames them; a byte badly framed is dropped. Without one DTR reads low.
// - **ICE Felix's** (Romania; HC computers): a 16K ROM with 1K of RAM over it, and a floppy controller (HcDisk) in the
//   Microdrives' place. Its RS232 and network ports are Sinclair's.
// - **Not modelled:** the RS232's input and the network (no one else on it: the lines idle).
class Interface1 {
public:
  static constexpr int kDrives = 8;

  Interface1(std::vector<std::uint8_t> rom, bool printer, bool ice_felix = false);

  [[nodiscard]] bool paged() const { return paged_ && !shut_out_; }
  void set_paged(bool paged) {  // (a snapshot's)
    paged_ = paged;
    unpage_after_fetch_ = false;
  }
  // An opcode fetch from `addr`, before its read.
  void on_fetch(std::uint16_t addr) {
    if (addr == 0x0008 || addr == 0x1708) {
      paged_ = true;
    } else if (addr == 0x0700 && paged_) {
      paged_ = !shut_out_;
      unpage_after_fetch_ = paged_;
    }
  }
  // &0000-&3FFF while paged in (a fetch from &0700 pages it out after its read).
  [[nodiscard]] std::uint8_t read(std::uint16_t addr) {
    const auto v = peek(addr);
    if (unpage_after_fetch_) {
      unpage_after_fetch_ = false;
      paged_ = false;
    }
    return v;
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t addr) const {
    return is_ram(addr) ? ram_[addr & (kRamSize - 1)] : rom_[addr & (rom_.size() - 1)];
  }
  void write(std::uint16_t addr, std::uint8_t value) {
    if (is_ram(addr)) {
      ram_[addr & (kRamSize - 1)] = value;
    }
  }
  // An HC with its EPROM out of the way of CP/M's RAM: the interface doesn't hold that off.
  void shut_out(bool out) { shut_out_ = out; }
  [[nodiscard]] std::span<const std::uint8_t> rom() const { return rom_; }

  // Whether a port is the Interface 1's (A3 and A4 not both high).
  [[nodiscard]] static bool decodes(std::uint16_t port) { return (port & 0x18) != 0x18; }
  // Those of ICE Felix's: with no Microdrives, and the ports with A4 to A6 low left to its floppy controller.
  [[nodiscard]] static bool decodes_hc(std::uint16_t port, bool writing) {
    const bool chosen = (port & 0x01) != 0 || (!writing && (port & 0x80) == 0);
    const bool line = (port & 0x08) == 0 && (port & 0x70) != 0;
    const bool control = (port & 0x10) == 0 && (port & 0x60) != 0;
    return chosen && (line || control);
  }
  // Whether the machine's bus gives it the port before the machine's own logic does (an HC asks for itself).
  [[nodiscard]] bool takes(std::uint16_t port) const { return !ice_felix_ && decodes(port); }
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port);
  void write_port(std::uint16_t port, std::uint8_t value);

  // The machine's reset: paged out, the motors stopped.
  void reset();

  void insert(int drive, std::shared_ptr<MicrodriveCartridge> cartridge);
  void eject(int drive) { insert(drive, nullptr); }
  [[nodiscard]] bool motor(int drive) const { return drives_[static_cast<std::size_t>(drive)].motor_on; }
  [[nodiscard]] bool any_motor() const;

  // The bytes sent to the printer on the RS232 port this frame (output only).
  [[nodiscard]] std::span<const std::uint8_t> printed() const { return printed_; }
  void clear_printed() { printed_.clear(); }

  void sync_state(emu::StateArchive& ar);

private:
  void rs232_out(bool line);

  struct Drive {
    std::shared_ptr<MicrodriveCartridge> cartridge;
    bool motor_on = false;
    int head_pos = 0;
    int transferred = 0;
    int max_bytes = MicrodriveCartridge::kHeaderLength;
    std::uint8_t last = 0xFF;
    std::uint8_t gap = 15;
    std::uint8_t sync = 15;
    std::array<std::uint8_t, 512> preamble{};  // per block and record: SYNC_OK once formatted
  };
  static constexpr std::uint8_t kSyncOk = 0xFF;
  static constexpr std::size_t kRamSize = 0x400;

  // ICE Felix's 1K, at &2800-&2FFF and &3800-&3FFF.
  [[nodiscard]] bool is_ram(std::uint16_t addr) const { return ice_felix_ && (addr & 0x2800) == 0x2800; }
  [[nodiscard]] std::uint8_t read_hc_port(std::uint16_t port) const;
  void write_hc_port(std::uint16_t port, std::uint8_t value);

  std::uint8_t mdr_in();
  std::uint8_t control_in();
  void mdr_out(std::uint8_t value);
  void control_out(std::uint8_t value);
  void restart();
  void advance(Drive& d);
  [[nodiscard]] int preamble_index(const Drive& d) const;

  std::vector<std::uint8_t> rom_;
  bool paged_ = false;
  bool unpage_after_fetch_ = false;
  bool ice_felix_ = false;
  bool shut_out_ = false; // (follows the machine's configuration)
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<Drive, kDrives> drives_;
  bool comms_clk_ = false;
  bool comms_data_ = false;
  bool cts_ = false;
  // the RS232 printer: whether one is plugged in, the framing of the byte coming out (Fuse's count_out: 0 idle,
  // 1 the start bit begun, 2-9 the data bits, 10-12 the stop bits), and what it printed this frame
  bool printer_ = false;
  int rs232_count_ = 0;
  std::uint8_t rs232_data_ = 0;
  std::vector<std::uint8_t> printed_;
};

} // namespace vitrine::cores::zx
