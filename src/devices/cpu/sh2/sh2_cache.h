// SPDX-License-Identifier: GPL-3.0-only AND GPL-3.0-or-later
// Copyright (C) jsgroth and contributors (the files name no authors)
// Derived from: jgenesis @ 0c8b052428 cpu/sh2-emu/src/cache.rs (which line is replaced, purging)
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

template <class Link>
class Sh7604Recompiler;

// The SH7604's cache: 4K in four ways of 64 lines, 16 bytes each, for code and data alike. What is written goes to the
// memory at once, and here too if the line is in. With two ways, the first 2K are memory for the program.
class Sh2Cache {
public:
  static constexpr int kMiss = -1;
  static constexpr std::uint32_t kLineMask = 0x1FFFFFF0;

  void power_on() {
    data_.fill(0);
    control_ = 0;
    clear();
  }

  [[nodiscard]] bool enabled() const { return (control_ & 0x01) != 0; }
  [[nodiscard]] bool keeps_code() const { return (control_ & 0x02) == 0; }
  [[nodiscard]] bool keeps_data() const { return (control_ & 0x04) == 0; }
  [[nodiscard]] std::uint8_t control() const { return control_; }
  void write_control(std::uint8_t value) {
    constexpr std::uint8_t kClear = 0x10; // reads as 0
    control_ = value & 0xCF;
    if ((value & kClear) != 0) {
      clear();
    }
    forget_units();
  }

  // The line's place among the 256, or kMiss.
  [[nodiscard]] int find(std::uint32_t address) {
    const std::uint32_t tag = tag_of(address), entry = entry_of(address);
    if (const std::uint32_t way = first_[entry]; tags_[way * kEntries + entry] == tag) {
      touch(way, entry);
      return static_cast<int>(way * kEntries + entry);
    }
    for (std::uint32_t way = kWays; way-- > 0;) {
      if (tags_[way * kEntries + entry] == tag) {
        look_first(entry, way);
        touch(way, entry);
        return static_cast<int>(way * kEntries + entry);
      }
    }
    return kMiss;
  }
  // As find(), but nobody uses the line.
  [[nodiscard]] int peek(std::uint32_t address) {
    const std::uint32_t entry = entry_of(address);
    const std::uint32_t age = ages_[entry].age;
    const int place = find(address);
    ages_[entry].age = age;
    return place;
  }
  // Takes the place of the line that wasn't used for the longest time.
  int replace(std::uint32_t address, std::span<const std::uint32_t, 4> line) {
    const std::uint32_t entry = entry_of(address);
    const std::uint32_t way = oldest(ages_[entry].age);
    const std::size_t place = way * kEntries + entry;
    tags_[place] = tag_of(address);
    forget_unit(place);
    look_first(entry, way);
    touch(way, entry);
    for (std::size_t index = 0; index < line.size(); ++index) {
      data_[place * 4 + index] = line[index];
    }
    return static_cast<int>(place);
  }

  template <int kBytes>
  [[nodiscard]] std::uint32_t get(int place, std::uint32_t address) const {
    return part<kBytes>(data_[static_cast<std::size_t>(place) * 4 + (address >> 2 & 3)], address);
  }
  template <int kBytes>
  void put(int place, std::uint32_t address, std::uint32_t value) {
    forget_unit(static_cast<std::size_t>(place));
    put_part<kBytes>(data_[static_cast<std::size_t>(place) * 4 + (address >> 2 & 3)], address, value);
  }

  // One line, if it is in.
  void purge(std::uint32_t address) {
    for (std::uint32_t way = 0; way < kWays; ++way) {
      std::uint32_t& tag = tags_[way * kEntries + entry_of(address)];
      if (tag == tag_of(address)) {
        tag |= kInvalid;
        forget_unit(way * kEntries + entry_of(address));
      }
    }
    look_first(entry_of(address), first_[entry_of(address)]);
  }

  // The memory itself, at C0000000h.
  template <int kBytes>
  [[nodiscard]] std::uint32_t read_data(std::uint32_t address) const {
    return part<kBytes>(data_[address >> 2 & (kWords - 1)], address);
  }
  template <int kBytes>
  void write_data(std::uint32_t address, std::uint32_t value) {
    forget_unit(address >> 4 & (kWays * kEntries - 1));
    put_part<kBytes>(data_[address >> 2 & (kWords - 1)], address, value);
  }
  // The addresses that the lines are for, at 60000000h; the control register chooses the way.
  [[nodiscard]] std::uint32_t read_tag(std::uint32_t address) const {
    const std::uint32_t tag = tags_[chosen_way() * kEntries + entry_of(address)];
    return (tag & kTagMask) << 10 | ages_[entry_of(address)].age << 4 | ((tag & kInvalid) == 0 ? kValid : 0U);
  }
  void write_tag(std::uint32_t address, std::uint32_t value) {
    forget_unit(chosen_way() * kEntries + entry_of(address));
    tags_[chosen_way() * kEntries + entry_of(address)] =
        tag_of(address) | ((address & kValid) != 0 ? 0U : std::uint32_t{kInvalid});
    look_first(entry_of(address), kWays - 1); // a program can give two ways the same address: the last one counts
    ages_[entry_of(address)].age = value >> 4 & 0x3F;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("cache", 1, [&] {
      archive.sync_array("data", std::span(data_));
      archive.sync_array("tags", std::span(tags_));
      std::array<std::uint8_t, kEntries> ages{};
      for (std::size_t entry = 0; entry < kEntries; ++entry) {
        ages[entry] = static_cast<std::uint8_t>(ages_[entry].age);
      }
      archive.sync_array("ages", std::span(ages));
      archive.sync("control", control_);
      if (archive.is_reading()) {
        for (std::size_t entry = 0; entry < kEntries; ++entry) {
          ages_[entry].age = ages[entry] & 0x3FU;
        }
        look_at_last();
        forget_units();
      }
    });
  }

private:
  template <class Link>
  friend class Sh7604Recompiler;

