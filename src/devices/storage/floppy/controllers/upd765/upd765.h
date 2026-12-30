// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/controllers/fdc_host.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/media/mfm_format.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace vitrine::devices {

// The NEC uPD765A floppy controller of the Spectrum +3 and the Amstrad CPC: the command, execution
// and result phases; overlapped seeks timed by the step rate and the drive's mechanics; reads that
// wait for sectors to come round under the head and deliver bytes at the data rate; overrun when
// the host stops taking (or giving) bytes; read/write/format/scan/read-track/read-ID; weak sectors.
// Its behaviour is checked against Kevin Thacker's FDC test suites run on a real 6128 and against
// Arnold (see the C# original's notes, carried into comments here).
//
// The host maps ports to read_status() (MSR), read_data() and write_data(), and calls clock() as
// the CPU runs. Drives are attached by pointer; two unit numbers may name one drive (the CPC wires
// a single select line).
class Upd765 {
public:
  Upd765() { recompute_timing(); }

  std::array<FloppyDrive*, 4> drives{};
  FdcHost* host = nullptr;
  // A write asks for its bytes one at a time, at the disk's pace, and the INT line falls between them. Off, the line
  // stays up and the chip takes bytes as fast as they come, which only a machine that counts the line's edges can tell.
  bool paced_writes = false;
  // Wiring: the READY input tied high (a WD37C65 board that doesn't connect it, as the Didaktik 80's MDOS 2 board):
  // every fitted drive is ready to seek and to Sense Drive Status, with or without a disk or its motor (a drive's
  // track 0 sensor works regardless), and no ready change ever interrupts. A read or write still needs the disk
  // turning (without one there would be no index pulses: here, NR).
  bool ready_tied = false;
  // Wiring: READY is tied high for all four unit numbers, fitted or not, as on a PC-style board (the A5000's
  // 82C710): leaving reset, the polling reports every unit ready, so four Sense Interrupts give C0 to C3.
  bool ready_all_units = false;
  // Wiring: whether a drive's ready line changing raises an interrupt. Off on NEC's PC-80S31, whose disk ROM (02B3)
  // issues RECALIBRATE after spin-up and expects the interrupt to report the seek, never a stale ST0 of C0.
  bool ready_change_irq = true;
  // Whether ready changes found together raise one interrupt between them, rather than one each. The IBM PC needs it:
  // after a reset all four units report ready, its BIOS sends one Sense Interrupt, and the next interrupt it gets has to
  // be its RECALIBRATE's (1501512, INT 13h function 0 and the diskette test in POST).
  bool ready_changes_share_irq = false;
  // Whether a seek or recalibrate of a drive that isn't ready takes the 150 us that NEC's data sheet gives, rather than
  // no time. The PC-9801VM's BIOS (1D7Ah) recalibrates all four drives with their interrupt enabled, and only then
  // clears its flags: an interrupt at once is lost, and it finds no drives.
  bool not_ready_seeks_take_time = false;
  // Wiring, with READY tied high: a command that reads or writes looks for index pulses, so with no disk turning it goes
  // on for as long as that lasts, and the computer has to give up and reset the chip. Without this it ends with NR.
  bool waits_for_disk = false;
  // Wiring: the TS (two-sided) input reads high whatever the write-protect state, as on the PC-80S31 (disk ROM 07DD
  // waits for it).
  bool two_side_high = false;
  // Wiring: data moves at a fixed 500 kbit/s cell rate (1 us cells) rather than at the disk's own rate: the
  // PC-80S31K's 2HD mode (port F4 bit 5).
  bool fixed_high_rate = false;
  // Wiring: the data rate the board's separator is set to, in kbit/s (0: any). A track recorded at a rate more than
  // a fifth away reads no address marks (MA), as a double-density disk does at a PC controller's 500 kbit/s: how
  // RISC OS 3's ADFS tells the A5000's disk densities apart.
  int data_rate_kbps = 0;
  // Wiring: whether the board's data separator recovers FM. The chip reads and writes either density (the
  // command's MF bit), but the CPC's and the +3's separators are MFM only: an FM command finds no address
  // mark on any track, FM-formatted or not (Kevin Thacker's fdc_gen and fdc_read on a 6128: "read id fm on
  // fm" ends MA). An FM FORMAT still writes its track. A WD37C65's own separator does both.
  bool fm_reads = true;
  // READ DATA and READ ID find IDs that lie inside another sector's data field, as the chip does. Off keeps the
  // behaviour of the ported machines, whose disks were only checked without it.
  bool nested_ids = false;
  // Wiring: the chip is clocked at 8 MHz for 500 kbit/s, as the X68000's is: SPECIFY's times are the datasheet's, half
  // those at 4 MHz, and so is every other time the chip counts itself.
  bool clock_8mhz = false;
  // FORMAT leaves the gap after each sector that the command asks for (GPL), and a write leaves the track within a
  // revolution. Off, every track is laid out with the PC's usual gap. Sixteen sectors of 256 bytes, which the QX-10
  // formats, are then longer than a revolution, and FORMAT writes over the first. Off by default.
  bool uses_format_gap = false;
  // The chip is a uPD72065, a uPD765A with three commands more: 34 (leave standby), 35 (standby) and 36 (software
  // reset). None has a result.
  bool upd72065 = false;
  // The chip has the Intel 82077's further commands, as the PC's later combined I/O chips do (the Risc PC's 37C665):
  // DUMPREG (0E), PERPENDICULAR MODE (12), CONFIGURE (13), LOCK (14, 94), and VERSION answers 90. Their settings are
  // kept and given back; none changes how this model works.
  bool i82077 = false;
  WeakBitRng weak_rng{0};

