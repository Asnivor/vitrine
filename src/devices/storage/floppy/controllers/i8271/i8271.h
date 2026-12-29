// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: beebjit by Chris Evans (github.com/scarybeasts/beebjit) @ 0470fbca06, intel_fdc.c, GPL-3.0

#pragma once

#include "devices/storage/floppy/drives/floppy_drive.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

// The Intel 8271 floppy disc controller (the BBC Micro Model B's, with Acorn DFS 0.90 or 1.20): beebjit's
// model, from Chris Evans's decapping and reverse engineering of the chip's microcode. It runs as the
// chip's ROM does: 32 internal registers (the parameters, counters and drive registers living where
// the ROM keeps them), the command, parameter and result handshakes, seeks against the step rate and
// the bad-track registers, the head load and settle, and a bit processor fed the disc's FM flux 2 us at
// a time, which syncs on the 1010... of the &00 bytes, finds the marks by their missing clocks and
// raises NMI for each byte (no DMA on the BBC). Writes go down as the flux passes.
//
// Registers (A0-A2): read 0 status, 1 result, 2-3 the sector byte counter, 4-7 data; write 0 command,
// 1 parameter, 2 reset, 4-7 data. The drives are the two on the cable (each double-sided: the side is
// a drive output bit).
class I8271 {
public:
  std::array<FloppyDrive*, 2> drives{};

  void configure_timing(std::int64_t cpu_clock_hz);
  void power_on();
  void break_reset();

