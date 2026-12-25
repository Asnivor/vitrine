// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/floppy/media/hard_sector_disk.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace vitrine::devices {

// Heath's H-17 disk controller, the H-88-1 card of the H89 and the WH8-17's half in the H8: a shift register that knows
// one sync character (AMI's S2350), a latch for the drives' wires, and nothing else. The computer's ROM counts the
// holes and checks the sectors itself. Up to three 5.25-inch drives of ten hard sectors.
//
// It is run in clocks of the computer, 2.048 MHz, sixteen to a bit.
class H17Controller {
public:
  static constexpr int kClockHz = 2'048'000;
  static constexpr int kClocksPerBit = 16;
  static constexpr std::size_t kDrives = 3;

  struct Drive {
    std::shared_ptr<HardSectorDisk> disk;
    int cylinder = 0;
    std::uint64_t steps = 0; // tracks the head has moved, for its sound
  };

  void reset();
  void run_to(std::int64_t clock);

  // Four registers: data, status (and the fill character), sync, and the drives' latch.
  [[nodiscard]] std::uint8_t read(int address);
  void write(int address, std::uint8_t value);
  // The second side, on a wire of the computer's.
  void set_side(int side) { side_ = side; }

  // The 1K of RAM beside the controller's ROM can be written.
  [[nodiscard]] bool ram_writable() const { return ram_writable_; }
  [[nodiscard]] bool motor() const { return motor_; }
  [[nodiscard]] int selected() const { return selected_; } // -1 for none
  [[nodiscard]] Drive& drive(std::size_t index) { return drives_[index]; }
  [[nodiscard]] const Drive& drive(std::size_t index) const { return drives_[index]; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kTurnBits = kClockHz / kClocksPerBit / 5; // 300 turns a minute

  void write_latch(std::uint8_t value);
  [[nodiscard]] std::uint8_t drive_status() const;
  [[nodiscard]] bool hole() const;
  [[nodiscard]] int position() const { return static_cast<int>(bits_ % kTurnBits); }
  [[nodiscard]] Drive* turning_drive();
  void pass_bit();
  void receive_bit(bool value);
  [[nodiscard]] bool next_sent_bit();

  std::array<Drive, kDrives> drives_;
  std::int64_t bits_ = 0; // that have passed since the start
  int selected_ = -1;
  int side_ = 0;
  bool motor_ = false;
  bool stepping_ = false;
  bool write_gate_ = false;
  bool ram_writable_ = false;

  // the shift register
  std::uint8_t sync_ = 0;
  std::uint8_t receive_shift_ = 0;
  std::uint8_t received_ = 0;
  int receive_count_ = 0;
  bool searching_ = false;
  bool in_sync_ = false;
  bool sync_found_ = false;
  bool available_ = false;
  bool overrun_ = false;
  std::uint8_t fill_ = 0;
  std::uint8_t holding_ = 0xFF;
  std::uint8_t send_shift_ = 0xFF;
  int send_count_ = 0;
  bool holding_empty_ = true;
  bool fill_sent_ = false;
};

} // namespace vitrine::devices
