// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) 2024 Frank van den Hoef
// Derived from: aquarius-plus @ d6e72df81b System/emulator/esp32/UartProtocol.cpp, VFS/VFS.cpp, VFS/EspVFS.cpp and
//               FpgaCores/AquariusPlus/CoreAquariusPlus.cpp, System/esp32/main/VFS/SDCardVFS.cpp
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/aquariusplus/built_in_files.h"
#include "cores/shared/calendar.h"
#include "devices/storage/hard_disk/disk_image.h"
#include "devices/storage/sd_card/fat_volume.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores::aquariusplus {

// The ESP32 beside the Aquarius+'s processor, as a program sees it: the files on the SD card and its own, the clock,
// the mouse and the gamepads, by commands over a serial line (ports F4 and F5). What its program does is here, not the
// ESP32. Times are the machine's ticks. Its network files (http, tcp) and its loading of other FPGA cores are not here.
class Coprocessor {
public:
  static constexpr int kPads = 2;
  struct Pad {
    std::array<std::int8_t, 4> sticks{}; // left x and y, right x and y
    std::array<std::uint16_t, 2> triggers{}; // left and right
    std::uint16_t buttons = 0;
  };

  // `byte_ticks` is how long the line takes for a byte, `answer_ticks` the time before an answer's first.
  Coprocessor(std::vector<BuiltInFile> files, int byte_ticks, int answer_ticks);

  void power_on(const Calendar& clock);
  void insert(std::shared_ptr<devices::DiskImage> card, bool restored);

  // ---- the line ----
  void start_command();
  void write(std::uint8_t value, std::int64_t now);
  [[nodiscard]] std::uint8_t read(std::int64_t now);
  [[nodiscard]] bool has_answer(std::int64_t now) const { return out_at_ < out_.size() && now >= arrival(out_at_); }

  // ---- what is plugged into it ----
  void move_mouse(int x, int y, int wheel, std::uint8_t buttons);
  void set_pad(std::size_t index, const Pad& pad) { pads_[index] = pad; }
  [[nodiscard]] std::uint8_t key_mode() const { return key_mode_; }
  void count_second() { clock_.count_second(); }

  [[nodiscard]] bool take_activity() { return std::exchange(card_used_, false); }

  void sync_state(emu::StateArchive& archive);

private:
  struct Open {
    enum Where : std::uint8_t { kNothing, kBuiltIn, kCard, kGone }; // gone with its card
    std::uint8_t where = kNothing;
    std::uint8_t flags = 0;
    std::uint32_t file = 0; // the number of a built-in one
    devices::FatPlace place;
    std::uint32_t offset = 0;
  };
  struct Listing {
    bool open = false;
    std::vector<std::uint8_t> answers; // READDIR's, one after another
    std::uint32_t at = 0;
  };
  struct Path {
    bool built_in = false;
    std::string text;
    std::string wildcard;
  };

  [[nodiscard]] std::int64_t arrival(std::size_t index) const {
    return answer_start_ + static_cast<std::int64_t>(index) * byte_ticks_;
  }
  // Does the command if it is whole. False if it isn't yet.
  bool command();
  [[nodiscard]] std::string_view text_from(std::size_t at) const;

  void answer(int value) { out_.push_back(static_cast<std::uint8_t>(value)); }
  void answer_number(std::uint32_t value, int bytes);
  void answer_text(std::string_view text);

  [[nodiscard]] Path resolve(std::string_view path, bool wildcards = false) const;
  [[nodiscard]] static bool on_network(std::string_view path);

  [[nodiscard]] int open(std::uint8_t flags, std::string_view name);
  void close_all();
  [[nodiscard]] Open* opened(std::uint8_t number);
  [[nodiscard]] std::uint32_t size_of(const Open& file) const;
  // Bytes read, or an error.
  [[nodiscard]] int read_file(Open& file, std::span<std::uint8_t> bytes);
  [[nodiscard]] int write_file(Open& file, std::span<const std::uint8_t> bytes);
  void read_line(Open& file, std::size_t most);
  [[nodiscard]] int seek(Open& file, std::int64_t offset);
  [[nodiscard]] int open_folder(std::uint8_t flags, std::size_t skip, std::string_view name);
  void read_folder(std::uint8_t number);
  [[nodiscard]] int remove(std::string_view name);
  [[nodiscard]] int rename(std::string_view name, std::string_view new_name);
  [[nodiscard]] int make_folder(std::string_view name);
  [[nodiscard]] int change_folder(std::string_view name);
  void tell_about(std::string_view name);
  [[nodiscard]] devices::FatTime now() const;

  std::vector<BuiltInFile> built_in_;
  int byte_ticks_;
  int answer_ticks_;
  std::shared_ptr<devices::DiskImage> card_;

  std::vector<std::uint8_t> in_;
  std::vector<std::uint8_t> out_;
  std::size_t out_at_ = 0;
  std::int64_t answer_start_ = 0;

  std::array<Open, 10> files_{};
  std::array<Listing, 10> listings_{};
  std::string folder_;

  Calendar clock_;
  std::uint8_t key_mode_ = 3;
  std::array<int, 2> mouse_{}; // quarters of a dot
  int mouse_wheel_ = 0;
  std::uint8_t mouse_buttons_ = 0;
  bool mouse_seen_ = false;
  std::array<Pad, kPads> pads_{};
  bool card_used_ = false; // for its light
};

} // namespace vitrine::cores::aquariusplus
