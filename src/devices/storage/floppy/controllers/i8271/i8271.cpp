// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: beebjit by Chris Evans (github.com/scarybeasts/beebjit) @ 0470fbca06,
//               intel_fdc.c and ibm_disc_format.c,
//               GPL-3.0

#include "devices/storage/floppy/controllers/i8271/i8271.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

constexpr std::uint8_t kMarkClock = 0xC7;
constexpr std::uint8_t kIdMark = 0xFE;
constexpr std::uint8_t kDataMark = 0xFB;
constexpr std::uint8_t kDeletedDataMark = 0xF8;

constexpr std::uint8_t kResultOk = 0x00, kResultClockError = 0x08, kResultLateDma = 0x0A, kResultIdCrcError = 0x0C,
                       kResultDataCrcError = 0x0E, kResultDriveNotReady = 0x10, kResultWriteProtected = 0x12,
                       kResultSectorNotFound = 0x18, kResultFlagDeletedData = 0x20;

enum Command : int {
  kCmdScanData = 0, kCmdScanDataAndDeleted = 1, kCmdWriteData = 2, kCmdWriteDeletedData = 3, kCmdReadData = 4,
  kCmdReadDataAndDeleted = 5, kCmdReadId = 6, kCmdVerify = 7, kCmdFormat = 8, kCmdUnused9 = 9, kCmdSeek = 10,
  kCmdReadDriveStatus = 11, kCmdUnused12 = 12, kCmdSpecify = 13, kCmdWriteSpecialRegister = 14,
  kCmdReadSpecialRegister = 15,
};

enum ParamAccept : int { kParamNone = 1, kParamCommand = 2, kParamSpecify = 3 };
enum IndexPulse : int { kIndexNone = 1, kIndexTimeout = 2, kIndexSpindown = 3, kIndexStartReadId = 4,
                        kIndexStartFormat = 5, kIndexStopFormat = 6 };
enum Timer : int { kTimerNone = 0, kTimerSeekStep = 1, kTimerPostSeek = 2 };
enum Call : int { kCallUnchanged = 1, kCallSeek = 2, kCallReadId = 3, kCallRead = 4, kCallWrite = 5, kCallFormat = 6,
                  kCallFormatGap13Ffs = 7, kCallFormatGap13Zeros = 8, kCallFormatGap2Ffs = 9,
                  kCallFormatGap2Zeros = 10, kCallFormatData = 11 };

std::uint16_t crc_add(std::uint16_t crc, std::uint8_t b) {
  crc = static_cast<std::uint16_t>(crc ^ (b << 8));
  for (int i = 0; i < 8; ++i) {
    crc = (crc & 0x8000) != 0 ? static_cast<std::uint16_t>((crc << 1) ^ 0x1021) : static_cast<std::uint16_t>(crc << 1);
  }
  return crc;
}

// a byte of FM as 32 cells, MSB first: each bit a clock cell, a gap, a data cell, a gap (the track's
// layout in this layer: fm_format.h)
std::uint32_t fm_pulses(std::uint8_t clocks, std::uint8_t data) {
  std::uint32_t r = 0;
  for (int i = 0; i < 8; ++i) {
    r <<= 4;
    if ((clocks & 0x80) != 0) {
      r |= 0x08;
    }
    if ((data & 0x80) != 0) {
      r |= 0x02;
    }
    clocks = static_cast<std::uint8_t>(clocks << 1);
    data = static_cast<std::uint8_t>(data << 1);
  }
  return r;
}

} // namespace

void I8271::configure_timing(std::int64_t cpu_clock_hz) {
  cpu_hz_ = cpu_clock_hz > 0 ? cpu_clock_hz : 2'000'000;
  for (auto* d : drives) {
    if (d != nullptr) {
      d->configure_timing(cpu_hz_);
    }
  }
}

// ---- status ----

void I8271::update_external_status() {
  std::uint8_t s = internal_status();
  s &= static_cast<std::uint8_t>(~0x03);  // shared with mode bits
  s &= static_cast<std::uint8_t>(~kStatusResultReady);
  if (result_ready_) {
    s |= kStatusResultReady;
  }
  s &= static_cast<std::uint8_t>(~0x60);  // command and parameter full: never returned (beebjit)
  status_ = s;
}

void I8271::status_raise(std::uint8_t bits) {
  regs_[kRegInternalStatus] |= bits;
  update_external_status();
}

void I8271::status_lower(std::uint8_t bits) {
  regs_[kRegInternalStatus] &= static_cast<std::uint8_t>(~bits);
  update_external_status();
}

void I8271::set_result(std::uint8_t result) {
  regs_[kRegInternalResult] = result;
  result_ready_ = true;
  update_external_status();
}

void I8271::result_consumed() {
  result_ready_ = false;
  update_external_status();
}

void I8271::setup_sector_size() {
  const std::uint32_t size = sector_size();
  const auto msb = static_cast<std::uint8_t>((size / 128) - 1);
  regs_[kRegInternalCountLsb] = 0x80;
  regs_[kRegInternalCountMsb] = msb;
  regs_[kRegInternalCountMsbCopy] = msb;  // (R0: trashed here, as the ROM does)
}

bool I8271::decrement_counter() {
  --regs_[kRegInternalCountLsb];
  if (regs_[kRegInternalCountLsb] != 0) {
    return false;
  }
  --regs_[kRegInternalCountMsb];
  if (regs_[kRegInternalCountMsb] != 0xFF) {
    regs_[kRegInternalCountLsb] = 0x80;
    return false;
  }
  regs_[kRegInternalCountMsb] = 0;
  stop_irq_callbacks();
  return true;
}

