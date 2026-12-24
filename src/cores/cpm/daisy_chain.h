// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <optional>

namespace vitrine::cores::cpm {

// The Z80's interrupt daisy chain over a machine's Zilog chips (SIO, PIO, CTC), given in their order: the first has
// the highest priority. A chip with an interrupt in service holds back those after it, until it sees the RETI.

[[nodiscard]] inline bool daisy_request() { return false; }
template <class Chip, class... Others>
[[nodiscard]] bool daisy_request(const Chip& chip, const Others&... others) {
  return chip.interrupt_request() || (chip.ieo(true) && daisy_request(others...));
}

// The vector of the first chip that asks; nothing if none does.
[[nodiscard]] inline std::optional<std::uint8_t> daisy_acknowledge() { return std::nullopt; }
template <class Chip, class... Others>
[[nodiscard]] std::optional<std::uint8_t> daisy_acknowledge(Chip& chip, Others&... others) {
  if (chip.interrupt_request()) {
    return chip.acknowledge();
  }
  return chip.ieo(true) ? daisy_acknowledge(others...) : std::nullopt;
}

// The CPU fetched RETI: it is for the first chip with an interrupt in service.
inline void daisy_reti() {}
template <class Chip, class... Others>
void daisy_reti(Chip& chip, Others&... others) {
  if (chip.ieo(true)) {
    daisy_reti(others...);
  } else {
    chip.reti();
  }
}

// Finds the RETIs (ED 4D) among the bytes that the CPU fetches.
class RetiWatch {
public:
  [[nodiscard]] bool fetched(std::uint8_t opcode) {
    const bool found = opcode == 0x4D && last_ == 0xED;
    last_ = opcode;
    return found;
  }
  [[nodiscard]] std::uint8_t& last() { return last_; } // for the savestate

private:
  std::uint8_t last_ = 0;
};

} // namespace vitrine::cores::cpm
