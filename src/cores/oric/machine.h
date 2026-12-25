// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/oric/ula.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/io/mos6551/mos6551.h"
#include "devices/io/via6522/via6522.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "emu/services.h"
#include "emu/state_archive.h"
#include "emu/types.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::cores::oric {

// The models, in the settings' order.
enum class Model : int { Atmos, Oric1, Oric1_16K, Pravetz8D, Telestrat };

// What is on the expansion port: a disk interface (its EPROM paging over the ROM, its controller in page 3). The
// Telestrat's is built in: the Microdisc's controller and register without its EPROM and paging.
enum class DiskInterface : int { None, Microdisc, Jasmin, BuiltIn };

// A joystick interface: IJK's (on the printer port, read with the strobe low) or the PASE/Altai one (port A's
// bits 6 and 7 select a stick).
enum class Joystick : int { None, Ijk, Pase };

// What a machine is built with: fixed for its life (the sync settings, resolved).
struct Config {
  Model model = Model::Atmos;
  std::vector<std::uint8_t> rom; // BASIC, 16K (the Telestrat's Telemon, its bank 7)
  // The Telestrat's other banks at C000-FFFF: 0 is RAM, 1 to 6 the two cartridge ports' (empty: nothing there).
  std::array<std::vector<std::uint8_t>, 7> cartridge_banks;
  DiskInterface disk = DiskInterface::None;
  std::vector<std::uint8_t> disk_rom; // the Microdisc's 8K EPROM or the Jasmin's 2K
  Joystick joystick = Joystick::None;
  bool auto_tape = true;    // the deck follows the cassette motor relay (PB6)
  bool printer = false;     // a printer on the printer port
  bool vsync_cable = false; // the ULA's VSYNC wired to the tape input (CB1), as the demos' "VSync hack"
  bool accelerate_loaders = true;
  // The Microdisc with drive A empty at power-on starts BASIC (its EPROM paged out) rather than waiting at "insert
  // system disc", so a tape loads with the interface fitted; a disk then put in drive A powers the machine on again
  // to boot it (booted_basic_without_disk).
  bool basic_without_disk = false;
};

class Machine;

// The 6502's bus: the machine, called directly.
struct Link {
  Machine* m = nullptr;
  std::uint8_t read(std::uint16_t a);
  void write(std::uint16_t a, std::uint8_t v);
};
using Cpu = devices::M6502<Link>;

class Machine final : devices::TapeHost {
public:
  static constexpr int kCpuHz = 1'000'000;

  explicit Machine(Config config);
  ~Machine() override = default;
  Machine(const Machine&) = delete;
  Machine& operator=(const Machine&) = delete;

  [[nodiscard]] const Config& config() const { return config_; }
  [[nodiscard]] Model model() const { return config_.model; }
  [[nodiscard]] std::uint64_t cycles() const { return cycles_; }

  // ---- running ----
  // One field of the ULA (19,968 cycles at 50 Hz, 16,896 at 60).
  void execute_frame(bool render);
  [[nodiscard]] int last_frame_cycles() const { return last_frame_cycles_; }
  std::span<const std::int16_t> end_audio_frame();

  void power_on();
  // The button underneath (the RESET hole): NMI, the ROM's warm start. The Telestrat's resets the machine, and Telemon
  // sees from its RAM that it is a warm start.
  void set_nmi_button(bool down);
  // The Jasmin's BOOT button: its ROM paged in and the machine reset, to boot the disk.
  void jasmin_boot();

  // ---- input, set before each frame ----
  // The keyboard matrix: (row << 3) | column.
  void set_key(int code, bool down);
  void clear_keys() { key_rows_.fill(0); }
  bool input_read = false; // the keyboard (port B) or a joystick (port A) was read this frame
  // BASIC waited for a key this frame: its ReadKey ran from the ROM (for typing a command in; not state)
  bool basic_waiting = false;
  // the joysticks: bits 0 up, 1 down, 2 left, 3 right, 4 fire
  std::array<std::uint8_t, 2> joystick{};

  // ---- the tape ----
  devices::TapeDeck deck{*this, 1.0 / 3.5}; // tape timings are 3.5 MHz T-states; the machine counts 1 MHz cycles
  [[nodiscard]] bool tape_motor() const { return motor_; }

  // ---- the discs: four drives on the interface (two offered) ----
  void insert_disk(int drive, std::shared_ptr<devices::FluxDisk> disk);
  [[nodiscard]] const devices::FloppyDrive& drive(int d) const { return drives_[static_cast<std::size_t>(d & 3)]; }
  [[nodiscard]] bool has_disk_interface() const { return config_.disk != DiskInterface::None; }
  // Powered on into BASIC, the Microdisc's drive A empty (Config::basic_without_disk).
  [[nodiscard]] bool booted_basic_without_disk() const { return md_basic_; }
  [[nodiscard]] bool fdc_active() const { return has_disk_interface() && (fdc.busy() || fdc.motor_on()); }
  devices::Wd1772 fdc;

  // ---- settings ----
  void set_volume(int v) { ay.set_volume(v); }

  // the printer: the frame's printed bytes (emu::Printer; output only, not state)
  std::vector<std::uint8_t> printed;
  static constexpr std::size_t kPrintedRoom = 32768;
  // VGM log: the frame's AY writes at their cycles. Not state.
  bool chip_logging = false;
  std::vector<emu::SoundChipLog::Write> chip_log;

