// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/cpu/m6502/m6502.h"
#include "devices/io/mos6551/mos6551.h"
#include "devices/printer/cbm_serial_printer/cbm_serial_printer.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/drives/cbm1541/cbm1541.h"
#include "devices/storage/drives/cbm1551/cbm1551.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/video/ted7360/ted7360.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::cores::c16 {

// The machines (docs/c16.md §2).
enum class Model : std::uint8_t {
  C16,        // the C16 (PAL): 16K
  C16Ntsc,    // the C16 (NTSC)
  C116,       // the C116 (PAL): the C16's board in a small case with rubber keys
  C16_64K,    // a C16 with a 64K expansion (PAL)
  Plus4,      // the Plus/4 (PAL): 64K, the 3-plus-1 software, the 6551 ACIA, the 6529 user port
  Plus4Ntsc,  // the Plus/4 (NTSC)
  C232,       // the C232 (NTSC prototype): 32K, the Plus/4's ROMs
};

[[nodiscard]] bool is_ntsc(Model model);
[[nodiscard]] int ram_kb(Model model);
[[nodiscard]] bool is_plus4(Model model);  // the Plus/4's board (ACIA, user port, function ROMs)

struct Config {
  Model model = Model::C16;
  int ram_kb = 16;                     // 16, 32 or 64
  std::vector<std::uint8_t> basic;     // 16K at $8000 (bank 0)
  std::vector<std::uint8_t> kernal;    // 16K at $C000 (bank 0)
  std::vector<std::uint8_t> function_lo, function_hi;  // the 3-plus-1 ROMs (bank 1), or empty
  std::vector<std::uint8_t> cart_lo, cart_hi;          // a cartridge's C1 ROMs (bank 2), or empty
  std::vector<std::uint8_t> cart2_lo, cart2_hi;        // the C2 sockets (bank 3), or empty
  std::vector<std::uint8_t> drive_rom;  // a 1541's DOS (16K) for device 8 on the serial bus, or empty
  std::vector<std::uint8_t> drive1551_rom;  // or a 1551's (16K) for device 8 on the parallel cable (TCBM)
  bool accelerate_loaders = true;
  // VICE's test bench register: a write to $FDCF is a test's result (0 passed, $FF failed)
  bool debug_register = false;
  // a printer on the serial bus as device 4 (an MPS-801 or 803): what is sent to it goes to printed()
  bool printer = false;
};

class Machine;

// The 7501's bus: the machine, called directly.
struct Link {
  Machine* m = nullptr;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};
using Cpu = devices::M6502<Link>;

// The TED's bus: the machine, called directly.
struct TedBus {
  Machine* m = nullptr;
  void ted_half(bool odd);
  void cpu_cycle(bool rdy_low);
  std::uint8_t ted_fetch(std::uint16_t address, devices::TedFetch kind);
  void ted_irq(bool level);
  void ted_sound(int level);
};
using Ted = devices::Ted7360<TedBus>;

// The C16/Plus/4 board: the 7501 (a 6502 with its I/O port at $00/$01), the TED (video, sound, timers, the
// keyboard latch and the clock), 16K, 32K or 64K of RAM, the ROMs in four banks of two (BASIC and the KERNAL, the
// 3-plus-1, the two cartridge sockets) chosen at $FDD0-$FDDF and mapped in by $FF3E/$FF3F, the 6529 keyboard
// latch ($FD30), the datasette on the CPU's port and the serial bus.
class Machine final : devices::TapeHost {
public:
  explicit Machine(Config config);

  void power_on();
  // The reset button: the CPU's RESET, the ROMs mapped back in (bank 0), the drive's RESET.
  void reset();
  // Runs to the television's frame end (the line after the TED's vertical sync).
  void execute_frame();
  [[nodiscard]] std::int64_t last_frame_cycles() const { return last_frame_cycles_; }
  [[nodiscard]] std::uint64_t cycles() const { return half_cycles_; }  // TED double-clock cycles

  // ---- input ----
  void clear_keys();
  void set_shift_lock(bool on) { shift_lock_ = on; }
  void set_key(int row, int bit, bool down);  // the matrix (row: $FD30's line, bit: $FF08's)
  void set_joystick(int port, std::uint8_t bits);  // bits 0-4 up, down, left, right, fire (1 = pressed)
  bool input_read = false;  // the keyboard latch was written this frame

  // ---- the bus as tools see it ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;
  [[nodiscard]] std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  void poke_ram(std::uint16_t address, std::uint8_t value) { ram_[address & ram_mask_] = value; }
  [[nodiscard]] std::vector<std::uint8_t>& ram() { return ram_; }
  [[nodiscard]] std::uint16_t ram_mask() const { return ram_mask_; }

  [[nodiscard]] const Config& config() const { return config_; }
  [[nodiscard]] Cpu& cpu() { return cpu_; }
  [[nodiscard]] const Cpu& cpu() const { return cpu_; }
  [[nodiscard]] const Ted& ted() const { return ted_; }
  [[nodiscard]] bool rom_selected() const { return ted_.rom_selected(); }
  [[nodiscard]] int rom_bank_lo() const { return rom_lo_; }
  [[nodiscard]] int rom_bank_hi() const { return rom_hi_; }
  [[nodiscard]] std::uint8_t port_ddr() const { return port_ddr_; }
  [[nodiscard]] std::uint8_t port_data() const { return port_data_; }

