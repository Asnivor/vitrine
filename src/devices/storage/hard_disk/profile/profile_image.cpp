// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/hard_disk/profile/profile_image.h"

#include <algorithm>
#include <optional>
#include <string_view>

namespace vitrine::devices {
namespace {

constexpr std::size_t kDiskCopyHeader = 84;
constexpr std::size_t kDiskCopyMagic = 82;  // the bytes 01 00
constexpr std::size_t kDiskCopyData = 64;   // the lengths of the data and of the tags
constexpr std::size_t kDiskCopyTags = 68;
constexpr std::size_t kDiskCopyDataSum = 72;
constexpr std::size_t kDiskCopyTagSum = 76;
constexpr std::string_view kBluMark = "Lisa HD Img";
constexpr std::uint32_t kInterleaveRun = 32;
constexpr std::size_t kFileIdOffset = 4;       // of the tag, where the boot block has AAAA
constexpr std::size_t kLargestPadding = 2048;  // what a transfer program leaves after the last block

std::uint32_t big_endian(std::span<const std::uint8_t> bytes, std::size_t at) {
  return (std::uint32_t{bytes[at]} << 24) | (std::uint32_t{bytes[at + 1]} << 16) | (std::uint32_t{bytes[at + 2]} << 8) |
         bytes[at + 3];
}
void put_big_endian(std::span<std::uint8_t> bytes, std::size_t at, std::uint32_t value) {
  for (std::size_t i = 0; i < 4; ++i) {
    bytes[at + i] = static_cast<std::uint8_t>(value >> (24 - 8 * i));
  }
}

bool is_boot_tag(std::span<const std::uint8_t> file, std::size_t at) {
  return file[at + kFileIdOffset] == 0xaa && file[at + kFileIdOffset + 1] == 0xaa;
}

// The Lisa's software asks for its blocks five apart, as the disk itself doesn't space them. The Lisa Emulator Project's
// DiskCopy images and the Basic Lisa Utility's hold them in the software's order, so this undoes it. The page numbers in
// the tags of the Office System's loader, which stand in sequence in such images, show the order.
std::uint32_t interleaved(std::uint32_t block) {
  static constexpr std::uint8_t kPlace[kInterleaveRun] = {0,  13, 10, 7,  4,  1,  14, 11, 8,  5,  2,
                                                          15, 12, 9,  6,  3,  16, 29, 26, 23, 20, 17,
                                                          30, 27, 24, 21, 18, 31, 28, 25, 22, 19};
  return block - block % kInterleaveRun + kPlace[block % kInterleaveRun];
}

// DiskCopy's: every word is added, and the sum then turned right by one.
std::uint32_t diskcopy_sum(std::span<const std::uint8_t> bytes) {
  std::uint32_t sum = 0;
  for (std::size_t i = 0; i + 1 < bytes.size(); i += 2) {
    sum += (std::uint32_t{bytes[i]} << 8) | bytes[i + 1];
    sum = (sum >> 1) | (sum << 31);
  }
  return sum;
}

struct Shape {
  ProfileFormat format;
  std::uint32_t blocks;
};

bool is_disk_size(std::size_t blocks) {
  return blocks == ProfileImage::kBlocks5Mb || blocks == ProfileImage::kBlocks10Mb;
}

// From the start of the file and its whole size.
std::optional<Shape> find_shape(std::span<const std::uint8_t> file, std::uint64_t size) {
  constexpr std::size_t kBlock = ProfileImage::kBlockBytes;
  constexpr std::size_t kData = ProfileImage::kDataBytes;
  if (file.size() >= kDiskCopyHeader && file[kDiskCopyMagic] == 1 && file[kDiskCopyMagic + 1] == 0) {
    const std::size_t blocks = big_endian(file, kDiskCopyData) / kData;
    if (is_disk_size(blocks) && big_endian(file, kDiskCopyTags) == blocks * ProfileImage::kTagBytes &&
        size >= kDiskCopyHeader + blocks * kBlock) {
      return Shape{ProfileFormat::kDiskCopy, static_cast<std::uint32_t>(blocks)};
    }
  }
  if (file.size() > kBlock &&
      std::ranges::equal(file.subspan(kData, kBluMark.size()), kBluMark,
                         [](std::uint8_t byte, char letter) { return byte == static_cast<std::uint8_t>(letter); })) {
    const std::uint64_t held = (size - kBlock) / kBlock;
    for (const std::uint32_t blocks : {ProfileImage::kBlocks10Mb, ProfileImage::kBlocks5Mb}) {
      if (held >= blocks) {
        return Shape{ProfileFormat::kBlu, blocks};
      }
    }
  }
  for (const std::uint32_t blocks : {ProfileImage::kBlocks5Mb, ProfileImage::kBlocks10Mb}) {
    if (size >= blocks * kBlock && size <= blocks * kBlock + kLargestPadding) {
      return Shape{ProfileFormat::kRaw, blocks};
    }
  }
  return std::nullopt;
}

} // namespace

ProfileImage::ProfileImage(std::vector<std::uint8_t> file) : file_(std::move(file)) {
  const auto shape = find_shape(file_, file_.size());
  if (!shape) {
    throw ProfileImageError("This isn't an image of a 5 MB or 10 MB ProFile hard disk with its tag bytes.");
  }
  format_ = shape->format;
  blocks_ = shape->blocks;
  data_first_ = format_ == ProfileFormat::kRaw && !is_boot_tag(file_, 0) && is_boot_tag(file_, kDataBytes);
}

std::vector<std::uint8_t> ProfileImage::blank(std::uint32_t blocks) {
  return std::vector<std::uint8_t>(blocks * kBlockBytes, 0);
}

bool ProfileImage::fits(std::span<const std::uint8_t> head, std::uint64_t size) {
  return find_shape(head, size).has_value();
}

bool ProfileImage::recognise(std::span<const std::uint8_t> head, std::uint64_t size) {
  const auto shape = find_shape(head, size);
  if (!shape) {
    return false;
  }
  return shape->format != ProfileFormat::kRaw ||
         (head.size() >= kBlockBytes && (is_boot_tag(head, 0) || is_boot_tag(head, kDataBytes)));
}

ProfileImage::Place ProfileImage::place(std::uint32_t block) const {
  switch (format_) {
  case ProfileFormat::kDiskCopy: {
    const std::size_t at = interleaved(block);
    return {kDiskCopyHeader + blocks_ * kDataBytes + at * kTagBytes, kDiskCopyHeader + at * kDataBytes};
  }
  case ProfileFormat::kBlu: {
    const std::size_t at = (std::size_t{interleaved(block)} + 1) * kBlockBytes;  // the first describes the disk
    return {at + kDataBytes, at};
  }
  default: {
    const std::size_t at = block * kBlockBytes;
    return data_first_ ? Place{at + kDataBytes, at} : Place{at, at + kTagBytes};
  }
  }
}

void ProfileImage::read(std::uint32_t block, std::span<std::uint8_t, kBlockBytes> data) const {
  if (const auto written = writes_.find(block); written != writes_.end()) {
    std::ranges::copy(written->second, data.begin());
    return;
  }
  const Place at = place(block);
  const std::span<const std::uint8_t> file(file_);
  std::ranges::copy(file.subspan(at.tag, kTagBytes), data.begin());
  std::ranges::copy(file.subspan(at.data, kDataBytes), data.begin() + kTagBytes);
}

void ProfileImage::write(std::uint32_t block, std::span<const std::uint8_t, kBlockBytes> data) {
  std::ranges::copy(data, writes_[block].begin());
}

std::vector<std::uint8_t> ProfileImage::contents() const {
  std::vector<std::uint8_t> result = file_;
  for (const auto& [block, bytes] : writes_) {
    const Place at = place(block);
    const auto data = std::span(bytes);
    std::ranges::copy(data.first(kTagBytes), result.begin() + static_cast<std::ptrdiff_t>(at.tag));
    std::ranges::copy(data.subspan(kTagBytes), result.begin() + static_cast<std::ptrdiff_t>(at.data));
  }
  if (format_ == ProfileFormat::kDiskCopy) {
    const std::span<const std::uint8_t> all(result);
    const std::size_t data_bytes = blocks_ * kDataBytes;
    const std::uint32_t data_sum = diskcopy_sum(all.subspan(kDiskCopyHeader, data_bytes));
    // the first sector's tags aren't in the sum
    constexpr std::size_t kFirstTag = 12;
    const std::uint32_t tag_sum = diskcopy_sum(
        all.subspan(kDiskCopyHeader + data_bytes + kFirstTag, blocks_ * kTagBytes - kFirstTag));
    put_big_endian(result, kDiskCopyDataSum, data_sum);
    put_big_endian(result, kDiskCopyTagSum, tag_sum);
  }
  return result;
}

void ProfileImage::sync_writes(emu::StateArchive& archive) {
  archive.section("ProfileImage", 1, [&] {
    auto count = static_cast<std::uint32_t>(writes_.size());
    archive.sync("Count", count);
    if (archive.is_reading()) {
      writes_.clear();
      for (std::uint32_t i = 0; i < count; ++i) {
        std::uint32_t block = 0;
        archive.sync("Block", block);
        archive.sync_array("Data", std::span(writes_[block]));
      }
      return;
    }
    for (auto& [number, bytes] : writes_) {
      std::uint32_t block = number;
      archive.sync("Block", block);
      archive.sync_array("Data", std::span(bytes));
    }
  });
}

} // namespace vitrine::devices
