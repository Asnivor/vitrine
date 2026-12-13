// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/media_queue.h"
#include "emu/services.h"

#include <array>

namespace vitrine::cores::ti99 {

// A command module presents independent GROM and CPU ROM spaces.
// V9T9 images use one file per socket. RPK describes the sockets in
// layout.xml. Only CPU writes clock the bank latch.
class Cartridge {
public:
  static constexpr int kBase = 0x6000;
  static constexpr int kBankSize = 8192;
  static constexpr int kRamBase = 0x7000;
  static constexpr int kGromSize = 65536 - kBase;
  static Cartridge load(std::span<const std::uint8_t> image, const std::string& name);
  static std::optional<std::vector<std::uint8_t>> merge(std::span<const emu::NamedFile> files);
  bool combine(const Cartridge& previous);
  std::uint64_t hash() const;
  std::uint8_t read(std::uint16_t address) const;
  void write(std::uint16_t address, std::uint8_t value);
  void sync_state(emu::StateArchive& archive);

  std::array<std::uint8_t, kGromSize> grom_{};
  std::array<std::uint8_t, 4096> ram_{};
  bool mini_ = false;
  int bank_ = 0;

private:
  void socket(char type, std::span<const std::uint8_t> data);
  std::array<std::uint8_t, 2 * kBankSize> rom_{};
  std::string title_;
  enum Socket { kFirst = 1, kSecond = 2, kGraphics = 4 };
  int sockets_ = 0;
};

} // namespace vitrine::cores::ti99