  // Called before each instruction with its address and whether an interrupt was just taken. Not state.
  std::function<void(std::uint16_t, bool)> step_hook;
  // Each I/O write ($FD00-$FF3F), its address and value. Not state.
  std::function<void(std::uint16_t, std::uint8_t)> io_write_hook;
  // Each CPU data read or write (not opcode fetches) that reaches RAM, its address and whether it wrote.
  std::function<void(std::uint16_t, bool)> ram_access_hook;

  // The crystal (PAL 17.734475 MHz, NTSC 14.31818 MHz), and the double clock it gives as the TED runs now.
  [[nodiscard]] std::uint32_t crystal_hz() const;
  [[nodiscard]] double double_clock_hz() const;

  // ---- the datasette ----
  // Its read line to the 7501's port bit 4 (the level), its motor from bit 3 (on while 0), its keys' sense to the
  // 6529's bit 2 at $FD10 (low while PLAY is down), the write line from bit 1.
  devices::TapeDeck deck;
  void tape_press_play();
  void tape_press_record();
  void tape_press_stop();
  [[nodiscard]] bool tape_play_down() const { return play_down_; }
  [[nodiscard]] bool tape_motor() const { return motor_on_; }

  // ---- the serial bus: a 1541 as device 8 ----
  [[nodiscard]] devices::Cbm1541* drive() { return drive_.get(); }
  [[nodiscard]] const devices::Cbm1541* drive() const { return drive_.get(); }
  [[nodiscard]] devices::Cbm1551* drive1551() { return drive1551_.get(); }
  [[nodiscard]] const devices::Cbm1551* drive1551() const { return drive1551_.get(); }
  [[nodiscard]] bool has_printer() const { return printer_ != nullptr; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const {
    return printer_ ? std::span<const std::uint8_t>(printer_->printed()) : std::span<const std::uint8_t>();
  }

  // ---- sound ----
  void set_volume(int percent) { volume_ = percent; }
  [[nodiscard]] std::span<const std::int16_t> frame_audio() const { return audio_; }

  // ---- loader acceleration (the KERNAL's tape routines) ----
  [[nodiscard]] std::uint64_t accelerated_waves() const { return accelerated_waves_; }

  // ---- the test bench register ($FDCF, when configured): [0] 1 once written, [1] the value ----
  [[nodiscard]] std::span<std::uint8_t> debug_register() { return debug_; }

  void sync_state(emu::StateArchive& ar);

private:
  friend struct Link;
  friend struct TedBus;

  [[nodiscard]] std::uint8_t bus_read(std::uint16_t a);
  [[nodiscard]] std::uint8_t io_read(std::uint16_t a);
  [[nodiscard]] std::uint8_t io_peek(std::uint16_t a) const;
  void io_write(std::uint16_t a, std::uint8_t v);
  [[nodiscard]] const std::uint8_t* rom_page(std::uint16_t a) const;  // the ROM at a (>= $8000), or null (empty)
  [[nodiscard]] std::uint8_t port_read() const;
  void port_changed();

  // ---- TedBus ----
  void half_cycle(bool odd);
  void cpu_cycle(bool rdy_low);
  [[nodiscard]] std::uint8_t ted_fetch(std::uint16_t a, devices::TedFetch kind);
  void sound(int level);

  // ---- TapeHost ----
  [[nodiscard]] std::int64_t total_cycles() const override { return static_cast<std::int64_t>(half_cycles_); }
  void update_tape();
  void move_tape();
  void tape_edge();
  void serial_bus();
  bool accelerate();  // a KERNAL tape routine at the PC, run at once (true: it was)

  Config config_;
  Link link_{this};
  TedBus ted_bus_{this};
  Cpu cpu_;
  Ted ted_;
  std::vector<std::uint8_t> ram_;
  std::uint16_t ram_mask_ = 0x3FFF;
  // the ROM banks: [bank][0 lo, 1 hi], each 16K or empty
  std::array<std::array<const std::vector<std::uint8_t>*, 2>, 4> roms_{};
  int rom_lo_ = 0, rom_hi_ = 0;

  // the 7501's port
  std::uint8_t port_ddr_ = 0, port_data_ = 0;
  bool atn_out_ = false, clk_out_ = false, data_out_ = false;  // the serial lines the port pulls
  bool clk_line_ = true, data_line_ = true;                     // the lines (true: high)
  std::uint8_t user_port_ = 0xFF;
  devices::Mos6551 acia_;
  std::array<std::uint8_t, 2> debug_{};  // the Plus/4's (nothing on its port)

  bool held_ = false;      // this CPU cycle repeats a read RDY holds: no side effects
  bool rdy_next_ = false;  // RDY for the CPU's next cycle
  bool hook_interrupt_ = false;
  bool irq_ = false;

  std::array<std::uint8_t, 8> matrix_{};  // per row, the keys held (1 = down)
  std::array<std::uint8_t, 2> joystick_{};
  bool shift_lock_ = false;

  std::unique_ptr<devices::Cbm1541> drive_;
  std::unique_ptr<devices::Cbm1551> drive1551_;
  std::unique_ptr<devices::CbmSerialPrinter> printer_;
  std::uint64_t drive_acc_ = 0;

  bool play_down_ = false;
  bool motor_on_ = false;
  bool tape_level_ = true;
  std::uint64_t next_tape_edge_ = ~0ULL;
  std::uint64_t accelerated_waves_ = 0;

  devices::StereoSynth synth_;
  std::span<const std::int16_t> audio_;
  int sound_level_ = 0;
  int volume_ = 75;
  double synth_clock_ = 0;

  std::uint64_t half_cycles_ = 0;
  std::uint64_t frame_start_ = 0;
  std::int64_t last_frame_cycles_ = 0;
};

} // namespace vitrine::cores::c16
