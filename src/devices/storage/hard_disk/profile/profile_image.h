// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::devices {

class ProfileImageError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

// What an image was, so that a written disk goes back as the same thing. README.md describes them.
enum class ProfileFormat : std::uint8_t { kRaw, kDiskCopy, kBlu };

// The contents of an Apple ProFile or Widget hard disk: blocks of 532 bytes, the operating system's 20 tag bytes and
// then 512 of data. The image is never changed: the blocks the computer has written are kept beside it.
class ProfileImage {
public:
  static constexpr std::size_t kTagBytes = 20;
  static constexpr std::size_t kDataBytes = 512;
  static constexpr std::size_t kBlockBytes = kTagBytes + kDataBytes;
  static constexpr std::uint32_t kBlocks5Mb = 0x2600;
  static constexpr std::uint32_t kBlocks10Mb = 0x4c00;
  using Block = std::array<std::uint8_t, kBlockBytes>;

  // Throws ProfileImageError, with a reason for the user, if it isn't one.
  explicit ProfileImage(std::vector<std::uint8_t> file);
  // A disk with nothing on it.
  [[nodiscard]] static std::vector<std::uint8_t> blank(std::uint32_t blocks);
  // Whether a file is one, by its size and the marks in its first kilobyte or more, for telling it from other images.
  [[nodiscard]] static bool recognise(std::span<const std::uint8_t> head, std::uint64_t size);
  // Whether it could be one: a raw image that no system has been put on has nothing but its size.
  [[nodiscard]] static bool fits(std::span<const std::uint8_t> head, std::uint64_t size);

  [[nodiscard]] std::uint32_t blocks() const { return blocks_; }
  [[nodiscard]] ProfileFormat format() const { return format_; }

  // The block must be on the disk.
  void read(std::uint32_t block, std::span<std::uint8_t, kBlockBytes> data) const;
  void write(std::uint32_t block, std::span<const std::uint8_t, kBlockBytes> data);

  [[nodiscard]] bool has_writes() const { return !writes_.empty(); }
  // The disk as it now is, in its image's own format.
  [[nodiscard]] std::vector<std::uint8_t> contents() const;
  void sync_writes(emu::StateArchive& archive);

private:
  // Where a block's two parts are in the file.
  struct Place {
    std::size_t tag;
    std::size_t data;
  };
  [[nodiscard]] Place place(std::uint32_t block) const;

  std::vector<std::uint8_t> file_;
  ProfileFormat format_ = ProfileFormat::kRaw;
  bool data_first_ = false;  // a raw image whose blocks have their tags last
  std::uint32_t blocks_ = 0;
  std::map<std::uint32_t, Block> writes_;
};

} // namespace vitrine::devices
