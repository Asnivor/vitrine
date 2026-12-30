// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/controllers/fdc_host.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace vitrine::devices {

// The Western Digital WD1772 (and VLSI's VL1772) of the MGT +D and DISCiPLE, and the WD1770 of the BBC
// Micro B+, Master and the Acorn, Opus and Watford disc interfaces (set_1770: its slower step rates):
// written from the datasheet (WD177X-00, in Jean Louis-Guerin's corrected edition of 2015), not from
// another emulator.
//
// It runs as the chip does, against the turning disk: the head's place on the track comes from the
// drive's rotation, address marks are found in the track's cells (an ID after exactly three A1
// syncs, a data mark after three or more), and bytes reach the data register as they pass the head,
// one every 32 us in MFM, raising DRQ; a byte the host has not taken when the next arrives is lost
// (Lost Data). Writes are laid into the track's cells where the head is, as the chip writes them.
//
// - Motor: a command with h = 0 while MO is off turns MO on and waits 6 index pulses (status S5,
//   spin-up, once done); MO goes off after 9 index pulses with no command.
// - Type I: restore, seek, step, step in and out at 6, 12, 2 or 3 ms a step; with v, 15 ms of
//   settling, then an ID with the track register's track and a good CRC within 6 index pulses, or
//   Seek Error. Restore gives up after 255 steps without TR00.
// - Type II: read and write sector (single or m), 15 ms first with e; an ID with the track and sector
//   registers' values and a good CRC within 6 index pulses or Record Not Found; the 1772 compares no
//   side. A read finds its data mark within 43 bytes of the ID, reports a deleted mark in S5 and a
//   bad data CRC in S3; a write waits 22 bytes for the first byte (else Lost Data), then writes 12
//   zeroes, the syncs, the mark of a0, the data (zero and Lost Data for a byte not given) and the CRC.
// - Type III: read address (the 6 ID bytes; the track goes to the sector register), read track (every
//   byte from one index pulse to the next, synchronised on address marks) and write track (from one
//   index pulse to the next: F5 an A1 sync that presets the CRC, F6 a C2 sync, F7 the two CRC bytes).
// - Type IV: force interrupt, at once (i3), at every index pulse (i2), or none (D0).
// - A write to a protected disk ends at once with Write Protect.
//
// - FM (single density, DDEN high: the interface's select): bytes every 64 us, the marks &FE, &FB and
//   &F8 with the clock &C7 and &FC with &D7, six bytes of &00 before them, the CRC from the mark byte;
//   write track takes F7 for the CRC and F8-FE as marks (the CRC preset at each).
//
// Not modelled: write precompensation (it changes nothing a program can see), and the 16-32 us before
// a register written can be read back. The drive is chosen, and its side, by the interface around the
// chip.
//
// set_2797: the WD2797 of the Didaktik 40/80 instead, at 1 MHz (the 1770's step rates, 30 ms for e). It has
// no motor line: the interface runs the drives' motors, and READY is tied high (status bit 7 reads 0). The h
// bit loads the head (Type I's status bit 5; a Type I with neither h nor v unloads it, as do 15 idle
// revolutions), Type II and III load it. Its SSO output picks the side from a Type II or III command's bit 1
// (U); the ID's side is not compared (MDOS writes a 2 there on the second side). Type II's bit 3 is L: 0 reads the
// ID's length code as 256, 512, 1024, 128, 1 as the IBM 128-1024.
class Wd1772 {
public:
  Wd1772() = default;

  // The drives on the cable; MO turns every one of them. The interface selects one (or none).
  std::array<FloppyDrive*, 4> drives{};
  FdcHost* host = nullptr;
  WeakBitRng weak_rng{0};

