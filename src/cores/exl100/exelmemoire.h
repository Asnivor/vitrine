// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::exl100 {

// The Exelmemoire: 16K of battery-backed memory ("CRAM") at 8000-BFFF, or two volumes of it, A and B, and CROS, the system
// for it, in 8K of ROM at D000-EFFF. A read of 0138 brings in volume A and a write volume B. A program marked at 8000 is
// started by the machine at a reset.
//
// Its slot has what is in the memory: `.cram`, a program that lies at 8000 or the whole memory, and `.bkp`, a copy of a
// volume that ExelDOS's CRAMDISK made. With nothing in it the cartridge has its own memory, which the battery keeps.
class Exelmemoire final : public QueuedSlot<std::vector<std::uint8_t>>, public emu::SaveRam {
public:
  static constexpr std::size_t kVolume = 16384, kRomSize = 8192;
  static constexpr std::uint16_t kVolumePort = 0x0138;

  // `rom`: CROS; empty if it isn't there, which a program at 8000 doesn't mind. `exchanged` is called when other contents
  // have been put in.
  Exelmemoire(std::vector<std::uint8_t> rom, int volumes, std::function<void()> exchanged);

  void reset() { volume_ = 0; }
  void select_volume(int volume) { volume_ = volumes_ > 1 ? volume : 0; }
  [[nodiscard]] std::optional<std::uint8_t> read(std::uint16_t address) const;
  void write(std::uint16_t address, std::uint8_t value);
  // The 64K's other half, at 0200-7FFF, where the machine has it in: CROS 1.1 keeps its variables from 0200 on.
  [[nodiscard]] std::optional<std::uint8_t> read_low(std::uint16_t address) const;
  void write_low(std::uint16_t address, std::uint8_t value);

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  void select(std::optional<std::size_t> index) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;
  void sync_state(emu::StateArchive& archive);

  // ---- SaveRam: its own memory ----
  [[nodiscard]] std::string save_ram_name() const override { return volumes_ > 1 ? "Exelmemoire-64K" : "Exelmemoire"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override;
  void load_save_ram(std::span<const std::uint8_t> data) override;

private:
  void changed(bool restored) override;
  [[nodiscard]] std::size_t size() const { return static_cast<std::size_t>(volumes_) * kVolume; }

  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, 2 * kVolume> ram_{}, own_{}; // what is in, and its own while something else is
  std::array<std::uint8_t, 2 * kVolume> low_{};
  int volumes_;
  int volume_ = 0;
  std::function<void()> exchanged_;
};

} // namespace vitrine::cores::exl100