void I8271::start_index_pulse_timeout() {
  regs_[kRegInternalIndexPulseCount] = 3;
  index_pulse_callback_ = kIndexTimeout;
}

// ---- the drives ----

FloppyDrive* I8271::current_drive() const {
  const int sel = drive_out_ & 0xC0;
  return sel == 0x40 ? drives[0] : sel == 0x80 ? drives[1] : nullptr;
}

int I8271::selected_drive() const {
  const int sel = drive_out_ & 0xC0;
  return sel == 0x40 ? 0 : sel == 0x80 ? 1 : -1;
}

void I8271::set_drive_out(std::uint8_t drive_out) {
  flush_write();
  // the head load line is the motor (the BBC's drives spin with it)
  if (auto* old = current_drive(); old != nullptr && (drive_out_ & kOutLoadHead) != 0) {
    old->motor_on = false;
  }
  drive_out_ = drive_out;
  if (auto* now = current_drive(); now != nullptr && (drive_out & kOutLoadHead) != 0) {
    now->motor_on = true;
  }
}

void I8271::set_state(int state) {
  state_ = state;
  state_count_ = 0;
  if (state == kStateSyncingForId || state == kStateSyncingForData) {
    shift_register_ = 0;
    num_shifts_ = 0;
  }
}

void I8271::clear_callbacks() {
  parameter_callback_ = kParamNone;
  index_pulse_callback_ = kIndexNone;
  timer_state_ = kTimerNone;
  timer_left_ = 0;
  set_state(kStateIdle);
}

void I8271::spindown() { drive_out_lower(kOutSelect1 | kOutSelect0 | kOutLoadHead); }

void I8271::finish_simple_command() {
  status_lower(kStatusBusy);
  stop_irq_callbacks();
  clear_callbacks();
  const int unload = regs_[kRegHeadLoadUnload] >> 4;
  if (unload == 0) {
    spindown();
  } else if (unload != 0xF) {
    regs_[kRegInternalIndexPulseCount] = static_cast<std::uint8_t>(unload);
    index_pulse_callback_ = kIndexSpindown;
  }
}

void I8271::finish_command(std::uint8_t result) {
  if (result != kResultOk) {
    drive_out_lower(kOutDirection | kOutStep | kOutWriteEnable);
  }
  result = static_cast<std::uint8_t>(result | regs_[kRegInternalResult]);
  set_result(result);
  status_raise(kStatusNmi);  // the command's completion interrupt
  finish_simple_command();
}

void I8271::command_abort() {
  // a write cut short leaves an unclean byte on the disc
  if ((drive_out_ & kOutWriteEnable) != 0 && current_drive() != nullptr) {
    write_pulses(cell_, fm_pulses(0xFF, 0xFF));
  }
  // NMI drops so the completion's isn't lost (a late DMA abort happens with NMI up)
  regs_[kRegInternalStatus] &= static_cast<std::uint8_t>(~kStatusNmi);
  update_external_status();
}

void I8271::power_on() {
  break_reset();
  regs_.fill(0);
  result_ready_ = false;
  mmio_data_ = mmio_clocks_ = 0;
  state_count_ = 0;
  state_is_index_pulse_ = false;
  update_external_status();
}

void I8271::break_reset() {
  command_abort();
  clear_callbacks();
  set_drive_out(0);  // deselect: the drives spin down
  status_lower(internal_status());  // the status clears; result and data don't (beebjit, on hardware)
}

void I8271::start_syncing_for_header() {
  regs_[kRegInternalHeaderPointer] = 0x0C;
  set_state(kStateSyncingForId);
}

void I8271::set_timer_ms(int timer_state, std::uint32_t ms) {
  timer_state_ = timer_state;
  timer_left_ = cpu_hz_ * static_cast<std::int64_t>(ms) / 1000;
}

bool I8271::wrprot() const {
  const auto* d = current_drive();
  return d != nullptr && d->write_protected();
}
bool I8271::trk0() const {
  const auto* d = current_drive();
  return d != nullptr && d->track0();
}
bool I8271::index_pulse() const {
  const auto* d = current_drive();
  return d != nullptr && d->index();
}
bool I8271::spinning() const {
  const auto* d = current_drive();
  return d != nullptr && d->motor_on;
}

std::uint8_t I8271::read_drive_in() const {
  std::uint8_t in = 0x81;  // bits 7 and 0 always set (beebjit, on hardware)
  if (spinning()) {
    if (trk0()) {
      in |= 0x02;
    }
    if ((drive_out_ & 0x40) != 0) {
      in |= 0x04;  // RDY0
    }
    if ((drive_out_ & 0x80) != 0) {
      in |= 0x40;  // RDY1
    }
    if (wrprot()) {
      in |= 0x08;
    }
    if (index_pulse()) {
      in |= 0x10;
    }
  }
  return in;
}

std::uint8_t I8271::do_read_drive_status() {
  std::uint8_t in = read_drive_in();
  regs_[kRegInternalDriveInCopy] = in;
  regs_[kRegInternalDriveInLatched] |= 0xBB;
  in &= regs_[kRegInternalDriveInLatched];
  regs_[kRegInternalDriveInLatched] = in;
  return in;
}

bool I8271::check_drive_ready() {
  do_read_drive_status();
  const std::uint8_t mask = (drive_out_ & kOutSelect1) != 0 ? 0x40 : 0x04;
  if ((regs_[kRegInternalDriveInLatched] & mask) == 0) {
    finish_command(kResultDriveNotReady);
    return false;
  }
  return true;
}

