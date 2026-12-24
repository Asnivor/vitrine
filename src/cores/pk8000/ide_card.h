// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/storage/ata/ata_device.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::pk8000 {

// The drive interface of the PK8000's present users: an 8255 at ports &50-&53 between the machine and an ATA drive or
// a CompactFlash card, and its slot.
//
//   port A  the drive's lines: bits 0-2 the register, 3 and 4 the two chip selects, 5 write, 6 read, 7 reset
//   port B  the data's upper byte      port C  the lower
//
// The wiring is the one that the card's own ROM works, and Emu80's configuration (pk8000_hdd.conf) describes.
class IdeCard final : public QueuedSlot<std::shared_ptr<devices::AtaImage>> {
public:
  IdeCard() : QueuedSlot({"hdd", "Hard disk or card", {"img", "hdd", "hdf"}}) {}

  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;

  void reset();
  [[nodiscard]] std::uint8_t read(int reg);
  void write(int reg, std::uint8_t value);

  void sync_state(emu::StateArchive& archive);

private:
  struct Lines {
    IdeCard& card;
    void ppi_port_a_output(int /*value*/) {}
    void ppi_port_c_output(int /*latch*/, bool /*lower_out*/, bool /*upper_out*/) {}
    [[nodiscard]] int ppi_port_a_input() { return 0xFF; }
    [[nodiscard]] int ppi_port_b_input() { return card.data_ >> 8; }
    [[nodiscard]] int ppi_port_c_pins() { return card.data_ & 0xFF; }
  };

  void changed(bool restored) override;
  void control(std::uint8_t lines);

  Lines lines_{*this};
  devices::Ppi8255<Lines> ppi_{lines_};
  devices::AtaDevice drive_;
  std::uint8_t control_ = 0;
  std::uint16_t data_ = 0; // what the drive last gave
};

} // namespace vitrine::cores::pk8000
