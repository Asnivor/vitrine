// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

namespace vitrine::devices {

// Texas Instruments' TMS9909 floppy disk controller. A program gives it a disk's format as well as where to read: the
// address marks and their clock bits, how many bytes identify a sector, the gaps; so there is no format it knows. It
// steps, looks for the sector and moves the data by DMA, for four drives. Vitrine's own, written from TI's preliminary
// data manual.
//
// It works on the drives' tracks of cells. Not here: hard sectors, reading an unformatted track, M2FM, and the rates of
// an 8-inch drive.
//
// The machine turns the motors, says whether the selected drive is ready, and clocks the chip.
class Tms9909 {
public:
  static constexpr int kDrives = 4;

  // The other end of the data's way. False or nothing: the byte wasn't taken or given in time.
  class Dma {
  public:
    virtual ~Dma() = default;
    virtual bool to_memory(std::uint8_t value) = 0;
    virtual std::optional<std::uint8_t> from_memory() = 0;
  };

  explicit Tms9909(Dma& dma) : dma_(dma) {}

  std::array<FloppyDrive*, kDrives> drives{};
  WeakBitRng weak_rng{0x9909};

  // The reset pin.
  void reset();
  void configure_timing(std::int64_t clock_hz);
  // Moves the chip and the drives on.
  void clock(int cycles);

  [[nodiscard]] std::uint8_t read(int address) const;
  void write(int address, std::uint8_t value);

  void set_ready(bool ready) { ready_ = ready; }
  [[nodiscard]] bool interrupt() const { return interrupt_; }
  [[nodiscard]] bool busy() const { return phase_ != Phase::Idle; }
  // The drive selected, or -1.
  [[nodiscard]] int selected() const { return selected_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();
  static constexpr int kPartitions = 4;
  static constexpr int kRegisters = 8;

  enum class Phase : std::uint8_t {
    Idle,
    Finish,   // done, in a moment
    Ready,    // waiting for the drive
    StepIn,   // recalibrating, off track 0 first
    StepOut,
    Seek,
    Settle,
    HeadLoad,
    Search,   // for the sector's ID
    CheckId,
    DataMark, // the data field's mark
    Read,
    ReadCheck,
    Write,
    WriteEnd,
    FormatStart,
    Format
  };

  // The registers, by partition.
  [[nodiscard]] std::uint8_t reg(int partition, int index) const {
    return registers_[static_cast<std::size_t>(partition * kRegisters + index)];
  }
  void set_reg(int partition, int index, std::uint8_t value) {
    registers_[static_cast<std::size_t>(partition * kRegisters + index)] = value;
  }

  void start();
  void finish(int code);
  void event();
  void index_passed();
  void select(int drive);
  void drive_ready();
  void next_recalibration();
  void step(bool inwards);
  void seek();
  void after_seek();
  void head_loaded();
  void search();
  void check_id();
  void find_data_mark();
  void read_byte();
  void check_data();
  void write_byte();
  void commit_write();
  void record_done();
  void format_field();
  void commit_format();

  [[nodiscard]] FloppyDrive* drive() const {
    return selected_ >= 0 ? drives[static_cast<std::size_t>(selected_)] : nullptr;
  }
  [[nodiscard]] bool rates_defined(int drive) const;
  [[nodiscard]] std::int64_t head_time(int index) const; // of the step, the settling or the load, in clocks
  [[nodiscard]] int command_base() const;                // the first of the command's error codes
  [[nodiscard]] int side() const { return (command_ >> 2) & 1; }

  // ---- the track ----
  [[nodiscard]] bool single_density() const { return (reg(2, 1) >> 6) == 1; }
  [[nodiscard]] bool rate_fits() const;
  [[nodiscard]] int cells_per_byte() const { return single_density() ? 32 : 16; }
  [[nodiscard]] FluxDisk::Track track() const;
  [[nodiscard]] int cell_count() const;
  [[nodiscard]] int current_cell() const;
  [[nodiscard]] std::int64_t cycles_to_cell(int cell) const;
  [[nodiscard]] bool bit_at(const MfmTrack& track, int cell);
  [[nodiscard]] std::uint8_t byte_at(const MfmTrack& track, int cell);
  // The cell where a run of marks starts, no further than `reach` cells on, or -1; `sync_seen` tells whether there was
  // any synchronisation on the way.
  [[nodiscard]] int find_mark(const MfmTrack& track, int from, int reach, std::uint8_t clock_bits, std::uint8_t data_bits,
                              int count, bool& sync_seen);
  // The cells of a byte, its clock bits by the density's rule or as given.
  void put_byte(std::vector<std::uint8_t>& cells, std::uint8_t data);
  void put_mark(std::vector<std::uint8_t>& cells, std::uint8_t clock_bits, std::uint8_t data_bits);
  void overlay(int first_cell, const std::vector<std::uint8_t>& cells);

  Dma& dma_;
  std::int64_t clock_hz_ = 1;

  std::array<std::uint8_t, kPartitions * kRegisters> registers_{};
  std::uint8_t command_ = 0;
  std::uint8_t status_ = 0xFF;
  bool interrupt_ = false;
  bool ready_ = false;
  Phase phase_ = Phase::Idle;
  std::int64_t wait_ = kNever; // until the phase's event
  int selected_ = -1;
  bool head_loaded_ = false;
  int idle_turns_ = 0; // index pulses since the last command

  int recalibrating_ = 0; // the drives still to do
  int steps_ = 0;
  int turns_ = 0;         // index pulses since the search began
  int search_code_ = 0;   // how far it got
  int field_cell_ = 0;    // where the field in hand starts
  int position_ = 0;      // bytes of it done
  int length_ = 0;
  int records_ = 0;
  bool aborted_ = false;  // the DMA didn't answer
  std::uint8_t last_byte_ = 0;
  std::uint16_t crc_ = 0;
  bool previous_bit_ = false;
  std::vector<std::uint8_t> cells_; // written so far, one a byte
};

} // namespace vitrine::devices