void I8271::check_write_protect() {
  if ((regs_[kRegInternalDriveInLatched] & 0x08) != 0) {
    finish_command(kResultWriteProtected);
  }
}

void I8271::post_seek_dispatch() {
  timer_state_ = kTimerNone;
  if (!check_drive_ready()) {
    return;
  }
  switch (call_context_) {
  case kCallSeek: finish_command(kResultOk); break;
  case kCallReadId: index_pulse_callback_ = kIndexStartReadId; break;
  case kCallFormat:
    setup_sector_size();
    index_pulse_callback_ = kIndexStartFormat;
    check_write_protect();
    break;
  case kCallRead:
  case kCallWrite:
    setup_sector_size();
    start_index_pulse_timeout();
    start_syncing_for_header();
    if (call_context_ == kCallWrite) {
      check_write_protect();
    }
    break;
  default: break;
  }
}

void I8271::do_load_head() {
  std::uint32_t post = 0;
  // the head load's wait replaces the settle if there are both
  if ((drive_out_ & kOutLoadHead) == 0) {
    drive_out_raise(kOutLoadHead);
    post = static_cast<std::uint32_t>(regs_[kRegHeadLoadUnload] & 0x0F) * 4;  // 4 ms units
  } else if (did_seek_step_) {
    post = static_cast<std::uint32_t>(regs_[kRegHeadSettleTime]) * 2;  // 2 ms units for 5.25" drives
  }
  if (post > 0) {
    set_timer_ms(kTimerPostSeek, post);
  } else {
    post_seek_dispatch();
  }
}

void I8271::do_seek_step() {
  if (trk0() && regs_[kRegInternalSeekTarget2] == 0) {
    do_load_head();  // a seek to 0 done: TRK0
    return;
  }
  if (regs_[kRegInternalSeekCount] == 0) {
    do_load_head();
    return;
  }
  did_seek_step_ = true;
  --regs_[kRegInternalSeekCount];
  if (auto* d = current_drive()) {
    flush_write();
    d->step((drive_out_ & kOutDirection) != 0);
  }
  std::uint32_t rate = regs_[kRegHeadStepRate];
  // 0: as fast as the drive goes (3 ms, say); else 2 ms units (timed on a real machine)
  rate = rate == 0 ? 3 : rate * 2;
  set_timer_ms(kTimerSeekStep, rate);
}

void I8271::timer_fired() {
  regs_[kRegInternalMsCountHi] = 0;
  regs_[kRegInternalMsCountLo] = 0;
  const int t = timer_state_;
  timer_state_ = kTimerNone;
  switch (t) {
  case kTimerSeekStep: do_seek_step(); break;
  case kTimerPostSeek: post_seek_dispatch(); break;
  default: break;
  }
}

// ---- the registers ----

std::uint8_t I8271::read(int addr) {
  switch (addr & 7) {
  case 0: return status_;
  case 1: {
    const std::uint8_t result = regs_[kRegInternalResult];
    result_consumed();
    status_lower(kStatusNmi);
    return result;
  }
  case 2: return regs_[kRegInternalCountMsb];  // (undocumented: the sector byte counter, on a Model B)
  case 3: return regs_[kRegInternalCountLsb];
  default:  // 4-7: data
    status_lower(kStatusNeedData | kStatusNmi);
    return regs_[kRegInternalData];
  }
}

std::uint8_t I8271::peek(int addr) const {
  switch (addr & 7) {
  case 0: return status_;
  case 1: return regs_[kRegInternalResult];
  case 2: return regs_[kRegInternalCountMsb];
  case 3: return regs_[kRegInternalCountLsb];
  default: return regs_[kRegInternalData];
  }
}

std::uint8_t I8271::read_register(std::uint8_t reg) const {
  reg &= 0x3F;
  if (reg < 32) {
    return regs_[reg];
  }
  switch (reg & 7) {
  case kRegMmioDriveIn & 7: return read_drive_in();
  case kRegMmioDriveOut & 7: return drive_out_;  // DFS 1.2 reads it
  case kRegMmioClocks & 7: return mmio_clocks_;
  case kRegMmioData & 7: return mmio_data_;
  default: return 0;
  }
}

void I8271::write_register(std::uint8_t reg, std::uint8_t value) {
  reg &= 0x3F;
  if (reg < 32) {
    regs_[reg] = value;
    return;
  }
  switch (reg & 7) {
  case kRegMmioDriveOut & 7: set_drive_out(value); break;  // side, head load (motor), drive selects
  case kRegMmioClocks & 7: mmio_clocks_ = value; break;
  case kRegMmioData & 7: mmio_data_ = value; break;
  default: break;
  }
}

