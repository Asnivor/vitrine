// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont
// Derived from: MAME @ db241df3f0 src/mame/apple/apple2gs.cpp, apple2gs_cpu.cpp, apple2gs_cpu.h
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/apple2gs/disk_port.h"
#include "cores/apple2gs/key_glu.h"
#include "cores/apple2gs/sound_glu.h"
#include "cores/apple2gs/timing.h"
#include "cores/apple2gs/video.h"
#include "devices/cpu/w65816/w65816.h"
#include "devices/io/apple_rtc/apple_rtc.h"
#include "devices/io/z8530/z8530.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace vitrine::cores::apple2gs {

enum class Model : std::uint8_t { Rom00, Rom01, Rom03 };

struct Roms {
  std::vector<std::uint8_t> system;   // 256 KB, banks $FC-$FF; ROM 00 and 01 fill the upper half
  std::vector<std::uint8_t> keyboard; // the ADB microcontroller's
  std::vector<std::uint8_t> characters;
};

// The machine: the 65816 with the FPI (ROM 03: CYA) that gives it fast RAM at 2.8 MHz and waits for the Mega II's
// 1 MHz side, the 128 KB of slow RAM and all the I/O there, and the interrupts.
//
// The processor drives everything: each of its cycles moves time on, and the events that fall due before the transfer
// (raster lines, interrupts) run first. The other chips catch up when they are looked at.
class Machine {
public:
  Machine(Model model, std::size_t expansion_ram, Roms roms);

  void power_on();
  // Runs to the end of the frame. Returns its length in clocks.
  std::uint32_t run_frame(bool drawing);

  [[nodiscard]] Model model() const { return model_; }
  [[nodiscard]] int lines() const { return lines_; }
  [[nodiscard]] Video& video() { return video_; }
  [[nodiscard]] const Video& video() const { return video_; }
  KeyGlu& keys() { return keys_; }
  DiskPort& disks() { return disks_; }
  [[nodiscard]] const DiskPort& disks() const { return disks_; }
  devices::AppleRtc& clock() { return clock_; }
  [[nodiscard]] const devices::AppleRtc& clock() const { return clock_; }
  devices::StereoSynth& synth() { return synth_; }
  SoundGlu& sound() { return sound_; }

  void set_stereo(bool stereo) { stereo_ = stereo; }
  void set_paddle(int paddle, std::uint8_t value) { paddles_[static_cast<std::size_t>(paddle)] = value; }
  void set_button(int button, bool down) { buttons_[static_cast<std::size_t>(button)] = down; }

  // Whether the program has looked at an input since the flag was cleared.
  void clear_polled() { polled_ = false; }
  [[nodiscard]] bool polled() const { return polled_; }

  [[nodiscard]] std::uint64_t time() const { return now_; }
  [[nodiscard]] int line() const { return line_; }

  // ---- for the debugger ----
  using Cpu = devices::W65816<Machine>;
  Cpu& cpu() { return cpu_; }
  [[nodiscard]] const Cpu& cpu() const { return cpu_; }
  std::uint8_t peek(std::uint32_t address);
  void poke(std::uint32_t address, std::uint8_t value);
  [[nodiscard]] std::span<std::uint8_t> fast_ram() { return fast_; }
  [[nodiscard]] std::span<std::uint8_t> slow_ram() { return slow_; }
  [[nodiscard]] std::span<std::uint8_t> system_rom() { return roms_.system; }

  struct Hooks {
    std::function<void()> instruction; // before each instruction or interrupt sequence
    std::function<void(std::uint32_t, bool)> ram;
    std::function<void(std::uint32_t, std::uint8_t)> port_write;
    [[nodiscard]] bool any() const { return instruction || ram || port_write; }
  };
  Hooks hooks;

  void sync_state(emu::StateArchive& archive);

  // ---- W65816's Link ----
  std::uint8_t read(std::uint32_t address, devices::W65816Read kind);
  void write(std::uint32_t address, std::uint8_t value);
  void internal(std::uint32_t address);

private:
  enum class Speed : std::uint8_t { Fast, Ram, Slow };

  // Interrupt sources.
  static constexpr std::uint8_t kIrqSound = 0x01, kIrqScan = 0x02, kIrqKeys = 0x04, kIrqBlank = 0x08, kIrqSecond = 0x10,
                                kIrqQuarter = 0x20, kIrqSerial = 0x80;
  // $C035: what is not shadowed.
  static constexpr std::uint8_t kNoText1 = 0x01, kNoHires1 = 0x02, kNoHires2 = 0x04, kNoSuper = 0x08,
                                kNoAuxHires = 0x10, kNoText2 = 0x20, kNoIo = 0x40;
  // $C036.
  static constexpr std::uint8_t kSpeedFast = 0x80, kShadowAllBanks = 0x10;
  // $C041 and $C046.
  static constexpr std::uint8_t kBlankFlag = 0x08, kQuarterFlag = 0x10;
  // $C023 and $C032.
  static constexpr std::uint8_t kScanEnable = 0x02, kSecondEnable = 0x04, kScanFlag = 0x20, kSecondFlag = 0x40;

