// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/slot/bsmemory/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "devices/storage/cartridge/bs_memory/bs_memory.h"

#include <algorithm>
#include <bit>

namespace vitrine::devices {

void BsMemory::insert(std::span<const std::uint8_t> image) {
  constexpr std::uint8_t kErased = 0xFF;
  image = image.first(std::min(image.size(), kLargest));
  memory_.assign(std::max(std::bit_ceil(image.size()), kSmallest), kErased);
  std::ranges::copy(image, memory_.begin());
  blocks_.fill({});
  power_on();
}

void BsMemory::power_on() {
  for (Block& block : blocks_) {
    block.locked_status = true;
    block.erasing = block.failed = false;
  }
  for (auto& each : pages_) {
    each.fill(0xFF);
  }
  command_count_ = 0;
  page_ = 0;
  mode_ = Mode::Memory;
  failed_ = chip_failed_ = sleeping_ = false;
  left_ = erase_time_;
}

// ---- reading ----

bool BsMemory::busy() const { return std::ranges::any_of(blocks_, &Block::erasing); }

std::uint8_t BsMemory::status() const {
  constexpr unsigned kFailed = 0x30; // to write and to erase: the chip always tells of both
  return static_cast<std::uint8_t>((failed_ ? kFailed : 0U) | (busy() ? 0U : 0x80U));
}

std::uint8_t BsMemory::block_status(std::uint32_t address) const {
  const Block& block = blocks_[block_at(address)];
  return static_cast<std::uint8_t>((block.failed ? 0x20U : 0U) | (block.locked_status ? 0U : 0x40U) |
                                   (block.erasing ? 0U : 0x80U));
}

std::uint8_t BsMemory::chip_status() const {
  constexpr unsigned kPagesFree = 0x06;
  return static_cast<std::uint8_t>(page_ | kPagesFree | (sleeping_ ? 0x10U : 0U) | (chip_failed_ ? 0x20U : 0U) |
                                   (busy() ? 0U : 0x80U));
}

std::uint8_t BsMemory::read(std::uint32_t address) const {
  constexpr std::uint8_t kSharp = 0xB0;
  constexpr std::uint8_t kMegabyte = 0xA8;
  constexpr std::uint8_t kLarger = 0x88;
  switch (mode_) {
  case Mode::Memory:
    break;
  case Mode::Chip:
    if (address % kLargest <= 1) {
      return address % 2 == 0 ? kSharp : memory_.size() == kSmallest ? kMegabyte : kLarger;
    }
    return address % 8 == 2 ? 0x63 : 0x20;
  case Mode::Page:
    return pages_[page_][address % kPage];
  case Mode::Status:
    return status();
  case Mode::BlockStatus:
    switch (address & 0xFFFF) {
    case 2:
      return block_status(address);
    case 4:
      return chip_status();
    default:
      return 0;
    }
  }
  return peek(address);
}

// ---- the commands ----

unsigned BsMemory::word() const {
  const bool swapped = commands_[1].address % 2 != 0;
  return commands_[swapped ? 2 : 1].value | commands_[swapped ? 1 : 2].value << 8;
}

void BsMemory::write(std::uint32_t address, std::uint8_t value) {
  if (command_count_ < commands_.size()) {
    commands_[command_count_++] = {address, value};
  }
  const std::uint8_t command = commands_[0].value;
  std::uint8_t needed = 1;
  switch (command) {
  case 0x0C: // a page into the memory
  case 0xFB: // a word
    needed = 3;
    break;
  case 0xE0: // many bytes into the page
    needed = 4;
    break;
  case 0x10: // a byte
  case 0x40:
  case 0x74: // a byte into the page
  case 0x96: // what the ready line does: it isn't connected
  case 0x20:
  case 0x38:
  case 0x77:
  case 0x97:
  case 0x99:
  case 0xA7:
  case 0xB0:
    needed = 2;
    break;
  default:
    break;
  }
  if (command_count_ < needed) {
    return;
  }
  if (command == 0xE0) {
    fill_page();
    return;
  }
  command_count_ = 0;
  run_command(command);
}

void BsMemory::run_command(std::uint8_t command) {
  switch (command) {
  case 0x0C:
    put_page();
    mode_ = Mode::Status;
    break;
  case 0x10:
  case 0x40:
    put(commands_[1].address, commands_[1].value);
    mode_ = Mode::Status;
    break;
  case 0xFB: {
    const unsigned value = word();
    put(commands_[2].address, static_cast<std::uint8_t>(value));
    put(commands_[2].address ^ 1U, static_cast<std::uint8_t>(value >> 8));
    mode_ = Mode::Status;
    break;
  }
  case 0x50:
    for (Block& block : blocks_) {
      block.failed = false;
    }
    failed_ = chip_failed_ = false;
    break;
  case 0x70:
    mode_ = Mode::Status;
    break;
  case 0x71:
    mode_ = Mode::BlockStatus;
    break;
  case 0x72:
    swap_pages();
    break;
  case 0x74:
    page(commands_[1].address) = commands_[1].value;
    break;
  case 0x75:
    mode_ = Mode::Page;
    break;
  case 0x80:
  case 0xF0:
    sleeping_ = true;
    break;
  case 0x90:
    mode_ = Mode::Chip;
    break;
  case 0xFF:
    mode_ = Mode::Memory;
    break;
  case 0x20:
  case 0x38:
  case 0x77:
  case 0x97:
  case 0x99:
  case 0xA7:
  case 0xB0:
    run_confirmed(command);
    break;
  default:
    break;
  }
}

// Those that a second byte has to confirm.
void BsMemory::run_confirmed(std::uint8_t command) {
  constexpr std::uint8_t kConfirm = 0xD0;
  if (commands_[1].value != kConfirm) {
    fail();
    return;
  }
  Block& block = blocks_[block_at(commands_[1].address)];
  switch (command) {
  case 0x20:
    erase(block);
    mode_ = Mode::Status;
    break;
  case 0x38:
    sign_page();
    swap_pages();
    break;
  case 0x77:
    if (writable_) {
      block.locked = block.locked_status = true;
    } else {
      block.failed = true;
      fail();
    }
    break;
  case 0x97:
    for (Block& each : blocks()) {
      each.locked_status = each.locked;
    }
    break;
  case 0x99:
    count_page();
    swap_pages();
    break;
  case 0xA7:
    for (Block& each : blocks()) {
      erase(each);
    }
    mode_ = Mode::Status;
    break;
  default: // 0xB0: to stop erasing for a while, which isn't there
    mode_ = Mode::Status;
    break;
  }
}

// Writing only clears bits.
void BsMemory::put(std::uint32_t address, std::uint8_t value) {
  Block& block = blocks_[block_at(address)];
  if (!writable_ && block.locked_status) {
    block.failed = true;
    fail();
    return;
  }
  memory_[address & (memory_.size() - 1)] &= value;
}

void BsMemory::put_page() {
  std::uint32_t address = commands_[2].address;
  for (unsigned left = word() + 1; left > 0; --left) {
    put(address, page(address));
    ++address;
  }
  swap_pages();
}

// The command stays until its last byte; the count of those to come is kept in its place.
void BsMemory::fill_page() {
  const unsigned count = commands_[1].value | commands_[2].value << 8;
  page(commands_[3].address) = commands_[3].value;
  if (count == 0) {
    command_count_ = 0;
    return;
  }
  commands_[1].value = static_cast<std::uint8_t>(count - 1);
  commands_[2].value = static_cast<std::uint8_t>((count - 1) >> 8);
  command_count_ = 3;
}

void BsMemory::fail() { failed_ = chip_failed_ = true; }

// ---- erasing ----

void BsMemory::erase(Block& block) {
  if (!busy()) {
    left_ = erase_time_;
  }
  block.erasing = true;
}

// One after the other, each when its time has passed.
void BsMemory::run(int clocks) {
  std::int64_t passed = clocks;
  while (busy()) {
    if (left_ > passed) {
      left_ -= passed;
      return;
    }
    passed -= left_;
    left_ = erase_time_;
    finish(static_cast<std::size_t>(std::ranges::find(blocks_, true, &Block::erasing) - blocks_.begin()));
  }
}

void BsMemory::finish(std::size_t index) {
  Block& block = blocks_[index];
  block.erasing = false;
  if (!writable_ && block.locked_status) {
    return; // it doesn't tell of that
  }
  std::ranges::fill(memory().subspan(index * kBlock, kBlock), std::uint8_t{0xFF});
  ++block.erased;
  block.locked = block.locked_status = false;
}

// ---- what the pack tells of itself, by way of the page ----

void BsMemory::sign_page() {
  constexpr std::array<std::uint8_t, 6> kNumber = {0x00, 0x01, 0x23, 0x45, 0x67, 0x89}; // each pack had its own
  constexpr unsigned kFlash = 0x10;
  page(0x00) = 'M';
  page(0x02) = 'P';
  page(0x04) = 4;
  page(0x06) = static_cast<std::uint8_t>(kFlash | static_cast<unsigned>(std::countr_zero(memory_.size() >> 10)));
  for (std::uint32_t at = 0; at < kNumber.size(); ++at) {
    page(0x08 + at * 2) = kNumber[at];
  }
}

// How often each block has been erased.
void BsMemory::count_page() {
  constexpr std::uint32_t kKnown = 0x80000000;
  page(0x06) = 6;
  page(0x07) = 0;
  std::uint32_t number = 0;
  for (const Block& block : blocks()) {
    const std::uint32_t at =
        (number & 3U) * 0x08 + (number >> 2 & 3U) * 0x40 + (number >> 4 & 1U) * 0x20 + (number >> 5 & 1U) * 0x04;
    const std::uint32_t count = kKnown | block.erased;
    for (std::uint32_t byte = 0; byte < 4; ++byte) {
      page(at + byte) = static_cast<std::uint8_t>(count >> byte * 8);
    }
    ++number;
  }
}

void BsMemory::sync_state(emu::StateArchive& archive) {
  archive.section("bs_memory", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    for (Block& block : blocks_) {
      archive.sync("erased", block.erased);
      archive.sync("locked", block.locked);
      archive.sync("locked_status", block.locked_status);
      archive.sync("erasing", block.erasing);
      archive.sync("failed", block.failed);
    }
    for (auto& each : pages_) {
      archive.sync_array("page", std::span(each));
    }
    for (Command& command : commands_) {
      archive.sync("address", command.address);
      archive.sync("value", command.value);
    }
    archive.sync("command_count", command_count_);
    command_count_ = std::min<std::uint8_t>(command_count_, 3);
    archive.sync("page_number", page_);
    page_ &= 1;
    archive.sync("mode", mode_);
    archive.sync("writable", writable_);
    archive.sync("failed", failed_);
    archive.sync("chip_failed", chip_failed_);
    archive.sync("sleeping", sleeping_);
    archive.sync("left", left_);
  });
}

} // namespace vitrine::devices
