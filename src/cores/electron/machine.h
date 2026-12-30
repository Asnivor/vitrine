// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: ElectronFpga @ db09714341
//               by David Banks (github.com/hoglet67/ElectronFpga), src/common/ElectronULA.vhd (the
//               ULA's video timing, its clock stretching, its cassette and sound logic), GPL-3.0
// Derived from: Clock Signal by Thomas Harte (github.com/TomHarte/CLK) @ d80960d862,
//               Machines/Acorn/Electron (the palette's
//               wiring), MIT
// Derived from: MAME @ db241df3f0
//               src/mame/acorn/electron.cpp, src/devices/bus/electron/plus1.cpp and plus3.cpp by Wilbert Pol
//               and Nigel Barnes (the expansions' memory maps), BSD-3-Clause

#pragma once

#include "devices/cpu/m6502/m6502.h"
#include "devices/io/adc0844/adc0844.h"
#include "devices/rtc/mc146818/mc146818.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/sound/sp0256/sp0256_clocked.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::cores::electron {

// The Plus 3's filing systems: Acorn's ADFS alone (as it shipped), or ADFS with a 1770 DFS (ACP's) for the DFS
// discs most Electron disc software came on.
enum class Plus3 : int { None, Adfs, AdfsDfs };

// Slogger's Master RAM Board (the Electron 64): 32K of static RAM beside the ULA's, at 2 MHz whatever the mode, and
// its switch: Normal (off), Turbo (the bottom 12K, where programs and BASIC's variables are, in the fast RAM) or 64K
// (all of RAM in the fast RAM but for the OS's VDU drivers, which see the screen: a shadow mode). The OS 3.00 drives
// it (&FC7F bit 7 low maps it).
enum class Mrb : int { None, Normal, Turbo, Shadow };

// A cartridge in one of the Plus 1's sockets: its two ROMs (the lower is paged as the socket's even number, the
// upper as the odd), 16K each, &FF where there is none; or one of the banked cartridges MAME knows
// (src/devices/bus/electron/cart), recognised by its ROM:
// - Mega Games Cartridge: 4M of flash in 16K pages (&FC00 the page, &FC08 the control latch: bit 2 set, bit 1
//   picks the half; else the half is the paged ROM's parity inverted). Writes reach it (MAME's model: no flash
//   commands).
// - Click (Slogger): 32K of ROM and 32K of battery-backed RAM, 8K of each at a time (&FCFC: bits 0-1 the ROM's page
//   at &8000, 2-3 the RAM's at &A000), an MC146818 at &FCF8 (address) and &FCF9 (data).
// - Stop Press 64 (Slogger): 32K of ROM in 16K pages (&FCFA) as the even ROM, 8K of RAM as the odd.
// - ROMPlus-144 (JAFA): 8K of ROM and 32K of RAM; the RAM's two halves as the odd ROM and (selected) the even; a
//   ROM is chosen by a read of &BFxn then a write to it (its sockets are empty here).
enum class CartKind : int { Rom, MegaGames, Click, StopPress64, RomPlus144 };
struct Cartridge {
  std::vector<std::uint8_t> rom;  // 32K: lower then upper (or the banked cartridge's whole ROM)
  CartKind kind = CartKind::Rom;
  [[nodiscard]] bool empty() const { return rom.empty(); }
};

