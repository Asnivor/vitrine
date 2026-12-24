// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/z88/lcd.h"
#include "devices/nvram/am29f040/am29f040.h"
#include "devices/nvram/i28f008sa/i28f008sa.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::z88 {

// A card in one of the three slots: RAM, an EPROM that slot 3 can program, or flash memory. A card answers in the whole
// megabyte of its slot, over and over; the system looks for it at the top.
class Card {
public:
  enum class Kind : std::uint8_t { Ram, Eprom, IntelFlash, AmdFlash };

  // An empty card: RAM cleared, the others erased.
  Card(Kind kind, std::size_t size);
  // A card with an image on it. Throws std::runtime_error if it isn't one.
  Card(std::span<const std::uint8_t> image, const std::string& name);

  // What the machine's settings call them ("ram128", "eprom32", "flash1024", "amd512").
  [[nodiscard]] static Card from_setting(const std::string& value);

  [[nodiscard]] Kind kind() const { return kind_; }
  [[nodiscard]] std::size_t size() const;
  [[nodiscard]] const std::uint8_t* data() const;

  // `address`: in the slot, 20 bits. `clock`: now, in processor cycles.
  [[nodiscard]] std::uint8_t read(std::uint32_t address, std::int64_t clock);
  void write(std::uint32_t address, std::uint8_t value, bool vpp, std::int64_t clock);
  // A programming pulse with the signals Blink's EPR register gives.
  void program(std::uint32_t address, std::uint8_t value, std::uint8_t signals);
  void poke(std::uint32_t address, std::uint8_t value);

  // Off and on: RAM is lost, the others keep what they hold.
  void lose_power();
  // Puts back contents saved from data().
  void restore(std::span<const std::uint8_t> contents);

  // The card has been written to since its image went in.
  [[nodiscard]] bool changed() const;
  void sync_state(emu::StateArchive& archive, const std::string& name);

private:
  void catch_up(std::int64_t clock);

  Kind kind_;
  std::vector<std::uint8_t> bytes_; // RAM's and an EPROM's
  std::unique_ptr<devices::I28f008sa> intel_;
  std::unique_ptr<devices::Am29f040> amd_;
  std::int64_t clock_ = 0; // when the flash chip was last brought up to date
  bool changed_ = false;
};

} // namespace vitrine::cores::z88
