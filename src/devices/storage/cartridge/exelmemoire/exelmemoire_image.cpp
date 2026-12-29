// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/cartridge/exelmemoire/exelmemoire_image.h"

#include <algorithm>
#include <array>

namespace vitrine::devices {
namespace {

constexpr std::size_t kHeader = 512, kRecords = 64, kRecordMark = 2, kRecordData = 256;
constexpr std::size_t kRecord = kRecordMark + kRecordData;
constexpr std::size_t kBackupSize = 34 * 512;
constexpr std::array<std::uint8_t, 6> kBackupMark{0xFD, 0x00, 0x00, 0x40, 0x01, 0x00};

constexpr std::uint8_t kStart = 0xAA, kStartWithTitle = 0x55, kBranch = 0x8C;
constexpr std::size_t kStartRoom = 16;

bool is_backup(std::span<const std::uint8_t> file) {
  return file.size() == kBackupSize && std::ranges::equal(file.first(kBackupMark.size()), kBackupMark);
}

} // namespace

std::vector<std::uint8_t> exelmemoire_contents(std::span<const std::uint8_t> file) {
  std::vector<std::uint8_t> memory;
  if (is_backup(file)) {
    memory.reserve(kExelmemoireVolume);
    for (std::size_t record = kRecords; record-- > 0;) {
      const auto data = file.subspan(kHeader + record * kRecord + kRecordMark, kRecordData);
      memory.insert(memory.end(), data.rbegin(), data.rend());
    }
    return memory;
  }
  const bool starts = !file.empty() && (file[0] == kStart || file[0] == kStartWithTitle || file[0] == kBranch);
  if (!file.empty() && !starts && file.size() + kStartRoom <= kExelmemoireVolume) {
    memory = {kStart, kBranch, 0x80, 0x10};
    memory.resize(kStartRoom);
  }
  memory.insert(memory.end(), file.begin(), file.end());
  return memory;
}

bool exelmemoire_wants_basic(std::span<const std::uint8_t> file) {
  const auto memory = exelmemoire_contents(file);
  return !memory.empty() && memory[0] == kBranch;
}

} // namespace vitrine::devices
