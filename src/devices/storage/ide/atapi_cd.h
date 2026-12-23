// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/optical/cd_image/cd_image.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// A CD-ROM drive's side of ATAPI (SFF-8020i): the packet commands, their data, the sense data, and the playing of audio
// tracks. The cable's protocol is IdeChannel's.
class AtapiCd {
public:
  static constexpr int kPacket = 12;

  struct Result {
    bool good = true;
    bool seeks = false;  // the heads move first
    int sectors = 0;     // read from the disc, for the time that takes
    int parameters = 0;  // bytes that the program is to send (MODE SELECT)
  };

  void reset();
  void set_disc(const optical::CdImage* disc);
  [[nodiscard]] const optical::CdImage* disc() const { return disc_; }
  // INQUIRY's and IDENTIFY's words for the drive: 8 and 16 characters, padded with spaces.
  void set_name(std::string vendor, std::string product) {
    vendor_ = std::move(vendor);
    product_ = std::move(product);
  }
  [[nodiscard]] const std::string& vendor() const { return vendor_; }
  [[nodiscard]] const std::string& product() const { return product_; }

  // Carries out a command. Its data is then in data(), a piece at a time: more() fetches the next.
  Result execute(std::span<const std::uint8_t, kPacket> packet);
  void take_parameters(std::span<const std::uint8_t> data);
  [[nodiscard]] std::span<const std::uint8_t> data() const { return data_; }
  bool more();
  [[nodiscard]] std::uint8_t sense_key() const { return sense_key_; }

  [[nodiscard]] bool playing() const { return audio_ == Audio::Playing; }
  // The next 44,100 Hz pair of the track that is playing, or silence.
  std::array<std::int16_t, 2> next_sample();

  void sync_state(emu::StateArchive& archive);

private:
  // As READ SUB-CHANNEL gives them.
  enum class Audio : std::uint8_t { NotValid = 0, Playing = 0x11, Paused = 0x12, Ended = 0x13, None = 0x15 };

  Result fail(int key, int code);
  Result reply(std::span<const std::uint8_t> bytes, std::size_t limit);
  Result read(std::uint32_t block, std::uint32_t count, int sector_bytes);
  Result play(std::int32_t from, std::int32_t to);
  Result read_toc(std::span<const std::uint8_t, kPacket> packet);
  Result read_subchannel(std::span<const std::uint8_t, kPacket> packet);
  Result mode_sense(std::span<const std::uint8_t, kPacket> packet);
  void put_time(std::uint8_t* at, std::int32_t block, bool msf) const;
  [[nodiscard]] std::int32_t time_at(const std::uint8_t* at) const;
  void load_sector();

  const optical::CdImage* disc_ = nullptr;
  std::string vendor_ = "VITRINE ";
  std::string product_ = "CD-ROM          ";
  bool changed_ = false;
  std::uint8_t sense_key_ = 0;
  std::uint8_t sense_code_ = 0;
  bool bcd_times_ = false; // NEC's driver has asked for page 0F, and gives and takes times in BCD from then on

  std::vector<std::uint8_t> data_;
  std::uint32_t block_ = 0;
  std::uint32_t blocks_left_ = 0;
  int sector_bytes_ = 2048;

  Audio audio_ = Audio::None;
  std::int32_t audio_at_ = 0;
  std::int32_t audio_end_ = 0;
  int audio_sample_ = 0; // within the sector
  std::array<std::uint8_t, 4> volume_{0xFF, 0xFF, 0, 0};
  std::array<std::uint8_t, optical::kRawSectorBytes> sector_{};
  std::int32_t sector_held_ = -1; // which one that is
};

} // namespace vitrine::devices
