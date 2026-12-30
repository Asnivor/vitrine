// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::cores::handhelds {

// These processors count through a page with a shift register, so that instructions which follow each other lie
// scattered. For the debugger a page is put in the order that it runs in, from its first place: its addresses, and those of
// the memory domain "Program", are of that order.
class RunningOrder {
public:
  // `next` gives the place that follows a place, and `first` is where the chip starts.
  template <class Next>
  RunningOrder(std::size_t places, Next&& next, std::uint16_t first = 0) : place_(places), order_(places) {
    std::uint16_t place = first;
    for (std::size_t index = 0; index < places; ++index) {
      place_[index] = place;
      order_[place] = static_cast<std::uint16_t>(index);
      place = next(place);
    }
  }

  // From the chip's address to the debugger's, and back.
  [[nodiscard]] std::uint32_t order(std::uint32_t address) const { return translated(address, order_); }
  [[nodiscard]] std::uint32_t address(std::uint32_t order) const { return translated(order, place_); }

private:
  [[nodiscard]] std::uint32_t translated(std::uint32_t from, const std::vector<std::uint16_t>& table) const {
    const auto places = static_cast<std::uint32_t>(table.size());
    return from / places * places + table[from % places];
  }

  std::vector<std::uint16_t> place_;
  std::vector<std::uint16_t> order_;
};

} // namespace vitrine::cores::handhelds
