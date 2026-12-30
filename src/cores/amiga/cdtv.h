// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: Minimig-AGA (MiSTer) @ cae1196083
//               rtl/cdtv_bridge.v (GPL-3.0-or-later, Copyright 2026, the CDTV native-mode
// bridge): the DMAC's registers, its DMA from the sector FIFO and its interrupts, the 6525 TPI with its interrupt
// latch and the CD audio volume shifted into port B, the command and answer FIFOs; rtl/cpu_wrapper.v: the DMAC's
// autoconfig identity; rtl/cdtv_nvram.v: the battery-backed RAM. Main_MiSTer support/minimig/cdtv_cd.cpp
// (GPL-3.0-or-later): the CD drive (a Matsushita CR-511's commands and answers, its status changes, sector reads at
// single speed and CD audio). MAME src/devices/bus/amiga/cpuslot/a570.cpp (GPL-2.0-or-later, copyright-holder Dirk
// Best): the A570's bookmark EEPROMs.
//
// The CDTV's DMAC (390563-01), a Zorro II board first in the autoconfig chain, with the TPI and the drive behind it,
// and the 16 KB battery-backed RAM at 0xDC8000. The drive keeps its own time, stepped once a scanline.
#pragma once

#include "devices/storage/optical/cd_image/cd_image.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::cores::amiga {

class Cdtv {
public:
  // Memory the DMAC writes sectors into.
  struct Bus {
    void* context = nullptr;
    void (*write8)(void* context, std::uint32_t address, std::uint8_t value) = nullptr;
  };
  // The DMAC's autoconfig identity: Commodore West Chester (514), product 3.
  static constexpr std::uint16_t kManufacturer = 0x0202;
  static constexpr std::uint8_t kProduct = 0x03;
  static constexpr std::uint8_t kFlags = 0x40;

  Cdtv(Bus bus, std::int64_t line_ns);

  void reset();
  // The disc in the drive (nullptr: none).
  void insert(std::shared_ptr<const devices::optical::CdImage> disc);

  // The DMAC's 64 KB, as the CPU reaches them in words or bytes (the address's low 16 bits count).
  std::uint16_t read16(std::uint32_t address);
  void write16(std::uint32_t address, std::uint16_t value);
  std::uint8_t read8(std::uint32_t address);
  void write8(std::uint32_t address, std::uint8_t value);

  // The battery-backed RAM at 0xDC8000-0xDCFFFF: 16 KB, one byte per address (the window's lower half repeated).
  // The A570's: two 2 KB EEPROMs, one on each byte lane, of which the 0x800 window repeated reaches 1 KB each
  // (MAME's a570.cpp maps them so), so 2 KB in all.
  std::uint8_t nvram_read8(std::uint32_t address) const { return nvram_[address & nvram_mask_]; }
  std::uint16_t nvram_read16(std::uint32_t address) const;
  void nvram_write8(std::uint32_t address, std::uint8_t value) { nvram_[address & nvram_mask_] = value; }
  void set_a570_nvram() { nvram_mask_ = 0x7FF; }
  void nvram_write16(std::uint32_t address, std::uint16_t value);

  // The front panel's four keys, which the remote control has too. While a program has given them to the drive (its
  // command A3), they work the audio CD themselves; otherwise the computer gets them as keys.
  enum class PanelKey : std::uint8_t { Stop, Play, Rewind, Forward };
  [[nodiscard]] bool panel_on() const { return panel_on_; }
  void press_panel(PanelKey key, bool held);
  void sync_panel(emu::StateArchive& archive);

  // One scanline of time; true while the DMAC or the TPI asks for an interrupt (INT2).
  bool tick_line();
  [[nodiscard]] bool irq() const;

  // CD audio for one frame, mixed onto `out` (stereo s16 at 48 kHz).
  void mix_audio(std::span<std::int16_t> out);

  void sync_state(emu::StateArchive& archive);