// What the Plus 1's rear socket (SK2: ROMs 0 and 1) holds when it isn't a cartridge from Media: one of the
// expansion cartridges MAME knows (src/devices/bus/electron/cart), each with its own ROM and hardware.
// - Pegasus 400 (Slogger): a WD1770 disc interface (latch &FCC0, the chip at &FCC4) and its DFS in ROM 0, 2K of RAM at
//   &B800; its latch's bit 4 sends DRQ to the NMI.
// - Advanced Plus 3 / 4 / 3 and 4 (P.R.E.S., ACP): the Plus 3's WD1770 interface in a cartridge: ADFS 1.15 in ROM 1
//   (AP3), ACP's 1770 DFS in ROM 0 with 4K of RAM at &B000 (AP4), or both.
// - Sound Expansion v1 (Project Expansions) and v3 (Complex Software Systems): an SN76489 (its byte at &FC84 or &FC98,
//   written by bit 0 of &FC85 or &FC99 rising), and ROM and RAM paged as ROM 13 (the Plus 1's OE2).
// - ABR (Advanced Battery-backed RAM): 32K of RAM as ROMs 0 and 1, each write-protected by &FCDD/&FCDF (&FCDC/&FCDE
//   lift it).
// - AQR (Advanced Quarter-meg RAM): 256K of RAM paged as ROMs 0 and 1 in 16K pages by &FCFC.
// - Cumana Floppy Disc System: a 1793 at &FC90-&FC93, its latch at &FC94 (bit 0 the side, 1 and 2 drives 0 and 1,
//   3 single density, 4 the motors, 5 head load), an MC146818 (its address at &FC98, data at &FC9C); its DFS in
//   ROM 0 with 2K of battery-backed RAM at &B800.
enum class Socket : int { Cartridge, Pegasus400, Ap3, Ap4, Ap34, SoundExpansion, SoundExpansion3, Abr, Aqr, Cumana };

// What a machine is built with: fixed for its life (the sync settings, resolved).
struct Config {
  std::vector<std::uint8_t> os;     // 16K, at &C000
  std::vector<std::uint8_t> basic;  // 16K, paged as ROM 10 and 11
  // the Plus 1: its ROM (4K, paged as ROM 12, mirrored), its two cartridge sockets, its printer port and ADC
  bool plus1 = false;
  std::vector<std::uint8_t> plus1_rom;
  std::array<Cartridge, 2> carts;  // SK1 (the front: ROMs 2 and 3), SK2 (the rear: ROMs 0 and 1)
  // the Plus 3: the WD1770 and its 3.5" drive (a second on the cable), ADFS in ROM 4, a DFS in ROM 7
  Plus3 plus3 = Plus3::None;
  std::vector<std::uint8_t> adfs_rom, dfs_rom;
  bool auto_tape = true;            // the deck follows the cassette motor relay
  bool accelerate_loaders = true;   // the cassette receiver has its next byte as soon as the last is taken
  bool printer = false;             // a printer on the Plus 1's parallel port
  Mrb mrb = Mrb::None;
  bool first_byte = false;          // First Byte's joystick interface (a digital joystick at &FCC0)
  Socket rear = Socket::Cartridge;  // the Plus 1's rear socket's device (then no cartridge there)
  // A sideways ROM/RAM board (as P.R.E.S.'s Advanced Plus 6 or Slogger's Rombox Plus have one): ROMs 4-7 in sockets,
  // and 16K of RAM in each socket without a ROM. The Plus 3's ROMs (4, and 7 with its DFS) come first.
  bool sideways = false;
  std::array<std::vector<std::uint8_t>, 4> sideways_roms;
  // Millsgrade's Voxbox (MAME's voxbox.cpp): an SP0256-AL2 on the expansion bus, an allophone written to &C000-&C03F
  // (the address's low six bits), its load request on the NMI. Its ROM (the AL2's 2K) when fitted.
  std::vector<std::uint8_t> voxbox_rom;
  std::vector<std::uint8_t> rear_rom_lo, rear_rom_hi;  // its ROMs: 0 (or 13's) and 1, empty where there is none
};

class Machine;

[[nodiscard]] std::vector<std::uint8_t> rom16(const std::vector<std::uint8_t>& src);

// The 6502's bus: the machine, called directly.
struct Link {
  Machine* m = nullptr;
  std::uint8_t read(std::uint16_t a);
  void write(std::uint16_t a, std::uint8_t v);
};
using Cpu = devices::M6502<Link>;

class Machine final : devices::TapeHost {
public:
  // The ULA's clock: 16 MHz pixels, the machine counted in 2 MHz ticks (eight pixels each).
  static constexpr int kTickHz = 2'000'000;
  static constexpr int kLineTicks = 128;  // 64 us
  // A field: 312 lines, then 313 (the ULA's interlace): 312.5 on average, 50 Hz exactly.
  static constexpr int kNominalFrameTicks = 40'000;

