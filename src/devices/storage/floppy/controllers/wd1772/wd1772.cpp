// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/wd1772/wd1772.h"

#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/floppy/media/fm_format.h"

#include <algorithm>
#include <limits>

namespace vitrine::devices {

namespace {

constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

// Status bits.
constexpr std::uint8_t S_BUSY = 0x01, S_DRQ_IP = 0x02, S_LOST_T0 = 0x04, S_CRC = 0x08, S_RNF_SE = 0x10,
                       S_RT_SU = 0x20, S_WP = 0x40, S_MO = 0x80;

// The CRC after three A1 syncs from the preset &FFFF (the chip presets it on each sync).
constexpr std::uint16_t kCrcAfterSyncs = 0xCDB4;

// The stepping rates (r1 r0), in ms: the 1772's and the 1770's.
constexpr int kStepMs[4] = {6, 12, 2, 3};
constexpr int kStepMs1770[4] = {6, 12, 20, 30};

std::uint16_t crc_of(std::uint8_t mark, const std::uint8_t* bytes, std::size_t count) {
  std::uint16_t crc = crc16::update(kCrcAfterSyncs, mark);
  for (std::size_t i = 0; i < count; ++i) {
    crc = crc16::update(crc, bytes[i]);
  }
  return crc;
}

bool is_id_mark(const std::uint8_t mark) { return mark >= 0xFC; }
bool is_data_mark(const std::uint8_t mark) { return mark >= 0xF8 && mark <= 0xFB; }

// Above this many cells a turn holds a high-density track: 100,000 are double density's, 200,000 high density's.
constexpr int kHighDensityCells = 150'000;

} // namespace

void Wd1772::configure_timing(std::int64_t cpu_clock_hz) {
  cpu_hz_ = cpu_clock_hz > 0 ? cpu_clock_hz : 3'546'900;
  for (auto* d : drives) {
    if (d != nullptr) {
      d->configure_timing(cpu_hz_);
    }
  }
}

bool Wd1772::other_density(const MfmTrack& track) const {
  return high_density_ && *high_density_ != (track.cell_count() > kHighDensityCells);
}

void Wd1772::set_high_density(bool on) {
  if (high_density_ != on) {
    high_density_ = on;
    marks_valid_ = false;
    resume_search(); // it found nothing at the other speed (the Sprinter's BIOS changes it during a Read Address)
  }
}

void Wd1772::select(int drive, int side, bool double_density) {
  const bool another = drive != drive_ || side != side_ || double_density != dden_;
  if (another) {
    marks_valid_ = false;  // another track under the head
  }
  drive_ = drive;
  side_ = side & 1;
  dden_ = double_density;
  if (auto* d = this->drive()) {
    last_rotation_ = d->rotation_cycles();
  }
  if (another) {
    resume_search(); // a drive with no disk had brought it to a halt
  }
}

void Wd1772::resume_search() {
  if (busy_ && wait_ == kNever && spinning() &&
      (phase_ == Phase::Verify || phase_ == Phase::Search || (phase_ == Phase::ReadAddress && buffer_.empty()))) {
    wait_for_next_id();
  }
}

void Wd1772::reset() {
  // MR*: the command register gets &03 (a restore), but the 1772 does not run it; the status is
  // cleared and the motor stops. The track, sector and data registers keep their values.
  busy_ = false;
  phase_ = Phase::Idle;
  wait_ = kNever;
  status_ = 0;
  command_ = 0x03;
  type1_ = true;
  int_on_index_ = false;
  int_sticky_ = false;
  intrq_delay_ = 0;
  set_drq(false);
  set_intrq(false);
  set_motor(false);
  marks_valid_ = false;
  buffer_.clear();
  track_bytes_.clear();
  track_syncs_.clear();
  stream_cells_.clear();
}

// ---- the disk under the head ----

FluxDisk::Track Wd1772::track() const {
  auto* d = drive();
  return d != nullptr ? d->current_track(side_) : nullptr;
}

bool Wd1772::spinning() const {
  auto* d = drive();
  return d != nullptr && d->disk != nullptr && d->motor_on && d->at_speed();
}

int Wd1772::cell_count() const {
  const auto t = track();
  if (t && !((phase_ == Phase::WriteTrack || phase_ == Phase::WriteTrackIndex) && other_density(*t))) {
    return t->cell_count();
  }
  // an unformatted track, or one to be formatted anew
  const auto* d = drive();
  if (fast() && d != nullptr && d->profile().rpm > 0) {
    return 60'000'000 / d->profile().rpm; // a cell a microsecond, for as long as a turn takes
  }
  return fast() ? 200'000 : 100'000;
}

int Wd1772::current_cell() const {
  auto* d = drive();
  if (d == nullptr) {
    return 0;
  }
  const auto n = static_cast<std::int64_t>(cell_count());
  return static_cast<int>(static_cast<std::int64_t>(d->rotation_cycles()) * n / d->cycles_per_revolution());
}

// Cycles until `cell` reaches the head (a whole turn if it is there now), rounded up so the head is
// at or past it when they have gone.
std::int64_t Wd1772::cycles_to_cell(int cell) const {
  auto* d = drive();
  if (d == nullptr || !spinning()) {
    return kNever;
  }
  const auto n = static_cast<std::int64_t>(cell_count());
  auto delta = (static_cast<std::int64_t>(cell) - current_cell()) % n;
  if (delta <= 0) {
    delta += n;
  }
  const auto cpr = static_cast<std::int64_t>(d->cycles_per_revolution());
  return std::max<std::int64_t>(1, (delta * cpr + n - 1) / n);
}

std::int64_t Wd1772::read_data_delay(int size) const {
  const auto media = track();
  const auto* timing = media ? media->field_timing(field_cell_) : nullptr;
  if (timing == nullptr || timing->nanoseconds.size() != static_cast<std::size_t>(size + 1)) {
    return cycles_to_cell(field_cell_ + (buffer_pos_ < size ? buffer_pos_ + 1 : size + 2) * cpb());
  }
  // The angular position gives the start of the field. After that the
  // controller follows the recorded bit rate until the two CRC bytes.
  if (buffer_pos_ == size) {
    return 2 * byte_cycles();
  }
  const auto cycles = [&](int index) { return timing->nanoseconds[index] * cpu_hz_ / 1'000'000'000; };
  const auto delay = std::max<std::int64_t>(1, cycles(buffer_pos_ + 1) - cycles(buffer_pos_));
  return buffer_pos_ == 0 ? cycles_to_cell(field_cell_) + delay : delay;
}

// The chip counts a field's bytes by its own clock. If the drive goes while one passes (Atari's TOS looks at the other
// drive for 26 us, eight times in a second), a byte is spoilt and the command goes on to its end; it neither halts nor
// waits for the disk to come round.
bool Wd1772::drive_gone(std::int64_t& delay) const {
  if (delay <= 4 * byte_cycles()) {
    return false;
  }
  delay = byte_cycles();
  return true;
}

std::int64_t Wd1772::cycles_to_index() const {
  auto* d = drive();
  if (d == nullptr || !spinning()) {
    return kNever;
  }
  return std::max(1, d->cycles_per_revolution() - d->rotation_cycles());
}

// Every address mark on the track, in the order they pass the head from the index.
void Wd1772::scan_marks() {
  marks_.clear();
  marks_valid_ = true;
  const auto t = track();
  if (!t) {
    return;  // nothing recorded: no marks
  }
  if (other_density(*t)) {
    return;  // recorded at the other speed: nothing that this one can read
  }
  // a copy of the weak-bit source: finding the marks must leave the machine's state as it was
  WeakBitRng scan_rng = weak_rng;
  if (!dden_) {
    // FM: a mark is a byte with its clock bits missing; it counts as an MFM mark after its syncs
    FmTrackReader fm(*t, scan_rng);
    int pos = 0;
    int last = -1;
    for (int guard = 0; guard < 1024; ++guard) {
      std::uint8_t mark = 0, clock = 0;
      int start = 0;
      if (!fm.find_address_mark(pos, mark, clock, start) || start <= last) {
        break;
      }
      marks_.push_back({start, pos, 3, mark});
      last = start;
    }
    return;
  }
  MfmTrackReader reader(*t, scan_rng);
  int pos = 0;
  int last = -1;
  for (int guard = 0; guard < 1024; ++guard) {
    std::uint8_t mark = 0;
    int syncs = 0;
    int sync_start = 0;
    if (!reader.find_address_mark(pos, mark, syncs, sync_start) || sync_start <= last) {
      break;  // none, or round to the first again
    }
    marks_.push_back({sync_start, pos, syncs, mark});
    last = sync_start;
  }
}

// The next ID field (after exactly three syncs) whose syncs the head has yet to reach.
int Wd1772::next_id_after(int cell) const {
  const int n = cell_count();
  int best = -1;
  int best_distance = 0;
  for (std::size_t i = 0; i < marks_.size(); ++i) {
    const auto& m = marks_[i];
    if (!is_id_mark(m.mark) || m.syncs != 3) {
      continue;
    }
    int distance = (m.sync_cell - cell) % n;
    if (distance <= 0) {
      distance += n;
    }
    if (best < 0 || distance < best_distance) {
      best = static_cast<int>(i);
      best_distance = distance;
    }
  }
  return best;
}

// The search and verify phases wake when the next ID's last CRC byte has passed; Read Address wakes
// as its first byte passes, to hand the bytes over as they go by.
void Wd1772::wait_for_next_id() {
  if (!marks_valid_) {
    scan_marks();
  }
  pending_id_ = next_id_after(current_cell());
  if (pending_id_ < 0) {
    wait_ = kNever;  // no IDs: the index pulses run the search out
    return;
  }
  const auto& m = marks_[static_cast<std::size_t>(pending_id_)];
  wait_ = cycles_to_cell(phase_ == Phase::ReadAddress ? m.body_cell + cpb() : m.body_cell + 6 * cpb());
}

// ---- lines ----

void Wd1772::set_motor(bool on) {
  motor_ = on;
  if (!on) {
    spun_up_ = false;
  }
  if (is_2797_ || external_motor_) {
    return;  // (the 2797's head load, or an interface's own one-shot: it runs the motors)
  }
  for (auto* d : drives) {
    if (d != nullptr) {
      d->motor_on = on;
    }
  }
}

void Wd1772::set_intrq(bool on) {
  if (intrq_ != on) {
    intrq_ = on;
    if (host != nullptr) {
      host->on_fdc_interrupt(on);
    }
  }
}

void Wd1772::set_drq(bool on) {
  if (drq_ != on) {
    drq_ = on;
    if (host != nullptr) {
      host->on_fdc_data_request(on);
    }
  }
}

// ---- the clock ----

// After a state was loaded: the marks of the ID that it was waiting for.
void Wd1772::restore_marks() {
  marks_lost_ = false;
  scan_marks();
  if (pending_id_ >= static_cast<int>(marks_.size())) { // a state of another disk
    wait_for_next_id();
  }
}

void Wd1772::clock(int cpu_cycles) {
  if (marks_lost_) {
    restore_marks();
  }
  if (intrq_delay_ > 0 && (intrq_delay_ -= cpu_cycles) <= 0) {
    intrq_delay_ = 0;
    set_intrq(true);  // the immediate Force Interrupt's, once the chip has acted on it
  }
  std::int64_t left = cpu_cycles;
  int guard = 0;
  while (left > 0) {
    if (busy_ && wait_ <= 0) {
      wait_ = kNever;
      event();
      if (++guard > 100'000) {
        break;  // (an event that schedules nothing; never expected)
      }
      continue;
    }
    std::int64_t step = left;
    if (busy_ && wait_ != kNever) {
      step = std::min(step, wait_);
    }
    const bool was_spinning = spinning();
    if (was_spinning) {
      step = std::min(step, cycles_to_index());
    }
    const int before = drive() != nullptr ? drive()->rotation_cycles() : 0;
    for (std::size_t i = 0; i < drives.size(); ++i) {
      if (drives[i] != nullptr && (i == 0 || drives[i] != drives[0])) {
        drives[i]->clock(static_cast<int>(step));
      }
    }
    if (busy_ && wait_ != kNever) {
      wait_ -= step;
    }
    left -= step;
    if (was_spinning && drive() != nullptr && drive()->rotation_cycles() < before) {
      on_index();
    } else if (!was_spinning && spinning() && busy_ && wait_ == kNever &&
               (phase_ == Phase::Verify || phase_ == Phase::Search || phase_ == Phase::ReadAddress)) {
      // the disk has come up to speed during a search begun while it was still slow (the motor already on, so no
      // spin-up, but the drive not yet there): the IDs come past the head from now (UNI-DOS's Read Address)
      wait_for_next_id();
    }
  }
}

void Wd1772::on_index() {
  ++index_count_;
  if (int_on_index_) {
    set_intrq(true);
  }
  if (!busy_ && motor_ && ++idle_index_ >= (is_2797_ ? 15 : 9)) {
    set_motor(false);  // nine revolutions with nothing to do (the 2797 unloads its head after 15)
  }
  const int since = index_count_ - phase_index_;
  switch (phase_) {
  case Phase::SpinUp:
    if (since >= 6) {
      spun_up_ = true;
      begin_after_spin_up();
    }
    break;
  case Phase::Verify:
    if (since >= 6) {
      finish(S_RNF_SE);  // Seek Error
    }
    break;
  case Phase::Search:
    if (since >= 6) {
      finish(S_RNF_SE);  // Record Not Found
    }
    break;
  case Phase::ReadAddress:
    if (since >= 6 && buffer_.empty()) {
      finish(S_RNF_SE);  // no ID came round
    }
    break;
  case Phase::ReadTrackIndex:
    begin_read_track();
    break;
  case Phase::ReadTrack:
    finish();
    break;
  case Phase::WriteTrackIndex:
    phase_ = Phase::WriteTrack;
    track_bytes_.clear();
    track_syncs_.clear();
    crc_low_pending_ = false;
    field_cell_ = 0;
    buffer_pos_ = 0;
    write_track_byte();  // the first byte, there since the command
    break;
  case Phase::WriteTrack:
    end_write_track();
    break;
  default: break;
  }
}

void Wd1772::event() {
  switch (phase_) {
  case Phase::Settle:
    if (after_settle_ == 0) {
      begin_verify();
    } else if (after_settle_ == 3) {
      finish();  // a Type I with nothing to do, its commit time over (set_type1_commit_us)
    } else if (after_settle_ == 1) {
      if ((command_ & 0x20) != 0 && drive() != nullptr && drive()->write_protected()) {
        finish(S_WP);
      } else {
        begin_type2_search();
      }
    } else {
      const std::uint8_t op = command_ & 0xF0;
      if (op == 0xC0) {
        begin_read_address();
      } else if (op == 0xE0) {
        phase_ = Phase::ReadTrackIndex;
        wait_ = kNever;
      } else {
        begin_write_track();
      }
    }
    break;
  case Phase::Step:
    if (seek_mode_) {
      step_once();
    } else if ((command_ & 0x04) != 0) {
      after_settle_ = 0;
      phase_ = Phase::Settle;
      wait_ = ms(15);
    } else {
      finish();
    }
    break;
  case Phase::Verify:
  case Phase::Search:
    id_passed();
    break;
  case Phase::ReadAddress: {
    if (buffer_.empty()) {
      // the ID has come round: its six bytes, read as they pass
      const auto& m = marks_[static_cast<std::size_t>(pending_id_)];
      buffer_ = read_field(m.body_cell, 6);
      field_cell_ = m.body_cell;
      buffer_pos_ = 0;
      crc_ = field_crc(m.mark, buffer_.data(), 4);
    }
    if (buffer_pos_ >= 6) {
      // a byte's time after the last one: the CRC checked, the command ends. BUSY stays set while the last byte
      // waits in the data register, as the chip's does: the 1581's DOS reads an ID with a loop that leaves as soon
      // as BUSY drops, so it would lose the sixth byte.
      sector_ = buffer_[0];  // the ID's track, for the program to compare
      const auto read_crc = static_cast<std::uint16_t>((buffer_[4] << 8) | buffer_[5]);
      buffer_.clear();
      finish(read_crc != crc_ ? S_CRC : 0);
      break;
    }
    if (drq_) {
      status_ |= S_LOST_T0;
    }
    data_ = buffer_[static_cast<std::size_t>(buffer_pos_++)];
    set_drq(true);
    wait_ = cycles_to_cell(field_cell_ + (buffer_pos_ + 1) * cpb());
    if (drive_gone(wait_)) {
      buffer_[4] = static_cast<std::uint8_t>(~(crc_ >> 8)); // (the CRC read won't be the right one)
    }
    break;
  }
  case Phase::ReadData: {
    const int size = static_cast<int>(buffer_.size()) - 2;
    if (buffer_pos_ < size) {
      if (drq_) {
        status_ |= S_LOST_T0;  // the last byte wasn't taken: it is lost
      }
      data_ = buffer_[static_cast<std::size_t>(buffer_pos_++)];
      set_drq(true);
      wait_ = read_data_delay(size);
      if (drive_gone(wait_)) {
        buffer_[static_cast<std::size_t>(size)] = static_cast<std::uint8_t>(~(crc_ >> 8));
      }
      break;
    }
    // the CRC has passed the head
    if (is_1771_) {
      // The FD1771 tells the four marks apart, in bits 6 and 5: &FB 00, &FA 01, &F9 10, &F8 11. (Its data sheet has it
      // otherwise; Tim Mann's notes on the TRS-80's disks say what the chip does.)
      const auto kind = 0xFB - read_field(field_cell_ - cpb(), 1)[0];
      status_ |= static_cast<std::uint8_t>(((kind & 1) != 0 ? S_RT_SU : 0) | ((kind & 2) != 0 ? S_WP : 0));
    } else if (deleted_) {
      status_ |= S_RT_SU;
    }
    const auto read_crc = static_cast<std::uint16_t>((buffer_[static_cast<std::size_t>(size)] << 8) |
                                                     buffer_[static_cast<std::size_t>(size) + 1]);
    buffer_.clear();
    if (read_crc != crc_) {
      finish(S_CRC);  // even in a multiple-sector read
    } else if ((command_ & 0x10) != 0) {
      ++sector_;
      begin_type2_search();
    } else {
      finish();
    }
    break;
  }
  case Phase::WriteGap:
    if (drq_) {
      finish(S_LOST_T0);  // the first byte never came: nothing is written
    } else {
      start_write_data();
    }
    break;
  case Phase::WriteData:
    write_data_byte();
    break;
  case Phase::ReadTrack:
    read_track_bytes();
    break;
  case Phase::WriteTrackFirst:
    if (drq_) {
      finish(S_LOST_T0);  // no first byte within three byte times
    } else {
      phase_ = Phase::WriteTrackIndex;
      wait_ = kNever;
    }
    break;
  case Phase::WriteTrack:
    write_track_byte();
    break;
  default: break;
  }
}

void Wd1772::finish(std::uint8_t error_bits) {
  status_ = static_cast<std::uint8_t>(status_ | error_bits);
  busy_ = false;
  phase_ = Phase::Idle;
  wait_ = kNever;
  idle_index_ = 0;
  set_intrq(true);
}

// ---- registers ----

std::uint8_t Wd1772::status() const {
  std::uint8_t s = busy_ ? S_BUSY : 0;
  if (motor_ && !is_2797_ && !external_motor_) {
    s |= S_MO;  // (the 2797's bit 7 is NOT READY: its READY is tied high)
  }
  auto* d = drive();
  if (is_1771_) {
    // The FD1771's READY is the drive's: bit 7 is NOT READY (high with no disk in the selected
    // drive). The TRS-80 Level II ROM's cold start tells its controller from an empty bus by the
    // status (it boots when it is not &FF; seen at &0696), so the interface reads &FF with no disk.
    if (d == nullptr || d->disk == nullptr) {
      s |= S_MO;
    }
  }
  if (type1_) {
    // Type I (and after a Force Interrupt while idle): the lines as they are
    if (d != nullptr && d->write_protected()) {
      s |= S_WP;
    }
    if (is_2797_ ? motor_ : (spun_up_ || force_ready_)) {
      s |= S_RT_SU;  // (the 2797's head loaded)
    }
    s |= status_ & (S_RNF_SE | S_CRC);
    if (d != nullptr && d->track0()) {
      s |= S_LOST_T0;
    }
    if (d != nullptr && d->disk != nullptr && d->index()) {
      s |= S_DRQ_IP;
    }
  } else {
    s |= status_ & (S_WP | S_RT_SU | S_RNF_SE | S_CRC | S_LOST_T0);
    if (drq_) {
      s |= S_DRQ_IP;
    }
  }
  if (ready_from_drive_) {
    // The WD1791's READY line: the selected drive has a disk in it and its motor is up to speed.
    s = drive_ready() ? static_cast<std::uint8_t>(s & ~S_MO) : static_cast<std::uint8_t>(s | S_MO);
  }
  return s;
}

std::uint8_t Wd1772::read(int reg) {
  std::uint8_t value = 0;
  switch (reg & 3) {
  case 0: {
    value = status();
    if (!int_sticky_) {
      set_intrq(false);
    }
    break;
  }
  case 1:
    value = track_;
    break;
  case 2:
    value = sector_;
    break;
  default:
    set_drq(false);
    value = data_;
    break;
  }
  return inverted_bus_ ? static_cast<std::uint8_t>(~value) : value;
}

void Wd1772::write(int reg, std::uint8_t value) {
  if (inverted_bus_) {
    value = static_cast<std::uint8_t>(~value);
  }
  switch (reg & 3) {
  case 0:
    if ((value & 0xF0) == 0xD0) {
      force_interrupt(value);
    } else if (!busy_) {
      command(value);
    }
    break;
  case 1:
    if (!busy_) {
      track_ = value;
    }
    break;
  case 2:
    if (!busy_) {
      sector_ = value;
    }
    break;
  default:
    data_ = value;
    set_drq(false);
    break;
  }
}

// ---- commands ----

void Wd1772::command(std::uint8_t cmd) {
  // Any command but a Force Interrupt ends the "interrupt on every index pulse" condition that Force
  // Interrupt's i2 started; without this a disk's idle index pulses would keep interrupting for ever (a
  // CoCo 3's Disk BASIC ends a read with no Force Interrupt, and its index NMIs would kill the program).
  int_on_index_ = false;
  if (!int_sticky_) {
    set_intrq(false);
  }
  command_ = cmd;
  busy_ = true;
  type1_ = (cmd & 0x80) == 0;
  if (type1_) {
    status_ = static_cast<std::uint8_t>(status_ & ~(S_RNF_SE | S_CRC));
  } else {
    status_ = 0;  // DRQ, Lost Data, RNF, WP, record type and CRC cleared
  }
  set_drq(false);
  idle_index_ = 0;
  buffer_.clear();
  if (is_2797_) {
    if (type1_) {
      if ((cmd & 0x08) != 0) {
        set_motor(true);  // h: the head loads
      } else if ((cmd & 0x04) == 0) {
        set_motor(false);  // neither h nor v: it unloads
      }
    } else {
      set_motor(true);
      if ((cmd & 0xF0) != 0xD0 && !is_1793_ && !is_1771_) {
        select(drive_, (cmd >> 1) & 1, dden_);  // SSO from U (the 1793 has none: the interface picks the side)
      }
      if (is_1771_) {
        select(drive_, side_, false);  // the 1771 is FM only: the interface's select has no density bit
      }
    }
    begin_after_spin_up();
    return;
  }
  if ((cmd & 0x08) == 0 && !motor_) {
    // h = 0 with the motor off: MO on, then six index pulses for the spindle to come up to speed
    set_motor(true);
    phase_ = Phase::SpinUp;
    phase_index_ = index_count_;
    wait_ = kNever;
    return;
  }
  set_motor(true);
  begin_after_spin_up();
}

void Wd1772::begin_after_spin_up() {
  if (type1_) {
    begin_type1();
    return;
  }
  if (needs_ready_ && !drive_ready()) {
    finish();
    return;
  }
  after_settle_ = (command_ & 0x40) == 0 ? 1 : 2;  // Type II or III
  phase_ = Phase::Settle;
  wait_ = (command_ & 0x04) != 0 ? ms(is_2797_ ? 30 : 15) : 0;  // e: 15 ms for the head to settle (the 2797 at
                                                                  // 1 MHz: 30), else at once
}

void Wd1772::force_interrupt(std::uint8_t cmd) {
  if (busy_) {
    if (force_keeps_whole_sector_ && phase_ == Phase::WriteData) {
      const int left = static_cast<int>(buffer_.size()) - data_offset() - buffer_pos_;
      if (left == 1 && !drq_) {
        buffer_.back() = data_;  // still in the data register
      }
      if (left == 0 || (left == 1 && !drq_)) {
        end_write_field();
      }
    }
    // the command stops where it is; the status bits stay as they were
    busy_ = false;
    phase_ = Phase::Idle;
    wait_ = kNever;
    buffer_.clear();
  } else {
    type1_ = true;  // idle: the status shows Type I bits again
    status_ = 0;
  }
  command_ = cmd;
  idle_index_ = 0;
  // Force Interrupt turns MO on (it has no h bit to ask otherwise), and it goes off again after nine
  // idle revolutions like any command's. The datasheet is silent; Fuse's wd_fdc does this for the
  // 1770/1772, and the +D's ROM relies on it: RUN sends &D0 and then waits for index pulses.
  if (!motor_ && !external_motor_) {
    set_motor(true);
  }
  int_on_index_ = (cmd & 0x04) != 0;
  if ((cmd & 0x08) != 0) {
    // raised 32 us on, as the chip's microcode takes the command (b2's figure: on a real Master an NMI
    // from a D8 lands well after the instruction that wrote it, b2's NOP1 test). Then cleared as any
    // INTRQ is, by a status read or a command: the datasheet says only a D0 clears it, but a real
    // Master's DFS runs on after a D8 (NOP1 again), which it couldn't if the NMI line stayed high; b2
    // clears it so too.
    int_sticky_ = false;
    intrq_delay_ = std::max<std::int64_t>(1, cpu_hz_ * 32 / 1'000'000);
  } else {
    int_sticky_ = false;
    intrq_delay_ = 0;
    set_intrq(false);
  }
}

// ---- Type I ----

void Wd1772::begin_type1() {
  const std::uint8_t op = command_ & 0xE0;
  if (op == 0x00) {
    seek_mode_ = true;
    if ((command_ & 0x10) == 0) {
      track_ = 0xFF;  // restore: step out until TR00
      data_ = 0;
    }
    dsr_ = data_;
    steps_ = 0;
    step_once();
    return;
  }
  seek_mode_ = false;
  if (op == 0x40) {
    step_in_ = true;
  } else if (op == 0x60) {
    step_in_ = false;
  }  // 0x20: step, the same way as last time
  auto* d = drive();
  if ((command_ & 0x10) != 0) {
    track_ = static_cast<std::uint8_t>(track_ + (step_in_ ? 1 : -1));
  }
  if (!step_in_ && d != nullptr && d->track0()) {
    if ((command_ & 0x10) != 0) {
      track_ = 0;
    }
  } else if (d != nullptr) {
    d->step(step_in_);
  }
  phase_ = Phase::Step;
  wait_ = ms((is_1770_ || is_2797_ ? kStepMs1770 : kStepMs)[command_ & 3]);
}

// Restore and seek: one step toward the target, or the end.
void Wd1772::step_once() {
  auto* d = drive();
  if (track_ == dsr_) {
    if ((command_ & 0x04) != 0) {
      after_settle_ = 0;
      phase_ = Phase::Settle;
      wait_ = ms(15);
    } else if (steps_ == 0 && type1_commit_us_ > 0) {
      after_settle_ = 3;
      phase_ = Phase::Settle;
      wait_ = std::max<std::int64_t>(1, cpu_hz_ * type1_commit_us_ / 1'000'000);
    } else {
      finish();
    }
    return;
  }
  step_in_ = dsr_ > track_;
  track_ = static_cast<std::uint8_t>(track_ + (step_in_ ? 1 : -1));
  if (!step_in_ && d != nullptr && d->track0()) {
    track_ = 0;  // the head is at track 0: the register follows and the stepping stops
    dsr_ = 0;
    step_once();
    return;
  }
  if (d != nullptr) {
    d->step(step_in_);
  }
  ++steps_;
  phase_ = Phase::Step;
  wait_ = ms((is_1770_ || is_2797_ ? kStepMs1770 : kStepMs)[command_ & 3]);
}

void Wd1772::begin_verify() {
  phase_ = Phase::Verify;
  phase_index_ = index_count_;
  marks_valid_ = false;
  wait_for_next_id();
}

// An ID field's CRC has just passed the head (Verify, Search).
void Wd1772::id_passed() {
  const auto& m = marks_[static_cast<std::size_t>(pending_id_)];
  const std::vector<std::uint8_t> id = read_field(m.body_cell, 6);
  if (id.size() < 6) {
    wait_for_next_id();
    return;
  }
  const bool crc_ok = field_crc(m.mark, id.data(), 4) == static_cast<std::uint16_t>((id[4] << 8) | id[5]);
  if (phase_ == Phase::Verify) {
    if (id[0] == track_) {
      if (crc_ok) {
        status_ = static_cast<std::uint8_t>(status_ & ~S_CRC);
        finish();
        return;
      }
      status_ |= S_CRC;
    }
    wait_for_next_id();
    return;
  }
  // Search: the track and sector registers against the ID (the 1772 compares no side)
  // the 2797 compares no side: MDOS writes 2 in the second side's IDs, and must find them again. The 1793 compares the
  // S flag, when C asks (Type II only)
  const bool side_differs =
      is_1793_ && (command_ & 0xC0) == 0x80 && (command_ & 0x02) != 0 && id[1] != ((command_ >> 3) & 1);
  if (id[0] != track_ || id[2] != sector_ || side_differs) {
    wait_for_next_id();
    return;
  }
  if (!crc_ok) {
    status_ |= S_CRC;
    wait_for_next_id();
    return;
  }
  status_ = static_cast<std::uint8_t>(status_ & ~S_CRC);
  const int id_end = m.body_cell + 6 * cpb();
  if ((command_ & 0x20) != 0) {
    // write: DRQ now, and 22 bytes for the program to give the first one
    set_drq(true);
    phase_ = Phase::WriteGap;
    field_cell_ = id_end + (dden_ ? 22 : 11) * cpb();
    buffer_.assign(static_cast<std::size_t>(sector_size(id[3])), 0);
    wait_ = cycles_to_cell(field_cell_);
    return;
  }
  // read: the data mark must come within 43 bytes of the ID's CRC
  const int n = cell_count();
  int found = -1;
  int best = 0;
  for (std::size_t i = 0; i < marks_.size(); ++i) {
    const auto& dm = marks_[i];
    if (!is_data_mark(dm.mark) || dm.syncs < 3) {
      continue;
    }
    int distance = (dm.sync_cell - id_end) % n;
    if (distance < 0) {
      distance += n;
    }
    if (distance <= (dden_ ? 43 : 30) * cpb() && (found < 0 || distance < best)) {
      found = static_cast<int>(i);
      best = distance;
    }
  }
  if (found < 0) {
    wait_for_next_id();  // no data field in time: the ID is searched for again
    return;
  }
  const auto size = sector_size(id[3]);
  const auto& dm = marks_[static_cast<std::size_t>(found)];
  buffer_ = read_field(dm.body_cell, size + 2);
  deleted_ = dm.mark <= 0xF9;
  crc_ = field_crc(dm.mark, buffer_.data(), static_cast<std::size_t>(size));
  field_cell_ = dm.body_cell;
  buffer_pos_ = 0;
  phase_ = Phase::ReadData;
  wait_ = read_data_delay(size);
}

// ---- Type II ----

void Wd1772::begin_type2_search() {
  phase_ = Phase::Search;
  phase_index_ = index_count_;
  marks_valid_ = false;
  wait_for_next_id();
}

// The first byte is in: 12 zeroes, the syncs and the mark go down, and the data follows a byte at a
// time, each taken from the data register as the one before it starts.
void Wd1772::start_write_data() {
  const auto size = buffer_.size();
  std::vector<std::uint8_t> field(dden_ ? 12 : 6, 0x00);
  if (dden_) {
    field.insert(field.end(), {0xA1, 0xA1, 0xA1});
  }
  // a0: a deleted data mark; the FD1771 has a1 too, and writes any of the four
  field.push_back(static_cast<std::uint8_t>(is_1771_ ? 0xFB - (command_ & 0x03) : (command_ & 0x01) != 0 ? 0xF8 : 0xFB));
  field.resize(field.size() + size, 0x00);
  field[static_cast<std::size_t>(data_offset())] = data_;
  buffer_ = std::move(field);
  buffer_pos_ = 1;  // the next data byte to take
  phase_ = Phase::WriteData;
  if (size > 1) {
    set_drq(true);
  }
  wait_ = cycles_to_cell(field_cell_ + (data_offset() + buffer_pos_) * cpb());
}

void Wd1772::write_data_byte() {
  const int off = data_offset();
  const int size = static_cast<int>(buffer_.size()) - off;
  if (buffer_pos_ < size) {
    if (drq_) {
      status_ |= S_LOST_T0;  // not given in time: a zero goes down and the write goes on
      buffer_[static_cast<std::size_t>(off + buffer_pos_)] = 0x00;
    } else {
      buffer_[static_cast<std::size_t>(off + buffer_pos_)] = data_;
    }
    ++buffer_pos_;
    if (buffer_pos_ < size) {
      set_drq(true);
      wait_ = cycles_to_cell(field_cell_ + (off + buffer_pos_) * cpb());
    } else {
      // the CRC and a byte of FF follow the data
      wait_ = cycles_to_cell(field_cell_ + (off + size + 3) * cpb());
    }
    (void)drive_gone(wait_);
    return;
  }
  end_write_field();
  if ((command_ & 0x10) != 0) {
    ++sector_;
    begin_type2_search();
  } else {
    finish();
  }
}

// All the data is in the buffer: its CRC and a byte of FF, and the field goes onto the track.
void Wd1772::end_write_field() {
  const int off = data_offset();
  const auto size = buffer_.size() - static_cast<std::size_t>(off);
  const auto crc = field_crc(buffer_[static_cast<std::size_t>(off - 1)], buffer_.data() + off, size);
  buffer_.push_back(static_cast<std::uint8_t>(crc >> 8));
  buffer_.push_back(static_cast<std::uint8_t>(crc));
  buffer_.push_back(0xFF);
  commit_write(field_cell_, buffer_, dden_ ? 3 : 1, dden_ ? 12 : 6);
  buffer_.clear();
}

// Lays `bytes` into the track's cells from `start_cell` (the A1 syncs at `sync_at`), over what was
// there, as the write gate does.
void Wd1772::commit_write(int start_cell, const std::vector<std::uint8_t>& bytes, int sync_count, int sync_at) {
  auto* d = drive();
  const auto t = track();
  if (d == nullptr || !t) {
    return;
  }
  std::shared_ptr<const MfmTrack> written;
  if (dden_) {
    MfmTrackWriter writer;
    for (int i = 0; i < static_cast<int>(bytes.size()); ++i) {
      if (i >= sync_at && i < sync_at + sync_count) {
        writer.write_sync_a1();
      } else {
        writer.write_byte(bytes[static_cast<std::size_t>(i)]);
      }
    }
    written = writer.build();
  } else {
    // FM: the mark (at sync_at) with its clock bits missing
    FmTrackWriter writer;
    for (int i = 0; i < static_cast<int>(bytes.size()); ++i) {
      writer.write_byte(bytes[static_cast<std::size_t>(i)], i == sync_at ? FmTrackWriter::kMarkClock : 0xFF);
    }
    written = writer.build();
  }
  const int n = t->cell_count();
  std::vector<std::uint8_t> cells = t->packed_cells();
  std::vector<std::uint8_t> weak = t->weak_mask();
  for (int k = 0; k < written->cell_count() && k < n; ++k) {
    const int c = (start_cell + k) % n;
    const auto bit = static_cast<std::uint8_t>(1 << (c & 7));
    auto& byte = cells[static_cast<std::size_t>(c >> 3)];
    byte = written->cell(k) ? static_cast<std::uint8_t>(byte | bit) : static_cast<std::uint8_t>(byte & ~bit);
    if (!weak.empty()) {
      weak[static_cast<std::size_t>(c >> 3)] = static_cast<std::uint8_t>(weak[static_cast<std::size_t>(c >> 3)] & ~bit);
    }
  }
  d->write_track(side_, std::make_shared<const MfmTrack>(std::move(cells), n, std::move(weak)));
  marks_valid_ = false;
}

// ---- Type III ----

void Wd1772::begin_read_address() {
  phase_ = Phase::ReadAddress;
  phase_index_ = index_count_;
  buffer_.clear();
  marks_valid_ = false;
  wait_for_next_id();
}

// At the index pulse: the track's bytes, each ending where the next begins, re-synchronised on every
// A1 or C2 sync as the chip's address mark detector does.
void Wd1772::begin_read_track() {
  phase_ = Phase::ReadTrack;
  buffer_.clear();
  stream_cells_.clear();
  buffer_pos_ = 0;
  const auto t = track();
  if (!t) {
    wait_ = kNever;  // nothing to read: the next index pulse ends it
    return;
  }
  const int n = t->cell_count();
  if (!dden_) {
    // FM: a byte every 32 cells, re-synchronised on every mark
    FmTrackReader fm(*t, weak_rng);
    int pos = 0;
    while (pos + 32 <= n) {
      for (int k = 1; k < 32 && pos + k + 32 <= n; ++k) {
        const auto c = fm.clock_at(pos + k);
        if (c == FmTrackWriter::kMarkClock || c == FmTrackWriter::kIndexClock) {
          pos += k;
          break;
        }
      }
      buffer_.push_back(fm.data_at(pos));
      pos += 32;
      stream_cells_.push_back(pos);
    }
    wait_ = stream_cells_.empty() ? kNever : cycles_to_cell(stream_cells_.front());
    return;
  }
  MfmTrackReader reader(*t, weak_rng);
  int pos = 0;
  bool mark = false; // the last byte was a sync
  while (pos + 16 <= n) {
    // A sync starting within this byte's cells moves the byte boundary to it. An A1 and the 4E after it have a C2's
    // cells across them: the 2797 can't take that for one, as the NABU's CP/M reads the bytes after two A1s.
    for (int k = 1; k < 16 && pos + k + 16 <= n; ++k) {
      const auto w = t->window16(pos + k);
      const bool across_mark = is_2797_ && mark && w == MfmTrackWriter::kSyncC2;
      if ((w == MfmTrackWriter::kSyncA1 || w == MfmTrackWriter::kSyncC2) && !across_mark) {
        pos += k;
        break;
      }
    }
    const auto cells = t->window16(pos);
    mark = cells == MfmTrackWriter::kSyncA1 || cells == MfmTrackWriter::kSyncC2;
    buffer_.push_back(reader.read_byte_at(pos));
    pos += 16;
    stream_cells_.push_back(pos);
  }
  wait_ = stream_cells_.empty() ? kNever : cycles_to_cell(stream_cells_.front());
}

void Wd1772::read_track_bytes() {
  if (buffer_pos_ >= static_cast<int>(buffer_.size())) {
    wait_ = kNever;
    return;
  }
  if (drq_) {
    status_ |= S_LOST_T0;
  }
  data_ = buffer_[static_cast<std::size_t>(buffer_pos_++)];
  set_drq(true);
  wait_ = buffer_pos_ < static_cast<int>(stream_cells_.size())
              ? cycles_to_cell(stream_cells_[static_cast<std::size_t>(buffer_pos_)])
              : kNever;
}

void Wd1772::begin_write_track() {
  if (drive() != nullptr && drive()->write_protected()) {
    finish(S_WP);
    return;
  }
  set_drq(true);  // at once, for the first byte
  phase_ = Phase::WriteTrackFirst;
  wait_ = 3 * byte_cycles();
}

// One byte slot of a track being written, from the index pulse: the data register's byte (a zero
// and Lost Data if none came), with F5-F7 turned into syncs and CRC bytes.
void Wd1772::write_track_byte() {
  if (crc_low_pending_) {
    // an F7's second CRC byte: no byte is taken from the data register for it
    crc_low_pending_ = false;
    track_bytes_.push_back(static_cast<std::uint8_t>(crc_));
    track_syncs_.push_back(0);
  } else {
    std::uint8_t b = data_;
    if (drq_) {
      status_ |= S_LOST_T0;  // nothing given for this slot: a zero
      b = 0x00;
    }
    if (!dden_ && (b == 0xF7 || (b >= 0xF8 && b <= 0xFE && b != 0xFD))) {
      // FM: F7 the CRC; F8-FB and FE marks with the clock &C7, FC the index mark with &D7, the CRC preset
      if (b == 0xF7) {
        track_bytes_.push_back(static_cast<std::uint8_t>(crc_ >> 8));
        track_syncs_.push_back(0);
        crc_low_pending_ = true;
      } else {
        track_bytes_.push_back(b);
        track_syncs_.push_back(b == 0xFC ? 4 : 3);
        crc_ = crc16::update(crc16::kInit, b);
      }
    } else if (dden_ && b == 0xF5) {
      track_bytes_.push_back(0xA1);
      track_syncs_.push_back(1);
      crc_ = kCrcAfterSyncs;
    } else if (dden_ && b == 0xF6) {
      track_bytes_.push_back(0xC2);
      track_syncs_.push_back(2);
    } else if (dden_ && b == 0xF7) {
      track_bytes_.push_back(static_cast<std::uint8_t>(crc_ >> 8));
      track_syncs_.push_back(0);
      crc_low_pending_ = true;  // the second CRC byte takes the next slot
    } else {
      track_bytes_.push_back(b);
      track_syncs_.push_back(0);
      crc_ = crc16::update(crc_, b);
    }
    set_drq(true);  // the data register has gone to the shift register: the next byte, please
  }
  field_cell_ += cpb();
  wait_ = cycles_to_cell(field_cell_);
}

void Wd1772::end_write_track() {
  auto* d = drive();
  if (d != nullptr && d->disk != nullptr && !dden_) {
    FmTrackWriter writer;
    for (std::size_t i = 0; i < track_bytes_.size(); ++i) {
      const auto clock = track_syncs_[i] == 3 ? FmTrackWriter::kMarkClock
                         : track_syncs_[i] == 4 ? FmTrackWriter::kIndexClock
                                                : std::uint8_t{0xFF};
      writer.write_byte(track_bytes_[i], clock);
    }
    d->write_track(side_, writer.build());
  } else if (d != nullptr && d->disk != nullptr) {
    MfmTrackWriter writer;
    for (std::size_t i = 0; i < track_bytes_.size(); ++i) {
      if (track_syncs_[i] == 1) {
        writer.write_sync_a1();
      } else if (track_syncs_[i] == 2) {
        writer.write_sync_c2();
      } else {
        writer.write_byte(track_bytes_[i]);
      }
    }
    d->write_track(side_, writer.build());
  }
  track_bytes_.clear();
  track_syncs_.clear();
  marks_valid_ = false;
  finish();
}

// ---- density ----

std::vector<std::uint8_t> Wd1772::read_field(int cell, int count) {
  const auto t = track();
  if (!t) {
    return {};
  }
  int pos = cell;
  if (dden_) {
    MfmTrackReader reader(*t, weak_rng);
    return reader.read_bytes(pos, count);
  }
  FmTrackReader reader(*t, weak_rng);
  return reader.read_bytes(pos, count);
}

std::uint16_t Wd1772::field_crc(std::uint8_t mark, const std::uint8_t* bytes, std::size_t count) const {
  return dden_ ? crc_of(mark, bytes, count) : fm_format::crc(mark, bytes, count);
}

// ---- state ----

void Wd1772::sync_state(emu::StateArchive& ar) {
  ar.section("Wd1772", 3, [&] {
    ar.sync("status", status_);
    ar.sync("command", command_);
    ar.sync("track", track_);
    ar.sync("sector", sector_);
    ar.sync("data", data_);
    ar.sync("dsr", dsr_);
    ar.sync("type1", type1_);
    ar.sync("busy", busy_);
    ar.sync("intrq", intrq_);
    ar.sync("drq", drq_);
    ar.sync("motor", motor_);
    ar.sync("spun_up", spun_up_);
    ar.sync("step_in", step_in_);
    ar.sync("int_on_index", int_on_index_);
    ar.sync("int_sticky", int_sticky_);
    ar.sync("intrq_delay", intrq_delay_);
    ar.sync("drive", drive_);
    ar.sync("side", side_);
    ar.sync("dden", dden_);
    int phase = static_cast<int>(phase_);
    ar.sync("phase", phase);
    phase_ = static_cast<Phase>(phase);
    ar.sync("wait", wait_);
    ar.sync("index_count", index_count_);
    ar.sync("phase_index", phase_index_);
    ar.sync("idle_index", idle_index_);
    ar.sync("steps", steps_);
    ar.sync("seek_mode", seek_mode_);
    ar.sync("after_settle", after_settle_);
    ar.sync("crc_low_pending", crc_low_pending_);
    ar.sync("pending_id", pending_id_);
    ar.sync_vector("buffer", buffer_);
    ar.sync("buffer_pos", buffer_pos_);
    ar.sync("field_cell", field_cell_);
    ar.sync("crc", crc_);
    ar.sync("deleted", deleted_);
    ar.sync("sync_at", sync_at_);
    ar.sync_vector("track_bytes", track_bytes_);
    ar.sync_vector("track_syncs", track_syncs_);
    auto count = static_cast<std::uint32_t>(stream_cells_.size());
    ar.sync("stream_count", count);
    stream_cells_.resize(count);
    for (auto& c : stream_cells_) {
      ar.sync("stream_cell", c);
    }
    auto weak = weak_rng.state();
    ar.sync("weak_rng", weak);
    weak_rng.set_state(weak);
    if (ar.section_version() >= 3) {
      // Whether the machine has said anything of the density yet can change during a run, so the state says that too.
      bool told = high_density_.has_value();
      bool high = high_density_.value_or(false);
      ar.sync("density_told", told);
      ar.sync("high_density", high);
      high_density_ = told ? std::optional(high) : std::nullopt;
    } else if (high_density_) {
      ar.sync("high_density", *high_density_);
    }
    if (ar.is_reading()) {
      // The marks are found again on the track as it is (the same disk, the same writes), but not yet: most machines
      // restore the drives after this chip, and until then another track is under the head.
      marks_valid_ = false;
      marks_lost_ = pending_id_ >= 0;
    }
  });
}

} // namespace vitrine::devices
