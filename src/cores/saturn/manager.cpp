// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/smpc/smpc.cpp, include/ymir/hw/smpc/smpc.hpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "cores/saturn/manager.h"

#include <chrono>
#include <cstddef>
#include <span>

namespace vitrine::cores::saturn {
namespace {

// In the SH-2s' clocks.
constexpr int kSoon = 200;         // about 7 microseconds; the manual has 30, with which some games fail
constexpr int kReportTime = 8'000; // 0.3 milliseconds
constexpr int kLong = 200'000;     // the console takes about 100 milliseconds for a reset
constexpr int kBreakTime = 100;

std::uint8_t to_bcd(int value) { return static_cast<std::uint8_t>(value / 10 << 4 | value % 10); }
int from_bcd(std::uint8_t value) { return (value >> 4) * 10 + (value & 15); }

} // namespace

void Manager::reset() {
  constexpr std::uint8_t kFirstAnswer = 0xF0; // which keeps a development kit's ROM from resetting for ever
  in_.fill(0);
  orders_.fill(0);
  out_.fill(0);
  out_.back() = kFirstAnswer;
  command_ = bus_ = 0;
  status_ = 0x80;
  busy_ = false;
  lines_.fill(0);
  outputs_.fill(0);
  direct_ = latches_ = 0;
  reset_forbidden_ = true;
  due_ = break_due_ = kNever;
  wants_controllers_ = waits_ = in_report_ = best_moment_ = false;
  modes_ = 0;
  bytes_.clear();
  sent_ = 0;
}

void Manager::set_reset_button(bool down) {
  if (down && !reset_down_ && !reset_forbidden_) {
    console_.raise_nmi();
  }
  reset_down_ = down;
}

void Manager::exchange(std::size_t index) {
  Socket& socket = sockets_[index];
  const bool latch = (latches_ >> index & 1) != 0;
  int x = 0, y = 0;
  constexpr std::uint8_t kSelect = 0x40;
  if (latch && ((lines_[index] | outputs_[index]) & kSelect) == 0 && socket.gun(x, y)) {
    console_.pad_interrupt();
    console_.latch_beam(x, y);
  }
  lines_[index] = socket.exchange(outputs_[index], lines_[index], latch);
  polled_ = true;
}

std::uint8_t Manager::read(std::uint32_t address) {
  address = (address & 0x7F) | 1;
  if (address >= 0x21 && address < 0x61) {
    return out_[(address - 0x21) / 2];
  }
  switch (address) {
  case 0x61:
    return status_;
  case 0x63:
    return static_cast<std::uint8_t>((busy_ ? 1 : 0) | (bus_ & 0xFE));
  case 0x75:
  case 0x77: {
    const std::size_t index = (address - 0x75) / 2;
    exchange(index);
    return static_cast<std::uint8_t>((lines_[index] & 0x7F) | (bus_ & 0x80));
  }
  default:
    return bus_;
  }
}

void Manager::write(std::uint32_t address, std::uint8_t value, std::int64_t now) {
  address = (address & 0x7F) | 1;
  bus_ = value;
  if (address < 0x0F) {
    in_[address / 2] = value;
    if (address != 1 || !in_report_) {
      return;
    }
    if ((value & 0x80) != 0) { // go on with the report
      busy_ = true;
      if (!waits_) {
        due_ = now + kReportTime;
      } else if (best_moment_) {
        report();
      }
    } else if ((value & 0x40) != 0) {
      break_due_ = now + kBreakTime;
    }
    return;
  }
  switch (address) {
  case 0x1F:
    if (due_ == kNever) {
      command_ = value;
      std::copy_n(in_.begin(), orders_.size(), orders_.begin());
      const bool slow = value == kResetAll || value == kClock352 || value == kClock320;
      due_ = now + (slow ? kLong : value == kReport ? kReportTime : kSoon);
    }
    break;
  case 0x63:
    busy_ = true;
    break;
  case 0x75:
  case 0x77:
    lines_[(address - 0x75) / 2] = value;
    exchange((address - 0x75) / 2);
    break;
  case 0x79:
  case 0x7B:
    outputs_[(address - 0x79) / 2] = value;
    break;
  case 0x7D:
    direct_ = value & 3;
    break;
  case 0x7F:
    latches_ = value & 3;
    exchange(0);
    exchange(1);
    break;
  default:
    break;
  }
}

void Manager::run_to(std::int64_t now) {
  if (break_due_ <= now) {
    break_due_ = kNever;
    stop_report();
  }
  if (due_ <= now) {
    due_ = kNever;
    execute();
  }
}

void Manager::execute() {
  out_.back() = command_;
  switch (command_) {
  case kSlaveOn:
    console_.set_second_processor(true);
    break;
  case kSlaveOff:
    console_.set_second_processor(false);
    break;
  case kSoundOn:
    console_.set_sound_processor(true);
    break;
  case kSoundOff:
    console_.set_sound_processor(false);
    break;
  case kResetAll:
    console_.reset_console();
    break;
  case kClock352:
    console_.change_clock(true);
    break;
  case kClock320:
    console_.change_clock(false);
    break;
  case kReport:
    report();
    return;
  case kSetTime:
    set_time();
    break;
  case kSetBytes:
    std::copy_n(in_.begin(), kOwnBytes, kept_.begin());
    kept_.back() = 1;
    break;
  case kNmi:
    console_.raise_nmi();
    break;
  case kResetAllowed:
    reset_forbidden_ = false;
    if (reset_down_) {
      console_.raise_nmi();
    }
    break;
  case kResetForbidden:
    reset_forbidden_ = true;
    break;
  default: // the first processor is on already, and the drive always
    break;
  }
  busy_ = false;
}

void Manager::report() {
  if (in_report_) {
    report_controllers();
  } else {
    // What was asked for when the command came: a program may write "stop" for its last report meanwhile.
    waits_ = (orders_[1] & 2) == 0;
    wants_controllers_ = (orders_[1] & 8) != 0;
    modes_ = orders_[1] >> 4;
    in_report_ = wants_controllers_;
    if (orders_[0] == 1) {
      report_status();
      if (in_report_ && (in_[0] & 0xC0) == 0x40) { // that "stop" now counts for this one
        in_report_ = waits_ = false;
        status_ &= 0x9F;
      }
    } else if (wants_controllers_) {
      if (waits_ && !best_moment_) {
        return;
      }
      report_controllers();
    }
  }
  busy_ = false;
  console_.manager_interrupt();
}

void Manager::report_status() {
  status_ = static_cast<std::uint8_t>(0x4F | (wants_controllers_ ? 0x20 : 0) | (reset_down_ ? 0x10 : 0));
  out_[0] = static_cast<std::uint8_t>((kept_.back() != 0 ? 0x80 : 0) | (reset_forbidden_ ? 0x40 : 0));
  const std::chrono::sys_seconds time{std::chrono::seconds(seconds_)};
  const auto day = std::chrono::floor<std::chrono::days>(time);
  const std::chrono::year_month_day date(day);
  const std::chrono::hh_mm_ss clock(time - day);
  const int year = static_cast<int>(date.year());
  out_[1] = to_bcd(year / 100);
  out_[2] = to_bcd(year % 100);
  out_[3] =
      static_cast<std::uint8_t>(std::chrono::weekday(day).c_encoding() << 4 | static_cast<unsigned>(date.month()));
  out_[4] = to_bcd(static_cast<int>(static_cast<unsigned>(date.day())));
  out_[5] = to_bcd(static_cast<int>(clock.hours().count()));
  out_[6] = to_bcd(static_cast<int>(clock.minutes().count()));
  out_[7] = to_bcd(static_cast<int>(clock.seconds().count()));
  out_[8] = 0;
  out_[9] = area_;
  out_[10] = static_cast<std::uint8_t>(0x34 | (console_.faster_clock() ? 0x40 : 0));
  out_[11] = 0;
  std::copy_n(kept_.begin(), kOwnBytes, out_.begin() + 12);
}

void Manager::report_controllers() {
  constexpr std::uint8_t kNoMore = 0xFF;
  const bool first = sent_ == 0;
  if (first) {
    bytes_.clear();
    sockets_[0].report(bytes_);
    sockets_[1].report(bytes_);
    polled_ = true;
  }
  const std::size_t count = std::min(out_.size(), bytes_.size() - sent_);
  std::copy_n(bytes_.begin() + sent_, count, out_.begin());
  std::fill(out_.begin() + static_cast<std::ptrdiff_t>(count), out_.end(), kNoMore);
  sent_ += static_cast<std::uint32_t>(count);
  if (sent_ == bytes_.size()) {
    in_report_ = waits_ = false;
    sent_ = 0;
  }
  status_ = static_cast<std::uint8_t>(0x80 | (first ? 0x40 : 0) | (in_report_ ? 0x20 : 0) | (reset_down_ ? 0x10 : 0) |
                                      modes_);
}

void Manager::stop_report() {
  in_report_ = false;
  sent_ = 0;
  status_ &= 0x9F;
  busy_ = false;
}

void Manager::before_vblank() {
  best_moment_ = true;
  if (waits_) {
    waits_ = false;
    if (busy_ && in_report_ && wants_controllers_) {
      out_.back() = kReport;
      report();
    }
  }
}

void Manager::vblank() {
  best_moment_ = false;
  if (in_report_) {
    stop_report();
  }
}

void Manager::set_time() {
  const std::chrono::year_month_day date{std::chrono::year{from_bcd(in_[0]) * 100 + from_bcd(in_[1])},
                                         std::chrono::month{static_cast<unsigned>(in_[2] & 15)},
                                         std::chrono::day{static_cast<unsigned>(from_bcd(in_[3]))}};
  if (date.ok()) {
    const auto day = std::chrono::sys_days(date).time_since_epoch();
    seconds_ = std::chrono::duration_cast<std::chrono::seconds>(day).count() + from_bcd(in_[4]) * 3600 +
               from_bcd(in_[5]) * 60 + from_bcd(in_[6]);
  }
}

void Manager::sync_state(emu::StateArchive& archive) {
  archive.section("saturn_manager", 2, [&] {
    for (Socket& socket : sockets_) {
      socket.sync_state(archive);
    }
    archive.sync_array("kept", std::span(kept_));
    archive.sync("seconds", seconds_);
    archive.sync_array("in", std::span(in_));
    archive.sync_array("orders", std::span(orders_));
    archive.sync_array("out", std::span(out_));
    archive.sync("command", command_);
    archive.sync("status", status_);
    archive.sync("bus", bus_);
    archive.sync("busy", busy_);
    archive.sync_array("lines", std::span(lines_));
    archive.sync_array("outputs", std::span(outputs_));
    archive.sync("direct", direct_);
    archive.sync("latches", latches_);
    archive.sync("reset_forbidden", reset_forbidden_);
    archive.sync("reset_down", reset_down_);
    archive.sync("due", due_);
    archive.sync("break_due", break_due_);
    archive.sync("wants_controllers", wants_controllers_);
    archive.sync("waits", waits_);
    archive.sync("in_report", in_report_);
    archive.sync("best_moment", best_moment_);
    archive.sync("modes", modes_);
    archive.sync_vector("bytes", bytes_);
    archive.sync("sent", sent_);
    archive.sync("polled", polled_);
    if (archive.is_reading() && sent_ > bytes_.size()) {
      throw emu::StateError("saturn_manager: more sent than there is");
    }
  });
}

} // namespace vitrine::cores::saturn
