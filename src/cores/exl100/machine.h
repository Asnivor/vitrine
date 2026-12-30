// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Raphael Nabet,Robbbert
// Derived from: MAME @ db241df3f0 src/mame/ti/exelv.cpp (the EXL 100 and Exeltel memory maps, the two CPUs'
//               port wiring and mailbox latches, the TMS3556/TMS5220 connections, the infrared
//               keyboard transmitter, and the model/firmware set)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/exl100/cassette.h"
#include "cores/exl100/disk_unit.h"
#include "cores/exl100/exelmemoire.h"
#include "devices/cpu/tms7000/tms7000.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/sound/tms5220/tms5220_clocked.h"
#include "devices/video/tms3556/tms3556.h"
#include "emu/core.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::exl100 {

class Machine;

// The main CPU's bus: external memory (cartridge, system RAM, the CPUs' internal ROMs), the VDP and
// mailbox ports, and its four I/O ports. The TMS7020's internal register file and peripheral file
// stay inside the CPU.
struct MainLink {
  Machine* machine_ = nullptr;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t port_in(int port);
  void port_out(int port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, std::uint8_t sp, bool interrupt);
  void data_access(std::uint16_t address, bool write);
};

// The TMS7041/7042 I/O CPU's bus: its 4K internal ROM, and its ports A-D (main CPU links, the
// mailbox, the TMS5220's data bus and its /RS /WS lines, and the keyboard IR interrupt).
struct SubLink {
  Machine* machine_ = nullptr;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t port_in(int port);
  void port_out(int port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, std::uint8_t sp, bool interrupt);
  void data_access(std::uint16_t, bool) {}
};

// The Exelvision EXL 100 (1984) or Exeltel (1986) board. Two TMS7000-family CPUs (the TMS7020EXL or
// TMS7040 main CPU at 2.4576 MHz, the TMS7041 or TMS7042 I/O CPU at the same instruction clock) talk
// through two 74LS374 mailbox latches; the main CPU drives the TMS3556 VDP and the cassette, the I/O
// CPU drives the TMS5220 speech chip and receives the infrared keyboard's pulse train.
//
// Time is the shared 2.4576 MHz instruction cycle. A frame is exactly 49152 cycles (50 Hz) and 313
// scanlines; the CPUs are stepped in chronological order, their own timer clocks in the same cycles.
class Machine {
  friend struct MainLink;
  friend struct SubLink;

public:
  using MainCpu = devices::Tms7000<MainLink>;
  using SubCpu = devices::Tms7000<SubLink>;

  static constexpr int kCpuHz = 2'457'600;
  static constexpr int kCyclesPerFrame = 49'152; // kCpuHz / 50
  static constexpr int kLinesPerFrame = 313;     // TMS3556 PAL: 313 scanlines per 50 Hz field
  static constexpr int kSpeakerAmplitude = 6000;

  explicit Machine(const emu::CoreCreateParams& params);

  void reset(bool power);
  void run_frame(const std::array<std::uint8_t, 8>& key_rows, const std::array<int, 2>& stick_channels,
                 emu::RunFlags flags);

  // ---- cartridge ----
  void set_cartridge(std::vector<std::uint8_t> image, bool reset_machine = true);
  void eject_cartridge(bool reset_machine = true);
  [[nodiscard]] bool cartridge_loaded() const { return !cart_.empty(); }
  [[nodiscard]] const std::vector<std::uint8_t>& cartridge() const { return cart_; }

  // The Exeldisk, if one is plugged in.
  [[nodiscard]] DiskUnit* disk_unit() { return disk_unit_ ? &*disk_unit_ : nullptr; }
  [[nodiscard]] Exelmemoire* exelmemoire() { return exelmemoire_ ? &*exelmemoire_ : nullptr; }

  // ---- the display, sound and the rest, for the core ----
  [[nodiscard]] const devices::Tms3556& video() const { return video_; }
  [[nodiscard]] devices::Tms3556& video() { return video_; }
  [[nodiscard]] const std::span<const std::int16_t> audio() const { return audio_; }
  [[nodiscard]] Cassette& cassette() { return cassette_; }
  [[nodiscard]] const Cassette& cassette() const { return cassette_; }
  [[nodiscard]] bool exeltel() const { return exeltel_; }
  [[nodiscard]] devices::Tms7000Variant main_variant() const { return main_variant_; }
  [[nodiscard]] int lines_per_frame() const { return kLinesPerFrame; }

