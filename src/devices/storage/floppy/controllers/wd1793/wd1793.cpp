// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/wd1793/wd1793.h"

#include <algorithm>
#include <string>

namespace vitrine::devices {

namespace {

// Status, Type I
constexpr std::uint8_t ST_BUSY = 0x01;
constexpr std::uint8_t ST1_INDEX = 0x02;
constexpr std::uint8_t ST1_TRACK0 = 0x04;
constexpr std::uint8_t ST1_SEEKERR = 0x10;
constexpr std::uint8_t ST1_HEADLOADED = 0x20;
constexpr std::uint8_t ST_WRITEPROT = 0x40;
constexpr std::uint8_t ST_NOTREADY = 0x80;
// Status, Type II/III
constexpr std::uint8_t ST2_DRQ = 0x02;
constexpr std::uint8_t ST2_LOSTDATA = 0x04;
constexpr std::uint8_t ST2_CRC = 0x08;
constexpr std::uint8_t ST2_RNF = 0x10;
constexpr std::uint8_t ST2_RECTYPE = 0x20;

constexpr std::array<int, 4> kStepRatesMs{6, 12, 20, 30};  // r1r0 at the Beta's 1 MHz FDC clock

std::uint8_t u8(int v) { return static_cast<std::uint8_t>(v); }

// A Write Track stream: gap (&4E), sync (&00), &F5 (written as A1 syncs), &FE + C H R N + &F7 (the ID
// CRC), gap and sync, &FB or &F8 (deleted), the data, &F7.
std::vector<TrackSector> parse_format_stream(const std::vector<std::uint8_t>& buf) {
  std::vector<TrackSector> list;
  std::size_t i = 0;
  const std::size_t n = buf.size();
  while (i < n) {
    if (buf[i++] != 0xFE) {
      continue;
    }
    if (i + 4 > n) {
      break;
    }
    TrackSector ts;
    ts.c = buf[i++];
    ts.h = buf[i++];
    ts.r = buf[i++];
    ts.n = buf[i++];
    while (i < n && buf[i] != 0xFB && buf[i] != 0xF8 && buf[i] != 0xFE) {
      ++i;
    }
    std::vector<std::uint8_t> data(static_cast<std::size_t>(128 << (ts.n & 7)));
    if (i < n && (buf[i] == 0xFB || buf[i] == 0xF8)) {
      ts.deleted = buf[i] == 0xF8;
      ++i;
      for (std::size_t k = 0; k < data.size() && i < n; ++k) {
        data[k] = buf[i++];
      }
    }
    ts.data = std::move(data);
    list.push_back(std::move(ts));
  }
  return list;
}

} // namespace

namespace {

// The cells of a byte; and those from an ID's sync to its first byte (3 x A1, FE) and to the first data byte: the ID (3 x
// A1, FE, C H R N, CRC), gap 2's 22 bytes, 12 sync bytes and the data mark (3 x A1, FB), so the head must pass the ID first.
constexpr int kCellsPerByte = 16;
constexpr std::uint8_t kUpdateTrack = 0x10; // in the three step commands
constexpr int kIdSyncCells = 4 * kCellsPerByte;
constexpr int kIdToDataCells = 44 * kCellsPerByte;

} // namespace

void Wd1793::configure_timing(std::int64_t cpu_clock_hz) {
  cpu_hz_ = cpu_clock_hz > 0 ? cpu_clock_hz : 3'546'900;
  recompute_timing();
  for (auto* d : drives) {
    if (d != nullptr) {
      d->configure_timing(cpu_hz_);
    }
  }
}

void Wd1793::recompute_timing() {
  // The E-flag settle is 15 ms; the Type I verify settle doubles to 30 ms at a 1 MHz FDC clock.
  const std::int64_t clock_khz = clock_2mhz_ ? 2000 : 1000;
  settle_cycles_ = static_cast<int>(cpu_hz_ * 15 / clock_khz);
  verify_settle_cycles_ = static_cast<int>(cpu_hz_ * 30 / clock_khz);
  // Record Not Found after ~5 revolutions: about a second at 300 rpm.
  rnf_timeout_ = std::max(1, static_cast<int>(cpu_hz_));
}

void Wd1793::set_rates(bool clock_2mhz, bool high_density) {
  high_density_ = high_density;
  if (clock_2mhz_ != clock_2mhz) {
    clock_2mhz_ = clock_2mhz;
    recompute_timing();
  }
}

void Wd1793::reset() {
  status_ = command_ = track_reg_ = sector_reg_ = data_reg_ = 0;
  state_ = State::Idle;
  drq_ = false;
  type1_status_ = true;
  index_interrupts_ = false;
  head_left_ = 0;
  head_wait_ = 0;
  xfer_.clear();
  xfer_ptr_ = 0;
  xfer_due_.clear();
  xfer_elapsed_ = 0;
  xfer_paced_ = false;
  raise_intrq(false);
  // A reset also issues a Restore: modelled by parking the heads.
  for (auto* d : drives) {
    if (d != nullptr) {
      d->seek_to(0);
    }
  }
  track_reg_ = 0;
}

void Wd1793::set_system(int drive, int side, bool double_density) {
  unit_ = drive & 3;
  side_ = side & 1;
  dden_ = double_density;
  if (auto* d = active_drive()) {
    d->motor_on = true;
  }
}

std::uint8_t Wd1793::read_status() {
  raise_intrq(false);
  return compose_status();
}

void Wd1793::write_command(std::uint8_t value) {
  command_ = value;
  // Force Interrupt is taken even while busy; anything else is ignored then.
  if ((value >> 4) == 0xD) {
    force_interrupt(value);
    return;
  }
  if ((status_ & ST_BUSY) != 0) {
    return;
  }
  index_interrupts_ = false;
  raise_intrq(false);
  if (value < 0x80) {
    begin_type1(value);
  } else if (load_head() > 0) {
    type1_status_ = false;
    status_ = ST_BUSY;
    state_ = State::HeadWait;
  } else if (value < 0xC0) {
    begin_type2(value);
  } else {
    begin_type3(value);
  }
}

std::uint8_t Wd1793::read_data() {
  const std::uint8_t v = data_reg_;
  if ((xfer_paced_ && (state_ == State::ReadTransfer || state_ == State::ReadAddress)) || state_ == State::Idle) {
    // the next byte comes from the disk, not from this read; and a paced read may have ended with its last byte unread
    if (drq_) {
      drq_ = false;
      raise_drq(false);
    }
    return v;
  }
  if ((state_ == State::ReadTransfer || state_ == State::ReadAddress) && drq_) {
    ++xfer_ptr_;
    if (xfer_ptr_ < static_cast<int>(xfer_.size())) {
      data_reg_ = xfer_[static_cast<std::size_t>(xfer_ptr_)];
    } else {
      drq_ = false;
      raise_drq(false);
      if (state_ == State::ReadAddress) {
        finish_read_address();
      } else {
        finish_read_sector();
      }
    }
  }
  return v;
}

void Wd1793::write_data(std::uint8_t value) {
  data_reg_ = value;
  if (state_ != State::WriteTransfer || !drq_) {
    return;
  }
  if (format_mode_) {
    format_buf_.push_back(value);
    // A DD track is ~6250 bytes (250 kbit/s at 300 rpm): the index-to-index write window. A high-density one has twice
    // the bytes a second, and its drive may turn at 360 rpm.
    const auto* drive = active_drive();
    const std::size_t rpm = high_density_ && drive != nullptr ? static_cast<std::size_t>(drive->profile().rpm) : 300;
    if (format_buf_.size() >= (high_density_ ? std::size_t{12500} * 300 / rpm : std::size_t{6250})) {
      drq_ = false;
      raise_drq(false);
      finish_write_track();
    }
    return;
  }
  if (xfer_paced_) {
    drq_ = false; // until this one goes to the disk
    raise_drq(false);
    return;
  }
  xfer_[static_cast<std::size_t>(xfer_ptr_++)] = value;
  if (xfer_ptr_ >= static_cast<int>(xfer_.size())) {
    drq_ = false;
    raise_drq(false);
    finish_write_sector();
  }
}

int Wd1793::load_head() {
  constexpr int kTurns = 15;
  if (head_time_ms == 0) {
    return 0;
  }
  if (head_left_ == 0) {
    head_wait_ = static_cast<int>(cpu_hz_ * head_time_ms / 1000);
  }
  head_left_ = cpu_hz_ * 60 * kTurns / 300;
  return head_wait_;
}

void Wd1793::begin_type1(std::uint8_t cmd) {
  constexpr std::uint8_t kLoadHead = 0x08;
  if ((cmd & kLoadHead) != 0) {
    load_head();
  } else {
    head_left_ = 0;
  }
  type1_status_ = true;
  status_ = ST_BUSY;
  raise_intrq(false);
  cycles_per_step_ = std::max(1, static_cast<int>(cpu_hz_ * kStepRatesMs[cmd & 0x03] / (clock_2mhz_ ? 2000 : 1000)));
  verify_after_seek_ = (cmd & 0x04) != 0;
  auto* d = active_drive();
  const int cur = d != nullptr ? d->current_cylinder() : 0;
  switch (cmd >> 4) {
  case 0x0:  // Restore
    seek_target_cyl_ = 0;
    track_reg_ = u8(cur);
    break;
  case 0x1:  // Seek to the data register's cylinder
    seek_target_cyl_ = data_reg_;
    break;
  case 0x2:  // Step (the last direction)
  case 0x3: seek_target_cyl_ = cur + (step_dir_ >= 0 ? 1 : -1); break;
  case 0x4:  // Step in
  case 0x5:
    step_dir_ = 1;
    seek_target_cyl_ = cur + 1;
    break;
  case 0x6:  // Step out
  case 0x7:
    step_dir_ = -1;
    seek_target_cyl_ = cur - 1;
    break;
  default: break;
  }
  // Going out with the head at track 0 already, the chip makes its track register 0 (the datasheet's flowchart).
  if (cmd >= 0x20 && seek_target_cyl_ < 0 && (cmd & kUpdateTrack) != 0) {
    track_reg_ = 0;
  }
  seek_target_cyl_ = std::max(seek_target_cyl_, 0);
  if (cmd < 0x20) {
    step_dir_ = seek_target_cyl_ >= cur ? 1 : -1; // a step out against track 0's stop still goes outwards
  }
  timer_ = exact_steps ? 0 : cycles_per_step_;
  state_ = State::TypeISeek;
}

void Wd1793::begin_type2(std::uint8_t cmd) {
  type1_status_ = false;
  status_ = ST_BUSY;
  multi_ = (cmd & 0x10) != 0;
  const bool write = (cmd & 0x20) != 0;
  deleted_data_ = write && (cmd & 0x01) != 0;
  timer_ = (cmd & 0x04) != 0 ? settle_cycles_ : 0;  // E: 15 ms settle first
  if (write) {
    start_write_sector();
  } else {
    state_ = State::ReadSearch;
  }
}

void Wd1793::begin_type3(std::uint8_t cmd) {
  type1_status_ = false;
  status_ = ST_BUSY;
  multi_ = false;
  deleted_data_ = false;
  timer_ = (cmd & 0x04) != 0 ? settle_cycles_ : 0;
  switch (cmd >> 4) {
  case 0xC: start_read_address(); break;
  case 0xE: start_read_track(); break;
  case 0xF: start_write_track(); break;
  default: break;
  }
}

void Wd1793::force_interrupt(std::uint8_t cmd) {
  // The datasheet: a Force Interrupt with no command running switches the status register to Type I status; one
  // that ends a running command leaves that command's status in place (BUSY cleared). The Colour Genie's CGDOS
  // relies on the first, the Microbee's BIOS on the second.
  if ((status_ & ST_BUSY) == 0) {
    type1_status_ = true;
  }
  state_ = State::Idle;
  status_ = u8(status_ & ~ST_BUSY);
  xfer_paced_ = false;
  drq_ = false;
  raise_drq(false);
  if ((cmd & 0x08) != 0) {
    raise_intrq(true);  // immediate interrupt
  }
  // With this bit, each index pulse interrupts until the next command: a turning disk's sign for the Z-100's CP/M.
  const auto* drive = active_drive();
  index_interrupts_ = (cmd & 0x04) != 0;
  index_before_ = drive != nullptr && drive->index();
}

void Wd1793::watch_index() {
  const auto* drive = active_drive();
  const bool index = drive != nullptr && drive->index();
  if (index && !index_before_) {
    raise_intrq(true);
  }
  index_before_ = index;
}

void Wd1793::clock(int cpu_cycles) {
  for (auto* d : drives) {
    if (d != nullptr) {
      d->clock(cpu_cycles);
    }
  }
  if (index_interrupts_) {
    watch_index();
  }
  if (head_left_ > 0) {
    head_wait_ = std::max(0, head_wait_ - cpu_cycles);
    if (state_ == State::Idle) {
      head_left_ = std::max<std::int64_t>(0, head_left_ - cpu_cycles);
    }
  }
  switch (state_) {
  case State::HeadWait:
    if (head_wait_ == 0) {
      if (command_ < 0xC0) {
        begin_type2(command_);
      } else {
        begin_type3(command_);
      }
    }
    break;
  case State::TypeISeek: tick_seek(cpu_cycles); break;
  case State::TypeISettle:
    if ((timer_ -= cpu_cycles) <= 0) {
      if (verify_after_seek_) {
        state_ = State::TypeIVerify;
      } else {
        finish_type1();
      }
    }
    break;
  case State::TypeIVerify: do_verify(); break;
  case State::ReadSearch:
    if ((timer_ -= cpu_cycles) <= 0) {
      do_read_search();
    }
    break;
  case State::ReadTransfer:
    if (xfer_paced_) {
      tick_paced_read(cpu_cycles);
    }
    break;
  case State::RnfWait:
    if ((timer_ -= cpu_cycles) <= 0) {
      finish_type2_error(ST2_RNF);
    }
    break;
  case State::ReadAddress:
    if (xfer_paced_) {
      tick_paced_read(cpu_cycles);
    } else if (unread_address_ends && (timer_ -= cpu_cycles) <= 0) {
      drq_ = false;
      raise_drq(false);
      status_ |= ST2_LOSTDATA;
      finish_read_address();
    }
    break;
  case State::WriteWait:
    tick_paced_write(cpu_cycles);
    break;
  case State::WriteTransfer:
    if (xfer_paced_) {
      tick_paced_write(cpu_cycles);
      break;
    }
    // Write Track: writing starts at the next index pulse. If the host hasn't put the first byte in the
    // data register by then, the command ends there with Lost Data (the datasheet), nothing written.
    if (format_mode_ && format_buf_.empty() && (timer_ -= cpu_cycles) <= 0) {
      format_mode_ = false;
      drq_ = false;
      raise_drq(false);
      finish_type2_error(ST2_LOSTDATA);
    }
    break;
  default: break;  // transfers move on demand as the data register is used
  }
}

void Wd1793::tick_seek(int cpu_cycles) {
  auto* d = active_drive();
  if ((timer_ -= cpu_cycles) > 0) {
    return;
  }
  const int cur = d != nullptr ? d->current_cylinder() : 0;
  if (cur == seek_target_cyl_) {
    // Arrived: a verify takes the 30 ms settle before checking the ID.
    if (verify_after_seek_ && verify_settle_cycles_ > 0) {
      timer_ = std::max(verify_settle_cycles_, load_head());
      state_ = State::TypeISettle;
    } else if (verify_after_seek_) {
      state_ = State::TypeIVerify;
    } else {
      finish_type1();
    }
    return;
  }
  if (d != nullptr) {
    d->step(seek_target_cyl_ > cur);
  }
  if (command_ < 0x20) {
    track_reg_ = u8(d != nullptr ? d->current_cylinder() : 0);
  } else if ((command_ & kUpdateTrack) != 0) { // a step leaves the register alone without this
    track_reg_ = u8(track_reg_ + step_dir_);
  }
  timer_ = cycles_per_step_;
}

void Wd1793::do_verify() {
  auto* d = active_drive();
  const auto track = readable_track(d);
  bool ok = false;
  if (track) {
    for (const auto& s : mfm_format::decode_sectors(*track, weak_rng)) {
      if (s.id_crc_ok && s.c == track_reg_) {
        ok = true;
        break;
      }
    }
  }
  if (!ok) {
    status_ |= ST1_SEEKERR;
  }
  finish_type1();
}

void Wd1793::finish_type1() {
  status_ = u8(status_ & ~ST_BUSY);
  state_ = State::Idle;
  raise_intrq(true);
}

bool Wd1793::read_signal(const MfmTrack& track) {
  if ((state_ != State::ReadSearch && state_ != State::RnfWait) || (command_ & 0xE0) != 0x80) {
    return false;
  }
  for (const auto& location : mfm_format::decode_sector_locations(track, weak_rng)) {
    const auto& sector = location.sector;
    if (sector.r == sector_reg_ && sector.c == track_reg_ && sector.data_crc_ok && !sector.data.empty()) {
      start_transfer(location, track, true);
      return true;
    }
  }
  return false;
}

void Wd1793::do_read_search() {
  auto* d = active_drive();
  if (!drive_ready(d)) {
    finish_type2_error(ST_NOTREADY);
    return;
  }
  const auto track = readable_track(d);
  std::vector<SectorLocation> sectors;
  if (track) {
    sectors = mfm_format::decode_sector_locations(*track, weak_rng);
  }
  const SectorLocation* found = nullptr;
  for (const auto& loc : sectors) {
    // R against the sector register and C against the track register; the side is the latch's.
    if (loc.sector.r == sector_reg_ && loc.sector.c == track_reg_) {
      found = &loc;
      break;
    }
  }
  if (found == nullptr) {
    begin_rnf_wait();
    return;
  }
  start_transfer(*found, *track, false);
}

void Wd1793::start_transfer(const SectorLocation& found, const MfmTrack& track, bool at_once) {
  xfer_ = found.sector.data;
  xfer_ptr_ = 0;
  xfer_crc_error_ = !found.sector.data_crc_ok;
  deleted_data_ = found.sector.deleted;
  if (xfer_.empty()) {
    finish_read_sector();
    return;
  }
  state_ = State::ReadTransfer;
  xfer_paced_ = paced_reads;
  if (xfer_paced_) {
    plan_paced_read(track, found.data_start_cell, kIdToDataCells, xfer_.size() + 2); // and its CRC
    if (at_once) {
      const auto before =
          xfer_due_.front() - static_cast<std::int32_t>(cells_ns(track, 0, kCellsPerByte) * cpu_hz_ / 1'000'000'000);
      for (auto& due : xfer_due_) {
        due -= before;
      }
    }
    return;
  }
  data_reg_ = xfer_[0];
  drq_ = true;
  raise_drq(true);
}

// The sector's bytes come as the disk turns: first the head must reach the sector (its ID field,
// then the data mark), so the wait runs from where the drive's rotation is now; then each byte is
// assembled 16 cells after the previous one, and the CRC's two bytes follow the data. With a flux
// image's timing the cells take as long as they did on the original disk.
void Wd1793::plan_paced_read(const MfmTrack& track, int first_byte_cell, int lead, std::size_t bytes) {
  // the head's place on the track now, as a time from the index
  std::int64_t wait_ns = 0;
  const int count = track.cell_count();
  if (active_drive() != nullptr && count > 0) {
    const std::int64_t revolution_ns = cells_ns(track, 0, count);
    const int start_cell = ((first_byte_cell - lead) % count + count) % count;
    const std::int64_t start_ns = cells_ns(track, 0, start_cell);
    wait_ns = ((start_ns - head_ns(track)) % revolution_ns + revolution_ns) % revolution_ns +
              cells_ns(track, start_cell, start_cell + lead);
  }
  xfer_due_.assign(bytes, 0);
  for (std::size_t k = 0; k < bytes; ++k) {
    const int cells = static_cast<int>(k + 1) * kCellsPerByte;
    const std::int64_t ns = wait_ns + cells_ns(track, first_byte_cell, first_byte_cell + cells);
    xfer_due_[k] = static_cast<std::int32_t>(ns * cpu_hz_ / 1'000'000'000);
  }
  xfer_elapsed_ = 0;
  xfer_ptr_ = 0;
}

std::int64_t Wd1793::cells_ns(const MfmTrack& track, int from, int to) const {
  const std::int64_t nominal_cell_ns = (dden_ ? 2'000 : 4'000) / (high_density_ ? 2 : 1);
  return track.has_timing() ? track.span_ns(from, to) : nominal_cell_ns * (to - from);
}

std::int64_t Wd1793::head_ns(const MfmTrack& track) const {
  auto* d = active_drive();
  const int per_rev = d != nullptr ? d->cycles_per_revolution() : 0;
  return per_rev > 0 ? cells_ns(track, 0, track.cell_count()) * d->rotation_cycles() / per_rev : 0;
}

void Wd1793::tick_paced_read(int cpu_cycles) {
  xfer_elapsed_ += cpu_cycles;
  const auto bytes = static_cast<int>(xfer_.size());
  while (xfer_ptr_ < bytes && xfer_elapsed_ >= xfer_due_[static_cast<std::size_t>(xfer_ptr_)]) {
    if (drq_) {
      status_ |= ST2_LOSTDATA; // the host never read the last byte: it is overwritten
    }
    data_reg_ = xfer_[static_cast<std::size_t>(xfer_ptr_)];
    ++xfer_ptr_;
    drq_ = true;
    raise_drq(true);
  }
  if (xfer_ptr_ == bytes && xfer_elapsed_ >= xfer_due_.back()) {
    xfer_paced_ = false;
    if (state_ == State::ReadAddress) {
      finish_read_address();
    } else {
      finish_read_sector();
    }
  }
}

// The datasheet's Write Sector: the first request comes with the sector's ID, and must be met before the gate opens 12
// bytes ahead of the data mark. Then each byte is asked for as the one before it goes into the shift register.
void Wd1793::tick_paced_write(int cpu_cycles) {
  constexpr int kAskBytes = 23;
  constexpr int kGateBytes = 12;
  xfer_elapsed_ += cpu_cycles;
  const std::int64_t first = xfer_due_[0];
  const std::int64_t byte_time = xfer_due_[1] - xfer_due_[0];
  if (state_ == State::WriteWait) {
    if (xfer_elapsed_ < first - byte_time * kAskBytes) {
      return;
    }
    state_ = State::WriteTransfer;
    drq_ = true;
    raise_drq(true);
  }
  if (xfer_ptr_ == 0 && drq_ && xfer_elapsed_ >= first - byte_time * kGateBytes) {
    xfer_paced_ = false;
    drq_ = false;
    raise_drq(false);
    finish_type2_error(ST2_LOSTDATA); // nothing is written
    return;
  }
  const auto bytes = static_cast<int>(xfer_.size());
  while (xfer_ptr_ < bytes && xfer_elapsed_ >= xfer_due_[static_cast<std::size_t>(xfer_ptr_)] - byte_time) {
    if (drq_) {
      status_ |= ST2_LOSTDATA;
    }
    xfer_[static_cast<std::size_t>(xfer_ptr_)] = drq_ ? std::uint8_t{0} : data_reg_;
    ++xfer_ptr_;
    drq_ = xfer_ptr_ < bytes;
    raise_drq(drq_);
  }
  if (xfer_ptr_ == bytes && xfer_elapsed_ >= xfer_due_.back()) {
    xfer_paced_ = false;
    finish_write_sector();
  }
}

void Wd1793::finish_read_sector() {
  if (xfer_crc_error_) {
    status_ |= ST2_CRC;
  }
  if (deleted_data_) {
    status_ |= ST2_RECTYPE;
  }
  if (multi_) {
    ++sector_reg_;
    state_ = State::ReadSearch;
    timer_ = 0;
    return;
  }
  status_ = u8(status_ & ~ST_BUSY);
  state_ = State::Idle;
  raise_intrq(true);
}

void Wd1793::finish_read_address() {
  if (xfer_crc_error_) {
    status_ |= ST2_CRC;
  }
  status_ = u8(status_ & ~ST_BUSY);
  state_ = State::Idle;
  raise_intrq(true);
}

void Wd1793::finish_type2_error(std::uint8_t status_bit) {
  status_ = u8(status_bit & ~ST_BUSY);
  state_ = State::Idle;
  raise_intrq(true);
}

void Wd1793::begin_rnf_wait() {
  timer_ = rnf_timeout_;
  state_ = State::RnfWait;
}

void Wd1793::start_read_address() {
  auto* d = active_drive();
  if (!drive_ready(d)) {
    finish_type2_error(ST_NOTREADY);
    return;
  }
  const auto track = readable_track(d);
  std::vector<DecodedSector> sectors;
  if (track) {
    sectors = mfm_format::decode_sectors(*track, weak_rng);
  }
  if (sectors.empty()) {
    begin_rnf_wait();
    return;
  }
  if (paced_addresses) {
    start_paced_address(*track);
    return;
  }
  // Successive calls rotate through the IDs, standing in for whichever is under the head.
  const auto& s = sectors[static_cast<std::size_t>(read_addr_index_) % sectors.size()];
  ++read_addr_index_;
  const auto crc = mfm_format::id_field_crc(s.c, s.h, s.r, s.n);
  xfer_ = {s.c, s.h, s.r, s.n};
  if (!read_address_four_bytes_) {
    xfer_.push_back(u8(crc >> 8));
    xfer_.push_back(u8(crc & 0xFF));
  }
  xfer_ptr_ = 0;
  xfer_paced_ = false;
  xfer_crc_error_ = !s.id_crc_ok;
  sector_reg_ = s.c;  // Read Address copies the ID's track into the sector register
  data_reg_ = xfer_[0];
  drq_ = true;
  raise_drq(true);
  timer_ = static_cast<int>(cpu_hz_ / 5); // an ID has passed within a revolution (300 rpm)
  state_ = State::ReadAddress;
}

void Wd1793::start_paced_address(const MfmTrack& track) {
  const auto sectors = mfm_format::decode_sector_locations(track, weak_rng);
  const std::int64_t revolution = cells_ns(track, 0, track.cell_count());
  const std::int64_t head = head_ns(track);
  const auto id_cell = [&](const SectorLocation& at) {
    const int count = track.cell_count();
    return ((at.data_start_cell - kIdToDataCells) % count + count) % count;
  };
  const auto away = [&](const SectorLocation& at) {
    return ((cells_ns(track, 0, id_cell(at)) - head) % revolution + revolution) % revolution;
  };
  const auto next = std::ranges::min_element(sectors, {}, away);
  if (next == sectors.end()) {
    begin_rnf_wait();
    return;
  }
  const auto& s = next->sector;
  const auto crc = mfm_format::id_field_crc(s.c, s.h, s.r, s.n);
  xfer_ = {s.c, s.h, s.r, s.n, u8(crc >> 8), u8(crc & 0xFF)};
  xfer_crc_error_ = !s.id_crc_ok;
  sector_reg_ = s.c;
  state_ = State::ReadAddress;
  xfer_paced_ = true;
  plan_paced_read(track, id_cell(*next) + kIdSyncCells, kIdSyncCells, xfer_.size() + 1); // and a byte more to the end
}

void Wd1793::start_write_sector() {
  auto* d = active_drive();
  if (!drive_ready(d)) {
    finish_type2_error(ST_NOTREADY);
    return;
  }
  if (d->write_protected()) {
    finish_type2_error(ST_WRITEPROT);
    return;
  }
  const auto track = readable_track(d);
  write_sectors_ = track ? mfm_format::to_track_sectors(*track, weak_rng) : std::vector<TrackSector>{};
  write_index_ = -1;
  for (std::size_t i = 0; i < write_sectors_.size(); ++i) {
    if (write_sectors_[i].r == sector_reg_ && write_sectors_[i].c == track_reg_) {
      write_index_ = static_cast<int>(i);
      break;
    }
  }
  if (write_index_ < 0) {
    begin_rnf_wait();
    return;
  }
  xfer_.assign(static_cast<std::size_t>(write_sectors_[static_cast<std::size_t>(write_index_)].size_bytes()), 0);
  xfer_ptr_ = 0;
  format_mode_ = false;
  xfer_paced_ = false;
  if (paced_writes) {
    constexpr std::size_t kTail = 3; // the CRC and the byte after it
    for (const auto& found : mfm_format::decode_sector_locations(*track, weak_rng)) {
      if (found.sector.r == sector_reg_ && found.sector.c == track_reg_) {
        plan_paced_read(*track, found.data_start_cell, kIdToDataCells, xfer_.size() + kTail);
        xfer_paced_ = true;
        state_ = State::WriteWait;
        return;
      }
    }
  }
  drq_ = true;
  raise_drq(true);
  state_ = State::WriteTransfer;
}

void Wd1793::finish_write_sector() {
  auto& ts = write_sectors_[static_cast<std::size_t>(write_index_)];
  ts.data = xfer_;
  ts.deleted = deleted_data_;
  ts.data_crc_error = false;  // a fresh write lays down a good CRC
  ts.weak_copies.clear();     // and makes a weak sector solid
  if (auto* d = active_drive()) {
    d->write_track(side_, mfm_format::build_standard_track(write_sectors_));
  }
  if (multi_) {
    ++sector_reg_;
    start_write_sector();  // the next record (re-decoding the track just written)
    return;
  }
  status_ = u8(status_ & ~ST_BUSY);
  state_ = State::Idle;
  raise_intrq(true);
}

// A reconstruction of the track's byte stream from its sectors (not a cell-level dump): enough for
// TR-DOS and copiers that scan a track. CRC bytes are left 0.
void Wd1793::start_read_track() {
  auto* d = active_drive();
  if (!drive_ready(d)) {
    finish_type2_error(ST_NOTREADY);
    return;
  }
  const auto track = readable_track(d);
  std::vector<DecodedSector> sectors;
  if (track) {
    sectors = mfm_format::decode_sectors(*track, weak_rng);
  }
  if (sectors.empty()) {
    begin_rnf_wait();
    return;
  }
  std::vector<std::uint8_t> buf;
  buf.reserve(sectors.size() * 400);
  for (const auto& s : sectors) {
    buf.insert(buf.end(), 12, 0x4E);
    buf.insert(buf.end(), {0x00, 0x00, 0x00, 0xA1, 0xA1, 0xA1, 0xFE, s.c, s.h, s.r, s.n, 0x00, 0x00});
    buf.insert(buf.end(), 22, 0x4E);
    buf.insert(buf.end(), {0x00, 0x00, 0x00, 0xA1, 0xA1, 0xA1, u8(s.deleted ? 0xF8 : 0xFB)});
    buf.insert(buf.end(), s.data.begin(), s.data.end());
    buf.insert(buf.end(), {0x00, 0x00});
  }
  xfer_ = std::move(buf);
  xfer_ptr_ = 0;
  xfer_crc_error_ = false;
  deleted_data_ = false;
  multi_ = false;
  xfer_paced_ = false; // Read Track's stream is a reconstruction: it moves on demand
  data_reg_ = xfer_[0];
  drq_ = true;
  raise_drq(true);
  state_ = State::ReadTransfer;
}

void Wd1793::start_write_track() {
  auto* d = active_drive();
  if (!drive_ready(d)) {
    finish_type2_error(ST_NOTREADY);
    return;
  }
  if (d->write_protected()) {
    finish_type2_error(ST_WRITEPROT);
    return;
  }
  format_buf_.clear();
  format_mode_ = true;
  xfer_paced_ = false;
  timer_ = static_cast<int>(cpu_hz_ / 5);  // up to a revolution (300 rpm) to the index pulse
  drq_ = true;
  raise_drq(true);
  state_ = State::WriteTransfer;
}

void Wd1793::finish_write_track() {
  const auto sectors = parse_format_stream(format_buf_);
  if (!sectors.empty()) {
    if (auto* d = active_drive()) {
      d->write_track(side_, mfm_format::build_standard_track(sectors));
    }
  }
  status_ = u8(status_ & ~ST_BUSY);
  state_ = State::Idle;
  raise_intrq(true);
}

std::uint8_t Wd1793::compose_status() const {
  const auto* d = active_drive();
  std::uint8_t s = status_;
  if (drive_ready(d)) {
    s = u8(s & ~ST_NOTREADY);
  } else {
    s |= ST_NOTREADY;
  }
  if (type1_status_) {
    s = d != nullptr && d->track0() ? u8(s | ST1_TRACK0) : u8(s & ~ST1_TRACK0);
    s = d != nullptr && d->index() ? u8(s | ST1_INDEX) : u8(s & ~ST1_INDEX);
    if (head_time_ms != 0 ? head_left_ > 0 && head_wait_ == 0 : d != nullptr && d->motor_on) {
      s |= ST1_HEADLOADED;
    }
    if (d != nullptr && d->write_protected()) {
      s |= ST_WRITEPROT;
    }
  } else {
    s = drq_ ? u8(s | ST2_DRQ) : u8(s & ~ST2_DRQ);
  }
  return s;
}

void Wd1793::raise_intrq(bool asserted) {
  if (intrq_ == asserted) {
    return;
  }
  intrq_ = asserted;
  if (host != nullptr) {
    host->on_fdc_interrupt(asserted);
  }
}

void Wd1793::raise_drq(bool asserted) {
  if (host != nullptr) {
    host->on_fdc_data_request(asserted);
  }
}

void Wd1793::sync_state(emu::StateArchive& ar) {
  ar.section("Wd1793", 5, [&] {
    ar.sync("status", status_);
    ar.sync("command", command_);
    ar.sync("track_reg", track_reg_);
    ar.sync("sector_reg", sector_reg_);
    ar.sync("data_reg", data_reg_);
    ar.sync("unit", unit_);
    ar.sync("side", side_);
    ar.sync("dden", dden_);
    ar.sync("state", state_);
    ar.sync("intrq", intrq_);
    ar.sync("drq", drq_);
    ar.sync("type1_status", type1_status_);
    ar.sync("seek_target_cyl", seek_target_cyl_);
    ar.sync("step_dir", step_dir_);
    ar.sync("verify_after_seek", verify_after_seek_);
    ar.sync("cycles_per_step", cycles_per_step_);
    ar.sync("timer", timer_);
    ar.sync_vector("xfer", xfer_);
    ar.sync("xfer_ptr", xfer_ptr_);
    ar.sync("xfer_crc_error", xfer_crc_error_);
    ar.sync("multi", multi_);
    ar.sync("deleted_data", deleted_data_);
    ar.sync("format_mode", format_mode_);
    ar.sync("write_index", write_index_);
    ar.sync("read_addr_index", read_addr_index_);
    // A write or format in progress survives a load too (the C# original leaves these out).
    ar.sync_vector("format_buf", format_buf_);
    auto count = static_cast<std::uint32_t>(write_sectors_.size());
    ar.sync("write_sector_count", count);
    write_sectors_.resize(count);
    for (std::uint32_t i = 0; i < count; ++i) {
      auto& s = write_sectors_[i];
      const auto n = std::to_string(i);
      ar.sync("ws_c" + n, s.c);
      ar.sync("ws_h" + n, s.h);
      ar.sync("ws_r" + n, s.r);
      ar.sync("ws_n" + n, s.n);
      ar.sync_vector("ws_data" + n, s.data);
      ar.sync("ws_deleted" + n, s.deleted);
      ar.sync("ws_id_crc_error" + n, s.id_crc_error);
      ar.sync("ws_data_crc_error" + n, s.data_crc_error);
    }
    if (ar.section_version() >= 2) {
      // as little-endian bytes: the archive keeps byte vectors
      std::vector<std::uint8_t> due;
      for (const auto v : xfer_due_) {
        for (int b = 0; b < 4; ++b) {
          due.push_back(static_cast<std::uint8_t>(static_cast<std::uint32_t>(v) >> (8 * b)));
        }
      }
      ar.sync_vector("xfer_due", due);
      xfer_due_.assign(due.size() / 4, 0);
      for (std::size_t i = 0; i < xfer_due_.size(); ++i) {
        std::uint32_t v = 0;
        for (int b = 0; b < 4; ++b) {
          v |= static_cast<std::uint32_t>(due[i * 4 + static_cast<std::size_t>(b)]) << (8 * b);
        }
        xfer_due_[i] = static_cast<std::int32_t>(v);
      }
      ar.sync("xfer_elapsed", xfer_elapsed_);
      ar.sync("xfer_paced", xfer_paced_);
    }
    for (std::uint32_t i = 0; i < count; ++i) { // the track's weak sectors, written back with the rest
      auto& weak = write_sectors_[i].weak_copies;
      auto copies = static_cast<std::uint32_t>(weak.size());
      if (ar.section_version() >= 3) {
        ar.sync("ws_weak_count" + std::to_string(i), copies);
      } else {
        copies = 0;
      }
      weak.resize(copies);
      for (std::uint32_t k = 0; k < copies; ++k) {
        ar.sync_vector("ws_weak" + std::to_string(i) + "_" + std::to_string(k), weak[k]);
      }
    }
    if (ar.section_version() >= 4) {
      ar.sync("clock_2mhz", clock_2mhz_);
      ar.sync("high_density", high_density_);
    }
    if (ar.section_version() >= 5) {
      ar.sync("index_interrupts", index_interrupts_);
      ar.sync("index_before", index_before_);
    }
    if (head_time_ms != 0) {
      ar.sync("head_left", head_left_);
      ar.sync("head_wait", head_wait_);
    }
    auto weak_state = weak_rng.state();
    ar.sync("weak_rng", weak_state);
    weak_rng.set_state(weak_state);
  });
  recompute_timing();
}

} // namespace vitrine::devices