  void configure_timing(std::int64_t cpu_clock_hz);
  // The WD1770's step rates (6, 12, 20, 30 ms) rather than the 1772's (6, 12, 2, 3).
  void set_1770(bool on) { is_1770_ = on; }
  // The WD2797 (see above).
  void set_2797(bool on) { is_2797_ = on; }
  // A Type I command with nothing to do (a restore with the head at track 0, a seek to the track it is on, no
  // verify) keeps BUSY this many microseconds, as the chip's microcode takes the command (b2's 32 us for a Force
  // Interrupt's), instead of ending as it is written. The 1581's DOS writes a restore and then waits for BUSY to
  // rise (BIT $6000 / BEQ, at $CBF5 in 318045-02); a command ended at once leaves it waiting for ever. Off (0) by
  // default: the machines written against this chip so far are unchanged.
  void set_type1_commit_us(int us) { type1_commit_us_ = us; }
  // A Force Interrupt that comes when a sector's last byte has been given to a write lets the chip put the sector's end
  // on the disk. The Osborne's ROM stops its writes of several sectors so, with a D0 right after the last byte, and
  // Osborne's own disk test counts an error if the last sector isn't there. Off by default: a write stopped anywhere
  // leaves its sector as it was, as for the machines written against this chip so far.
  void set_force_keeps_whole_sector(bool on) { force_keeps_whole_sector_ = on; }
  // The interface runs the drives' motors itself (a one-shot, as the TI BwG's): the chip's MO output is
  // not wired to them, so set_motor leaves the drives' motor_on lines alone.
  void set_external_motor(bool on) { external_motor_ = on; }
  // The interface's READY line is active (the motor one-shot is running): the Type I status reports
  // spin-up complete while it is.
  void set_force_ready(bool on) { force_ready_ = on; }
  // The WD1793 (the Oric's Microdisc and Telestrat; Tandy's Disk BASIC cartridge, RS-DOS): the 2797's head load,
  // timing and READY, but no SSO (the interface picks the side), Type II's bit 1 C enabling a compare of the ID's
  // side with bit 3 S, and the IBM sector lengths only.
  void set_1793(bool on) {
    is_2797_ = on;
    is_1793_ = on;
  }
  // The FD1771 of the TRS-80 Model I's Expansion Interface: FM (single density) only, the 1770's step
  // rates (6, 12, 20, 30 ms), no side select (Type II and III bit 3 is not a side), and the 2797's
  // head-load and READY behaviour, since the interface runs the drives' motors (the &37E0 latch).
  void set_1771(bool on) {
    is_1771_ = on;
    is_2797_ = on;
  }
  [[nodiscard]] bool is_1771() const { return is_1771_; }
  // The WD1791 (Fujitsu MB8876) of the MZ-1E05: the 1793's IBM sector lengths, the 2797's
  // head-load and 1770 step rates, and the drive's READY line in status bit 7 (1 = not ready:
  // no disk, motor off or still spinning up), as the MZ-1E05 boot ROM polls it at &F12C.
  void set_1791(bool on) {
    is_1793_ = on;
    is_2797_ = on;
    ready_from_drive_ = on;
  }
  // READY comes from the selected drive (the Olivetti M20's one-shot on its index pulses): status bit 7 is its inverse
  // as with set_1791, and a Type II or III command to a drive that isn't ready ends at once.
  void set_drive_ready(bool on) {
    ready_from_drive_ = on;
    needs_ready_ = on;
  }
  // The controller's data bus is inverted between the host and the chip (the MZ-1E05): every
  // register read and write is complemented as it crosses the interface.
  void set_inverted_bus(bool on) { inverted_bus_ = on; }
  // Clocked at 16 MHz instead of 8 (Atari's own version, in the Mega STE): MFM at 500 kbit/s, for high-density disks, and
  // every delay halved. Once this has been called the chip only reads tracks of the density it is set to; without it,
  // the density of the disk isn't looked at.
  void set_high_density(bool on);
  void select(int drive, int side, bool double_density = true);
  [[nodiscard]] int selected_drive() const { return drive_; }
  [[nodiscard]] int selected_side() const { return side_; }

  void reset();  // MR*
  void clock(int cpu_cycles);

  // A0/A1: 0 status/command, 1 track, 2 sector, 3 data.
  std::uint8_t read(int reg);
  void write(int reg, std::uint8_t value);
  // A register as a read would give it, without a read's side effects (INTRQ and DRQ left be): tools.
  [[nodiscard]] std::uint8_t peek(int reg) const {
    std::uint8_t value = 0;
    switch (reg & 3) {
    case 0: value = status(); break;
    case 1: value = track_; break;
    case 2: value = sector_; break;
    default: value = data_; break;
    }
    return inverted_bus_ ? static_cast<std::uint8_t>(~value) : value;
  }

  [[nodiscard]] bool intrq() const { return intrq_; }
  [[nodiscard]] bool drq() const { return drq_; }

  // For a machine that ends a multiple-sector command when its DMA controller's count is out: the sector under way is
  // the last, and the command finishes after it without an error.
  void end_with_this_sector() {
    if ((command_ & 0xC0) == 0x80) {
      command_ &= 0xEF;
    }
  }
  [[nodiscard]] bool busy() const { return busy_; }
  [[nodiscard]] bool motor_on() const { return motor_; }
  [[nodiscard]] std::uint8_t track_register() const { return track_; }
  [[nodiscard]] std::uint8_t sector_register() const { return sector_; }

