// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/controllers/fdc_host.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/media/mfm_format.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

// The Western Digital WD1793 of the Beta Disk interface (TR-DOS): positioning (restore, seek, step)
// with the datasheet's step rates and head-settle times, read/write sector (single and multiple),
// read address, read track (a reconstructed stream) and write track (format). Data moves on
// demand as the host polls the data register, or, with paced_reads, a sector's bytes arrive as the
// disk turns; a missing sector reports Record Not Found after the ~1 s the chip spends searching.
class Wd1793 {
public:
  Wd1793() { recompute_timing(); }

  std::array<FloppyDrive*, 4> drives{};
  FdcHost* host = nullptr;
  WeakBitRng weak_rng{0};
  // Some machines tie the drives' READY line true (the Sharp X1: its loader probes both drives at start-up, and
  // Gall Force's disk search times out into Disk read error if an empty drive answers Not Ready). Such a drive
  // reports ready and a command runs, finding only the empty track.
  bool ready_tied = false;
  // A Read Sector's bytes reach the data register at the disk's own rate (a byte every 32 us in
  // double density, or as a flux image's timing says), with Lost Data when the host misses one, and
  // the command ends two byte times after the last, once the CRC has passed. Off, they move as fast
  // as the host reads them. The X1 turns it on: XZR times its reads of a sector written slow.
  bool paced_reads = false;
  // A Write Sector asks for its first byte as the sector comes round, and for each after that as the one before goes to
  // the disk, with Lost Data when the host is late. Off, it asks at once and takes them as fast as they are written.
  // Sanyo's MS-DOS waits to see the command run without a request before it answers one.
  bool paced_writes = false;
  // Read Address gives the next ID that passes the head, as it passes, for a host that needs the time before it. Off, its
  // bytes are there at once, and successive commands take the track's IDs in turn.
  bool paced_addresses = false;
  // A Read Address command whose bytes nobody reads ends with Lost Data once the ID has passed, as the chip's does; off,
  // it waits for the host for ever. The Korvet's CP/M finds a disk's density by whether the command ends.
  bool unread_address_ends = false;
  // The disk was recorded at another density than the machine has set, so nothing on it can be made out.
  bool unreadable = false;
  // How long after HLD the HLT line answers, where HLD loads the heads or starts the motors (the Sanyo MBC-550's does,
  // through a one-shot): a command waits for it, and HLD goes 15 turns after the last one. 0: they are always loaded.
  int head_time_ms = 0;
  // A command ends as soon as the time of its last step is up, as the datasheet has it, and not one step's time later.
  bool exact_steps = false;
  // A recording that reaches the data separator from elsewhere than a drive, as the DEC Rainbow's self-test sends one:
  // whether a read that is looking for its sector found it there.
  bool read_signal(const MfmTrack& track);
  [[nodiscard]] bool head_loaded() const { return head_time_ms == 0 || head_left_ > 0; }

  void configure_timing(std::int64_t cpu_clock_hz);
  // The Microbee's BIOS reads only a Read Address command's four ID bytes (C, H, R, N) and then
  // waits for BUSY to clear; on its WD2793 the command ends there, with no CRC bytes to read.
  void set_read_address_four_bytes(bool on) { read_address_four_bytes_ = on; }
  // The chip's clock at 2 MHz rather than 1, which halves the step and settling times; and bits at twice the rate, for
  // high-density disks. The FM Towns sets the two apart: it reads a high-density disk with both.
  void set_rates(bool clock_2mhz, bool high_density);
  [[nodiscard]] bool int_request() const { return intrq_; }
  [[nodiscard]] bool data_request() const { return drq_; }
  [[nodiscard]] bool active() const { return state_ != State::Idle; }

  void reset();
  void clock(int cpu_cycles);

  // The Beta's system latch (port &FF): drive, side, density; selecting a drive starts its motor.
  void set_system(int drive, int side, bool double_density);

  // The registers (the Beta maps them to ports &1F, &3F, &5F, &7F).
  std::uint8_t read_status();
  void write_command(std::uint8_t value);
  [[nodiscard]] std::uint8_t read_track() const { return track_reg_; }
  void write_track(std::uint8_t value) { track_reg_ = value; }
  [[nodiscard]] std::uint8_t read_sector() const { return sector_reg_; }
  void write_sector(std::uint8_t value) { sector_reg_ = value; }
  std::uint8_t read_data();
  void write_data(std::uint8_t value);

