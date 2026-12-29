// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/optical/cd_image/cd_image.h"
#include "devices/storage/optical/laserdisc/disc_head.h"
#include "devices/storage/scsi/bus_target/scsi_bus_target.h"

#include <array>
#include <cstdint>
#include <utility>

namespace vitrine::devices {

// NEC's drive for the PC Engine. In a LaserActive the player turns the same disc: then the head goes on by ticks, of
// which there are 75 in a second, and does what the player says as well as the commands on the bus.
class NecCd final : public ScsiBusTarget, public optical::DiscHead {
public:
  static constexpr int kSamples = 588; // of a sector

  explicit NecCd(std::uint32_t clock);
  void mount(const optical::CdImage* disc);
  void step(const ScsiInitiatorLines& bus, std::uint64_t now);
  // One stereo sample at 44.1 kHz. Returns the end interrupt pulse.
  bool sample(std::int16_t& left, std::int16_t& right);
  void sync_state(emu::StateArchive& archive);

  // ---- in a LaserActive ----
  void turn_by_ticks() { by_ticks_ = true; }
  void tick(); // before the first of a sector's samples
  void set_gain(int of_256) { gain_ = of_256; }
  [[nodiscard]] Sample last_sample() const { return heard_; } // before the fader
  // The sound came to its end, where the program asked to be told.
  [[nodiscard]] bool take_end() { return std::exchange(at_end_, false); }

  [[nodiscard]] const optical::CdImage* disc() const override { return disc_; }
  [[nodiscard]] std::int32_t place() const override { return position_; }
  [[nodiscard]] int track_number() const override;
  [[nodiscard]] bool on_data() const override;
  [[nodiscard]] bool seeking() const override { return mode_ == Mode::Seeking; }
  [[nodiscard]] bool playing() const override { return mode_ == Mode::Playing; }
  void halt() override { mode_ = Mode::Stopped; }
  void hold(bool paused) override;
  void go_to(std::int32_t lba, bool paused, int ticks) override;
  void set_pace(int step, int repeats, std::int32_t first) override;
  void set_stop(std::int32_t lba) override { stop_ = lba; }
  [[nodiscard]] bool take_stop() override { return std::exchange(at_stop_, false); }
  [[nodiscard]] bool take_passed() override { return std::exchange(passed_, false); }
  Sample sample() override;
  [[nodiscard]] bool silent() const override { return mode_ != Mode::Playing; }

private:
  enum class Mode : std::uint8_t { Playing, Reading, Paused, Stopped, Seeking };
  void run_command(std::uint64_t now) override;
  void read_block(std::uint32_t lba) override;
  std::int32_t address() const;
  void directory(std::uint64_t now);
  void load_sound();
  void reach_end();

  const optical::CdImage* disc_ = nullptr;
  Mode mode_ = Mode::Stopped;
  std::int32_t start_ = 0, position_ = 0, end_ = 0;
  std::uint8_t play_mode_ = 0;
  std::array<std::uint8_t, optical::kRawSectorBytes> audio_{};
  std::uint16_t offset_ = 0;
  std::uint32_t remaining_ = 0;
  std::uint64_t next_sector_ = 0;

  bool by_ticks_ = false;
  bool by_player_ = false; // the player set it off: its pace holds, and a command's end doesn't
  Mode then_ = Mode::Paused;
  int wait_ = 0;
  int step_ = 1;
  int repeats_ = 1;
  int repeated_ = 0;
  std::int32_t first_ = 0;
  std::int32_t stop_ = kNoStop;
  bool at_stop_ = false;
  bool passed_ = false;
  bool at_end_ = false;
  int gain_ = 256;
  Sample heard_;
};

} // namespace vitrine::devices
