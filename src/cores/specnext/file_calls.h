// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/sd_card/fat_volume.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores::specnext {

// The calls that a program makes to NextZXOS for its files (RST 8 with a number after it), answered here for a program
// that is started without NextZXOS, from the card that it was put on. "NextZXOS and esxDOS APIs", the document of the
// system's distribution, describes them.
class FileCalls {
public:
  struct Registers {
    std::uint8_t a = 0;
    std::uint16_t bc = 0;
    std::uint16_t de = 0;
    std::uint16_t hl = 0;
    std::uint16_t ix = 0;
    bool carry = false; // an error, but for kDosCall
    std::uint16_t de2 = 0; // DE', HL': of the calls that go on to +3DOS
    std::uint16_t hl2 = 0;
  };
  struct Memory {
    std::function<std::uint8_t(std::uint16_t address)> read;
    std::function<void(std::uint16_t address, std::uint8_t value)> write;
  };
  // What the machine does itself, for a program that reads the card's blocks directly.
  enum class Streaming : std::uint8_t { kNone, kStart, kStop };
  struct Answer {
    std::uint32_t bytes = 0; // how many went over the card's bus
    Streaming streaming = Streaming::kNone;
    std::uint32_t block = 0;
    bool waits = false; // for the first block's start
  };

  static constexpr std::uint8_t kFirst = 0x85;
  static constexpr std::uint8_t kLast = 0xB1;

  explicit FileCalls(Memory memory) : memory_(std::move(memory)) {}

  void insert(std::shared_ptr<devices::DiskImage> card) { card_ = std::move(card); }
  // Everything closed, in the folder of the program.
  void reset(std::string_view program);
  // Opens a file for the loader. 0: it isn't there.
  [[nodiscard]] std::uint8_t open(std::string_view path, std::uint32_t position);
  Answer call(std::uint8_t number, Registers& registers);

  void sync_state(emu::StateArchive& archive);

private:
  using Error = std::uint8_t;
  struct Handle {
    bool open = false;
    bool folder = false;
    std::uint8_t mode = 0;
    std::uint8_t sorting = 0;
    std::uint32_t position = 0; // in a folder, the number of the entry
    std::string path;
  };

  [[nodiscard]] std::string text(std::uint16_t address) const;
  // A path from the root, with neither a drive nor "." and "..".
  [[nodiscard]] std::string path_at(std::uint16_t address) const;
  void put(std::uint16_t address, std::uint32_t value, int bytes);
  void put_text(std::uint16_t& address, std::string_view text);

  [[nodiscard]] std::uint8_t free_handle() const;
  [[nodiscard]] Handle* handle(std::uint8_t number, bool folder);

  Error open_file(Registers& registers, Answer& answer);
  Error read_file(Registers& registers, Answer& answer);
  Error write_file(Registers& registers, Answer& answer);
  Error seek(Registers& registers);
  Error describe(const std::string& path, std::uint16_t address);
  Error resize(const std::string& path, std::uint32_t size, Answer& answer);
  Error open_folder(Registers& registers);
  Error read_folder(Registers& registers);
  [[nodiscard]] std::vector<devices::FatFile> entries(const Handle& handle) const;
  Error change_folder(const std::string& path);
  Error map_file(Registers& registers);
  Error memory_banks(Registers& registers);

  Memory memory_;
  std::shared_ptr<devices::DiskImage> card_;
  std::string folder_; // the current one, without a "/" at either end
  std::array<Handle, 16> handles_; // the first is never used: 0 is no handle
  std::array<std::uint8_t, 224> pages_used_{}; // of 8K, as the system keeps count of them
};

} // namespace vitrine::cores::specnext
