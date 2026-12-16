// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/atari800/cartridge.h"
#include "cores/atari800/sio.h"
#include "cores/atari800/tape.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/io/mc6821/mc6821.h"
#include "devices/sound/pokey/pokey.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/video/antic/antic.h"
#include "devices/video/gtia/gtia.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::atari800 {

// The machines (docs/atari800.md §2).
enum class Model : std::uint8_t {
  A400,     // the 400 (1979): membrane keyboard, 8-48K, OS-A/B, CTIA or GTIA, four joystick ports
  A800,     // the 800 (1979): the same board with a typewriter keyboard, two cartridge slots, up to 48K
  A1200XL,  // the 1200XL (1983): 64K, F1-F4 and HELP, its own OS (revisions 10 and 11), no BASIC
  A600XL,   // the 600XL (1983): 16K, BASIC built in, the XL OS
  A800XL,   // the 800XL (1983): 64K, BASIC built in
  A65XE,    // the 65XE (1985): an 800XL in the XE case
  A130XE,   // the 130XE (1985): 128K, banked through PORTB with separate CPU and ANTIC access
  A800XE,   // the 800XE (1987, Europe): a 65XE with the later GTIA
  Xegs,     // the XE Game System (1987): a 65XE with Missile Command and BASIC built in, a detachable keyboard
};

[[nodiscard]] bool is_xl(Model m);
[[nodiscard]] const char* model_name(Model m);

struct Config {
  Model model = Model::A800XL;
  bool pal = false;
  bool ctia = false;   // the 400/800's first video chip (no GTIA modes)
  int ram_kb = 64;     // 400/800: 8-52; 600XL: 16 or 64; 130XE: 128; extended XL/XE memory: 256/320/576/1088
  std::vector<std::uint8_t> os;     // 10K (400/800) or 16K (XL/XE)
  std::vector<std::uint8_t> basic;  // 8K, or empty
  std::vector<std::uint8_t> game;   // the XEGS's Missile Command (8K)
  bool basic_on = true;             // XL/XE: BASIC enabled (OPTION not held); 400/800: BASIC's cartridge in
  bool keyboard = true;             // XEGS: the keyboard plugged in
  int drives = 1;                   // disk drives on the SIO bus (D1-D4)
  bool sio_patch = false;           // disks and tapes through the OS's SIO routine at once (no bus timing)
};

class Machine;

// The 6502's bus.
struct Link {
  Machine* m = nullptr;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};
using Cpu = devices::M6502<Link>;

// The Atari 8-bit computer's board (docs/atari800.md §4): the 6502 (SALLY on the XL/XE), ANTIC, GTIA, POKEY, the
// PIA, the RAM and ROMs and the XL/XE memory controller, the cartridge slot and the SIO bus. One machine cycle at a
// time: ANTIC first (its DMA halts the CPU for the cycle), then the CPU, then POKEY and the SIO devices.
class Machine final : devices::TapeHost {
public:
  explicit Machine(Config config);

  void power_on();
  // The RESET key: an XL/XE resets the CPU, ANTIC and the PIA; a 400/800 raises ANTIC's RNMI.
  void reset_key();
  void execute_frame();
  [[nodiscard]] std::int64_t last_frame_cycles() const { return last_frame_cycles_; }
  [[nodiscard]] std::uint64_t cycles() const { return cycles_; }
  [[nodiscard]] std::uint32_t cpu_hz() const;
  [[nodiscard]] const Config& config() const { return config_; }

  // ---- input (set before each frame) ----
  void set_keys(std::uint64_t keys, bool shift, bool control, bool brk);
  // START, SELECT and OPTION (bits 0-2, 1: pressed)
  void set_console(std::uint8_t keys);
  // A joystick port (0-3): bits 0-3 up, down, left, right (1: pressed), and its trigger.
  void set_joystick(int port, std::uint8_t dirs, bool trigger);
  // A pot (0-7): 0-228, 228 for none.
  void set_pot(int pot, std::uint8_t value) { pokey_.set_pot(pot, value); }
  bool input_read = false;  // the keyboard, joysticks, console or pots were read this frame

  // ---- the bus as tools see it ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;
  [[nodiscard]] std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::vector<std::uint8_t>& ram() { return ram_; }
  [[nodiscard]] std::uint8_t antic_read(std::uint16_t address);
  [[nodiscard]] std::uint8_t bus_data() const { return bus_; }

  // ---- the chips ----
  [[nodiscard]] Cpu& cpu() { return cpu_; }
  [[nodiscard]] const Cpu& cpu() const { return cpu_; }
  [[nodiscard]] const devices::Antic& antic() const { return antic_; }
  [[nodiscard]] const devices::Gtia& gtia() const { return gtia_; }
  [[nodiscard]] const devices::Pokey& pokey() const { return pokey_; }
  [[nodiscard]] devices::Pokey& pokey() { return pokey_; }
  [[nodiscard]] const devices::Mc6821& pia() const { return pia_; }
  [[nodiscard]] std::span<const std::int16_t> frame_audio() const { return audio_; }
  void set_nonlinear_audio(bool on) { pokey_.set_nonlinear(on); }