  void sync_state(emu::StateArchive& ar);

private:
  enum class Phase : int {
    Idle,
    SpinUp,          // MO on: 6 index pulses
    Settle,          // 15 ms (e, or before a verify)
    Step,            // a step pulse, then the rate's delay
    Verify,          // the next good ID with the track register's track
    Search,          // the ID of the sector wanted
    ReadData,        // the data field's bytes passing the head
    WriteGap,        // 22 bytes after the ID: the first byte must be in
    WriteData,       // the data field going down
    ReadAddress,     // the next ID's six bytes
    ReadTrackIndex,  // waiting for the index pulse
    ReadTrack,       // every byte to the next index pulse
    WriteTrackFirst, // 3 byte times for the first byte
    WriteTrackIndex, // waiting for the index pulse
    WriteTrack,      // every byte to the next index pulse
  };

  // An address mark found on the track.
  struct Mark {
    int sync_cell = 0;   // where its first A1 starts
    int body_cell = 0;   // the cell after the mark byte: an ID's C, a data field's first byte
    int syncs = 0;
    std::uint8_t mark = 0;
  };

  [[nodiscard]] FloppyDrive* drive() const {
    return drive_ >= 0 && drive_ < static_cast<int>(drives.size()) ? drives[static_cast<std::size_t>(drive_)] : nullptr;
  }
  // The drive's READY: a disk in it, and its motor up to speed.
  [[nodiscard]] bool drive_ready() const {
    const auto* d = drive();
    return d != nullptr && d->disk != nullptr && d->motor_on && d->at_speed();
  }
  [[nodiscard]] FluxDisk::Track track() const;
  [[nodiscard]] bool spinning() const;
  [[nodiscard]] int cell_count() const;
  // the track is recorded at the speed set_high_density didn't choose
  void restore_marks();
  [[nodiscard]] bool other_density(const MfmTrack& track) const;
  [[nodiscard]] int current_cell() const;
  [[nodiscard]] std::int64_t cycles_to_cell(int cell) const;
  [[nodiscard]] std::int64_t read_data_delay(int size) const;
  [[nodiscard]] std::int64_t cycles_to_index() const;
  bool drive_gone(std::int64_t& delay) const;
  [[nodiscard]] std::int64_t byte_cycles() const { return cpu_hz_ * (dden_ ? 32 : 64) / (fast() ? 2'000'000 : 1'000'000); }
  // cells a byte takes: 16 in MFM, 32 in FM
  [[nodiscard]] int cpb() const { return dden_ ? 16 : 32; }
  // a field's bytes off the track from `cell`, as the density reads them
  [[nodiscard]] std::vector<std::uint8_t> read_field(int cell, int count);
  // the CRC of a field from its mark: after the three A1 syncs in MFM, from the mark in FM
  [[nodiscard]] std::uint16_t field_crc(std::uint8_t mark, const std::uint8_t* bytes, std::size_t count) const;
  // where the data starts in a write's buffer: after 12 zeroes, three syncs and the mark (MFM), or six
  // zeroes and the mark (FM)
  [[nodiscard]] int data_offset() const { return dden_ ? 16 : 7; }
  [[nodiscard]] std::int64_t ms(int milliseconds) const { return cpu_hz_ * milliseconds / (fast() ? 2000 : 1000); }
  [[nodiscard]] bool fast() const { return high_density_.value_or(false); }

  void scan_marks();
  [[nodiscard]] int next_id_after(int cell) const;
  void wait_for_next_id();
  void resume_search();

  void set_motor(bool on);
  void set_intrq(bool on);
  void set_drq(bool on);
  void on_index();
  void event();
  void finish(std::uint8_t error_bits = 0);
  [[nodiscard]] std::uint8_t status() const;

  void command(std::uint8_t cmd);
  void force_interrupt(std::uint8_t cmd);
  void begin_after_spin_up();
  void begin_type1();
  void step_once();
  void begin_verify();
  void begin_type2_search();
  void begin_read_address();
  void begin_read_track();
  void begin_write_track();
  void id_passed();
  void start_read_data(int id_index);
  void start_write_data();
  void write_data_byte();
  void end_write_field();
  void commit_write(int start_cell, const std::vector<std::uint8_t>& bytes, int sync_count, int sync_at);
  void read_track_bytes();
  void write_track_byte();
  void end_write_track();

