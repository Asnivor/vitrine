// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) 2026 sueyasu
// Derived from: fm11-emulator src/boards/DisplaySubsystem.h and MainBoard.h @ 8e517dd
// (github.com/sueyasu/fm11-emulator:
//   the display processor's registers and its handshake with the main one)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. A 6845 that runs, with a picture drawn as
// it
//   scans; the blanking and sync flags taken from it; the text's own ROM; savestates.

#pragma once

#include "devices/video/crtc6845/crtc6845.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::fm11 {

// The FM-11's display subsystem: everything on the bus of its own 6809 but the processor itself. The main processor
// reaches it only through 128 bytes that both see and a few latches, and the ROM draws on its orders.
//
//   0000  a window of 32K on three planes of 64K
//   8000  8K of RAM: the text, a character and its attribute in turn, the ROM's variables, and at 9F80 the shared bytes
//   A000  the devices, from AFE0
//   B000  4K of ROM that the later models added
//   C000  16K of ROM
//
// The picture is text of 80 or 40 columns over 640x400 or 640x200 dots, scanned by a 6845 whose every character is two
// of the text's. Time comes from the machine: clock() is one cycle of the processors.
class Display {
public:
  static constexpr std::size_t kPlaneSize = 0x10000;
  static constexpr std::size_t kPlanes = 3;
  static constexpr std::size_t kWorkSize = 0x2000;
  static constexpr std::size_t kSharedSize = 0x80;
  static constexpr std::size_t kUpperRomSize = 0x4000;
  static constexpr std::size_t kLowerRomSize = 0x1000;
  static constexpr std::size_t kFontSize = 0x2000;
  static constexpr std::size_t kKanjiSize = 0x20000;

  // The events the main processor finds in FD04; each is a FIRQ of its.
  static constexpr std::uint8_t kAttention = 0x01;
  static constexpr std::uint8_t kBreak = 0x02;

  // `clock_hz`: that of the processors. The monitor shows 400 lines at 24.37 kHz, or 200 at 15.75 kHz.
  Display(int clock_hz, bool high_resolution);

  void load_roms(std::span<const std::uint8_t> upper, std::span<const std::uint8_t> lower,
                 std::span<const std::uint8_t> font, std::span<const std::uint8_t> kanji);
  void power_on();
  void reset();

  // One cycle. True: the field's sync came.
  [[nodiscard]] bool clock();
  void set_drawing(bool on) { drawing_ = on; }
  [[nodiscard]] emu::VideoView view() const;
  // Fields a second, as a fraction, with the CRTC as the ROM sets it.
  [[nodiscard]] std::uint64_t dots_per_second() const { return static_cast<std::uint64_t>(dots_khz_) * 1000; }
  [[nodiscard]] std::uint64_t dots_per_field() const;

  // ---- the display processor's bus ----
  [[nodiscard]] std::uint8_t read(std::uint16_t address);
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;
  void write(std::uint16_t address, std::uint8_t value);
  // Its lines. The timer's interrupt is held off until the program first writes AFE0.
  [[nodiscard]] bool halted() const { return halted_; }
  [[nodiscard]] bool irq() const { return cancel_; }
  [[nodiscard]] bool firq() const { return firq_causes_ != 0; }
  [[nodiscard]] bool started() const { return started_; }

  // ---- the main processor's side ----
  [[nodiscard]] std::uint8_t shared(std::size_t place) const { return work_[kShared + place % kSharedSize]; }
  void write_shared(std::size_t place, std::uint8_t value) { work_[kShared + place % kSharedSize] = value; }
  // FD05: halt and cancel, and whether it is busy.
  void control(std::uint8_t value);
  [[nodiscard]] bool busy() const { return busy_; }
  // FD04: a read takes the events, a write acknowledges the attention.
  [[nodiscard]] std::uint8_t events() const { return events_; }
  std::uint8_t take_events();
  // The display calls, and its call hasn't been read: one that is repeated afterwards isn't a new one.
  [[nodiscard]] bool calling() const { return (events_ & kAttention) != 0 && !call_read_; }
  void acknowledge();
  void break_pressed() { events_ |= kBreak; }
  // FD20-FD22, which the display's program writes.
  [[nodiscard]] std::uint8_t message(std::size_t place) const { return messages_[place % messages_.size()]; }
  [[nodiscard]] bool buzzer() const { return buzzer_; }
  // FD98-FD9F, four bits each.
  void set_palette(std::size_t entry, std::uint8_t value) { palette_[entry & 7] = value & 0x0F; }
  [[nodiscard]] std::uint8_t palette(std::size_t entry) const { return palette_[entry & 7]; }