  void configure_timing(std::int64_t cpu_clock_hz);
  [[nodiscard]] std::int64_t cpu_clock_hz() const { return cpu_hz_; }
  [[nodiscard]] bool int_pending() const { return int_active_; }
  // The INT pin itself. Without DMA it also rises for each byte that the chip has or wants, which int_pending() leaves
  // out: a machine whose program waits for the bytes by this line (the Bondwell 14) reads it here.
  [[nodiscard]] bool int_line() const {
    return int_active_ || (non_dma_ && phase_ == Phase::Execution && !searching_ && !post_ && exec_byte_ready_);
  }
  [[nodiscard]] bool drq() const {
    return !non_dma_ && phase_ == Phase::Execution && !searching_ && !post_ && exec_byte_ready_;
  }
  [[nodiscard]] bool active() const { return phase_ != Phase::Idle; }
  // A read or write is looking for index pulses that don't come (see waits_for_disk).
  [[nodiscard]] bool waiting_for_disk() const { return waiting_for_disk_; }

  void reset();
  void clock(int cpu_cycles);

  [[nodiscard]] std::uint8_t read_status();
  std::uint8_t read_data();
  void write_data(std::uint8_t data);
  // DMA mode (SPECIFY's ND bit 0), as the Hector Disc II uses it: the chip asks for or offers each
  // execution byte on the DRQ line (FdcHost::on_fdc_data_request), and the host's NMI handler takes
  // or supplies it through these instead of the data register. Outside a DMA execution phase they do
  // nothing (read returns &FF).
  std::uint8_t dma_read();
  void dma_write(std::uint8_t value);
  [[nodiscard]] bool data_request() const { return drq_; }
  // Which way that byte goes: true to the disk. (The status register doesn't say in DMA mode.)
  [[nodiscard]] bool data_request_is_write() const { return exec_write_; }
  // The TC input, for a machine that wires it (the Amstrad PCW's gate array; the CPC and the +3 don't): asserted
  // during a read or write's execution phase, the transfer stops after the bytes taken so far and the command ends
  // as a normal termination (IC = 00, no EN) with the next sector's R, or C + 1 and R = 1 after EOT (the datasheet's
  // table for MT = 0). Asserted once a read or write has ended but before its result is read, the same (this model
  // ends a transfer a little sooner than the chip would notice TC).
  void terminal_count();

  void sync_state(emu::StateArchive& ar);

private:
  enum class Phase { Idle, Command, Execution, Result };
  enum class ScanCondition { None, Equal, LowOrEqual, HighOrEqual };

  FloppyDrive* active_drive() const { return drives[static_cast<std::size_t>(unit_ & 3)]; }
  // the READY line as this unit's drive gives it (see ready_tied)
  [[nodiscard]] bool line_ready(const FloppyDrive* d) const { return d != nullptr && (ready_tied || d->ready()); }
  std::vector<TrackSector>* write_list();