  static constexpr std::uint32_t kWays = 4;
  static constexpr std::uint32_t kEntries = 64;
  static constexpr std::size_t kWords = 1024;
  static constexpr std::uint32_t kTagMask = 0x7FFFF;
  static constexpr std::uint32_t kInvalid = 0x80000;
  static constexpr std::uint32_t kValid = 4;

  static constexpr std::uint32_t entry_of(std::uint32_t address) { return address >> 4 & (kEntries - 1); }
  static constexpr std::uint32_t tag_of(std::uint32_t address) { return address >> 10 & kTagMask; }
  [[nodiscard]] std::uint32_t chosen_way() const { return control_ >> 6; }

  void clear() {
    tags_.fill(kInvalid);
    look_at_last();
    ages_.fill({});
    forget_units();
  }

  void look_first(std::uint32_t entry, std::uint32_t way) {
    first_[entry] = static_cast<std::uint8_t>(way);
    const std::uint32_t place = way * kEntries + entry;
    sets_[entry] = {.tag = tags_[place] << 10,
                    .line = static_cast<std::uint32_t>(reinterpret_cast<const char*>(&data_[std::size_t{place} * 4]) -
                                                       reinterpret_cast<const char*>(&sets_[entry])),
                    .kept = kKept[way],
                    .set = kSet[way]};
  }
  void forget_unit(std::size_t place) {
    units_[place] = 0;
    if (Code& code = codes_[place % kEntries]; code.place == place) {
      code.unit = 0;
    }
  }
  void forget_units() {
    units_.fill(0);
    codes_.fill({});
  }
  // A line of the program, whichever way it is in
  void run_from(std::size_t place, std::uint32_t unit) {
    const std::size_t way = place / kEntries;
    codes_[place % kEntries] = {
        .unit = unit, .kept = kKept[way], .set = kSet[way], .place = static_cast<std::uint32_t>(place)};
  }
  void look_at_last() {
    for (std::uint32_t entry = 0; entry < kEntries; ++entry) {
      look_first(entry, kWays - 1);
    }
  }

  static constexpr std::array<std::uint8_t, kWays> kKept = {0x07, 0x39, 0x3E, 0x3F};
  static constexpr std::array<std::uint8_t, kWays> kSet = {0x00, 0x20, 0x14, 0x0B};
  // Six bits say for each pair of ways which was used last.
  void touch(std::uint32_t way, std::uint32_t entry) {
    std::uint32_t& age = ages_[entry].age;
    age = (age & kKept[way]) | kSet[way];
  }
  [[nodiscard]] std::uint32_t oldest(unsigned age) const {
    if ((control_ & 0x08) != 0) { // two ways
      return (age & 0x01) != 0 ? 2 : 3;
    }
    return (age & 0x38) == 0x38 ? 0 : (age & 0x26) == 0x06 ? 1 : (age & 0x15) == 0x01 ? 2 : 3;
  }

  template <int kBytes>
  static std::uint32_t part(std::uint32_t word, std::uint32_t address) {
    if constexpr (kBytes == 4) {
      return word;
    } else if constexpr (kBytes == 2) {
      return word >> ((~address & 2) * 8) & 0xFFFF;
    } else {
      return word >> ((~address & 3) * 8) & 0xFF;
    }
  }
  template <int kBytes>
  static void put_part(std::uint32_t& word, std::uint32_t address, std::uint32_t value) {
    if constexpr (kBytes == 4) {
      word = value;
    } else {
      constexpr std::uint32_t kMask = kBytes == 2 ? 0xFFFF : 0xFF;
      const std::uint32_t shift = (~address & (4U - kBytes)) * 8;
      word = (word & ~(kMask << shift)) | (value & kMask) << shift;
    }
  }

  // All that the recompiler's loads need of the way to look at first. A set's 16 bytes are as far along as a line's.
  struct Set {
    std::uint32_t tag = 0;  // bits 10 to 28 of the line's address; one above them if it isn't valid
    std::uint32_t line = 0; // how far its data are from here
    std::uint32_t kept = 0, set = 0;
  };
  struct Age {
    std::uint32_t age = 0;
    std::array<std::uint32_t, 3> unused{};
  };
  // And of the line of the program that was met last
  struct Code {
    std::uint32_t unit = 0; // 0 if it isn't there any more
    std::uint32_t kept = 0, set = 0;
    std::uint32_t place = 0;
  };
  std::array<Set, kEntries> sets_{};
  std::array<Code, kEntries> codes_{};
  std::array<Age, kEntries> ages_{};
  std::array<std::uint32_t, kWords> data_{};
  std::array<std::uint32_t, std::size_t{kWays} * kEntries> tags_{};
  std::array<std::uint8_t, kEntries> first_{}; // the way to look at first; the answer is the same without it
  std::uint8_t control_ = 0;
  // What the recompiler knows of each line, 0 since it was changed
  std::array<std::uint32_t, std::size_t{kWays} * kEntries> units_{};
};

} // namespace vitrine::devices