void I8271::do_seek(int call_context) {
  if (call_context != kCallUnchanged) {
    call_context_ = call_context;
  }
  auto new_track = static_cast<std::uint8_t>(regs_[kRegInternalParam1] + regs_[kRegInternalSeekRetryCount]);
  const int base = (drive_out_ & kOutSelect1) != 0 ? kRegBadTrack1Drive1 : kRegBadTrack1Drive0;
  // one more for each bad track passed (the ROM's own arithmetic, overflow and all)
  if (new_track > 0) {
    if (regs_[static_cast<std::size_t>(base)] <= new_track) {
      ++new_track;
    }
    if (regs_[static_cast<std::size_t>(base + 1)] <= new_track) {
      ++new_track;
    }
  }
  regs_[kRegInternalSeekTarget1] = new_track;
  regs_[kRegInternalSeekTarget2] = new_track;
  if (new_track >= 43) {
    drive_out_ |= kOutLowHeadCurrent;
  } else {
    drive_out_ &= static_cast<std::uint8_t>(~kOutLowHeadCurrent);
  }
  std::uint8_t cur = regs_[static_cast<std::size_t>(base + 2)];
  if (new_track == 0) {
    cur = 255;  // a seek to 0 steps until TRK0
  }
  did_seek_step_ = false;
  if (new_track == cur) {
    do_load_head();
    return;
  }
  if (new_track > cur) {
    regs_[kRegInternalSeekCount] = static_cast<std::uint8_t>(new_track - cur);
    drive_out_ |= kOutDirection;
  } else {
    regs_[kRegInternalSeekCount] = static_cast<std::uint8_t>(cur - new_track);
    drive_out_ &= static_cast<std::uint8_t>(~kOutDirection);
  }
  drive_out_ &= static_cast<std::uint8_t>(~kOutStep);
  regs_[static_cast<std::size_t>(base + 2)] = regs_[kRegInternalSeekTarget2];
  if ((regs_[kRegMode] & 0x02) != 0) {  // single actuator: both track registers
    regs_[kRegTrackDrive0] = regs_[static_cast<std::size_t>(base + 2)];
    regs_[kRegTrackDrive1] = regs_[static_cast<std::size_t>(base + 2)];
  }
  do_seek_step();
}

void I8271::do_command_dispatch() {
  switch (internal_command()) {
  case kCmdUnused9:
  case kCmdUnused12: finish_command(kResultOk); break;
  case kCmdReadDriveStatus: {
    const std::uint8_t v = do_read_drive_status();
    set_result(v);
    regs_[kRegInternalDriveInLatched] = regs_[kRegInternalDriveInCopy];
    finish_simple_command();
    break;
  }
  case kCmdSpecify:
    regs_[kRegInternalPointer] = regs_[kRegInternalParam1];
    regs_[kRegInternalParamCount] = 3;
    parameter_callback_ = kParamSpecify;
    break;
  case kCmdWriteSpecialRegister:
    write_register(regs_[kRegInternalParam1], regs_[kRegInternalParam2]);
    status_lower(kStatusBusy);  // (it tidies up much more simply than the others)
    break;
  case kCmdReadSpecialRegister:
    set_result(read_register(regs_[kRegInternalParam1]));
    finish_simple_command();
    break;
  case kCmdReadId:
    // the first time through: seek and the index pulse; then straight to the next header (a non-zero
    // second parameter skips the index, undocumented)
    if (regs_[kRegInternalParam2] == 0) {
      do_seek(kCallReadId);
    } else {
      start_syncing_for_header();
    }
    break;
  case kCmdSeek: do_seek(kCallSeek); break;
  case kCmdReadData:
  case kCmdReadDataAndDeleted:
  case kCmdVerify:
  case kCmdScanData:
  case kCmdScanDataAndDeleted: do_seek(kCallRead); break;
  case kCmdWriteData:
    regs_[kRegInternalParamDataMarker] = kDataMark;
    do_seek(kCallWrite);
    break;
  case kCmdWriteDeletedData:
    regs_[kRegInternalParamDataMarker] = kDeletedDataMark;
    do_seek(kCallWrite);
    break;
  case kCmdFormat: do_seek(kCallFormat); break;
  default: break;
  }
}

void I8271::start_command() {
  std::uint8_t command_reg = regs_[kRegInternalCommand];
  do_read_drive_status();
  parameter_callback_ = kParamNone;
  const auto select = static_cast<std::uint8_t>(command_reg & 0xC0);
  mmio_clocks_ = select;  // (the ROM's temporary)
  if (select != (drive_out_ & 0xC0)) {
    // another drive: every output but the side clears (the old one spins down)
    set_drive_out(static_cast<std::uint8_t>(select | (drive_out_ & kOutSide)));
  }
  command_reg &= 0x3C;
  regs_[kRegInternalCommand] = command_reg;
  do_command_dispatch();
}

void I8271::command_written(std::uint8_t value) {
  regs_[kRegInternalCommand] = value;
  status_raise(kStatusBusy);
  status_lower(kStatusCommandFull);
  set_result(0);
  regs_[kRegInternalParam3] = 1;  // the 1 x 128 commands' defaults
  regs_[kRegInternalParam4] = 1;
  int params = 5;
  if ((value & 0x18) != 0) {
    params = value & 0x03;
  }
  regs_[kRegInternalParamCount] = static_cast<std::uint8_t>(params);
  if (params > 0) {
    regs_[kRegInternalPointer] = 7;  // parameters go into R7 downwards
    parameter_callback_ = kParamCommand;
    return;
  }
  start_command();
}

void I8271::param_written(std::uint8_t value) {
  regs_[kRegInternalParameter] = value;
  result_consumed();  // (writing a parameter clears result ready)
  switch (parameter_callback_) {
  case kParamCommand:
    write_register(regs_[kRegInternalPointer], value);
    --regs_[kRegInternalPointer];
    if (--regs_[kRegInternalParamCount] == 0) {
      start_command();
    }
    break;
  case kParamSpecify:
    write_register(regs_[kRegInternalPointer], value);
    ++regs_[kRegInternalPointer];
    if (--regs_[kRegInternalParamCount] == 0) {
      finish_simple_command();
    }
    break;
  default: break;
  }
}

void I8271::write(int addr, std::uint8_t value) {
  switch (addr & 7) {
  case 0: command_written(value); break;
  case 1: param_written(value); break;
  case 2:
    if (value == 1) {
      break_reset();
    }
    break;
  case 3: break;
  default:  // 4-7: data
    status_lower(kStatusNeedData | kStatusNmi);
    regs_[kRegInternalData] = value;
    break;
  }
}

