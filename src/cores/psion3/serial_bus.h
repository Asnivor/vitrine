// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Nigel Barnes
// Derived from: MAME @ db241df3f0
//               src/devices/machine/psion_asic2.cpp, psion_asic5.cpp, psion_ssd.cpp and psion_asic3.cpp (the
//   protocol, the chips' registers, the disks' information bytes)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::cores::psion3 {

// Everything outside the computer proper hangs on Psion's own serial bus: the machine sends a frame of twelve bits, and
// a device on a selected channel takes it or answers it. A control frame says what the data frames after it are.
enum class Frame : std::uint8_t { Null, Control, Data };

class SerialDevice {
public:
  virtual ~SerialDevice() = default;
  virtual void take(Frame frame, std::uint8_t value) = 0;
  [[nodiscard]] virtual std::uint8_t answer() = 0;
};

class SerialBus {
public:
  static constexpr std::size_t kChannels = 8;

  void attach(std::size_t channel, SerialDevice& device) { devices_[channel] = &device; }

  // `channels`: a bit for each that is selected.
  void send(unsigned channels, Frame frame, std::uint8_t value) {
    for (std::size_t channel = 0; channel < kChannels; ++channel) {
      if (((channels >> channel) & 1) != 0 && devices_[channel] != nullptr) {
        devices_[channel]->take(frame, value);
      }
    }
  }
  [[nodiscard]] std::uint8_t receive(unsigned channels) {
    unsigned value = 0;
    for (std::size_t channel = 0; channel < kChannels; ++channel) {
      if (((channels >> channel) & 1) != 0 && devices_[channel] != nullptr) {
        value |= devices_[channel]->answer();
      }
    }
    return static_cast<std::uint8_t>(value);
  }

private:
  std::array<SerialDevice*, kChannels> devices_{};
};

// What is on a Solid State Disk: flash memory, which only Psion's own programmer and formatter write, or RAM with a
// battery of its own.
struct DiskImage {
  static constexpr std::size_t kSmallest = 0x10000;
  static constexpr std::size_t kLargest = 0x800000;

  std::vector<std::uint8_t> bytes;
  bool flash = false;
  bool changed = false;

  [[nodiscard]] static bool fits(std::size_t size) {
    return size >= kSmallest && size <= kLargest && (size & (size - 1)) == 0;
  }
  // An image from a file; its first word tells a flash disk.
  [[nodiscard]] static DiskImage from_file(std::vector<std::uint8_t> bytes);
  [[nodiscard]] static DiskImage new_ram(std::size_t size);

  void sync_state(emu::StateArchive& archive);
};

// A drive for a Solid State Disk: the disk's ASIC5, in its pack mode, turns frames into an address and bytes.
class DiskDrive final : public SerialDevice {
public:
  // The disk that is in, or null. It isn't the drive's.
  void insert(DiskImage* disk);
  [[nodiscard]] const DiskImage* disk() const { return disk_; }

  void reset();
  void take(Frame frame, std::uint8_t value) override;
  [[nodiscard]] std::uint8_t answer() override;

  void sync_state(emu::StateArchive& archive);

private:
  enum PortB : std::uint8_t { kCounter = 0, kLatch = 1 };

  [[nodiscard]] int port_b_mode() const { return (mode_ >> 1) & 3; }
  void count() {
    if (port_b_mode() == kCounter) {
      ++low_;
    }
  }
  [[nodiscard]] std::size_t address() const;

  DiskImage* disk_ = nullptr;
  std::uint8_t information_ = 0; // the pins that say how large it is, and of what
  int width_ = 0;                // address lines of each of its chips
  std::uint8_t control_ = 0;
  std::uint8_t mode_ = 0;
  bool high_next_ = false; // ports D and C are written in turn
  std::uint8_t low_ = 0;   // port B, the address's low byte: a counter
  std::uint8_t middle_ = 0;
  std::uint8_t high_ = 0;
};

// The power supply's converter, which tells how good the batteries are, and on the MC where the touchpad is touched.
class PowerSupply final : public SerialDevice {
public:
  enum class Kind : std::uint8_t { Asic5, Asic3 }; // the MC's, with an ASIC5, and the HC's
  explicit PowerSupply(Kind kind) : kind_(kind) {}

  void set_touch(std::uint16_t value) { touch_ = value; }

  void reset();
  void take(Frame frame, std::uint8_t value) override;
  [[nodiscard]] std::uint8_t answer() override;

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] std::uint16_t convert() const;

  Kind kind_;
  std::uint8_t control_ = 0;
  std::uint8_t source_ = 0;
  bool high_byte_ = false;
  std::uint16_t touch_ = 0;
};

} // namespace vitrine::cores::psion3
