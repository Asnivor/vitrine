// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/vic20/cartridge.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/io/via6522/via6522.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/drives/cbm1541/cbm1541.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/video/vic6560/vic6560.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::vic20 {

// The machines (docs/vic20.md §2).
enum class Model : std::uint8_t {
  VicNtsc,  // the VIC-20 (NTSC, 1981): the 6560 at 14.31818 MHz / 14
  VicPal,   // the VIC-20 (PAL, the VC-20 in Germany): the 6561 at 4.433619 MHz / 4
  Vic1001,  // the VIC-1001 (Japan, 1980): NTSC, its own KERNAL and a katakana character set
};

[[nodiscard]] bool is_pal(Model model);

// The memory on the expansion port (docs/vic20.md §2.3): RAM in RAM1-3 ($0400-$0FFF, 3K) and in the 8K blocks.
struct Memory {
  bool ram123 = false;           // 3K at $0400
  std::array<bool, 4> blk{};     // 8K at $2000, $4000, $6000 (BLK1-3); [3] BLK5 at $A000
};

struct Config {
  Model model = Model::VicNtsc;
  std::vector<std::uint8_t> kernal;   // 8K
  std::vector<std::uint8_t> basic;    // 8K
  std::vector<std::uint8_t> chargen;  // 4K
  Memory memory;
  // a ROM at $A000 that comes with the memory (the Super Expander's 4K), or empty
  std::vector<std::uint8_t> expansion_rom;
  // a 1541 on the serial bus as device 8: its DOS ROM (16K), or empty for none
  std::vector<std::uint8_t> drive_rom;
  bool accelerate_loaders = true;  // the KERNAL's tape loading sped up (docs/vic20.md §6.1)
  // VICE's test bench register: a program's write to $910F is its result (0 passed, $FF failed)
  bool debug_register = false;
};

class Machine;

struct Link {
  Machine* m = nullptr;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};
using Cpu = devices::M6502<Link>;

// The VIC-20's board: the 6502, 5K of RAM (1K at $0000, 4K at $1000), the colour RAM's 1K nibbles, the VIC
// (6560/6561), two 6522 VIAs, the BASIC, KERNAL and character ROMs, and what the expansion port holds (RAM, a
// cartridge). Each cycle the VIC takes Phi1 (a fetch, four pixels), then the VIAs and the CPU Phi2.
//
// VIA1 ($9110, its IRQ the NMI): PA0 serial CLK in, PA1 DATA in, PA2-PA4 joystick up, down, left, PA5 fire (and
// the VIC's light pen), PA6 the datasette's sense, PA7 serial ATN out; CA1 RESTORE; CA2 the datasette's motor;
// port B the user port. VIA2 ($9120, the IRQ): port B the keyboard's columns (PB3 also the datasette's write, PB7
// joystick right), port A its rows; CA1 the datasette's read; CA2 serial CLK out, CB2 DATA out, CB1 SRQ in.
class Machine final : devices::TapeHost {
public:
  explicit Machine(Config config);

  void power_on();
  // The RESET line (the VIC-20 had no button: power cycling, or a button added to the port's reset line): the CPU
  // and the VIAs, the drive's.
  void reset();
  // Runs to the end of the VIC's frame.
  void execute_frame();
  [[nodiscard]] std::int64_t last_frame_cycles() const { return last_frame_cycles_; }
  [[nodiscard]] std::uint64_t cycles() const { return cycles_; }
  // the cycles since the power came on (or the RESET line was let go)
  [[nodiscard]] std::uint64_t cycles_since_reset() const { return cycles_ - reset_cycle_; }
  [[nodiscard]] std::uint32_t cpu_hz() const;

  // ---- input ----
  void clear_keys() { matrix_.fill(0); }
  void set_key(int column, int row, bool down);
  void set_shift_lock(bool on) { shift_lock_ = on; }
  void set_restore(bool down) { restore_ = down; }
  // the joystick: bits 0-4 up, down, left, right, fire (1 = pressed)
  void set_joystick(std::uint8_t bits) { joystick_ = bits; }
  // the paddles (0-255 as the VIC counts them; 255 with none plugged in); their buttons are the joystick's left
  // and right lines
  void set_paddles(std::uint8_t x, std::uint8_t y) { vic_.set_pots(x, y); }
  // a light pen: held to the screen at (x, y) in the frame's pixels, or none (its trigger is the fire line)
  void set_light_pen(std::optional<std::pair<int, int>> at) { pen_ = at; }
  bool input_read = false;  // the keyboard or joystick was read this frame

  // ---- the bus as tools see it ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;
  [[nodiscard]] std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  void poke(std::uint16_t address, std::uint8_t value);  // RAM only, for tools (no side effects)
  // The whole address space's RAM: 64K, as the CPU sees it where there is RAM ($0000-$03FF, $1000-$1FFF and the
  // expansion's); the colour RAM's nibbles are at $9400-$97FF.
  [[nodiscard]] std::vector<std::uint8_t>& ram() { return ram_; }
  [[nodiscard]] std::span<std::uint8_t> colour_ram() { return colour_ram_; }
  [[nodiscard]] bool is_ram(std::uint16_t address) const;

