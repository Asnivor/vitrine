// SPDX-License-Identifier: GPL-3.0-or-later AND ISC
// Copyright (c) 2004-2025 ares team, Near et al
// Derived from: ares @ 620acad1fa ares/sfc/coprocessor/msu1/*
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/services.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace vitrine::cores::snes {

// A game's ROM with the MSU-1's files: <game>.msu, which the program reads, and <game>-<number>.pcm, its music. They
// are one medium here, and the spans look into it.
struct Msu1Pack {
  std::span<const std::uint8_t> rom;
  std::span<const std::uint8_t> data;
  std::vector<std::pair<std::uint16_t, std::span<const std::uint8_t>>> tracks;

  [[nodiscard]] static std::optional<std::vector<std::uint8_t>> bundle(std::span<const emu::NamedFile> files);
  // Nothing when the image is no such bundle: a ROM by itself.
  [[nodiscard]] static std::optional<Msu1Pack> open(std::span<const std::uint8_t> image);
};

// The MSU-1, a chip of 2010 for cartridges on a flash card: it plays music in CD quality and reads up to 4G of data.
// Its eight registers are at 2000h to 2007h in the banks that have the console's own.
class Msu1 {
public:
  static constexpr int kRate = 44'100;
  // A change of level, by the number of the sample that it comes with.
  struct Step {
    std::int64_t sample = 0;
    std::int32_t left = 0;
    std::int32_t right = 0;
  };

  Msu1();

  // Its files stay where they are for as long as they are in.
  void insert(Msu1Pack pack);
  void remove() { insert({}); }
  void power_on(std::int64_t sample);

  [[nodiscard]] bool is_there() const { return there_; }
  [[nodiscard]] static constexpr bool answers(std::uint32_t address) { return (address & 0x40FFF8) == 0x2000; }

  // The music goes on up to this sample, counted from the start of the console's clock; unheard while the console's
  // own sound is switched off.
  void run_to(std::int64_t sample, bool muted);
  [[nodiscard]] std::uint8_t read(unsigned number);
  void write(unsigned number, std::uint8_t value);

  // The levels to play; whoever plays them takes them out.
  [[nodiscard]] std::vector<Step>& steps() { return steps_; }

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::uint32_t kHeader = 8; // "MSU1" and the sample that a loop goes back to
  static constexpr std::uint32_t kNoTrack = 0xFFFFFFFF;

  void open_track();

  Msu1Pack pack_;
  std::span<const std::uint8_t> track_;
  bool there_ = false;
  std::uint32_t data_seek_ = 0;
  std::uint32_t data_place_ = 0;
  std::uint16_t track_number_ = 0;
  std::uint32_t place_ = 0;
  std::uint32_t loop_ = kHeader;
  std::uint32_t resume_track_ = kNoTrack;
  std::uint32_t resume_place_ = 0;
  std::uint8_t volume_ = 0;
  bool missing_ = true; // the track that was asked for
  bool playing_ = false;
  bool repeats_ = false;
  std::int64_t sample_ = 0;
  std::int32_t left_ = 0;
  std::int32_t right_ = 0;
  std::vector<Step> steps_;
};

} // namespace vitrine::cores::snes
