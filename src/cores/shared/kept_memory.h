// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/hash.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/slot_bay.h"

#include <cstdint>
#include <functional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

// A memory for saved games, in the machine or on a card, with a slot for files of it: another program's, a new one, or
// none, when it is the machine's own. Each file keeps what is written by itself (CartridgeBatteries).
class KeptMemory {
public:
  struct Format {
    // The memory that a file gives, of this one's size. Throws std::runtime_error, for the user, if it gives none.
    std::function<std::vector<std::uint8_t>(std::span<const std::uint8_t> file)> read;
    // The memory as the file it came from; that is empty for the machine's own.
    std::function<emu::MediaBay::Written(std::span<const std::uint8_t> file, const std::string& name,
                                         std::span<const std::uint8_t> memory)>
        write;
  };

  // `id` is for the batteries; `blank` is one with nothing on it.
  KeptMemory(emu::MediaSlot slot, CartridgeBatteries& batteries, std::string id, std::span<std::uint8_t> memory,
             std::vector<std::uint8_t> blank, Format format)
      : batteries_(batteries), id_(std::move(id)), memory_(memory), blank_(std::move(blank)),
        format_(std::move(format)),
        slot_(
            std::move(slot), [this](auto file, const auto& /*name*/) { (void)format_.read(file); },
            [this](auto file, const auto& /*name*/, bool /*restored*/) {
              file_ = file.empty() ? std::vector<std::uint8_t>{} : format_.read(file);
              batteries_.take_out(memory_);
              connect();
            }) {
    slot_.holds_cards({[this](auto file, const auto& name) { return format_.write(file, name, memory_); },
                       [this] { return batteries_.changed(memory_); }, [this] { batteries_.kept_elsewhere(memory_); },
                       [this] { return format_.write({}, {}, blank_); }});
    connect();
  }
  KeptMemory(const KeptMemory&) = delete;
  KeptMemory& operator=(const KeptMemory&) = delete;

  [[nodiscard]] ImageSlot& slot() { return slot_; }

  // Among the batteries, after all of them have been taken out.
  void connect() {
    if (file_.empty()) {
      batteries_.add(id_, memory_, blank_);
    } else {
      batteries_.add(id_ + "-" + std::to_string(fnv1a64(std::as_bytes(std::span(file_)))), memory_, file_);
    }
  }

private:
  CartridgeBatteries& batteries_;
  std::string id_;
  std::span<std::uint8_t> memory_;
  std::vector<std::uint8_t> blank_, file_; // the memory that the file in the slot gave, or none
  Format format_;
  ImageSlot slot_;
};

// For files that are the memory as it is, `size` bytes.
inline KeptMemory::Format plain_memory(std::size_t size, std::string extension) {
  return {[size](std::span<const std::uint8_t> file) {
            if (file.size() != size) {
              throw std::runtime_error("A file of this memory has " + std::to_string(size) +
                                       " bytes, and this one has " + std::to_string(file.size()) + ".");
            }
            return std::vector<std::uint8_t>(file.begin(), file.end());
          },
          [extension = std::move(extension)](std::span<const std::uint8_t> file, const std::string& name,
                                             std::span<const std::uint8_t> memory) {
            const std::string own = file_extension(name);
            return emu::MediaBay::Written{{memory.begin(), memory.end()},
                                          file.empty() || own.empty() ? extension : own};
          }};
}

} // namespace vitrine::cores
