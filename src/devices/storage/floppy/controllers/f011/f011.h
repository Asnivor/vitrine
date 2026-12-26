// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

// The CSG 4171-F011 (revision C), the Commodore 65's MFM disk controller, with its 512-byte buffer. Written from the
// "C64DX System Specification" (Commodore, 1991), section 2.5.
//
// It works on the disk's cells as they pass the head: it takes syncs and bytes out of them one cell at a time, finds
// a sector by its header, and lays what it writes into the track where the head is. The buffer has a pointer for the
// processor and one for the disk; an "unbuffered" command keeps both at zero, so that the buffer is one register.
//
// Drives 1 to 7 of the serial expansion port are not there: selected, they answer with track 0 alone. The ROM steps drive 1
// in and reports "NO C1565 DRIVE" if it is at track 0 then.
class F011 {
public:
  explicit F011(FloppyDrive& drive) : drive_(drive) {}

  // The rate at which clock() is called.
  void configure_timing(std::int64_t hz);
  // The registers and the buffer as when the power comes on: the drive stands still.
  void power_on();
  // RES: a command under way ends. The control register stays.
  void reset();
  void clock();

  // Registers 0 to 10: control, command, status A and B, track, sector, side, data, clock, step and protect code.
  std::uint8_t read(int reg);
  [[nodiscard]] std::uint8_t peek(int reg) const;
  void write(int reg, std::uint8_t value);

  [[nodiscard]] bool irq() const { return irq_ && (control_ & kIrqEnable) != 0; }
  // The drive's light, which blinks for an error.
  [[nodiscard]] bool led() const;
  // The disk in the drive is another one, or gone.
  void disk_changed();
  // The 512-byte buffer itself: the MEGA65 shows it in its memory as well as through the data register.
  [[nodiscard]] std::array<std::uint8_t, 512>& buffer() { return buffer_; }
  [[nodiscard]] const std::array<std::uint8_t, 512>& buffer() const { return buffer_; }

  void sync_state(emu::StateArchive& ar);

private:
  // the control register
  static constexpr std::uint8_t kIrqEnable = 0x80, kLed = 0x40, kMotor = 0x20, kSwap = 0x10, kSide = 0x08,
                                kDrive = 0x07;

  enum class Phase : std::uint8_t {
    Idle,
    RoundTrip,        // the control bits go out to the drives and the status comes back
    Step,             // for as long as the step register says
    SpinUp,           // six turns
    ReadSector,       // looking for the sector, or reading it
    WriteSector,      // looking for the sector, or in the gap after its header
    WriteField,       // the data field going down
    ReadTrack,        // every byte
    WriteTrackIndex,  // waiting for the index
    WriteTrack,       // every byte to the next index
  };
  // What the bytes since the last sync are.
  enum class Field : std::uint8_t { None, Mark, Header, Data };

  [[nodiscard]] bool local() const { return (control_ & kDrive) == 0; }
  [[nodiscard]] bool turning() const { return local() && drive_.motor_on && drive_.at_speed() && drive_.disk != nullptr; }
  [[nodiscard]] int cells_in_turn() const;
  void command(std::uint8_t value);
  void begin(Phase phase);
  void round_trip();
  void finish();
  void index_pulse();
  void refresh_track();
  void pass_cell(bool value);
  void sync_found();
  void byte_found(std::uint8_t value);
  void header_byte(std::uint8_t value);
  void data_byte(std::uint8_t value);
  void to_buffer(std::uint8_t value);
  std::uint8_t from_buffer();
  void write_next_byte();
  void write_field_byte();
  void lay_byte(std::uint8_t value, std::uint8_t clocks);
  void splice_field();
  void end_track_write();
  [[nodiscard]] std::uint8_t status_a() const;
  [[nodiscard]] std::uint8_t status_b() const;
  [[nodiscard]] std::size_t cpu_address() const {
    return static_cast<std::size_t>(cpu_pointer_ ^ ((control_ & kSwap) != 0 ? 0x100 : 0));
  }

  FloppyDrive& drive_;
  std::int64_t hz_ = 1'022'727;
  FluxDisk::Track track_;  // under the head (looked up again when it can have changed)
  WeakBitRng rng_{0};

  // ---- registers ----
  std::uint8_t control_ = 0, command_ = 0, track_register_ = 0, sector_register_ = 0, side_register_ = 0;
  std::uint8_t clock_register_ = 0xFF, step_register_ = 0xFF;
  std::array<std::uint8_t, 512> buffer_{};
  std::uint16_t cpu_pointer_ = 0, disk_pointer_ = 0;
  bool unbuffered_ = false;
  bool drq_ = false, record_not_found_ = false, crc_error_ = false, lost_ = false, irq_ = false, changed_ = false;
  bool read_request_ = false, write_request_ = false, run_ = false, write_gate_ = false;

  // ---- the command ----
  Phase phase_ = Phase::Idle;
  std::int64_t wait_ = 0;
  int index_pulses_ = 0;
  std::int64_t index_timer_ = 0;  // the index pulses' stand-in while nothing turns

  // ---- the cells ----
  int cell_ = 0;
  std::uint16_t window_ = 0;
  std::uint8_t cells_in_byte_ = 0, syncs_ = 0;
  Field field_ = Field::None;
  std::uint16_t position_ = 0;  // bytes into the field
  std::uint16_t crc_ = 0;
  std::array<std::uint8_t, 6> header_{};
  bool found_ = false;  // the last header was the one wanted
  std::uint16_t size_ = 512;

  // ---- writing ----
  int write_start_ = 0;
  std::uint16_t write_position_ = 0;
  bool last_bit_ = false;
  std::vector<std::uint8_t> written_;  // a cell a byte
  std::uint32_t blink_ = 0;
};

} // namespace vitrine::devices
