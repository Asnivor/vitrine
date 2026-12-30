// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/boards/board_machine.h"

#include <stdexcept>
#include <utility>

namespace vitrine::cores::boards {

namespace {

// The drawing's signs for the arrows, whose labels are the on-screen keyboard's.
std::string drawn(std::string_view label) {
  return label == "→" ? "~" : label == "←" ? "`" : std::string(label);
}

} // namespace

void add_pad(BoardPanel& panel, std::span<const MatrixRow> rows, const PadLook& look) {
  for (std::size_t row = 0; row < rows.size(); ++row) {
    double x = look.left + rows[row].indent * look.pitch_x;
    for (const MatrixKey& source : rows[row].keys) {
      // The on-screen keyboard's widths don't matter here: every place is one key wide.
      BoardPanel::Key key;
      key.control = source.control;
      key.label = drawn(source.label);
      key.second = drawn(source.shifted);
      key.x = x;
      key.y = look.top + static_cast<double>(row) * look.pitch_y;
      key.width = look.width;
      key.height = look.height;
      const PadLook::Caps& caps = (source.look & MatrixKey::kAccent) != 0     ? look.accent
                                  : (source.look & MatrixKey::kModifier) != 0 ? look.modifier
                                                                              : look.plain;
      key.cap = caps.cap;
      key.ink = caps.ink;
      x += look.pitch_x;
      if (!key.control.empty() && !key.control.starts_with("Switch")) {
        panel.add_key(key);
      }
    }
  }
}

BoardMachine::BoardMachine(const Description& description, std::vector<MatrixRow> rows,
                           std::vector<std::string> program_types, ProgramReader reader)
    : MachineBase(description.name, description.clock_hz, description.frame_cycles),
      keyboard_(controller_, std::move(rows)), digits_(description.digits, description.digit_share),
      panel_(description.width, description.height, description.board), shown_(description.digits),
      display_domain_("Display", std::span(shown_), false), style_(description.style),
      monitor_frames_(description.monitor_frames),
      program_slot_(
          {"program", "Program (straight into memory)", std::move(program_types), false},
          [reader](std::span<const std::uint8_t> image, const std::string& name) {
            static_cast<void>(reader(image, name));
          },
          [this, reader](std::span<const std::uint8_t> image, const std::string& name, bool restored) {
            program_ = image.empty() ? Program{} : reader(image, name);
            if (!restored) {
              program_waits_ = !program_.blocks.empty();
            }
          }) {}

void BoardMachine::attach_program_slot() {
  bay_.attach(program_slot_);
  offer<emu::MediaBay>(bay_);
  offer<emu::OnScreenKeyboard>(*this);
}

void BoardMachine::finish_panel() {
  panel_.finish();
  for (const BoardPanel::Key& key : panel_.keys()) {
    panel_keys_.push_back(keyboard_.key_index(key.control));
  }
  switch_on_.assign(panel_keys_.size(), false);
  down_.assign(panel_keys_.size(), false);
}

void BoardMachine::set_switch(std::string_view control, bool on) {
  for (std::size_t index = 0; index < panel_keys_.size(); ++index) {
    if (panel_.keys()[index].control == control) {
      switch_on_[index] = on;
    }
  }
}

void BoardMachine::begin_board_frame(const emu::InputFrame& input) {
  keyboard_.sample(input);
  begin_frame(input);
  if (monitor_wait_ > 0) {
    --monitor_wait_;
  }
  if (program_waits_ && monitor_wait_ == 0) {
    program_waits_ = false;
    put_program(program_);
  }
}

emu::FrameResult BoardMachine::end_board_frame(emu::RunFlags flags, std::span<const std::uint8_t> lamps) {
  digits_.end_frame(clock_, frame_cycles_);
  read_display();
  if (flags.render_video) {
    for (std::size_t index = 0; index < panel_keys_.size(); ++index) {
      const bool slide = panel_.keys()[index].kind == BoardPanel::Key::Kind::Slide;
      down_[index] = slide ? switch_on_[index] : keyboard_.pressed(panel_keys_[index]);
    }
    panel_.draw(digits_, lamps, down_);
    draw_rasters(panel_);
  }
  return end_frame(flags);
}

void BoardMachine::restart_board() {
  digits_.clear();
  monitor_wait_ = monitor_frames_;
  program_waits_ = !program_.blocks.empty();
}

void BoardMachine::sync_board(emu::StateArchive& archive) {
  sync_base(archive);
  archive.section("board", 1, [&] {
    archive.sync("monitor_wait", monitor_wait_);
    archive.sync("program_waits", program_waits_);
  });
  digits_.sync_state(archive, "digits");
  program_slot_.sync_state(archive);
}

std::uint8_t BoardMachine::digit_shown(std::size_t digit) const {
  return static_cast<std::uint8_t>(digits_.visible(digit) & 0xFF);
}

void BoardMachine::read_display() {
  for (std::size_t digit = 0; digit < shown_.size(); ++digit) {
    shown_[digit] = digit_shown(digit);
  }
}

void BoardMachine::check_program(const Program& program) {
  if (program.blocks.empty() || program.size() == 0) {
    throw std::runtime_error("There is nothing in this program file.");
  }
}

BoardMachine::Program BoardMachine::program_or_bytes(std::span<const std::uint8_t> image, std::uint16_t address) {
  if (devices::is_memory_image(image)) {
    return devices::read_memory_image(image);
  }
  Program program;
  program.blocks.push_back({address, {image.begin(), image.end()}});
  program.start = address;
  check_program(program);
  constexpr std::size_t kMemory = 0x10000;
  if (address + image.size() > kMemory) {
    throw std::runtime_error("The program is longer than the memory from where it starts.");
  }
  return program;
}

} // namespace vitrine::cores::boards
