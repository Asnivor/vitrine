// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/archimedes/cmos.h"
#include "cores/archimedes/storage.h"
#include "cores/riscpc/iomd.h"
#include "cores/riscpc/keyboard.h"
#include "cores/riscpc/super_io.h"
#include "cores/riscpc/time.h"
#include "cores/riscpc/vidc20.h"
#include "devices/cpu/arm/arm32.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::riscpc {

struct Model {
  std::string_view id;
  std::string_view label;
  std::string_view processor;
  devices::Arm32Model cpu;
  int clock; // of the processor, in MHz
  Iomd::Kind controller;
  std::string_view rom; // what it came with
  int ram;              // MB
  int video_ram;
  std::string_view oldest_rom; // that knows the machine

  [[nodiscard]] bool risc_pc() const { return controller == Iomd::Kind::kIomd; }
};

std::span<const Model> models();
const Model& find_model(std::string_view id);

// The motherboard: the memory, and everything that the processor reaches. It is the processor's Link.
class Board {
public:
  struct Memory {
    std::uint8_t* bytes;
    bool writable;
    std::int32_t first;
    std::int32_t next;
  };

  Board(const Model& model, std::vector<std::uint8_t> rom, int ram_megabytes, int video_ram_megabytes, bool cdrom,
        emu::ControllerDefinition& controller);

  void power_on();
  void reset(); // the button's: the memory keeps what it has
  // Runs to the end of the picture.
  void run_frame();

  // ---- The processor's side ----
  Memory memory(std::uint32_t physical);
  std::uint32_t read_device(std::uint32_t physical, bool byte);
  void write_device(std::uint32_t physical, std::uint32_t value, bool byte);

  [[nodiscard]] const Model& model() const { return model_; }
  [[nodiscard]] devices::Arm32<Board>& cpu() { return cpu_; }
  [[nodiscard]] const devices::Arm32<Board>& cpu() const { return cpu_; }
  [[nodiscard]] Iomd& controller() { return iomd_; }
  [[nodiscard]] Vidc20& video() { return vidc_; }
  [[nodiscard]] const Vidc20& video() const { return vidc_; }
  [[nodiscard]] Keyboard& keyboard() { return keyboard_; }
  [[nodiscard]] archimedes::Storage& storage() { return storage_; }
  [[nodiscard]] archimedes::Cmos& cmos() { return cmos_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<std::uint8_t> video_ram() { return video_ram_; }
  [[nodiscard]] std::span<std::uint8_t> rom() { return rom_; }

  // Of the processor's view, without doing anything: FFh where there is no memory.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address);
  void poke(std::uint32_t address, std::uint8_t value);

  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::size_t kPage = 4096;
  static constexpr std::int64_t kInputStep = 1000 * kTicksPerMicrosecond;
  static constexpr std::int64_t kLongestFrame = kTicksPerSecond / 20;

  struct Bank {
    std::size_t start = 0;
    std::size_t size = 0;
  };

  [[nodiscard]] Memory rom_memory(std::uint32_t physical);
  [[nodiscard]] std::uint32_t read_combined(std::uint32_t physical);
  void write_combined(std::uint32_t physical, std::uint32_t value);

  [[nodiscard]] std::int64_t next_event() const;
  void catch_up(std::int64_t time); // all but the picture
  void update_lines();
  void begin_line();
  void fetch_line(int bytes);
  void run_input();
  void exchange();
  void run_sound(std::int64_t time);

  const Model& model_;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> video_ram_;
  std::array<Bank, 4> banks_{};
  std::array<std::uint8_t, kPage> nothing_{}; // what an empty socket reads as

  devices::Arm32<Board> cpu_;
  Iomd iomd_;
  Vidc20 vidc_;
  SuperIo super_io_;
  archimedes::Storage storage_;
  Keyboard keyboard_;
  devices::Ps2Mouse ps2_mouse_; // the A7000s'
  archimedes::Cmos cmos_;

  std::int64_t line_end_ = 0;
  std::int64_t bus_time_ = 0; // the processor's, when the line began
  std::int64_t input_time_ = 0;
  std::int64_t cmos_time_ = 0;
  std::int64_t disc_time_ = 0; // of the CD's next sample
  std::int64_t disc_remainder_ = 0;
  bool index_ = false;
  std::array<std::uint8_t, Vidc20::kCursorBytes> cursor_{};
  std::vector<std::uint8_t> line_data_; // for one line only
};

} // namespace vitrine::cores::riscpc

#include "devices/cpu/arm/arm32.inl"
