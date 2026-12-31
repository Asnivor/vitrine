// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/cdblock/{cdblock.cpp,cdblock_partition_manager.cpp},
//   include/ymir/hw/cdblock/
//   Mednafen (beetle-saturn-libretro) @ 863e8760cc mednafen/ss/cdb.c (how long the drive takes to another place)
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/storage/optical/saturn_cd/saturn_cd.h"

#include <algorithm>
#include <limits>

namespace vitrine::devices::optical {
namespace {

constexpr std::int64_t kCommandTime = 50 * 3;
constexpr unsigned kWhereTo = 0x31, kResetSelectors = 0x48; // two commands
constexpr std::int64_t kIdlePeriod = SaturnCd::kClockHz / 60, kSectorPeriod = SaturnCd::kClockHz / 75;
constexpr std::uint8_t kBusyTicks = 3;
constexpr std::size_t kSamples = 588;
constexpr std::uint32_t kForm2Bytes = 2324;

constexpr std::uint8_t high(std::uint16_t value) { return static_cast<std::uint8_t>(value >> 8); }
constexpr std::uint8_t low(std::uint16_t value) { return static_cast<std::uint8_t>(value); }
constexpr std::uint32_t long_of(std::uint16_t upper, std::uint16_t lower) { return (upper & 0xFFU) << 16 | lower; }

// How long the drive takes until the first sector of another place: to answer, to move and find its way, and longer the
// further it is. Games count on it: Batman Forever unpacks a file while the next one comes over it.
std::int64_t seek_time(std::int64_t way) {
  constexpr std::int64_t kUnit = 44'100 * 256, kSector = kUnit / 150; // the CD block's own clock
  constexpr std::int64_t kAnswer = 256'000, kSettle = 12 * kSector;
  constexpr std::int64_t kOut = 26, kBack = 28; // a sector
  constexpr std::int64_t kFar = 150;
  const std::int64_t time =
      kAnswer + kSettle + (way < 0 ? -way * kBack : way * kOut) + (way < 0 || way >= kFar ? kSector : 0) + kSector;
  return time * SaturnCd::kClockHz / kUnit;
}

std::int32_t block_of(std::uint32_t address) { return static_cast<std::int32_t>(address) - kLeadInFrames; }
std::uint32_t address_of(std::int32_t block) { return static_cast<std::uint32_t>(block + kLeadInFrames); }

constexpr std::uint8_t kDataTrack = 0x41, kAudioTrack = 0x01;
std::uint8_t control_of(const CdTrack& track) { return track.kind == TrackKind::Audio ? kAudioTrack : kDataTrack; }

} // namespace

// --- The registers ---------------------------------------------------------------------------------------------------

void SaturnCd::reset(bool hard, std::int64_t now) {
  commands_.fill(0);
  answers_ = {0x0043, 0x4442, 0x4C4F, 0x434B}; // "CDBLOCK"
  reports_ = awaits_reading_ = raised_ = false;
  status_ = disc_ == nullptr ? kNoDisc : kPause;
  nowhere();
  period_ = kIdlePeriod;
  drive_due_ = now;
  command_due_ = selectors_due_ = unread_due_ = kNever;
  seeks_ = false;
  selectors_reset_ = 0;
  from_ = to_ = first_ = last_ = 0;
  repeat_mode_ = most_repeats_ = 0;
  plays_file_ = full_ = ended_ = backwards_ = false;
  scan_count_ = seek_ticks_ = busy_for_ = 0;
  speed_ = 1;
  disc_checked_ = mpeg_checked_ = 0;
  if (hard) {
    flags_ = kMpeg | kFilesDone | kCopied | kTransferred | kSelected | kDiscChanged | kDone;
    mask_ = 0;
  } else {
    flags_ = static_cast<std::uint16_t>(flags_ & kAllFlags & ~kDiscChanged);
  }
  transfer_ = Transfer::None;
  at_ = length_ = buffer_at_ = 0;
  moved_ = kNoAddress;
  buffer_.fill(0xFFFF);
  queue_.fill(0xFFFF);
  queue_in_ = queue_out_ = 0;
  subcode_address_ = 0;
  subcode_group_ = 0;
  clear_heaps();
  reset_filters();
  measured_ = 0;
  get_length_ = put_length_ = kDataSectorBytes;
  files_.clear();
  files_from_ = 2;
  music_in_ = music_count_ = 0;
}

void SaturnCd::set_disc(const CdImage* disc, bool restored) {
  disc_ = disc;
  if (restored) {
    return;
  }
  files_.clear();
  full_ = false;
  if (disc_ == nullptr) {
    nowhere();
    set_tray(true);
    return;
  }
  status_ = kPause;
  period_ = kIdlePeriod;
  disc_checked_ = 0;
  raise(kDiscChanged | kFilesDone);
}

void SaturnCd::set_tray(bool open) {
  if (open) {
    if (status_ != kOpen) {
      stop_at(kOpen);
      disc_checked_ = 0;
      raise(kDiscChanged | kFilesDone);
    }
  } else if (status_ == kOpen) {
    stop_at(disc_ != nullptr ? kPause : kNoDisc);
  }
}

std::uint16_t SaturnCd::read(std::uint32_t offset, std::int64_t now) {
  run_to(now);
  constexpr std::uint32_t kLastAnswer = 0x24;
  switch (offset & 0x3E) {
  case 0x00:
  case 0x02:
    return read_word();
  case 0x08:
    return flags_;
  case 0x0C:
    return mask_;
  case 0x18:
  case 0x1C:
  case 0x20:
    return answers_[((offset & 0x3E) - 0x18) / 4];
  case kLastAnswer:
    awaits_reading_ = false;
    reports_ = true;
    return answers_[3];
  default:
    return 0;
  }
}

void SaturnCd::write(std::uint32_t offset, std::uint16_t value, std::int64_t now) {
  run_to(now);
  switch (offset & 0x3E) {
  case 0x00:
  case 0x02:
    write_word(value);
    break;
  case 0x08:
    flags_ &= value;
    raise(0);
    break;
  case 0x0C:
    mask_ = value;
    raise(0);
    break;
  case 0x18:
    awaits_reading_ = true;
    commands_[0] = value;
    break;
  case 0x1C:
    commands_[1] = value;
    break;
  case 0x20:
    commands_[2] = value;
    break;
  case 0x24:
    commands_[3] = value;
    command_due_ = now + kCommandTime;
    break;
  default:
    break;
  }
}

void SaturnCd::raise(unsigned flags) {
  flags_ = static_cast<std::uint16_t>(flags_ | flags);
  raised_ = raised_ || (flags_ & mask_) != 0;
}

void SaturnCd::answer(unsigned first, unsigned second, unsigned third, unsigned fourth) {
  answers_ = {static_cast<std::uint16_t>(first), static_cast<std::uint16_t>(second), static_cast<std::uint16_t>(third),
              static_cast<std::uint16_t>(fourth)};
}

void SaturnCd::report(std::uint8_t status) {
  answer(static_cast<unsigned>(status) << 8 | static_cast<unsigned>(position_flags_) << 4 | (repeats_ & 15U),
         static_cast<unsigned>(control_) << 8 | track_, static_cast<unsigned>(index_) << 8 | (address_ >> 16 & 0xFF),
         address_);
}

std::uint8_t SaturnCd::status(bool as_it_is) const {
  if (!as_it_is && busy_for_ > 0) {
    return kBusy;
  }
  if (ended_ && status_ == kPause) {
    // All it was asked for came with the first sector: it never says that it plays. Break Point, DJ Wars and Tennis Arena
    // give up if it does.
    const bool at_once = seek_ticks_ != 0;
    return at_once ? kBusy : kPlay;
  }
  if (full_ && status_ == kPlay) { // it waits for room in its memory
    constexpr std::uint8_t kSettled = 2;
    return full_for_ < kSettled ? kBusy : kPause;
  }
  return status_;
}

void SaturnCd::run_to(std::int64_t now) {
  constexpr std::int64_t kOwnClock = 11'289'600;
  while (next_event() <= now) {
    const std::int64_t at = next_event();
    if (unread_due_ <= command_due_ && unread_due_ <= drive_due_ && unread_due_ <= selectors_due_) {
      unread_due_ = kNever;
      position_flags_ = 0;
    } else if (command_due_ <= drive_due_ && command_due_ <= selectors_due_) {
      command_due_ = kNever;
      const unsigned command = commands_[0] >> 8;
      // While it resets its selectors, it still says where the drive's sectors go, and as before: Independence Day
      // (USA) asks at once and hangs if it is nowhere. Any other command waits for the reset to end.
      if (command != kWhereTo) {
        reset_selectors();
      }
      execute();
      if (full_ && free_sectors() > 0) {
        go_on();
      }
      if (command == kResetSelectors && selectors_reset_ != 0) {
        constexpr std::int64_t kLong = 400, kShort = 300;
        selectors_due_ = at + ((selectors_reset_ & 0xAC) != 0 ? kLong : kShort) * kClockHz / kOwnClock;
      }
    } else if (selectors_due_ <= drive_due_) {
      reset_selectors();
    } else {
      step_drive();
      drive_due_ += period_;
    }
    if (std::exchange(seeks_, false)) {
      // For a moment it still says that it reads data. The introduction of Magical Drop III waits for that to change.
      constexpr std::int64_t kMoment = 500;
      unread_due_ = at + kMoment * kClockHz / kOwnClock;
    }
  }
}

// --- The commands ----------------------------------------------------------------------------------------------------

void SaturnCd::execute() {
  const unsigned command = commands_[0] >> 8;
  const unsigned state = static_cast<unsigned>(status()) << 8;
  switch (command) {
  case 0x01: // what it is: no MPEG card, program 6.0
    answer(state, 0x0002, 0, 0x0600);
    raise(kDone);
    break;
  case 0x02:
    put_contents();
    answer(state, length_, 0, 0);
    raise(kDone | kDataReady);
    break;
  case 0x03: { // of its sessions the count, or where one begins
    const int session = low(commands_[0]);
    if (session == 0) {
      answer(state, 0, (disc_ == nullptr ? 1U : static_cast<unsigned>(disc_->sessions())) << 8, 0);
    } else {
      answer(state, 0, 0xFFFF, 0xFFFF);
      if (disc_ != nullptr) {
        const auto& tracks = disc_->tracks();
        const auto track = std::ranges::find(tracks, session, &CdTrack::session);
        if (track != tracks.end()) {
          const auto start = static_cast<std::uint32_t>(track->start); // 150 sectors before the track
          answer(state, 0, static_cast<unsigned>(track->number) << 8 | start >> 16, start);
        }
      }
    }
    if (status_ != kOpen && status_ != kNoDisc) {
      stop_at(kPause);
    }
    raise(kDone);
    break;
  }
  case 0x04:
    if (status() != kOpen && status() != kNoDisc) {
      busy_for_ = kBusyTicks;
      status_ = disc_ != nullptr ? kPause : kNoDisc;
      address_ = kLeadInFrames;
    }
    if ((commands_[0] & 1) != 0) {
      period_ = kIdlePeriod;
      from_ = to_ = first_ = last_ = kNoAddress;
      repeat_mode_ = most_repeats_ = 0;
      plays_file_ = full_ = ended_ = false;
      disc_checked_ = mpeg_checked_ = 0;
      clear_heaps();
      reset_filters();
      transfer_ = Transfer::None;
      at_ = length_ = buffer_at_ = 0;
      moved_ = kNoAddress;
      buffer_.fill(0xFFFF);
    }
    speed_ = 2;
    report();
    raise(kFilesDone | kCopied | kTransferred | kSelected | kDone);
    break;
  case 0x05:
    set_tray(true);
    report();
    raise(kDone | kFilesDone | kDiscChanged);
    break;
  case 0x06: {
    const std::uint32_t moved = moved_;
    end_transfer();
    answer(state | moved >> 16, moved, 0, 0);
    raise(kDone);
    break;
  }
  case 0x10:
    if (begin_play(long_of(commands_[0], commands_[1]), long_of(commands_[2], commands_[3]), high(commands_[2]))) {
      busy_for_ = kBusyTicks;
      report();
    } else {
      report(kReject);
    }
    raise(kDone);
    break;
  case 0x11:
    seek_command(long_of(commands_[0], commands_[1]));
    report();
    raise(kDone);
    break;
  case 0x12:
    if (low(commands_[0]) < 2 && disc_ != nullptr) {
      backwards_ = low(commands_[0]) != 0;
      scan_count_ = 0;
      status_ = kScan;
      report();
    } else {
      report(kReject);
    }
    raise(kDone);
    break;
  case 0x20:
    if (put_subcode(low(commands_[0]))) {
      raise(kDataReady);
    } else {
      answer(0x8000, 0, 0, 0);
    }
    raise(kDone);
    break;
  case 0x93:
    answer(0xFF00, 0, 0, 0);
    raise(kDone | kMpeg | kMpegStatus);
    break;
  case 0xE0: // whether the disc is Sega's: its ring isn't in an image, so any with data passes
    if (commands_[1] == 0) {
      disc_checked_ = disc_ == nullptr ? 0 : disc_->tracks().front().kind == TrackKind::Audio ? 1 : 4;
      raise(kFilesDone | kSectorStored);
    } else if (commands_[1] == 1) {
      mpeg_checked_ = 0;
      raise(kMpeg);
    }
    if (status_ != kOpen && status_ != kNoDisc) {
      stop_at(kPause);
    }
    report();
    raise(kDone);
    break;
  case 0xE1:
    answer(state, commands_[1] == 0 ? disc_checked_ : mpeg_checked_, 0, 0);
    raise(kDone);
    break;
  default:
    if (command >= 0x30 && command < 0x50) {
      selector_command(command);
    } else if (command >= 0x50 && command < 0x70) {
      heap_command(command);
    } else if (command >= 0x70 && command < 0x76) {
      file_command(command);
    } else {
      report();
      raise(kDone);
    }
    break;
  }
}

// What the last command to reset them asked for, if that isn't done yet.
void SaturnCd::reset_selectors() {
  const std::uint8_t what = std::exchange(selectors_reset_, std::uint8_t{0});
  selectors_due_ = kNever;
  if (what == 0) {
    return;
  }
  if ((what & 0x04) != 0) {
    clear_heaps();
  }
  if ((what & 0x20) != 0) {
    drive_to_ = kNowhere;
  }
  for (std::size_t index = 0; index < filters_.size(); ++index) {
    Filter& filter = filters_[index];
    if ((what & 0x10) != 0) {
      filter.clear_conditions();
    }
    if ((what & 0x40) != 0) {
      filter.pass = static_cast<std::uint8_t>(index);
    }
    if ((what & 0xA0) != 0) {
      filter.fail = kNowhere;
    }
  }
  raise(kSelected);
  if (full_ && free_sectors() > 0) {
    go_on();
  }
}

void SaturnCd::selector_command(unsigned command) {
  const unsigned state = static_cast<unsigned>(status()) << 8;
  const std::uint8_t number = high(commands_[2]);
  if (command == kWhereTo) {
    answer(state, 0, static_cast<unsigned>(drive_to_) << 8, 0);
    raise(kDone);
    return;
  }
  if (command == 0x32) {
    answer(state, 0, static_cast<unsigned>(last_heap_) << 8, 0);
    raise(kDone);
    return;
  }
  if (command == kResetSelectors && low(commands_[0]) != 0) {
    selectors_reset_ = low(commands_[0]);
    report();
    raise(kDone);
    return;
  }
  if (number >= kHeaps && (command != 0x30 || number != kNowhere)) {
    report(kReject);
    raise(kDone | (command == 0x41 || command == 0x47 ? 0U : static_cast<unsigned>(kSelected)));
    return;
  }
  Filter& filter = filters_[number % kHeaps];
  const unsigned which = static_cast<unsigned>(number) << 8;
  unsigned flags = kDone | kSelected;
  switch (command) {
  case 0x30:
    if (number != kNowhere) {
      disconnect(number);
    }
    drive_to_ = number;
    report();
    break;
  case 0x40:
    filter.start = long_of(commands_[0], commands_[1]);
    filter.count = long_of(commands_[2], commands_[3]);
    report();
    break;
  case 0x41:
    answer(state | filter.start >> 16, filter.start, which | filter.count >> 16, filter.count);
    flags = kDone;
    break;
  case 0x42:
    filter.channel = low(commands_[0]);
    filter.mode_mask = high(commands_[1]);
    filter.coding_mask = low(commands_[1]);
    filter.file = low(commands_[2]);
    filter.mode_value = high(commands_[3]);
    filter.coding_value = low(commands_[3]);
    report();
    break;
  case 0x43:
    answer(state | filter.channel, static_cast<unsigned>(filter.mode_mask) << 8 | filter.coding_mask,
           which | filter.file, static_cast<unsigned>(filter.mode_value) << 8 | filter.coding_value);
    break;
  case 0x44:
    filter.mode = commands_[0] & 0x5F;
    if ((commands_[0] & 0x80) != 0) {
      filter.clear_conditions();
    }
    report();
    break;
  case 0x45:
    answer(state | filter.mode, 0, which, 0);
    break;
  case 0x46:
    if ((commands_[0] & 1) != 0) {
      filter.pass = high(commands_[1]);
    }
    if ((commands_[0] & 2) != 0) {
      disconnect(low(commands_[1]));
      filter.fail = low(commands_[1]);
    }
    report();
    break;
  case 0x47:
    answer(state, static_cast<unsigned>(filter.pass) << 8 | filter.fail, which, 0);
    flags = kDone;
    break;
  case kResetSelectors:
    clear_heap(number);
    report();
    break;
  default:
    report();
    flags = kDone;
    break;
  }
  raise(flags);
}

void SaturnCd::heap_command(unsigned command) {
  const unsigned state = static_cast<unsigned>(status()) << 8;
  const std::size_t heap = high(commands_[2]);
  std::size_t first = commands_[1], count = commands_[3];
  switch (command) {
  case 0x50:
    answer(state, static_cast<unsigned>(free_sectors()), static_cast<unsigned>(kHeaps) << 8,
           static_cast<unsigned>(kSectors));
    raise(kDone);
    break;
  case 0x51:
    if (heap >= kHeaps) {
      report(kReject);
    } else {
      // Those that go as soon as they are fetched don't count.
      const bool going = transfer_ == Transfer::GetAndDelete && transfer_heap_ == heap;
      answer(state, 0, 0, static_cast<unsigned>(heaps_[heap].size() - (going ? delete_count_ : 0)));
    }
    raise(kDone);
    break;
  case 0x52:
    if (choose(heap, first, count)) {
      measured_ = 0;
      for (std::size_t index = first; index < first + count; ++index) {
        measured_ += static_cast<std::uint32_t>(length_of(sectors_[heaps_[heap][index]]) / 2);
      }
      report();
      raise(kSelected);
    }
    raise(kDone);
    break;
  case 0x53:
    answer(state | measured_ >> 16, measured_, 0, 0);
    raise(kDone);
    break;
  case 0x54:
    if (heap < kHeaps && low(commands_[1]) < heaps_[heap].size()) {
      const Sector& sector = sectors_[heaps_[heap][low(commands_[1])]];
      answer(state | sector.address >> 16, sector.address, static_cast<unsigned>(sector.file) << 8 | sector.channel,
             static_cast<unsigned>(sector.mode) << 8 | sector.coding);
    } else {
      report(kReject);
    }
    raise(kDone);
    break;
  case 0x55: { // the sector with the highest address up to the one given
    const std::uint32_t wanted = long_of(commands_[2], commands_[3]);
    if (heap >= kHeaps || first >= heaps_[heap].size()) {
      report(kReject);
    } else {
      found_ = {static_cast<std::uint16_t>(first), static_cast<std::uint8_t>(heap), 0};
      for (std::size_t index = first; index < heaps_[heap].size(); ++index) {
        const std::uint32_t address = sectors_[heaps_[heap][index]].address;
        if (address <= wanted && address >= found_.address) {
          found_ = {static_cast<std::uint16_t>(index), static_cast<std::uint8_t>(heap), address};
        }
      }
      report();
    }
    raise(kDone | kSelected);
    break;
  }
  case 0x56:
    answer(state, found_.place, static_cast<unsigned>(found_.heap) << 8 | found_.address >> 16, found_.address);
    raise(kDone);
    break;
  case 0x60: {
    constexpr std::array<std::uint16_t, 4> kLengths{2048, 2336, 2340, 2352};
    if (low(commands_[0]) < kLengths.size()) {
      get_length_ = kLengths[low(commands_[0])];
    }
    if (high(commands_[1]) < kLengths.size()) {
      put_length_ = kLengths[high(commands_[1])];
    }
    report();
    raise(kDone | kSelected);
    break;
  }
  case 0x61:
  case 0x63:
    get_sectors(command == 0x63);
    break;
  case 0x62:
    if (choose(heap, first, count)) {
      remove(heap, first, count);
      report();
    }
    raise(kDone | kTransferred);
    break;
  case 0x64:
    if (heap >= kHeaps) {
      report(kReject);
    } else if (count == 0 || count > free_.size()) {
      report(status() | kWait);
    } else {
      end_transfer();
      reserved_ = count;
      incoming_.assign(free_.end() - static_cast<std::ptrdiff_t>(count), free_.end());
      incoming_at_ = 0;
      for (const std::uint8_t index : incoming_) {
        sectors_[index] = {};
        sectors_[index].size = put_length_;
      }
      transfer_heap_ = static_cast<std::uint32_t>(heap);
      begin_transfer(Transfer::Put, put_length_ / 2U * count);
      if (drive_to_ == heap) {
        drive_to_ = kNowhere;
      }
      disconnect(static_cast<std::uint8_t>(heap));
      report(status() | kTransfers);
      raise(kDataReady);
    }
    raise(kDone);
    break;
  case 0x65:
  case 0x66:
    copy_sectors(command == 0x66);
    break;
  case 0x67:
    answer(state, 0, 0, 0);
    raise(kDone);
    break;
  default:
    report();
    raise(kDone);
    break;
  }
}

void SaturnCd::file_command(unsigned command) {
  const unsigned state = static_cast<unsigned>(status()) << 8;
  const std::uint8_t filter = high(commands_[2]);
  const std::uint32_t file = long_of(commands_[2], commands_[3]);
  const auto held = [this] {
    constexpr std::size_t kMost = 254;
    return files_.size() <= files_from_ ? 0U : std::min(files_.size() - files_from_, kMost);
  };
  switch (command) {
  case 0x70:
    report(filter < kHeaps && change_directory(file) ? status() : static_cast<std::uint8_t>(kReject));
    raise(kDone | kFilesDone);
    break;
  case 0x71: // which files it is to know of a long directory
    if (filter < kHeaps && files_.size() > 2 && file >= 2 && file < files_.size()) {
      files_from_ = file;
      report();
    } else {
      report(files_.empty() || filter >= kHeaps ? static_cast<std::uint8_t>(kReject) : status());
    }
    raise(kDone | kFilesDone);
    break;
  case 0x72:
    answer(state, static_cast<unsigned>(held()),
           (files_from_ + held() >= files_.size() ? 0x100U : 0U) | files_from_ >> 16, files_from_);
    raise(kDone | kFilesDone);
    break;
  case 0x73: {
    const bool all = file == kNoAddress;
    const std::size_t count = all ? held() : 1;
    if (count == 0 || (!all && file >= files_.size())) {
      report(kReject);
    } else {
      end_transfer();
      begin_transfer(Transfer::Files, count * 6);
      transfer_sector_ = all ? files_from_ : file;
      fill_queue();
      answer(state, length_, 0, 0);
      raise(kDataReady);
    }
    raise(kDone);
    break;
  }
  case 0x74:
    report(play_file(file, long_of(commands_[0], commands_[1]), filter) ? status()
                                                                        : static_cast<std::uint8_t>(kReject));
    raise(kDone);
    break;
  default:
    end_transfer();
    if (status_ == kPlay || status_ == kSeek) {
      stop_at(kPause);
    }
    report();
    raise(kDone | kFilesDone);
    break;
  }
}

// --- The drive -------------------------------------------------------------------------------------------------------

void SaturnCd::nowhere() {
  address_ = kNoAddress;
  position_flags_ = repeats_ = 15;
  unread_due_ = kNever;
  control_ = track_ = index_ = 0xFF;
}

void SaturnCd::stop_at(std::uint8_t status) {
  status_ = status;
  period_ = kIdlePeriod;
}

int SaturnCd::last_track() const { return disc_->tracks().back().number; }
std::uint32_t SaturnCd::disc_end() const { return address_of(disc_->leadout()); }

std::uint32_t SaturnCd::track_start(int track) const {
  for (const CdTrack& each : disc_->tracks()) {
    if (each.number == track) {
      return address_of(each.start);
    }
  }
  return disc_end();
}

std::uint32_t SaturnCd::track_last(int track) const {
  return (track >= last_track() ? disc_end() : track_start(track + 1)) - 1;
}

// What it reports of the place where it is.
void SaturnCd::stand_at(std::uint32_t address) {
  address_ = address;
  const QSubcode place = disc_->subcode_q(block_of(address));
  control_ = static_cast<std::uint8_t>(place.control << 4 | 1);
  track_ = place.track;
  index_ = place.index;
  position_flags_ = (place.control & 4) != 0 ? 8 : 0;
}

void SaturnCd::seek_to(std::uint32_t address) {
  const std::int64_t here = address_ == kNoAddress ? kLeadInFrames : address_;
  const std::int64_t time = seek_time(address - here);
  const std::uint8_t reads_data = position_flags_;
  stand_at(address);
  position_flags_ = reads_data;
  seeks_ = true;
  repeats_ = 0;
  status_ = kSeek;
  period_ = kSectorPeriod / (control_ == kDataTrack ? speed_ : 1);
  // The first sector comes with the last tick but one.
  constexpr std::int64_t kMost = 250;
  seek_ticks_ = static_cast<std::uint8_t>(std::min(kMost, (time + period_ / 2) / period_ + 1));
}

// There is room again after its memory was full: it looks for its place anew, and says at once that it is busy. Dragon
// Force II hangs for a while if it doesn't.
void SaturnCd::go_on() {
  const std::uint8_t repeats = repeats_;
  full_ = false;
  seek_to(address_);
  repeats_ = repeats;
  busy_for_ = std::max<std::uint8_t>(busy_for_, 1);
}

// Places are addresses with the highest bit set, or a track and an index in it.
bool SaturnCd::begin_play(std::uint32_t from, std::uint32_t to, unsigned repeats) {
  constexpr std::uint32_t kByAddress = 0x80'0000;
  if (disc_ == nullptr) {
    if (status_ != kOpen) {
      stop_at(kNoDisc);
    }
    return true;
  }
  const bool keeps_from = from == kNoAddress, keeps_to = to == kNoAddress, keeps_repeats = repeats == 0xFF;
  if (keeps_from) {
    from = from_;
  }
  if (keeps_to) {
    to = to_;
  }
  const bool by_address = (from & kByAddress) != 0;
  if (keeps_from && keeps_to && keeps_repeats && by_address && (to & kByAddress) != 0 && status(true) == kPause) {
    status_ = kPlay;
    period_ = kSectorPeriod / (control_ == kDataTrack ? speed_ : 1);
    return true;
  }
  if (keeps_repeats) {
    repeats = repeat_mode_;
  }
  if (to != 0 && by_address != ((to & kByAddress) != 0)) {
    return false;
  }
  const bool goes_back = !keeps_repeats && (repeats & 0x80) == 0;
  from_ = from;
  to_ = to;
  repeat_mode_ = static_cast<std::uint8_t>(repeats);
  most_repeats_ = repeats & 15;
  plays_file_ = ended_ = full_ = false;
  std::uint32_t start = 0;
  if (by_address) {
    first_ = start = from & (kByAddress - 1);
    if (!keeps_to) {
      last_ = to == 0 ? disc_end() - 1 : first_ + (to & (kByAddress - 1)) - 1;
    }
  } else { // the images' sheets seldom have a second index, and any reads as the first
    const int track = std::clamp(static_cast<int>(from >> 8), 1, last_track());
    first_ = track_start(track);
    last_ = track_last(to == 0 ? last_track() : std::clamp(static_cast<int>(to >> 8), track, last_track()));
    start = first_;
  }
  const std::uint32_t here = address_ == kNoAddress ? 0 : address_;
  if (!goes_back && here >= first_ && here <= last_ + 1) {
    start = here;
  }
  if (start >= disc_end()) {
    stop_at(kPause);
    return true;
  }
  seek_to(start);
  return true;
}

void SaturnCd::seek_command(std::uint32_t where) {
  constexpr std::uint32_t kByAddress = 0x80'0000;
  if (where == kNoAddress) { // stay here
    busy_for_ = kBusyTicks;
    full_ = false;
    if (status_ != kOpen && status_ != kNoDisc) {
      stop_at(kPause);
    }
    return;
  }
  if (where == 0) { // stop turning
    stop_at(disc_ != nullptr || status_ == kOpen ? static_cast<std::uint8_t>(kStandby) : kNoDisc);
    nowhere();
    return;
  }
  if (disc_ == nullptr) {
    if (status_ != kOpen) {
      stop_at(kNoDisc);
    }
    nowhere();
    return;
  }
  std::uint32_t address = where & (kByAddress - 1);
  if ((where & kByAddress) == 0) {
    address = track_start(std::clamp(static_cast<int>(where >> 8 & 0x7F), 1, last_track()));
  }
  address = std::clamp(address, track_start(disc_->tracks().front().number), disc_end());
  const std::uint8_t repeats = repeats_;
  stand_at(address);
  repeats_ = repeats;
  stop_at(kPause);
}

void SaturnCd::end_play() {
  if (!ended_) {
    return;
  }
  ended_ = false;
  address_ = last_ + 1;
  period_ = kIdlePeriod;
  full_ = false;
  raise(kPlayEnded | (plays_file_ ? kFilesDone | kTransferred : 0));
}

void SaturnCd::step_drive() {
  end_play();
  if (full_) {
    if (free_sectors() > 0) {
      go_on();
    } else if (full_for_ < 0xFF) {
      ++full_for_;
    }
  }
  if (busy_for_ > 0) {
    --busy_for_;
  }
  if (status_ == kSeek) {
    if (seek_ticks_ > 0) {
      --seek_ticks_;
    }
    if (seek_ticks_ <= 1) {
      full_ = false;
      if (seek_ticks_ == 0) {
        status_ = kPlay;
      }
      play_on();
    }
  } else if (status_ == kPlay || status_ == kScan) {
    play_on();
  }
  if (reports_ && !awaits_reading_) {
    report(static_cast<std::uint8_t>((ended_ ? static_cast<std::uint8_t>(kBusy) : status(true)) | kPeriodic));
    raise(kSubcode);
  }
}

void SaturnCd::play_on() {
  if (disc_ == nullptr) {
    stop_at(kNoDisc);
    raise(kDiscChanged);
    return;
  }
  const bool scans = status_ == kScan;
  if (address_ <= last_) {
    if (full_) {
      return;
    }
    Sector sector{};
    if (!disc_->read_raw(block_of(address_), sector.data)) {
      stop_at(kFailed);
      return;
    }
    sector.address = address_;
    const std::uint8_t repeats = repeats_;
    const bool audio = (disc_->subcode_q(block_of(address_)).control & 4) == 0;
    if (audio) {
      // It keeps in step with the sound chip, which has a clock of its own.
      constexpr std::size_t kFew = kSamples, kMany = 3 * kSamples;
      play_sound(sector, scans);
      period_ = kSectorPeriod;
      if (music_count_ <= kFew) {
        period_ -= kSectorPeriod / 4;
      } else if (music_count_ >= kMany) {
        period_ += kSectorPeriod / 4;
      }
    } else if (free_sectors() == 0) {
      full_ = true;
      full_for_ = 0;
      raise(kFull);
      return;
    } else {
      period_ = kSectorPeriod / speed_;
      store(sector);
    }
    std::uint32_t next = address_ + 1;
    if (scans) {
      constexpr std::uint8_t kHeard = 15;
      constexpr std::uint32_t kStep = 75;
      if (++scan_count_ >= kHeard) {
        scan_count_ = 0;
        next = backwards_ ? std::max(next, first_ + kStep + kHeard) - kStep - kHeard : next + kStep - kHeard;
      }
    }
    stand_at(address_);
    address_ = next;
    repeats_ = repeats;
  }
  if (address_ > last_) {
    constexpr std::uint8_t kForEver = 15;
    if (most_repeats_ == kForEver || repeats_ < most_repeats_) {
      address_ = first_;
      repeats_ = static_cast<std::uint8_t>(std::min(repeats_ + 1, kForEver - 1));
    } else {
      ended_ = true;
      status_ = kPause;
    }
  }
}

void SaturnCd::play_sound(const Sector& sector, bool quieter) {
  if (music_count_ + kSamples > kMusic) {
    return;
  }
  for (std::size_t index = 0; index < kSamples * 2; ++index) {
    const auto value =
        static_cast<std::int16_t>(static_cast<std::uint16_t>(sector.data[index * 2] | sector.data[index * 2 + 1] << 8));
    music_[(music_in_ * 2 + index) % music_.size()] = static_cast<std::int16_t>(quieter ? value / 4 : value);
  }
  music_in_ = (music_in_ + kSamples) % kMusic;
  music_count_ += kSamples;
}

std::pair<std::int16_t, std::int16_t> SaturnCd::take_sample() {
  if (music_count_ == 0) {
    return {};
  }
  const std::size_t at = (music_in_ + kMusic - music_count_) % kMusic;
  --music_count_;
  return {music_[at * 2], music_[at * 2 + 1]};
}

// --- Filters and heaps -----------------------------------------------------------------------------------------------

void SaturnCd::Filter::clear_conditions() {
  start = count = 0;
  mode = file = channel = mode_mask = mode_value = coding_mask = coding_value = 0;
}

bool SaturnCd::Filter::takes(const Sector& sector) const {
  bool good = ((mode & 1) == 0 || sector.file == file) && ((mode & 2) == 0 || sector.channel == channel) &&
              ((mode & 4) == 0 || (sector.mode & mode_mask) == mode_value) &&
              ((mode & 8) == 0 || (sector.coding & coding_mask) == coding_value);
  if ((mode & 0x10) != 0) {
    good = !good;
  }
  if ((mode & 0x40) != 0) {
    good = good && sector.address >= start && sector.address - start < count;
  }
  return good;
}

void SaturnCd::reset_filters() {
  for (std::size_t index = 0; index < filters_.size(); ++index) {
    filters_[index] = {};
    filters_[index].pass = static_cast<std::uint8_t>(index);
  }
  drive_to_ = last_heap_ = kNowhere;
}

// A filter has room for one plug.
void SaturnCd::disconnect(std::uint8_t filter) {
  for (Filter& each : filters_) {
    if (each.fail == filter) {
      each.fail = kNowhere;
    }
  }
}

void SaturnCd::store(Sector& sector) {
  constexpr std::size_t kMode = 15, kSubheader = 16;
  if (sector.data[kMode] == 2) {
    sector.file = sector.data[kSubheader];
    sector.channel = sector.data[kSubheader + 1];
    sector.mode = sector.data[kSubheader + 2];
    sector.coding = sector.data[kSubheader + 3];
  }
  sector.size = static_cast<std::uint16_t>(length_of(sector));
  std::uint8_t number = drive_to_;
  for (std::size_t tries = 0; tries < kHeaps && number < kHeaps; ++tries) {
    const Filter& filter = filters_[number];
    if (filter.takes(sector)) {
      if (filter.pass < kHeaps) {
        append(filter.pass, sector);
        last_heap_ = filter.pass;
        raise(kSectorStored);
      }
      return;
    }
    number = filter.fail;
  }
}

// Sectors of the second form have more in them, and it always hands that out.
std::size_t SaturnCd::length_of(const Sector& sector) const {
  constexpr std::uint8_t kForm2 = 0x20;
  const bool second = sector.data[15] == 2 && (sector.data[18] & kForm2) != 0;
  return second ? std::max<std::size_t>(kForm2Bytes, get_length_) : get_length_;
}

void SaturnCd::clear_heaps() {
  free_.clear();
  for (std::size_t index = kSectors; index-- > 0;) {
    free_.push_back(static_cast<std::uint8_t>(index));
  }
  for (auto& heap : heaps_) {
    heap.clear();
  }
  incoming_.clear();
  reserved_ = 0;
}

void SaturnCd::clear_heap(std::size_t heap) { remove(heap, 0, heaps_[heap].size()); }

void SaturnCd::remove(std::size_t heap, std::size_t first, std::size_t count) {
  auto& list = heaps_[heap];
  first = std::min(first, list.size());
  count = std::min(count, list.size() - first);
  const auto from = list.begin() + static_cast<std::ptrdiff_t>(first);
  const auto to = from + static_cast<std::ptrdiff_t>(count);
  // Those on their way in are the last of the free ones.
  free_.insert(free_.begin(), from, to);
  list.erase(from, to);
}

void SaturnCd::append(std::size_t heap, const Sector& sector) {
  if (free_sectors() == 0) {
    return;
  }
  const std::uint8_t index = free_.front();
  free_.erase(free_.begin());
  sectors_[index] = sector;
  heaps_[heap].push_back(index);
}

bool SaturnCd::choose(std::size_t heap, std::size_t& first, std::size_t& count) {
  constexpr std::size_t kLast = 0xFFFF, kAll = 0xFFFF;
  if (heap >= kHeaps || (heaps_[heap].empty() && count != 0)) {
    report(kReject);
    return false;
  }
  const std::size_t size = heaps_[heap].size();
  if (first == kLast) {
    first = size - 1;
  }
  if (count == kAll && first < size) {
    count = size - first;
  }
  if (count == 0 || first >= size || count > size - first) {
    report(status() | kWait);
    return false;
  }
  return true;
}

void SaturnCd::copy_sectors(bool move) {
  const std::size_t from = high(commands_[2]);
  const std::uint8_t to = low(commands_[0]);
  std::size_t first = commands_[1], count = commands_[3];
  if (to >= kHeaps) {
    report(kReject);
  } else if (choose(from, first, count)) {
    if (!move && count > free_sectors()) {
      report(status() | kWait);
    } else {
      // Through the filter with the number given, as the drive's come.
      const std::vector<std::uint8_t> chosen(heaps_[from].begin() + static_cast<std::ptrdiff_t>(first),
                                             heaps_[from].begin() + static_cast<std::ptrdiff_t>(first + count));
      const std::uint8_t drive_to = drive_to_;
      drive_to_ = to;
      for (const std::uint8_t index : chosen) {
        Sector copy = sectors_[index];
        if (move) {
          remove(from, first, 1);
        }
        store(copy);
      }
      drive_to_ = drive_to;
      report();
      raise(kCopied);
    }
  }
  raise(kDone);
}

// --- The host's transfers --------------------------------------------------------------------------------------------

void SaturnCd::begin_transfer(Transfer kind, std::size_t words) {
  transfer_ = kind;
  at_ = buffer_at_ = moved_ = 0;
  length_ = static_cast<std::uint32_t>(words);
}

void SaturnCd::put_contents() {
  end_transfer();
  constexpr std::size_t kEntries = 102, kTracks = 99;
  std::array<std::uint32_t, kEntries> entries{};
  entries.fill(0xFFFF'FFFF);
  if (disc_ != nullptr) {
    const auto& tracks = disc_->tracks();
    const auto entry = [](std::uint8_t control, std::uint32_t value) {
      return static_cast<std::uint32_t>(control) << 24 | value;
    };
    for (const CdTrack& track : tracks) {
      entries[static_cast<std::size_t>(track.number - 1) % kTracks] = entry(control_of(track), address_of(track.start));
    }
    entries[kTracks] = entry(control_of(tracks.front()), static_cast<std::uint32_t>(tracks.front().number) << 16);
    entries[kTracks + 1] = entry(control_of(tracks.back()), static_cast<std::uint32_t>(tracks.back().number) << 16);
    entries[kTracks + 2] = entry(control_of(tracks.back()), disc_end());
  }
  for (std::size_t index = 0; index < kEntries; ++index) {
    buffer_[index * 2] = static_cast<std::uint16_t>(entries[index] >> 16);
    buffer_[index * 2 + 1] = static_cast<std::uint16_t>(entries[index]);
  }
  begin_transfer(Transfer::Contents, kEntries * 2);
  fill_queue();
}

bool SaturnCd::put_subcode(unsigned kind) {
  if (disc_ == nullptr || track_ == 0xFF || kind > 1) {
    return false;
  }
  end_transfer();
  const unsigned state = static_cast<unsigned>(status()) << 8;
  if (kind == 0) {
    const QSubcode place = disc_->subcode_q(block_of(address_));
    const std::array<std::uint8_t, 10> bytes{static_cast<std::uint8_t>(place.control << 4 | 1),
                                             place.track,
                                             place.index,
                                             place.relative.minute,
                                             place.relative.second,
                                             place.relative.frame,
                                             0,
                                             place.absolute.minute,
                                             place.absolute.second,
                                             place.absolute.frame};
    const auto bcd = [&bytes](std::size_t index) {
      const unsigned value = bytes[index];
      return index == 0 || value > 99 ? value : value / 10 << 4 | value % 10;
    };
    for (std::size_t index = 0; index < bytes.size(); index += 2) {
      buffer_[index / 2] = static_cast<std::uint16_t>(bcd(index) << 8 | bcd(index + 1));
    }
    begin_transfer(Transfer::Subcode, bytes.size() / 2);
    answer(state, length_, 0, 0);
  } else { // channels R to W, which images don't have
    constexpr std::size_t kWords = 12;
    subcode_group_ = address_ == subcode_address_ ? static_cast<std::uint8_t>(subcode_group_ + 1) : 0;
    subcode_address_ = address_;
    std::fill_n(buffer_.begin(), kWords, static_cast<std::uint16_t>(0));
    begin_transfer(Transfer::Subcode, kWords);
    answer(state, length_, 0, subcode_group_);
  }
  fill_queue();
  return true;
}

void SaturnCd::get_sectors(bool and_delete) {
  const std::size_t heap = high(commands_[2]);
  std::size_t first = commands_[1], count = commands_[3];
  if (choose(heap, first, count)) {
    end_transfer();
    transfer_heap_ = static_cast<std::uint32_t>(heap);
    transfer_sector_ = delete_from_ = static_cast<std::uint32_t>(first);
    delete_count_ = static_cast<std::uint32_t>(count);
    begin_transfer(and_delete ? Transfer::GetAndDelete : Transfer::Get, get_length_ / 2U * count);
    load_sector();
    fill_queue();
    report(status() | kTransfers);
    raise(kDataReady);
  }
  raise(kDone);
}

void SaturnCd::load_sector() {
  sector_length_ = get_length_;
  if (transfer_heap_ >= kHeaps || transfer_sector_ >= heaps_[transfer_heap_].size()) {
    return;
  }
  const Sector& sector = sectors_[heaps_[transfer_heap_][transfer_sector_]];
  constexpr std::size_t kAfterHeader = 16, kAfterSubheader = 24;
  const bool mode2 = sector.data[15] == 2;
  sector_length_ = static_cast<std::uint32_t>(length_of(sector));
  if (mode2 && transfer_ == Transfer::GetAndDelete) {
    sector_length_ = std::max(sector_length_, kForm2Bytes);
  }
  const std::size_t offset = std::min(kRawSectorBytes - sector_length_, mode2 ? kAfterSubheader : kAfterHeader);
  for (std::size_t index = 0; index < sector_length_; index += 2) {
    buffer_[index / 2] = static_cast<std::uint16_t>(sector.data[offset + index] << 8 | sector.data[offset + index + 1]);
  }
  length_ += (sector_length_ - get_length_) / 2;
}

void SaturnCd::fill_queue() {
  queue_in_ = queue_out_ = 0;
  for (std::size_t count = 1; count < queue_.size(); ++count) {
    advance_queue();
  }
}

void SaturnCd::advance_queue() {
  if (at_ >= length_) {
    return;
  }
  std::uint16_t value = 0xFFFF;
  switch (transfer_) {
  case Transfer::Files: {
    constexpr std::uint32_t kWords = 6;
    const std::size_t index = transfer_sector_ + at_ / kWords;
    const File file = index < files_.size() ? files_[index] : File{};
    const std::array<std::uint32_t, kWords> words{file.address >> 16,
                                                  file.address,
                                                  file.size >> 16,
                                                  file.size,
                                                  static_cast<std::uint32_t>(file.unit) << 8 | file.gap,
                                                  static_cast<std::uint32_t>(file.number) << 8 | file.attributes};
    value = static_cast<std::uint16_t>(words[at_ % kWords]);
    break;
  }
  case Transfer::Contents:
  case Transfer::Subcode:
    value = buffer_[buffer_at_++ % buffer_.size()];
    break;
  case Transfer::Get:
  case Transfer::GetAndDelete:
    value = buffer_[buffer_at_++ % buffer_.size()];
    if (buffer_at_ >= sector_length_ / 2) {
      ++transfer_sector_;
      buffer_at_ = 0;
      if (at_ + 1 < length_) {
        load_sector();
      }
    }
    break;
  default:
    return;
  }
  queue_[queue_in_] = value;
  queue_in_ = static_cast<std::uint8_t>((queue_in_ + 1U) % queue_.size());
  ++at_;
  ++moved_;
}

std::uint16_t SaturnCd::read_word() {
  const std::uint16_t value = queue_[queue_out_];
  queue_out_ = static_cast<std::uint8_t>((queue_out_ + 1U) % queue_.size());
  advance_queue();
  return value;
}

void SaturnCd::write_word(std::uint16_t value) {
  if (transfer_ != Transfer::Put || at_ >= length_ || incoming_at_ >= incoming_.size()) {
    return;
  }
  Sector& sector = sectors_[incoming_[incoming_at_]];
  constexpr std::uint32_t kAfterSubheader = 24;
  const std::uint32_t place =
      buffer_at_ + std::min(static_cast<std::uint32_t>(kRawSectorBytes) - put_length_, kAfterSubheader);
  sector.data[place] = high(value);
  sector.data[place + 1] = low(value);
  buffer_at_ += 2;
  if (buffer_at_ >= put_length_) {
    buffer_at_ = 0;
    ++incoming_at_;
  }
  ++at_;
  ++moved_;
}

void SaturnCd::end_transfer() {
  switch (transfer_) {
  case Transfer::GetAndDelete:
    remove(transfer_heap_, delete_from_, delete_count_);
    raise(kTransferred);
    break;
  case Transfer::Get:
    raise(kTransferred);
    break;
  case Transfer::Put:
    free_.resize(free_.size() - incoming_.size());
    for (const std::uint8_t index : incoming_) {
      Sector& sector = sectors_[index];
      if (sector.data[15] == 2) {
        sector.file = sector.data[16];
        sector.channel = sector.data[17];
        sector.mode = sector.data[18];
        sector.coding = sector.data[19];
      }
      heaps_[transfer_heap_].push_back(index);
    }
    incoming_.clear();
    reserved_ = 0;
    raise(kTransferred);
    break;
  default:
    break;
  }
  transfer_ = Transfer::None;
  at_ = buffer_at_ = length_ = 0;
  moved_ = kNoAddress;
}

// --- The disc's files ------------------------------------------------------------------------------------------------

bool SaturnCd::read_directory(std::uint32_t address, std::uint32_t size) {
  constexpr std::size_t kShortest = 33;
  constexpr std::uint32_t kMost = 1 << 22;
  std::vector<File> files;
  std::array<std::uint8_t, kDataSectorBytes> sector{};
  for (std::uint32_t done = 0; done < std::min(size, kMost); done += kDataSectorBytes) {
    if (!disc_->read_data(block_of(address + done / kDataSectorBytes), sector)) {
      return false;
    }
    for (std::size_t at = 0; at + kShortest < sector.size() && sector[at] > kShortest; at += sector[at]) {
      const std::size_t length = sector[at];
      if (at + length > sector.size()) {
        break;
      }
      const auto number = [&](std::size_t offset) {
        const std::uint8_t* bytes = &sector[at + offset];
        return bytes[0] | bytes[1] << 8U | bytes[2] << 16U | static_cast<std::uint32_t>(bytes[3]) << 24;
      };
      constexpr std::size_t kExtended = 1, kPlace = 2, kSize = 10, kFlags = 25, kUnit = 26, kGap = 27, kNameLength = 32;
      File file{number(kPlace) + sector[at + kExtended] + kLeadInFrames,
                number(kSize),
                sector[at + kUnit],
                sector[at + kGap],
                0,
                sector[at + kFlags]};
      // A CD-ROM XA's own part, after the name, has the file's number.
      constexpr std::size_t kOwnPart = 14;
      const std::size_t own = (kShortest + sector[at + kNameLength] + 1U) & ~std::size_t{1};
      if (own + kOwnPart <= length && sector[at + own + 6] == 'X' && sector[at + own + 7] == 'A') {
        file.number = sector[at + own + 8];
      }
      files.push_back(file);
    }
  }
  if (files.size() < 2) {
    return false;
  }
  files_ = std::move(files);
  files_from_ = 2;
  return true;
}

bool SaturnCd::change_directory(std::uint32_t file) {
  constexpr std::uint8_t kDirectory = 2;
  if (disc_ == nullptr) {
    return false;
  }
  if (file == kNoAddress) {
    constexpr std::int32_t kDescriptor = 16;
    constexpr std::size_t kRoot = 156;
    std::array<std::uint8_t, kDataSectorBytes> sector{};
    if (!disc_->read_data(kDescriptor, sector) || sector[1] != 'C' || sector[2] != 'D') {
      return false;
    }
    const auto number = [&sector](std::size_t at) {
      return sector[at] | sector[at + 1] << 8U | sector[at + 2] << 16U |
             static_cast<std::uint32_t>(sector[at + 3]) << 24;
    };
    return read_directory(number(kRoot + 2) + kLeadInFrames, number(kRoot + 10));
  }
  if (file >= files_.size() || (files_[file].attributes & kDirectory) == 0) {
    return false;
  }
  return read_directory(files_[file].address, files_[file].size);
}

bool SaturnCd::play_file(std::uint32_t file, std::uint32_t offset, std::uint8_t filter) {
  constexpr std::uint8_t kDirectory = 2;
  if (disc_ == nullptr || filter >= kHeaps || file >= files_.size() || (files_[file].attributes & kDirectory) != 0) {
    return false;
  }
  const std::uint32_t sectors = (files_[file].size + kDataSectorBytes - 1) / kDataSectorBytes;
  const std::uint32_t start = files_[file].address + offset;
  if (offset >= sectors || start >= disc_end() || (disc_->subcode_q(block_of(start)).control & 4) == 0) {
    return false;
  }
  first_ = start;
  last_ = files_[file].address + sectors - 1;
  most_repeats_ = 0;
  plays_file_ = true;
  ended_ = full_ = false;
  disconnect(filter);
  drive_to_ = filter;
  seek_to(start);
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------

void SaturnCd::sync_state(emu::StateArchive& archive) {
  archive.section("saturn_cd", 3, [&] {
    archive.sync_array("commands", std::span(commands_));
    archive.sync_array("answers", std::span(answers_));
    archive.sync("flags", flags_);
    archive.sync("mask", mask_);
    archive.sync("raised", raised_);
    archive.sync("reports", reports_);
    archive.sync("awaits_reading", awaits_reading_);
    archive.sync("command_due", command_due_);
    archive.sync("drive_due", drive_due_);
    if (archive.section_version() > 1) {
      archive.sync("selectors_due", selectors_due_);
      archive.sync("selectors_reset", selectors_reset_);
    } else {
      selectors_due_ = kNever;
      selectors_reset_ = 0;
    }
    if (archive.section_version() > 2) {
      archive.sync("unread_due", unread_due_);
      archive.sync("full_for", full_for_);
    } else {
      unread_due_ = kNever;
      full_for_ = 0;
    }
    archive.sync("status", status_);
    archive.sync("position_flags", position_flags_);
    archive.sync("repeats", repeats_);
    archive.sync("control", control_);
    archive.sync("track", track_);
    archive.sync("index", index_);
    archive.sync("address", address_);
    archive.sync("period", period_);
    archive.sync("from", from_);
    archive.sync("to", to_);
    archive.sync("first", first_);
    archive.sync("last", last_);
    archive.sync("repeat_mode", repeat_mode_);
    archive.sync("most_repeats", most_repeats_);
    archive.sync("plays_file", plays_file_);
    archive.sync("full", full_);
    archive.sync("ended", ended_);
    archive.sync("backwards", backwards_);
    archive.sync("scan_count", scan_count_);
    archive.sync("seek_ticks", seek_ticks_);
    archive.sync("busy_for", busy_for_);
    archive.sync("speed", speed_);
    archive.sync("disc_checked", disc_checked_);
    archive.sync("mpeg_checked", mpeg_checked_);
    for (Sector& sector : sectors_) {
      archive.sync_array("sector", std::span(sector.data));
      archive.sync("size", sector.size);
      archive.sync("sector_address", sector.address);
      archive.sync("file", sector.file);
      archive.sync("channel", sector.channel);
      archive.sync("mode", sector.mode);
      archive.sync("coding", sector.coding);
    }
    for (auto& heap : heaps_) {
      archive.sync_vector("heap", heap);
    }
    archive.sync_vector("free", free_);
    std::uint32_t reserved = static_cast<std::uint32_t>(reserved_);
    archive.sync("reserved", reserved);
    reserved_ = reserved;
    for (Filter& filter : filters_) {
      archive.sync("start", filter.start);
      archive.sync("count", filter.count);
      archive.sync("filter_mode", filter.mode);
      archive.sync("filter_file", filter.file);
      archive.sync("filter_channel", filter.channel);
      archive.sync("mode_mask", filter.mode_mask);
      archive.sync("mode_value", filter.mode_value);
      archive.sync("coding_mask", filter.coding_mask);
      archive.sync("coding_value", filter.coding_value);
      archive.sync("pass", filter.pass);
      archive.sync("fail", filter.fail);
    }
    archive.sync("drive_to", drive_to_);
    archive.sync("last_heap", last_heap_);
    archive.sync("measured", measured_);
    archive.sync("found_place", found_.place);
    archive.sync("found_heap", found_.heap);
    archive.sync("found_address", found_.address);
    archive.sync("get_length", get_length_);
    archive.sync("put_length", put_length_);
    archive.sync("transfer", transfer_);
    archive.sync("at", at_);
    archive.sync("length", length_);
    archive.sync("moved", moved_);
    archive.sync_array("buffer", std::span(buffer_));
    archive.sync("buffer_at", buffer_at_);
    archive.sync_array("queue", std::span(queue_));
    archive.sync("queue_in", queue_in_);
    archive.sync("queue_out", queue_out_);
    archive.sync("transfer_heap", transfer_heap_);
    archive.sync("transfer_sector", transfer_sector_);
    archive.sync("delete_from", delete_from_);
    archive.sync("delete_count", delete_count_);
    archive.sync("sector_length", sector_length_);
    archive.sync_vector("incoming", incoming_);
    archive.sync("incoming_at", incoming_at_);
    archive.sync("subcode_address", subcode_address_);
    archive.sync("subcode_group", subcode_group_);
    std::uint32_t files = static_cast<std::uint32_t>(files_.size());
    archive.sync("files", files);
    constexpr std::uint32_t kMostFiles = 1 << 20;
    if (files > kMostFiles) {
      throw emu::StateError("saturn_cd: too many files");
    }
    files_.resize(files);
    for (File& file : files_) {
      archive.sync("file_address", file.address);
      archive.sync("file_size", file.size);
      archive.sync("unit", file.unit);
      archive.sync("gap", file.gap);
      archive.sync("number", file.number);
      archive.sync("attributes", file.attributes);
    }
    archive.sync("files_from", files_from_);
    archive.sync_array("music", std::span(music_));
    archive.sync("music_in", music_in_);
    archive.sync("music_count", music_count_);
    if (archive.is_reading()) {
      check_state();
    }
  });
}

// A state from elsewhere mustn't send it past its own memory.
void SaturnCd::check_state() const {
  std::array<bool, kSectors> seen{};
  std::size_t count = 0;
  const auto look = [&](const std::vector<std::uint8_t>& list) {
    for (const std::uint8_t index : list) {
      if (index >= kSectors || std::exchange(seen[index], true)) {
        throw emu::StateError("saturn_cd: a sector is in two places");
      }
      ++count;
    }
  };
  look(free_);
  for (const auto& heap : heaps_) {
    look(heap);
  }
  const bool last_free =
      incoming_.size() <= free_.size() && std::equal(incoming_.rbegin(), incoming_.rend(), free_.rbegin());
  if (count != kSectors || reserved_ != incoming_.size() || !last_free || transfer_heap_ >= kHeaps ||
      queue_in_ >= queue_.size() || queue_out_ >= queue_.size() || music_in_ >= kMusic || music_count_ > kMusic ||
      period_ <= 0 || buffer_at_ >= kRawSectorBytes || get_length_ > kRawSectorBytes || put_length_ > kRawSectorBytes ||
      put_length_ < kDataSectorBytes || get_length_ < kDataSectorBytes) {
    throw emu::StateError("saturn_cd: out of range");
  }
}

} // namespace vitrine::devices::optical
