// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::zx81 {

// The Larken LDOS disk system for the ZX81, as the LDOS ROM at &3800-&3FFF uses it.
//
// The ROM was disassembled, as no schematic is known. It bit-bangs the drive's stepper through port
// &45 (the manual's port 69) and moves whole tracks of 1,984 bytes through the 2K buffer at
// &3000-&37FF, so an image is the 80 logical tracks in order: track n is cylinder n>>1 and side
// n&1 (Settrk at &39BA steps track>>1 and uses bit 0 for side select; Nexttrk at &39AB steps when
// the old track number is odd). Each track is the ROM's 24-byte header plus its 1,960 data bytes
// (Loadbuffer &38D2 reads 0x7C0 bytes at &3040; Savebuffer &3943 writes them).
inline constexpr int kLarkenTracks = 80;
inline constexpr int kLarkenCylinders = kLarkenTracks / 2;
inline constexpr int kLarkenTrackBytes = 1984;
inline constexpr int kLarkenImageBytes = kLarkenTracks * kLarkenTrackBytes;
inline constexpr int kLarkenBufferBytes = 0x800;

bool is_larken_image(std::span<const std::uint8_t> image);
std::vector<std::uint8_t> blank_larken_image();

struct LarkenFile {
  std::string name;
  std::vector<int> tracks; // 1-79, in the order the directory cell lists them
  int blocks = 0;          // the directory's block count: its track-list bytes
  int size = 0;            // the sum of the tracks' header lengths, when their headers are there
};

struct LarkenDirectory {
  std::vector<LarkenFile> files;
  int free_tracks = 0;
};

// The catalogue on track 0: its 80-byte track map and 52 name cells, decoded as LDOS DIRECTORY
// shows them. An image of the wrong size gives an empty directory.
LarkenDirectory read_larken_directory(std::span<const std::uint8_t> image);

// One inserted disk image, its writes, and the bookkeeping that keeps MediaBay::written and
// savestates right.
class LarkenDisk {
public:
  LarkenDisk();
  explicit LarkenDisk(std::vector<std::uint8_t> image);

  [[nodiscard]] const std::vector<std::uint8_t>& image() const { return image_; }
  [[nodiscard]] std::uint8_t read_byte(int track, int offset) const;
  void write_byte(int track, int offset, std::uint8_t value);

  bool write_protected = false;
  [[nodiscard]] bool has_writes() const;
  // Counts changes for the disk panel's cached report. Not part of the state.
  [[nodiscard]] std::uint64_t changes() const { return changes_; }

  // Write protection and the tracks written since the image went in, for savestates.
  void sync_state(emu::StateArchive& ar);
  void sync_writes(emu::StateArchive& ar);

private:
  void revert_writes();

  std::vector<std::uint8_t> image_;
  std::array<std::vector<std::uint8_t>, kLarkenTracks> originals_; // valid where written_[t]
  std::array<bool, kLarkenTracks> written_{};
  std::uint64_t changes_ = 0;
};

// The Larken controller board's I/O registers as the LDOS ROM drives them. The ports decode the
// low address byte only: the ROM's OUT (n),A puts A on the high byte, so the same register is
// reached with different high bytes. All the ports are odd.
class LarkenController {
public:
  // The ROM writes the pair 0x03, 0x14 to &41 before every track read or write (&38E9, &3949);
  // the chip's exact command encoding is undocumented, so the model begins the transfer on the
  // pair. Bit 0 of a read is "a byte is ready to read" and bit 1 "ready for the next byte to
  // write" (&38F7, &3967).
  static constexpr std::uint16_t kCommandPort = 0x41;
  // Status, read only (&38F1, &3961, &3998, &39C1, &3D75): bit 0 write protect, bit 1 track
  // window, bit 3 track 0, bit 4 ready.
  static constexpr std::uint16_t kStatusPort = 0x43;
  // Drive latch, write only (the manual's port 69; &3996, &39BC, &39E2): bit 0 step pulse, bit 1
  // direction, bit 2 side select, bit 3 motor on, bit 4 write enable.
  static constexpr std::uint16_t kDrivePort = 0x45;
  // The track byte stream (&38FF, &3970).
  static constexpr std::uint16_t kDataPort = 0x49;
  // Drive select (the manual's port 87, through the outport routine at &3FF6): 0 picks drive 1,
  // 2 picks drive 2.
  static constexpr std::uint16_t kSelectPort = 0x57;

  static constexpr std::uint8_t kStepPulse = 0x01;
  static constexpr std::uint8_t kStepDirection = 0x02; // set: toward higher cylinders
  static constexpr std::uint8_t kSide = 0x04;
  static constexpr std::uint8_t kMotor = 0x08;
  static constexpr std::uint8_t kWriteEnable = 0x10;
  static constexpr std::uint8_t kReadReady = 0x01;
  static constexpr std::uint8_t kWriteReady = 0x02;
  static constexpr std::uint8_t kWriteProtected = 0x01;
  static constexpr std::uint8_t kTrackWindow = 0x02;
  static constexpr std::uint8_t kTrackZero = 0x08;
  static constexpr std::uint8_t kReady = 0x10;
  // How long after the ROM's side/motor setup write (&3985) the model opens the track window.
  // The ROM waits for bit 1 to go low and then high before it sends a command, as a drive waits
  // for its index pulse.
  static constexpr std::int64_t kIndexDelay = 1024;

  LarkenController();

  void reset();
  void bind_disk(int drive, LarkenDisk* disk) { disks_[static_cast<std::size_t>(drive)] = disk; }
  [[nodiscard]] std::uint8_t read(std::uint16_t port, std::int64_t cycle);
  void write(std::uint16_t port, std::uint8_t value, std::int64_t cycle);

  [[nodiscard]] bool motor_on() const { return (latch_ & kMotor) != 0; }
  [[nodiscard]] bool motor_on(int drive) const { return drive == selected_drive_ && (latch_ & kMotor) != 0; }
  [[nodiscard]] int cylinder(int drive) const { return cylinder_[static_cast<std::size_t>(drive)]; }
  [[nodiscard]] std::uint64_t steps(int drive) const { return steps_[static_cast<std::size_t>(drive)]; }
  [[nodiscard]] std::uint64_t bumps(int drive) const { return bumps_[static_cast<std::size_t>(drive)]; }

  void sync_state(emu::StateArchive& ar);

private:
  [[nodiscard]] LarkenDisk* disk() const { return disks_[static_cast<std::size_t>(selected_drive_)]; }
  [[nodiscard]] bool write_enabled() const { return (latch_ & kWriteEnable) != 0; }
  void step(bool inward);
  void begin_transfer();
  void end_transfer();

  std::array<LarkenDisk*, 2> disks_{};
  std::uint8_t latch_ = 0;
  std::uint8_t last_command_ = 0;
  int selected_drive_ = 0;
  std::array<int, 2> cylinder_{};
  std::array<std::uint64_t, 2> steps_{};
  std::array<std::uint64_t, 2> bumps_{};
  bool window_ = false;
  std::int64_t window_cycle_ = 0;
  bool transfer_ = false;
  int transfer_index_ = 0;
  int active_track_ = 0;
};

} // namespace vitrine::cores::zx81
