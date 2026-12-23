// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/c64/cartridge.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/cpu/m6502/m6510_port.h"
#include "devices/io/cia6526/cia6526.h"
#include "devices/printer/cbm_serial_printer/cbm_serial_printer.h"
#include "devices/sound/sid/sid.h"
#include "devices/storage/drives/cbm1541/cbm1541.h"
#include "cores/c64/georam.h"
#include "cores/c64/reu.h"
#include "devices/storage/drives/cbm1571/cbm1571.h"
#include "devices/storage/drives/cbm1581/cbm1581.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/video/vic2/vic2.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::c64 {

// The machines (docs/c64.md §2).
enum class Model : std::uint8_t {
  C64Ntsc,       // the NTSC breadbin from 1984: 6567R8, 6526, 6581
  C64NtscEarly,  // the first NTSC C64s: 6567R56A (64 cycles a line)
  C64Pal,        // the PAL breadbin: 6569R3
  C64PalEarly,   // the first PAL C64s: 6569R1
  C64cPal,       // the C64C: 8565, 8521
  C64cNtsc,      // 8562, 8521
  C64Gs,         // the C64GS console (PAL, 1990): a C64C's board with its own KERNAL and no keyboard
  C64PalN,       // the Drean (Argentina, PAL-N): a breadbin with the 6572, its own crystal
  C64Sx,         // the SX-64 (PAL portable, 1984): a breadbin's chips, a 1541 built in, its own KERNAL
  Max,           // the MAX Machine or Ultimax (Japan, NTSC, 1982): a 6566, one CIA, 2K of RAM, and no ROM of its own
};

[[nodiscard]] devices::Vic2Revision vic_revision(Model model);
[[nodiscard]] bool is_pal(Model model);
[[nodiscard]] bool is_c64c(Model model);

struct Config {
  Model model = Model::C64Ntsc;
  std::vector<std::uint8_t> kernal;  // 8K
  std::vector<std::uint8_t> basic;   // 8K
  std::vector<std::uint8_t> chargen; // 4K
  // the SID: its chip and analogue settings (the clock is the machine's, set by the machine)
  devices::Sid::Config sid;
  // a 1541 on the serial bus as device 8: its DOS ROM (16K), or none for no drive
  std::vector<std::uint8_t> drive_rom;
  // or a 1571 there: its DOS ROM (32K)
  std::vector<std::uint8_t> drive1571_rom;
  // or a 1581 there: its DOS ROM (32K)
  std::vector<std::uint8_t> drive1581_rom;
  // VICE's test bench register: a write to $D7FF is a test's result (0 passed, $FF failed) and goes no further
  bool debug_register = false;
  // a printer on the serial bus as device 4 (an MPS-801 or 1525): what is sent to it goes to printed()
  bool printer = false;
  // a RAM Expansion Unit on the expansion port, its size in K (128: a 1700, 256: a 1764, 512: a 1750, and up to
  // 16384), or 0 for none
  int reu_kb = 0;
  // a GeoRAM (or a clone), its size in K (64 to 4096), or 0 for none
  int georam_kb = 0;
  // more SIDs (a stereo SID cartridge or board; 2SID and 3SID tunes): each one's base address, on a 32-byte boundary
  // in $D420-$D7E0 or $DE00-$DFE0 (0: none), and its chip; the first SID answers wherever none of them does
  std::array<std::uint16_t, 2> extra_sid_base{};
  std::array<devices::Sid::Chip, 2> extra_sid_chip{devices::Sid::Chip::Mos6581, devices::Sid::Chip::Mos6581};
};

class Machine;

// The 6510's bus: the machine, called directly.
struct Link {
  Machine* m = nullptr;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};
using Cpu = devices::M6502<Link>;

// The C64's board: the 6510 (a 6502 with its I/O port), the PLA's banking, 64K of RAM, the colour RAM,
// the VIC-II, two CIAs, the SID and the ROMs. Each cycle the CIAs tick, the VIC-II takes Phi1 (and Phi2 when its
// BA has been low three cycles), then the CPU takes Phi2 (stopped by RDY on a read while BA is low).
class Machine final : devices::TapeHost {
public:
  explicit Machine(Config config);

