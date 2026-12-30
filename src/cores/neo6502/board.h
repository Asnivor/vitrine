// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023 Paul Scott Robson and the other authors of the Neo6502 firmware (MIT)
//
// Derived from: neo6502-firmware
// core/firmware/common/sources/interface/{dispatch,mos,pininterface,serialmanager,memory}.cpp
//               and core/firmware/common/config, v1.3.0

#pragma once

#include "cores/neo6502/blitter.h"
#include "cores/neo6502/display.h"
#include "cores/neo6502/editor.h"
#include "cores/neo6502/files.h"
#include "cores/neo6502/input.h"
#include "cores/neo6502/maths.h"
#include "cores/neo6502/memory.h"
#include "cores/neo6502/sound.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::neo6502 {

// What the RP2040's program does for the 65C02: everything but running it. A program calls it by writing a command's
// group to FF00, once its number is in FF01 and its parameters are from FF04 on. The answer is there at the next
// instruction, however long the RP2040 takes, for the 65C02 has no clock meanwhile.
class Board {
public:
  struct Moment {
    std::uint32_t centiseconds = 0;
    std::uint32_t frames = 0;
  };

  Board(std::vector<std::uint8_t> kernel, std::vector<std::uint8_t> basic);

  void start(); // as the board starts, with all memory clear
  void command(const Moment& now);
  void sync_state(emu::StateArchive& s);

  // How long the 65C02 waits for what has been done, in microseconds.
  [[nodiscard]] std::uint32_t take_wait() { return std::exchange(wait_, 0); }
  [[nodiscard]] bool take_restart() { return std::exchange(restart_, false); }
  // Waiting for the serial line, which only Escape ends.
  [[nodiscard]] bool listening();

  Memory& memory() { return memory_; }
  Display& display() { return display_; }
  Input& input() { return input_; }
  Sound& sound() { return sound_; }
  Files& files() { return files_; }

private:
  void reset(); // and with its messages
  void load_basic();

  void system(int function, const Moment& now);
  void console(int function);
  void file(int function);
  void graphics(int function, const Moment& now);
  void sprites(int function);
  void controller(int function);
  void play(int function);
  void turtle(int function);
  void pins(int function);
  void mouse(int function);
  void blit(int function);
  void edit(int function);

  void list_files(std::string_view wanted);
  std::uint8_t run_line(int address);

  [[nodiscard]] std::uint8_t byte(int number) const { return memory_.read(kParameters + number); }
  [[nodiscard]] int word(int number) const { return memory_.word(kParameters + number); }
  [[nodiscard]] int signed_word(int number) const { return memory_.signed_word(kParameters + number); }
  [[nodiscard]] std::uint32_t long_word(int number) const { return memory_.long_word(kParameters + number); }
  void put(int number, int value) { memory_.write(kParameters + number, static_cast<std::uint8_t>(value)); }
  void put_word(int number, int value) { memory_.write_word(kParameters + number, value); }
  void put_long(int number, std::uint32_t value) { memory_.write_long(kParameters + number, value); }
  void fail(int error) { memory_.write(kControlPort + 2, static_cast<std::uint8_t>(error)); }
  // The text, after its length, that parameter `number` points to.
  [[nodiscard]] std::string text_at(int number, int most = 255) const;

  static constexpr int kParameters = kControlPort + 4;
  static constexpr int kPins = 11;

  Memory memory_;
  std::vector<std::uint8_t> kernel_;
  std::vector<std::uint8_t> basic_;
  Display display_{memory_};
  Input input_{memory_, display_};
  Sound sound_;
  Maths maths_{memory_};
  Editor editor_{memory_, display_};
  Files files_{memory_};
  struct Pin {
    std::uint8_t direction = 0;
    bool high = false;
    bool taken = false; // by the bus on it
  };
  std::array<Pin, kPins> pins_{};
  std::uint32_t wait_ = 0;
  bool restart_ = false;
  bool listening_ = false;
};

} // namespace vitrine::neo6502
