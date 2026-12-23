// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/zxspectrum/hardware/timex_dock.h"

#include "devices/storage/cartridge/timex_dck/dck.h"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>

namespace vitrine::cores::zx {

namespace {

constexpr std::size_t kFirstHomeRamChunk = 2; // &4000

} // namespace

void TimexDock::insert(std::span<const std::uint8_t> dck) {
  std::array<std::unique_ptr<Chunk>, 3 * kChunks> chunks;
  for (const auto& part : devices::read_dck(dck)) {
    Bank bank = Bank::Dock;
    switch (part.bank) {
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
    if (bank == Bank::Home && part.type == devices::DckChunk::Type::EmptyRam && part.index >= kFirstHomeRamChunk) {
      continue; // the machine's own RAM, which the display is read from
    }
    auto chunk = std::make_unique<Chunk>();
    chunk->writable = part.type != devices::DckChunk::Type::Rom;
    std::ranges::copy(part.data, chunk->initial.begin());
    chunk->data = chunk->initial;
    chunks[static_cast<std::size_t>(bank) * kChunks + part.index] = std::move(chunk);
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
