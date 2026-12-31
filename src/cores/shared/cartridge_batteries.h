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
  // For a machine whose save RAM began with one memory of `size` by itself in earlier versions.
  CartridgeBatteries(std::string name, std::string former, std::size_t size)
      : name_(std::move(name)), former_(std::move(former)), former_size_(size) {}

  // A cartridge goes in: `memory` gets what it held before, or noughts. It stays the machine's, and has to outlive
  // the cartridge's stay.
  void insert(std::string cartridge, std::span<std::uint8_t> memory);
  // One more, beside those that are in. `original` is what a memory that can be written begins with, for noughts.
  void add(std::string cartridge, std::span<std::uint8_t> memory, std::span<const std::uint8_t> original = {});
  // One that is in.
  void take_out(std::span<const std::uint8_t> memory);
  // All of them.
  void remove();
  // Whether one that is in differs from its original; and that it is kept elsewhere now, so that it needn't be here.
  [[nodiscard]] bool changed(std::span<const std::uint8_t> memory) const;
  void kept_elsewhere(std::span<const std::uint8_t> memory);

  // ---- emu::SaveRam ----
  [[nodiscard]] std::string save_ram_name() const override { return name_; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override;
  void load_save_ram(std::span<const std::uint8_t> data) override;
  [[nodiscard]] std::vector<std::uint8_t> elsewhere() const override { return pack(kept_); }
  bool put_elsewhere(std::span<const std::uint8_t> data) override;

  // The other cartridges' memories; those of the present ones are the machine's to save, after this.
  void sync_state(emu::StateArchive& archive);

private:
  struct Kept {
    std::string cartridge;
    std::vector<std::uint8_t> bytes; // without the noughts at its end
  };
  struct Present {
    std::string cartridge;
    std::span<std::uint8_t> memory;
    std::vector<std::uint8_t> original;
  };

  static void keep(std::vector<Kept>& all, const Present& present);
  static std::vector<std::uint8_t> pack(const std::vector<Kept>& all);
  static std::vector<Kept> unpack(std::span<const std::uint8_t> data);
  void fill(const Present& present) const;
  [[nodiscard]] const Present* holder(std::span<const std::uint8_t> memory) const;

  std::string name_, former_;
  std::size_t former_size_ = 0;
  std::vector<Kept> kept_;
  std::vector<Present> present_;
};

} // namespace vitrine::cores