// ---- the bit processor ----

bool I8271::check_data_loss_ok() {
  bool ok = (regs_[kRegMode] & 0x01) != 0;  // no DMA on the BBC: DMA mode aborts
  const auto cmd = internal_command();
  if (cmd == kCmdScanData || cmd == kCmdScanDataAndDeleted) {
    ok = false;  // the scans need DMA
  }
  if ((internal_status() & kStatusNeedData) != 0) {
    ok = false;  // the last byte wasn't taken
  }
  if (ok) {
    return true;
  }
  command_abort();
  finish_command(kResultLateDma);
  return false;
}

bool I8271::check_crc(std::uint8_t error) {
  if (crc_ == on_disc_crc_) {
    return true;
  }
  finish_command(error);
  return false;
}

void I8271::check_completion() {
  if (!check_drive_ready()) {
    return;
  }
  drive_out_lower(kOutWriteEnable);
  clear_callbacks();
  // one sector fewer (0 sectors underflows the 5-bit count to 32, as on the chip)
  --regs_[kRegInternalParam3];
  if ((regs_[kRegInternalParam3] & 0x1F) == 0) {
    finish_command(kResultOk);
  } else {
    regs_[kRegInternalParam2] = static_cast<std::uint8_t>(regs_[kRegInternalParam2] + (regs_[kRegInternalParam4] & 0x3F));
    do_command_dispatch();
  }
}

void I8271::do_write_run(int call_context, std::uint8_t byte) {
  mmio_data_ = byte;
  mmio_clocks_ = 0xFF;
  crc_ = crc_add(crc_, mmio_data_);
  regs_[kRegInternalWriteRunData] = byte;
  drive_out_raise(kOutWriteEnable);
  call_context_ = call_context;
  set_state(kStateWriteRun);
}

void I8271::byte_callback_reading(std::uint8_t data, std::uint8_t clocks) {
  const auto command = internal_command();
  if (irq_callbacks()) {
    if (!check_data_loss_ok()) {
      return;
    }
    regs_[kRegInternalData] = data;
    status_raise(kStatusNmi | kStatusNeedData);
  }
  switch (state_) {
  case kStateSkipGap2:
    if (--regs_[kRegInternalGap2Skip] != 0) {
      break;
    }
    if (call_context_ == kCallRead) {
      set_state(kStateSyncingForData);
    } else if (call_context_ == kCallWrite) {
      do_write_run(kCallWrite, 0x00);
    }
    break;
  case kStateCheckIdMarker:
    if (clocks == kMarkClock && data == kIdMark) {
      crc_ = crc_add(0xFFFF, kIdMark);
      if (command == kCmdReadId) {
        start_irq_callbacks();
      }
      set_state(kStateInId);
    } else {
      start_syncing_for_header();
    }
    break;
  case kStateInId:
    crc_ = crc_add(crc_, data);
    write_register(regs_[kRegInternalHeaderPointer], data);
    --regs_[kRegInternalHeaderPointer];
    if ((regs_[kRegInternalHeaderPointer] & 0x07) == 0) {
      on_disc_crc_ = 0;
      stop_irq_callbacks();
      set_state(kStateInIdCrc);
    }
    break;
  case kStateInIdCrc:
    on_disc_crc_ = static_cast<std::uint16_t>((on_disc_crc_ << 8) | data);
    if (++state_count_ == 2) {
      if (!check_crc(kResultIdCrcError)) {
        break;  // (an ID CRC error ends it, even if a good ID would follow)
      }
      if (regs_[kRegInternalCommand] == 0x18) {  // READ ID
        check_completion();
      } else if (regs_[kRegInternalIdTrack] != regs_[kRegInternalParam1]) {
        // the wrong track: two more tries, stepping on
        if (++regs_[kRegInternalSeekRetryCount] == 3) {
          finish_command(kResultSectorNotFound);
        } else {
          do_seek(kCallUnchanged);
        }
      } else if (regs_[kRegInternalIdSector] == regs_[kRegInternalParam2]) {
        regs_[kRegInternalGap2Skip] = 11;
        if (call_context_ == kCallWrite) {
          regs_[kRegInternalCountMsb] = 0;
          regs_[kRegInternalCountLsb] = 5;  // the first 5 of the 6 sync &00s
        }
        set_state(kStateSkipGap2);
      } else {
        set_state(kStateSyncingForIdWait);
      }
    }
    break;
  case kStateCheckDataMarker:
    if (clocks == kMarkClock && (data == kDataMark || data == kDeletedDataMark)) {
      bool irqs = true;
      if (data == kDeletedDataMark) {
        if ((regs_[kRegInternalCommand] & 0x04) == 0) {
          irqs = false;
        }
        set_result(kResultFlagDeletedData);
      }
      if (regs_[kRegInternalCommand] == 0x1C) {
        irqs = false;  // VERIFY
      }
      if (irqs) {
        start_irq_callbacks();
      }
      crc_ = crc_add(0xFFFF, data);
      set_state(kStateInData);
    } else {
      finish_command(kResultClockError);
    }
    break;
  case kStateInData: {
    const bool done = decrement_counter();
    crc_ = crc_add(crc_, data);
    if (done) {
      on_disc_crc_ = 0;
      set_state(kStateInDataCrc);
    }
    break;
  }
  case kStateInDataCrc:
    on_disc_crc_ = static_cast<std::uint16_t>((on_disc_crc_ << 8) | data);
    if (++state_count_ == 2) {
      if (!check_crc(kResultDataCrcError)) {
        break;
      }
      check_completion();
    }
    break;
  default: break;
  }
}

