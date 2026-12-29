// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) Olivier Galibert
// Derived from: MAME @ db241df3f0 src/devices/bus/nscsi/cd.cpp (the Apple drive's commands and answers)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "devices/storage/optical/cd_image/cd_image.h"
#include "devices/storage/scsi/bus_target/scsi_bus_target.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Apple's CD-ROM drive (the AppleCD SC and 150): a Sony CDU-8002 with Apple's own commands for a disc's contents and
// its audio, which Apple's CD-ROM software asks for (README.md).
class AppleCd final : public ScsiBusTarget {
public:
  static constexpr int kSampleRate = 44100;

  // `clock`: what the times count, in hertz.
  AppleCd(int id, std::uint32_t clock);

  // The disc in the drive, or none. The drive itself is always there.
  void set_disc(const optical::CdImage* disc);
  [[nodiscard]] const optical::CdImage* disc() const { return disc_; }
  // Whether the computer has sent the disc out since the last call.
  bool take_ejected();
  // The bus's reset, and power on.
  void reset();

  [[nodiscard]] bool playing() const { return audio_ == Audio::kPlaying; }
  // The next pair at kSampleRate of the track that is playing, or silence.
  std::array<std::int16_t, 2> next_sample();

  void sync_state(emu::StateArchive& archive);

private:
  // As AUDIO STATUS gives them.
  enum class Audio : std::uint8_t { kPlaying = 0, kPaused = 1, kEnded = 3, kNone = 5 };

  void run_command(std::uint64_t now) override;
  void read_block(std::uint32_t lba) override;
  void take_parameters(std::span<const std::uint8_t> data) override;

  void inquiry(std::uint64_t now);
  void mode_sense(std::uint64_t now);
  void read(std::uint32_t lba, std::uint32_t blocks, std::uint64_t now);
  void read_toc(std::uint64_t now);
  void read_header(std::uint64_t now);
  void read_q(std::uint64_t now);
  void audio_status(std::uint64_t now);
  void search(std::uint64_t now);
  void play(std::uint64_t now);
  void stop(std::uint64_t now);
  void eject(std::uint64_t now);
  void start_audio(std::int32_t from, bool paused);
  // The disc's address in a command: a block, a time or a track's start.
  [[nodiscard]] std::int32_t address() const;
  [[nodiscard]] std::int32_t track_start(int number) const; // the lead-out's, past the last
  [[nodiscard]] std::int32_t track_end(int number) const;
  [[nodiscard]] std::uint32_t blocks_a_sector() const;
  [[nodiscard]] std::uint64_t read_time(std::uint32_t lba, std::uint32_t blocks, std::uint64_t now);

  const optical::CdImage* disc_ = nullptr;
  bool ejected_ = false;
  bool locked_ = false;               // PREVENT MEDIUM REMOVAL
  std::uint64_t read_ahead_from_ = 0; // when the drive began to read on past the last block sent

  Audio audio_ = Audio::kNone;
  std::int32_t audio_at_ = 0;
  std::int32_t audio_end_ = 0;
  std::int32_t stop_at_ = 0; // where AUDIO STOP asked playing to end
  int audio_sample_ = 0;     // within the sector
  std::array<std::uint8_t, 2> volume_{0xff, 0xff};
  std::array<std::uint8_t, optical::kRawSectorBytes> sector_{};
  std::int32_t sector_held_ = -1; // which one that is
};

} // namespace vitrine::devices