  std::uint8_t read(int addr);
  void write(int addr, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek(int addr) const;

  // The machine's clock: the drives turn, the timers run, the flux passes the head.
  void clock(int cpu_cycles);

  [[nodiscard]] bool nmi() const { return (regs_[kRegInternalStatus] & kStatusNmi) != 0; }
  [[nodiscard]] bool busy() const { return (regs_[kRegInternalStatus] & kStatusBusy) != 0; }
  [[nodiscard]] int selected_drive() const;
  [[nodiscard]] bool head_loaded() const { return (drive_out_ & kOutLoadHead) != 0; }

  void sync_state(emu::StateArchive& ar);

private:
  // registers (beebjit's names)
  static constexpr int kRegInternalPointer = 0x00, kRegInternalCountMsbCopy = 0x00, kRegInternalParamCount = 0x01,
                       kRegInternalSeekRetryCount = 0x01, kRegInternalParamDataMarker = 0x02,
                       kRegInternalParam5 = 0x03, kRegInternalParam4 = 0x04, kRegInternalParam3 = 0x05,
                       kRegInternalParam2 = 0x06, kRegInternalParam1 = 0x07, kRegInternalHeaderPointer = 0x08,
                       kRegInternalMsCountHi = 0x08, kRegInternalMsCountLo = 0x09, kRegInternalSeekCount = 0x0A,
                       kRegInternalIdSector = 0x0A, kRegInternalSeekTarget1 = 0x0B,
                       kRegInternalDynamicDispatch = 0x0B, kRegInternalSeekTarget2 = 0x0C,
                       kRegInternalIdTrack = 0x0C, kRegHeadStepRate = 0x0D, kRegHeadSettleTime = 0x0E,
                       kRegHeadLoadUnload = 0x0F, kRegBadTrack1Drive0 = 0x10, kRegTrackDrive0 = 0x12,
                       kRegInternalCountLsb = 0x13, kRegInternalCountMsb = 0x14, kRegInternalDriveInCopy = 0x15,
                       kRegInternalWriteRunData = 0x15, kRegInternalGap2Skip = 0x15, kRegInternalResult = 0x16,
                       kRegMode = 0x17, kRegInternalStatus = 0x17, kRegBadTrack1Drive1 = 0x18,
                       kRegTrackDrive1 = 0x1A, kRegInternalDriveInLatched = 0x1B,
                       kRegInternalIndexPulseCount = 0x1C, kRegInternalData = 0x1D, kRegInternalParameter = 0x1E,
                       kRegInternalCommand = 0x1F, kRegMmioDriveIn = 0x22, kRegMmioDriveOut = 0x23,
                       kRegMmioClocks = 0x24, kRegMmioData = 0x25;
  static constexpr std::uint8_t kStatusBusy = 0x80, kStatusCommandFull = 0x40, kStatusParamFull = 0x20,
                                kStatusResultReady = 0x10, kStatusNmi = 0x08, kStatusNeedData = 0x04;
  static constexpr std::uint8_t kOutSelect1 = 0x80, kOutSelect0 = 0x40, kOutSide = 0x20, kOutLowHeadCurrent = 0x10,
                                kOutLoadHead = 0x08, kOutDirection = 0x04, kOutStep = 0x02, kOutWriteEnable = 0x01;

  enum State : int {
    kStateNull = 0, kStateIdle, kStateSyncingForIdWait, kStateSyncingForId, kStateCheckIdMarker, kStateInId,
    kStateInIdCrc, kStateSyncingForData, kStateCheckDataMarker, kStateInData, kStateInDataCrc, kStateSkipGap2,
    kStateWriteRun, kStateWriteDataMark, kStateWriteSectorData, kStateWriteCrc2, kStateWriteCrc3,
    kStateDynamicDispatch, kStateFormatWriteIdMarker, kStateFormatIdCrc2, kStateFormatIdCrc3,
    kStateFormatWriteDataMarker, kStateFormatDataCrc2, kStateFormatDataCrc3, kStateFormatGap4,
  };

  // ---- beebjit's routines ----
  [[nodiscard]] std::uint8_t internal_status() const { return regs_[kRegInternalStatus]; }
  void update_external_status();
  void status_raise(std::uint8_t bits);
  void status_lower(std::uint8_t bits);
  void set_result(std::uint8_t result);
  void result_consumed();
  [[nodiscard]] std::uint8_t internal_command() const { return static_cast<std::uint8_t>((regs_[kRegInternalCommand] & 0x3C) >> 2); }
  [[nodiscard]] std::uint32_t sector_size() const { return 128u << (regs_[kRegInternalParam3] >> 5); }
  void setup_sector_size();
  void start_irq_callbacks() { regs_[kRegInternalStatus] |= 0x30; }
  void stop_irq_callbacks() { regs_[kRegInternalStatus] &= static_cast<std::uint8_t>(~0x30); }
  [[nodiscard]] bool irq_callbacks() const { return (regs_[kRegInternalStatus] & 0x30) == 0x30; }
  bool decrement_counter();
  void start_index_pulse_timeout();
  void set_drive_out(std::uint8_t drive_out);
  void drive_out_raise(std::uint8_t bits) { set_drive_out(static_cast<std::uint8_t>(drive_out_ | bits)); }
  void drive_out_lower(std::uint8_t bits) { set_drive_out(static_cast<std::uint8_t>(drive_out_ & ~bits)); }
  void set_state(int state);
  void clear_callbacks();
  void spindown();
  void finish_simple_command();
  void finish_command(std::uint8_t result);
  void command_abort();
  void start_syncing_for_header();
  void set_timer_ms(int timer_state, std::uint32_t ms);
  [[nodiscard]] bool wrprot() const;
  [[nodiscard]] bool trk0() const;
  [[nodiscard]] bool index_pulse() const;
  [[nodiscard]] bool spinning() const;
  [[nodiscard]] std::uint8_t read_drive_in() const;
  std::uint8_t do_read_drive_status();
  bool check_drive_ready();
  void check_write_protect();
  void post_seek_dispatch();
  void do_load_head();
  void do_seek_step();
  void timer_fired();
  [[nodiscard]] std::uint8_t read_register(std::uint8_t reg) const;
  void write_register(std::uint8_t reg, std::uint8_t value);
  void do_seek(int call_context);
  void do_command_dispatch();
  void start_command();
  void command_written(std::uint8_t value);
  void param_written(std::uint8_t value);
  bool check_data_loss_ok();
  bool check_crc(std::uint8_t error);
  void check_completion();
  void do_write_run(int call_context, std::uint8_t byte);
  void byte_callback_reading(std::uint8_t data, std::uint8_t clocks);
  void reset_sector_byte_count();
  void write_ffs_and_00s(int call_context, int num_ffs);
  void byte_callback_writing();
  void shift_data_bit(int bit);
  void check_index_pulse();
  void pulses_callback(std::uint32_t pulses);

  // ---- the flux under the head ----
  [[nodiscard]] FloppyDrive* current_drive() const;
  [[nodiscard]] int side() const { return (drive_out_ & kOutSide) != 0 ? 1 : 0; }
  [[nodiscard]] int current_cell() const;
  [[nodiscard]] std::uint32_t read_pulses(int cell);
  void write_pulses(int cell, std::uint32_t pulses);
  void flush_write();

  std::int64_t cpu_hz_ = 2'000'000;

  int parameter_callback_ = 1;
  int index_pulse_callback_ = 1;
  int timer_state_ = 0;
  std::int64_t timer_left_ = 0;
  int call_context_ = 0;
  bool did_seek_step_ = false;

  std::array<std::uint8_t, 32> regs_{};
  bool result_ready_ = false;
  std::uint8_t status_ = 0;
  std::uint8_t mmio_data_ = 0, mmio_clocks_ = 0;
  std::uint8_t drive_out_ = 0;

  std::uint32_t shift_register_ = 0;
  std::uint32_t num_shifts_ = 0;
  int state_ = kStateIdle;
  std::uint32_t state_count_ = 0;
  bool state_is_index_pulse_ = false;
  std::uint16_t crc_ = 0, on_disc_crc_ = 0;

  // where the bit processor has read to on the track (cells), and the track being written
  int cell_ = 0;
  int written_drive_ = -1, written_cylinder_ = -1, written_side_ = -1;
  std::vector<std::uint8_t> written_cells_, written_weak_;
  int written_count_ = 0;
};

} // namespace vitrine::devices