  // ---- the main CPU, for debuggers and the core's services ----
  [[nodiscard]] std::uint16_t main_pc() const { return main_.pc(); }
  [[nodiscard]] std::uint8_t main_sp() const { return main_.sp(); }
  [[nodiscard]] std::uint8_t main_sr() const { return main_.sr(); }
  [[nodiscard]] std::uint8_t main_a() const { return main_.a(); }
  [[nodiscard]] std::uint8_t main_b() const { return main_.b(); }
  void set_main_pc(std::uint16_t value) { main_.set_pc(value); }
  void set_main_sp(std::uint8_t value) { main_.set_sp(value); }
  void set_main_sr(std::uint8_t value) { main_.set_sr(value); }
  void set_main_a(std::uint8_t value) { main_.set_a(value); }
  void set_main_b(std::uint8_t value) { main_.set_b(value); }
  [[nodiscard]] std::uint64_t total_cycles() const { return main_.total_cycles(); }
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const;
  void poke_bus(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::array<std::uint8_t, 2048>& ram() { return ram_; }
  [[nodiscard]] const std::array<std::uint8_t, 2048>& ram() const { return ram_; }
  [[nodiscard]] const devices::Tms5220* speech() const { return speech_ ? &speech_->chip() : nullptr; }

  // Debugger hooks: main CPU only. Not part of the state.
  void set_instruction_hook(std::function<void(std::uint16_t, std::uint8_t, bool)> hook) {
    instruction_hook_ = std::move(hook);
  }
  void set_ram_access_hook(std::function<void(std::uint16_t, bool)> hook) { ram_access_hook_ = std::move(hook); }
  void set_port_write_hook(std::function<void(std::uint16_t, std::uint8_t)> hook) { port_hook_ = std::move(hook); }

  void sync_state(emu::StateArchive& archive);

  // ---- called by the links ----
  [[nodiscard]] std::uint8_t main_read(std::uint16_t address);
  void main_write(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t main_port_in(int port);
  void main_port_out(int port, std::uint8_t value);
  [[nodiscard]] std::uint8_t sub_read(std::uint16_t address);
  void sub_write(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t sub_port_in(int port);
  void sub_port_out(int port, std::uint8_t value);
  void main_data_access(std::uint16_t address, bool write);

private:
  void load_firmware(const emu::CoreCreateParams& params);
  void tick_video_to(std::int64_t absolute_cycle);
  struct Transmitter;
  void advance_transmitters(std::int64_t target_cycle);
  [[nodiscard]] int key_channel() const;
  std::int64_t transmit(Transmitter& t, devices::Tms7000Line line, int channel, bool stick);
  void speech_at(std::int64_t absolute_cycle);
  void set_speaker(bool high, std::int64_t absolute_cycle);
  [[nodiscard]] bool page_line() const { return (main_port_b_ & 0x04) != 0; }
  // Whether the 64K Exelmemoire's lower half is in at 0200-7FFF: on the Exeltel's page 0.
  [[nodiscard]] bool low_memory_in() const { return exelmemoire_ && exeltel_ && page_line() && !page_latches_count_; }
  [[nodiscard]] std::uint8_t cart_byte(std::uint16_t address) const;
  [[nodiscard]] std::uint8_t exeltel_window_read(std::uint16_t address) const;
  static std::int64_t microseconds_to_cycles(std::uint32_t microseconds);

  bool exeltel_ = false;
  int divider_ = 2;
  devices::Tms7000Variant main_variant_ = devices::Tms7000Variant::Tms7020Exl;
  devices::Tms7000Variant sub_variant_ = devices::Tms7000Variant::Tms7041;
  int speech_clock_hz_ = 640000;

  std::vector<std::uint8_t> main_rom_;
  std::vector<std::uint8_t> sub_rom_;
  std::vector<std::uint8_t> system_rom_;
  std::vector<std::uint8_t> speech_rom_;
  std::vector<std::uint8_t> cart_;
  std::optional<DiskUnit> disk_unit_;
  std::optional<Exelmemoire> exelmemoire_;

  MainLink main_link_{this};
  SubLink sub_link_{this};
  MainCpu main_;
  SubCpu sub_;

  devices::Tms3556 video_;
  std::optional<devices::Tms5220Clocked> speech_;
  devices::StereoSynth synth_;
  Cassette cassette_;
  std::span<const std::int16_t> audio_;

  std::array<std::uint8_t, 2048> ram_{};

  // The two CPUs' port registers and the mailbox latches.
  std::uint8_t main_port_b_ = 0;
  std::uint8_t sub_port_b_ = 0;
  std::uint8_t sub_port_c_ = 0;
  std::uint8_t mailbox_wx318_ = 0; // main CPU -> I/O CPU
  std::uint8_t mailbox_wx319_ = 0; // I/O CPU -> main CPU

  // The Exeltel's paging of 0x0200-0x7FFF (MiSTer EXL100_MiSTer rtl/exl100.v, the TMS7040 ROM's
  // routine F2F4): reading 0x0138 sets the first latch and writing it clears it; 0x0139 does
  // the same for the second; bit 6 of 0x0140 enables them. Together with main port B bit 2
  // (the page's bit 0, inverted: an even page has B2 = 1) they select a 32 KiB half of the
  // 64 KiB system ROM, the cartridge on page 6, or open bus on pages 2-3 and 7.
  bool page_latch1_ = false;
  bool page_latch2_ = false;
  bool page_latches_count_ = false; // bit 6 of 0140

  // Timing, in shared 2.4576 MHz cycles.
  std::int64_t main_time_ = 0;
  std::int64_t sub_time_ = 0;
  std::int64_t frame_base_ = 0;
  std::int64_t frame_end_ = 0;
  std::int64_t current_cycle_ = 0;
  int lines_drawn_ = 0;
  bool speaker_level_ = false;

  // The infrared transmitters, a MC14497 each: the keyboard's and the first joystick's, which share a carrier and so
  // the I/O CPU's INT1, and the second joystick's on INT3. A word is an AGC pulse, a start bit and the channel's six
  // bits.
  struct Transmitter {
    enum class State : std::uint8_t { Idle, Key, AllUp };
    State state = State::Idle;
    std::uint8_t channel = 0;
    std::uint8_t bit = 0; // 0 the AGC pulse, 1 the start bit, 2-7 the channel's, 8 the end
    bool second_half = false;
    std::int64_t next_cycle = 0;
  };
  std::array<std::uint8_t, 8> key_rows_{};
  std::array<int, 2> stick_channels_{-1, -1}; // what each joystick sends; -1 nothing
  std::array<Transmitter, 2> transmitters_;

  std::function<void(std::uint16_t, std::uint8_t, bool)> instruction_hook_;
  std::function<void(std::uint16_t, bool)> ram_access_hook_;
  std::function<void(std::uint16_t, std::uint8_t)> port_hook_;
};

} // namespace vitrine::cores::exl100