  void sync_state(emu::StateArchive& ar);

private:
  enum class State {
    Idle,
    TypeISeek,    // stepping toward the target cylinder
    TypeISettle,  // head settle after the last step
    TypeIVerify,  // checking an ID's track against the track register
    ReadSearch,   // finding the requested sector
    ReadTransfer, // its bytes going to the data register
    WriteWait,    // paced_writes: the sector coming round
    WriteTransfer,
    ReadAddress, // the 6-byte ID field
    RnfWait,     // not found: the search runs out before Record Not Found
    HeadWait,    // for HLT, before a command that reads or writes
  };

  [[nodiscard]] FluxDisk::Track readable_track(const FloppyDrive* drive) const {
    return drive == nullptr || unreadable ? nullptr : drive->current_track(side_);
  }
  FloppyDrive* active_drive() const { return drives[static_cast<std::size_t>(unit_ & 3)]; }
  [[nodiscard]] bool drive_ready(const FloppyDrive* d) const { return d != nullptr && (ready_tied || d->ready()); }
  void recompute_timing();
  // HLD: how many cycles there are until HLT.
  int load_head();
  void begin_type1(std::uint8_t cmd);
  void begin_type2(std::uint8_t cmd);
  void begin_type3(std::uint8_t cmd);
  void force_interrupt(std::uint8_t cmd);
  void watch_index();
  void tick_seek(int cpu_cycles);
  void do_verify();
  void finish_type1();
  void do_read_search();
  void start_transfer(const SectorLocation& found, const MfmTrack& track, bool at_once);
  void finish_read_sector();
  void tick_paced_read(int cpu_cycles);
  void tick_paced_write(int cpu_cycles);
  // The transfer that begins `lead` cells before its first byte, once the head reaches that place.
  void plan_paced_read(const MfmTrack& track, int first_byte_cell, int lead, std::size_t bytes);
  [[nodiscard]] std::int64_t head_ns(const MfmTrack& track) const;
  [[nodiscard]] std::int64_t cells_ns(const MfmTrack& track, int from, int to) const;
  void start_paced_address(const MfmTrack& track);
  void finish_read_address();
  void finish_type2_error(std::uint8_t status_bit);
  void begin_rnf_wait();
  void start_read_address();
  void start_write_sector();
  void finish_write_sector();
  void start_read_track();
  void start_write_track();
  void finish_write_track();
  std::uint8_t compose_status() const;
  void raise_intrq(bool asserted);
  void raise_drq(bool asserted);

  std::int64_t cpu_hz_ = 3'546'900;
  std::uint8_t status_ = 0, command_ = 0, track_reg_ = 0, sector_reg_ = 0, data_reg_ = 0;
  int unit_ = 0;
  int side_ = 0;
  bool dden_ = true;
  State state_ = State::Idle;
  bool intrq_ = false;
  bool drq_ = false;
  bool type1_status_ = true;  // the status register composed as Type I or Type II/III
  int seek_target_cyl_ = 0;
  int step_dir_ = 0;
  bool verify_after_seek_ = false;
  int cycles_per_step_ = 1;
  int settle_cycles_ = 0;         // Type II/III E flag: 15 ms
  int rnf_timeout_ = 1;           // ~5 revolutions
  int verify_settle_cycles_ = 0;  // Type I verify: 30 ms at the Beta's 1 MHz FDC clock
  bool clock_2mhz_ = false;
  bool high_density_ = false;
  int timer_ = 0;
  std::vector<std::uint8_t> xfer_;
  int xfer_ptr_ = 0;
  // paced_reads: the CPU cycle, from the data mark, at which each data byte and then the CRC's end
  // arrive; how far the transfer has run; and whether this transfer is paced at all.
  std::vector<std::int32_t> xfer_due_;
  std::int64_t xfer_elapsed_ = 0;
  bool xfer_paced_ = false;
  bool xfer_crc_error_ = false;
  bool multi_ = false;
  bool deleted_data_ = false;
  bool format_mode_ = false;
  bool read_address_four_bytes_ = false;
  std::vector<TrackSector> write_sectors_;
  int write_index_ = 0;
  std::vector<std::uint8_t> format_buf_;
  int read_addr_index_ = 0;
  bool index_interrupts_ = false; // a Force Interrupt asked for one at every index pulse
  bool index_before_ = false;
  std::int64_t head_left_ = 0; // head_time_ms: until HLD goes, while no command runs
  int head_wait_ = 0;          // and until HLT
};

} // namespace vitrine::devices
