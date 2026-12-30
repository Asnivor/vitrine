// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont
// Derived from: MAME @ db241df3f0
//               src/mame/apple/macadb.cpp (as of MAME 0.200: the states and the shifting), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/io/adb/adb_device.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The Desktop Bus transceiver of the Macintosh SE and II (342S0440, a PIC 1654S), by what it does: Vitrine has no copy
// of its program. Two state lines from the VIA (ST0, ST1) say which part of a transaction is wanted; bytes go to and
// from the VIA's shift register under this chip's clock; /INT tells of a timeout or of a service request. See
// README.md.
class AdbTransceiver {
public:
  // The states, by ST1 and ST0.
  enum State : std::uint8_t { kCommand = 0, kEven = 1, kOdd = 2, kIdle = 3 };

  void connect(int index, AdbDevice* device) { devices_[static_cast<std::size_t>(index)] = device; }
  void reset();

  void set_state(std::uint8_t state);
  // Runs it for so many clocks of the machine's `frequency`, with the data line as the VIA drives it.
  void advance(int clocks, int frequency, bool data);

  [[nodiscard]] bool clock_line() const { return clock_; }
  [[nodiscard]] bool data_line() const { return data_; }
  [[nodiscard]] bool interrupt() const { return interrupt_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kDevices = 2;
  enum class Shift : std::uint8_t { kNone, kToComputer, kFromComputer };

  void step();
  void start_shift(Shift direction, std::uint8_t byte);
  void shifted();
  void run_command();
  void send_next();
  void poll();
  [[nodiscard]] AdbDevice* find(int address) const;
  [[nodiscard]] bool others_request(const AdbDevice* asked) const;

  std::array<AdbDevice*, kDevices> devices_{};

  std::int64_t phase_ = 0;  // microseconds owed, times the frequency
  std::uint8_t state_ = kIdle;
  Shift shift_ = Shift::kNone;
  std::uint8_t shift_byte_ = 0;
  std::uint8_t half_bits_ = 0;    // half clocks still to come
  std::uint8_t command_ = 0;
  std::uint8_t last_talk_ = 0;    // the Talk that idle time repeats (0: none yet)
  std::array<std::uint8_t, 2> buffer_{};
  std::uint8_t size_ = 0;
  std::uint8_t position_ = 0;
  bool listening_ = false;
  bool service_ = false;          // another device pulled the stop bit
  bool wanted_ = false;           // a byte is due once the bus is done
  std::int32_t wait_ = 0;         // microseconds until the next step
  std::int32_t bus_ = 0;          // microseconds that the bus is still busy for
  std::int32_t poll_ = 0;         // microseconds until the next poll
  bool clock_ = true;
  bool data_ = true;
  bool data_in_ = true;
  bool interrupt_ = false;
};

} // namespace vitrine::devices