void I8271::reset_sector_byte_count() {
  regs_[kRegInternalCountMsb] = regs_[kRegInternalCountMsbCopy];
  regs_[kRegInternalCountLsb] = 0x80;
}

void I8271::write_ffs_and_00s(int call_context, int num_ffs) {
  if (num_ffs != -1) {
    regs_[kRegInternalCountLsb] = static_cast<std::uint8_t>(num_ffs);
    regs_[kRegInternalCountMsb] = 0;
  }
  do_write_run(call_context, 0xFF);
}

void I8271::byte_callback_writing() {
  if (irq_callbacks()) {
    if (!check_data_loss_ok()) {
      return;
    }
    status_raise(kStatusNmi | kStatusNeedData);
  }
  switch (state_) {
  case kStateWriteRun: {
    if (!decrement_counter()) {
      mmio_data_ = regs_[kRegInternalWriteRunData];
      crc_ = crc_add(crc_, mmio_data_);
      break;
    }
    switch (call_context_) {
    case kCallWrite:
      mmio_data_ = 0x00;
      start_irq_callbacks();
      set_state(kStateWriteDataMark);
      break;
    case kCallFormatGap13Ffs:
      regs_[kRegInternalCountLsb] = 0x05;
      do_write_run(kCallFormatGap13Zeros, 0x00);
      break;
    case kCallFormatGap13Zeros:
      mmio_data_ = 0x00;
      start_irq_callbacks();
      set_state(kStateFormatWriteIdMarker);
      break;
    case kCallFormatGap2Ffs:
      regs_[kRegInternalCountLsb] = 0x05;
      do_write_run(kCallFormatGap2Zeros, 0x00);
      break;
    case kCallFormatGap2Zeros:
      mmio_data_ = 0x00;
      set_state(kStateFormatWriteDataMarker);
      break;
    case kCallFormatData:
      mmio_data_ = static_cast<std::uint8_t>(crc_ >> 8);
      set_state(kStateFormatDataCrc2);
      break;
    default: break;
    }
    break;
  }
  case kStateWriteDataMark: {
    const std::uint8_t d = regs_[kRegInternalParamDataMarker];
    crc_ = crc_add(0xFFFF, d);
    mmio_data_ = d;
    mmio_clocks_ = kMarkClock;
    reset_sector_byte_count();
    --regs_[kRegInternalCountLsb];  // (as the ROM does it)
    set_state(kStateWriteSectorData);
    break;
  }
  case kStateWriteSectorData:
    mmio_clocks_ = 0xFF;
    crc_ = crc_add(crc_, mmio_data_);
    if (decrement_counter()) {
      regs_[kRegInternalDynamicDispatch] = 0;
      set_state(kStateDynamicDispatch);
    }
    break;
  case kStateWriteCrc2:
    mmio_data_ = static_cast<std::uint8_t>(crc_);
    set_state(kStateWriteCrc3);
    break;
  case kStateWriteCrc3:
    mmio_data_ = 0xFF;
    set_state(kStateDynamicDispatch);
    break;
  case kStateDynamicDispatch: {
    const int routine = regs_[kRegInternalDynamicDispatch]++;
    switch (routine) {
    // 0-2: write sector
    case 0: crc_ = crc_add(crc_, mmio_data_); break;
    case 1:
      mmio_data_ = static_cast<std::uint8_t>(crc_ >> 8);
      set_state(kStateWriteCrc2);
      break;
    case 2: check_completion(); break;
    // 4-11: format; 4-7 the four header bytes the program gives
    case 4:
      mmio_clocks_ = 0xFF;
      [[fallthrough]];
    case 5:
    case 6:
    case 7:
      if (routine == 6) {
        stop_irq_callbacks();
      }
      crc_ = crc_add(crc_, mmio_data_);
      break;
    case 8:  // the header's CRC
      mmio_data_ = static_cast<std::uint8_t>(crc_ >> 8);
      set_state(kStateFormatIdCrc2);
      break;
    case 9:  // gap 2: 10 &FFs (the CRC generator's third byte is the eleventh), then &00s
      regs_[kRegInternalCountLsb] = 10;
      write_ffs_and_00s(kCallFormatGap2Ffs, -1);
      break;
    case 10:
      reset_sector_byte_count();
      do_write_run(kCallFormatData, 0xE5);
      break;
    case 11:  // after the data's CRC
      mmio_data_ = 0xFF;
      --regs_[kRegInternalParam3];
      if ((regs_[kRegInternalParam3] & 0x1F) == 0) {
        // all the sectors: gap 4 to the index pulse
        regs_[kRegInternalParam3] = 1;
        index_pulse_callback_ = kIndexStopFormat;
        set_state(kStateFormatGap4);
      } else {
        regs_[kRegInternalDynamicDispatch] = 4;
        write_ffs_and_00s(kCallFormatGap13Ffs, regs_[kRegInternalParam2]);  // param 2: gap 3
      }
      break;
    default: break;
    }
    break;
  }
  case kStateFormatWriteIdMarker:
    crc_ = crc_add(0xFFFF, kIdMark);
    mmio_data_ = kIdMark;
    mmio_clocks_ = kMarkClock;
    set_state(kStateDynamicDispatch);
    break;
  case kStateFormatIdCrc2:
    mmio_data_ = static_cast<std::uint8_t>(crc_);
    set_state(kStateFormatIdCrc3);
    break;
  case kStateFormatIdCrc3:
    mmio_data_ = 0xFF;
    set_state(kStateDynamicDispatch);
    break;
  case kStateFormatWriteDataMarker:
    crc_ = crc_add(0xFFFF, kDataMark);
    mmio_data_ = kDataMark;
    mmio_clocks_ = kMarkClock;
    set_state(kStateDynamicDispatch);
    break;
  case kStateFormatDataCrc2:
    mmio_data_ = static_cast<std::uint8_t>(crc_);
    set_state(kStateFormatDataCrc3);
    break;
  case kStateFormatDataCrc3:
    mmio_data_ = 0xFF;
    set_state(kStateDynamicDispatch);
    break;
  case kStateFormatGap4: mmio_data_ = 0xFF; break;
  default: break;
  }
}

