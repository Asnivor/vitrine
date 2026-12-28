// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace vitrine::cores {

// The CPU's 64K as it sees it now ("System Bus"), through the machine's own peek and poke.
class BusDomain final : public emu::MemoryDomain {
public:
  using Peek = std::function<std::uint8_t(std::uint16_t)>;
  using Poke = std::function<void(std::uint16_t, std::uint8_t)>;

  BusDomain(Peek peek, Poke poke) : peek_(std::move(peek)), poke_(std::move(poke)) {}

  [[nodiscard]] std::string_view name() const override { return "System Bus"; }
  [[nodiscard]] std::uint64_t size() const override { return 65536; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
    return peek_(static_cast<std::uint16_t>(address));
  }
  void poke(std::uint64_t address, std::uint8_t value) override { poke_(static_cast<std::uint16_t>(address), value); }

private:
  Peek peek_;
  Poke poke_;
};

// The same for a CPU that addresses 64K words: two bytes for each, the upper one first, so that a byte's address is
// twice its word's.
class WordBusDomain final : public emu::MemoryDomain {
public:
  using Peek = std::function<std::uint16_t(std::uint16_t)>;
  using Poke = std::function<void(std::uint16_t, std::uint16_t)>;

  WordBusDomain(Peek peek, Poke poke) : peek_(std::move(peek)), poke_(std::move(poke)) {}

  [[nodiscard]] std::string_view name() const override { return "System Bus"; }
  [[nodiscard]] std::uint64_t size() const override { return 131072; }
  [[nodiscard]] emu::Endian endian() const override { return emu::Endian::Big; }
  [[nodiscard]] int word_size() const override { return 2; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
    const std::uint16_t word = peek_(static_cast<std::uint16_t>(address >> 1));
    return static_cast<std::uint8_t>((address & 1) != 0 ? word : word >> 8);
  }
  void poke(std::uint64_t address, std::uint8_t value) override {
    const auto at = static_cast<std::uint16_t>(address >> 1);
    const std::uint16_t word = peek_(at);
    poke_(at, static_cast<std::uint16_t>((address & 1) != 0 ? (word & 0xFF00) | value : (word & 0xFF) | (value << 8)));
  }

private:
  Peek peek_;
  Poke poke_;
};

// A memory of 16-bit words, seen the same way.
class WordSpanDomain final : public emu::MemoryDomain {
public:
  WordSpanDomain(std::string name, std::span<std::uint16_t> words) : name_(std::move(name)), words_(words) {}

  [[nodiscard]] std::string_view name() const override { return name_; }
  [[nodiscard]] std::uint64_t size() const override { return 2 * words_.size(); }
  [[nodiscard]] emu::Endian endian() const override { return emu::Endian::Big; }
  [[nodiscard]] int word_size() const override { return 2; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
    const std::uint16_t word = words_[(address >> 1) % words_.size()];
    return static_cast<std::uint8_t>((address & 1) != 0 ? word : word >> 8);
  }
  void poke(std::uint64_t address, std::uint8_t value) override {
    std::uint16_t& word = words_[(address >> 1) % words_.size()];
    word = static_cast<std::uint16_t>((address & 1) != 0 ? (word & 0xFF00) | value : (word & 0xFF) | (value << 8));
  }

private:
  std::string name_;
  std::span<std::uint16_t> words_;
};

} // namespace vitrine::cores
