// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Written from the Meritum II's ROM. After power-up the unit sends &05. A command is one byte, which the unit answers
// with a byte that the ROM sends back; then come its parameters, and at the end the unit's status:
//
//   01  the format of a unit's disks (&3185, &31AE): the unit, with &40 for double density, 00, 01, the sectors in a
//       track (10 or 18), 0A, 0C and the tracks (40). No status.
//   02  the state of a drive (&3123): the unit
//   05  read (&30BB): the unit, the track and the sector from 1; then 256 bytes come before the status
//   06  the same without the bytes (&30B7)
//   07  write (&30EA): the same, then 256 bytes go to the unit
//   08  the same with a deleted data mark (&30E6)
//   09  something of a unit that ends with a status (&310F): taken for a restore
//   0D  start CP/M (&3145)
//   0E  after the NMI key (&31F1): the unit answers 06 twice
//
// The statuses are TRSDOS's error numbers: the ROM takes 6, a deleted data mark, as no error where it reads a directory
// (&30B4).

#include "cores/trs80/meritum_disk.h"

#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/floppy/media/mfm_format.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <span>
#include <utility>

namespace vitrine::cores::trs80 {
namespace {

constexpr std::uint8_t kReady = 0x05;
constexpr std::uint8_t kAccepted = 0x06;

constexpr std::uint8_t kSetFormat = 0x01;
constexpr std::uint8_t kDriveState = 0x02;
constexpr std::uint8_t kRead = 0x05;
constexpr std::uint8_t kVerify = 0x06;
constexpr std::uint8_t kWrite = 0x07;
constexpr std::uint8_t kWriteDeleted = 0x08;
constexpr std::uint8_t kRestore = 0x09;
constexpr std::uint8_t kStartCpm = 0x0D;
constexpr std::uint8_t kRestart = 0x0E;
constexpr std::uint8_t kGreeting = 0x16; // and then kAccepted

constexpr std::uint8_t kGood = 0;
constexpr std::uint8_t kReadChecksum = 4;
constexpr std::uint8_t kReadNotFound = 5;
constexpr std::uint8_t kReadDeleted = 6;
constexpr std::uint8_t kNoDisk = 8;
constexpr std::uint8_t kWriteNotFound = 13;
constexpr std::uint8_t kWriteProtected = 15;

constexpr std::uint8_t kDoubleDensity = 0x40;
constexpr std::size_t kSectorBytes = 256;

// Times nobody has measured: a drive of the day's.
constexpr int kStartMs = 100;       // for the unit to be ready after power-up
constexpr int kStepMs = 12;
constexpr int kLatencyMs = 100;     // half a turn
constexpr int kMotorMs = 2000;
constexpr int kBytesPerSecond = 30'000;

std::size_t parameter_count(std::uint8_t command) {
  switch (command) {
  case kSetFormat:
    return 7;
  case kRead:
  case kVerify:
  case kWrite:
  case kWriteDeleted:
    return 3;
  case kDriveState:
  case kRestore:
    return 1;
  default:
    return 0;
  }
}

std::vector<devices::DecodedSector> decode(const devices::MfmTrack& track, bool double_density) {
  devices::WeakBitRng rng{0};
  return double_density ? devices::mfm_format::decode_sectors(track, rng)
                        : devices::fm_format::decode_sectors(track, rng);
}

// The unit counts sectors from 1. The TRS-80's own disks, and the images that don't say, count from 0.
std::optional<std::size_t> find_sector(const std::vector<devices::DecodedSector>& sectors, int number) {
  const bool from_zero = std::ranges::any_of(sectors, [](const auto& sector) { return sector.r == 0; });
  const int wanted = from_zero ? number - 1 : number;
  for (std::size_t index = 0; index < sectors.size(); ++index) {
    if (sectors[index].r == wanted) {
      return index;
    }
  }
  return std::nullopt;
}

} // namespace

MeritumDiskUnit::MeritumDiskUnit(std::int64_t cpu_hz, std::function<devices::FloppyDrive*(int)> drive)
    : cpu_hz_(cpu_hz), drive_(std::move(drive)) {
  reset();
}

void MeritumDiskUnit::reset() {
  step_ = Step::Command;
  command_ = 0;
  parameters_.clear();
  data_.clear();
  double_density_.fill(false);
  stop_motors();
  answer({kReady}, milliseconds(kStartMs));
}

void MeritumDiskUnit::run(int cycles) {
  if (wait_ > 0) {
    wait_ -= cycles;
  }
  if (motor_ > 0) {
    motor_ -= cycles;
    if (motor_ <= 0) {
      stop_motors();
    }
  }
}

void MeritumDiskUnit::stop_motors() {
  motor_ = 0;
  for (int unit = 0; unit < kUnits; ++unit) {
    if (devices::FloppyDrive* drive = drive_(unit)) {
      drive->motor_on = false;
    }
  }
}

void MeritumDiskUnit::answer(std::vector<std::uint8_t> bytes, std::int64_t wait) {
  answer_ = std::move(bytes);
  next_ = 0;
  wait_ = wait;
}

std::uint8_t MeritumDiskUnit::take() {
  if (!has_byte()) {
    return 0xFF;
  }
  wait_ = cpu_hz_ / kBytesPerSecond;
  return answer_[next_++];
}

void MeritumDiskUnit::receive(std::uint8_t value) {
  switch (step_) {
  case Step::Command:
    if (value == kGreeting) {
      command_ = kGreeting;
      return;
    }
    if (command_ == kGreeting && value == kAccepted) {
      command_ = 0;
      return;
    }
    command_ = value;
    if (value == kRestart) {
      answer({kAccepted, kAccepted}, 0);
      return;
    }
    if (parameter_count(value) == 0 && value != kStartCpm) {
      return; // nothing the ROM sends
    }
    answer({kAccepted}, 0);
    step_ = Step::Echo;
    return;
  case Step::Echo:
    parameters_.clear();
    data_.clear();
    step_ = Step::Parameters;
    if (parameter_count(command_) == 0) {
      perform();
    }
    return;
  case Step::Parameters:
    parameters_.push_back(value);
    if (parameters_.size() < parameter_count(command_)) {
      return;
    }
    if (command_ == kWrite || command_ == kWriteDeleted) {
      step_ = Step::Data;
      return;
    }
    perform();
    return;
  case Step::Data:
    data_.push_back(value);
    if (data_.size() == kSectorBytes) {
      perform();
    }
    return;
  }
}

void MeritumDiskUnit::perform() {
  step_ = Step::Command;
  std::int64_t wait = 0;
  switch (command_) {
  case kSetFormat:
    set_format();
    break;
  case kDriveState: {
    // The ROM doubles it: bit 7 would be the carry. Only a drive with a disk in it answers 0.
    constexpr std::uint8_t kNotReady = 0x80;
    const devices::FloppyDrive* drive = drive_(unit());
    answer({drive != nullptr && drive->disk ? kGood : kNotReady}, 0);
    break;
  }
  case kRead:
    read(true);
    break;
  case kVerify:
    read(false);
    break;
  case kWrite:
  case kWriteDeleted:
    write();
    break;
  case kRestore: {
    parameters_.push_back(0); // the track
    const bool there = turn(wait) != nullptr;
    answer({there ? kGood : kNoDisk}, wait);
    break;
  }
  case kStartCpm:
    // How the machine gets its CP/M isn't in the ROM, so the unit has none to give.
    answer({kReadNotFound}, 0);
    break;
  default:
    break;
  }
}

void MeritumDiskUnit::set_format() {
  double_density_[static_cast<std::size_t>(unit())] = (parameters_[0] & kDoubleDensity) != 0;
}

devices::FloppyDrive* MeritumDiskUnit::turn(std::int64_t& wait) {
  devices::FloppyDrive* drive = drive_(unit());
  if (drive == nullptr || !drive->disk) {
    return nullptr;
  }
  stop_motors();
  drive->motor_on = true;
  motor_ = milliseconds(kMotorMs);
  const std::uint64_t before = drive->steps_taken;
  drive->seek_to(parameters_[1]);
  wait = milliseconds(kLatencyMs + kStepMs * static_cast<int>(drive->steps_taken - before));
  return drive;
}

void MeritumDiskUnit::read(bool with_data) {
  std::vector<std::uint8_t> bytes(with_data ? kSectorBytes : 0, 0);
  std::uint8_t status = kNoDisk;
  std::int64_t wait = 0;
  if (const devices::FloppyDrive* drive = turn(wait)) {
    status = kReadNotFound;
    const auto track = drive->current_track(side());
    const auto sectors = track ? decode(*track, double_density_[static_cast<std::size_t>(unit())])
                               : std::vector<devices::DecodedSector>{};
    const auto at = find_sector(sectors, parameters_[2]);
    if (at && sectors[*at].has_data) {
      const auto& sector = sectors[*at];
      std::copy_n(sector.data.begin(), std::min(bytes.size(), sector.data.size()), bytes.begin());
      status = !sector.data_crc_ok ? kReadChecksum : sector.deleted ? kReadDeleted : kGood;
    }
  }
  bytes.push_back(status);
  answer(std::move(bytes), wait);
}

void MeritumDiskUnit::write() {
  std::int64_t wait = 0;
  devices::FloppyDrive* drive = turn(wait);
  if (drive == nullptr) {
    answer({kNoDisk}, 0);
    return;
  }
  if (drive->write_protected()) {
    answer({kWriteProtected}, wait);
    return;
  }
  const bool double_density = double_density_[static_cast<std::size_t>(unit())];
  const auto track = drive->current_track(side());
  auto sectors = track ? decode(*track, double_density) : std::vector<devices::DecodedSector>{};
  const auto at = find_sector(sectors, parameters_[2]);
  if (!at) {
    answer({kWriteNotFound}, wait);
    return;
  }
  sectors[*at].data = data_;
  sectors[*at].has_data = true;
  sectors[*at].data_crc_ok = true;
  sectors[*at].deleted = command_ == kWriteDeleted;

  std::vector<devices::TrackSector> written;
  for (auto& sector : sectors) {
    devices::TrackSector out;
    out.c = sector.c;
    out.h = sector.h;
    out.r = sector.r;
    out.n = sector.n;
    out.data = std::move(sector.data);
    out.no_data = !sector.has_data;
    out.deleted = sector.deleted;
    out.id_crc_error = !sector.id_crc_ok;
    out.data_crc_error = !sector.data_crc_ok;
    written.push_back(std::move(out));
  }
  constexpr int kGap3 = 10; // as the ROM's format says
  drive->write_track(side(), double_density ? devices::mfm_format::build_standard_track(written, kGap3)
                                            : devices::fm_format::build_standard_track(written, kGap3));
  answer({kGood}, wait);
}

void MeritumDiskUnit::sync_state(emu::StateArchive& archive) {
  archive.section("meritum_disk_unit", 1, [&] {
    archive.sync("step", step_);
    archive.sync("command", command_);
    archive.sync_vector("parameters", parameters_);
    archive.sync_vector("data", data_);
    archive.sync_vector("answer", answer_);
    archive.sync("next", next_);
    archive.sync("wait", wait_);
    archive.sync("motor", motor_);
    archive.sync_array("double_density", std::span(double_density_));
  });
}

} // namespace vitrine::cores::trs80