  explicit Machine(Config config);
  ~Machine() override = default;
  Machine(const Machine&) = delete;
  Machine& operator=(const Machine&) = delete;

  [[nodiscard]] const Config& config() const { return config_; }
  [[nodiscard]] std::uint64_t cycles() const { return cycles_; }

  // ---- running ----
  // One field: to the next VSYNC.
  void execute_frame(bool render);
  [[nodiscard]] int last_frame_cycles() const { return last_frame_cycles_; }
  std::span<const std::int16_t> end_audio_frame();

  // Power off and on: RAM to its power-on pattern, the ULA and every chip reset (the OS sees a power-on).
  void power_on();
  // BREAK: the 6502 and the ULA held in reset while the key is down (the power-on flag kept: a warm start).
  void set_break(bool down);

  // ---- input, set before each frame ----
  void set_key(int column, int row, bool down);
  void clear_keys() { key_columns_.fill(0); }
  [[nodiscard]] bool caps_led() const { return caps_; }
  void set_caps_led(bool on) { caps_ = on; }
  bool input_read = false;  // the keyboard or the joysticks were read this frame (a lag frame otherwise)
  // the Plus 1's joysticks: the ADC's four channels (0-255, 128 centred: joystick 1 X, Y, joystick 2 X, Y) and the
  // fire buttons (bit 0: joystick 1, bit 1: joystick 2)
  std::array<std::uint8_t, 4> analogue{128, 128, 128, 128};
  std::uint8_t joystick_fire = 0;
  // the First Byte interface's joystick: bits up, down, left, right, fire (set: pressed)
  std::uint8_t digital_joystick = 0;

  // ---- the tape: the deck behind the ULA's cassette interface ----
  devices::TapeDeck deck{*this, 2.0 / 3.5};  // tape timings are 3.5 MHz T-states; the machine counts 2 MHz ticks
  [[nodiscard]] bool tape_motor() const { return motor_; }

  // ---- the discs: the Plus 3's drives ----
  void insert_disk(int drive, std::shared_ptr<devices::FluxDisk> disk);
  [[nodiscard]] const devices::FloppyDrive& drive(int d) const { return drives_[static_cast<std::size_t>(d & 1)]; }
  // the Plus 3's WD1770, or a cartridge's (Pegasus 400, Advanced Plus 3/4): the same chip at the same addresses
  [[nodiscard]] bool has_plus3() const {
    return config_.plus3 != Plus3::None || config_.rear == Socket::Pegasus400 || config_.rear == Socket::Ap3 ||
           config_.rear == Socket::Ap4 || config_.rear == Socket::Ap34 || config_.rear == Socket::Cumana;
  }
  // the 1770 at &FCC0-&FCC7 (all but the Cumana, whose 1793 is at &FC90)
  [[nodiscard]] bool fdc_at_fcc() const { return has_plus3() && config_.rear != Socket::Cumana; }
  [[nodiscard]] bool has_plus3_roms() const { return config_.plus3 != Plus3::None; }
  // The rear socket's battery-backed RAM (ABR's 32K, the Cumana's 2K; empty for the rest), as kept between sessions.
  [[nodiscard]] bool has_battery_ram() const { return config_.rear == Socket::Abr || config_.rear == Socket::Cumana; }
  [[nodiscard]] std::vector<std::uint8_t> battery_ram() const {
    return has_battery_ram() ? rear_ram_ : std::vector<std::uint8_t>{};
  }
  void set_battery_ram(std::span<const std::uint8_t> data) {
    if (has_battery_ram() && data.size() == rear_ram_.size()) {
      std::copy(data.begin(), data.end(), rear_ram_.begin());
    }
  }
  [[nodiscard]] bool fdc_active() const { return has_plus3() && (fdc.busy() || fdc.motor_on()); }
  devices::Wd1772 fdc;

