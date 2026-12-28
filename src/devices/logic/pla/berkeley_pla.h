// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// A programmable logic array read from a text in Berkeley's espresso format, as the arrays inside single-chip
// processors are published: `.i` and `.o` give the inputs and outputs, and each other line is a product term, its
// inputs (0, 1 or - for either) and the outputs it drives (1). The leftmost column is bit 0.
class BerkeleyPla {
public:
  BerkeleyPla() = default;
  // Throws std::runtime_error for a text that isn't one.
  explicit BerkeleyPla(std::span<const std::uint8_t> text);

  // The outputs of every term that matches, together.
  [[nodiscard]] std::uint32_t read(std::uint32_t inputs) const;

  [[nodiscard]] int inputs() const { return inputs_; }
  [[nodiscard]] int outputs() const { return outputs_; }
  [[nodiscard]] std::size_t terms() const { return terms_.size(); }

private:
  struct Term {
    std::uint32_t mask = 0; // the inputs it looks at
    std::uint32_t value = 0;
    std::uint32_t drives = 0;
  };

  int inputs_ = 0;
  int outputs_ = 0;
  std::vector<Term> terms_;
};

} // namespace vitrine::devices
