// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/smpc/smpc.cpp, include/ymir/hw/smpc/smpc.hpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/saturn/controllers.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <vector>

namespace vitrine::cores::saturn {

// The Saturn's manager, "SMPC": a microcontroller that switches the processors on and off, has the clock and four bytes
// that a battery keeps, and asks the controllers. Its program isn't dumped; here are its commands as programs see them.
class Manager {
public:
  static constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

  // What it does to the rest of the console.
  class Console {
  public:
    virtual void manager_interrupt() = 0;
    virtual void pad_interrupt() = 0;
    virtual void latch_beam(int x, int y) = 0; // a gun's, past the picture with -1
    virtual void set_second_processor(bool on) = 0;
    virtual void set_sound_processor(bool on) = 0;
    virtual void reset_console() = 0;
    virtual void change_clock(bool faster) = 0; // for 352 dots, or back for 320
    virtual void raise_nmi() = 0;
    [[nodiscard]] virtual bool faster_clock() const = 0;

  protected:
    Console() = default;
    ~Console() = default;
    Console(const Console&) = default;
    Console& operator=(const Console&) = default;
  };

  // What the battery keeps: four bytes of the console's own program, and whether they and the clock have been set.
  using Kept = std::array<std::uint8_t, 5>;
  static constexpr std::size_t kOwnBytes = 4;

  explicit Manager(Console& console) : console_(console) {}

  void set_area(std::uint8_t area) { area_ = area; }
  // The clock, in seconds from 1970.
  void set_seconds(std::int64_t seconds) { seconds_ = seconds; }
  void count_second() { ++seconds_; }
  Kept& kept() { return kept_; }
  Socket& socket(std::size_t index) { return sockets_[index]; }

  void reset();
  void set_reset_button(bool down);

  // Its registers are bytes at the odd addresses from 20100001h.
  [[nodiscard]] std::uint8_t read(std::uint32_t address);
  void write(std::uint32_t address, std::uint8_t value, std::int64_t now);

  void run_to(std::int64_t now);
  [[nodiscard]] std::int64_t next_event() const { return std::min(due_, break_due_); }
  // About a millisecond before the picture's end, which is when it prefers to ask the controllers.
  void before_vblank();
  void vblank();
  [[nodiscard]] bool polled() const { return polled_; }
  void clear_polled() { polled_ = false; }

  void sync_state(emu::StateArchive& archive);

private:
  enum Command : std::uint8_t {
    kMasterOn = 0x00,
    kSlaveOn = 0x02,
    kSlaveOff = 0x03,
    kSoundOn = 0x06,
    kSoundOff = 0x07,
    kDriveOn = 0x08,
    kDriveOff = 0x09,
    kResetAll = 0x0D,
    kClock352 = 0x0E,
    kClock320 = 0x0F,
    kReport = 0x10,
    kSetTime = 0x16,
    kSetBytes = 0x17,
    kNmi = 0x18,
    kResetAllowed = 0x19,
    kResetForbidden = 0x1A,
  };

  void execute();
  void report();
  void report_status();
  void report_controllers();
  void stop_report();
  void exchange(std::size_t index);
  void set_time();

  Console& console_;
  std::array<Socket, 2> sockets_;
  Kept kept_{};
  std::int64_t seconds_ = 0;
  std::uint8_t area_ = 1;

  std::array<std::uint8_t, 7> in_{};
  std::array<std::uint8_t, 2> orders_{}; // the first of them, as they were with the command
  std::array<std::uint8_t, 32> out_{};
  std::uint8_t command_ = 0, status_ = 0x80, bus_ = 0;
  bool busy_ = false;
  std::array<std::uint8_t, 2> lines_{}, outputs_{};
  std::uint8_t direct_ = 0, latches_ = 0;
  bool reset_forbidden_ = true, reset_down_ = false;

  std::int64_t due_ = kNever, break_due_ = kNever;
  bool wants_controllers_ = false, waits_ = false; // for the best moment
  bool in_report_ = false, best_moment_ = false;
  std::uint8_t modes_ = 0;
  std::vector<std::uint8_t> bytes_; // the controllers', which may take several reports
  std::uint32_t sent_ = 0;
  bool polled_ = false;
};

} // namespace vitrine::cores::saturn
