// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) Wilbert Pol, Angelo Salese
// Derived from: MAME @ db241df3f0 src/devices/video/huc6272.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/scsi/nec_cd_fx/nec_cd_fx.h"
#include "devices/video/huc6271/huc6271.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// Hudson's HuC6272, "King": the PC-FX's largest chip. It has 1M of memory of its own, four layers of background made
// from it, the SCSI bus that the CD drive is on, and it feeds the HuC6271 with packed pictures and the HuC6230 with
// samples. See README.md.
class HuC6272 {
public:
  static constexpr int kWidth = 256;
  static constexpr std::size_t kBankWords = 0x40000;
  using Line = std::array<std::uint32_t, kWidth>;
  // A dot is its layer from 1 in the upper four bits and a colour's number, or with this bit the colour itself: Y, U
  // and V.
  static constexpr std::uint32_t kDirect = 1U << 27;

  explicit HuC6272(NecCdFx& drive) : drive_(drive) {}

  void reset();

  // A halfword of its eight bytes, `mask` being the bits that the processor writes. `clock`: now.
  std::uint16_t read(int address, std::int64_t clock);
  void write(int address, std::uint16_t value, std::uint16_t mask, std::int64_t clock);
  [[nodiscard]] bool interrupt() const;

  // The drive has done something.
  void serve_bus(std::int64_t clock);
  // A symbol of the disc's subcode.
  void take_subcode(std::uint8_t symbol);

  // At the beginning of each line, 0 being the first of the television's: the HuC6271's dots for it.
  HuC6271::Format begin_line(int line, HuC6271& rainbow, HuC6271::Line& dots);
  // The four layers of a line of the picture.
  void draw(int row, Line& line) const;

  // One of the sound chip's steps: the next four bits of each voice, or -1 for none.
  std::array<int, 2> sample();
  // A sample lasts 1, 2, 4 or 8 of its steps, as a power of two.
  [[nodiscard]] int sample_rate() const { return sample_rate_; }

  [[nodiscard]] std::span<std::uint16_t> memory() { return memory_; }

  void sync_state(emu::StateArchive& archive);

private:
  struct Pointer { // to its memory, for the processor
    std::uint32_t written = 0;
    std::uint32_t address = 0;
    std::uint32_t step = 0;
    std::uint32_t bank = 0;
    void set(std::uint32_t value);
    [[nodiscard]] std::uint32_t value() const { return address | step << 18 | bank << 31; }
    void advance();
  };
  struct Background {
    std::uint16_t map = 0, characters = 0; // in units of 1024 words
    std::uint16_t size = 0;
    std::uint16_t x = 0, y = 0;
  };
  struct Voice {
    bool playing = false;
    std::uint8_t control = 0;
    std::uint32_t start = 0, end = 0, middle = 0;
    std::uint32_t address = 0;
    std::uint16_t word = 0;
    std::uint8_t bits_taken = 0; // of the word; 0: the next is fetched first
  };
  struct Fetches; // what the microprogram reads for a layer (huc6272.cpp)

  std::uint32_t read_register(unsigned index, unsigned half, std::int64_t clock);
  void write_register(unsigned index, unsigned half, std::uint32_t value, std::uint32_t mask, std::int64_t clock);

  // ---- the SCSI bus ----
  [[nodiscard]] std::uint8_t bus_lines() const;
  [[nodiscard]] bool phase_matches() const;
  void write_bus_control(std::uint8_t value, std::int64_t clock);
  void set_mode(std::uint8_t value, std::int64_t clock);
  void set_acknowledge(bool on, std::int64_t clock);
  void drive_data();
  void move_bytes(std::int64_t clock);
  void store_byte(std::uint8_t value);

  // ---- the picture ----
  [[nodiscard]] std::uint16_t word(std::uint32_t base, std::uint32_t offset) const;
  [[nodiscard]] Fetches fetches(unsigned layer, bool turned, std::uint32_t characters, std::uint32_t map) const;
  void draw_layer(unsigned layer, int row, std::span<std::uint32_t> line) const;
  void draw_turned(int row, std::span<std::uint32_t> line) const;
  static void put_dots(unsigned mode, std::span<const std::uint16_t, 8> words, std::uint32_t palette,
                       std::uint32_t layer, std::span<std::uint32_t, 8> out);

  std::uint16_t fetch_sample(unsigned voice);

  NecCdFx& drive_;
  std::array<std::uint16_t, 2 * kBankWords> memory_{};
  std::uint16_t selected_ = 0;

  Pointer reader_, writer_;
  std::uint16_t banks_ = 0; // which one the drive, the backgrounds, the samples and the packed pictures use
  std::uint8_t memory_kind_ = 0;

  std::uint8_t bus_out_ = 0;
  std::uint8_t bus_control_ = 0;
  std::uint8_t bus_mode_ = 0;
  std::uint8_t expected_phase_ = 0;
  std::uint8_t bus_data_ = 0; // that the initiator drives
  std::uint8_t byte_ = 0;     // the last one moved without the processor's hand on the lines
  bool acknowledge_ = false;
  bool wants_byte_ = false;
  bool receives_ = false, sends_ = false;
  bool bus_interrupt_ = false;
  bool request_seen_ = false;

  std::uint32_t transfer_address_ = 0;
  std::uint32_t transfer_size_ = 0;
  std::uint8_t transfer_control_ = 0;
  std::uint8_t transfer_low_ = 0;
  bool transfer_half_ = false; // the low byte is there
  bool transfer_done_ = false;

  std::uint8_t subcode_control_ = 0;
  std::uint8_t subcode_ = 0;
  bool subcode_interrupt_ = false;

  std::array<Background, 4> backgrounds_{};
  std::uint16_t modes_ = 0;
  std::uint16_t order_ = 0;
  std::uint8_t endless_ = 0;
  std::uint16_t sub_map_ = 0, sub_characters_ = 0;
  std::array<std::uint16_t, 6> turn_{};
  std::array<std::uint16_t, 16> program_{};
  std::uint8_t program_at_ = 0;
  bool program_runs_ = false;

  std::uint8_t rainbow_control_ = 0;
  std::uint32_t rainbow_address_ = 0;
  std::uint16_t rainbow_line_ = 0;
  std::uint8_t rainbow_blocks_ = 0;
  std::uint16_t raster_line_ = 0;
  std::uint32_t rainbow_position_ = 0;
  std::uint8_t rainbow_wait_ = 0; // lines until the block unpacked is shown
  std::uint8_t rainbow_left_ = 0;
  bool raster_interrupt_ = false;

  std::array<Voice, 2> voices_{};
  std::uint8_t sample_rate_ = 0;
  std::uint8_t sample_status_ = 0;
  bool sample_interrupt_ = false;
  std::uint8_t sample_wait_ = 0;
};

} // namespace vitrine::devices
