// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Paul Scott Robson and the other authors of the Neo6502 firmware (MIT)
//
// Derived from: neo6502-firmware @ a0bc7c9592 core/firmware/common/sources/interface/fileinterface.cpp
//               and core/firmware/sources/hardware/fileimplementation.cpp

#pragma once

#include "cores/neo6502/memory.h"
#include "devices/storage/hard_disk/disk_image.h"
#include "devices/storage/sd_card/fat_volume.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace vitrine::neo6502 {

// The files on the USB stick, drive 0 of four. Each call returns the firmware's error byte.
class Files {
public:
  explicit Files(Memory& memory) : memory_(memory) {}

  void insert(std::shared_ptr<devices::DiskImage> stick, bool restored);
  [[nodiscard]] bool present() const { return stick_ != nullptr; }
  void reset();
  void sync_state(emu::StateArchive& s);

  static constexpr std::uint8_t kAll = 0xFF;
  std::uint8_t open(int handle, std::string_view name, int mode);
  std::uint8_t close(int handle);
  std::uint8_t seek(int handle, std::uint32_t place);
  std::uint8_t tell(int handle, std::uint32_t& place) const;
  std::uint8_t size(int handle, std::uint32_t& bytes) const;
  std::uint8_t set_size(int handle, std::uint32_t bytes);
  std::uint8_t at_end(int handle, bool& end) const;
  // `count` in: the bytes wanted; out: those done.
  std::uint8_t read(int handle, int address, std::uint16_t& count);
  std::uint8_t write(int handle, int address, std::uint16_t& count);

  // A whole file into memory: a program in blocks, whose header says where, sets `start` to its first address.
  std::uint8_t load(std::string_view name, int address, std::optional<std::uint16_t>& start);
  std::uint8_t save(std::string_view name, int address, int count);

  struct Details {
    std::uint32_t bytes = 0;
    std::uint8_t attributes = 0;
  };
  std::uint8_t stat(std::string_view name, Details& details) const;
  std::uint8_t rename(std::string_view name, std::string_view new_name);
  std::uint8_t copy(std::string_view name, std::string_view new_name);
  std::uint8_t remove(std::string_view name);
  std::uint8_t make_folder(std::string_view name);
  std::uint8_t change_folder(std::string_view name);
  std::uint8_t current_folder(std::string& name, std::size_t room) const;

  std::uint8_t open_folder(std::string_view name);
  std::uint8_t next_entry(std::string& name, Details& details);
  std::uint8_t close_folder();
  using Show = std::function<void(const std::string& name, const Details& details)>;
  void list(const Show& show) const; // the current folder's

  static constexpr std::uint8_t kFolder = 0x01;
  static constexpr std::uint8_t kNotSupported = 3;

  [[nodiscard]] bool take_activity() { return std::exchange(used_, false); }
  [[nodiscard]] std::uint32_t take_bytes() { return std::exchange(moved_, 0); } // to or from the stick

private:
  struct Handle {
    bool open = false;
    std::uint8_t mode = 0;
    std::uint32_t place = 0;
    std::string path;
  };

  [[nodiscard]] std::uint8_t resolve(std::string_view name, std::string& path) const;
  [[nodiscard]] std::uint8_t find(std::string_view path, devices::FatFile& file) const;
  [[nodiscard]] Handle* opened(int handle);
  [[nodiscard]] const Handle* opened(int handle) const;
  [[nodiscard]] std::uint32_t size_of(const Handle& handle) const;
  std::size_t read_bytes(Handle& handle, std::span<std::uint8_t> bytes);
  [[nodiscard]] bool extend(devices::FatFile& file, std::uint32_t bytes);
  [[nodiscard]] std::uint8_t load_blocks(Handle& handle);

  Memory& memory_;
  std::shared_ptr<devices::DiskImage> stick_;
  std::array<Handle, 8> handles_{};
  std::string folder_;
  bool listing_ = false;
  std::string listed_;
  std::uint32_t entry_ = 0;
  bool used_ = false;
  std::uint32_t moved_ = 0;
};

} // namespace vitrine::neo6502
