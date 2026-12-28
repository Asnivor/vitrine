// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: Altirra 4.40 src/Altirra/source/disk.cpp (the drives' SIO and mechanism timings), GPL-2.0-or-later,
//   Copyright (C) 2008-2016 Avery Lee

#pragma once

#include "devices/storage/floppy/formats/atari8/disk_image.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace vitrine::cores::atari800 {

using devices::atari8::DiskImage;
using devices::atari8::DiskSector;
using devices::atari8::DiskTrack;

// The drive a disk is in (docs/atari800.md, Disks): the 810 (single density, its own byte and step timing) or the
// 1050 (enhanced density as well, slower steps).
enum class DriveType : std::uint8_t { A810, A1050 };

// One SIO disk drive, emulated at its protocol: it takes command frames from the bus, answers with ACK, Complete or
// Error and data frames, timed as the drive's firmware and mechanism time them (its byte and bit rates, the
// FDC's delays, stepping, head settling, the disk's rotation and where each sector sits on its track). A copy-
// protected disk's image (ATX) brings its duplicate, missing, damaged and weak sectors and their positions.
struct DiskDrive {
  std::shared_ptr<DiskImage> disk;
  // the mechanism
  int track = 0;
  bool motor = false;
  std::uint64_t motor_off_at = 0;
  std::uint64_t steps = 0;  // steps taken, ever (for the drive's sounds)
  std::uint8_t fdc_status = 0;  // the controller's status after the last command (as the drive reads it)
  bool last_error = false;
  // a command under way
  int phase = 0;
  std::uint8_t command = 0;
  int sector = 0;
  std::uint64_t due = 0;
  int data_left = 0;  // bytes of a write's data frame still to come
  std::array<std::uint8_t, 260> buffer{};
  int buffered = 0;
};

// The SIO bus: the computer's serial data out (POKEY's sent bytes) and command line, the devices' answers driven
// onto its serial data in as bits at each device's own rate, and the disk drives D1-D4.
class SioBus {
public:
  void configure(int drives, DriveType type, std::uint32_t cpu_hz);
  void reset();

  // Each cycle: the command line (true: asserted, the PIA's CB2 low), and a byte POKEY finished sending.
  void tick(std::uint64_t now, bool command, bool sent, std::uint8_t byte);
  // The serial data in line the devices drive (true: mark, idle).
  [[nodiscard]] bool data_in() const { return level_; }

  [[nodiscard]] int drive_count() const { return static_cast<int>(drives_.size()); }
  [[nodiscard]] DiskDrive& drive(int i) { return drives_[static_cast<std::size_t>(i)]; }
  [[nodiscard]] const DiskDrive& drive(int i) const { return drives_[static_cast<std::size_t>(i)]; }
  [[nodiscard]] DriveType drive_type() const { return type_; }
  // Something on the bus is busy (a drive's light).
  [[nodiscard]] bool busy() const;

  void sync_state(emu::StateArchive& ar);

private:
  struct Timing {
    std::uint32_t bit = 93, byte = 949;   // a byte's bits, and start bit to start bit
    std::uint32_t ack = 1150;             // command frame to ACK
    std::uint32_t fdc = 5756;             // ACK to the controller's command
    std::uint32_t step = 9486;            // a track's step
    std::uint32_t settle = 17900;         // the head settling after a seek
    std::uint32_t post_read = 9192;       // a sector read to its Complete
    std::uint32_t status_setup = 555;     // a status command's ACK to its Complete
    std::uint32_t rotation = 372869;      // a revolution (288 rpm)
    std::uint32_t spin_up = 894886;       // the motor coming up to speed
    std::uint32_t motor_run = 5369319;    // the motor running on after the last command (3 s)
  };

  void command_frame(std::uint64_t now);
  void begin(DiskDrive& d, int index, std::uint64_t now);
  void step(DiskDrive& d, int index, std::uint64_t now);
  void send(std::uint64_t at, std::uint8_t byte);
  void send_frame(std::uint64_t at, std::span<const std::uint8_t> bytes, bool checksum);
  [[nodiscard]] std::uint64_t mechanism(DiskDrive& d, std::uint64_t at);
  [[nodiscard]] static std::uint8_t checksum(std::span<const std::uint8_t> bytes);

  DriveType type_ = DriveType::A810;
  std::uint32_t cpu_hz_ = 1789773;
  Timing t_;
  std::vector<DiskDrive> drives_;
  bool command_ = false;
  std::array<std::uint8_t, 5> frame_{};
  int frame_len_ = 0;
  int receiving_ = -1;  // the drive taking a data frame, or -1
  // the transmitter: queued bytes, each with its start bit's cycle
  struct TxByte {
    std::uint64_t at = 0;
    std::uint8_t value = 0;
  };
  std::array<TxByte, 280> tx_{};
  int tx_head_ = 0, tx_count_ = 0;
  bool level_ = true;
  std::uint32_t weak_seed_ = 0x12345678;  // the weak bits' noise
};

}  // namespace vitrine::cores::atari800
