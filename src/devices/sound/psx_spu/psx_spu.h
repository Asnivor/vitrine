// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// SPU registers are addressed by byte offset from 1F801C00h. The transfer
// sequencer works in halfwords and the DMA port packs two per bus word.
class PsxSpu {
public:
  enum Port : unsigned {
    kIrqAddress = 0x1a4, kAddress = 0x1a6, kData = 0x1a8, kControl = 0x1aa,
    kRamControl = 0x1ac, kStatus = 0x1ae
  };

  unsigned read(unsigned offset) const;
  void write(unsigned offset, unsigned value);
  bool request(bool write) const;
  void dma_write(unsigned word);
  unsigned dma_read();
  void advance(unsigned clocks);
  unsigned quiet() const; // the clocks before which a transfer can't interrupt
  unsigned until_request() const; // the clocks before which it asks for no more data, or has none
  bool irq() const { return irq_; }
  using Stereo = std::array<int, 2>;
  Stereo sample(Stereo cd = {});
  std::span<std::uint16_t> ram() { return ram_; }
  void sync_state(emu::StateArchive& archive);

private:
  enum Stage : unsigned { kIdle, kAttack, kDecay, kSustain, kRelease };
  struct Voice {
    std::array<std::int16_t, 31> samples{};
    unsigned address = 0, pitch = 0, flags = 0, counter = 0;
    unsigned stage = kIdle;
    bool decoded = false;
  };
  void decode(unsigned channel);
  int voice(unsigned channel, int previous);
  void envelope(unsigned channel);
  int volume(unsigned channel, unsigned side);
  void noise();
  Stereo reverb(Stereo input);
  std::array<std::int16_t, 128> send_{}, wet_{};
  unsigned tap_ = 0, reverb_address_ = 0;
  void check_irq(unsigned address);
  unsigned flags(unsigned offset) const;
  std::array<Voice, 24> voices_{};
  std::array<unsigned, 50> sweep_{};
  unsigned noise_ = 0, capture_ = 0;
  int noise_timer_ = 0;
  unsigned key_on_ = 0, key_off_ = 0;
  enum Mode : unsigned { kStop, kManual, kWrite, kRead };
  unsigned mode() const { return (applied_ >> 4) & 3; }
  bool busy() const;
  bool watches() const; // for an address, to interrupt there
  void apply();
  void transfer();
  void push(unsigned half);
  unsigned pop();

  std::array<std::uint16_t, 262144> ram_{};
  std::array<std::uint16_t, 512> registers_{};
  std::array<std::uint16_t, 32> fifo_{};
  unsigned head_ = 0, count_ = 0, cursor_ = 0;
  unsigned applied_ = 0, control_delay_ = 0, phase_ = 0;
  bool irq_ = false;
};

} // namespace vitrine::devices
