// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/slot/bsmemory/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// The memory pack of Nintendo's Satellaview: a flash memory of Sharp's (LH28F800SU and its larger relatives) that
// answers to commands. Writing takes no time here, erasing a block does.
class BsMemory {
public:
  static constexpr std::size_t kBlock = 0x10000;
  static constexpr std::size_t kSmallest = 0x100000;
  static constexpr std::size_t kLargest = 0x400000;

  // `hz` is the speed of the clocks that run() gets.
  explicit BsMemory(int hz) : erase_time_(std::int64_t{hz} * 3 / 10) {}

  // The rest of the pack is erased.
  void insert(std::span<const std::uint8_t> image);
  void power_on();
  void run(int clocks);
  // Its write protection, which the board can lift.
  void set_writable(bool on) { writable_ = on; }

  [[nodiscard]] std::uint8_t read(std::uint32_t address) const;
  void write(std::uint32_t address, std::uint8_t value);
  // The memory itself, whatever the pack would answer now.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const { return memory_[address & (memory_.size() - 1)]; }
  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kBlocks = kLargest / kBlock;
  static constexpr std::size_t kPage = 256;
  enum class Mode : std::uint8_t { Memory, Chip, Page, Status, BlockStatus };

  struct Block {
    std::uint32_t erased = 1; // how often
    bool locked = true;
    bool locked_status = true; // the same, but true from the power on until the program asks for it
    bool erasing = false;
    bool failed = false;
  };
  struct Command {
    std::uint32_t address = 0;
    std::uint8_t value = 0;
  };

  [[nodiscard]] std::span<Block> blocks() { return std::span(blocks_).first(memory_.size() / kBlock); }
  [[nodiscard]] std::size_t block_at(std::uint32_t address) const { return (address & (memory_.size() - 1)) / kBlock; }
  [[nodiscard]] bool busy() const;
  [[nodiscard]] std::uint8_t status() const;
  [[nodiscard]] std::uint8_t block_status(std::uint32_t address) const;
  [[nodiscard]] std::uint8_t chip_status() const;

  [[nodiscard]] std::uint8_t& page(std::uint32_t address) { return pages_[page_][address % kPage]; }
  void swap_pages() { page_ ^= 1; }
  // Two bytes of a command, whose order depends on the first one's address.
  [[nodiscard]] unsigned word() const;
  void run_confirmed(std::uint8_t command);
  void run_command(std::uint8_t command);
  void put(std::uint32_t address, std::uint8_t value);
  void put_page();
  void fill_page();
  void erase(Block& block);
  void finish(std::size_t index);
  void sign_page();
  void count_page();
  void fail();

  std::vector<std::uint8_t> memory_;
  std::array<Block, kBlocks> blocks_{};
  std::array<std::array<std::uint8_t, kPage>, 2> pages_{};
  std::array<Command, 4> commands_{};
  std::uint8_t command_count_ = 0;
  std::uint8_t page_ = 0;
  Mode mode_ = Mode::Memory;
  bool writable_ = false;
  bool failed_ = false; // as the status tells it
  bool chip_failed_ = false;
  bool sleeping_ = false;
  std::int64_t erase_time_;
  std::int64_t left_ = 0; // of the block that is being erased
};

} // namespace vitrine::devices
