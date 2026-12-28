// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont, Tim Douglas
// Derived from: MAME @ db241df3f0 src/devices/sound/asc.cpp and asc.h, BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>

namespace vitrine::devices {

// The Apple Sound Chip (344S0063) of the Macintosh II and SE/30, and the cut-down one inside the LC's V8. Two banks of
// 1 KB hold either two FIFOs of samples (mode 1) or four 512-byte waveforms, each played at its own rate (mode 2). See
// README.md.
//
// The machine calls tick() once per sample and takes the two levels after it.
class AppleSoundChip {
public:
  enum class Model : std::uint8_t {
    kAsc, // the chip itself
    kV8,  // the V8's: one FIFO, mono, always in FIFO mode
  };
  // Addresses: the two banks, then the registers.
  static constexpr int kBankSize = 0x400;
  static constexpr int kRegisters = 0x800;
  static constexpr int kRegisterCount = 0x800;
  // One voice at its loudest swings this far either way in levels(); mode 2 adds four of them.
  static constexpr int kVoiceSwing = 128;

  struct Levels {
    int left = 0;
    int right = 0;
  };

  explicit AppleSoundChip(Model model) : model_(model) { reset(); }
  void reset();

  // Addresses are 0 to 0xfff.
  std::uint8_t read(int address);
  void write(int address, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek(int address) const;

  // One sample period.
  void tick();
  [[nodiscard]] Levels levels() const { return levels_; }
  // The three bits that the board's amplifiers take (0 silent, 7 loudest).
  [[nodiscard]] int volume() const { return regs_[kVolume] >> 5; }
  // The /INT output, true for asserted.
  [[nodiscard]] bool interrupt() const { return interrupt_; }

  void sync_state(emu::StateArchive& archive);

private:
  // Registers, from 0x800.
  enum Register : int {
    kVersion = 0,
    kMode = 1,
    kControl = 2,
    kFifoMode = 3,
    kFifoStatus = 4,
    kWavetableControl = 5,
    kVolume = 6,
    kClockRate = 7,
    kBatmanControl = 8,
    kWavetables = 0x10, // each voice's phase and increment, four bytes each
    kWavetablesEnd = 0x30,
  };
  enum Mode : std::uint8_t { kOff = 0, kFifo = 1, kWavetable = 2 };
  // The FIFO status register. Bank B's are the same two, two bits up.
  static constexpr std::uint8_t kHalfEmpty = 0x01;
  static constexpr std::uint8_t kEmptyOrFull = 0x02;
  static constexpr std::size_t kVoices = 4;

  struct Fifo {
    std::uint16_t read = 0;
    std::uint16_t write = 0;
    std::uint16_t count = 0;
  };

  [[nodiscard]] bool stereo() const { return (regs_[kControl] & 0x02) != 0; }
  void push(std::size_t bank, std::uint8_t value);
  int pop(std::size_t bank, int level);
  void tick_fifo();
  void tick_wavetable();
  void update_v8_status();
  void write_register(int reg, std::uint8_t value);
  [[nodiscard]] static std::size_t voice_of(int reg) { return static_cast<std::size_t>(reg - kWavetables) / 8; }

  Model model_;
  std::array<std::array<std::uint8_t, kBankSize>, 2> banks_{};
  std::array<Fifo, 2> fifos_{};
  std::array<std::uint8_t, kRegisterCount> regs_{};
  std::array<std::uint32_t, kVoices> phase_{}; // 9.15 fixed point: a place in the waveform
  std::array<std::uint32_t, kVoices> increment_{};
  Levels levels_{};
  bool interrupt_ = false;
};

} // namespace vitrine::devices
