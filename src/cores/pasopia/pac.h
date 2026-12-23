// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::pasopia {

// A PAC, the cartridge of these machines: memory behind four ports, an address in two or three of them and the data in
// another. The RAM ones have a battery, and programs were sold on them: an image is such a cartridge's memory.
struct RamPac {
  std::vector<std::uint8_t> memory;
  std::vector<std::uint8_t> as_inserted;
};

class PacSlot final : public QueuedSlot<RamPac> {
public:
  static constexpr std::size_t kSmallest = 0x4000; // the 4K one has other ports
  static constexpr std::size_t kLargest = 0x10000;
  static constexpr std::size_t kKanjiSize = 0x20000;

  explicit PacSlot(emu::MediaSlot slot) : QueuedSlot(std::move(slot)) {}

  // What is in the socket when no image is: a blank RAM PAC, the kanji PAC, or (both empty) nothing.
  void fit_ram(std::size_t size) { own_.assign(size, 0); }
  void fit_kanji(std::vector<std::uint8_t> rom) { kanji_ = std::move(rom); }

  [[nodiscard]] std::uint8_t read();
  void write(int port, std::uint8_t value);
  void reset() { address_ = 0; }

  void sync_state(emu::StateArchive& archive);

  // ---- SlotDevice ----
  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;

private:
  void changed(bool /*restored*/) override {}
  // The RAM of the PAC that is in: an image's, or the blank one's (empty: none).
  [[nodiscard]] std::vector<std::uint8_t>& ram();

  std::vector<std::uint8_t> own_;
  std::vector<std::uint8_t> kanji_;
  std::uint32_t address_ = 0;
};

} // namespace vitrine::cores::pasopia
