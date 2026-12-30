// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/upd765/upd765.h"

#include "devices/storage/floppy/media/fm_format.h"

#include <algorithm>
#include <string>

namespace vitrine::devices {

namespace {

// Main status register
constexpr std::uint8_t MSR_D0B = 0x01, MSR_CB = 0x10, MSR_EXM = 0x20, MSR_DIO = 0x40, MSR_RQM = 0x80;
// ST0
constexpr std::uint8_t ST0_HD = 0x04, ST0_NR = 0x08, ST0_EC = 0x10, ST0_SE = 0x20, ST0_IC_ABTERM = 0x40,
                       ST0_IC_INVALID = 0x80;
// ST1
constexpr std::uint8_t ST1_MA = 0x01, ST1_NW = 0x02, ST1_ND = 0x04, ST1_OR = 0x10, ST1_DE = 0x20, ST1_EN = 0x80;
// ST2
constexpr std::uint8_t ST2_MD = 0x01, ST2_BC = 0x02, ST2_SN = 0x04, ST2_SH = 0x08, ST2_WC = 0x10, ST2_DD = 0x20,
                       ST2_CM = 0x40;
// ST3
constexpr std::uint8_t ST3_TS = 0x08, ST3_T0 = 0x10, ST3_RY = 0x20, ST3_WP = 0x40, ST3_FT = 0x80;

// What `seg_crc_` holds of each sector read.
constexpr std::uint8_t kSegmentCrcError = 0x01, kSegmentAfterSkip = 0x02;

// Opcodes (low 5 bits of the command byte).
constexpr int CmdReadData = 0x06, CmdReadId = 0x0A, CmdSpecify = 0x03, CmdSeek = 0x0F, CmdRecalibrate = 0x07,
              CmdSenseInt = 0x08, CmdSenseDrive = 0x04, CmdWriteData = 0x05, CmdWriteDeleted = 0x09, CmdFormat = 0x0D,
              CmdReadDeleted = 0x0C, CmdVersion = 0x10, CmdReadDiagnostic = 0x02, CmdScanEqual = 0x11,
              CmdScanLow = 0x19, CmdScanHigh = 0x1D;
// The 82077's own.
constexpr int CmdDumpreg = 0x0E, CmdPerpendicular = 0x12, CmdConfigure = 0x13, CmdLock = 0x14;

std::uint8_t u8(int v) { return static_cast<std::uint8_t>(v); }

std::uint8_t with_interrupt_code(std::uint8_t st0, std::uint8_t st1, std::uint8_t st2) {
  if ((st0 & 0xC0) != 0) {
    return st0;
  }
  const bool error = (st0 & (ST0_EC | ST0_NR)) != 0 ||
                     (st1 & (ST1_MA | ST1_NW | ST1_ND | ST1_OR | ST1_DE | ST1_EN)) != 0 ||
                     (st2 & (ST2_MD | ST2_BC | ST2_WC | ST2_DD)) != 0;
  return error ? u8(st0 | ST0_IC_ABTERM) : st0;
}

// The sector with this R; a matching R with another C is WC (or BC for C = &FF) and ends the search.
const DecodedSector* locate_sector(const std::vector<DecodedSector>& sectors, std::uint8_t c, std::uint8_t h,
                                   std::uint8_t r, std::uint8_t n, std::uint8_t& st2) {
  for (const auto& s : sectors) {
    if (s.r != r) {
      continue;
    }
    if (s.c != c) {
      st2 = u8(st2 | (s.c == 0xFF ? ST2_BC : ST2_WC));
      return nullptr;
    }
    if (s.h == h && s.n == n) {
      return &s;
    }
  }
  return nullptr;
}

const DecodedSector* find_by_id(const std::vector<DecodedSector>& sectors, std::uint8_t c, std::uint8_t h,
                                std::uint8_t r, std::uint8_t n) {
  for (const auto& s : sectors) {
    if (s.r == r && s.c == c && s.h == h && s.n == n) {
      return &s;
    }
  }
  return nullptr;
}

int locate_sector_index(const std::vector<TrackSector>& sectors, std::uint8_t c, std::uint8_t h, std::uint8_t r,
                        std::uint8_t n, std::uint8_t& st2) {
  for (std::size_t i = 0; i < sectors.size(); ++i) {
    const auto& s = sectors[i];
    if (s.r != r) {
      continue;
    }
    if (s.c != c) {
      st2 = u8(st2 | (s.c == 0xFF ? ST2_BC : ST2_WC));
      return -1;
    }
    if (s.h == h && s.n == n) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

// ST1 when a sector isn't found: a track with no ID mark that this density can read is MA, "cannot detect the ID address
// mark" (the data sheet).
std::uint8_t not_found(bool no_marks) { return no_marks ? ST1_MA : ST1_ND; }

// The command's MF bit picks the density: MFM (the +3's and the CPC's discs) or FM. The other density's
// marks aren't seen, so an FM command on an MFM track finds no address mark, as on the chip.
// `fm_reads` false (an MFM-only data separator): nothing is read in FM.
std::vector<SectorLocation> decode_locations(bool mfm, const MfmTrack& track, WeakBitRng& rng, bool fm_reads = true,
                                             bool nested = false) {
  if (!mfm && !fm_reads) {
    return {};
  }
  return mfm ? mfm_format::decode_sector_locations(track, rng, nested)
             : fm_format::decode_sector_locations(track, rng);
}

std::vector<DecodedSector> decode_all(bool mfm, const MfmTrack& track, WeakBitRng& rng, bool fm_reads = true) {
  if (!mfm && !fm_reads) {
    return {};
  }
  return mfm ? mfm_format::decode_sectors(track, rng) : fm_format::decode_sectors(track, rng);
}

std::vector<TrackSector> track_sectors(bool mfm, const MfmTrack& track, WeakBitRng& rng, bool fm_reads = true) {
  if (mfm) {
    return mfm_format::to_track_sectors(track, rng);
  }
  if (!fm_reads) {
    return {};
  }
  std::vector<TrackSector> out;
  for (auto& d : fm_format::decode_sectors(track, rng)) {
    TrackSector t;
    t.c = d.c;
    t.h = d.h;
    t.r = d.r;
    t.n = d.n;
    t.data = std::move(d.data);
    t.deleted = d.deleted;
    t.id_crc_error = !d.id_crc_ok;
    t.data_crc_error = !d.data_crc_ok;
    out.push_back(std::move(t));
  }
  return out;
}

std::shared_ptr<const MfmTrack> build_track(bool mfm, const std::vector<TrackSector>& sectors) {
  return mfm ? mfm_format::build_standard_track(sectors) : fm_format::build_standard_track(sectors);
}
std::shared_ptr<const MfmTrack> build_track(bool mfm, const std::vector<TrackSector>& sectors, int gap) {
  return mfm ? mfm_format::build_standard_track(sectors, gap) : fm_format::build_standard_track(sectors, gap);
}
// With the widest gap, up to the usual one, that leaves the track within a revolution. (build_fitting_track doesn't
// count the gap at the track's end, and sixteen sectors of 256 bytes come out 32 bytes too long.)
std::shared_ptr<const MfmTrack> build_track_within(bool mfm, const std::vector<TrackSector>& sectors,
                                                   int revolution_cells) {
  if (sectors.empty()) {
    return build_track(mfm, sectors);
  }
  const int cells_per_byte = mfm ? 16 : FmTrackWriter::kCellsPerByte;
  const int bytes_free = (revolution_cells - build_track(mfm, sectors, 0)->cell_count()) / cells_per_byte;
  return build_track(mfm, sectors, std::clamp(bytes_free / static_cast<int>(sectors.size()), 1, mfm ? 78 : 21));
}

// A FORMAT that doesn't fit one revolution. The chip doesn't look at the index hole while it writes a
// data field, so the write runs on round the track over its own start, and after the last sector's gap
// it writes gap bytes until the next index. What is left is the last revolution written: an ID at the
// start is overwritten. Kevin Thacker's suites make their unreadable "formatted unformatted" track this
// way, one N = 7 sector (16K) per track, and on a 6128 READ ID then finds no ID (fdc_read "read id
// (formatted unformatted)").
// `revolution_cells`: 100,000 for a 300 rpm drive in 2 us cells (6,250 MFM bytes, 3,125 FM).
std::shared_ptr<const MfmTrack> wrap_format(bool mfm, std::shared_ptr<const MfmTrack> track, int revolution_cells) {
  const int n = track->cell_count();
  if (n <= revolution_cells) {
    return track;
  }
  const int total = (n + revolution_cells - 1) / revolution_cells * revolution_cells;
  std::shared_ptr<const MfmTrack> gap;
  if (mfm) {
    MfmTrackWriter g;
    g.write_bytes(0x4E, (total - n) / 16 + 1);
    gap = g.build();
  } else {
    FmTrackWriter g;
    g.write_bytes(0xFF, (total - n) / FmTrackWriter::kCellsPerByte + 1);
    gap = g.build();
  }
  std::vector<std::uint8_t> cells(revolution_cells / 8 + 1, 0), weak(revolution_cells / 8 + 1, 0);
  bool any_weak = false;
  for (int i = 0; i < revolution_cells; ++i) {
    const int from = total - revolution_cells + i;
    const bool bit = from < n ? track->cell(from) : gap->cell(from - n);
    const bool w = from < n && track->weak(from);
    const auto at = static_cast<std::size_t>(i >> 3);
    cells[at] = static_cast<std::uint8_t>(cells[at] | (bit ? 1 << (i & 7) : 0));
    weak[at] = static_cast<std::uint8_t>(weak[at] | (w ? 1 << (i & 7) : 0));
    any_weak = any_weak || w;
  }
  return std::make_shared<const MfmTrack>(std::move(cells), revolution_cells,
                                          any_weak ? std::move(weak) : std::vector<std::uint8_t>{});
}

// A rewritten track kept as long as it was: gap bytes follow its last sector.
std::shared_ptr<const MfmTrack> keep_length(std::shared_ptr<const MfmTrack> track, int cell_count) {
  if (track->cell_count() >= cell_count) {
    return track;
  }
  MfmTrackWriter writer;
  for (int i = 0; i + 8 <= track->cell_count(); i += 8) {
    std::uint8_t cells = 0;
    for (int bit = 0; bit < 8; ++bit) {
      cells = static_cast<std::uint8_t>(cells << 1 | (track->cell(i + bit) ? 1 : 0));
    }
    writer.write_raw_cells(std::span(&cells, 1), 8);
  }
  writer.write_bytes(0x4E, (cell_count - writer.cell_count()) / 16);
  return writer.build();
}

// The cells a byte takes: 16 in MFM, 32 in FM (half the data rate on the same cells).
constexpr long long cells_per_byte(bool mfm) { return mfm ? 16 : 32; }

} // namespace

void Upd765::configure_timing(std::int64_t cpu_clock_hz) {
  cpu_hz_ = cpu_clock_hz > 0 ? cpu_clock_hz : 3'546'900;
  recompute_timing();
  for (auto* d : drives) {
    if (d != nullptr) {
      d->configure_timing(cpu_hz_);
    }
  }
}

FluxDisk::Track Upd765::readable_track(FloppyDrive& d) {
  auto track = d.current_track(side_);
  if (track && data_rate_kbps != 0) {
    // two cells a bit
    const auto kbps =
        static_cast<std::int64_t>(track->cell_count()) * cpu_hz_ / (2 * std::max(1, d.cycles_per_revolution())) / 1000;
    if (kbps * 5 < data_rate_kbps * 4 || kbps * 5 > data_rate_kbps * 6) {
      return nullptr;
    }
  }
  return track;
}

void Upd765::recompute_timing() { cycles_per_step_ = std::max(1, static_cast<int>(cpu_hz_ * srt_ms_ / 1000)); }

std::vector<TrackSector>* Upd765::write_list() {
  if (!write_list_ && !write_targets_.empty()) {
    if (auto* d = active_drive()) {
      if (auto t = d->current_track(side_)) {
        auto rng = weak_rng; // only after a state is loaded: the run that saved it drew nothing here
        write_list_ = track_sectors(mf_, *t, rng, fm_reads);
      }
    }
  }
  return write_list_ ? &*write_list_ : nullptr;
}

void Upd765::reset() {
  phase_ = Phase::Idle;
  tc_ = false;
  second_side_ = false;
  if (drq_) {
    drq_ = false;
    if (host != nullptr) {
      host->on_fdc_data_request(false);
    }
  }
  dma_byte_pending_ = false;
  param_count_ = res_ptr_ = res_len_ = exec_ptr_ = 0;
  write_gap_cycles_ = 0;
  exec_byte_ready_ = exec_write_ = format_mode_ = exec_started_ = false;
  exec_idle_cycles_ = 0;
  searching_ = search_then_result_ = post_ = waiting_for_disk_ = false;
  search_cycles_ = search_total_ = search_hlt_ = post_cycles_ = head_loaded_cycles_ = 0;
  write_targets_.clear();
  write_list_.reset();
  for (int i = 0; i < 4; ++i) {
    seek_active_[i] = seek_settling_[i] = seek_int_pending_[i] = false;
    seek_target_[i] = seek_step_timer_[i] = seek_settle_timer_[i] = read_id_index_[i] = recal_pulses_[i] = 0;
    seek_recal_[i] = seek_ec_[i] = seek_nr_[i] = last_step_out_[i] = false;
    last_step_at_[i] = INT64_MIN / 2;
    pcn_[i] = 0;
    polled_ready_[i] = ready_int_pending_[i] = false;
  }
  lower_int();
}

// ---- the clock: drives, overlapped seeks, and the timing of the execution phase ----

void Upd765::clock(int cpu_cycles) {
  // In DMA mode a write byte is followed by a fresh DRQ on the next cycle (a low-high edge for the
  // host's NMI): the chip asks for the next byte then.
  if (dma_byte_pending_ && phase_ == Phase::Execution && exec_write_) {
    dma_byte_pending_ = false;
    exec_byte_ready_ = true;
  }
  // A drive answering to two unit numbers turns once.
  for (std::size_t i = 0; i < 4; ++i) {
    if (drives[i] != nullptr &&
        std::find(drives.begin(), drives.end(), drives[i]) == drives.begin() + static_cast<std::ptrdiff_t>(i)) {
      drives[i]->clock(cpu_cycles);
    }
  }
  clock_seeks(cpu_cycles);
  if (phase_ == Phase::Idle) {
    poll_ready();
  }
  if (cmd_busy_cycles_ > 0) {
    cmd_busy_cycles_ = std::max<std::int64_t>(0, cmd_busy_cycles_ - cpu_cycles);
  }
  if (head_loaded_cycles_ > 0 && head_loaded_cycles_ != INT64_MAX) {
    head_loaded_cycles_ = std::max<std::int64_t>(0, head_loaded_cycles_ - cpu_cycles);
  }
  if (waiting_for_disk_) {
    if (!must_wait_for_disk()) {
      searching_ = false;
      execute();
    }
    update_drq();
    return;
  }
  std::uint8_t next_r = 0;
  if (phase_ == Phase::Execution && post_) {
    post_cycles_ -= cpu_cycles;
    if (post_cycles_ <= 0) {
      post_ = false;
      if (!continue_on_second_side()) {
        enter_result();
      }
    }
  } else if (phase_ == Phase::Execution && searching_) {
    search_cycles_ -= cpu_cycles;
    if (search_cycles_ <= 0) {
      end_search();
    }
  } else if (phase_ == Phase::Execution && !exec_write_ && !exec_byte_ready_) {
    // waiting for the next byte to come off the disc
    stream_cycles_ += cpu_cycles;
    if (stream_cycles_ >= static_cast<std::int64_t>(exec_ptr_ - pace_start_) * byte_cycles_) {
      exec_byte_ready_ = true;
    }
  } else if (phase_ == Phase::Execution && exec_started_ && !exec_write_ && exec_byte_ready_ &&
             at_sector_boundary_not_ready(next_r)) {
    // Between sectors the chip checks the drive first: a host stopped there sees NR, not overrun.
    not_ready(next_r);
  } else if (phase_ == Phase::Execution && !exec_write_ && exec_byte_ready_) {
    // A byte nobody takes: the chip overruns (fdc_time sends READ DATA and never reads).
    stream_cycles_ += cpu_cycles;
    exec_idle_cycles_ += cpu_cycles;
    if (exec_idle_cycles_ > overrun_cycles()) {
      overrun();
    }
  } else if (phase_ == Phase::Execution && exec_write_ && exec_byte_ready_) {
    // A host that stops supplying bytes to a write, format or scan.
    exec_idle_cycles_ += cpu_cycles;
    if (exec_idle_cycles_ > overrun_cycles()) {
      write_overrun();
    }
  } else if (phase_ == Phase::Execution && exec_write_ && write_gap_cycles_ > 0) {
    // Between the sectors of a write: the next byte is asked for when the next data field comes
    // round, and a drive no longer ready ends the command there with NR.
    write_gap_cycles_ -= cpu_cycles;
    if (write_gap_cycles_ <= 0) {
      write_gap_cycles_ = 0;
      if (active_drive() == nullptr || !active_drive()->ready()) {
        commit_written_sectors(exec_ptr_, 0);
        prepare_result_chrn(u8((side_ << 2) | (unit_ & 3) | ST0_IC_ABTERM | ST0_NR), 0, 0, write_cyl_, write_head_,
                            write_next_r_, write_n_, true);
        enter_result();
      } else {
        exec_byte_ready_ = true;
        exec_idle_cycles_ = 0;
      }
    }
  }
  update_drq();
}

void Upd765::end_search() {
  searching_ = false;
  if (search_then_result_) {
    search_then_result_ = false;
    enter_result();
    return;
  }
  // A drive that has gone not-ready by the time the sector arrives ends the command there.
  if (active_drive() == nullptr || !active_drive()->ready()) {
    not_ready(segment_r());
    return;
  }
  pace_start_ = exec_ptr_;
  stream_cycles_ = 0;
  exec_idle_cycles_ = 0;
  exec_byte_ready_ = true;
}

std::uint8_t Upd765::segment_r() const {
  for (std::size_t i = 0; i < seg_end_.size(); ++i) {
    if (exec_ptr_ < seg_end_[i]) {
      return seg_r_[i];
    }
  }
  return result_[5];
}

void Upd765::begin_gap(int cell) {
  auto* d = active_drive();
  const auto track = d != nullptr ? d->current_track(side_) : nullptr;
  exec_byte_ready_ = false;
  searching_ = true;
  search_then_result_ = false;
  search_hlt_ = 0;
  search_cycles_ = search_total_ = track ? cycles_until_cell(track.get(), cell) : 0;
}

void Upd765::not_ready(std::uint8_t r) {
  result_[0] = u8((result_[0] & 0x07) | ST0_IC_ABTERM | ST0_NR);
  result_[1] = 0;
  result_[2] = 0;
  result_[5] = r;
  enter_result();
}

bool Upd765::at_sector_boundary_not_ready(std::uint8_t& next_r) const {
  next_r = 0;
  if (active_drive() != nullptr && active_drive()->ready()) {
    return false;
  }
  for (std::size_t i = 0; i + 1 < seg_end_.size(); ++i) {
    if (seg_end_[i] != exec_ptr_) {
      continue;
    }
    next_r = seg_r_[i + 1];
    return true;
  }
  return false;
}

std::int64_t Upd765::cycles_until_cell(const MfmTrack* track, int cell, std::int64_t after) const {
  auto* d = active_drive();
  if (d == nullptr || track == nullptr || track->cell_count() == 0) {
    return after;
  }
  const std::int64_t rev = d->cycles_per_revolution();
  const std::int64_t target = static_cast<std::int64_t>(cell) * rev / track->cell_count();
  const std::int64_t delta = (target - (d->rotation_cycles() + after)) % rev;
  return after + (delta < 0 ? delta + rev : delta);
}

std::int64_t Upd765::cycles_until_index(std::int64_t after) const {
  auto* d = active_drive();
  if (d == nullptr) {
    return after;
  }
  const std::int64_t rev = d->cycles_per_revolution();
  return after + (rev - ((d->rotation_cycles() + after) % rev));
}

std::int64_t Upd765::cycles_until_second_index(std::int64_t after) const {
  auto* d = active_drive();
  if (d == nullptr) {
    return after;
  }
  const std::int64_t rev = d->cycles_per_revolution();
  return after + (rev - ((d->rotation_cycles() + after) % rev)) + rev;
}

void Upd765::begin_search(std::int64_t cycles, std::int64_t hlt, bool then_result) {
  exec_byte_ready_ = false;
  searching_ = true;
  search_then_result_ = then_result;
  search_cycles_ = search_total_ = cycles;
  search_hlt_ = hlt;
  head_loaded_cycles_ = INT64_MAX; // loaded for the whole command
  phase_ = Phase::Execution;
}

// The CRC of a transfer's last sector still goes by, so the interrupt comes a while after the last byte: the P2000M's
// Disk BASIC gives TC after one and has to be back from its transfer routine by then.
void Upd765::begin_post() {
  exec_byte_ready_ = false;
  post_ = true;
  post_cycles_ = chip_time(154);
}

void Upd765::write_overrun() {
  if (scan_condition_ != ScanCondition::None) {
    scan_st0_ = u8(scan_st0_ | ST0_IC_ABTERM);
    scan_st1_ = u8(scan_st1_ | ST1_OR);
    finish_scan();
    return;
  }
  if (!format_mode_ && !write_targets_.empty() && exec_ptr_ > 0) {
    commit_written_sectors(exec_ptr_, exec_[static_cast<std::size_t>(exec_ptr_ - 1)]);
  }
  result_[0] = u8((result_[0] & 0x07) | ST0_IC_ABTERM);
  result_[1] = ST1_OR;
  result_[2] = 0;
  enter_result();
}

void Upd765::overrun() {
  auto st1 = u8((result_[1] & ~(ST1_EN | ST1_DE)) | ST1_OR);
  auto st2 = u8(result_[2] & ~ST2_DD);
  if (!non_dma_ && !upd72065) {
    // A read in DMA mode with the board's /DACK held through a resistor, as on the 6128, ends Data Error
    // in the data field, not Overrun, with no byte moved (Kevin Thacker's fdc_read "read data (msr bit 5)
    // (dma)": ST0 &40, ST1 &20, ST2 &20, R unchanged). With /DACK tied to +5 V it would be Overrun (the
    // suite's other table; the suites' readme: the CPC+ gives Overrun). The +3 is taken to be wired as the
    // 6128 (not checked against its schematic). Writes in DMA mode keep Overrun: untested. Not modelled:
    // on a CPC every read after DMA mode has been on errors, even once it is off again (the readme; cause
    // unknown).
    st1 = u8((st1 & ~ST1_OR) | ST1_DE);
    st2 = u8(st2 | ST2_DD);
  }
  for (std::size_t i = 0; i < seg_end_.size(); ++i) {
    if (exec_ptr_ >= seg_end_[i]) {
      continue;
    }
    result_[5] = seg_r_[i];
    if ((seg_crc_[i] & kSegmentCrcError) != 0) {
      st1 = u8((st1 & ~ST1_OR) | ST1_DE);
      st2 = u8(st2 | ST2_DD);
    }
    break;
  }
  result_[0] = with_interrupt_code(u8(result_[0] & 0x3F), st1, st2);
  result_[1] = st1;
  result_[2] = st2;
  enter_result();
}

void Upd765::clock_seeks(int cpu_cycles) {
  seek_clock_ += cpu_cycles;
  for (int u = 0; u < 4; ++u) {
    if (!seek_active_[u]) {
      continue;
    }
    if (seek_settling_[u]) {
      seek_settle_timer_[u] += cpu_cycles;
      if (seek_settle_timer_[u] >= settle_cycles(u)) {
        complete_seek(u);
      }
      continue;
    }
    seek_step_timer_[u] += cpu_cycles;
    const int step_cycles = effective_step_cycles(u);
    while (seek_active_[u] && !seek_settling_[u] && seek_step_timer_[u] >= step_cycles) {
      seek_step_timer_[u] -= step_cycles;
      auto* drive = drives[static_cast<std::size_t>(u)];
      bool done = false;
      bool moved = true;
      if (!line_ready(drive)) {
        // The drive dropped ready while stepping: the command ends where the head is (and an
        // unfinished recalibrate reports EC too).
        if (seek_recal_[u] && !seek_nr_[u]) {
          seek_ec_[u] = true;
        }
        seek_nr_[u] = true;
        complete_seek(u);
        break;
      }
      if (seek_recal_[u]) {
        if (drive->track0()) {
          done = true;
          moved = recal_pulses_[u] > 0;
        } else if (recal_pulses_[u] >= 77) {
          done = true;
          seek_ec_[u] = true;
        } else {
          step_drive(u, *drive, false);
          ++recal_pulses_[u];
          done = drive->track0();
        }
      } else if (pcn_[u] == seek_target_[u]) {
        done = true;
        moved = false; // a seek ends with the step that reaches its cylinder, so it was there from the start
      } else {
        const bool outward = pcn_[u] < seek_target_[u];
        step_drive(u, *drive, outward);
        pcn_[u] = u8(pcn_[u] + (outward ? 1 : -1));
        done = pcn_[u] == seek_target_[u];
      }
      if (done) {
        if (settle_cycles(u) <= 0) {
          complete_seek(u);
        } else {
          // settle, carrying the cycles left over past the final step
          seek_settling_[u] = true;
          seek_settle_timer_[u] = seek_step_timer_[u];
          seek_step_timer_[u] = 0;
          if (!moved) { // nothing to settle, but it isn't over before a step's time: programs count on being ready first
            seek_settle_timer_[u] += std::max(0, settle_cycles(u) - step_cycles);
          }
          if (seek_settle_timer_[u] >= settle_cycles(u)) {
            complete_seek(u);
          }
        }
      }
    }
  }
}

// Two unit numbers on one drive pulsing STEP the same way at the same moment move it once.
void Upd765::step_drive(int u, FloppyDrive& drive, bool outward) {
  const std::int64_t at = seek_clock_ - seek_step_timer_[u];
  const std::int64_t window = cpu_hz_ / 1000;
  bool same_pulse = false;
  for (int v = 0; v < 4; ++v) {
    if (v == u || drives[static_cast<std::size_t>(v)] != &drive) {
      continue;
    }
    if (last_step_out_[v] == outward && std::abs(at - last_step_at_[v]) < window) {
      same_pulse = true;
    }
  }
  if (!same_pulse) {
    drive.step(outward);
  }
  last_step_at_[u] = at;
  last_step_out_[u] = outward;
}

// Kevin Thacker's fdc_gen, "motor on (wait), sense int, motor off (wait), sense int": with the drive's
// motor started, Sense Interrupt gives &C0 (and the PCN); stopped, &C8.
void Upd765::poll_ready() {
  bool changed = false;
  for (std::size_t u = 0; u < 4; ++u) {
    const bool ready = ready_all_units || line_ready(drives[u]);
    if (ready != polled_ready_[u]) {
      polled_ready_[u] = ready;
      ready_int_pending_[u] = ready_change_irq;
      changed = true;
    }
  }
  if (ready_changes_share_irq && !changed) {
    return;
  }
  // the line stays up while a change or a seek is unreported (reading a result drops it for that result)
  if (std::find(ready_int_pending_.begin(), ready_int_pending_.end(), true) != ready_int_pending_.end() ||
      std::find(seek_int_pending_.begin(), seek_int_pending_.end(), true) != seek_int_pending_.end()) {
    raise_int();
  }
}

void Upd765::complete_seek(int u) {
  seek_active_[u] = false;
  seek_settling_[u] = false;
  seek_int_pending_[u] = true;
  raise_int();
}

// The step rate is bounded below by the drive's mechanism.
int Upd765::effective_step_cycles(int u) const {
  int cycles = cycles_per_step_;
  const auto* d = drives[static_cast<std::size_t>(u)];
  const int t2t = d != nullptr ? d->track_to_track_ms() : 0;
  if (t2t > 0) {
    cycles = std::max(cycles, static_cast<int>(cpu_hz_ * t2t / 1000));
  }
  return std::max(cycles, 1);
}

int Upd765::settle_cycles(int u) const {
  const auto* d = drives[static_cast<std::size_t>(u)];
  const int ms = d != nullptr ? d->settle_ms() : 0;
  return ms <= 0 ? 0 : static_cast<int>(cpu_hz_ * ms / 1000);
}

// ---- the host's registers ----

std::uint8_t Upd765::read_status() {
  std::uint8_t s = 0;
  switch (phase_) {
  case Phase::Idle:
    // Just after SEEK or RECALIBRATE the chip is still busy for a moment.
    s = cmd_busy_cycles_ > 0 ? MSR_CB : MSR_RQM;
    break;
  case Phase::Command:
    s = MSR_RQM | MSR_CB;
    break;
  case Phase::Execution:
    if (searching_) {
      s = search_total_ - search_cycles_ < search_hlt_ ? MSR_CB : u8(MSR_CB | MSR_EXM);
    } else if (post_) {
      s = post_cycles_ > chip_time(22) ? u8(MSR_CB | MSR_EXM) : MSR_CB;
    } else {
      s = MSR_CB | MSR_EXM;
      if (!exec_write_) {
        s |= MSR_DIO; // FDC -> CPU
      }
      if (exec_byte_ready_) {
        s |= MSR_RQM;
      }
    }
    break;
  case Phase::Result:
    s = MSR_RQM | MSR_CB | MSR_DIO;
    break;
  }
  // In DMA mode (SPECIFY with ND = 0) the bytes go by DRQ and DACK, so the MSR never shows the execution
  // phase (bit 5 is NDM, "non-DMA mode execution") or a byte for the CPU. The CPC and the +3 have no DMA
  // controller, so nothing reaches the CPU and the command ends as a byte not taken in time does (see
  // overrun() for how a read ends).
  if (!non_dma_ && phase_ == Phase::Execution) {
    s = u8(s & ~(MSR_EXM | MSR_RQM | MSR_DIO));
  }
  // A drive's busy bit stays set from its seek until Sense Interrupt reports it.
  for (int i = 0; i < 4; ++i) {
    if (seek_active_[i] || seek_int_pending_[i]) {
      s = u8(s | (MSR_D0B << i));
    }
  }
  return s;
}

std::uint8_t Upd765::read_data() {
  if (phase_ == Phase::Execution) {
    if (exec_write_ || !exec_byte_ready_) {
      return 0xFF; // wrong direction
    }
    const auto b = exec_[static_cast<std::size_t>(exec_ptr_++)];
    exec_started_ = true;
    second_side_ = false;
    exec_idle_cycles_ = 0;
    if (byte_cycles_ > 0) {
      exec_byte_ready_ = false; // the next comes off the disc in its own time
    }
    if (exec_ptr_ >= static_cast<int>(exec_.size())) {
      begin_post(); // the CRC, then the result phase
    } else {
      // Between sectors the chip looks for the next one; a drive no longer ready ends it there.
      for (std::size_t i = 0; i + 1 < seg_end_.size(); ++i) {
        if (seg_end_[i] != exec_ptr_) {
          continue;
        }
        if (active_drive() == nullptr || !active_drive()->ready()) {
          not_ready(seg_r_[i + 1]);
        }
        break;
      }
      if (phase_ == Phase::Execution && byte_cycles_ > 0) {
        for (std::size_t i = 0; i + 1 < pace_end_.size(); ++i) {
          if (pace_end_[i] != exec_ptr_) {
            continue;
          }
          begin_gap(pace_cell_[i + 1]);
          break;
        }
      }
    }
    return b;
  }
  if (phase_ == Phase::Result) {
    if (res_ptr_ == 0) {
      lower_int(); // reading the result acknowledges the interrupt
    }
    const auto b = result_[static_cast<std::size_t>(res_ptr_++)];
    if (res_ptr_ >= res_len_) {
      phase_ = Phase::Idle;
    }
    return b;
  }
  return 0xFF;
}

void Upd765::write_data(std::uint8_t data) {
  switch (phase_) {
  case Phase::Idle:
    begin_command(data);
    break;
  case Phase::Command:
    params_[static_cast<std::size_t>(param_count_++)] = data;
    if (param_count_ >= param_needed_) {
      execute();
    }
    break;
  case Phase::Execution: {
    if (!exec_write_ && exec_byte_ready_) {
      // A write while a read waits takes the byte all the same, which is lost.
      (void)read_data();
      return;
    }
    if (!exec_write_ || !exec_byte_ready_) {
      return; // wrong direction
    }
    exec_[static_cast<std::size_t>(exec_ptr_++)] = data;
    second_side_ = false;
    const auto waited = exec_idle_cycles_;
    exec_idle_cycles_ = 0;
    std::uint8_t next_r = 0;
    if (exec_ptr_ >= static_cast<int>(exec_.size())) {
      finalize_write_exec();
    } else if (!format_mode_ && scan_condition_ == ScanCondition::None && !write_targets_.empty() &&
               write_sector_boundary(exec_ptr_, next_r)) {
      // A sector is done: CRC, gap, the next ID, and the next data field: CRC 2, GPL, then sync
      // 12, ID mark 4, ID 4, CRC 2, GAP2 22, sync 12 and data mark 4, at 32 us a byte.
      exec_byte_ready_ = false;
      write_next_r_ = next_r;
      write_gap_cycles_ = chip_time((2 + write_gpl_ + 62) * 32);
    } else if (paced_writes) {
      exec_byte_ready_ = false;
      write_gap_cycles_ = std::max<std::int64_t>(1, chip_time(32) - waited);
    }
    break;
  }
  case Phase::Result:
    break;
  }
}

std::uint8_t Upd765::dma_read() {
  if (non_dma_ || phase_ != Phase::Execution || exec_write_ || !exec_byte_ready_) {
    return 0xFF;
  }
  const std::uint8_t value = read_data();
  update_drq();
  return value;
}

void Upd765::dma_write(std::uint8_t value) {
  if (non_dma_ || phase_ != Phase::Execution || !exec_write_ || !exec_byte_ready_) {
    return;
  }
  write_data(value);
  if (phase_ == Phase::Execution && exec_write_ && exec_byte_ready_ && write_gap_cycles_ == 0) {
    // the byte was taken: drop DRQ and ask for the next one on the next clock (an edge for NMI)
    exec_byte_ready_ = false;
    dma_byte_pending_ = true;
  }
  update_drq();
}

void Upd765::update_drq() {
  const bool want = !non_dma_ && phase_ == Phase::Execution && !post_ && !searching_ && exec_byte_ready_;
  if (want != drq_) {
    drq_ = want;
    if (host != nullptr) {
      host->on_fdc_data_request(want);
    }
  }
}

// ---- commands ----

void Upd765::begin_command(std::uint8_t cmd) {
  mt_ = (cmd & 0x80) != 0;
  mf_ = (cmd & 0x40) != 0;
  sk_ = (cmd & 0x20) != 0;
  opcode_ = cmd & 0x1F;
  tc_ = false;
  second_side_ = false;
  param_count_ = 0;
  res_ptr_ = 0;
  // A seek's or a ready change's interrupt gives way to a command, and comes back when the chip is idle if it has still
  // not been sensed. (The X68000's ROM sends commands with its interrupts off; an interrupt left over from before would
  // take the command's result for its own.)
  lower_int();
  switch (opcode_) {
  case CmdReadData:
  case CmdReadDeleted:
  case CmdReadDiagnostic:
  case CmdScanEqual:
  case CmdScanLow:
  case CmdScanHigh:
  case CmdWriteData:
  case CmdWriteDeleted:
    param_needed_ = 8;
    break;
  case CmdFormat:
    param_needed_ = 5;
    break;
  case CmdReadId:
  case CmdRecalibrate:
  case CmdSenseDrive:
    param_needed_ = 1;
    break;
  case CmdSpecify:
  case CmdSeek:
    param_needed_ = 2;
    break;
  default:
    param_needed_ = 0;
    break;
  }
  // SEEK, RECALIBRATE and the SENSEs have no MT/MF/SK bits: with any set the byte is invalid.
  if ((cmd & 0xE0) != 0 &&
      (opcode_ == CmdSeek || opcode_ == CmdRecalibrate || opcode_ == CmdSenseDrive || opcode_ == CmdSenseInt)) {
    opcode_ = -1;
    param_needed_ = 0;
  }
  if (upd72065 && cmd >= 0x34 && cmd <= 0x36) {
    if (cmd == 0x36) {
      reset();
    }
    phase_ = Phase::Idle;
    return;
  }
  if (i82077 && begin_82077(cmd)) {
    return;
  }
  phase_ = Phase::Command;
  if (param_needed_ == 0) {
    execute();
  }
}

bool Upd765::begin_82077(std::uint8_t cmd) {
  switch (cmd) {
  case CmdDumpreg:
  case CmdLock:
  case CmdLock | 0x80:
    param_needed_ = 0;
    break;
  case CmdPerpendicular:
    param_needed_ = 1;
    break;
  case CmdConfigure:
    param_needed_ = 3;
    break;
  default:
    return false;
  }
  opcode_ = cmd & 0x1F;
  phase_ = Phase::Command;
  if (param_needed_ == 0) {
    do_82077();
  }
  return true;
}

void Upd765::do_82077() {
  switch (opcode_) {
  case CmdConfigure:
    std::copy_n(params_.begin(), 3, configure_.begin());
    phase_ = Phase::Idle;
    return;
  case CmdPerpendicular:
    // The drives' bits change only with the overwrite bit set.
    perpendicular_ = (params_[0] & 0x80) != 0 ? u8(params_[0] & 0x3F) : u8((perpendicular_ & 0x3C) | (params_[0] & 3));
    phase_ = Phase::Idle;
    return;
  case CmdLock:
    lock_ = mt_;
    result_[0] = lock_ ? 0x10 : 0x00;
    res_len_ = 1;
    break;
  default: // DUMPREG
    for (std::size_t u = 0; u < 4; ++u) {
      result_[u] = u8(pcn_[u]);
    }
    result_[4] = specify_[0];
    result_[5] = specify_[1];
    result_[6] = params_[5]; // the last command's EOT
    result_[7] = u8((lock_ ? 0x80 : 0) | perpendicular_);
    result_[8] = configure_[1];
    result_[9] = configure_[2];
    res_len_ = 10;
    break;
  }
  enter_result_prepared(false);
}

bool Upd765::must_wait_for_disk() const {
  switch (opcode_) {
  case CmdReadId:
  case CmdReadData:
  case CmdReadDeleted:
  case CmdWriteData:
  case CmdWriteDeleted:
  case CmdFormat:
  case CmdReadDiagnostic:
  case CmdScanEqual:
  case CmdScanLow:
  case CmdScanHigh: {
    const FloppyDrive* drive = drives[static_cast<std::size_t>(params_[0] & 3)];
    return waits_for_disk && (drive == nullptr || !drive->ready());
  }
  default:
    return false;
  }
}

void Upd765::execute() {
  waiting_for_disk_ = must_wait_for_disk();
  if (waiting_for_disk_) {
    begin_search(INT64_MAX / 2, 0, false);
    return;
  }
  if (i82077 && (opcode_ == CmdConfigure || opcode_ == CmdPerpendicular)) {
    do_82077();
    return;
  }
  switch (opcode_) {
  case CmdSpecify:
    do_specify();
    break;
  case CmdRecalibrate:
    do_seek(true);
    break;
  case CmdSeek:
    do_seek(false);
    break;
  case CmdSenseInt:
    do_sense_interrupt();
    break;
  case CmdSenseDrive:
    do_sense_drive();
    break;
  case CmdReadId:
    do_read_id();
    break;
  case CmdReadData:
    do_read_data(false);
    break;
  case CmdReadDeleted:
    do_read_data(true);
    break;
  case CmdWriteData:
    do_write_data(false);
    break;
  case CmdWriteDeleted:
    do_write_data(true);
    break;
  case CmdFormat:
    do_format();
    break;
  case CmdReadDiagnostic:
    do_read_track();
    break;
  case CmdScanEqual:
    do_scan(ScanCondition::Equal);
    break;
  case CmdScanLow:
    do_scan(ScanCondition::LowOrEqual);
    break;
  case CmdScanHigh:
    do_scan(ScanCondition::HighOrEqual);
    break;
  case CmdVersion:
    do_version();
    break;
  default:
    do_invalid();
    break;
  }
}

void Upd765::do_specify() {
  // The datasheet's units are for an 8 MHz clock (500 kbit/s). The CPC and the +3 clock the chip at 4 MHz
  // (16 MHz / 4, as MAME has both) for 250 kbit/s, and the MDOS 2 board's WD37C65B runs at 250 kbit/s too,
  // which doubles them: SRT 2-32 ms, HUT 32-512 ms, HLT 4-508 ms. Kevin Thacker's fdc_seek "specify (step
  // rate time)" on a 6128 confirms it: 20 steps at SRT 0 take 655 ms (32 ms each, 15 ms settle).
  const int scale = clock_8mhz ? 1 : 2;
  std::copy_n(params_.begin(), 2, specify_.begin());
  srt_ms_ = (16 - (params_[0] >> 4)) * scale;
  hlt_ms_ = (params_[1] & 0xFE) * scale;
  hut_ms_ = ((params_[0] & 0x0F) == 0 ? 16 : (params_[0] & 0x0F)) * 16 * scale;
  non_dma_ = (params_[1] & 0x01) != 0;
  srt_ms_ = std::max(srt_ms_, 1);
  recompute_timing();
  phase_ = Phase::Idle; // no result
}

void Upd765::do_seek(bool recalibrate) {
  unit_ = params_[0] & 3;
  const int target = recalibrate ? 0 : params_[1];
  // A seek re-issued while that drive is still heading for the same cylinder carries on rather
  // than restarting its timers (a program re-issuing SEEK in a loop must still finish). A new
  // command pulses at once; RECALIBRATE sets PCN to 0 there and then.
  const bool continuing = seek_active_[unit_] && seek_target_[unit_] == target && seek_recal_[unit_] == recalibrate;
  seek_target_[unit_] = target;
  if (!continuing) {
    seek_step_timer_[unit_] = effective_step_cycles(unit_);
    seek_settle_timer_[unit_] = 0;
    seek_settling_[unit_] = false;
    seek_recal_[unit_] = recalibrate;
    recal_pulses_[unit_] = 0;
    seek_ec_[unit_] = false;
    seek_nr_[unit_] = false;
    if (recalibrate) {
      pcn_[unit_] = 0;
    }
  }
  seek_active_[unit_] = true;
  seek_int_pending_[unit_] = false;
  cmd_busy_cycles_ = chip_time(16);
  // A drive that is not ready takes no step: the command ends with NR.
  auto* d = drives[static_cast<std::size_t>(unit_)];
  if (!line_ready(d)) {
    seek_nr_[unit_] = true;
    if (not_ready_seeks_take_time) {
      seek_step_timer_[unit_] = effective_step_cycles(unit_) - static_cast<int>(chip_time(150));
    } else {
      complete_seek(unit_);
    }
  }
  phase_ = Phase::Idle; // completion is timed and reported by Sense Interrupt
}

void Upd765::do_sense_interrupt() {
  int unit = -1;
  for (int i = 0; i < 4; ++i) {
    if (seek_int_pending_[i]) {
      unit = i;
      break;
    }
  }
  int ready_unit = -1;
  for (int i = 0; i < 4 && unit < 0 && ready_unit < 0; ++i) {
    if (ready_int_pending_[i]) {
      ready_unit = i;
    }
  }
  if (ready_unit >= 0) {
    ready_int_pending_[ready_unit] = false;
    result_[0] = u8(ST0_IC_ABTERM | ST0_IC_INVALID | (polled_ready_[ready_unit] ? 0 : ST0_NR) | ready_unit);
    result_[1] = pcn_[ready_unit];
    res_len_ = 2;
  } else if (unit < 0) {
    result_[0] = ST0_IC_INVALID; // nothing pending
    res_len_ = 1;
  } else {
    seek_int_pending_[unit] = false;
    auto st0 = u8(ST0_SE | (unit & 3));
    if (seek_ec_[unit]) {
      st0 = u8(st0 | ST0_EC | ST0_IC_ABTERM); // recalibrate gave up after 77 pulses
    }
    if (seek_nr_[unit]) {
      st0 = u8(st0 | ST0_NR | ST0_IC_ABTERM); // the drive was not ready, or stopped being
    }
    seek_ec_[unit] = seek_nr_[unit] = false;
    result_[0] = st0;
    result_[1] = pcn_[unit];
    res_len_ = 2;
  }
  // Sense Interrupt acknowledges the interrupt; it never raises one of its own (a host that has the FDC's
  // interrupt on INT, as the PCW9512's does, would otherwise be interrupted by the very command it uses to
  // check for one).
  enter_result_prepared(false);
}

void Upd765::do_sense_drive() {
  unit_ = params_[0] & 3;
  side_ = (params_[0] >> 2) & 1;
  auto* d = active_drive();
  auto st3 = u8(unit_ & 3);
  if (side_ != 0) {
    st3 |= ST0_HD;
  }
  if (d == nullptr) {
    st3 |= ST3_FT;
  } else {
    // WP and TS share a pin, wired only to write protect on the CPC and +3.
    if (two_side_high) {
      st3 |= ST3_TS;
    }
    if (d->write_protected()) {
      st3 |= ST3_WP | ST3_TS;
    }
    if (d->track0()) {
      st3 |= ST3_T0;
    }
    if (line_ready(d)) {
      st3 |= ST3_RY;
    }
  }
  result_[0] = st3;
  res_len_ = 1;
  // INT marks the result phase of the commands that move data or read an ID, and only of those (the data sheet's
  // "Interrupt" list): the X68000's ROM polls for this result with its FDC interrupt enabled.
  enter_result_prepared(false);
}

void Upd765::do_read_id() {
  unit_ = params_[0] & 3;
  side_ = (params_[0] >> 2) & 1;
  auto* d = active_drive();
  auto st0 = u8((side_ << 2) | (unit_ & 3));
  if (d == nullptr || !d->ready()) {
    prepare_result_chrn(u8(st0 | ST0_IC_ABTERM | ST0_NR), 0, 0, 0, 0, 0, 0);
    enter_result_prepared();
    return;
  }
  const auto track = readable_track(*d);
  std::vector<SectorLocation> locations;
  if (track) {
    locations = decode_locations(mf_, *track, weak_rng, fm_reads, nested_ids);
  }
  if (locations.empty()) {
    // Ready but no readable address mark: MA, not NR.
    prepare_result_chrn(u8(st0 | ST0_IC_ABTERM), ST1_MA, 0, 0, 0, 0, 0);
    enter_result_prepared();
    return;
  }
  // The C# original decodes the track twice here (sectors, then locations); each decode draws from the
  // weak-bit RNG, so the second is what it reports and both draws are kept for identical replay.
  const auto again = decode_locations(mf_, *track, weak_rng, fm_reads, nested_ids);
  // The next ID to pass under the head, after the wait for it (MSR &10 until then).
  const std::int64_t id_hlt = head_load_cycles();
  std::int64_t best = INT64_MAX;
  const DecodedSector* s = &locations[0].sector;
  for (const auto& loc : again) {
    std::int64_t wait = cycles_until_cell(track.get(), loc.data_start_cell, id_hlt);
    if (wait == id_hlt) {
      wait += d->cycles_per_revolution(); // the one just read has gone by
    }
    if (wait < best) {
      best = wait;
      s = &loc.sector;
    }
  }
  const std::uint8_t st1 = s->id_crc_ok ? 0 : ST1_DE;
  prepare_result_chrn(st0, st1, 0, s->c, s->h, s->r, s->n);
  begin_search(best == INT64_MAX ? id_hlt : best, id_hlt, true);
}

// READ DATA and READ DELETED DATA differ only in which data mark is expected: the other kind sets
// CM, and is skipped with SK, otherwise transferred and the command ends.
void Upd765::do_read_data(bool read_deleted) {
  unit_ = params_[0] & 3;
  side_ = (params_[0] >> 2) & 1;
  const std::uint8_t cyl = params_[1], head = params_[2], sector = params_[3], n = params_[4], eot = params_[5];
  auto* d = active_drive();
  auto st0 = u8((side_ << 2) | (unit_ & 3));
  if (d == nullptr || !d->ready()) {
    prepare_result_chrn(u8(st0 | ST0_IC_ABTERM | ST0_NR), 0, 0, cyl, head, sector, n);
    enter_result_prepared();
    return;
  }
  const auto track = readable_track(*d);
  if (!track) {
    // ready but unformatted here: MA, not NR
    prepare_result_chrn(u8(st0 | ST0_IC_ABTERM), ST1_MA, 0, cyl, head, sector, n);
    enter_result_prepared();
    return;
  }
  const auto locations = decode_locations(mf_, *track, weak_rng, fm_reads, nested_ids);
  std::vector<DecodedSector> sectors;
  sectors.reserve(locations.size());
  for (const auto& loc : locations) {
    sectors.push_back(loc.sector);
  }
  int first_cell = -1;
  std::vector<std::uint8_t> data;
  std::vector<int> seg_end, pace_cell;
  std::vector<std::uint8_t> seg_r, seg_crc;
  std::uint8_t st1 = 0, st2 = 0;
  std::uint8_t cur_r = sector;
  bool skipped = false; // a sector since the last one read
  int bad_id_cell = -1;
  for (;;) {
    const auto* s = locate_sector(sectors, cyl, head, cur_r, n, st2);
    if (s == nullptr) {
      st1 |= not_found(sectors.empty());
      st0 |= ST0_IC_ABTERM;
      break;
    }
    const auto index = static_cast<std::size_t>(s - sectors.data());
    const int cell_here = locations[index].data_start_cell;
    if (!s->id_crc_ok) {
      // A CRC error in the ID ends the command there (the data sheet): DE alone, no data and nothing of its mark.
      st1 |= ST1_DE;
      bad_id_cell = cell_here;
      break;
    }
    const bool mark_mismatch = s->deleted != read_deleted;
    if (mark_mismatch && sk_) {
      // SK: skip a wrong-mark sector without transferring it. CM is set all the same (the data sheet).
      st2 |= ST2_CM;
      skipped = true;
      if (cur_r == eot) {
        st1 |= ST1_EN;
        break;
      }
      ++cur_r;
      continue;
    }
    if (!s->data_crc_ok) {
      st1 |= ST1_DE;
      st2 |= ST2_DD;
    }
    if (mark_mismatch) {
      st2 |= ST2_CM;
    }
    if (first_cell < 0) {
      first_cell = cell_here;
    }
    pace_cell.push_back(cell_here);
    // N = 0: DTL is the data length. Only the first DTL bytes of each 128 go to the host; the chip
    // reads the rest for the CRC without transferring it (datasheet; fdctest3 "read data (all dtl)").
    const std::size_t take =
        n == 0 && params_[7] < s->data.size() ? static_cast<std::size_t>(params_[7]) : s->data.size();
    data.insert(data.end(), s->data.begin(), s->data.begin() + static_cast<std::ptrdiff_t>(take));
    seg_end.push_back(static_cast<int>(data.size()));
    seg_r.push_back(cur_r);
    seg_crc.push_back(u8((s->data_crc_ok ? 0 : kSegmentCrcError) | (skipped ? kSegmentAfterSkip : 0)));
    skipped = false;
    // A CRC error stops on this sector without EN, as does a control mark in READ DATA (a deleted
    // sector). READ DELETED DATA reading a normal sector sets CM but carries on to EOT: Speedlock's 1989
    // disc protection reads its next stage as one READ DELETED DATA over sectors of both kinds (Chase
    // HQ's track 0: C2-C4 normal, C5-C7 deleted, read C2 to C7) and decrypts all of it. Only EOT gives EN.
    if ((st1 & ST1_DE) != 0) {
      break;
    }
    if (mark_mismatch && !read_deleted) {
      // The deleted sector is read, then the command ends: at EOT that is End of Cylinder as usual (Kevin
      // Thacker's fdc_write, "change data mark", on a 6128: ST0 &40, ST1 &80, ST2 &40).
      if (cur_r == eot) {
        st1 |= ST1_EN;
      }
      break;
    }
    if (cur_r == eot) {
      st1 |= ST1_EN;
      break;
    }
    ++cur_r;
  }
  prepare_result_chrn(st0, st1, st2, cyl, head, cur_r, n);
  seg_end_ = seg_end;
  seg_r_ = std::move(seg_r);
  seg_crc_ = std::move(seg_crc);
  pace_end_ = std::move(seg_end);
  pace_cell_ = std::move(pace_cell);
  byte_cycles_ = fixed_high_rate ? cpu_hz_ * cells_per_byte(mf_) / 1'000'000
                                 : d->cycles_per_revolution() * cells_per_byte(mf_) / std::max(1, track->cell_count());
  if (!data.empty()) {
    exec_ = std::move(data);
    exec_ptr_ = 0;
    const auto hlt = head_load_cycles();
    begin_search(cycles_until_cell(track.get(), first_cell, hlt), hlt, false);
  } else if ((st1 & (ST1_ND | ST1_MA)) != 0 && (st2 & (ST2_WC | ST2_BC)) == 0) {
    // Not on the track at all: the chip gives up after the index hole passes twice.
    const auto hlt = head_load_cycles();
    begin_search(cycles_until_second_index(hlt), hlt, true);
  } else if (bad_id_cell >= 0) {
    const auto hlt = head_load_cycles();
    begin_search(cycles_until_cell(track.get(), bad_id_cell, hlt), hlt, true);
  } else {
    enter_result_prepared();
  }
}

// The +3's uPD765A reports &80.
void Upd765::do_version() {
  result_[0] = i82077 ? 0x90 : 0x80;
  res_len_ = 1;
  enter_result_prepared(false);
}

void Upd765::do_write_data(bool deleted) {
  unit_ = params_[0] & 3;
  side_ = (params_[0] >> 2) & 1;
  const std::uint8_t cyl = params_[1], head = params_[2], sector = params_[3], n = params_[4], eot = params_[5];
  auto* d = active_drive();
  auto st0 = u8((side_ << 2) | (unit_ & 3));
  if (d == nullptr || !d->ready()) {
    prepare_result_chrn(u8(st0 | ST0_IC_ABTERM | ST0_NR), 0, 0, cyl, head, sector, n);
    enter_result_prepared();
    return;
  }
  const auto track = readable_track(*d);
  if (!track) {
    prepare_result_chrn(u8(st0 | ST0_IC_ABTERM), ST1_MA, 0, cyl, head, sector, n);
    enter_result_prepared();
    return;
  }
  if (d->write_protected()) {
    prepare_result_chrn(u8(st0 | ST0_IC_ABTERM), ST1_NW, 0, cyl, head, sector, n);
    enter_result_prepared();
    return;
  }
  // Find each target sector's ID as a read would: those before a missing one are still written,
  // and the command ends ND at the missing one (WC/BC when its R matches with another C).
  write_list_ = track_sectors(mf_, *track, weak_rng, fm_reads);
  write_targets_.clear();
  int expected = 0;
  std::uint8_t cur_r = sector;
  std::uint8_t miss_st2 = 0;
  bool missing = false;
  for (;;) {
    const int idx = locate_sector_index(*write_list_, cyl, head, cur_r, n, miss_st2);
    if (idx < 0) {
      missing = true;
      break;
    }
    write_targets_.push_back(idx);
    expected += (*write_list_)[static_cast<std::size_t>(idx)].size_bytes();
    if (cur_r == eot) {
      break;
    }
    ++cur_r;
  }
  if (missing && write_targets_.empty()) {
    prepare_result_chrn(u8(st0 | ST0_IC_ABTERM), not_found(write_list_->empty()), miss_st2, cyl, head, cur_r, n);
    enter_result_prepared();
    return;
  }
  write_deleted_ = deleted;
  write_head_ = head;
  write_cyl_ = cyl;
  write_n_ = n;
  write_gpl_ = params_[6];
  write_gap_cycles_ = 0;
  begin_write_execution(expected, false);
  seg_end_.clear(); // a drive gone not ready during the search reports the prepared R
  // No CM for a write.
  if (missing) {
    prepare_result_chrn(u8(st0 | ST0_IC_ABTERM), ST1_ND, miss_st2, cyl, head, cur_r, n);
  } else {
    prepare_result_chrn(st0, ST1_EN, 0, cyl, head, cur_r, n);
  }
  // The first byte is asked for when the first sector's data field comes round, as for a read: the
  // chip finds its ID first. A host interrupted between the command and its transfer loop is still in
  // time. The locations are decoded with a copy of the weak-bit generator, so weak sectors read later
  // are not disturbed.
  WeakBitRng scratch = weak_rng;
  const auto locations = decode_locations(mf_, *track, scratch, fm_reads);
  if (static_cast<std::size_t>(write_targets_.front()) < locations.size()) {
    const auto hlt = head_load_cycles();
    begin_search(cycles_until_cell(track.get(),
                                   locations[static_cast<std::size_t>(write_targets_.front())].data_start_cell, hlt),
                 hlt, false);
  }
}

void Upd765::do_format() {
  unit_ = params_[0] & 3;
  side_ = (params_[0] >> 2) & 1;
  const std::uint8_t n = params_[1];
  // SC 0 is 256 sectors: the count wraps (Kevin Thacker's fdctest3, "format (all SC)", tested on a 6128:
  // SC 0 takes 1,024 ID bytes). As for any SC, the chip asks for every ID even when the track can't hold
  // them all.
  const int sc = params_[2] == 0 ? 256 : params_[2];
  if (uses_format_gap) {
    write_gpl_ = params_[3];
  }
  format_filler_ = params_[4];
  format_n_ = n;
  auto* d = active_drive();
  const auto st0 = u8((side_ << 2) | (unit_ & 3));
  if (d == nullptr || !d->ready()) {
    prepare_result_chrn(u8(st0 | ST0_IC_ABTERM | ST0_NR), 0, 0, 0, 0, 0, n);
    enter_result_prepared();
    return;
  }
  if (d->write_protected()) {
    prepare_result_chrn(u8(st0 | ST0_IC_ABTERM), ST1_NW, 0, 0, 0, 0, n);
    enter_result_prepared();
    return;
  }
  // The host supplies C H R N per sector during execution. The first isn't asked for until the track
  // starts: the chip waits for the index hole and writes gap 4a, the index mark and gap 1 first. A host
  // interrupted between the command and its transfer loop (the +3 ROM's 50 Hz handler is ~1,500
  // T-states) is still in time; asking at once made Kevin Thacker's +3 suite overrun its test-disc
  // format at track 12, so every later READ ID test met the disc's original sectors.
  begin_write_execution(sc * 4, true);
  prepare_result_chrn(st0, 0, 0, 0, 0, 0, n);
  const auto hlt = head_load_cycles();
  begin_search(cycles_until_index(hlt) + format_preamble_cycles(), hlt, false);
}

void Upd765::begin_write_execution(int expected_bytes, bool format) {
  exec_.assign(static_cast<std::size_t>(expected_bytes), 0);
  exec_ptr_ = 0;
  exec_byte_ready_ = true;
  exec_write_ = true;
  format_mode_ = format;
  phase_ = Phase::Execution;
}

void Upd765::finalize_write_exec() {
  if (scan_condition_ != ScanCondition::None) {
    finalize_scan_sector();
  } else if (format_mode_) {
    finalize_format();
  } else {
    finalize_write();
  }
}

void Upd765::finalize_write() {
  commit_written_sectors(static_cast<int>(exec_.size()), 0);
  begin_post(); // the CRC, then the result phase
}

void Upd765::commit_written_sectors(int bytes, std::uint8_t fill) {
  auto* list = write_list();
  if (list == nullptr) {
    return;
  }
  int offset = 0;
  for (const int idx : write_targets_) {
    if (offset >= bytes) {
      break;
    }
    auto& ts = (*list)[static_cast<std::size_t>(idx)];
    std::vector<std::uint8_t> buf(static_cast<std::size_t>(ts.size_bytes()));
    for (std::size_t i = 0; i < buf.size(); ++i) {
      const int at = offset + static_cast<int>(i);
      buf[i] = at < bytes ? exec_[static_cast<std::size_t>(at)] : fill;
    }
    ts.data = std::move(buf);
    ts.deleted = write_deleted_;
    ts.data_crc_error = false; // a fresh write lays down a good CRC
    ts.weak_copies.clear();    // and makes a weak sector solid
    offset += ts.size_bytes();
  }
  if (auto* d = active_drive()) {
    auto track = uses_format_gap ? build_track_within(mf_, *list, revolution_cells(*d)) : build_track(mf_, *list);
    if (clock_8mhz && mf_ && d->current_track(side_)) {
      track = keep_length(std::move(track), d->current_track(side_)->cell_count());
    }
    d->write_track(side_, std::move(track));
  }
}

bool Upd765::write_sector_boundary(int bytes, std::uint8_t& next_r) {
  next_r = 0;
  auto* list = write_list();
  if (list == nullptr) {
    return false;
  }
  int offset = 0;
  for (std::size_t i = 0; i < write_targets_.size(); ++i) {
    offset += (*list)[static_cast<std::size_t>(write_targets_[i])].size_bytes();
    if (offset == bytes && i + 1 < write_targets_.size()) {
      next_r = (*list)[static_cast<std::size_t>(write_targets_[i + 1])].r;
      return true;
    }
    if (offset > bytes) {
      return false;
    }
  }
  return false;
}

int Upd765::revolution_cells(const FloppyDrive& drive) const {
  return 60'000'000 / std::max(1, drive.profile().rpm) / (clock_8mhz ? 1 : 2);
}

void Upd765::finalize_format() {
  const std::size_t sc = exec_.size() / 4;
  std::vector<TrackSector> list;
  list.reserve(sc);
  std::uint8_t last_c = 0, last_h = 0, last_r = 0, last_n = 0;
  for (std::size_t i = 0; i < sc; ++i) {
    TrackSector s;
    s.c = exec_[i * 4];
    s.h = exec_[i * 4 + 1];
    s.r = exec_[i * 4 + 2];
    s.n = exec_[i * 4 + 3];
    // The data field is the command's N whatever the ID says: an ID claiming more is the classic
    // always-CRC-error sector.
    const int size = 128 << (format_n_ & 7);
    s.data.assign(static_cast<std::size_t>(size), format_filler_);
    s.data_size_override = size;
    last_c = s.c;
    last_h = s.h;
    last_r = s.r;
    last_n = s.n;
    list.push_back(std::move(s));
  }
  if (auto* d = active_drive()) {
    const auto track = uses_format_gap ? build_track(mf_, list, write_gpl_) : build_track(mf_, list);
    d->write_track(side_, wrap_format(mf_, track, revolution_cells(*d)));
  }
  result_[3] = last_c;
  result_[4] = last_h;
  result_[5] = last_r;
  result_[6] = last_n;
  enter_result();
}

void Upd765::do_read_track() {
  unit_ = params_[0] & 3;
  side_ = (params_[0] >> 2) & 1;
  const std::uint8_t cyl = params_[1], head = params_[2], sector = params_[3], n = params_[4], eot = params_[5];
  auto* d = active_drive();
  auto st0 = u8((side_ << 2) | (unit_ & 3));
  if (d == nullptr || !d->ready()) {
    prepare_result_chrn(u8(st0 | ST0_IC_ABTERM | ST0_NR), 0, 0, cyl, head, sector, n);
    enter_result_prepared();
    return;
  }
  const auto track = readable_track(*d);
  std::vector<SectorLocation> locations;
  if (track) {
    locations = decode_locations(mf_, *track, weak_rng, fm_reads);
  }
  if (locations.empty()) {
    // No ID mark by the second index hole: MA.
    prepare_result_chrn(u8(st0 | ST0_IC_ABTERM), ST1_MA, 0, cyl, head, sector, n);
    enter_result_prepared();
    return;
  }
  const int size = 128 << (n & 7);
  MfmTrackReader mfm_reader(*track, weak_rng);
  FmTrackReader fm_reader(*track, weak_rng);
  std::vector<std::uint8_t> data;
  std::vector<int> pace_end, pace_cell;
  std::uint8_t st1 = 0, st2 = 0;
  std::uint8_t last_r = sector;
  int read_count = 0;
  for (const auto& loc : locations) {
    const auto& s = loc.sector;
    // CRC failures are reported but do not stop the read; an ID mismatch is reported, not fatal.
    if (!s.id_crc_ok) {
      st1 |= ST1_DE;
    }
    if (!s.data_crc_ok) {
      st1 |= ST1_DE;
      st2 |= ST2_DD;
    }
    if (s.deleted) {
      st2 |= ST2_CM;
    }
    if (s.c != cyl || s.h != head || s.r != sector || s.n != n) {
      st1 |= ST1_ND;
    }
    int pos = loc.data_start_cell;
    const auto bytes = mf_ ? mfm_reader.read_bytes(pos, size) : fm_reader.read_bytes(pos, size);
    data.insert(data.end(), bytes.begin(), bytes.end());
    pace_end.push_back(static_cast<int>(data.size()));
    pace_cell.push_back(loc.data_start_cell);
    last_r = s.r;
    if (++read_count >= eot) {
      break;
    }
  }
  st1 |= ST1_EN; // EOT, or the sectors ran out first
  prepare_result_chrn(st0, st1, st2, cyl, head, last_r, n);
  seg_end_.clear();
  pace_end_ = std::move(pace_end);
  pace_cell_ = std::move(pace_cell);
  byte_cycles_ = fixed_high_rate ? cpu_hz_ * cells_per_byte(mf_) / 1'000'000
                                 : d->cycles_per_revolution() * cells_per_byte(mf_) / std::max(1, track->cell_count());
  exec_ = std::move(data);
  exec_ptr_ = 0;
  // READ TRACK starts at the index hole, then reads from the first sector's data field.
  const std::int64_t rev = d->cycles_per_revolution();
  const auto hlt = head_load_cycles();
  begin_search(cycles_until_cell(track.get(), 0, hlt) +
                   static_cast<std::int64_t>(locations[0].data_start_cell) * rev / track->cell_count(),
               hlt, false);
}

void Upd765::do_scan(ScanCondition condition) {
  unit_ = params_[0] & 3;
  side_ = (params_[0] >> 2) & 1;
  const std::uint8_t cyl = params_[1], head = params_[2], sector = params_[3], n = params_[4], eot = params_[5];
  std::uint8_t stp = params_[7];
  if (stp == 0) {
    stp = 1;
  }
  auto* d = active_drive();
  auto st0 = u8((side_ << 2) | (unit_ & 3));
  if (d == nullptr || !d->ready()) {
    prepare_result_chrn(u8(st0 | ST0_IC_ABTERM | ST0_NR), 0, 0, cyl, head, sector, n);
    enter_result_prepared();
    return;
  }
  const auto track = readable_track(*d);
  if (!track) {
    prepare_result_chrn(u8(st0 | ST0_IC_ABTERM), ST1_MA, 0, cyl, head, sector, n);
    enter_result_prepared();
    return;
  }
  const auto sectors = decode_all(mf_, *track, weak_rng, fm_reads);
  scan_sectors_.clear();
  scan_index_ = 0;
  scan_st0_ = st0;
  scan_st1_ = 0;
  scan_st2_ = 0;
  scan_c_ = cyl;
  scan_h_ = head;
  scan_n_ = n;
  scan_stp_ = stp;
  // The sectors this scan walks: R, R+STP, ... up to EOT.
  std::uint8_t cur_r = sector;
  for (;;) {
    const auto* s = find_by_id(sectors, cyl, head, cur_r, n);
    if (s == nullptr) {
      scan_st1_ |= ST1_ND;
      break;
    }
    if (!s->id_crc_ok) {
      scan_st1_ |= ST1_DE;
    }
    if (!s->data_crc_ok) {
      scan_st1_ |= ST1_DE;
      scan_st2_ |= ST2_DD;
    }
    // A deleted sector (SK = 0) counts as the last on the cylinder: CM, and the scan stops.
    if (s->deleted) {
      scan_st2_ |= ST2_CM;
      if (!sk_ || cur_r >= eot) {
        break;
      }
      cur_r = u8(cur_r + stp);
      continue;
    }
    scan_sectors_.push_back(s->data);
    scan_r_ = cur_r;
    if (cur_r >= eot) {
      break;
    }
    cur_r = u8(cur_r + stp);
  }
  if (scan_sectors_.empty()) {
    scan_condition_ = ScanCondition::None;
    prepare_result_chrn(scan_st0_, scan_st1_, scan_st2_, cyl, head, cur_r, n, true);
    enter_result_prepared();
    return;
  }
  scan_condition_ = condition;
  scan_r_ = sector;
  begin_write_execution(static_cast<int>(scan_sectors_[0].size()), false);
}

void Upd765::finalize_scan_sector() {
  const auto& disk = scan_sectors_[static_cast<std::size_t>(scan_index_)];
  // The condition must hold for every byte; &FF from the host matches anything.
  bool all_equal = true, all_low = true, all_high = true;
  const std::size_t len = std::min(disk.size(), exec_.size());
  for (std::size_t i = 0; i < len; ++i) {
    const auto dv = disk[i], cv = exec_[i];
    if (cv == 0xFF) {
      continue;
    }
    if (dv != cv) {
      all_equal = false;
    }
    if (dv > cv) {
      all_low = false;
    }
    if (dv < cv) {
      all_high = false;
    }
  }
  bool satisfied = false;
  switch (scan_condition_) {
  case ScanCondition::Equal:
    satisfied = all_equal;
    break;
  case ScanCondition::LowOrEqual:
    satisfied = all_low;
    break;
  case ScanCondition::HighOrEqual:
    satisfied = all_high;
    break;
  case ScanCondition::None:
    break;
  }
  if (satisfied) {
    if (all_equal) {
      scan_st2_ |= ST2_SH; // an exact match reports SH
    }
    finish_scan();
    return;
  }
  if (scan_index_ + 1 >= static_cast<int>(scan_sectors_.size())) {
    scan_st2_ |= ST2_SN; // not met by EOT
    finish_scan();
    return;
  }
  ++scan_index_;
  scan_r_ = u8(scan_r_ + scan_stp_);
  exec_.assign(scan_sectors_[static_cast<std::size_t>(scan_index_)].size(), 0);
  exec_ptr_ = 0;
  exec_byte_ready_ = true;
}

// Scans end normally whether satisfied or not (SN or SH says which).
void Upd765::finish_scan() {
  prepare_result_chrn(scan_st0_, scan_st1_, scan_st2_, scan_c_, scan_h_, scan_r_, scan_n_, true);
  scan_condition_ = ScanCondition::None;
  enter_result();
}

void Upd765::do_invalid() {
  result_[0] = ST0_IC_INVALID;
  res_len_ = 1;
  enter_result_prepared(false);
}

void Upd765::prepare_result_chrn(std::uint8_t st0, std::uint8_t st1, std::uint8_t st2, std::uint8_t c, std::uint8_t h,
                                 std::uint8_t r, std::uint8_t n, bool raw_st0) {
  if (!raw_st0) {
    st0 = with_interrupt_code(st0, st1, st2);
  }
  result_ = {st0, st1, st2, c, h, r, n};
  res_len_ = 7;
}

// ---- TC ----

void Upd765::terminal_count() {
  const bool transfer = opcode_ == CmdReadData || opcode_ == CmdReadDeleted || opcode_ == CmdReadDiagnostic ||
                        opcode_ == CmdWriteData || opcode_ == CmdWriteDeleted;
  if (!transfer) {
    return;
  }
  const bool write = opcode_ == CmdWriteData || opcode_ == CmdWriteDeleted;
  if ((phase_ == Phase::Result && res_ptr_ == 0) || (write && phase_ == Phase::Execution && post_)) {
    if (write && !write_targets_.empty() && exec_ptr_ == static_cast<int>(exec_.size()) && (result_[1] & ST1_ND) != 0) {
      // As for a read below: the last byte was the last wanted, so the chip never looks for the sector that isn't there.
      if (const auto* list = write_list()) {
        result_[1] = u8(result_[1] & ~ST1_ND);
        result_[2] = u8(result_[2] & ~(ST2_WC | ST2_BC));
        result_[5] = (*list)[static_cast<std::size_t>(write_targets_.back())].r;
      }
    }
    if (post_) {
      tc_ = true; // (applied as the result phase begins)
    } else {
      apply_terminal_count();
    }
    return;
  }
  if (phase_ != Phase::Execution) {
    return;
  }
  tc_ = true;
  std::uint8_t control_mark = 0;
  if (!exec_write_ && exec_ptr_ > 0 && (result_[1] & ST1_ND) != 0) {
    // The sector that isn't there is one the chip never gets to: a PC asks for up to EOT and stops with TC.
    result_[1] = u8(result_[1] & ~ST1_ND);
    result_[2] = u8(result_[2] & ~(ST2_WC | ST2_BC));
    if (!seg_r_.empty()) {
      result_[5] = seg_r_.back();
    }
  } else if (!exec_write_ && exec_ptr_ > 0 && (result_[1] & ST1_DE) != 0 && !seg_r_.empty() &&
             result_[5] != seg_r_.back()) {
    // Nor does it get to the damaged ID after the last sector read.
    result_[1] = u8(result_[1] & ~ST1_DE);
    result_[5] = seg_r_.back();
  }
  if (!exec_write_ && sk_ && exec_ptr_ > 0 && !seg_end_.empty()) {
    // With SK, CM tells of the sectors skipped up to the one being read, not of those the chip never gets to.
    result_[2] = u8(result_[2] & ~ST2_CM);
    for (std::size_t i = 0; i < seg_end_.size(); ++i) {
      if ((seg_crc_[i] & kSegmentAfterSkip) != 0) {
        control_mark = ST2_CM;
      }
      if (exec_ptr_ <= seg_end_[i]) {
        result_[5] = seg_r_[i];
        break;
      }
    }
    result_[2] |= control_mark;
  }
  if (second_side_) {
    // The last byte of side 0 was the last wanted: the command ends before anything of side 1 moves.
    searching_ = search_then_result_ = post_ = false;
    result_ = {u8(ST0_HD | (unit_ & 3)), 0, 0, params_[1], params_[2], 1, params_[4]};
    res_len_ = 7;
    tc_ = false;
    enter_result();
    return;
  }
  if (!exec_write_ && !post_ && exec_ptr_ > 0 && exec_ptr_ < static_cast<int>(exec_.size())) {
    // a read stopped part way (in a sector, or in the gap before the next): the sector being read is finished inside
    // the chip, nothing more is transferred
    searching_ = search_then_result_ = false;
    for (std::size_t i = 0; i < seg_end_.size(); ++i) {
      if (exec_ptr_ <= seg_end_[i]) {
        result_[5] = seg_r_[i];
        if (i + 1 < seg_end_.size() && opcode_ == CmdReadData) {
          // The error or the mark that would have ended the read is in a sector it doesn't reach.
          result_[1] = u8(result_[1] & ~ST1_DE);
          result_[2] = u8(result_[2] & ~(ST2_DD | ST2_CM));
        }
        break;
      }
    }
    result_[2] |= control_mark;
    exec_.resize(static_cast<std::size_t>(exec_ptr_));
    begin_post();
  } else if (exec_write_ && exec_ptr_ > 0 && exec_ptr_ < static_cast<int>(exec_.size())) {
    // a write stopped part way (after some whole sectors, in the gap before the next, or in a sector): bytes taken
    // so far are written, the rest of the current sector filled with the last byte, and the command ends normally
    commit_written_sectors(exec_ptr_, exec_[static_cast<std::size_t>(exec_ptr_ - 1)]);
    std::uint8_t last_r = result_[5];
    if (auto* list = write_list()) {
      int offset = 0;
      for (const int idx : write_targets_) {
        const auto& ts = (*list)[static_cast<std::size_t>(idx)];
        if (exec_ptr_ <= offset + ts.size_bytes()) {
          last_r = ts.r;
          break;
        }
        offset += ts.size_bytes();
      }
    }
    result_ = {u8((side_ << 2) | (unit_ & 3) | ST0_IC_ABTERM), ST1_EN, 0, write_cyl_, write_head_, last_r, write_n_};
    res_len_ = 7;
    begin_post(); // the CRC
  }
}

// MT: a read or write that passes EOT on side 0 without TC goes on from sector 1 of side 1, whose IDs carry the other H.
bool Upd765::continue_on_second_side() {
  const bool read = opcode_ == CmdReadData || opcode_ == CmdReadDeleted;
  const bool write = opcode_ == CmdWriteData || opcode_ == CmdWriteDeleted;
  if (!mt_ || side_ != 0 || tc_ || (!read && !write) || result_[1] != ST1_EN ||
      (result_[2] & (sk_ ? ~ST2_CM : 0xFF)) != 0) {
    return false;
  }
  params_[0] |= 0x04;
  params_[2] ^= 1;
  params_[3] = 1;
  exec_started_ = false;
  exec_write_ = false;
  second_side_ = true;
  if (read) {
    do_read_data(opcode_ == CmdReadDeleted);
  } else {
    do_write_data(opcode_ == CmdWriteDeleted);
  }
  return true;
}

// The result of a transfer TC ended: a normal termination where the chip would otherwise have stopped at EOT.
void Upd765::apply_terminal_count() {
  tc_ = false;
  // READ A TRACK doesn't stop at an error, so TC ends it normally with the error's bits set: Sierra's Crossfire (IBM PC)
  // reads its damaged track 6 so, and wants IC = 00.
  const bool whole_track = opcode_ == CmdReadDiagnostic;
  if (res_len_ != 7 || (result_[0] & 0xC0) != ST0_IC_ABTERM ||
      (!whole_track && ((result_[1] & ~ST1_EN) != 0 || (result_[2] & ~ST2_CM) != 0))) {
    return; // (a real error stands)
  }
  const bool at_eot = result_[5] == params_[5];
  result_[0] = u8(result_[0] & 0x3F);
  result_[1] = u8(result_[1] & ~ST1_EN);
  if (at_eot) {
    // With MT the head changes: from side 0 to 1 on the same cylinder, from 1 to 0 on the next.
    if (!mt_ || side_ != 0) {
      result_[3] = u8(result_[3] + 1);
    }
    if (mt_) {
      result_[4] ^= 1;
    }
    result_[5] = 1;
  } else {
    result_[5] = u8(result_[5] + 1);
  }
}

void Upd765::enter_result() {
  if (tc_) {
    apply_terminal_count();
  }
  post_ = false;
  head_loaded_cycles_ = cpu_hz_ * hut_ms_ / 1000;
  write_gap_cycles_ = 0;
  exec_byte_ready_ = exec_write_ = format_mode_ = exec_started_ = false;
  exec_idle_cycles_ = 0;
  res_ptr_ = 0;
  phase_ = Phase::Result;
  raise_int();
}

void Upd765::enter_result_prepared(bool raise) {
  if (tc_) {
    apply_terminal_count();
  }
  res_ptr_ = 0;
  if (res_len_ > 0) {
    phase_ = Phase::Result;
    if (raise) {
      raise_int();
    }
  } else {
    phase_ = Phase::Idle;
  }
}

void Upd765::raise_int() {
  if (int_active_) {
    return;
  }
  int_active_ = true;
  if (host != nullptr) {
    host->on_fdc_interrupt(true);
  }
}

void Upd765::lower_int() {
  if (!int_active_) {
    return;
  }
  int_active_ = false;
  scan_condition_ = ScanCondition::None;
  scan_sectors_.clear();
  scan_index_ = 0;
  if (host != nullptr) {
    host->on_fdc_interrupt(false);
  }
}

void Upd765::sync_state(emu::StateArchive& ar) {
  ar.section("Upd765", 5, [&] {
    if (waits_for_disk) {
      ar.sync("waiting_for_disk", waiting_for_disk_);
    }
    ar.sync("phase", phase_);
    ar.sync("opcode", opcode_);
    ar.sync("mt", mt_);
    ar.sync("mf", mf_);
    ar.sync("sk", sk_);
    ar.sync_array("params", std::span(params_));
    ar.sync("param_count", param_count_);
    ar.sync("param_needed", param_needed_);
    ar.sync_array("result", std::span(result_).first(7));
    ar.sync("res_ptr", res_ptr_);
    ar.sync("res_len", res_len_);
    ar.sync_vector("exec", exec_);
    ar.sync("scan_condition", scan_condition_);
    // The sectors a scan walks are saved too (the C# original leaves them out, so a scan cannot survive a load).
    auto scan_count = static_cast<std::uint32_t>(scan_sectors_.size());
    ar.sync("scan_count", scan_count);
    scan_sectors_.resize(scan_count);
    for (std::uint32_t i = 0; i < scan_count; ++i) {
      ar.sync_vector("scan" + std::to_string(i), scan_sectors_[i]);
    }
    ar.sync("scan_index", scan_index_);
    ar.sync("scan_st0", scan_st0_);
    ar.sync("scan_st1", scan_st1_);
    ar.sync("scan_st2", scan_st2_);
    ar.sync("scan_c", scan_c_);
    ar.sync("scan_h", scan_h_);
    ar.sync("scan_r", scan_r_);
    ar.sync("scan_n", scan_n_);
    ar.sync("scan_stp", scan_stp_);
    ar.sync("exec_ptr", exec_ptr_);
    ar.sync("exec_byte_ready", exec_byte_ready_);
    ar.sync("exec_write", exec_write_);
    ar.sync("format_mode", format_mode_);
    ar.sync("format_n", format_n_);
    ar.sync("format_filler", format_filler_);
    ar.sync("exec_started", exec_started_);
    ar.sync("exec_idle_cycles", exec_idle_cycles_);
    ar.sync("searching", searching_);
    ar.sync("search_then_result", search_then_result_);
    ar.sync("search_cycles", search_cycles_);
    ar.sync("search_total", search_total_);
    ar.sync("search_hlt", search_hlt_);
    ar.sync("head_loaded_cycles", head_loaded_cycles_);
    ar.sync("hut_ms", hut_ms_);
    ar.sync("post", post_);
    ar.sync("byte_cycles", byte_cycles_);
    ar.sync("stream_cycles", stream_cycles_);
    ar.sync("pace_start", pace_start_);
    auto sync_ints = [&](std::string_view name, std::vector<int>& v) {
      auto count = static_cast<std::uint32_t>(v.size());
      ar.sync(std::string(name) + "_count", count);
      v.resize(count);
      if (count > 0) {
        ar.sync_array(name, std::span(v));
      }
    };
    sync_ints("pace_end", pace_end_);
    sync_ints("pace_cell", pace_cell_);
    ar.sync("post_cycles", post_cycles_);
    sync_ints("seg_end", seg_end_);
    ar.sync_vector("seg_r", seg_r_);
    ar.sync_vector("seg_crc", seg_crc_);
    ar.sync("srt_ms", srt_ms_);
    ar.sync("hlt_ms", hlt_ms_);
    ar.sync("non_dma", non_dma_);
    ar.sync_array("seek_active", std::span(seek_active_));
    ar.sync_array("seek_settling", std::span(seek_settling_));
    ar.sync_array("seek_target", std::span(seek_target_));
    ar.sync_array("seek_step_timer", std::span(seek_step_timer_));
    ar.sync_array("seek_settle_timer", std::span(seek_settle_timer_));
    ar.sync_array("seek_int_pending", std::span(seek_int_pending_));
    ar.sync_array("pcn", std::span(pcn_));
    ar.sync_array("read_id_index", std::span(read_id_index_));
    ar.sync_array("seek_recal", std::span(seek_recal_));
    ar.sync_array("recal_pulses", std::span(recal_pulses_));
    ar.sync_array("seek_ec", std::span(seek_ec_));
    ar.sync_array("seek_nr", std::span(seek_nr_));
    ar.sync_array("last_step_at", std::span(last_step_at_));
    ar.sync_array("last_step_out", std::span(last_step_out_));
    ar.sync("seek_clock", seek_clock_);
    if (!ar.is_reading() || ar.section_version() >= 2) {
      ar.sync_array("polled_ready", std::span(polled_ready_));
      ar.sync_array("ready_int_pending", std::span(ready_int_pending_));
    } else {
      // a state from before polling: the lines as they stand, nothing pending
      for (std::size_t u = 0; u < 4; ++u) {
        polled_ready_[u] = ready_all_units || line_ready(drives[u]);
        ready_int_pending_[u] = false;
      }
    }
    ar.sync("write_cyl", write_cyl_);
    ar.sync("write_head", write_head_);
    ar.sync("write_n", write_n_);
    ar.sync("write_gap_cycles", write_gap_cycles_);
    ar.sync("cmd_busy_cycles", cmd_busy_cycles_);
    ar.sync("write_next_r", write_next_r_);
    ar.sync("write_gpl", write_gpl_);
    ar.sync("write_deleted", write_deleted_);
    sync_ints("write_targets", write_targets_);
    ar.sync("unit", unit_);
    ar.sync("side", side_);
    if (ar.is_reading()) {
      // The targets come from the track as it was when the command began, and nothing is written
      // to it before the command ends, so it decodes to the same list again when next wanted.
      write_list_.reset();
    }
    ar.sync("int_active", int_active_);
    if (!ar.is_reading() || ar.section_version() >= 3) {
      ar.sync("tc", tc_);
    } else {
      tc_ = false;
    }
    if (!ar.is_reading() || ar.section_version() >= 4) {
      ar.sync("drq", drq_);
      ar.sync("dma_byte_pending", dma_byte_pending_);
    } else {
      drq_ = false;
      dma_byte_pending_ = false;
    }
    if (!ar.is_reading() || ar.section_version() >= 5) {
      ar.sync("second_side", second_side_);
    } else {
      second_side_ = false;
    }
    if (i82077) {
      ar.sync_array("specify", std::span(specify_));
      ar.sync_array("configure", std::span(configure_));
      ar.sync("perpendicular", perpendicular_);
      ar.sync("lock", lock_);
      ar.sync_array("result_rest", std::span(result_).last(3));
    }
    auto weak_state = weak_rng.state();
    ar.sync("weak_rng", weak_state);
    weak_rng.set_state(weak_state);
  });
  recompute_timing();
}

} // namespace vitrine::devices