void I8271::shift_data_bit(int bit) {
  const int state = state_;
  switch (state) {
  case kStateSyncingForIdWait:
    // recovery after a header before it can sync to another: 4 bytes (READ IDs measured)
    if (++state_count_ == 4 * 8 * 2) {
      start_syncing_for_header();
    }
    break;
  case kStateSyncingForId:
  case kStateSyncingForData: {
    // sync: 1010... (clock bits set, data bits clear: the &00 bytes)
    const std::uint32_t count = state_count_;
    if (bit == ((count & 1) == 0 ? 1 : 0)) {
      ++state_count_;
    } else if (state_count_ >= 32 && (count & 1) != 0) {
      // a 1 data bit while in sync: a marker byte begins
      set_state(state == kStateSyncingForId ? kStateCheckIdMarker : kStateCheckDataMarker);
      shift_register_ = 3;
      num_shifts_ = 2;
    } else {
      state_count_ = static_cast<std::uint32_t>(bit);
    }
    break;
  }
  case kStateCheckIdMarker:
  case kStateInId:
  case kStateInIdCrc:
  case kStateCheckDataMarker:
  case kStateInData:
  case kStateInDataCrc:
  case kStateSkipGap2: {
    shift_register_ = (shift_register_ << 1) | static_cast<std::uint32_t>(bit);
    if (++num_shifts_ != 16) {
      break;
    }
    const std::uint32_t sr = shift_register_;
    std::uint8_t clocks = 0, data = 0;
    for (int i = 0; i < 8; ++i) {
      if ((sr & (0x8000u >> (2 * i))) != 0) {
        clocks = static_cast<std::uint8_t>(clocks | (0x80 >> i));
      }
      if ((sr & (0x4000u >> (2 * i))) != 0) {
        data = static_cast<std::uint8_t>(data | (0x80 >> i));
      }
    }
    // a byte with clocks missing in the middle of a synced stream isn't delivered (beebjit, tested)
    if (clocks == 0xFF || state == kStateCheckIdMarker || state == kStateCheckDataMarker || state == kStateSkipGap2) {
      byte_callback_reading(data, clocks);
    }
    shift_register_ = 0;
    num_shifts_ = 0;
    break;
  }
  default: break;
  }
}

void I8271::check_index_pulse() {
  const bool was = state_is_index_pulse_;
  state_is_index_pulse_ = index_pulse();
  if (!state_is_index_pulse_ || was) {
    return;  // only the pulse's rising edge
  }
  switch (index_pulse_callback_) {
  case kIndexTimeout:
    if (--regs_[kRegInternalIndexPulseCount] == 0) {
      finish_command(kResultSectorNotFound);
    }
    break;
  case kIndexSpindown:
    if (--regs_[kRegInternalIndexPulseCount] == 0) {
      spindown();
      index_pulse_callback_ = kIndexNone;
    }
    break;
  case kIndexStartFormat:
    // gap 3 one less (the CRC generator's third byte is &FF); param 5 is gap 1
    --regs_[kRegInternalParam2];
    regs_[kRegInternalDynamicDispatch] = 4;
    index_pulse_callback_ = kIndexNone;
    write_ffs_and_00s(kCallFormatGap13Ffs, regs_[kRegInternalParam5]);
    break;
  case kIndexStopFormat: check_completion(); break;
  case kIndexStartReadId:
    start_index_pulse_timeout();
    start_syncing_for_header();
    break;
  default: break;
  }
}

// 64 us of the disc: 32 cells (16 bit windows of 4 us)
void I8271::pulses_callback(std::uint32_t pulses) {
  check_index_pulse();
  // the write gate open, even outside a command: what's in the MMIO registers goes down
  if ((drive_out_ & kOutWriteEnable) != 0) {
    write_pulses(cell_, fm_pulses(mmio_clocks_, mmio_data_));
  }
  // the data register always crosses to the bit processor; a write that needs its own byte rewrites it
  mmio_data_ = regs_[kRegInternalData];
  switch (state_) {
  case kStateIdle: break;
  case kStateSyncingForIdWait:
  case kStateSyncingForId:
  case kStateCheckIdMarker:
  case kStateInId:
  case kStateInIdCrc:
  case kStateSkipGap2:
  case kStateSyncingForData:
  case kStateCheckDataMarker:
  case kStateInData:
  case kStateInDataCrc:
    for (int i = 0; i < 16; ++i) {
      const int bit = (pulses & 0xC0000000u) != 0 ? 1 : 0;
      pulses <<= 2;
      shift_data_bit(bit);
    }
    break;
  default: byte_callback_writing(); break;
  }
}

// ---- the flux ----

int I8271::current_cell() const {
  auto* d = current_drive();
  if (d == nullptr) {
    return 0;
  }
  const auto t = d->current_track(side());
  const std::int64_t n = t ? t->cell_count() : 100'000;
  return static_cast<int>(static_cast<std::int64_t>(d->rotation_cycles()) * n / d->cycles_per_revolution());
}

