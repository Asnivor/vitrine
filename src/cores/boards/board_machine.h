// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/boards/panel.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "devices/storage/program/memory_image/memory_image.h"
#include "emu/services.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::boards {

// A switch worked by a button: each press moves it.
class Toggle {
public:
  void set(bool on) { on_ = on; }
  [[nodiscard]] bool on() const { return on_; }
  // True when this moved it.
  bool sample(bool button) {
    const bool moved = button && !held_;
    held_ = button;
    on_ = on_ != moved;
    return moved;
  }
  void sync_state(emu::StateArchive& archive, const char* name) {
    archive.section(name, 1, [&] {
      archive.sync("on", on_);
      archive.sync("held", held_);
    });
  }

private:
  bool on_ = false;
  bool held_ = false;
};

// Where a keypad is drawn on the board, and its colours: of the plain keys, and of those that the on-screen keyboard
// shows in its second (modifier) and third (accent) colours.
struct PadLook {
  struct Caps {
    Colour cap;
    Colour ink;
  };
  double left = 0; // of the first key
  double top = 0;
  double pitch_x = 0;
  double pitch_y = 0;
  double width = 0; // of a key
  double height = 0;
  Caps plain{{236, 236, 230}, {24, 24, 26}};
  Caps modifier{{70, 72, 78}, {240, 240, 236}};
  Caps accent{{70, 72, 78}, {240, 240, 236}};
};
// Draws rows of keys as buttons. A key whose control begins with "Switch" keeps its place and is left to the machine to
// draw.
void add_pad(BoardPanel& panel, std::span<const MatrixRow> rows, const PadLook& look);

// What the single-board computers share: a picture of the board with its display and keys, the keyboard they are
// scanned as, and a slot for a program that is put straight into memory, as its owner would have keyed it in.
//
// The machine draws its board into panel() and calls finish_panel() in its constructor. Each frame it calls
// begin_board_frame(), runs its CPU and returns end_board_frame().
class BoardMachine : public MachineBase, protected emu::OnScreenKeyboard {
public:
  [[nodiscard]] emu::VideoView video() const override { return panel_.view(); }

protected:
  struct Description {
    const char* name;
    const char* style; // the on-screen keyboard's shape
    int clock_hz;
    int frame_cycles;
    std::size_t digits;
    int digit_share; // LightMeter's
    int width;       // of the picture
    int height;
    Colour board;
    int monitor_frames = 20; // from a power-on until the monitor has cleared its memory and takes keys
  };
  // A program and where it starts. The machine's monitor is left ready to run it.
  using Program = devices::MemoryImage;
  // Reads a program file; throws std::runtime_error for one that the machine can't take.
  using ProgramReader = Program (*)(std::span<const std::uint8_t> image, std::string_view name);

  BoardMachine(const Description& description, std::vector<MatrixRow> rows, std::vector<std::string> program_types,
               ProgramReader reader);

  // Puts a program into memory; called once the monitor is up.
  virtual void put_program(const Program& program) = 0;

  // Adds the program's slot to the bay, after the machine's others, and offers the services.
  void attach_program_slot();
  // The keys are drawn, and each is matched with its button.
  void finish_panel();
  // A slide switch's position, as it is drawn.
  void set_switch(std::string_view control, bool on);

  void begin_board_frame(const emu::InputFrame& input);
  emu::FrameResult end_board_frame(emu::RunFlags flags, std::span<const std::uint8_t> lamps = {});
  // Draws what the machine has on its rasters, after the rest of the picture.
  virtual void draw_rasters(BoardPanel& /*panel*/) {}
  // What a digit shows, as the display's memory domain gives it: its segments that can be seen, a to g and the point
  // from bit 0. A display that knows its characters gives their codes.
  [[nodiscard]] virtual std::uint8_t digit_shown(std::size_t digit) const;
  // After a power-on: the memory is cold, and the program goes back in once the monitor has started.
  void restart_board();
  void sync_board(emu::StateArchive& archive);

  // Whether a program can be taken as it is: in the machine's memory, with something in it. For readers.
  static void check_program(const Program& program);
  // Raw bytes for `address`, or one of the text formats.
  static Program program_or_bytes(std::span<const std::uint8_t> image, std::uint16_t address);

  MatrixKeyboard keyboard_;
  LightMeter digits_;
  BoardPanel panel_;
  SlotBay bay_;
  // The digits from the left, a byte each, as they were at the end of the last frame.
  std::vector<std::uint8_t> shown_;
  emu::ByteSpanDomain display_domain_;

private:
  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<emu::KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] emu::KeyboardStyle keyboard_style() const override { return {style_}; }
  [[nodiscard]] std::vector<PictureKey> picture_keys() const override { return panel_.picture_keys(); }

  void read_display();

  const char* style_;
  std::vector<std::size_t> panel_keys_; // each drawn key's index in the keyboard
  std::vector<bool> switch_on_;         // the slide switches' positions
  std::vector<bool> down_;

  Program program_;
  int monitor_frames_;
  int monitor_wait_ = 0;       // frames until the monitor is up
  bool program_waits_ = false; // the program goes in then
  ImageSlot program_slot_;
};

} // namespace vitrine::cores::boards