  // ---- the keyboard ----
  // The last key hasn't been taken yet.
  [[nodiscard]] bool key_waiting() const { return (firq_causes_ & kKeyCause) != 0; }
  void give_key(int code);

  void sync_state(emu::StateArchive& archive);

  std::array<std::uint8_t, kPlaneSize * kPlanes> planes{}; // blue, red, green
  [[nodiscard]] std::span<std::uint8_t> work() { return work_; }

private:
  using Crtc = devices::Crtc6845<Display>;
  friend Crtc;

  static constexpr std::size_t kShared = 0x1F80;
  static constexpr std::uint8_t kKeyCause = 0x01;

  // AFE0's bits.
  static constexpr std::uint8_t kReady = 0x01;
  static constexpr std::uint8_t kEightyColumns = 0x08;
  static constexpr std::uint8_t kCursorRight = 0x20; // the cursor is on the second of the CRTC's two cells
  // AFE2's.
  static constexpr std::uint8_t kShownPlanes = 0x07;
  static constexpr std::uint8_t kFourHundredLines = 0x40;

  // ---- what the CRTC says ----
  void crtc_hsync_on();
  void crtc_hsync_off() {}
  void crtc_vsync_on();
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  [[nodiscard]] int crtc_split_address(int /*row*/, int /*line*/) const { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }

  void clock_character();
  void draw_character(std::uint32_t* out, int dot_width);
  [[nodiscard]] std::uint8_t glyph_line(std::uint8_t character) const;
  [[nodiscard]] std::size_t shown_page() const;
  [[nodiscard]] int shown_offset() const;
  [[nodiscard]] std::size_t window_address(std::uint16_t address) const;

  [[nodiscard]] std::uint8_t peek_device(int port) const;
  std::uint8_t read_device(int port);
  void write_device(int port, std::uint8_t value);
  void write_window(std::uint16_t address, std::uint8_t value);
  void write_kanji_code(std::uint8_t low);
  [[nodiscard]] std::uint8_t kanji_byte(int place) const;
  std::uint8_t answer_attention();

  const int clock_hz_;
  const bool high_resolution_;
  const int dots_khz_;

  Crtc crtc_{Crtc::Type::Type0, *this};
  std::array<std::uint8_t, kWorkSize> work_{};
  std::array<std::uint8_t, 0x1000> device_ram_{}; // what was written to A000-AFFF
  std::vector<std::uint8_t> upper_rom_;
  std::vector<std::uint8_t> lower_rom_;
  std::vector<std::uint8_t> font_;
  std::vector<std::uint8_t> kanji_;
  std::array<std::uint8_t, 8> palette_{};
  std::vector<std::uint32_t> pixels_;
  bool drawing_ = true;

  // ---- the scan ----
  int dots_owed_ = 0; // of the character's time, in parts of a second
  bool field_ = false;
  bool line_shown_ = false; // the line under way has had characters
  bool blank_ = true;       // no line of the picture is passing
  int line_ = 0;            // since the field's sync
  int shown_line_ = 0;      // of the picture
  int place_ = 0;           // since the line's sync, in cells of 16 dots
  int column_ = 0;          // the byte of the planes, from the left

  // ---- the registers ----
  std::uint8_t mode_ = 0;          // AFE0
  std::uint8_t plane_control_ = 0; // AFE1: written planes, kept planes, the plane read
  std::uint8_t shown_options_ = 0; // AFE2
  std::uint8_t access_page_ = 0;   // AFE3
  std::uint8_t access_high_ = 0;   // AFE8, until AFE9 is written
  std::uint16_t access_offset_ = 0;
  std::uint8_t shown_high_ = 0; // AFEA, until AFEB is written
  std::uint16_t shown_offset_ = 0;
  std::uint8_t kanji_high_ = 0; // AFF4
  std::uint16_t kanji_code_ = 0;
  int kanji_left_ = 0; // the next byte's place in the glyph, for each half
  int kanji_right_ = 0;
  std::array<std::uint8_t, 16> clock_registers_{};
  std::uint8_t key_status_ = 0; // AFEC
  std::uint8_t key_data_ = 0;   // AFED
  std::uint8_t firq_causes_ = 0;
  bool started_ = false;
  bool halted_ = false;
  bool busy_ = true;
  bool cancel_ = false;
  bool acknowledged_ = false;
  bool call_read_ = false;
  bool buzzer_ = false;
  std::uint8_t events_ = 0;
  std::array<std::uint8_t, 3> messages_{};
};

} // namespace vitrine::cores::fm11
