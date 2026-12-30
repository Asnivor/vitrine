// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/philips/cdicdic.cpp, cdicdic.h, Copyright (c) Ryan Holtz, Vincent Halver

#pragma once

#include "devices/sound/xa_adpcm/xa_adpcm.h"
#include "devices/storage/optical/cd_image/cd_image.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// Philips' CDIC (IMS66490), the CD interface controller of the first CD-i players: it finds sectors on the disc by
// their file and channel, puts them into its 15K of memory in turn, and plays sound, from the disc or out of that
// memory. See README.md.
class Cdic {
public:
  static constexpr std::size_t kRamSize = 0x3C00;
  static constexpr int kSectorsInSecond = 75;

  using Sample = XaAdpcm::Sample;

  Cdic() { reset(); }

  void reset();
  // The disc in the drive, or none.
  void set_disc(const optical::CdImage* disc) { disc_ = disc; }

  // Every 75th of a second.
  void tick();

  // Words, by the offset in its 16K, whose last kilobyte are the registers. `mask` tells which bytes are written.
  [[nodiscard]] std::uint16_t read(std::uint32_t offset);
  [[nodiscard]] std::uint16_t peek(std::uint32_t offset) const;
  void write(std::uint32_t offset, std::uint16_t value, std::uint16_t mask);

  // The register that begins a transfer by the processor's DMA, which is the machine's to do.
  static constexpr std::uint32_t kTransfer = 0x3FF8;
  [[nodiscard]] std::uint16_t ram_word(std::uint32_t offset) const;
  void set_ram_word(std::uint32_t offset, std::uint16_t value);

  [[nodiscard]] bool interrupt() const { return ((sector_buffer_ | sound_buffer_) & 0x8000) != 0; }
  [[nodiscard]] std::uint8_t vector() const { return static_cast<std::uint8_t>(vector_); }

  // How loud each side goes to each: left to left, left to right, right to right, right to left.
  void set_attenuation(const std::array<std::uint8_t, 4>& levels) { attenuation_ = levels; }
  void set_muted(bool muted) { muted_ = muted; }

  // The sound's samples in a second, and the next one of them.
  [[nodiscard]] int sound_rate() const { return sound_rate_; }
  [[nodiscard]] Sample next_sample();

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kSubcode = 12;

  enum class Reading : std::uint8_t { None, Contents, Mode1, Mode2, Sound };
  using Sector = std::array<std::uint8_t, optical::kRawSectorBytes>;
  using Subcode = std::array<std::uint8_t, kSubcode>;

  void command();
  void begin_reading(Reading reading);
  void stop_reading();
  [[nodiscard]] std::int32_t place() const;

  void sound_tick();
  void play_out_of_ram();
  void sector_tick();
  void read_sector();
  bool selects(const Sector& sector);
  [[nodiscard]] bool selects_sound(const Sector& sector) const;
  [[nodiscard]] Subcode contents() const;
  [[nodiscard]] Subcode position() const;
  void store(const Sector& sector, const Subcode& subcode);

  void begin_sound(int rate);
  void play_packed(XaAdpcm::Coding coding, std::span<const std::uint8_t, XaAdpcm::kSectorBytes> data);
  void play_plain(const Sector& sector);

  std::array<std::uint8_t, kRamSize> ram_{};

  std::uint16_t command_ = 0;
  std::uint32_t time_ = 0;
  std::uint16_t file_ = 0;
  std::uint32_t channels_ = 0;
  std::uint16_t sound_channels_ = 0;
  std::uint16_t sound_buffer_ = 0;
  std::uint16_t sector_buffer_ = 0;
  std::uint16_t sound_control_ = 0;
  std::uint16_t vector_ = 0;
  std::uint16_t data_control_ = 0;

  const optical::CdImage* disc_ = nullptr;
  Reading reading_ = Reading::None;
  std::uint8_t searches_ = 0; // sectors' time until the head is there
  std::int32_t sector_ = 0;

  std::uint8_t sound_left_ = 0;   // sectors' time until the next one is played out of the memory
  std::uint8_t sound_length_ = 0; // of the last one
  bool plays_ram_ = false;
  std::uint16_t sound_place_ = 0;
  XaAdpcm decoder_;
  std::array<std::uint8_t, 4> attenuation_{};
  bool muted_ = false;
  int sound_rate_ = XaAdpcm::kRate;
  std::vector<Sample> sound_;
  std::size_t played_ = 0; // of these
};

} // namespace vitrine::devices