  // Power on: RAM to its pattern, every chip reset.
  void power_on();
  // RESET (the line the cartridge port and a reset button pull): the CPU, the CIAs, the VIC's
  // registers stay (the VIC has no reset pin).
  void reset();
  // Runs to the end of the VIC's frame (its start of vertical blanking).
  void execute_frame();
  [[nodiscard]] std::int64_t last_frame_cycles() const { return last_frame_cycles_; }
  [[nodiscard]] std::uint64_t cycles() const { return cycles_; }

  // ---- input ----
  void clear_keys() { matrix_.fill(0); }
  void set_key(int column, int row, bool down);
  void set_shift_lock(bool on) { shift_lock_ = on; }
  void set_restore(bool down) { restore_ = down; }
  // A freezer cartridge's Freeze button (nothing without one).
  void press_freeze() {
    if (cart_) {
      cart_->press_freeze();
    }
  }
  // joysticks: bits 0-4 up, down, left, right, fire (1 = pressed); port 1 on CIA1's port B, port 2 on A
  void set_joystick(int port, std::uint8_t bits) { joystick_[static_cast<std::size_t>(port & 1)] = bits; }
  // paddles: a port's two pots (POTX, POTY) as the SID counts them, 0-255; $FF with none plugged in. The SID reads
  // the port CIA1's PA6 (port 1) or PA7 (port 2) selects, through the 4066 switch, once every 512 cycles.
  void set_paddles(int port, std::uint8_t x, std::uint8_t y);
  bool input_read = false;  // the keyboard or joysticks were read this frame

