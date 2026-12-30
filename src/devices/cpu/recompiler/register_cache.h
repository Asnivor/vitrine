// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/recompiler/emitter.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices::recompiler {

// Keeps the guest's registers in saved ones of the host while a block goes on: all of 32 bits, or all of 64, each at a
// distance from the state in saved(0). The one that wasn't used for the longest time makes room for another.
//
// An operand that it returns is good until next(). Ask for all of an instruction's operands before a jump inside it:
// what is written here to make room must happen on both ways.
class RegisterCache {
public:
  static constexpr std::size_t kMost = 10;
  using Changed = std::array<std::int8_t, kMost>; // which register is to be written back from each, or -1

  RegisterCache(Emitter& emitter, std::span<const std::intptr_t> places, Size size = Size::k32)
      : emitter_(emitter), places_(places), size_(size),
        count_(std::min(kMost, static_cast<std::size_t>(Emitter::saved_count() - 1))) {}

  void begin() { slots_.fill({}); }
  void next() {
    for (Slot& slot : slots_) {
      slot.held = false;
    }
  }
  [[nodiscard]] Operand read(int guest) { return host(take(guest, true)); }
  // All of it will be written.
  [[nodiscard]] Operand write(int guest) {
    const std::size_t index = take(guest, false);
    slots_[index].changed = true;
    return host(index);
  }
  [[nodiscard]] Operand change(int guest) {
    const std::size_t index = take(guest, true);
    slots_[index].changed = true;
    return host(index);
  }

  // To the state, for something that reads it there.
  void write_back() {
    write_back(changed());
    for (Slot& slot : slots_) {
      slot.changed = false;
    }
  }
  // The state has changed.
  void forget() { slots_.fill({}); }

  // For a way out that is written later.
  [[nodiscard]] Changed changed() const {
    Changed result{};
    for (std::size_t index = 0; index < kMost; ++index) {
      result[index] = static_cast<std::int8_t>(slots_[index].changed ? slots_[index].guest : -1);
    }
    return result;
  }
  void write_back(const Changed& changed) {
    for (std::size_t index = 0; index < kMost; ++index) {
      if (changed[index] >= 0) {
        emitter_.move(size_, place(changed[index]), host(index));
      }
    }
  }

  // What is where, to go on from the same place a second time when the code divides.
  struct Slot {
    int guest = -1;
    unsigned used = 0;
    bool changed = false;
    bool held = false;
  };
  using Slots = std::array<Slot, kMost>;
  [[nodiscard]] const Slots& slots() const { return slots_; }
  void set_slots(const Slots& slots) { slots_ = slots; }
  // From the state again, where it is kept now.
  void reload(int guest) {
    for (std::size_t index = 0; index < count_; ++index) {
      if (slots_[index].guest == guest) {
        emitter_.move(size_, host(index), place(guest));
      }
    }
  }

private:
  [[nodiscard]] static Operand host(std::size_t index) { return Emitter::saved(static_cast<int>(index) + 1); }
  [[nodiscard]] Operand place(int guest) const {
    return Emitter::at(Emitter::saved(0), places_[static_cast<std::size_t>(guest)]);
  }
  std::size_t take(int guest, bool load) {
    std::size_t best = count_;
    for (std::size_t index = 0; index < count_; ++index) {
      if (slots_[index].guest == guest) {
        slots_[index].used = ++clock_;
        slots_[index].held = true;
        return index;
      }
      if (!slots_[index].held && (best == count_ || slots_[index].used < slots_[best].used)) {
        best = index;
      }
    }
    Slot& slot = slots_[best];
    if (slot.changed) {
      emitter_.move(size_, place(slot.guest), host(best));
    }
    slot = {.guest = guest, .used = ++clock_, .changed = false, .held = true};
    if (load) {
      emitter_.move(size_, host(best), place(guest));
    }
    return best;
  }

  Emitter& emitter_;
  std::span<const std::intptr_t> places_;
  Size size_;
  std::size_t count_;
  Slots slots_{};
  unsigned clock_ = 0;
};

} // namespace vitrine::devices::recompiler
