// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// A Commander X16's cartridge file (.crt, "CX16 CARTRIDGE"): what each of the 224 banks that a cartridge can have at
// $C000 is, and what is in it.
struct X16Cartridge {
  static constexpr std::size_t kBanks = 224;
  static constexpr std::size_t kBankSize = 0x4000;

  enum class BankType : std::uint8_t {
    kNone = 0,
    kRom = 1,
    kRam = 2,
    kFilledRam = 3,
    kBatteryRam = 4,
    kFilledBatteryRam = 5
  };
  struct Bank {
    BankType type = BankType::kNone;
    std::vector<std::uint8_t> data; // empty: nothing there

    [[nodiscard]] bool writable() const { return type != BankType::kNone && type != BankType::kRom; }
    [[nodiscard]] bool battery() const { return type == BankType::kBatteryRam || type == BankType::kFilledBatteryRam; }
  };

  std::string title;
  std::string author;
  std::string copyright;
  std::string version;
  std::array<Bank, kBanks> banks;
  bool saved = false; // the machine has written to memory that a battery keeps

  [[nodiscard]] static bool recognise(std::span<const std::uint8_t> bytes);
  // Throws std::runtime_error, with a reason for the user.
  [[nodiscard]] static X16Cartridge read(std::span<const std::uint8_t> bytes);
  // The file again, with what its battery keeps in it.
  [[nodiscard]] std::vector<std::uint8_t> write() const;
};

} // namespace vitrine::devices
