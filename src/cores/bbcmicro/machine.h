// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: b2 by Tom Seddon (github.com/tom-seddon/b2) @ 2cd8e53a8a, src/beeb/src/BBCMicro_Update.inl,
//               BBCMicro.cpp and type.cpp (the cycle structure, paging and the 1 MHz bus), GPL-3.0

#pragma once

#include "devices/cpu/m6502/m6502.h"
#include "devices/io/mc6850/mc6850.h"
#include "devices/io/upd7002/upd7002.h"
#include "devices/io/tube/tube_ula.h"
#include "devices/io/via6522/via6522.h"
#include "devices/nvram/pcd8572/pcd8572.h"
#include "devices/rtc/mc146818/mc146818.h"
#include "devices/sound/htmusic/htmusic.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/sound/tms5220/tms5220_clocked.h"
#include "devices/storage/floppy/controllers/i8271/i8271.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "devices/video/saa5050/saa5050.h"
#include "cores/bbcmicro/second_processor.h"
#include "cores/bbcmicro/torch_card.h"
#include "cores/bbcmicro/video_ula.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::bbc {

// The models, in the settings' order.
enum class Model : int { B, A, BPlus, Master128, MasterCompact, PC128S };

/// The Master Compact, which Olivetti sold in Italy as the Prodest PC 128 S with its own name in the ROM.
[[nodiscard]] inline bool is_compact(Model m) { return m == Model::MasterCompact || m == Model::PC128S; }
[[nodiscard]] inline bool is_master(Model m) { return m == Model::Master128 || is_compact(m); }

// The disc interface: where its WD1770 and control latch are, and what the latch's bits mean (b2's
// DiscInterface.cpp).
enum class DiscInterface : int { None, Acorn1770, Opus1770, Watford1770, Master, Acorn8271 };

// What a machine is built with: fixed for its life (the sync settings, resolved).
struct Config {
  Model model = Model::B;
  std::vector<std::uint8_t> mos;                     // 16K
  std::array<std::vector<std::uint8_t>, 16> roms;    // the sideways sockets (empty: none)
  std::array<bool, 16> sideways_ram{};               // a socket holding RAM (the Master's 4-7)
  std::uint8_t startup_links = 0;                    // the keyboard links (the B's DIP switches): 0 = mode 7
  std::vector<std::uint8_t> cmos;                    // the Master's CMOS RAM at power-on (its defaults)
  bool auto_tape = true;                             // the deck follows the cassette motor relay
  bool amx_mouse = false;                            // an AMX mouse on the user port (not the Compact's)
  bool printer = false;                              // a parallel printer on the printer port (the user VIA's port A)
  DiscInterface disc = DiscInterface::None;
  // a 6502 Second Processor on the Tube, with its client ROM (2K); empty: none
  std::vector<std::uint8_t> tube_rom;
  // Torch's Z80 Communicator in the Tube socket instead, with its 8K ROM (CCCP); empty: none
  std::vector<std::uint8_t> torch_rom;
  // Acorn's speech system (the Model B and B+): its PHROM, the TMS6100 speech ROM (16K); empty: none
  std::vector<std::uint8_t> phrom;
  // a Music 500 or 5000 synthesiser on the 1 MHz bus
  bool music5000 = false;
};

class Machine;

// The 6502's bus: the machine, called directly.
struct Link {
  Machine* m = nullptr;
  std::uint8_t read(std::uint16_t a);
  void write(std::uint16_t a, std::uint8_t v);
};
using Cpu = devices::M6502<Link>;

// The CRTC's listener: the BBC samples the 6845's pins itself.
struct CrtcListener {
  void crtc_hsync_on() {}
  void crtc_hsync_off() {}
  void crtc_vsync_on() {}
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  int crtc_split_address(int, int) { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }
};
using Crtc = devices::Crtc6845<CrtcListener>;

class Machine final : devices::TapeHost {
public:
  explicit Machine(Config config);
  ~Machine() override = default;
  Machine(const Machine&) = delete;
  Machine& operator=(const Machine&) = delete;

