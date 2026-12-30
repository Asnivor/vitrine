// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b
//               src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Hardware/Datacorder/DatacorderDevice.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/zxspectrum/hardware/loader_accel.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace vitrine::cores::zx {

class SpectrumBase;

// The Spectrum's tape connection: the deck's EAR level on port &FE bit 6, the MIC/EAR output when
// the tape is stopped, the tape-noise beeper, and auto play/stop: the tape starts when the CPU is
// seen polling the EAR bit in a loader-like loop, and stops when it has not been read for a while.
class Datacorder final : public devices::TapeHost {
public:
  Datacorder(SpectrumBase& machine, bool auto_play);

  void load(std::vector<devices::TapeBlock> blocks);
  void eject();
  [[nodiscard]] bool loaded() const { return deck_.loaded(); }
  [[nodiscard]] devices::TapeDeck& deck() { return deck_; }
  [[nodiscard]] bool playing() const { return deck_.playing(); }

  void play() { deck_.play(); }
  void record() { deck_.record(); }  // RECORD with PLAY: MIC (port &FE bit 3) goes onto the tape
  void stop() { deck_.stop(); }
  void rewind() { deck_.rewind(); }
  void skip_block(bool forward) { deck_.skip_block(forward); }
  // Winds to a block's start, keeping the deck playing or stopped as it was.
  void seek_block(int index) { deck_.set_current_block(index); }
  void reset() { deck_.reset(); }
  void tape_cycle() { deck_.tape_cycle(); }
  void end_frame() { monitor_frame(); }
  // Loader acceleration (hardware/loader_accel.h), a sync setting.
  void set_accelerate(bool on) { accelerate_ = on; }
  [[nodiscard]] LoaderAccel& accel() { return accel_; }

  bool read_port(std::uint16_t port, int& result);
  bool write_port(std::uint16_t port, std::uint8_t value);

  void sync_state(emu::StateArchive& ar);

  // TapeHost
  [[nodiscard]] std::int64_t total_cycles() const override;
  [[nodiscard]] bool is_48k_mode() const override;
  void feed_beeper(bool ear_level) override;
  void notify_play() override;
  void notify_stop() override;
  void notify_rewind() override;
  void notify_next_block(const std::string& info) override;
  void notify_prev_block(const std::string& info) override;
  void notify_stopped_auto() override;
  void notify_stop_command() override { monitor_timeout_ = 2000; }

private:
  void monitor_read();
  void monitor_frame();
  [[nodiscard]] int monitor_frames() const;
  void auto_stop();

  SpectrumBase& machine_;
  devices::TapeDeck deck_;
  bool auto_play_;
  bool accelerate_ = false;
  LoaderAccel accel_;
  std::int64_t last_in_cycle_ = 0;
  int monitor_count_ = 0;
  int monitor_timeout_ = 0;
  std::uint16_t monitor_last_pc_ = 0;
  std::array<std::uint16_t, 7> monitor_last_regs_{};
  bool monitor_have_regs_ = false;
};

} // namespace vitrine::cores::zx
