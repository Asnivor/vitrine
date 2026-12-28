// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/services.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores {

// What the batteries in a console's cartridges have kept, for every cartridge that has been in: a session has one save
// RAM, and cartridges come and go. Only memories with something in them are kept.
class CartridgeBatteries final : public emu::SaveRam {
public:
  explicit CartridgeBatteries(std::string name) : name_(std::move(name)) {}

  // A cartridge goes in: `memory` gets what it held before, or noughts. It stays the machine's, and has to outlive
  // the cartridge's stay.
  void insert(std::string cartridge, std::span<std::uint8_t> memory);
  void remove();

  // ---- emu::SaveRam ----
  [[nodiscard]] std::string save_ram_name() const override { return name_; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override;
  void load_save_ram(std::span<const std::uint8_t> data) override;

  // The other cartridges' memories; the present one's is the machine's to save, after this.
  void sync_state(emu::StateArchive& archive);

private:
  struct Kept {
    std::string cartridge;
    std::vector<std::uint8_t> bytes; // without the noughts at its end
  };

  static void keep(std::vector<Kept>& all, const std::string& cartridge, std::span<const std::uint8_t> memory);
  static std::vector<std::uint8_t> pack(const std::vector<Kept>& all);
  static std::vector<Kept> unpack(std::span<const std::uint8_t> data);
  void fill_memory();

  std::string name_;
  std::vector<Kept> kept_;
  std::string cartridge_; // empty without one
  std::span<std::uint8_t> memory_;
};

} // namespace vitrine::cores