  [[nodiscard]] const Config& config() const { return config_; }
  [[nodiscard]] Model model() const { return config_.model; }
  [[nodiscard]] std::uint64_t cycles() const { return cycles_; }
  // The addressable latch's outputs 6 and 7 drive the CAPS LOCK and SHIFT LOCK LEDs, lit while low (the Advanced
  // User Guide's system VIA; outputs 4 and 5 are the screen's wrap-around size)
  [[nodiscard]] bool caps_led() const { return (latch_ & 0x40) == 0; }
  [[nodiscard]] bool shift_lock_led() const { return (latch_ & 0x80) == 0; }
  [[nodiscard]] std::uint8_t addressable_latch() const { return latch_; }
  void set_addressable_latch(std::uint8_t value) {
    latch_ = value;
    old_latch_ = value;
  }

  // ---- running ----
  // One emulated frame: to the next field's VSYNC (or the monitor's own retrace).
  void execute_frame(bool render);
  [[nodiscard]] int last_frame_cycles() const { return last_frame_cycles_; }  // 2 MHz cycles
  std::span<const std::int16_t> end_audio_frame();

  // Power off and on: RAM to its power-on pattern, every chip reset (the MOS sees a power-on).
  void power_on();

  // The battery's memory: the Master 128's CMOS RAM (50 bytes) or the Compact's EEPROM (128), or empty on
  // a machine without either.
  [[nodiscard]] std::vector<std::uint8_t> cmos() const;
  // Puts it back; empty or the wrong size is the defaults the machine was made with.
  void set_cmos(std::span<const std::uint8_t> data);
  // BREAK: the 6502 held in reset while the key is down (the MOS sees a soft reset).
  void set_break(bool down);

  // ---- input, set before each frame ----
  // The keyboard matrix: key codes as (row << 4) | column (b2's BeebKey).
  void set_key(int code, bool down);
  void clear_keys() { key_columns_.fill(0); apply_links(); }
  bool input_read = false;  // the keyboard, joysticks or ADC were read this frame (a lag frame otherwise)
  // the analogue port's fire buttons (bit 0: joystick 0, bit 1: joystick 1); the pots are adc.channels
  std::uint8_t joystick_fire = 0;
  // the Master Compact's digital joystick (bits: up, down, left, right, fire), on the user VIA's port B
  std::uint8_t compact_joystick = 0;
  // The AMX mouse's movement this frame (screen counts: X right, Y down) and buttons (bit 0 left, 1 middle,
  // 2 right), when one is fitted.
  void move_mouse(int dx, int dy, std::uint8_t buttons) {
    mouse_dx_ += dx;
    mouse_dy_ += dy;
    mouse_buttons_ = buttons;
  }

  // ---- the tape: the deck behind the Serial ULA and the ACIA ----
  devices::TapeDeck deck{*this, 2.0 / 3.5};  // tape timings are 3.5 MHz T-states; the machine counts 2 MHz cycles
  [[nodiscard]] bool tape_motor() const { return motor_; }
  void tape_play() { deck.play(); }
  void tape_stop() { deck.stop(); }

  // ---- the discs: two drives (each double-sided) on the interface's FDC ----
  void insert_disk(int drive, std::shared_ptr<devices::FluxDisk> disk);
  [[nodiscard]] const devices::FloppyDrive& drive(int d) const { return drives_[static_cast<std::size_t>(d & 1)]; }
  [[nodiscard]] bool fdc_active() const {
    return is_8271() ? i8271.busy() || i8271.head_loaded() : fdc.busy() || fdc.motor_on();
  }
  [[nodiscard]] bool is_8271() const { return config_.disc == DiscInterface::Acorn8271; }
  devices::I8271 i8271;  // the Model B's original controller (DiscInterface::Acorn8271)
  [[nodiscard]] bool has_disc() const { return config_.disc != DiscInterface::None; }
  devices::Wd1772 fdc;

  // ---- settings (sound and display only) ----
  void set_volume(int v) { sn.set_volume(v); }

  // VGM log: while on, the frame's writes to the SN76489 at their 2 MHz cycles. Not state.
  bool chip_logging = false;
  std::vector<emu::SoundChipLog::Write> chip_log;
  // the printer: the frame's printed bytes (emu::Printer; room reserved, output only, not state)
  std::vector<std::uint8_t> printed;
  static constexpr std::size_t kPrintedRoom = 32768;

  void sync_state(emu::StateArchive& ar);

