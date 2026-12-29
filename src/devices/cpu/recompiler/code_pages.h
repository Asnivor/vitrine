// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::devices::recompiler {

// Which code belongs to which place of the guest's memory, by pages of 4K. A page is known by where the host keeps it, so
// that all addresses under which the guest sees it are one. Each of its places has an entry, the address of the code made
// for a block that begins there, or of what is to be done without one. Code jumps from block to block through these
// entries, never straight: to drop a block is to set its entry back.
//
// kShift is by how much an address is shifted to make a place: 2 for instructions of four bytes, 1 for two.
template <int kShift>
class CodePages {
public:
  static constexpr std::uint32_t kPageSize = 4096;
  static constexpr std::size_t kPlaces = kPageSize >> kShift;

  struct Page {
    const std::uint8_t* host = nullptr;
    std::uint64_t key = 0; // what else the code depends on: where the guest sees the page, the processor's mode
    std::array<const void*, kPlaces> entries{};
    std::array<std::uint64_t, kPlaces / 64> made{}; // the places that some block was made from
  };

  // `missing` is the code that entries without a block lead to.
  CodePages(std::size_t pages, const void* missing) : missing_(missing), pages_(pages) {
    std::size_t slots = 64;
    while (slots < pages * 4) {
      slots *= 2;
    }
    slots_.resize(slots);
  }

  [[nodiscard]] Page* find(const std::uint8_t* host) {
    for (std::size_t slot = first_slot(host);; slot = (slot + 1) & (slots_.size() - 1)) {
      Page* const page = slots_[slot];
      if (page == nullptr || page->host == host) {
        return page;
      }
    }
  }
  // The page with this key: one with another loses its code. Null if there is no more room, for the caller to clear().
  [[nodiscard]] Page* take(const std::uint8_t* host, std::uint64_t key) {
    if (Page* const page = find(host)) {
      if (page->key != key) {
        empty(*page);
        page->key = key;
      }
      return page;
    }
    if (used_ == pages_.size()) {
      return nullptr;
    }
    Page& page = pages_[used_++];
    page.host = host;
    page.key = key;
    empty(page);
    std::size_t slot = first_slot(host);
    while (slots_[slot] != nullptr) {
      slot = (slot + 1) & (slots_.size() - 1);
    }
    slots_[slot] = &page;
    return &page;
  }

  // A block has been made from `count` places.
  static void mark(Page& page, std::size_t place, std::size_t count) {
    for (std::size_t index = place; index < place + count; ++index) {
      page.made[index / 64] |= std::uint64_t{1} << (index % 64);
    }
  }
  // Something was written there: true if code was made from it, which is gone now, with all the rest of the page's.
  bool written(const std::uint8_t* host, std::uint32_t offset, std::uint32_t bytes) {
    Page* const page = find(host);
    if (page == nullptr) {
      return false;
    }
    for (std::size_t place = offset >> kShift; place <= (offset + bytes - 1) >> kShift; ++place) {
      if ((page->made[place / 64] >> (place % 64) & 1) != 0) {
        empty(*page);
        return true;
      }
    }
    return false;
  }

  void clear() {
    for (auto& slot : slots_) {
      slot = nullptr;
    }
    used_ = 0;
  }

private:
  [[nodiscard]] std::size_t first_slot(const std::uint8_t* host) const {
    const auto number = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(host)) >> 4;
    return static_cast<std::size_t>(number * 0x9E3779B97F4A7C15ull >> 40) & (slots_.size() - 1);
  }
  void empty(Page& page) const {
    page.entries.fill(missing_);
    page.made.fill(0);
  }

  const void* missing_;
  std::vector<Page> pages_;
  std::vector<Page*> slots_;
  std::size_t used_ = 0;
};

} // namespace vitrine::devices::recompiler