  void recompute_timing();
  void end_search();
  std::uint8_t segment_r() const;
  void begin_gap(int cell);
  void not_ready(std::uint8_t r);
  bool at_sector_boundary_not_ready(std::uint8_t& next_r) const;
  std::int64_t cycles_until_cell(const MfmTrack* track, int cell, std::int64_t after = 0) const;
  std::int64_t head_load_cycles() const { return head_loaded_cycles_ > 0 ? 0 : cpu_hz_ * hlt_ms_ / 1000; }
  std::int64_t cycles_until_second_index(std::int64_t after = 0) const;
  std::int64_t cycles_until_index(std::int64_t after = 0) const;
  // From the index hole to FORMAT's first ID byte request: gap 4a (80), sync (12), the index mark (4),
  // gap 1 (50), sync (12) and the ID mark (4), 162 MFM bytes of 32 us. The datasheet's track layout;
  // when within the last bytes the request is raised is not measured.
  [[nodiscard]] std::int64_t format_preamble_cycles() const { return chip_time(162 * 32); }
  // A time given in microseconds at 4 MHz.
  [[nodiscard]] std::int64_t chip_time(std::int64_t us) const {
    return cpu_hz_ * us / (clock_8mhz ? 2'000'000 : 1'000'000);
  }
  bool continue_on_second_side();
  void begin_search(std::int64_t cycles, std::int64_t hlt, bool then_result);
  void begin_post();
  void write_overrun();
  void overrun();
  void clock_seeks(int cpu_cycles);
  void poll_ready();
  void step_drive(int u, FloppyDrive& drive, bool outward);
  void complete_seek(int u);
  int effective_step_cycles(int u) const;
  int settle_cycles(int u) const;

  void begin_command(std::uint8_t cmd);
  void execute();
  [[nodiscard]] bool must_wait_for_disk() const;
  void do_specify();
  void do_seek(bool recalibrate);
  void do_sense_interrupt();
  void do_sense_drive();
  void do_read_id();
  void do_read_data(bool read_deleted);
  void do_version();
  bool begin_82077(std::uint8_t cmd);
  void do_82077();
  void do_write_data(bool deleted);
  void do_format();
  void begin_write_execution(int expected_bytes, bool format);
  void finalize_write_exec();
  void finalize_write();
  void commit_written_sectors(int bytes, std::uint8_t fill);
  bool write_sector_boundary(int bytes, std::uint8_t& next_r);
  void finalize_format();
  [[nodiscard]] int revolution_cells(const FloppyDrive& drive) const;
  void do_read_track();
  void do_scan(ScanCondition condition);
  void finalize_scan_sector();
  void finish_scan();
  void do_invalid();
  void prepare_result_chrn(std::uint8_t st0, std::uint8_t st1, std::uint8_t st2, std::uint8_t c, std::uint8_t h,
                           std::uint8_t r, std::uint8_t n, bool raw_st0 = false);
  void enter_result();
  void enter_result_prepared(bool raise = true);
  void raise_int();
  void lower_int();
  void update_drq();
  void apply_terminal_count();
  [[nodiscard]] FluxDisk::Track readable_track(FloppyDrive& d);