  // ---- the bus ----
  std::uint8_t read(std::uint16_t a);
  void write(std::uint16_t a, std::uint8_t v);
  [[nodiscard]] std::uint8_t peek(std::uint16_t a) const;  // without side effects (tools)

  // the chips (public: tests and tools reach them)
  Link link;
  Cpu cpu;
  devices::Via6522 system_via, user_via;
  CrtcListener crtc_listener;
  Crtc crtc;
  VideoUla ula;
  devices::Saa5050 saa;
  devices::Sn76489 sn;
  devices::Upd7002 adc;
  // Acorn's speech system: a TMS5220 at 640 kHz with its PHROM, on the slow data bus (none when not fitted)
  std::optional<devices::Tms5220Clocked> speech;
  // the Music 500/5000's synthesiser (none when not fitted)
  std::optional<devices::HtMusic> music;
  devices::Mc146818 rtc;  // the Master 128's CMOS clock
  devices::Pcd8572 eeprom;  // the Master Compact's settings
  devices::TubeUla tube;    // the Tube (with a second processor)
  std::unique_ptr<SecondProcessor> parasite;
  std::unique_ptr<TorchCard> torch; // in the Tube socket, with no Tube ULA
  [[nodiscard]] bool has_tube() const { return parasite != nullptr; }
  [[nodiscard]] bool tube_accessible() const;
  [[nodiscard]] bool torch_accessible() const;
  devices::Mc6850 acia;   // the cassette and RS423 port
  devices::CrtMonitor monitor;
  devices::StereoSynth synth;
  std::vector<std::uint8_t> ram;  // main 32K, then the shadow 32K (B+, Master: &3000-&7FFF at &B000-&FFFF)
  std::uint64_t frame_count = 0;

  // tools (not state): each instruction's address as it begins, and whether it is an interrupt handler's
  // first; each write to the I/O area
  std::function<void(std::uint16_t, bool)> step_hook;
  std::function<void(std::uint16_t, std::uint8_t)> io_write_hook;
  // Told of the CPU's data reads and writes (not opcode fetches; ExecHooks::set_ram_access_hook); not state.
  std::function<void(std::uint64_t, bool)> mem_access_hook;

private:
  // one 2 MHz cycle
  void cycle(bool render);
  void video_cycle(bool odd, bool render);
  void after_via_trailing();
  void amx_mouse_tick();
  void speech_lines();
  void run_music_to(int cycle);
  void printer_tick();
  void update_latch();
  void update_paging();
  void apply_links();
  [[nodiscard]] std::uint8_t read_io(std::uint16_t a);
  void write_io(std::uint16_t a, std::uint8_t v);
  [[nodiscard]] bool stretches(std::uint16_t a) const;
  [[nodiscard]] bool external_tube_selected() const;
  // the analogue port: the B, B+ and Master 128 (not the A, nor the Compact's digital joystick)
  [[nodiscard]] bool has_adc() const {
    return config_.model == Model::B || config_.model == Model::BPlus || config_.model == Model::Master128;
  }
  [[nodiscard]] bool vdu_pc() const;  // the instruction running is the MOS's VDU code (shadow paging)
  [[nodiscard]] std::uint8_t* ram_page(std::uint16_t a, bool vdu);
  void fill_power_on_ram();
  // ---- the Serial ULA ----
  void serial_ula_write(std::uint8_t value);
  void serial_ula_lines();
  void serial_ula_tick();
  // Recording (decision 20): the ACIA's transmitter shifted out at its baud rate, each bit as the Serial ULA's
  // tones (a 1 two cycles of 2400 Hz, a 0 one of 1200 Hz; four times as many at 300 baud), onto the deck.
  void serial_ula_record();
  void record_next_bit();
  std::uint64_t rec_origin_ = 0;  // the cell clock's start (2 MHz cycles)
  std::uint64_t rec_cell_ = 0;    // bit cells since then
  std::uint32_t rec_frame_ = 0;   // the bits of the byte being sent, next in bit 0
  int rec_frame_bits_ = 0;
  int rec_bit_ = 1;               // the bit in this cell (idle: 1, the carrier)
  int rec_half_ = 0;              // half-cycles of tone done in this cell
  bool rec_out_ = false;          // the line's level
  bool rec_active_ = false;
  void tape_bit(int bit);  // 0, 1, or -1: silence
  // ---- the disc interface ----
  [[nodiscard]] int fdc_address() const;      // its first register (-1: none)
  [[nodiscard]] int control_address() const;  // the drive control latch
  void disc_control_write(std::uint8_t value);
  [[nodiscard]] std::uint8_t disc_control_read() const;
  // ---- TapeHost ----
  [[nodiscard]] std::int64_t total_cycles() const override { return static_cast<std::int64_t>(cycles_); }