  // ---- settings (sound and display only) ----
  void set_volume(int v) { volume_ = v; }

  // the printer: the frame's printed bytes (emu::Printer; room reserved, output only, not state)
  std::vector<std::uint8_t> printed;
  static constexpr std::size_t kPrintedRoom = 32768;

  void sync_state(emu::StateArchive& ar);

  // ---- the bus ----
  std::uint8_t read(std::uint16_t a);
  void write(std::uint16_t a, std::uint8_t v);
  [[nodiscard]] std::uint8_t peek(std::uint16_t a) const;  // without side effects (tools)
  // the Master RAM Board's RAM (empty without one)
  [[nodiscard]] std::span<std::uint8_t> mrb_memory() { return mrb_; }
  // RAM as the CPU sees it now (the Master RAM Board's or the ULA's), written by tools
  void poke_ram(std::uint16_t a, std::uint8_t v) {
    if (a < 0x8000) {
      (mrb_ram(a) ? mrb_ : ram)[a] = v;
    }
  }

  // the ULA's registers as tools see them
  struct UlaView {
    std::uint8_t isr = 0, ier = 0, page = 0, counter = 0, control = 0;
    std::uint16_t screen_base = 0;
    int mode = 0, comms = 0;
  };
  [[nodiscard]] UlaView ula() const;
  [[nodiscard]] int scanline() const { return v_; }
  [[nodiscard]] int line_tick() const { return h_; }

  // the chips (public: tests and tools reach them)
  Link link;
  Cpu cpu;
  devices::Adc0844 adc;
  devices::CrtMonitor monitor;
  devices::StereoSynth synth;
  std::vector<std::uint8_t> ram;  // 32K
  std::uint64_t frame_count = 0;

  // tools (not state): each instruction's address as it begins, and whether it is an interrupt handler's first;
  // each write to the I/O pages
  std::function<void(std::uint16_t, bool)> step_hook;
  std::function<void(std::uint16_t, std::uint8_t)> io_write_hook;
  // Told of the CPU's data reads and writes (not opcode fetches; ExecHooks::set_ram_access_hook); not state.
  std::function<void(std::uint64_t, bool)> mem_access_hook;
  // ... each display-end or RTC interrupt the ULA raises: its bit, and where (line, 2 MHz tick, field); not state
  std::function<void(std::uint8_t, int, int, int)> interrupt_hook;

private:
  // one 2 MHz tick
  void tick(bool render);
  void video_tick(bool render);
  void cpu_tick();
  void ula_tick();
  [[nodiscard]] bool contended() const;
  // where the CPU's access goes: the ROMs at 2 MHz, RAM and I/O on the 1 MHz edge (RAM not while the ULA fetches)
  enum class Slot : std::uint8_t { Rom, Io, Ram };
  [[nodiscard]] Slot slot_of(std::uint16_t a) const;
  // ---- the ULA ----
  void ula_reset();
  void ula_write(int reg, std::uint8_t v);
  void set_mode(std::uint8_t control);
  void update_irq();
  void update_palette();
  void set_motor(bool on);
  // the cassette: the tape's edges into the receiver (the high half-cycle just ended, in 16 MHz clocks)
  void tape_edge(bool level, std::int64_t length16);
  void tape_receive_pulse(std::int64_t length16);
  void transmit_bit_clock();
  [[nodiscard]] std::uint8_t keyboard(std::uint16_t a) const;
  // ---- the expansions ----
  [[nodiscard]] bool external_rom_present() const;
  [[nodiscard]] std::uint8_t read_external_rom(std::uint16_t a) const;
  void write_external_rom(std::uint16_t a, std::uint8_t v);
  [[nodiscard]] std::uint8_t read_fred(std::uint16_t a);
  void write_fred(std::uint16_t a, std::uint8_t v);
  void disc_control_write(std::uint8_t value);
  void printer_tick();
  // ---- loader acceleration ----
  [[nodiscard]] bool accelerating() const { return config_.accelerate_loaders && deck.loaded(); }
  [[nodiscard]] bool cfs_wants_more() const;
  void fast_forward_tape();
  static constexpr std::uint16_t kCfsRead = 0xF4FF;  // the OS 1.00's tape interrupt handler: LDY &FE04
  static constexpr std::uint16_t kCfsTaken = 0xF7EE;  // ... its foreground taking a header byte: STA &C0: LDA &BD
  bool os_has_cfs_ = false;
  bool fast_forward_pending_ = false;
  bool fast_forward_now_ = false;  // the foreground took a header byte (&C0 cleared, then &BD read), or began a search
  bool fast_forward_after_bd_ = false;  // &C0 cleared in the header: the tape goes on once &BD has been read
  int header_bytes_ = 0, header_end_ = 0;  // the header's bytes taken, and where it ends (0: its name not yet done)
  std::uint8_t fast_forward_stack_ = 0;  // S as the handler read the byte
  // ---- TapeHost ----
  [[nodiscard]] std::int64_t total_cycles() const override { return static_cast<std::int64_t>(cycles_); }