  // ---- time ----
  [[nodiscard]] Speed speed_of(std::uint32_t address, bool write, bool vector) const;
  [[nodiscard]] Speed io_speed(std::uint16_t address, bool write) const;
  void begin_cycle(Speed speed);
  void run_events(std::uint64_t time);
  void schedule();
  void start_line();
  void blanking_event();
  void control_event();
  void second_event();
  void run_sound(std::uint64_t time);
  void run_keys(std::uint64_t time);
  void soft_reset();

  // ---- memory ----
  template <bool Effects>
  std::uint8_t read_bus(std::uint32_t address);
  void write_bus(std::uint32_t address, std::uint8_t value);
  [[nodiscard]] bool auxiliary(std::uint16_t address, bool write) const;
  [[nodiscard]] std::uint32_t card_address(std::uint16_t address, bool aux) const;
  [[nodiscard]] std::uint8_t card_rom(std::uint16_t address) const;
  template <bool Effects>
  std::uint8_t read_slow(std::uint16_t address, bool aux);
  void write_slow(std::uint16_t address, bool aux, std::uint8_t value);
  [[nodiscard]] std::uint32_t linear(std::uint16_t address) const;
  void store_slow(std::uint32_t address, std::uint8_t value);
  void write_shadow(std::uint16_t address, bool aux, std::uint8_t value);
  [[nodiscard]] bool shadowed(std::uint16_t address, bool aux) const;
  [[nodiscard]] std::uint32_t populated(std::uint32_t address) const;

  // ---- the I/O space, $C000-$CFFF ----
  template <bool Effects>
  std::uint8_t read_io(std::uint16_t address);
  void write_io(std::uint16_t address, std::uint8_t value);
  template <bool Effects>
  std::uint8_t read_switch(std::uint8_t port);
  void write_switch(std::uint8_t port, std::uint8_t value);
  void touch_switch(std::uint8_t port);
  void language_card(std::uint8_t port, bool write);
  void slot_motor(std::uint8_t port);
  [[nodiscard]] bool internal_rom(std::uint16_t address) const;
  void write_clock_control(std::uint8_t value);
  void clear_vgc_flags(std::uint8_t keep);
  std::uint8_t floating_bus();
  template <class Change>
  void change_video(int delay, Change&& change);

  void raise(std::uint8_t source);
  void lower(std::uint8_t source);
  void set_irq(std::uint8_t source, bool active) { active ? raise(source) : lower(source); }

  [[nodiscard]] int cycle() const { return cycle_of(access_); }
  [[nodiscard]] std::uint64_t cycle_begin() const { return access_ - access_ % kLineClocks + cycle_start(cycle()); }
  [[nodiscard]] int vertical_count() const;
  [[nodiscard]] auto sound_sink();
  void sound_level(std::uint64_t time, int left, int right);

  Model model_;
  bool rom3_;
  Roms roms_;
  std::vector<std::uint8_t> fast_;
  std::uint32_t board_ram_;     // the fast RAM on the main board; the card's follows it
  std::uint32_t card_mask_ = 0; // the card's RAM repeats at this power of two
  std::vector<std::uint8_t> slow_;

  Cpu cpu_;
  Video video_;
  KeyGlu keys_;
  SoundGlu sound_;
  DiskPort disks_;
  devices::Z8530 serial_;
  devices::AppleRtc clock_;
  devices::StereoSynth synth_;

  // Time, in master clocks since power-on.
  std::uint64_t now_ = 0;    // the next cycle starts here
  std::uint64_t access_ = 0; // the transfer under way
  std::uint64_t refreshes_ = 0;
  std::uint64_t next_event_ = 0;
  std::uint64_t line_at_ = 0, blanking_at_ = 0, control_at_ = 0, second_at_ = 0, sound_at_ = 0;
  std::uint64_t frame_start_ = 0;
  std::uint64_t seconds_ = 0; // since power-on
  std::int32_t line_ = 0;
  std::int32_t lines_ = kLinesNtsc;
  std::uint32_t frames_ = 0;
  bool frame_done_ = false;
  std::uint32_t frame_lines_ = 0;
  bool slow_mode_ = false;
  bool in_reset_ = false;

  // The Mega II's memory switches.
  bool alt_zero_page_ = false, read_aux_ = false, write_aux_ = false;
  bool internal_slots_ = false, slot3_rom_ = false, internal_c800_ = false;
  bool card_read_ = false, card_bank2_ = true, card_prewrite_ = false, card_write_ = true;
  bool rom_bank_ = false;
  bool blanking_ = false;
  bool annunciator3_ = false;

  std::uint8_t shadow_ = 0, speed_ = 0, slots_ = 0, motors_ = 0, dma_bank_ = 0;
  std::uint8_t irq_sources_ = 0;
  std::uint8_t blank_flags_ = 0, blank_enables_ = 0; // $C046, $C041
  std::uint8_t vgc_ = 0;                             // $C023's flags and enables
  std::uint8_t clock_data_ = 0, clock_control_ = 0;
  std::uint8_t monochrome_ = 0;
  std::uint8_t program_byte_ = 0; // the last read from the program, which an empty bus shows

  bool speaker_ = false;
  bool stereo_ = true;
  std::int32_t speaker_level_ = 0, left_ = 0, right_ = 0;

  std::array<std::uint8_t, 4> paddles_{};
  std::array<std::uint64_t, 4> paddle_ends_{};
  std::array<bool, 4> buttons_{};
  bool polled_ = false;
};

} // namespace vitrine::cores::apple2gs