  Config config_;

  // paging: the sideways ROMs (16K each; empty sockets read as &FF... as the bus floats on the B)
  std::array<std::vector<std::uint8_t>, 16> roms_;
  std::vector<std::uint8_t> andy_, hazel_;  // the B+'s 12K / the Master's 4K ANDY; the Master's 8K HAZEL
  std::uint8_t romsel_ = 0, acccon_ = 0;
  // the 6502's view, a 4K page each: reads and writes (nullptr: special)
  std::array<const std::uint8_t*, 16> read_page_{};
  std::array<std::uint8_t*, 16> write_page_{};
  bool shadow_user_ = false, shadow_vdu_ = false, display_shadow_ = false;
  std::uint16_t ram_mask_ = 0x7FFF;  // the Model A's 16K appears twice

  // the 1 MHz bus
  bool stretch_ = false;
  bool cpu_held_ = false;  // BREAK held

  // the system VIA's port B, the addressable latch (IC32)
  std::uint8_t latch_ = 0, old_pb_ = 0xFF, old_latch_ = 0;
  // the Music 5000: its page register (FRED &FCFF), and the DSP run to music_cycle_ of the frame (music_phase_
  // in thirds of a CPU cycle: three 6 MHz DSP clocks a 2 MHz cycle, eight a channel)
  std::uint8_t music_page_ = 0;
  int music_cycle_ = 0, music_phase_ = 0, music_left_ = 0, music_right_ = 0;
  // the speech chip's view of the slow data bus: the byte last driven to it while /WS was low
  std::uint8_t speech_data_ = 0;
  bool speech_ws_ = false;
  // the keyboard: each column's pressed rows (b2's key_columns), and the auto-scan's column
  std::array<std::uint8_t, 16> key_columns_{};
  std::uint8_t scan_column_ = 0;
  bool system_irq_ = false, user_irq_ = false;
  // the AMX mouse (b2's model): movement still to send, a step at a time, and the CB1/CB2 lines it toggles
  int mouse_dx_ = 0, mouse_dy_ = 0;
  std::uint8_t mouse_buttons_ = 0, mouse_bits_ = 0xFF, mouse_signal_x_ = 0, mouse_signal_y_ = 0;
  std::uint16_t printer_busy_ = 0;  // the printer's microseconds to its ACK (b2's busy counter)

  // video
  struct CrtcOut {
    bool hsync = false, vsync = false, display = false, cudisp = false;
    int raster = 0;
  } last_out_;
  std::uint8_t ic15_byte_ = 0;  // the teletext byte latch
  std::uint8_t last_out_byte_ = 0;  // the last byte the video fetched (what the Master's empty sockets read)
  std::array<std::uint32_t, 8> pixels_{};

  // the Serial ULA: its control register and the tape decoder (half-cycles into 1200 baud bit cells)
  std::uint8_t serial_control_ = 0;
  bool motor_ = false, rs423_ = false, tape_dcd_ = false;
  int carrier_count_ = 0;
  bool tape_level_ = false, tape_silent_ = true;
  std::uint64_t last_edge_ = 0;
  int short_halves_ = 0, long_halves_ = 0;

  // the discs
  std::array<devices::FloppyDrive, 2> drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525),
                                              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525)};
  std::uint8_t disc_control_ = 0;

  // sound
  std::uint32_t frame_cycle_ = 0;
  int parasite_phase_ = 0;  // the second processor's 3 MHz against the host's 2
  std::uint8_t last_sn_write_ = 0;
  bool last_sn_enabled_ = false;

  std::uint64_t cycles_ = 0;  // 2 MHz cycles since power-on
  bool interrupt_pending_ = false;  // for step_hook (not state)
  int last_frame_cycles_ = 79872;
};

} // namespace vitrine::cores::bbc
