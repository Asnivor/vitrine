// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ibmpc/time.h"
#include "devices/sound/gf1/gravis_ultrasound.h"
#include "devices/sound/saa1099/saa1099.h"
#include "devices/sound/sound_blaster/sound_blaster.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/sound/ymopl/ymopl.h"
#include "emu/services.h"
#include "emu/settings.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::ibmpc {

// What makes sound in the slots and at the printer port: AdLib's card, Creative's, a converter at the printer port, and
// Roland's MPU-401 with a MIDI socket, and Gravis' UltraSound beside any of them. The board passes on their ports,
// interrupts and DMA channels, and gives the synth they play into.
class SoundCards final : public emu::MidiOut {
public:
  enum class Card : std::uint8_t { kNone, kAdLib, kGameBlaster, kSb15, kSb20, kSbPro, kSb16 };
  enum class Dac : std::uint8_t { kNone, kCovox, kDisney };
  // The sound clock is three to one of the timer's, or 3.58 MHz.
  static constexpr std::int64_t kSoundTicks = kTimerTicks / 3;

  struct Config {
    Card card = Card::kNone;
    Dac dac = Dac::kNone;
    bool midi = false;
    bool ultrasound = false;
    bool later_machine = false; // whether interrupt 5 is free, as it isn't in an XT with a hard disk
  };
  [[nodiscard]] static Config config(const emu::SettingsValues& settings, bool later_machine);
  SoundCards(const Config& config, devices::StereoSynth& synth);

  void reset();

  [[nodiscard]] bool answers(int port) const;
  std::uint8_t read(int port, std::int64_t time);
  void write(int port, std::uint8_t value, std::int64_t time);
  // The printer port's lines, where a converter is plugged in instead of a printer.
  [[nodiscard]] bool has_dac() const { return config_.dac != Dac::kNone; }
  [[nodiscard]] std::uint8_t dac_status(std::int64_t time);
  void write_dac(int port, std::uint8_t value, std::int64_t time);

  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const;

  // The interrupt and DMA lines of the Sound Blaster, or -1; and of the MPU-401, on interrupt 2 (9 on an AT).
  [[nodiscard]] int interrupt_line() const { return blaster_ ? blaster_->interrupt_line() : -1; }
  [[nodiscard]] bool interrupt() const { return blaster_ && blaster_->interrupt(); }
  [[nodiscard]] bool has_midi() const { return config_.midi; }
  [[nodiscard]] bool midi_interrupt() const { return midi_answers_ != 0; }
  [[nodiscard]] devices::SoundBlaster* blaster() { return blaster_ ? &*blaster_ : nullptr; }
  [[nodiscard]] devices::GravisUltrasound* ultrasound() { return ultrasound_ ? &*ultrasound_ : nullptr; }
  // Whether one of the cards holds the interrupt line, 3 to 15.
  [[nodiscard]] bool requests(int line) const {
    return (interrupt() && interrupt_line() == line) ||
           (ultrasound_ && ultrasound_->interrupt_line() == line && ultrasound_->interrupt());
  }
  [[nodiscard]] int byte_channel() const { return blaster_ ? blaster_->byte_channel() : -1; }
  [[nodiscard]] int word_channel() const {
    return blaster_ && config_.card == Card::kSb16 ? blaster_->word_channel() : -1;
  }

  // The frame's sound begins at `start`.
  void begin_frame(std::int64_t start);
  // Before a frame runs: the host has taken what the last one sent.
  void clear_midi() { midi_sent_.clear(); }
  void end_frame(std::int64_t end);

  void set_record_midi(bool on) { record_midi_ = on; }
  [[nodiscard]] std::span<const Byte> midi_sent() const override { return midi_sent_; }
  [[nodiscard]] bool record_midi() const override { return record_midi_; }

  void sync_state(emu::StateArchive& archive);

private:
  [[nodiscard]] int sound_time(std::int64_t time) const;
  void send_midi(std::uint8_t value, std::int64_t time);
  void answer_midi(std::uint8_t value);
  void write_midi(int port, std::uint8_t value, std::int64_t time);
  void set_dac_level(int level, std::int64_t time);
  void update_gains();

  Config config_;
  devices::StereoSynth& synth_;
  std::int64_t frame_start_ = 0;

  std::optional<devices::YmOpl> opl_;
  std::optional<devices::SoundBlaster> blaster_;
  std::optional<devices::GravisUltrasound> ultrasound_;
  std::vector<devices::Saa1099> game_blaster_; // its two chips
  std::uint8_t game_blaster_latch_ = 0xFF;

  // The converter at the printer port. Disney's takes its bytes from a queue of 16, 7000 times a second.
  std::uint8_t dac_data_ = 0x80;
  std::uint8_t dac_control_ = 0;
  std::array<std::uint8_t, 16> queue_{};
  std::uint8_t queue_count_ = 0;
  std::int64_t queue_event_ = kNever;
  int dac_level_ = 0;

  std::array<std::uint8_t, 4> midi_answer_{};
  std::uint8_t midi_answers_ = 0;
  std::uint8_t midi_parameters_ = 0; // bytes of a command that are not for the socket
  bool uart_ = false;
  bool record_midi_ = true;
  std::vector<Byte> midi_sent_;
};

} // namespace vitrine::cores::ibmpc