  // A sector's length from its ID's code: the IBM 128 << n, the 2797's other order with L = 0, or the FD1771's groups
  // of 16 bytes with b = 0 (none is 256 of them).
  [[nodiscard]] int sector_size(std::uint8_t n) const {
    if (is_1771_) {
      return (command_ & 0x08) != 0 ? 128 << (n & 3) : 16 * (n == 0 ? 256 : n);
    }
    return is_2797_ && !is_1793_ && (command_ & 0x08) == 0 ? 128 << ((n + 1) & 3) : 128 << (n & 3);
  }

  std::int64_t cpu_hz_ = 3'546'900;
  bool is_1770_ = false;
  bool is_2797_ = false;
  bool is_1793_ = false;
  bool is_1771_ = false;
  bool ready_from_drive_ = false;  // WD1791/MB8876: status bit 7 is the drive's READY line
  bool needs_ready_ = false;       // set_drive_ready
  bool inverted_bus_ = false;      // the interface complements the data bus
  bool external_motor_ = false;
  bool force_ready_ = false;

  // registers
  std::uint8_t status_ = 0;   // the error/flag bits of the last command (S1-S6 as the command left them)
  std::uint8_t command_ = 0;
  std::uint8_t track_ = 0;
  std::uint8_t sector_ = 0;
  std::uint8_t data_ = 0;
  std::uint8_t dsr_ = 0;      // the target track of a seek
  bool type1_ = true;         // the status register shows Type I bits
  bool busy_ = false;
  bool intrq_ = false;
  bool drq_ = false;
  bool motor_ = false;
  bool spun_up_ = false;      // S5 of Type I: the spin-up sequence has completed
  bool step_in_ = true;       // the direction of the last step
  bool int_on_index_ = false; // Force Interrupt i2
  bool int_sticky_ = false;   // Force Interrupt i3 (D8): status reads and commands keep INTRQ
  std::int64_t intrq_delay_ = 0;  // D8's INTRQ to come, in CPU cycles (the command takes 32 us to act)

  // the drive and side the interface selects
  int drive_ = 0;
  int side_ = 0;
  bool dden_ = true;
  std::optional<bool> high_density_; // set_high_density; nothing: any density is read

  // timing
  Phase phase_ = Phase::Idle;
  std::int64_t wait_ = 0;       // cycles to the phase's next event (INT64_MAX: an index pulse or a mark)
  int index_count_ = 0;         // index pulses since power-on
  int phase_index_ = 0;         // the index count when the phase began (spin-up, the 6-pulse searches)
  int idle_index_ = 0;          // index pulses since the last command ended (MO goes off at 9)
  int steps_ = 0;               // a restore's steps so far
  bool seek_mode_ = false;      // Type I: restore/seek (step until the track register reaches DSR)
  int after_settle_ = 0;        // what the 15 ms settle leads to: 0 verify, 1 Type II, 2 Type III, 3 the end
  int type1_commit_us_ = 0;     // set_type1_commit_us (configuration, not state)
  bool force_keeps_whole_sector_ = false;  // set_force_keeps_whole_sector (configuration, not state)
  bool crc_low_pending_ = false;  // write track: an F7's second CRC byte still to go down
  int last_rotation_ = 0;

  // the track under the head while a command looks at it (rebuilt as needed, not saved)
  std::vector<Mark> marks_;
  bool marks_valid_ = false;
  bool marks_lost_ = false;  // a state has been loaded: they are to be found again before the chip runs on
  int pending_id_ = -1;         // the mark index whose end the search waits for

  // a transfer in progress
  std::vector<std::uint8_t> buffer_;  // read: the field's bytes and CRC; write: the bytes to lay down
  int buffer_pos_ = 0;
  int field_cell_ = 0;                // where the field's first byte starts
  std::uint16_t crc_ = 0;
  bool deleted_ = false;
  int sync_at_ = 0;                   // write: where the syncs begin in buffer_ (track writes: unused)
  std::vector<std::uint8_t> track_bytes_;  // write track: the bytes as written, F5-F7 interpreted
  std::vector<std::uint8_t> track_syncs_;  // write track: 1 = an A1 sync, 2 = a C2 sync at that byte
  std::vector<std::int32_t> stream_cells_; // read track: where each byte ends
};

} // namespace vitrine::devices