  // ---- the cartridge slot ----
  // A cartridge goes in (or out) with the power off: the machine powers on with it.
  void insert_cartridge(Cartridge cart);
  void eject_cartridge();
  // The slot's contents set without a power cycle (a savestate brings the machine's state with it).
  void set_cartridge(std::optional<Cartridge> cart) {
    cart_ = std::move(cart);
    update_map();
  }
  // The 400/800's BASIC cartridge in the slot (when nothing else is), from the next power-on.
  void set_basic_cartridge(bool in) { config_.basic_on = in; }
  [[nodiscard]] const std::optional<Cartridge>& cartridge() const { return cart_; }

  // ---- the SIO bus: disk drives and the program recorder ----
  [[nodiscard]] SioBus& sio() { return sio_; }
  [[nodiscard]] const SioBus& sio() const { return sio_; }
  [[nodiscard]] bool motor_on() const { return !pia_.ca2(); }
  // The 410/1010: the tape moves while PLAY is down and the PIA's CA2 holds the motor on; its data goes to SIO DATA IN.
  [[nodiscard]] devices::TapeDeck& deck() { return deck_; }
  [[nodiscard]] const devices::TapeDeck& deck() const { return deck_; }
  void tape_press_play();
  void tape_press_stop();
  void tape_start_recording();
  void tape_stop_recording();
  [[nodiscard]] bool tape_play_down() const { return play_down_; }
  [[nodiscard]] bool tape_recording() const { return tape_recording_; }
  [[nodiscard]] bool tape_has_recording() const { return tape_record_count_ != 0 && tape_record_byte_count_ != 0; }
  [[nodiscard]] std::uint16_t tape_record_baud() const { return tape_record_baud_; }
  [[nodiscard]] std::span<const std::uint8_t> tape_record_bytes() const {
    return std::span(tape_record_bytes_.data(), tape_record_byte_count_);
  }
  void tape_record_view(std::vector<TapeRecordView>& out) const;

  // ---- the ROMs, for memory domains ----
  [[nodiscard]] std::vector<std::uint8_t>& os_rom() { return os_; }
  [[nodiscard]] std::vector<std::uint8_t>& basic_rom() { return basic_; }

  // While set, called before each instruction with its address and whether an interrupt was just taken.
  std::function<void(std::uint16_t, bool)> step_hook;
  std::function<void(std::uint16_t, std::uint8_t)> io_write_hook;
  std::function<void(std::uint16_t, bool)> ram_access_hook;

  void sync_state(emu::StateArchive& ar);

private:
  friend struct Link;
  [[nodiscard]] std::int64_t total_cycles() const override { return static_cast<std::int64_t>(cycles_); }
  void update_tape();
  void run_cycle();
  void update_map();
  void update_pia_inputs();
  [[nodiscard]] std::uint8_t io_read(std::uint16_t address);
  void io_write(std::uint16_t address, std::uint8_t value);
  void record_tape_byte(std::uint8_t value);
  [[nodiscard]] std::uint8_t io_peek(std::uint16_t address) const;
  [[nodiscard]] std::uint8_t portb() const;

  Config config_;
  Link link_{this};
  Cpu cpu_;
  devices::Antic antic_;
  devices::Gtia gtia_;
  devices::Pokey pokey_;
  devices::Mc6821 pia_;
  devices::StereoSynth synth_;
  std::vector<std::int16_t> audio_;
  SioBus sio_;
  devices::TapeDeck deck_;
  bool play_down_ = false;
  bool tape_moving_ = false;
  std::optional<Cartridge> cart_;

  std::vector<std::uint8_t> ram_;         // 64K, then the extended banks (16K each)
  std::vector<std::uint8_t> os_;          // the OS ROM, as fitted (10K at $D800, or 16K at $C000)
  std::vector<std::uint8_t> basic_, game_;
  // what the CPU and ANTIC see in each 256-byte page: a pointer into memory (nullptr: I/O or nothing)
  std::array<const std::uint8_t*, 256> read_map_{}, antic_map_{};
  std::array<std::uint8_t*, 256> write_map_{};
  std::array<std::uint8_t, 256> page_kind_{};  // why a page has no pointer: 1 I/O, 2 cartridge window, 0 open bus
  std::uint8_t bus_ = 0xFF;  // the data bus's last value (what an open read returns)
  bool hook_interrupt_ = false;
  int nmi_hold_ = 0;
  bool rdy_armed_ = false;
  int nmi_delay_ = 0;
  bool pokey_irq_ = false;  // WSYNC's held read has been made at or after cycle 105
  bool reset_held_ = false;

  std::uint8_t console_ = 0;
  std::array<std::uint8_t, 4> sticks_{};
  std::array<bool, 4> triggers_{};
  std::uint32_t frame_cycle_ = 0;
  std::uint64_t cycles_ = 0;
  std::int64_t last_frame_cycles_ = 0;

  static constexpr std::size_t kTapeByteLimit = 64 * 1024 - 1;
  static constexpr std::size_t kTapeRecordLimit = 1024;
  static constexpr std::uint64_t kTapeFirstGapMs = 20'000;
  std::array<std::uint8_t, kTapeByteLimit> tape_record_bytes_{};
  std::array<std::uint32_t, kTapeRecordLimit> tape_record_starts_{};
  std::array<std::uint16_t, kTapeRecordLimit> tape_record_gaps_{};
  std::size_t tape_record_byte_count_ = 0;
  std::size_t tape_record_count_ = 0;
  std::uint64_t tape_record_last_cycle_ = 0;
  std::uint16_t tape_record_baud_ = 600;
  bool tape_recording_ = false;
};

}  // namespace vitrine::cores::atari800
