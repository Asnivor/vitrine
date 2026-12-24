// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/hard_disk/profile/profile_image.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>

namespace vitrine::devices {

// Apple's ProFile hard disk as its host sees it, on eight data lines and four of control. See README.md for the
// conversation. Times are counts of the machine's clock.
class ProfileDrive {
public:
  explicit ProfileDrive(std::uint32_t clock) : clock_(clock) {}

  // The disk inside, or none: then the drive isn't there at all.
  void attach(std::shared_ptr<ProfileImage> image) { image_ = std::move(image); }
  [[nodiscard]] const std::shared_ptr<ProfileImage>& image() const { return image_; }
  [[nodiscard]] bool connected() const { return image_ != nullptr; }

  // Power on, or the PRES line.
  void reset(std::uint64_t now);

  // CMD, with what the host has on the data lines as it changes.
  void set_command(bool active, std::uint8_t bus, std::uint64_t now);
  // PSTRB: the host has taken the byte on the lines, or (`write`) has put one there.
  void strobe(bool write, std::uint8_t bus, std::uint64_t now);

  // The byte that the drive puts on the lines when they point at the host.
  [[nodiscard]] std::uint8_t data() const;
  // BSY is false.
  [[nodiscard]] bool ready(std::uint64_t now) const { return now >= ready_time_ && !(waiting_ && now >= answer_time_); }
  // When ready() next changes by itself, or kNever.
  [[nodiscard]] std::uint64_t next_change(std::uint64_t now) const;

  static constexpr std::uint64_t kNever = ~std::uint64_t{0};

  // Blocks read and written since power on, for a drive light. Not state.
  [[nodiscard]] std::uint64_t accesses() const { return accesses_; }

  void sync_state(emu::StateArchive& archive);

private:
  // What the drive will do at the next exchange of CMD, which is also the byte it answers with.
  enum class Phase : std::uint8_t {
    kIdle = 1,         // take a command
    kRead = 2,         // do a read
    kWriteData = 3,    // take a block to write
    kVerifyData = 4,   // take a block to write and check
    kWrite = 6,        // write it
  };
  enum class Transfer : std::uint8_t { kNone, kCommand, kBlockIn, kOut };

  static constexpr std::size_t kStatusBytes = 4;
  static constexpr std::size_t kCommandBytes = 6;

  void begin(std::uint64_t now);
  void do_read(std::uint64_t now);
  void do_write(std::uint64_t now);
  void fill_identity();
  [[nodiscard]] std::uint32_t block_number() const;
  [[nodiscard]] std::uint64_t arrival(std::uint32_t block, std::uint64_t now);
  [[nodiscard]] std::uint64_t microseconds(std::uint64_t count) const { return count * clock_ / 1'000'000; }

  std::uint32_t clock_;
  std::shared_ptr<ProfileImage> image_;

  Phase phase_ = Phase::kIdle;
  Transfer transfer_ = Transfer::kNone;
  bool waiting_ = false;           // CMD is active
  bool verify_ = false;
  std::uint64_t answer_time_ = 0;  // when it goes busy to answer CMD
  std::uint64_t ready_time_ = 0;   // when it is ready again
  std::uint32_t index_ = 0;        // of the transfer
  int cylinder_ = 0;
  std::array<std::uint8_t, kCommandBytes> command_{};
  std::array<std::uint8_t, kStatusBytes> status_{};
  ProfileImage::Block block_{};
  std::uint64_t accesses_ = 0;
};

} // namespace vitrine::devices