  // ---- the bus as tools see it ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;
  [[nodiscard]] std::uint8_t read(std::uint16_t address);
  [[nodiscard]] std::uint8_t bus_read(std::uint16_t address);  // the access itself (a CPU's, or DMA's)
  void write(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::vector<std::uint8_t>& ram() { return ram_; }

  // ---- the chips ----
  [[nodiscard]] const Config& config() const { return config_; }
  [[nodiscard]] const devices::Vic2& vic() const { return vic_; }
  [[nodiscard]] Cpu& cpu() { return cpu_; }
  [[nodiscard]] const Cpu& cpu() const { return cpu_; }
  // While set, called before each instruction with its address, and whether an interrupt was just taken (this
  // is its handler's first instruction): for traces and breakpoints. Not part of the state; it must not change
  // the machine.
  std::function<void(std::uint16_t, bool)> step_hook;
  // For tools (the jukebox's SID ripper): each write to the I/O area ($D000-$DFFF), its address and value, before it
  // takes effect. Not state; it must not change the machine.
  std::function<void(std::uint16_t, std::uint8_t)> io_write_hook;
  // ... and each CPU or DMA read or write that reaches RAM (not ROM or I/O), its address and whether it wrote.
  std::function<void(std::uint16_t, bool)> ram_access_hook;
  [[nodiscard]] std::uint32_t cpu_hz() const;
  [[nodiscard]] int mains_hz() const { return is_pal(config_.model) ? 50 : 60; }

  // ---- the datasette ----
  // The deck: its read line to CIA1's FLAG (a falling edge each pulse), its keys to the 6510 port's
  // cassette sense (bit 4, low while PLAY is down), its motor from the port's bit 5 (on while it is 0). The
  // tape moves while PLAY is down and the motor runs. The tape itself is media (not in the state).
  devices::TapeDeck deck;
  void tape_press_play();
  // RECORD (with PLAY, as the datasette's keys go down together): the KERNAL's SAVE sees the sense line, and
  // what the 6510's port bit 3 writes goes onto the tape (decision 20) until STOP.
  void tape_press_record();
  void tape_press_stop();
  [[nodiscard]] bool tape_play_down() const { return play_down_; }
  [[nodiscard]] bool tape_motor() const { return motor_on_; }

  // ---- the serial bus: a 1541 as device 8 ----
  // Run in lockstep: the drive's 1 MHz against the machine's clock, by whole cycles. The bus lines are CIA2's
  // PA3-5 (ATN, CLK, DATA out, through inverters: a 1 pulls the line low) and PA6-7 (CLK, DATA in: the line).
  [[nodiscard]] devices::Cbm1541* drive() { return drive_.get(); }
  [[nodiscard]] const devices::Cbm1541* drive() const { return drive_.get(); }
  // The printer (device 4), if fitted: the bytes it took this frame (output only, cleared as a frame starts).
  [[nodiscard]] bool has_printer() const { return printer_ != nullptr; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const {
    return printer_ ? std::span<const std::uint8_t>(printer_->printed()) : std::span<const std::uint8_t>();
  }
  // ---- the expansion port's DMA (the REU): the bus as the CPU sees it, without the CPU's own port at $00/$01 ----
  // `ba_low`: the VIC-II has BA low, when the PLA's I/O read term (which includes BA) is off and $D000-$DFFF reads
  // the RAM beneath (an REU read in BA's first cycle: VICE's reutiming2 references, from a real C64)
  [[nodiscard]] std::uint8_t dma_read(std::uint16_t a, bool ba_low = false);
  [[nodiscard]] std::uint8_t dma_peek(std::uint16_t a) const { return a < 2 ? ram_[a] : peek(a); }
  void dma_write(std::uint16_t a, std::uint8_t v);
  [[nodiscard]] Reu* reu() { return reu_.get(); }
  [[nodiscard]] GeoRam* georam() { return georam_.get(); }

  [[nodiscard]] devices::Cbm1571* drive1571() { return drive1571_.get(); }
  [[nodiscard]] const devices::Cbm1571* drive1571() const { return drive1571_.get(); }
  [[nodiscard]] devices::Cbm1581* drive1581() { return drive1581_.get(); }
  [[nodiscard]] const devices::Cbm1581* drive1581() const { return drive1581_.get(); }

  // ---- the expansion port ----
  // A cartridge goes in (or out) with the power off: the machine powers on with it.
  void insert_cartridge(Cartridge cart);
  void eject_cartridge();
  [[nodiscard]] const std::optional<Cartridge>& cartridge() const { return cart_; }

  // ---- the test bench register ($D7FF, when configured): [0] 1 once written, [1] the value ----
  [[nodiscard]] std::span<std::uint8_t> debug_register() { return debug_; }

  // ---- sound ----
  // The SID's registers as last written ($D400-$D41C; the chip's are write-only), for a player's display.
  [[nodiscard]] const std::array<std::uint8_t, 32>& sid_registers() const { return sid_regs_; }
  // The SID's samples made in the last frame (mono, at the SID's sample rate).
  // ... and an extra SID's (0 or 1, as Config's), the same number of samples; empty if it has none
  [[nodiscard]] std::span<const std::int16_t> frame_audio_extra(int i) const {
    if (!extra_sids_[static_cast<std::size_t>(i) & 1]) {
      return {};
    }
    return {extra_audio_[static_cast<std::size_t>(i) & 1].data(), static_cast<std::size_t>(sid_samples_)};
  }
  [[nodiscard]] const std::array<std::uint8_t, 32>& extra_sid_registers(int i) const {
    return extra_regs_[static_cast<std::size_t>(i) & 1];
  }
  [[nodiscard]] std::span<const std::int16_t> frame_audio() const {
    return {sid_audio_.data(), static_cast<std::size_t>(sid_samples_)};
  }

  void sync_state(emu::StateArchive& ar);

private:
  // What the CPU sees in each 4K page.
  enum class Source : std::uint8_t { Ram, Basic, Kernal, CharRom, Io, RomL, RomH, Open, MaxRam };
  [[nodiscard]] bool is_max() const { return config_.model == Model::Max; }
  // The MAX Machine's RAM: its own 2K at $0000, and a cartridge's at $0800 when it has some.
  static constexpr std::uint16_t kMaxRamEnd = 0x0800;
  static constexpr std::uint16_t kMaxIoEnd = 0xDD00;  // it has no second CIA, and no I/O lines on its cartridge port
  [[nodiscard]] bool max_ram_at(std::uint16_t a) const { return a < kMaxRamEnd || (cart_ && cart_->max_ram()); }
  void update_banking();
  void cartridge_changed();
  void update_cia1_inputs();
  void update_vic_bank(bool ddr);
  [[nodiscard]] std::uint8_t io_read(std::uint16_t address);
  void io_write(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t io_peek(std::uint16_t address) const;
  // ---- TapeHost ----
  [[nodiscard]] std::int64_t total_cycles() const override { return static_cast<std::int64_t>(cycles_); }
  // The motor and the keys: start or stop the tape as they say.
  void update_tape();
  void tape_edge();

  // The SID is clocked when touched, and at the frame's end: up to (not including) cycle `to`.
  void clock_sid(std::uint64_t to);

  Config config_;
  Link link_{this};
  Cpu cpu_;
  bool hook_interrupt_ = false;  // for step_hook (not state)
  devices::M6510Port port_;
  devices::Vic2 vic_;
  devices::Cia6526 cia1_, cia2_;
  std::unique_ptr<devices::Sid> sid_;
  std::array<std::unique_ptr<devices::Sid>, 2> extra_sids_;
  std::array<std::vector<std::int16_t>, 2> extra_audio_;
  std::array<std::array<std::uint8_t, 32>, 2> extra_regs_{};
  // the extra SID whose 32 bytes `a` is in, or -1
  [[nodiscard]] int extra_sid_at(std::uint16_t a) const {
    for (int i = 0; i < 2; ++i) {
      if (extra_sids_[static_cast<std::size_t>(i)] &&
          (a & 0xFFE0) == config_.extra_sid_base[static_cast<std::size_t>(i)]) {
        return i;
      }
    }
    return -1;
  }
  std::unique_ptr<devices::Cbm1541> drive_;
  std::unique_ptr<devices::CbmSerialPrinter> printer_;
  std::uint64_t drive_acc_ = 0;  // 1 MHz against the machine's clock
  // CIA2's port A as the serial bus sees it: a write reaches the pins (and the drive) a cycle after it
  std::uint8_t iec_port_ = 0x3F;
  std::unique_ptr<devices::Cbm1571> drive1571_;
  std::unique_ptr<Reu> reu_;
  std::unique_ptr<GeoRam> georam_;
  bool dma_cycle_ = false;  // the REU has the bus this cycle  // (the 1571, clocked at 2 MHz the same way)
  std::unique_ptr<devices::Cbm1581> drive1581_;  // (the 1581, at 2 MHz on the same accumulator's terms)
  std::array<std::uint8_t, 2> debug_{};
  std::array<std::uint8_t, 32> sid_regs_{};
  std::optional<Cartridge> cart_;
  bool irq_line_ = false, nmi_line_ = false;  // the interrupt lines as they stood a cycle ago
  void serial_bus();
  std::uint64_t sid_cycles_ = 0;        // the cycles the SID has run
  std::vector<std::int16_t> sid_audio_;  // the frame's samples (sized once: no allocation in a frame)
  int sid_samples_ = 0;
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, 1024> color_ram_{};
  std::array<Source, 16> map_{};
  std::uint8_t cpu_data_ = 0;  // the CPU's data bus (what the VIC takes as colour before AEC is its)

  std::array<std::uint8_t, 8> matrix_{};  // per column, the rows of the keys held
  bool shift_lock_ = false;
  bool restore_ = false;
  std::array<std::uint8_t, 2> joystick_{};
  std::array<std::array<std::uint8_t, 2>, 2> paddles_{{{0xFF, 0xFF}, {0xFF, 0xFF}}};
  // the SID's POT measurement: 512-cycle rounds from cycle 0, 256 cycles discharging and 256 counting; the count
  // (what the selected pots give as counting starts) is latched into POTX/POTY as the round ends
  void pot_advance(std::uint64_t now);
  [[nodiscard]] std::array<std::uint8_t, 2> pot_selected() const;
  std::array<std::uint8_t, 2> pot_latch_{0xFF, 0xFF};    // POTX, POTY as read
  std::array<std::uint8_t, 2> pot_pending_{0xFF, 0xFF};  // the count under way
  std::uint64_t pot_time_ = 0;                           // the cycle the measurement has run to

  bool play_down_ = false;
  bool motor_on_ = false;     // the motor running (the tape moves while PLAY is down)
  bool motor_line_ = false;   // the port's motor line (bit 5 low): the motor follows it kMotorDelay cycles on
  std::uint64_t motor_due_ = ~0ULL;  // when it does (~0: no change pending)
  // The datasette's motor runs up and down: the tape starts moving, or stops, this many cycles after the port's
  // line says so (VICE's MOTOR_DELAY, about 32 ms). A loader that stops the motor between blocks sees the tape run
  // on a little.
  static constexpr std::uint64_t kMotorDelay = 32000;
  void move_tape();  // start or stop the tape as PLAY and the motor say
  bool tape_level_ = true;
  std::uint64_t next_tape_edge_ = 0;  // when the read line next changes (while the tape moves)

  std::uint64_t cycles_ = 0;
  std::uint32_t tod_acc_ = 0;  // the mains, against the CPU's clock
  std::int64_t last_frame_cycles_ = 0;
};

} // namespace vitrine::cores::c64