  void fill_power_on_ram();
  // the Master RAM Board's RAM answers for this address now
  [[nodiscard]] bool mrb_ram(std::uint16_t a) const {
    if (!mrb_mapped_ || config_.mrb == Mrb::None || config_.mrb == Mrb::Normal) {
      return false;
    }
    return a < 0x3000 || (config_.mrb == Mrb::Shadow && !vdu_drivers_);
  }
  std::vector<std::uint8_t> mrb_;
  bool mrb_mapped_ = true, vdu_drivers_ = false;

  Config config_;
  std::vector<std::uint8_t> os_, basic_, plus1_rom_, adfs_, dfs_;

  // ---- the ULA's registers ----
  std::uint8_t isr_ = 0;          // bits 2-6: display end, RTC, receive full, transmit empty, high tone
  std::uint8_t ier_ = 0;
  bool power_on_reset_ = true;    // bit 1: cleared by the first read of the status register
  bool clear_por_ = false;
  std::uint16_t screen_base_ = 0; // bits 6-14
  std::uint8_t page_ = 0;         // bit 3: enable, bits 0-2: the ROM (8-11 are the ULA's own)
  std::uint8_t counter_ = 0;      // the sound divider (&FE06)
  std::uint8_t control_ = 0;      // &FE07 as last written
  std::uint8_t comms_ = 1;        // &FE07 bits 1-2: 0 cassette in, 1 sound, 2 cassette out
  std::array<std::uint8_t, 8> palette_regs_{};  // &FE08-&FE0F, inverted (1: the colour on)
  std::array<std::uint32_t, 16> palette_{};     // the 16 logical colours as ARGB
  // the display mode (&FE07 bits 3-5)
  int mode_ = 0;
  std::uint16_t mode_base_ = 0x3000;
  int bpp_ = 1;
  bool mode40_ = false, text_ = false;
  bool motor_ = false, caps_ = false;
  // the expansion bus's own ROM latch (the Plus 1 and Plus 3 take a write to &FE05 with bits 4-7 clear)
  std::uint8_t ext_rom_ = 0;

  // ---- video ----
  int h_ = 0;         // the tick in the line, 0-127 (16 MHz pixel h_ * 8)
  int v_ = 0;         // the line in the field
  int field_ = 0;     // 0: 312 lines, VSYNC at a line's start; 1: 313, VSYNC half a line in
  int char_row_ = 0;  // 0-7 (graphics) or 0-9 (text)
  std::uint16_t row_addr_ = 0;   // bits 6-14
  std::uint16_t byte_addr_ = 0;  // bits 3-14
  bool hsync_ = false, vsync_ = false;
  bool display_end_line_ = false;
  std::array<std::uint32_t, 8> pixels_{};

  // ---- the CPU's clock ----
  bool cpu_held_ = false;      // BREAK held
  bool cpu_waiting_ = false;   // an access decoded, waiting for its slot
  Slot wait_slot_ = Slot::Rom;
  std::uint64_t wait_from_ = 0;  // the tick the access began on