  void sync_state(emu::StateArchive& ar);

  // ---- the bus ----
  std::uint8_t read(std::uint16_t a);
  void write(std::uint16_t a, std::uint8_t v);
  [[nodiscard]] std::uint8_t peek(std::uint16_t a) const; // without side effects (tools)

  // the chips (public: tests and tools reach them)
  Link link;
  Cpu cpu;
  devices::Via6522 via;
  // the Telestrat's second 6522 (its port A picks the bank at C000-FFFF, its port B reads the joysticks) and its 6551
  devices::Via6522 via2;
  devices::Mos6551 acia{0x00};
  [[nodiscard]] bool telestrat() const { return config_.model == Model::Telestrat; }
  [[nodiscard]] int bank() const { return bank_; }
  devices::Ay3891x ay;
  Ula ula;
  devices::StereoSynth synth;
  std::vector<std::uint8_t> ram; // 64K: the top 16K the overlay RAM, under the ROM
  // The raw picture, palette indices (8: blanked) for every pixel of the field (Ula::kLinePixels a line).
  std::vector<std::uint8_t> raw_picture;
  std::unique_ptr<devices::CrtMonitor> monitor; // a TV or a monitor
  bool monitor_on = true;                       // the monitor is fed (off with the clean picture: a setting, not state)
  std::uint64_t frame_count = 0;

  // the memory the CPU sees at C000-FFFF: the ROM, the overlay RAM, or a disk interface's EPROM over either
  [[nodiscard]] bool rom_enabled() const { return !romdis_; }
  [[nodiscard]] std::uint16_t ram_mask() const { return ram_mask_; }

  // tools (not state): each instruction's address as it begins, and whether it is an interrupt handler's first;
  // each write to page 3
  std::function<void(std::uint16_t, bool)> step_hook;
  std::function<void(std::uint16_t, std::uint8_t)> io_write_hook;
  // Told of the CPU's data reads and writes (not opcode fetches; ExecHooks::set_ram_access_hook); not state.
  std::function<void(std::uint64_t, bool)> mem_access_hook;

private:
  void cycle(bool render);
  void after_via_trailing();
  void after_via2_trailing();
  void reset_telestrat();
  void ay_bus();
  void update_keyboard();
  void printer_tick();
  void accelerate_tape();
  [[nodiscard]] std::uint8_t read_io(std::uint16_t a);
  void write_io(std::uint16_t a, std::uint8_t v);
  [[nodiscard]] const std::uint8_t* high_page(std::uint16_t a) const; // C000-FFFF for a read (nullptr: open)
  void microdisc_write(std::uint8_t v);
  [[nodiscard]] bool microdisc_registers() const {
    return config_.disk == DiskInterface::Microdisc || config_.disk == DiskInterface::BuiltIn;
  }
  void jasmin_write(int reg, std::uint8_t v);
  void update_irq();
  void fill_power_on_ram();
  // ---- TapeHost ----
  [[nodiscard]] std::int64_t total_cycles() const override { return static_cast<std::int64_t>(cycles_); }

  Config config_;
  std::uint16_t ram_mask_ = 0xFFFF;

  // paging (the expansion port's ROMDIS and MAP)
  bool romdis_ = false; // the internal ROM disabled: the overlay RAM, or the interface's EPROM
  bool disk_rom_on_ = false;
  bool md_basic_ = false; // see booted_basic_without_disk  // the interface's EPROM paged in (the Microdisc's at E000,
                          // the Jasmin's at F800)
  bool overlay_ = false;  // the Jasmin's overlay RAM over all of C000-FFFF

  int bank_ = 7;          // the Telestrat's bank at C000-FFFF

  // the Microdisc's control register (&314) and lines
  std::uint8_t md_control_ = 0;
  // the Jasmin's latch (&3F8-&3FF)
  std::uint8_t jasmin_latch_ = 0;

  // the AY's bus: BDIR (CB2) and BC1 (CA2) as last seen, the data they last took
  int ay_mode_ = 0;
  std::uint8_t ay_data_ = 0;
  // the keyboard: each row's pressed columns
  std::array<std::uint8_t, 8> key_rows_{};
  bool via_irq_ = false;
  bool via2_irq_ = false;
  bool nmi_button_ = false;
  // the tape
  bool motor_ = false;
  int motor_settle_ = 0; // cycles PB6 has differed from the relay's position
  static constexpr int kRelayCycles = 2000;
  bool tape_out_ = false;
  // the printer: its strobe as last seen and the microseconds to its ACK
  bool strobe_ = true;
  std::uint16_t printer_busy_ = 0;

  // the drives
  std::array<devices::FloppyDrive, 4> drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35),
                                              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35),
                                              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35),
                                              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35)};

  std::uint32_t frame_cycle_ = 0;
  std::uint64_t cycles_ = 0;
  bool interrupt_pending_ = false; // for step_hook (not state)
  int last_frame_cycles_ = Ula::kCyclesPerLine * Ula::kLines50;
  // loader acceleration: the edge loop's pass found at this address (not state: found again as it runs)
  std::uint16_t accel_pc_ = 0;
  // BASIC's ReadKey (1.1's at C5E8, 1.0's at C5F8)
  std::uint16_t read_key_pc_ = 0xC5E8;
};

} // namespace vitrine::cores::oric
