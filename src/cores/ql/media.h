// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ql/thor.h"
#include "cores/ql/trump_card.h"
#include "devices/storage/ata/ata_device.h"
#include "devices/storage/microdrive/microdrive.h"
#include "emu/media_queue.h"
#include "emu/services.h"

#include <memory>

namespace vitrine::cores::ql {

// What goes in the QL's slots: two microdrive cartridges, a ROM cartridge and, with a Trump Card, two disks. A Thor has
// no Microdrives, and can have a hard disk.
class Media final : public emu::MediaBay, public emu::DriveActivity, public emu::DriveLight {
public:
  static constexpr std::size_t kCartridgeSize = 16 * 1024;

  // `card` and `thor` are null when they aren't there.
  Media(devices::MicrodriveChain& chain, TrumpCard* card, ThorBoard* thor, bool hard_disk);

  // The ROM cartridge's bytes; reads past its end, or with none in, float.
  [[nodiscard]] std::span<const std::uint8_t> cartridge() const;
  // A ROM cartridge goes in or out with the power off: true once after such a change.
  bool take_power_cycle() { return std::exchange(power_cycle_, false); }

  void sync_state(emu::StateArchive& archive);

  [[nodiscard]] std::span<const emu::MediaSlot> slots() const override;
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override;
  void select(std::size_t slot, std::optional<std::size_t> index) override;
  void remove(std::size_t slot, std::size_t index) override;
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override;
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override;
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override;
  bool set_write_protected(std::size_t slot, bool on) override;
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override;
  [[nodiscard]] std::optional<std::vector<std::uint8_t>>
  merge_files(std::size_t slot, std::span<const emu::NamedFile> files) const override;

  [[nodiscard]] std::vector<Drive> drives() const override;
  [[nodiscard]] bool light_on() const override;
  [[nodiscard]] std::string light_label() const override { return "Drive"; }

private:
  struct Medium {
    std::shared_ptr<devices::MicrodriveTape> tape;
    std::shared_ptr<devices::FluxDisk> disk;
    bool sectors = false; // the disk came from a sector image and can go back to one
    std::shared_ptr<devices::AtaImage> hard_disk;
    bool hard_disk_protected = false;
    std::vector<std::uint8_t> rom;
  };

  static constexpr std::size_t kMostSlots = 6;

  // Which of all the slots one of this machine's is.
  [[nodiscard]] std::size_t place(std::size_t slot) const { return first_ + slot; }

  devices::MicrodriveChain& chain_;
  std::array<devices::FloppyDrive, 2>* drives_ = nullptr;
  ThorBoard* thor_;
  std::size_t first_ = 0;
  std::size_t count_ = 0;
  std::array<emu::MediaQueue<Medium>, kMostSlots> queues_;
  bool power_cycle_ = false;
};

} // namespace vitrine::cores::ql