  // ---- the keyboard: each column's pressed rows ----
  std::array<std::uint8_t, 14> key_columns_{};

  // ---- the cassette ----
  std::uint64_t last_edge_ = 0;  // the tick of the tape's last edge
  bool tape_level_ = false;
  bool cin_data_ = false, cin_tone_ = false, ignore_next_ = false;
  int cin_bits_ = 0;
  std::uint8_t data_shift_ = 0;  // &FE04: the byte received, or the byte being sent
  // the transmitter: a bit every 832 us (1,664 ticks); 9 bits a byte, TDEmpty after the last
  int tx_count_ = 0, tx_bits_ = 0;
  int tx_half_ = 0;     // half-cycles of tone done in this bit
  bool tx_level_ = false;
  // ---- sound ----
  int sound_count_ = 0;
  bool sound_bit_ = false;
  int sound_level_ = 0;  // as last given to the synth
  int volume_ = 75;

  // ---- the expansions ----
  std::uint8_t disc_control_ = 0;
  std::array<devices::FloppyDrive, 2> drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35),
                                              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy35)};
  std::uint8_t printer_data_ = 0;
  std::uint16_t printer_busy_ = 0;
  // the rear socket's device (Socket)
  [[nodiscard]] std::uint8_t rear_read(int romqa, std::size_t off) const;
  void rear_write(int romqa, std::size_t off, std::uint8_t v);
  [[nodiscard]] bool sound_expansion() const {
    return config_.rear == Socket::SoundExpansion || config_.rear == Socket::SoundExpansion3;
  }
  std::vector<std::uint8_t> rear_ram_;
  std::array<bool, 2> abr_locked_{};
  std::uint8_t aqr_page_ = 0;
  bool fdc_nmi_ = false;  // the Pegasus 400's latch bit 4: DRQ to the NMI
  devices::Sn76489 sn_;
  devices::Mc146818 rtc_;  // the Cumana's clock
  std::unique_ptr<devices::Sp0256Clocked> voxbox_;
  bool voxbox_nmi_ = false;
  // the banked cartridges' own state, per socket (0 the rear, SK2: ROMs 0 and 1; 1 the front: ROMs 2 and 3)
  struct CartState {
    std::vector<std::uint8_t> ram;
    std::uint8_t page = 0, control = 0, rom_select = 0xFF, rom_latch = 0xFF;
    devices::Mc146818 rtc;
  };
  std::array<CartState, 2> cart_state_;
  std::array<std::vector<std::uint8_t>, 4> sideways_;  // ROMs 4-7: the socket's ROM (16K), or its RAM
  std::array<bool, 4> sideways_ram_{};                 // ... which are RAM
  // the socket a paged ROM is (0 rear, 1 front; -1 neither), and the cartridge in it
  [[nodiscard]] Cartridge& socket_cart(int s) { return config_.carts[s == 0 ? 1 : 0]; }
  [[nodiscard]] const Cartridge& socket_cart(int s) const { return config_.carts[s == 0 ? 1 : 0]; }
  [[nodiscard]] std::uint8_t banked_read(int s, int romqa, std::size_t off) const;
  void banked_touch(int s, int romqa, std::size_t off);  // (a read's side effect: ROMPlus-144's latch)
  void banked_write(int s, int romqa, std::size_t off, std::uint8_t v);
  void banked_fred_write(std::uint16_t a, std::uint8_t v);
  [[nodiscard]] bool banked_fred_read(std::uint16_t a, std::uint8_t& v);
  bool cumana_motor_ = false;
  std::uint8_t sn_latch_ = 0;
  bool sn_enable_ = false;
  int sn_count_ = 0;

  std::uint32_t frame_cycle_ = 0;
  std::uint64_t cycles_ = 0;  // 2 MHz ticks since power-on
  bool interrupt_pending_ = false;  // for step_hook (not state)
  int last_frame_cycles_ = kNominalFrameTicks;
};

} // namespace vitrine::cores::electron
