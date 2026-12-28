// SPDX-License-Identifier: GPL-3.0-or-later AND MIT AND ISC
// Copyright (C) 2026 Vitrine contributors
// Derived from: krikzz/mega-ed-pub @ 80708bec1c fpga/mapper/lib_mcd/cdc.sv (what the registers answer, the decoder's
// interrupt, the counters), Copyright (c) 2026 krikzz
// Derived from: ares @ 620acad1fa ares/md/mcd/cdc.cpp (the registers' bits), Copyright (c) 2004-2025 ares team, Near et
// al

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Sanyo's LC8951, the CD-ROM decoder of the Mega-CD and the Neo Geo CD: it puts the drive's sectors in order in a
// buffer of 16K, says when one is there, and hands bytes of it to the host. The buffer is counted as the chip's.
//
// The machine keeps the time: it calls block() 75 times in a second while the decoder is on, and step_block()
// at kInterruptTicks of kBlockTicks after it, then again after as many ticks as that answers.
class Lc8951 {
public:
  static constexpr std::size_t kSectorBytes = 2352;
  static constexpr int kBlockTicks = 2352; // at 176.4 kHz, the bytes of a second
  static constexpr int kInterruptTicks = 940;
  static constexpr int kValidTicks = 2048; // a guess of the core's author

  void reset();

  // The register is the machine's to choose and to count on: 0 to 15. The transfer's data isn't read here.
  [[nodiscard]] std::uint8_t read(int reg);
  void write(int reg, std::uint8_t value);

  // A sector from the drive, as it is on the disc: with its sync, not scrambled. It is in the buffer after the next
  // block(), with its wrong bytes put right if the host has asked for that.
  void receive(std::span<const std::uint8_t, kSectorBytes> sector);
  [[nodiscard]] bool decoding() const { return (control_[0] & kDecoderOn) != 0; }
  void block();
  // The interrupt goes first, what the status said of the block later. Nought: there is no more to come before the next.
  [[nodiscard]] int step_block();

  // The transfer to the host: from the trigger until the machine ends it.
  [[nodiscard]] bool transferring() const { return transferring_; }
  [[nodiscard]] std::uint8_t take_byte() { return buffer_[source_++ % buffer_.size()]; }
  // Bytes to go, less one.
  [[nodiscard]] int count() const { return count_; }
  void set_count(int count) { count_ = static_cast<std::uint16_t>(count & kCountMask); }
  void end_transfer();
  // The host has asked for a transfer since this was last called.
  [[nodiscard]] bool take_trigger();

  [[nodiscard]] bool interrupt() const {
    return (block_pending_ && (interface_ & kBlockInterruptOn) != 0) ||
           (transfer_pending_ && (interface_ & kTransferInterruptOn) != 0);
  }

  [[nodiscard]] std::span<std::uint8_t> buffer() { return buffer_; }
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kCountMask = 0xFFF;
  // The interface's control
  static constexpr std::uint8_t kDataOn = 0x02;
  static constexpr std::uint8_t kBlockInterruptOn = 0x20;
  static constexpr std::uint8_t kTransferInterruptOn = 0x40;
  // The first control register
  static constexpr std::uint8_t kCorrectP = 0x01;
  static constexpr std::uint8_t kCorrectQ = 0x02;
  static constexpr std::uint8_t kWriteOn = 0x04;
  static constexpr std::uint8_t kAutomatic = 0x10;
  static constexpr std::uint8_t kDecoderOn = 0x80;
  // The second
  static constexpr std::uint8_t kSubheader = 0x01;
  static constexpr std::uint8_t kForm = 0x04;
  static constexpr std::uint8_t kMode = 0x08;
  static constexpr std::uint8_t kSyncInterrupt = 0x80;

  // What the header reads as when there was no sector.
  static constexpr std::array<std::uint8_t, 4> kNoHeader = {0x01, 0x80, 0x00, 0x60};

  void set_mode();

  std::array<std::uint8_t, 0x4000> buffer_{};
  std::array<std::uint8_t, 4> header_ = kNoHeader;
  std::array<std::uint8_t, 4> next_header_{};
  std::array<std::uint8_t, 4> subheader_{};
  std::array<std::uint8_t, 4> next_subheader_{};
  std::array<std::uint8_t, 2> control_{};
  std::uint8_t interface_ = 0;
  std::uint8_t mode_ = 0;   // as the status tells it: 4 form 2, 8 mode 2
  std::uint16_t count_ = 0; // of the transfer
  std::uint16_t source_ = 0;
  std::uint16_t write_address_ = 0; // as read
  std::uint16_t block_ = 0;         // where the next sector's header goes
  std::uint16_t block_read_ = 0;    // where the last one's is
  bool received_ = false;
  bool valid_ = false; // the status is a block's, however often it is read
  bool interrupt_time_ = false; // step_block() is still to end it
  bool block_pending_ = false;
  bool transfer_pending_ = false;
  bool transferring_ = false;
  bool trigger_ = false;
};

} // namespace vitrine::devices
