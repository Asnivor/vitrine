// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: Minimig-AGA (MiSTer) @ cae1196083
//               rtl/akiko.v (GPL-3.0-or-later, Copyright 2021 Alexey Melnikov, 2026 CD32
// native-mode extensions): the CD controller's registers, its command and response rings with their compare registers
// and interrupts, the sector transfer's layout and pace. Main_MiSTer support/minimig/akiko_cd32.cpp (GPL-3.0-or-later):
// the drive's commands and answers, its TOC packets, seek times, spin-up and play notifications. MAME
// src/mame/amiga/akiko.cpp (BSD-3-Clause, Mariusz Wojcieszek): the chunky-to-planar converter.
//
// The CD32's Akiko (391563-01) at 0xB80000: the CD-ROM drive's controller, the 1 KB NVRAM on its I2C lines and the
// chunky-to-planar converter. Behind it, the drive (a Chinon O-658, as its INFO answer says) keeps its own time,
// stepped once a scanline: it spins up, seeks, reads at single or double speed and plays CD audio at single speed.

#pragma once

#include "devices/storage/optical/cd_image/cd_image.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::cores::amiga {

class Akiko {
public:
  // Chip RAM, which the controller reads commands from and writes answers and sectors to.
  struct Bus {
    void* context = nullptr;
    std::uint8_t (*read8)(void* context, std::uint32_t address) = nullptr;
    void (*write8)(void* context, std::uint32_t address, std::uint8_t value) = nullptr;
  };

  Akiko(Bus bus, std::int64_t line_ns);

  void reset();
  // The disc in the drive (nullptr: none).
  void insert(std::shared_ptr<const devices::optical::CdImage> disc);

  // The registers, as the CPU reaches them in 16-bit halves (the high half first) or bytes.
  std::uint16_t read16(std::uint32_t address);
  void write16(std::uint32_t address, std::uint16_t value);
  std::uint8_t read8(std::uint32_t address);
  void write8(std::uint32_t address, std::uint8_t value);

  // One scanline of time; true while the controller asks for an interrupt (INT2).
  bool tick_line();
  [[nodiscard]] bool irq() const { return (intreq_ & intena_ & 0xFE000000u) != 0; }

  // The CD audio's mute: CIA-A's PA0 low as an output (the cd.device raises it to play).
  void set_mute(bool mute) { muted_ = mute; }
  // CD audio for one frame, mixed onto `out` (stereo s16 at 48 kHz).
  void mix_audio(std::span<std::int16_t> out);

  void sync_state(emu::StateArchive& archive);

  // The NVRAM's 1 KB, kept between sessions; anything but 1 KB is a fresh chip (zeros).
  [[nodiscard]] std::vector<std::uint8_t> nvram() const { return {nvram_.begin(), nvram_.end()}; }
  void set_nvram(std::span<const std::uint8_t> data);

private:
  void write_byte(std::uint32_t address, std::uint8_t value);
  void run_rings();
  void execute_command();
  void answer(std::span<const std::uint8_t> payload);
  void drive_tick();
  void deliver_sector();
  void build_toc();
  void push_toc_entry();
  void play_notify(int status);
  [[nodiscard]] std::int64_t seek_ns(std::int32_t lba) const;
  [[nodiscard]] bool present() const { return disc_ != nullptr && !toc_.empty(); }
  [[nodiscard]] bool rx_idle() const { return result_length_ == 0; }
  void c2p_convert();
  void i2c_update();
  std::uint8_t mem8(std::uint32_t address) const { return bus_.read8(bus_.context, address & 0xFFFFFF); }
  void mem8(std::uint32_t address, std::uint8_t value) { bus_.write8(bus_.context, address & 0xFFFFFF, value); }

  Bus bus_;
  std::int64_t line_ns_;
  std::shared_ptr<const devices::optical::CdImage> disc_;
  std::vector<std::array<std::uint8_t, 13>> toc_; // A0, A1, A2, then each track

  // ---- the controller (akiko.v) ----
  std::uint32_t intreq_ = 0, intena_ = 0;
  std::uint32_t address_data_ = 0; // the sector buffers
  std::uint32_t address_misc_ = 0; // the rings: answers at +0, subcodes at +0x100, commands at +0x200
  std::uint32_t flags_ = 0;
  std::uint16_t pbx_ = 0; // the sector buffers the program wants filled
  std::uint8_t subcode_offset_ = 0;
  std::uint8_t tx_index_ = 0, rx_index_ = 0, tx_compare_ = 0, rx_compare_ = 0;
  std::vector<std::uint8_t> tx_fifo_;      // command bytes fetched, not yet parsed
  std::array<std::uint8_t, 32> command_{}; // the command being gathered
  int command_length_ = 0;
  std::int64_t turnaround_ns_ = 0; // the drive's pause before it takes a complete command
  bool waiting_reply_ = false;
  std::array<std::uint8_t, 32> result_{}; // the drive's answer, going out through the receive ring
  int result_length_ = 0, result_offset_ = 0;
  bool result_held_ = false; // an answer kept back until the program saw its command go out
  std::uint16_t sector_counter_ = 0;
  std::int64_t sector_tick_ns_ = 0;
  bool sector_owed_ = false;

  // ---- the drive (akiko_cd32.cpp) ----
  int initialized_ = 0; // 2 once the program has asked for the drive's identity
  bool door_ = true;    // the door is shut (1 in the status byte)
  bool playing_ = false, paused_ = false;
  std::uint8_t led_ = 0;
  int speed_ = 1;
  std::int32_t data_base_ = -1, data_end_ = -1; // the sectors a data read delivers (base + the sector counter)
  std::int32_t head_ = 0;
  std::int64_t seek_wait_ns_ = 0; // until a data read's first sector is under the head
  std::int64_t spin_wait_ns_ = 0; // until the disc has spun up
  bool spun_before_ = false;
  int toc_push_ = -1; // the next TOC packet while the lead-in is read, else -1
  std::int64_t toc_wait_ns_ = 0;
  bool toc_tail_ = false;
  std::int64_t hold_ns_ = 0; // commands wait after the TOC packets
  int media_push_ = 0;       // a media-status answer owed: 1 present, 2 absent
  int audio_timeout_ = 0;    // 1: the play has started (owes a notice), -1/-2: ended, -3: bad
  std::int64_t notify_wait_ns_ = 0;
  std::int32_t cdda_next_ = -1, cdda_end_ = -1;
  std::int64_t cdda_wait_ns_ = 0;

  // CD audio at 44.1 kHz waiting to be mixed
  std::vector<std::int16_t> audio_;
  std::uint64_t audio_phase_ = 0;
  bool muted_ = false; // set every line from the CIA (not state of its own)

  // ---- chunky to planar ----
  std::uint16_t c2p_high_ = 0;
  std::array<std::uint32_t, 8> c2p_in_{};
  std::array<std::uint32_t, 8> c2p_out_{};
  int c2p_in_index_ = 0, c2p_out_index_ = 0;
  std::uint16_t c2p_read_low_ = 0;

  // ---- the NVRAM: a 24C08 on Akiko's I2C lines ----
  std::array<std::uint8_t, 1024> nvram_{};
  std::uint8_t nvram_io_ = 0, nvram_dir_ = 0;
  bool scl_ = true, sda_ = true, sda_in_ = true;
  int i2c_state_ = 0; // 0 idle, 1 device, 2 word, 3 write data, 4 read data
  int i2c_bit_ = 0;
  std::uint8_t i2c_byte_ = 0;
  std::uint16_t i2c_address_ = 0;
  bool i2c_reading_ = false;
};

} // namespace vitrine::cores::amiga
