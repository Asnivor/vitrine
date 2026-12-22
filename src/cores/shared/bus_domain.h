// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"

#include <cstdint>
#include <functional>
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

} // namespace vitrine::cores