std::uint32_t I8271::read_pulses(int cell) {
  auto* d = current_drive();
  std::uint32_t r = 0;
  if (d == nullptr) {
    return 0;
  }
  const int drive = selected_drive();
  if (drive == written_drive_ && d->current_cylinder() == written_cylinder_ && side() == written_side_ &&
      written_count_ > 0) {
    for (int i = 0; i < 32; ++i) {
      const int c = (cell + i) % written_count_;
      r = (r << 1) | ((written_cells_[static_cast<std::size_t>(c >> 3)] >> (c & 7)) & 1u);
    }
    return r;
  }
  const auto t = d->current_track(side());
  if (!t) {
    return 0;
  }
  const int n = t->cell_count();
  for (int i = 0; i < 32; ++i) {
    r = (r << 1) | (t->cell((cell + i) % n) ? 1u : 0u);
  }
  return r;
}

// Writes go to a working copy of the track, put on the disc when the gate closes or the head moves.
void I8271::write_pulses(int cell, std::uint32_t pulses) {
  auto* d = current_drive();
  if (d == nullptr || d->disk == nullptr || d->write_protected()) {
    return;
  }
  const int drive = selected_drive();
  if (drive != written_drive_ || d->current_cylinder() != written_cylinder_ || side() != written_side_) {
    flush_write();
    const auto t = d->current_track(side());
    written_count_ = t ? t->cell_count() : 100'000;
    written_cells_ = t ? t->packed_cells() : std::vector<std::uint8_t>(static_cast<std::size_t>((written_count_ + 7) >> 3), 0);
    written_weak_ = t ? t->weak_mask() : std::vector<std::uint8_t>{};
    written_drive_ = drive;
    written_cylinder_ = d->current_cylinder();
    written_side_ = side();
  }
  for (int i = 0; i < 32; ++i) {
    const int c = (cell + i) % written_count_;
    const auto bit = static_cast<std::uint8_t>(1 << (c & 7));
    auto& byte = written_cells_[static_cast<std::size_t>(c >> 3)];
    byte = ((pulses >> (31 - i)) & 1) != 0 ? static_cast<std::uint8_t>(byte | bit) : static_cast<std::uint8_t>(byte & ~bit);
    if (!written_weak_.empty()) {
      written_weak_[static_cast<std::size_t>(c >> 3)] = static_cast<std::uint8_t>(written_weak_[static_cast<std::size_t>(c >> 3)] & ~bit);
    }
  }
}

void I8271::flush_write() {
  if (written_drive_ < 0) {
    return;
  }
  auto* d = drives[static_cast<std::size_t>(written_drive_)];
  if (d != nullptr && d->disk != nullptr && d->current_cylinder() == written_cylinder_) {
    d->write_track(written_side_, std::make_shared<const MfmTrack>(written_cells_, written_count_, written_weak_));
  }
  written_drive_ = written_cylinder_ = written_side_ = -1;
  written_cells_.clear();
  written_weak_.clear();
  written_count_ = 0;
}

// ---- the clock ----

void I8271::clock(int cpu_cycles) {
  for (std::size_t i = 0; i < drives.size(); ++i) {
    if (drives[i] != nullptr && (i == 0 || drives[i] != drives[0])) {
      drives[i]->clock(cpu_cycles);
    }
  }
  if (timer_state_ != kTimerNone) {
    timer_left_ -= cpu_cycles;
    if (timer_left_ <= 0) {
      timer_fired();
    }
  }
  auto* d = current_drive();
  if (d == nullptr || !d->motor_on || d->disk == nullptr) {
    cell_ = current_cell();
    if ((drive_out_ & kOutWriteEnable) == 0) {
      flush_write();
    }
    // the index pulse callbacks still need their edges with no disc to read (a timeout, a spindown)
    if (d != nullptr && d->motor_on) {
      check_index_pulse();
    }
    return;
  }
  // the 32-cell steps the head has passed since the last
  const auto t = d->current_track(side());
  const int n = written_count_ > 0 && written_drive_ == selected_drive() ? written_count_ : (t ? t->cell_count() : 100'000);
  const int now = current_cell();
  int ahead = (now - cell_ + n) % n;
  while (ahead >= 32) {
    pulses_callback(read_pulses(cell_));
    cell_ = (cell_ + 32) % n;
    ahead -= 32;
  }
  if ((drive_out_ & kOutWriteEnable) == 0) {
    flush_write();
  }
}

void I8271::sync_state(emu::StateArchive& ar) {
  flush_write();
  ar.section("I8271", 1, [&] {
    ar.sync("parameter_callback", parameter_callback_);
    ar.sync("index_pulse_callback", index_pulse_callback_);
    ar.sync("timer_state", timer_state_);
    ar.sync("timer_left", timer_left_);
    ar.sync("call_context", call_context_);
    ar.sync("did_seek_step", did_seek_step_);
    ar.sync_array("regs", std::span(regs_));
    ar.sync("result_ready", result_ready_);
    ar.sync("status", status_);
    ar.sync("mmio_data", mmio_data_);
    ar.sync("mmio_clocks", mmio_clocks_);
    ar.sync("drive_out", drive_out_);
    ar.sync("shift_register", shift_register_);
    ar.sync("num_shifts", num_shifts_);
    ar.sync("state", state_);
    ar.sync("state_count", state_count_);
    ar.sync("state_is_index_pulse", state_is_index_pulse_);
    ar.sync("crc", crc_);
    ar.sync("on_disc_crc", on_disc_crc_);
    ar.sync("cell", cell_);
  });
}

} // namespace vitrine::devices