  // ---- the chips ----
  [[nodiscard]] const Config& config() const { return config_; }
  [[nodiscard]] const devices::Vic6560& vic() const { return vic_; }
  [[nodiscard]] Cpu& cpu() { return cpu_; }
  [[nodiscard]] const Cpu& cpu() const { return cpu_; }
  [[nodiscard]] const devices::Via6522& via1() const { return via1_; }
  [[nodiscard]] const devices::Via6522& via2() const { return via2_; }
  // While set, called before each instruction with its address, and whether an interrupt was just taken. Not
  // state; it must not change the machine.
  std::function<void(std::uint16_t, bool)> step_hook;
  // ... each write to the I/O area ($9000-$9FFF), before it takes effect
  std::function<void(std::uint16_t, std::uint8_t)> io_write_hook;
  // ... each CPU data read or write that reaches RAM (not opcode fetches)
  std::function<void(std::uint16_t, bool)> ram_access_hook;

  // ---- the test bench register ($910F, when configured): [0] 1 once written, [1] the value ----
  [[nodiscard]] std::span<std::uint8_t> debug_register() { return debug_; }

  // ---- sound: the VIC's voices, band-limited ----
  [[nodiscard]] std::span<const std::int16_t> frame_audio() const { return audio_; }

  // ---- the datasette ----
  // Its read line to VIA2's CA1 (a falling edge each pulse), its keys to VIA1's PA6 (low while PLAY is down), its
  // motor from VIA1's CA2 (on while low), its write from VIA2's PB3.
  devices::TapeDeck deck;
  void tape_press_play();
  void tape_press_record();
  void tape_press_stop();
  [[nodiscard]] bool tape_play_down() const { return play_down_; }
  [[nodiscard]] bool tape_motor() const { return motor_on_; }
  // the cycles of the KERNAL's waiting for the tape that acceleration has cut, since the machine was made
  [[nodiscard]] std::uint64_t accelerated_cycles() const { return accel_skipped_; }

  // ---- the serial bus: a 1541 as device 8 ----
  [[nodiscard]] devices::Cbm1541* drive() { return drive_.get(); }
  [[nodiscard]] const devices::Cbm1541* drive() const { return drive_.get(); }

  // ---- the expansion port ----
  void insert_cartridge(Cartridge cart);
  void eject_cartridge();
  [[nodiscard]] const std::optional<Cartridge>& cartridge() const { return cart_; }
  [[nodiscard]] std::optional<Cartridge>& cartridge() { return cart_; }

  void sync_state(emu::StateArchive& ar);

private:
  // What the CPU sees in each 1K page.
  // (CartBus: a cartridge that answers through its read() and write(), CartType other than plain ROM)
  enum class Source : std::uint8_t { Ram, Open, CharRom, Io0, Colour, Io2, Io3, Basic, Kernal, Cart, ExpRom, CartBus };
  void update_map();
  void bus_map();
  [[nodiscard]] std::uint8_t io0_read(std::uint16_t a);
  [[nodiscard]] std::uint8_t io0_peek(std::uint16_t a) const;
  void io0_write(std::uint16_t a, std::uint8_t v);
  // the VIAs' pins from the keyboard, joystick, tape and serial bus
  void via_pins();
  // ... on these two (the real ones, or copies looked ahead with), the tape's read line at `tape_level`
  void via_pins(devices::Via6522& via1, devices::Via6522& via2, bool tape_level) const;
  void serial_bus();
  // a reset the cartridge asked for, between cycles
  void cartridge_reset();
  // ---- TapeHost ----
  [[nodiscard]] std::int64_t total_cycles() const override { return static_cast<std::int64_t>(cycles_); }
  void update_tape();
  void move_tape();
  void tape_edge();
  // ---- loader acceleration (docs/vic20.md §6.1) ----
  void accelerate_tape(std::uint16_t pc);
  std::uint16_t loop_pc_ = 0;        // the KERNAL's tape wait loop, found by its bytes (0: none)
  std::uint64_t accel_last_ = 0;     // the cycle the loop last began
  int accel_period_ = 0;             // its last turn's length
  std::array<std::uint8_t, 2> accel_known_{};  // a turn's length once seen twice in a row (VIA2's T1 flag clear, set)
  std::uint64_t accel_skipped_ = 0;  // cycles of waiting skipped (for tests; not state)

  Config config_;
  Link link_{this};
  Cpu cpu_;
  devices::Vic6560 vic_;
  devices::Via6522 via1_, via2_;
  devices::StereoSynth synth_;
  std::span<const std::int16_t> audio_;
  std::unique_ptr<devices::Cbm1541> drive_;
  std::uint64_t drive_acc_ = 0;
  std::uint8_t iec_in_ = 3;  // the serial bus's CLK (bit 0) and DATA (bit 1) lines as they stand (1: released)
  std::optional<Cartridge> cart_;

  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, 0x400> colour_ram_{};
  std::array<Source, 64> map_{};
  std::uint8_t cpu_data_ = 0;  // what the CPU's bus last carried (open reads off the V-bus)
  std::array<std::uint8_t, 2> debug_{};
  bool hook_interrupt_ = false;
  bool irq_ = false, nmi_ = false;

  std::array<std::uint8_t, 8> matrix_{};  // per column (PB bit), the rows (PA bits) of the keys held
  bool shift_lock_ = false, restore_ = false;
  std::uint8_t joystick_ = 0;
  std::optional<std::pair<int, int>> pen_;

  bool play_down_ = false, motor_on_ = false, motor_line_ = false;
  std::uint64_t motor_due_ = ~0ULL;
  static constexpr std::uint64_t kMotorDelay = 32000;  // the datasette's motor's run-up and run-down (VICE's)
  bool tape_level_ = true;
  std::uint64_t next_tape_edge_ = 0;

  std::uint64_t cycles_ = 0, reset_cycle_ = 0;
  std::int64_t last_frame_cycles_ = 0;
};

} // namespace vitrine::cores::vic20
