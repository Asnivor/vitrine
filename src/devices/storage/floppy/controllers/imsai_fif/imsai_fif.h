// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/hard_sector_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>

namespace vitrine::devices {

// IMSAI's FIF floppy disk interface: a board with its own 8080 that takes orders at one port and does them by itself.
// An order names a descriptor in the computer's memory, which says what to do with which sector and where its bytes go;
// the board writes the result into it when it has finished. Up to four 8-inch drives of 77 tracks of 26 sectors of 128
// bytes. What its processor's program does is done here directly.
//
// Time is given in clocks of 2 MHz, the IMSAI's.
class ImsaiFif {
public:
  static constexpr int kClockHz = 2'000'000;
  static constexpr std::size_t kDrives = 4;
  static constexpr int kTracks = 77;
  static constexpr int kSectors = 26;
  static constexpr int kSectorBytes = 128;
  static constexpr HardSectorDisk::Layout kLayout{kTracks, 1, kSectors, kSectorBytes};

  // What the board writes into a descriptor.
  enum class Result : std::uint8_t {
    Done = 0x01,
    DriveNotReady = 0xA1,
    WriteProtected = 0xA2,
    NoSuchCommand = 0xB1,
    NoSuchTrack = 0xB2,
    NoSuchSector = 0xB3
  };

  struct Drive {
    std::shared_ptr<HardSectorDisk> disk;
    int cylinder = 0;
    std::uint64_t steps = 0; // tracks the head has moved, for its sound
  };
  // The computer's memory, which the board reads and writes for itself.
  struct Memory {
    std::function<std::uint8_t(std::uint16_t address)> read;
    std::function<void(std::uint16_t address, std::uint8_t value)> write;
  };

  explicit ImsaiFif(Memory memory);

  void reset();
  // The one port, &FD.
  void write(std::uint8_t value, std::int64_t now);
  // Does what is finished by then.
  void run_to(std::int64_t now);

  [[nodiscard]] bool busy() const { return active_ >= 0; }
  [[nodiscard]] Drive& drive(std::size_t index) { return drives_[index]; }
  [[nodiscard]] const Drive& drive(std::size_t index) const { return drives_[index]; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kDescriptors = 16;

  // A descriptor as it is in memory.
  struct Descriptor {
    int command = 0;
    int unit = 0; // a bit for each drive
    int track = 0;
    int sector = 0;
    std::uint16_t memory = 0;
  };

  [[nodiscard]] Descriptor read_descriptor(int number) const;
  void start_next(std::int64_t now);
  [[nodiscard]] Result carry_out(const Descriptor& descriptor);
  void restore(int units);

  Memory memory_;
  std::array<Drive, kDrives> drives_;
  std::array<std::uint16_t, kDescriptors> addresses_{};
  int address_bytes_ = 0;      // still to come at the port
  int address_of_ = 0;         // the descriptor they are for
  std::uint8_t protected_ = 0; // a bit for each drive the computer has asked not to be written to
  std::uint16_t waiting_ = 0;  // a bit for each descriptor to be done
  int active_ = -1;            // the one being done
  std::int64_t done_ = 0;      // and when it is
};

} // namespace vitrine::devices
