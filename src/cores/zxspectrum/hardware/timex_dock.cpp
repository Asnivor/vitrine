// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zxspectrum/hardware/timex_dock.h"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>

namespace vitrine::cores::zx {

namespace {

constexpr std::size_t kHeaderBytes = 1 + TimexDock::kChunks;

// a chunk's type in a .dck header
constexpr std::uint8_t kNothing = 0;
constexpr std::uint8_t kEmptyRam = 1;
constexpr std::uint8_t kRom = 2;
constexpr std::uint8_t kRam = 3;

constexpr std::size_t kFirstHomeRamChunk = 2; // &4000

} // namespace

void TimexDock::insert(std::span<const std::uint8_t> dck) {
  std::array<std::unique_ptr<Chunk>, 3 * kChunks> chunks;
  if (dck.size() < kHeaderBytes) {
    throw std::runtime_error("this is not a .dck cartridge (too short)");
  }
  std::size_t at = 0;
  while (at + kHeaderBytes <= dck.size()) {
    const auto header = dck.subspan(at, kHeaderBytes);
    at += kHeaderBytes;
    Bank bank = Bank::Dock;
    switch (header[0]) {
    case 0:
      bank = Bank::Dock;
      break;
    case 254:
      bank = Bank::Exrom;
      break;
    case 255:
      bank = Bank::Home;
      break;
    default:
      throw std::runtime_error("this .dck cartridge has a bank the 2068 can't reach");
    }
    for (std::size_t i = 0; i < kChunks; ++i) {
      const std::uint8_t type = header[1 + i];
      if (type == kNothing) {
        continue;
      }
      if (bank == Bank::Home && type == kEmptyRam && i >= kFirstHomeRamChunk) {
        continue; // the machine's own RAM, which the display is read from
      }
      if (type > kRam) {
        throw std::runtime_error("this is not a .dck cartridge (an unknown chunk type)");
      }
      auto chunk = std::make_unique<Chunk>();
      chunk->writable = type != kRom;
      if (type != kEmptyRam) {
        if (at + kChunkBytes > dck.size()) {
          throw std::runtime_error("this .dck cartridge is truncated");
        }
        std::copy_n(dck.begin() + static_cast<std::ptrdiff_t>(at), kChunkBytes, chunk->initial.begin());
        at += kChunkBytes;
      }
      chunk->data = chunk->initial;
      chunks[static_cast<std::size_t>(bank) * kChunks + i] = std::move(chunk);
    }
  }
  chunks_ = std::move(chunks);
}

void TimexDock::remove() {
  for (auto& chunk : chunks_) {
    chunk.reset();
  }
}

void TimexDock::power_on() {
  for (auto& chunk : chunks_) {
    if (chunk != nullptr) {
      chunk->data = chunk->initial;
    }
  }
}

void TimexDock::sync_state(emu::StateArchive& ar) {
  ar.section("TimexDock", 1, [&] {
    for (std::size_t i = 0; i < chunks_.size(); ++i) {
      if (chunks_[i] != nullptr && chunks_[i]->writable) {
        ar.sync_array("chunk" + std::to_string(i), std::span(chunks_[i]->data));
      }
    }
  });
}

} // namespace vitrine::cores::zx