  // The battery RAM's 16 KB (the A570's 2 KB), kept between sessions; any other size is a fresh battery (zeros).
  [[nodiscard]] std::vector<std::uint8_t> nvram() const {
    return {nvram_.begin(), nvram_.begin() + static_cast<std::ptrdiff_t>(nvram_mask_ + 1)};
  }
  void set_nvram(std::span<const std::uint8_t> data);

private:
  enum class Access { Read, WriteHigh, WriteLow, WriteWord };
  std::uint16_t access(std::uint32_t offset, Access kind, std::uint16_t value);
  std::uint8_t tpi_read(int reg) const;
  void tpi_write(int reg, std::uint8_t data);
  void edges(std::uint8_t mask); // pulses on the TPI's interrupt inputs
  void update_tpi();
  void run_dma();
  void port_reset();

  // ---- the drive (cdtv_cd.cpp) ----
  void drive_tick();
  void dispatch();
  void push_reply(std::span<const std::uint8_t> reply);
  void push_sector(std::span<const std::uint8_t> bytes);
  void stch() { edges(0x04); }
  bool stch_acked();
  void stop_play();
  void cdda_pump();
  void read_pump();
  int cmd_subq(std::uint8_t* out);
  int cmd_read_toc(std::uint8_t* out);
  int cmd_info(std::uint8_t* out);
  int cmd_play(std::uint8_t* out);
  void play_from(std::int32_t start);
  [[nodiscard]] std::int64_t timer(std::int64_t ms) const { return now_ns_ + ms * 1'000'000; }
  [[nodiscard]] std::int32_t leadout() const;
  [[nodiscard]] const devices::optical::CdTrack* track_at(std::int32_t lba) const;

  Bus bus_;
  std::int64_t line_ns_;
  std::shared_ptr<const devices::optical::CdImage> disc_;

  // ---- the DMAC ----
  std::uint8_t istr_ = 0, cntr_ = 0;
  std::uint32_t wtc_ = 0, acr_ = 0;
  bool dma_ = false, dma_armed_ = false;
  // ---- the TPI ----
  std::uint8_t tp_b_ = 0, tp_ad_ = 0, tp_bd_ = 0, tp_cd_ = 0, tp_cr_ = 0, tp_imask_ = 0, tp_air_ = 0;
  std::uint8_t tp_ilatch_ = 0, tp_ilatch2_ = 0;
  std::uint16_t dac_shift_ = 0, volume_ = 0;
  bool volume_latched_ = false;
  bool stch_ack_ = false;
  std::int64_t scor_ns_ = 0;
  // ---- the FIFOs between the computer and the drive ----
  std::vector<std::uint8_t> command_in_;  // command bytes the drive hasn't taken
  std::array<std::uint8_t, 32> answer_{}; // the drive's answers (a 32-byte ring)
  std::uint8_t answer_write_ = 0, answer_read_ = 0, last_answer_ = 0;
  std::vector<std::uint8_t> sectors_; // sector bytes the DMA hasn't taken (8 KB at most)
  std::size_t sectors_read_ = 0;

  // ---- the drive ----
  std::int64_t now_ns_ = 0;
  std::array<std::uint8_t, 16> command_{};
  int command_index_ = 0, command_need_ = 0;
  bool motor_ = false, ready_ = false, media_ = false, playing_ = false, finished_ = false, error_ = false;
  bool paused_ = false;
  std::uint16_t sector_size_ = 2048;
  std::uint8_t audio_status_ = 0x15;
  std::int32_t play_next_ = -1, play_end_ = -1, last_lba_ = 0;
  std::int64_t cdda_next_ns_ = 0;
  std::uint32_t read_lba_ = 0;
  std::uint16_t read_count_ = 0, read_left_ = 0;
  std::int64_t read_start_ns_ = 0, read_next_ns_ = 0, seek_end_ns_ = 0; // seek_end_ns_ 0: no seek
  int stch_retries_ = 0;
  std::int64_t stch_next_ns_ = 0;
  bool swap_pending_ = false;
  std::int64_t swap_ready_ns_ = 0;
  bool stch_wait_ack_ = false, stch_playstart_pending_ = false;
  bool panel_on_ = false;

  // CD audio at 44.1 kHz waiting to be mixed
  std::vector<std::int16_t> audio_;
  std::uint64_t audio_phase_ = 0;

  std::array<std::uint8_t, 16384> nvram_{};
  std::uint32_t nvram_mask_ = 0x3FFF;
};

} // namespace vitrine::cores::amiga
