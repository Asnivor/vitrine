// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/harddisk/chd/chd_disk.h"

#include <algorithm>
#include <cstdio>
#include <libchdr/chd.h>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::devices {
namespace {

constexpr std::uint32_t kCdFrame = 2352 + 96;

std::uint32_t be32(std::span<const std::uint8_t> d, std::size_t at) {
  return static_cast<std::uint32_t>(d[at] << 24 | d[at + 1] << 16 | d[at + 2] << 8 | d[at + 3]);
}

} // namespace

struct ChdDisk::State {
  std::uint64_t file_size = 0;
  Read source;
  std::uint64_t position = 0;
  chd_file* file = nullptr;
  std::uint64_t size = 0;
  std::vector<std::uint8_t> hunk;
  std::int64_t cached = -1;

  ~State() {
    if (file != nullptr) {
      chd_close(file);
    }
  }

  static std::uint64_t length(void* self) { return static_cast<State*>(self)->file_size; }
  static std::size_t fetch(void* buffer, std::size_t size, std::size_t count, void* self) {
    auto& s = *static_cast<State*>(self);
    const auto n = static_cast<std::size_t>(
        std::min<std::uint64_t>(size * count, s.file_size - std::min(s.position, s.file_size)));
    if (size == 0 || !s.source(s.position, {static_cast<std::uint8_t*>(buffer), n})) {
      return 0;
    }
    s.position += n;
    return n / size;
  }
  static int close(void*) { return 0; }
  static int seek(void* self, std::int64_t offset, int whence) {
    auto& s = *static_cast<State*>(self);
    const auto base = whence == SEEK_SET ? 0 : static_cast<std::int64_t>(whence == SEEK_CUR ? s.position : s.file_size);
    if (base + offset < 0) {
      return -1;
    }
    s.position = static_cast<std::uint64_t>(base + offset);
    return 0;
  }
};

bool ChdDisk::is_disk(std::span<const std::uint8_t> data) {
  if (data.size() < 80 ||
      std::string_view(reinterpret_cast<const char*>(data.data()), 8) != std::string_view("MComprHD")) {
    return false;
  }
  switch (be32(data, 12)) {
  case 1:
  case 2:
    return true; // before there were CDs in them
  case 3:
    return be32(data, 76) % kCdFrame != 0;
  case 4:
    return be32(data, 44) % kCdFrame != 0;
  default:
    return be32(data, 60) != kCdFrame;
  }
}

ChdDisk::ChdDisk(std::uint64_t file_size, Read read) : state_(std::make_unique<State>()) {
  static const core_file_callbacks kCallbacks{&State::length, &State::fetch, &State::close, &State::seek};
  auto& s = *state_;
  s.file_size = file_size;
  s.source = std::move(read);
  if (const auto error = chd_open_core_file_callbacks(&kCallbacks, &s, CHD_OPEN_READ, nullptr, &s.file);
      error != CHDERR_NONE) {
    s.file = nullptr;
    throw std::runtime_error(error == CHDERR_REQUIRES_PARENT
                                 ? "this CHD keeps only its differences from another, which it needs"
                                 : "this CHD is damaged, or newer than Vitrine knows");
  }
  const auto* header = chd_get_header(s.file);
  if (header->hunkbytes == 0 || header->hunkbytes % kCdFrame == 0) {
    throw std::runtime_error("this CHD isn't a hard disk's");
  }
  s.size = header->logicalbytes;
  s.hunk.resize(header->hunkbytes);
}

ChdDisk::~ChdDisk() = default;

std::uint64_t ChdDisk::size() const { return state_->size; }

bool ChdDisk::read(std::uint64_t offset, std::span<std::uint8_t> out) {
  auto& s = *state_;
  bool good = true;
  while (!out.empty()) {
    const auto number = offset / s.hunk.size();
    const auto within = static_cast<std::size_t>(offset % s.hunk.size());
    const auto count = std::min(out.size(), s.hunk.size() - within);
    if (offset < s.size && s.cached != static_cast<std::int64_t>(number)) {
      const bool read = chd_read(s.file, static_cast<std::uint32_t>(number), s.hunk.data()) == CHDERR_NONE;
      s.cached = read ? static_cast<std::int64_t>(number) : -1;
    }
    const bool have = offset + count <= s.size && s.cached == static_cast<std::int64_t>(number);
    if (have) {
      std::copy_n(s.hunk.begin() + static_cast<std::ptrdiff_t>(within), count, out.begin());
    } else {
      std::fill_n(out.begin(), count, std::uint8_t{0});
      good = false;
    }
    offset += count;
    out = out.subspan(count);
  }
  return good;
}

} // namespace vitrine::devices
