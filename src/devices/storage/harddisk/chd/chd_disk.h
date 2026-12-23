// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <span>

namespace vitrine::devices {

// A hard disk in a CHD (README.md), read as it is needed.
class ChdDisk {
public:
  // Fills `out` from the file's `offset`; false if it can't.
  using Read = std::function<bool(std::uint64_t offset, std::span<std::uint8_t> out)>;

  // Throws std::runtime_error, for the user, if it isn't a hard disk's CHD or needs another to be read.
  ChdDisk(std::uint64_t file_size, Read read);
  ~ChdDisk();
  ChdDisk(const ChdDisk&) = delete;
  ChdDisk& operator=(const ChdDisk&) = delete;

  // By the start of the file (124 bytes): a CHD of anything but a CD.
  [[nodiscard]] static bool is_disk(std::span<const std::uint8_t> data);

  [[nodiscard]] std::uint64_t size() const;
  // False if any of it lies outside or can't be decoded: zeros there.
  bool read(std::uint64_t offset, std::span<std::uint8_t> out);

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace vitrine::devices
