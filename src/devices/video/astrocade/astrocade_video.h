// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Nicola Salmoria, Mike Coates, Frank Palazzolo, Aaron Giles
// Derived from: MAME @ db241df3f0 src/mame/bally/astrocde_v.cpp (the magic functions and the palette's formula)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// The picture side of Dave Nutting Associates' chip set, in its consumer form: the Data chip (colours, the shift
// register and the "magic" functions that change what a program writes) and the Address chip (the scan addresses and
// the interrupts). The Bally Astrocade has them with 4K of RAM and a picture of 160 x 102 dots in four colours.
//
// Written from the Nutting Manual ("Software and Hardware for the Bally Arcade: A Technical Description", 1978) and
// MAME's driver. Time is counted in dots of 7.159 MHz from the frame's start, at the left edge of the first visible
// line; the CPU's cycle is four of them. The machine calls run_to() before it changes a register or the RAM, line_end()
// at the end of each line's visible part, and opcode_fetch() at each M1 cycle.
class AstrocadeVideo {
public:
  static constexpr int kLineDots = 455;
  static constexpr int kLines = 262;
  static constexpr int kFrameDots = kLineDots * kLines;
  // What a television shows: the picture and the background round it.
  static constexpr int kVisibleDots = 376;
  static constexpr int kVisibleLines = 240;
  static constexpr int kLeftBorder = 24;
  static constexpr int kTopBorder = 22;
  // A picture's dot is two of these wide and two lines high.
  static constexpr int kDotWidth = 2;
  static constexpr int kPixels = kVisibleDots / kDotWidth;
  static constexpr int kPictureDots = 320;
  static constexpr int kPictureLines = 204;
  static constexpr int kByteDots = 8;
  static constexpr int kBytesPerRow = 40;
  static constexpr std::size_t kRamSize = 0x1000;

  // Output ports 0-0Fh.
  enum Port : std::uint8_t {
    kColours = 0x00,        // 0-7: the colour registers, 0-3 right of the boundary and 4-7 left of it
    kResolution = 0x08,     // bit 0: the arcade boards' high resolution, which this machine has no memory for
    kBoundary = 0x09,       // bits 0-5: the byte the right half begins with; 6-7: the background's colour
    kVerticalBlank = 0x0A,  // the line the background begins at, in half-lines
    kColourBlock = 0x0B,    // all the colours with one OTIR: register B says which
    kMagic = 0x0C,          // how a write below 4000h changes on its way into RAM
    kFeedback = 0x0D,       // the byte put on the bus when the CPU acknowledges
    kInterruptMode = 0x0E,
    kInterruptLine = 0x0F,
  };
  // Input ports.
  static constexpr std::uint8_t kIntercept = 0x08;
  static constexpr std::uint8_t kLightPenLine = 0x0E;
  static constexpr std::uint8_t kLightPenDot = 0x0F;

  explicit AstrocadeVideo(std::span<std::uint8_t, kRamSize> ram);

  void reset();

  // `port` is the whole port address: its high byte chooses the register of a block transfer.
  void write_port(std::uint16_t port, std::uint8_t value);
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port);
  void write_expand(std::uint8_t value); // port 19h
  // A write to an address below 4000h, which reaches the RAM 4000h above it by way of the magic functions.
  void magic_write(std::uint16_t address, std::uint8_t value);

  // A new frame begins: nothing of it is drawn yet.
  void start_frame() { drawn_ = 0; }
  void run_to(int dot);
  // Whether the picture takes a byte from the RAM in the CPU cycle that begins at `dot`.
  [[nodiscard]] static bool fetches_at(int dot);

  // ---- interrupts ----
  // The scan has finished the visible part of the frame's line `line`.
  void line_end(int line);
  // The light pen's input falls while the scan is at `dot`.
  void light_pen(int dot);
  // A request of the kind that is discarded lasts for one whole instruction after the one it came in.
  void opcode_fetch() {
    for (Request* const request : {&line_request_, &pen_request_}) {
      if (request->waiting && request->discard) {
        request->waiting = !request->seen;
        request->seen = true;
      }
    }
  }
  [[nodiscard]] bool interrupt() const { return line_request_.waiting || pen_request_.waiting; }
  // The byte on the bus when the CPU takes it, which takes the request away.
  // When both wait, the line's goes first and the light pen's after it.
  [[nodiscard]] std::uint8_t vector() const {
    return line_request_.waiting ? feedback_ : static_cast<std::uint8_t>(feedback_ & 0xF0);
  }
  void acknowledge() { (line_request_.waiting ? line_request_ : pen_request_).waiting = false; }

  [[nodiscard]] const std::uint32_t* pixels() const { return framebuffer_.data(); }
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr int kRotateBytes = 4;

  struct Request {
    bool waiting = false;
    bool discard = false; // it lasts one instruction
    bool seen = false;    // and that has begun
  };
  void clear_requests();
  static void sync(emu::StateArchive& archive, const char* name, Request& request);

  std::span<std::uint8_t, kRamSize> ram_;
  std::array<std::uint32_t, 256> palette_{};
  std::array<std::uint32_t, static_cast<std::size_t>(kPixels) * kVisibleLines> framebuffer_{};
  int drawn_ = 0; // the next pixel to draw, counting the visible ones

  std::array<std::uint8_t, 8> colours_{};
  int boundary_ = 0;              // in dots from the picture's left edge
  std::uint8_t background_ = 0;   // its colour in all four pixels of a byte
  std::uint8_t blank_line_ = 0;
  std::uint8_t shifter_ = 0;      // the byte being shown

  std::uint8_t magic_ = 0;
  std::array<std::uint8_t, 2> expand_{}; // the pixels a 0 and a 1 become
  bool expand_low_ = false;              // the next write expands the byte's lower half
  int rotate_count_ = 0;
  std::array<std::uint8_t, kRotateBytes> rotate_{};
  std::uint8_t previous_ = 0; // what the shifter carries into the next byte
  std::uint8_t intercept_ = 0;

  std::uint8_t feedback_ = 0;
  std::uint8_t interrupt_mode_ = 0;
  std::uint8_t interrupt_line_ = 0;
  Request line_request_;
  Request pen_request_;
  std::uint8_t pen_line_ = 0;
  std::uint8_t pen_dot_ = 0;
};

} // namespace vitrine::devices
