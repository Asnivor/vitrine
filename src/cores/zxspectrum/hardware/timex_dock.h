// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace vitrine::cores::zx {

// What a Timex Command Cartridge puts in the 2068s' cartridge connector (docs/zxspectrum.md, "The Timex machines"): the
// memory banks the SCLD's horizontal select register switches in, 8K at a time. Read from a .dck image, which can also
// replace chunks of the EXROM and HOME banks (as cartridges and boards that drive those lines do).
//
// A .dck is one or more banks, each a 9-byte header (the bank: 0 DOCK, 254 EXROM, 255 HOME; then a type for each of its
// eight chunks: 0 nothing, 1 RAM, 2 ROM, 3 RAM with contents) and 8K for each chunk of type 2 or 3.
class TimexDock {
public:
  static constexpr std::size_t kChunkBytes = 0x2000;
  static constexpr std::size_t kChunks = 8;
  enum class Bank { Dock, Exrom, Home };

  struct Chunk {
    std::array<std::uint8_t, kChunkBytes> data{};    // as the CPU sees it
    std::array<std::uint8_t, kChunkBytes> initial{}; // as at power-on
    bool writable = false;
  };

  // Throws std::runtime_error if the bytes are not a .dck image.
  void insert(std::span<const std::uint8_t> dck);
  void remove();
  // The cartridge's RAM as at power-on.
  void power_on();

  // The chunk a cartridge has at `index` of a bank, or nullptr where it has nothing.
  [[nodiscard]] Chunk* chunk(Bank bank, std::size_t index) {
    return chunks_[static_cast<std::size_t>(bank) * kChunks + index].get();
  }
  [[nodiscard]] const Chunk* chunk(Bank bank, std::size_t index) const {
    return chunks_[static_cast<std::size_t>(bank) * kChunks + index].get();
  }

  // The RAM's contents (the ROM is the media's, checked by its hash).
  void sync_state(emu::StateArchive& ar);

private:
  std::array<std::unique_ptr<Chunk>, 3 * kChunks> chunks_;
};

} // namespace vitrine::cores::zx
