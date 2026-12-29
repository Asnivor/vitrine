// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (C) 2003-2018 Istvan Varga <istvanv@users.sourceforge.net>
// Derived from: plus4emu (github.com/istvan-v/plus4emu) @ 939e65233b src/ted.hpp, src/ted_main.cpp, src/ted_read.cpp,
//   src/ted_write.cpp, src/ted_snd.cpp, src/ted_init.cpp and src/render.cpp, GPL-2.0-or-later:
//
//   This program is free software; you can redistribute it and/or modify it under the terms of the GNU General
//   Public License as published by the Free Software Foundation; either version 2 of the License, or (at your
//   option) any later version.
//
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Altered from the original: a class
// template over the machine's bus (the CPU and the memory map are the machine's, not the chip's), the picture
// drawn into a frame buffer by a television's beam instead of a stream, savestates.

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::devices {

// What the TED reads from memory (the machine decodes the address):
// - Dma: the attribute and character fetches, and the idle and DRAM refresh reads. They see memory as the CPU
//   does: the ROMs from $8000 while the CPU has them ($FF3E), the I/O at $FD00-$FEFF, the TED's own registers.
// - BitmapRam: a bitmap or character-set fetch with $FF12 bit 2 clear: RAM everywhere but the TED's registers
//   at $FF00-$FF1F.
// - BitmapRom: the same with $FF12 bit 2 set: the ROMs from $8000 (the KERNAL's page at $FC00, the TED's registers
//   at $FF00), and nothing below $8000 nor at $FD00-$FEFF (the bus keeps its last value: return `data_bus`).
enum class TedFetch : std::uint8_t { Dma, BitmapRam, BitmapRom };

// The MOS 7360/8360 TED: the C16's, C116's and Plus/4's video, its three timers, its sound and the keyboard
// latch, and the clock: the CPU runs in the TED's "double clock" cycles (114 to a line), except where the TED
// takes them (single clock: its character fetches, the DRAM refresh, $FF13 bit 1) and while its DMA halts it.
//
// Cycle-exact: clock() is one TED single-clock cycle, two halves of 4 pixels each (PAL 886.7 kHz, a line of 57;
// NTSC 894.9 kHz). The model is plus4emu's (Istvan Varga's), which follows the chip's measured behaviour: every
// register change takes effect in the cycle the chip does it, delayed events and all.
//
// Bus is called directly (no virtual dispatch) and provides:
//   void ted_half(bool odd);                       // a half-cycle begins (before the CPU's access in it)
//   void cpu_cycle(bool rdy_low);                  // one CPU cycle; rdy_low: a read is held (the TED's DMA)
//   std::uint8_t ted_fetch(std::uint16_t address, TedFetch kind);
//   void ted_irq(bool level);                      // the IRQ line
//   void ted_sound(int level);                     // the sound output, 0-24576, at single clock / 4
// The machine sets `data_bus` on each CPU access: the TED sees what was last on the bus (a DMA cycle the CPU
// still had takes the CPU's data).
template <class Bus>
class Ted7360 {
public:
  // The picture: each half-cycle's 4 pixels as colour bytes (bits 0-3 the hue, 4-6 the luminance; 0 black), drawn
  // by a television's beam: a line from the start of the horizontal sync (the TED's column 90), a frame from the
  // line after the vertical sync begins. kFrameRows is room for a frame that runs on without one.
  static constexpr int kLineHalves = 114;
  static constexpr int kFrameWidth = kLineHalves * 4;  // 456 pixels
  static constexpr int kFrameRows = 360;
  // Per half-cycle, the signal's flags: bit 7 composite sync, 6 vertical sync, 5 horizontal blanking, 4 vertical
  // blanking, 3 the colour burst, 2 a PAL "even" line, 0 NTSC mode (plus4emu's video output flags).
  static constexpr std::uint8_t kSync = 0x80, kVSync = 0x40, kHBlank = 0x20, kVBlank = 0x10, kBurst = 0x08;

  explicit Ted7360(Bus& bus) : bus_(bus), frame_(static_cast<std::size_t>(kFrameWidth) * kFrameRows, 0),
                               flags_(static_cast<std::size_t>(kLineHalves + 16) * kFrameRows, kHBlank) {
    for (auto& k : keyboard) {
      k = 0xFF;
    }
    tedRegisters[0x07] = 0x00;
    init_registers();
  }

  // Power on: the registers as the chip comes up (plus4emu's), PAL or NTSC as the machine's KERNAL will set.
  void power_on() { init_registers(); }

  // One single-clock cycle (two halves).
  void clock();

  // ---- the CPU's side ----
  [[nodiscard]] std::uint8_t read(int reg);   // $FF00-$FF1F (sets data_bus)
  [[nodiscard]] std::uint8_t peek(int reg) const;
  void write(int reg, std::uint8_t value);    // $FF00-$FF1F
  // $FF3E/$FF3F's state, which $FF13 bit 0 reads back (the machine maps the ROMs).
  void set_rom_selected(bool on) { rom_selected_ = on; }
  [[nodiscard]] bool rom_selected() const { return rom_selected_; }
  // The ROM bit of $FF12 (bit 2): the character set or bitmap from ROM.
  [[nodiscard]] bool bitmap_from_rom() const { return (tedRegisters[0x12] & 0x04) != 0; }

  // ---- the keyboard latch ($FF08) ----
  // `keyboard[n]`: matrix row n's keys (0 pressed); rows 0-7 are selected by the 6529's latch at $FD30
  // (`keyboard_select`, a 0 selects), rows 8-10 by the value written to $FF08 (bit 1 joystick 2, bit 2 joystick 1).
  std::array<std::uint8_t, 16> keyboard{};
  int keyboard_select = 0xFFFF;
  bool keyboard_latched = false;  // $FF08 was written (the machine's input poll), cleared by the machine

  std::uint8_t data_bus = 0xFF;  // the data bus as last driven

  // ---- the frame ----
  [[nodiscard]] bool take_frame_done() {
    const bool d = frame_done_;
    frame_done_ = false;
    return d;
  }
  [[nodiscard]] const std::vector<std::uint8_t>& frame() const { return frame_; }
  [[nodiscard]] const std::vector<std::uint8_t>& frame_flags() const { return flags_; }
  static constexpr int kFlagsStride = kLineHalves + 16;
  [[nodiscard]] int frame_rows() const { return last_rows_; }  // the rows of the frame just ended
  [[nodiscard]] bool ntsc() const { return (tedRegisters[0x07] & 0x40) != 0; }
  // crystal cycles per single-clock cycle: PAL 20, NTSC 16 ($FF07 bit 6, whatever the crystal)
  [[nodiscard]] int single_clock_length() const { return singleClockCycleLength; }
  [[nodiscard]] int video_line() const { return savedVideoLine; }
  [[nodiscard]] int video_column() const { return videoColumn; }
  [[nodiscard]] bool cpu_halted() const { return !cpu_running_; }
  [[nodiscard]] std::span<const std::uint8_t, 32> registers() const { return std::span<const std::uint8_t, 32>(tedRegisters); }

  void sync_state(emu::StateArchive& ar);

private:
  struct Character {
    std::uint8_t attr = 0, chr = 0, bitmap = 0, flags = 0;
  };
  enum class Render : std::uint8_t { CharStd, CharMcm, BmmHires, BmmMulticolor, CharEcm, Blank, Border };

  // ---- the delayed events (plus4emu's mask) ----
  static constexpr std::uint32_t kDramRefreshOn = 0x00000001U, kDramRefreshOff = 0x00000002U,
                                 kIncrementVideoLine = 0x00000004U, kUpdateVideoLineRegisters = 0x00000008U,
                                 kStopIncrementingDmaPosition = 0x00000010U, kLatchDmaPosition = 0x00000020U,
                                 kLatchCharacterPosition = 0x00000040U, kInitializeDisplay = 0x00000080U,
                                 kIncrementVideoLineCycle2 = 0x00000100U, kIncrementVerticalSub = 0x00000200U,
                                 kUpdateVerticalSubRegister = 0x00000400U, kReloadCharacterPosition = 0x00010000U,
                                 kSingleClockModeOn = 0x00020000U, kStopDmaDelay1 = 0x00800000U,
                                 kTimer2Start = 0x01000000U, kSetVerticalScroll = 0x02000000U,
                                 kSetHorizontalScroll = 0x04000000U, kSelectRenderer = 0x08000000U,
                                 kSetForceSingleClockFlag = 0x10000000U, kUpdateCharPosReloadRegisters = 0x20000000U,
                                 kResetVerticalSub = 0x40000000U, kIncrementFlashCounter = 0x80000000U;
  static constexpr std::uint32_t set_color_register(int n) { return 0x00000800U << n; }
  static void start_dma(std::uint32_t& m) { m = (m & 0xFF03FFFFU) | 0x00040000U; }
  static void stop_dma(std::uint32_t& m) { m &= 0xFF03FFFFU; }
  static void dma_cycle(std::uint32_t& m, int n) { m |= 0x00020000U << n; }
  [[nodiscard]] static bool dma_started(std::uint32_t m) { return (m & 0x007C0000U) != 0; }

  void init_registers();
  void even_half();
  void odd_half();
  void freeze_half(bool odd);
  void process_delayed_events(std::uint32_t n);
  void check_vertical_events();
  void update_video_mode();
  void select_render_function() {
    if ((videoOutputFlags & 0xB0) != 0) {
      current_render_ = Render::Blank;
    } else if (!displayActive) {
      current_render_ = Render::Border;
    } else {
      current_render_ = render_mode_;
    }
  }
  void update_interrupt_flag() { bus_.ted_irq((tedRegisters[0x09] & tedRegisters[0x0A] & 0x5E) != 0); }
  void check_video_interrupt() {
    if (videoLine == videoInterruptLine) {
      if (!prvVideoInterruptState) {
        prvVideoInterruptState = true;
        tedRegisters[0x09] |= 0x02;
        update_interrupt_flag();
      }
    } else {
      prvVideoInterruptState = false;
    }
  }
  void check_dma_position_reset() {
    if (videoLine == 205 && !incrementingDMAPosition) {
      dmaPositionReload = 0x03FF;
    }
  }
  void idle_memory_read() {
    if ((singleClockModeFlags & 0x80) == 0) {
      data_bus = bus_.ted_fetch(0xFFFF, TedFetch::Dma);
    } else {
      data_bus = bus_.ted_fetch(static_cast<std::uint16_t>(0xFF00 | dramRefreshAddrL), TedFetch::Dma);
      dramRefreshAddrL = static_cast<std::uint8_t>(dramRefreshAddrL + 1);
    }
  }
  void update_sound_output() {
    soundOutput = static_cast<std::uint8_t>(
        kSoundMixTable[soundFlags | (soundChannel1State << 2) | (soundChannel2State << 1) | (soundChannel2NoiseState & 1)] *
        soundVolume);
  }
  void calculate_sound_output();
  void bitmap_fetch();

  // ---- drawing ----
  void render(Render r, int next_char_cnt);
  void emit4(std::uint8_t flags, std::uint8_t a, std::uint8_t b, std::uint8_t c, std::uint8_t d);
  void emit1(std::uint8_t flags, std::uint8_t c) { emit4(flags, c, c, c, c); }
  void render_bmm_hires(int n);
  void render_bmm_multicolor(int n);
  void render_char_std(int n);
  void render_char_ecm(int n);
  void render_char_mcm(int n);
  void render_blank(int n);
  void render_border(int n);
  void shift_blank(int n);
  void beam_column();

  Bus& bus_;

  // the TED's registers at $FF00-$FF1F ($FF1E stored shifted right by one)
  std::array<std::uint8_t, 32> tedRegisters{};
  bool rom_selected_ = true;
  std::uint8_t cycle_count = 0;  // the sound's divider (0-3)
  std::uint8_t videoColumn = 100;  // 0-113, $FF1E / 2
  int videoLine = 224;
  int characterLine = 0;
  int characterPosition = 0, savedCharacterPosition = 0, characterPositionReload = 0;
  int characterColumn = 0;
  int dmaPosition = 0x03FF, dmaPositionReload = 0x03FF;
  int dmaBaseAddr = 0;      // $FF14 bits 3-7, and bit 10: 0 attribute DMA, 1 character DMA
  int bitmap_base_addr = 0;
  int charset_base_addr = 0;
  int cursor_position = 0x03FF;
  bool ted_disabled = false;  // $FF07 bit 5
  std::uint8_t flashState = 0;
  bool renderWindow = false, incrementingCharacterLine = false;
  std::uint8_t bitmapAddressDisableFlags = 0x03;
  bool displayWindow = false, displayActive = false;
  std::uint8_t videoOutputFlags = 0x30;
  std::uint8_t vsyncFlags = 0;
  bool timer1_run = true, timer2_run = true, timer3_run = true;
  int timer1_state = 0, timer1_reload_value = 0, timer2_state = 0, timer3_state = 0;
  // sound
  std::uint16_t soundChannel1Cnt = 0x03FF, soundChannel1Reload = 0x03FF;
  std::uint16_t soundChannel2Cnt = 0x03FF, soundChannel2Reload = 0x03FF;
  bool prvSoundChannel1Overflow = false, prvSoundChannel2Overflow = false;
  std::uint32_t soundChannel1Decay = kSoundDecayCycles, soundChannel2Decay = kSoundDecayCycles;
  std::uint8_t soundChannel1State = 1, soundChannel2State = 1, soundChannel2NoiseState = 0xFF;
  std::uint8_t prvCycleCount = 0;
  std::uint8_t soundFlags = 0, soundVolume = 0, soundOutput = 0, prvSoundOutput = 0;
  // video buffers
  std::array<std::uint8_t, 64> attr_buf{}, attr_buf_tmp{}, char_buf{};
  bool videoShiftRegisterEnabled = false;
  std::uint8_t videoMode = 0;  // ($FF06 bits 5-6 | $FF07 bits 4, 7) >> 4
  std::uint8_t characterMask = 0x7F;
  Character shiftRegisterCharacter, currentCharacter, nextCharacter;
  std::array<std::uint8_t, 5> colorRegisters{};  // $FF15-$FF19 for a cycle's first pixel ($FF a cycle after a write)
  std::uint8_t horizontalScroll = 0, verticalScroll = 3;
  bool dmaEnabled = false;
  int savedVideoLineDelay1 = 223;
  std::uint8_t singleClockModeFlags = 0;  // bit 0 external fetch, bit 1 $FF13 bit 1, bit 7 DRAM refresh
  bool externalFetchSingleClockFlag = true;
  std::uint8_t dmaFlags = 0;  // 1 attribute DMA, 2 character DMA, 128 DMA enabled in this line
  bool dmaActive = false, incrementingDMAPosition = false, incrementingCharacterPosition = false;
  bool cpuHaltedFlag = false;
  bool cpu_running_ = true;
  std::uint8_t singleClockCycleLength = 20;
  std::uint32_t delayedEvents0 = 0, delayedEvents1 = 0;
  int savedVideoLine = 224;
  int videoInterruptLine = 0;
  bool prvVideoInterruptState = false;
  std::uint8_t prvCharacterLine = 0;
  std::uint8_t dramRefreshAddrL = 0;
  Render render_mode_ = Render::CharStd;
  Render current_render_ = Render::Border;

  // the beam
  std::vector<std::uint8_t> frame_;
  std::vector<std::uint8_t> flags_;
  int beam_x_ = 0, beam_y_ = 0;
  bool vsync_seen_ = false, frame_done_ = false;
  int last_rows_ = 312;

  static constexpr std::uint32_t kSoundDecayCycles = 0x02E000U;
  static constexpr std::uint8_t kSoundVolumeTable[16] = {0, 6, 16, 26, 36, 46, 56, 66, 75, 75, 75, 75, 75, 75, 75, 75};
  static constexpr std::uint8_t kSoundMixTable[128] = {
      0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 1, 1, 2, 2,
      1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 2, 1, 2, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 1, 1, 2, 2,
      0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2,
      0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2};
};

} // namespace vitrine::devices

#include "devices/video/ted7360/ted7360.inl"
