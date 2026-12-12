// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/ata/ata_device.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::mtx {

// The CFX: a CompactFlash card on an 82C55 at &6C-&6F (Martin Allcorn's modern MTX interface, with its ROM in ROM
// slots 4 and 5). Port A carries the card's data bus's low byte, port B its high byte, port C the control lines:
// bits 0-2 the ATA register, bit 3 CS0, bit 4 CS1, bit 5 WRITE, bit 6 READ, bit 7 the card's RESET. A rising
// WRITE sends ports B:A to the register, a rising READ latches the register into them. (MAME's cfx.cpp and
// MEMU's cfx.c, read for the wiring; the 82C55 in mode 0 only, as the ROM uses it.)
class Cfx {
public:
  bool read(int port, std::uint8_t& value);
  bool write(int port, std::uint8_t value);
  void reset();

  // The card (a raw image or an HDF), or none.
  void insert(std::vector<std::uint8_t> image, std::string name, std::uint64_t hash);
  void eject();
  [[nodiscard]] bool loaded() const { return image_ != nullptr; }
  [[nodiscard]] const std::string& name() const { return name_; }
  [[nodiscard]] std::uint64_t hash() const { return hash_; }
  [[nodiscard]] const devices::AtaImage* image() const { return image_.get(); }

  void sync_state(emu::StateArchive& ar);

private:
  void control(std::uint8_t c);

  std::uint8_t a_ = 0, b_ = 0, c_ = 0, mode_ = 0x9B;  // (the 82C55's reset: every port an input)
  devices::AtaDevice ata_;
  std::unique_ptr<devices::AtaImage> image_;
  std::string name_;
  std::uint64_t hash_ = 0;
};

} // namespace vitrine::cores::mtx