  std::int64_t cpu_hz_ = 3'546'900;
  Phase phase_ = Phase::Idle;
  int opcode_ = 0;
  bool mt_ = false, mf_ = false, sk_ = false;
  std::array<std::uint8_t, 9> params_{};
  int param_count_ = 0, param_needed_ = 0;
  std::array<std::uint8_t, 10> result_{}; // the 82077's DUMPREG alone gives more than seven
  std::array<std::uint8_t, 2> specify_{};   // as last given, for DUMPREG
  std::array<std::uint8_t, 3> configure_{0, 0x20, 0};
  std::uint8_t perpendicular_ = 0;
  bool lock_ = false;
  int res_ptr_ = 0, res_len_ = 0;
  std::vector<std::uint8_t> exec_;
  int exec_ptr_ = 0;
  bool exec_byte_ready_ = false; // a transfer byte is available (delivered/accepted on demand)
  bool exec_write_ = false;      // true: the host writes into the FDC (write/format/scan)
  bool format_mode_ = false;
  // Overrun: a byte the host does not take (or supply) for 8 byte times ends the command with OR.
  bool exec_started_ = false;
  std::int64_t exec_idle_cycles_ = 0;
  // The search for a read's first sector (MSR &10 during head load, then EXM); _then_result: a
  // search that ends in the result phase (a missing sector, reported after two index holes).
  bool searching_ = false;
  bool search_then_result_ = false;
  std::int64_t search_cycles_ = 0;
  std::int64_t search_total_ = 0;
  std::int64_t search_hlt_ = 0;
  // The head stays loaded for HUT after a command; a command inside that needs no head load.
  std::int64_t head_loaded_cycles_ = 0;
  int hut_ms_ = 16;
  // After a read's last byte: the CRC is read before the result phase (~154 us).
  bool post_ = false;
  std::int64_t post_cycles_ = 0;
  // Bytes come off the disc at the data rate (one per 16 cells), sectors where they lie.
  std::int64_t byte_cycles_ = 0;
  std::int64_t stream_cycles_ = 0;
  int pace_start_ = 0;
  std::vector<int> pace_end_;
  std::vector<int> pace_cell_;
  std::vector<int> seg_end_;          // where each read sector ends in exec_
  std::vector<std::uint8_t> seg_r_;   // its R
  std::vector<std::uint8_t> seg_crc_; // bit 0: its data CRC failed; bit 1: SK skipped a sector before it
  [[nodiscard]] std::int64_t overrun_cycles() const { return chip_time(256); }

  std::optional<std::vector<TrackSector>> write_list_;
  std::vector<int> write_targets_;
  bool write_deleted_ = false;
  std::uint8_t format_filler_ = 0;
  std::uint8_t format_n_ = 0;

  int srt_ms_ = 6, hlt_ms_ = 2;
  // SPECIFY's ND bit. Non-DMA until a SPECIFY asks for DMA: neither the CPC nor the +3 has a DMA controller,
  // and both ROMs specify ND = 1 (the chip's power-on state isn't documented).
  bool non_dma_ = true;
  int cycles_per_step_ = 1;

  std::array<bool, 4> seek_active_{};
  std::array<bool, 4> seek_settling_{};
  std::array<int, 4> seek_target_{};
  std::array<int, 4> seek_step_timer_{};
  std::array<int, 4> seek_settle_timer_{};
  std::array<bool, 4> seek_int_pending_{};
  std::array<std::uint8_t, 4> pcn_{};
  std::array<int, 4> read_id_index_{};
  std::array<bool, 4> seek_recal_{};
  std::array<int, 4> recal_pulses_{};
  std::array<bool, 4> seek_ec_{};
  std::array<bool, 4> seek_nr_{};
  std::int64_t seek_clock_ = 0;
  std::array<std::int64_t, 4> last_step_at_{INT64_MIN / 2, INT64_MIN / 2, INT64_MIN / 2, INT64_MIN / 2};
  std::array<bool, 4> last_step_out_{};
  // Polling: while idle the chip watches each unit's READY line, and a change raises an interrupt
  // that Sense Interrupt reports as IC = 11 (&C0 | unit, with NR if the drive went not ready). The
  // lines start not ready, so a drive ready at reset is reported too.
  std::array<bool, 4> polled_ready_{};
  std::array<bool, 4> ready_int_pending_{};

  std::uint8_t write_cyl_ = 0, write_head_ = 0, write_n_ = 0;
  std::int64_t write_gap_cycles_ = 0;
  std::int64_t cmd_busy_cycles_ = 0;
  std::uint8_t write_next_r_ = 0, write_gpl_ = 0;

  ScanCondition scan_condition_ = ScanCondition::None;
  std::vector<std::vector<std::uint8_t>> scan_sectors_;
  int scan_index_ = 0;
  std::uint8_t scan_st0_ = 0, scan_st1_ = 0, scan_st2_ = 0;
  std::uint8_t scan_c_ = 0, scan_h_ = 0, scan_r_ = 0, scan_n_ = 0, scan_stp_ = 0;

  int unit_ = 0;
  int side_ = 0;
  bool int_active_ = false;
  bool second_side_ = false;      // a multi-track command has moved on to side 1 and moved no byte there yet
  bool tc_ = false;               // TC seen during this command's execution phase
  bool waiting_for_disk_ = false; // see waits_for_disk
  bool drq_ = false;              // DMA mode: a byte is ready to be taken or wanted
  bool dma_byte_pending_ = false; // a write byte was taken: raise DRQ again on the next clock
};

} // namespace vitrine::devices
