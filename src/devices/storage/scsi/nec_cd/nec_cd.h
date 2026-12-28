// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/optical/cd_image/cd_image.h"
#include "devices/storage/scsi/bus_target/scsi_bus_target.h"

namespace vitrine::devices {

class NecCd final : public ScsiBusTarget {
public:
  explicit NecCd(std::uint32_t clock);
  void mount(const optical::CdImage* disc);
  void step(const ScsiInitiatorLines& bus, std::uint64_t now);
  // One stereo sample at 44.1 kHz. Returns the end interrupt pulse.
  bool sample(std::int16_t& left, std::int16_t& right);
  void sync_state(emu::StateArchive& archive);

private:
  enum class Mode : std::uint8_t { Playing, Reading, Paused, Stopped };
  void run_command(std::uint64_t now) override;
  void read_block(std::uint32_t lba) override;
  std::int32_t address() const;
  void directory(std::uint64_t now);

  const optical::CdImage* disc_ = nullptr;
  Mode mode_ = Mode::Stopped;
  std::int32_t start_ = 0, position_ = 0, end_ = 0;
  std::uint8_t play_mode_ = 0;
  std::array<std::uint8_t, optical::kRawSectorBytes> audio_{};
  std::uint16_t offset_ = 0;
  std::uint32_t remaining_ = 0;
  std::uint64_t next_sector_ = 0;
};

} // namespace vitrine::devices
