// SPDX-License-Identifier: BSD-2-Clause AND GPL-3.0-or-later
// Copyright (c) 2019 Michael Steil
// Copyright (c) 2020 Frank van den Hoef
// Derived from: the Commander X16 emulator (github.com/X16Community/x16-emulator) @ 15ebcbbf45,
//               src/video.c, src/vera_psg.c,
//               src/vera_pcm.c and src/vera_spi.c, 2-clause BSD
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/sound/synth/band_limited_synth.h"
#include "devices/video/vera/vera_sound.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

class SdCard;

// VERA, the Commander X16's Versatile Embedded Retro Adapter: an FPGA with 128K of memory of its own that makes the
// picture (two layers of tiles or bitmaps, and 128 sprites), sixteen voices of sound and a stream of samples, and
// carries the SPI port of the SD card.
//
// Its time is its 25 MHz dot clock, counted by the machine from the start. The machine calls run_to() by the time that
// next_event() gives, and before each access.
class Vera {
public:
  static constexpr int kDotClock = 25'000'000;
  static constexpr int kWidth = 640;
  static constexpr int kHeight = 480;
  static constexpr int kLineDots = 800; // VGA's
  static constexpr int kLines = 525;
  static constexpr std::size_t kMemoryBytes = 0x20000;

  explicit Vera(SdCard& card);

  // The registers as after power-on, or as bit 7 of CTRL makes them. The memory keeps what it has.
  void reset(std::int64_t dot);
  void clear_memory();

  [[nodiscard]] std::uint8_t read(int reg);
  [[nodiscard]] std::uint8_t peek(int reg) const;
  void write(int reg, std::uint8_t value);

  void run_to(std::int64_t dot);
  [[nodiscard]] std::int64_t next_event() const { return next_event_; }
  [[nodiscard]] bool interrupt() const;
  // Whether a frame (in the television modes, a field) has ended since the last call.
  [[nodiscard]] bool take_frame_end();

  // Where the sound goes: `synth` is clocked `synth_hz` times a second, and its frame started at `start` of its clocks.
  void set_synth(StereoSynth* synth, int synth_hz) { sound_.set_synth(synth, synth_hz); }
  void begin_frame(std::int64_t start, bool draw);
  void end_frame(std::int64_t dot) { sound_.run_to(dot); }

  [[nodiscard]] const std::uint32_t* pixels() const { return picture_.data(); }
  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }
  // Writes a byte of its memory as a tool does: palette, sprites and voices follow it.
  void poke_memory(std::uint32_t address, std::uint8_t value) { store(address, value); }
  // 0 off, 1 VGA, 2 composite and S-Video, 3 RGB.
  [[nodiscard]] int output() const { return composer_[0] & 3; }

  void sync_state(emu::StateArchive& archive);

private:
  // How a layer is set, worked out from its seven registers.
  struct Layer {
    int depth_log2 = 0; // bits a pixel: 1, 2, 4 or 8
    std::uint32_t map_base = 0;
    std::uint32_t tile_base = 0;
    bool bitmap = false;
    bool text = false;
    bool text_256 = false;
    int hscroll = 0;
    int vscroll = 0;
    int map_width_log2 = 0;
    int map_height_log2 = 0;
    int tile_width_log2 = 0;
    int tile_height_log2 = 0;
    int bitmap_width = 0;
    int palette_offset = 0;
  };
  struct Sprite {
    int depth = 0; // 0 hidden, 1 behind both layers, 2 between them, 3 in front
    std::uint8_t collision_mask = 0;
    int x = 0;
    int y = 0;
    int width_log2 = 0;
    int height_log2 = 0;
    bool flip_x = false;
    bool flip_y = false;
    bool deep = false; // 8 bits a pixel, not 4
    std::uint32_t address = 0;
    std::uint8_t palette_offset = 0;
  };
  // What bit 1 of the data port's address registers and DCSEL 2 to 6 control: the "FX" update of VERA's firmware.
  struct Fx {
    std::uint8_t address_mode = 0; // of data port 1: 0 as ever, 1 lines, 2 polygons, 3 affine
    bool nibbles = false;          // 4-bit mode
    bool hop = false;              // 16-bit hop
    bool cache_cycling = false;
    bool cache_fill = false;
    bool cache_write = false;
    bool transparent = false;
    bool two_bit_polygon = false;
    bool two_bit_poke = false;
    bool affine_clip = false;
    bool cache_increment = false;
    bool cache_nibble = false;
    std::uint8_t cache_index = 0;
    bool multiplier = false;
    bool subtract = false;
    std::uint8_t hop_alignment = 0;
    // 16.16 fixed point; the chip has fewer bits of each part
    std::uint32_t x_increment = 0;
    std::uint32_t y_increment = 0;
    std::uint32_t x = 0;
    std::uint32_t y = 0;
    std::uint16_t fill_length = 0;
    std::uint32_t tile_base = 0;
    std::uint32_t map_base = 0;
    int map_size = 2;
    std::array<std::uint8_t, 4> cache{};
    std::int32_t accumulator = 0;
    std::array<bool, 2> nibble{};           // each port's address: the low half of the byte
    std::array<bool, 2> nibble_increment{};
  };

  // ---- vera.cpp: the registers and the beam ----
  [[nodiscard]] std::uint8_t byte_at(std::uint32_t address) const { return memory_[address & (kMemoryBytes - 1)]; }
  void store(std::uint32_t address, std::uint8_t value);
  void update_registers(std::uint32_t address, std::uint8_t value);
  void update_layer(std::size_t layer);
  void update_sprite(std::size_t sprite);
  void update_colour(std::size_t colour);
  void update_palette();
  [[nodiscard]] int scan_line() const;
  [[nodiscard]] bool television() const { return (composer_[0] & 2) != 0; }
  void write_composer(int index, std::uint8_t value);
  void schedule();
  void vga_line_end();
  void television_half_line_end();
  void raise_interrupts(int line, int compare);
  void start_line(int line);

  // ---- vera_fx.cpp: the data ports ----
  [[nodiscard]] std::uint8_t read_data(std::size_t port);
  void write_data(std::size_t port, std::uint8_t value);
  std::uint32_t step_address(std::size_t port, bool writing);
  void step_nibble(std::size_t port, bool down);
  void prefetch_affine();
  void fill_cache(std::uint8_t value, bool low_nibble);
  void write_cached(std::uint32_t address, std::uint8_t value, int kept_nibbles);
  [[nodiscard]] std::int32_t accumulated() const; // the multiplier's product added, or taken away
  void write_fx(int index, std::uint8_t value);
  [[nodiscard]] std::uint8_t fill_length_low() const;

  // ---- vera_draw.cpp: the picture ----
  void draw_to_beam();
  void draw_to(int x);
  void draw_layer(std::size_t layer);
  void draw_text(std::size_t layer);
  void draw_tiles(std::size_t layer);
  void draw_bitmap(std::size_t layer);
  void draw_sprites();

  SdCard& card_;
  VeraSound sound_;
  std::vector<std::uint8_t> memory_;
  std::vector<std::uint32_t> picture_;
  std::array<std::uint32_t, 256> colours_{};

  // ---- the registers ----
  std::array<std::uint32_t, 2> address_{};
  std::array<std::uint8_t, 2> data_{}; // read ahead
  std::array<std::uint8_t, 2> increment_{};
  std::uint8_t port_select_ = 0;
  std::uint8_t bank_select_ = 0; // DCSEL
  std::uint8_t interrupt_enable_ = 0;
  std::uint8_t interrupt_status_ = 0;
  int compare_line_ = 0;
  std::array<std::uint8_t, 256> composer_{}; // what is written at $9F29 to $9F2C, for each DCSEL
  std::array<std::array<std::uint8_t, 7>, 2> layer_registers_{};
  Fx fx_;

  // ---- the SPI port ----
  bool spi_select_ = false;
  bool spi_auto_ = false;
  bool spi_slow_ = false;
  std::uint8_t spi_received_ = 0xFF;
  std::uint8_t spi_next_ = 0xFF; // what is coming in
  std::int64_t spi_done_ = 0;
  [[nodiscard]] bool spi_busy() const { return time_ < spi_done_; }
  void spi_send(std::uint8_t value);
  [[nodiscard]] std::uint8_t spi_value() const { return spi_busy() ? spi_received_ : spi_next_; }

  // ---- the beam: VGA's and the television's both run, whichever is shown ----
  std::int64_t time_ = 0;
  std::int64_t next_event_ = 0;
  std::int64_t vga_line_start_ = 0;
  int vga_line_ = 0;
  std::int64_t half_line_start_ = 0;
  int half_line_ = 0;
  bool frame_ended_ = false;
  bool draw_ = true;

  // ---- the line being drawn ----
  std::array<Layer, 2> layers_{};
  std::array<std::array<Layer, 2>, 2> line_layers_{}; // as they were when this line began, and the one before
  std::array<std::uint8_t, 2> line_vscale_{};
  std::array<Sprite, 128> sprites_{};
  std::array<std::array<std::uint8_t, kWidth>, 2> layer_pixels_{};
  std::array<std::uint8_t, kWidth> sprite_pixels_{};
  std::array<std::uint8_t, kWidth> sprite_depths_{};
  std::array<std::uint8_t, kWidth> sprite_masks_{};
  std::array<bool, 2> layer_drawn_{};
  bool sprites_drawn_ = false;
  std::uint8_t collisions_ = 0;
  int line_ = -1; // of the picture; -1: in the blanking
  std::int64_t line_start_ = 0;
  int drawn_to_ = 0;
  std::uint32_t source_x_ = 0; // 16.16
  std::uint32_t source_y_ = 0;
};

} // namespace vitrine::devices
