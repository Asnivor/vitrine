// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/Computers/SinclairSpectrum/Machine/SpectrumBase*.cs,
//               Machine/CPUMonitor.cs, ZXSpectrum.CpuLink.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "cores/zxspectrum/hardware/flash_load.h"
#include "cores/zxspectrum/hardware/datacorder.h"
#include "cores/zxspectrum/hardware/disk_controllers.h"
#include "cores/zxspectrum/hardware/input.h"
#include "cores/zxspectrum/hardware/interface1.h"
#include "cores/zxspectrum/hardware/currah.h"
#include "cores/zxspectrum/hardware/zxc_cartridge.h"
#include "cores/zxspectrum/hardware/timex_dock.h"
#include "cores/zxspectrum/hardware/multiface.h"
#include "cores/zxspectrum/hardware/mgt_interfaces.h"
#include "cores/zxspectrum/machine/ula.h"
#include "cores/zxspectrum/media/snapshot.h"
#include "devices/cpu/z80/z80.h"
#include "devices/printer/serial_printer/serial_printer.h"
#include "devices/printer/zx_printer/zx_printer.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/dac/dac8.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/core.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {
class AtaDevice;
}

namespace vitrine::cores::zx {

class SpectrumBase;

// The Z80's view of the machine.
struct CpuLink {
  SpectrumBase* m = nullptr;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t address);
  void WriteHardware(std::uint16_t address, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t address);
  void OnInstructionEnd();
  void IRQCallback();
  void NMICallback();
  void IRQACKCallback() {}
};

using Cpu = devices::Z80<CpuLink>;

// A disk interface on the expansion port (docs/plusd.md, docs/disciple.md).
enum class DiskInterface { None, PlusD, Disciple, Opus, Didaktik80, Didaktik80Mdos2 };

// What the machine needs from the core around it.
// An AY on a 16K or 48K's expansion port: the Melodik's (the 128's ports) or the Fuller Box's (&3F and &5F).
enum class AyInterface { None, Melodik, Fuller };

struct MachineConfig {
  MachineType type = MachineType::ZX48;
  BorderType border = BorderType::Full;
  std::array<JoystickType, 3> joysticks{JoystickType::Kempston, JoystickType::SinclairLeft, JoystickType::SinclairRight};
  bool auto_load_tape = true;
  bool pentagon_525_drive = false;
  bool plus3_35_drive = false;  // the +3's drive A is a 3.5" 80-track double-sided drive
  bool ulaplus = false;         // a ULAplus: the 64-colour palette (Ula::ulaplus_*)
  // a printer: on the 128's and +2's RS232 port (TXD on the AY's port A bit 3, 9600 baud), and on the +2A/+3's
  // Centronics port (&0FFD, strobe &1FFD bit 4) and RS232
  bool printer = false;
  bool flash_load = false;      // standard ROM blocks load at once (hardware/flash_load.h)
  bool accelerate_loaders = false;  // loaders' edge waits cut short (hardware/loader_accel.h)
  bool cmos = false;            // a CMOS Z80 (OUT (C),0 sends &FF; SCF/CCF; no LD A,I/R parity quirk)
  bool ym = false;              // a YM2149F for the AY (as many Pentagons and clones had)
  AyInterface ay_interface = AyInterface::None;  // the 16K's and 48K's add-on AY
  bool turbosound = false;      // NedoPC's TurboSound: a second AY, chosen by &FE/&FF at the select port
  bool sixty_hertz = false;     // a TK90X's or TK95's ULA strapped for 60 Hz (PAL-M)
  bool issue2 = false;          // a 16K/48K Issue 2 board: MIC alone (bit 3) also reads back on EAR
  bool no_spider_mod = false;   // ...without the spider mod (TR6): the ULA sees /IORQ for odd ports too
  DiskInterface disk_interface = DiskInterface::None;
  std::vector<std::uint8_t> disk_interface_rom;  // its 8K ROM
  std::vector<std::uint8_t> interface1_rom;      // Sinclair's Interface 1, fitted when its ROM is given
  bool hc_interface = false;                     // ...or, with this, ICE Felix's, with its floppy controller
  // Technology Research's Beta 128 disk interface on a 48K, 128 or +2 (the Pentagon and Scorpion have their own): its
  // 16K TR-DOS ROM, fitted when given
  std::vector<std::uint8_t> beta128_rom;
  // Romantic Robot's Multiface (One, 128 or 3), fitted when its ROM is given
  Multiface::Kind multiface = Multiface::Kind::One;
  std::vector<std::uint8_t> multiface_rom;
  bool multiface_switch = true;
  // Currah's MicroSpeech, fitted when both ROMs are given: its own 2K and the SP0256-AL2's
  std::vector<std::uint8_t> currah_rom;
  std::vector<std::uint8_t> sp0256_rom;
  bool zx_printer = false;  // Sinclair's ZX Printer
  bool compatible = false;  // a Byte's button "Совмест.": the ROM more like Sinclair's
  bool later_board = false; // a Profi's: the disk controller's ports elsewhere, and the clock's
  bool turbo = false;       // an ATM Turbo 1's front panel switch at 7 MHz
  emu::MessageSink message;  // on-screen notices; may be empty
};

// Everything common to the Spectrum models: the CPU and its contention, the ULA, memory banks
// and paging state, the keyboard, joysticks, beeper, AY, tape and disk, and the frame loop. Each
// model supplies its memory map and port decoding (ZXHawk's class structure, kept so fixes can be
// carried between the two).
class SpectrumBase {
public:
  explicit SpectrumBase(const MachineConfig& config);
  virtual ~SpectrumBase() = default;
  SpectrumBase(const SpectrumBase&) = delete;
  SpectrumBase& operator=(const SpectrumBase&) = delete;

  [[nodiscard]] MachineType type() const { return config_.type; }
  [[nodiscard]] const MachineConfig& config() const { return config_; }
  // What the machine printed this frame: the +2A/+3's Centronics port, then the +D's or DISCiPLE's (output only,
  // cleared as a frame starts; never part of the state).
  [[nodiscard]] std::span<const std::uint8_t> printed() const { return printed_; }
  static constexpr std::size_t kPrintedRoom = 32768;
  // the ZX Printer, when fitted: the rows of dots it finished this frame (devices::ZxPrinter::kRowBytes each)
  [[nodiscard]] const devices::ZxPrinter* zx_printer() const { return zxp_.get(); }
  // Paul Farrow's banked Interface 2 cartridge in the port (or none): over the machine's ROM while paged in (the
  // machine's ROM stays the machine's own; the interfaces that page over a ROM page over it too)
  void set_zxc(std::unique_ptr<ZxcCartridge> cartridge) {
    zxc_ = std::move(cartridge);
    interfaces_ = fitted_interfaces_ || zxc_ != nullptr;
  }
  [[nodiscard]] const ZxcCartridge* zxc() const { return zxc_.get(); }
  [[nodiscard]] Cpu& cpu() { return cpu_; }
  [[nodiscard]] const Cpu& cpu() const { return cpu_; }
  [[nodiscard]] Ula& ula() { return *ula_; }
  [[nodiscard]] const Ula& ula() const { return *ula_; }
  [[nodiscard]] Keyboard& keyboard() { return keyboard_; }
  [[nodiscard]] Datacorder& tape() { return *tape_; }
  [[nodiscard]] FloppyController* disk() { return disk_.get(); }
  [[nodiscard]] MgtInterface* mgt() { return mgt_.get(); }
  [[nodiscard]] const MgtInterface* mgt() const { return mgt_.get(); }
  [[nodiscard]] Interface1* interface1() { return if1_.get(); }
  // The interface's snapshot button: the Z80's NMI (held while pressed).
  // The disk interface's snapshot button: the NMI (the Didaktik's shares its NMI with its controller: OnInstructionEnd)
  void set_snapshot_button(bool pressed) {
    if (fdc_nmi_) {
      mgt_->set_button(pressed);
    } else {
      snapshot_nmi_ = pressed;
      cpu_.SetNonMaskableInterrupt(snapshot_nmi_ || (mf_ != nullptr && mf_->nmi()));
    }
  }
  // The Multiface's red button (its NMI shares the line with a disk interface's snapshot button and controller).
  void set_multiface_button(bool pressed) {
    mf_->set_button(pressed);
    if (!fdc_nmi_) {
      cpu_.SetNonMaskableInterrupt(snapshot_nmi_ || mf_->nmi());
    }
  }
  [[nodiscard]] const Multiface* multiface() const { return mf_.get(); }
  [[nodiscard]] const CurrahSpeech* currah() const { return speech_.get(); }
  [[nodiscard]] devices::Ay3891x* ay() { return ay_ ? &*ay_ : nullptr; }
  [[nodiscard]] const devices::Ay3891x* ay() const { return ay_ ? &*ay_ : nullptr; }
  [[nodiscard]] int ay_clock_hz() const { return ay_clock_hz_; }

  // A VGM log (emu::SoundChipLog): while on, the frame's AY writes at their T-states, and the frame's
  // length. Room for them is set aside by the core when logging starts. Not state.
  bool chip_logging = false;
  std::vector<emu::SoundChipLog::Write> chip_log;
  std::uint32_t chip_log_frame_cycles = 0;
  [[nodiscard]] std::span<const Joystick> joysticks() const { return joysticks_; }

  // The firmware: one image holding the model's ROMs back to back.
  virtual void init_rom(std::span<const std::uint8_t> rom) = 0;

  // ---- one frame ----
  struct Controls;  // the control indices, set by the core (see zx_spectrum.cpp)
  void execute_frame(const emu::InputFrame& input, const Controls& controls);
  [[nodiscard]] std::span<const std::int16_t> audio() const { return audio_; }
  [[nodiscard]] bool input_read() const { return input_read_; }
  int frame_count = 0;
  bool kempston_mouse = false;  // a Kempston mouse fitted (the sync setting)
  // Cheetah's SpecDrum: an 8-bit DAC written at port &DF (sound only: a cosmetic setting), and its volume
  bool specdrum = false;
  void set_specdrum_volume(int volume) { specdrum_dac_.set_volume(volume); }
  void specdrum_write(std::uint16_t port, std::uint8_t value) {
    const auto time = static_cast<std::uint32_t>(std::max<std::int64_t>(current_frame_cycle(), 0));
    if (specdrum && (port & 0xFF) == 0xDF) {
      specdrum_dac_.set_both(synth_, time, value);
    }
    // the Russian clones' DACs: the Covox, mono at #FB; the Soundrive, #0F and #1F left, #4F and #5F right
    if (covox == Covox::Mono && (port & 0xFF) == 0xFB) {
      covox_dac_[0].set_both(synth_, time, value);
    } else if (covox == Covox::Soundrive) {
      switch (port & 0xFF) {
        case 0x0F: covox_dac_[0].set_left(synth_, time, value); break;
        case 0x1F: covox_dac_[1].set_left(synth_, time, value); break;
        case 0x4F: covox_dac_[0].set_right(synth_, time, value); break;
        case 0x5F: covox_dac_[1].set_right(synth_, time, value); break;
        default: break;
      }
    }
  }
  enum class Covox { None, Mono, Soundrive };
  Covox covox = Covox::None;
  void set_covox_volume(int volume) {
    for (auto& d : covox_dac_) {
      d.set_volume(volume);
    }
  }

  [[nodiscard]] std::int64_t current_frame_cycle() const { return cpu_.TotalExecutedCycles - last_frame_start_cpu_tick_; }
  // Which T-states of an I/O access to `port` the ULA contends: bit t for T-state t (1-4).
  [[nodiscard]] int io_contention_mask(std::uint16_t port) const;

  virtual void hard_reset();
  // whether a reset (and power-on) leaves the Beta interface's TR-DOS ROM paged in (the Pentagon's /RESET sets
  // its DOS flip-flop)
  [[nodiscard]] virtual bool dos_at_reset() const { return false; }
  virtual void soft_reset();
  // What the Reset and Power buttons do before ZXHawk's resets: the Z80's /RESET, and the latches
  // and the disk controller wired to the same line. Power-on (construction) does not need it.
  virtual void reset_line();

  // ---- memory (ZXHawk's names in comments) ----
  [[nodiscard]] std::uint8_t read_memory_mapped(std::uint16_t addr) {  // ReadMemoryMapped
    if (interfaces_) [[unlikely]] {
      return read_with_interface(addr);
    }
    return read_map_[0] == nullptr ? read_memory(addr) : read_map_[addr >> 14][addr & 0x3FFF];
  }
  // What the CPU would read, without being a read: no disk interface pages in or out (for the code
  // that looks at the machine's memory - loader acceleration, flash loading, traps).
  [[nodiscard]] std::uint8_t peek_memory(std::uint16_t addr) {
    if (mf_ != nullptr && addr < 0x4000 && mf_->paged()) [[unlikely]] {
      return mf_->read(addr);
    }
    if (speech_ != nullptr && addr < 0x4000 && speech_->paged()) [[unlikely]] {
      return speech_->peek(addr);
    }
    if (mgt_ != nullptr && addr < 0x4000 && mgt_->paged()) [[unlikely]] {
      return mgt_->peek(addr);
    }
    if (if1_ != nullptr && addr < 0x4000 && if1_->paged()) [[unlikely]] {
      return if1_->peek(addr);
    }
    if (beta128_ && addr < 0x4000 && trdos_paged) [[unlikely]] {
      return beta128_rom_[addr];
    }
    if (zxc_ != nullptr && addr < 0x4000 && zxc_->paged()) [[unlikely]] {
      return zxc_->peek(addr);
    }
    return read_map_[0] == nullptr ? read_memory(addr) : read_map_[addr >> 14][addr & 0x3FFF];
  }
  void write_memory_mapped(std::uint16_t addr, std::uint8_t value) {  // WriteMemoryMapped
    if (zxc_ != nullptr && addr < 0x4000) [[unlikely]] {
      zxc_->write(addr, value, cpu_.TotalExecutedCycles);  // (its flash, and its latch: it sees every access)
    }
    if (mf_ != nullptr && addr < 0x4000 && mf_->paged()) [[unlikely]] {
      mf_->write(addr, value);  // (its RAM; its ROM ignores it)
      return;
    }
    if (speech_ != nullptr && addr < 0x4000 && speech_->paged()) [[unlikely]] {
      speech_->write(addr, value, speech_cycle(), synth_);  // (the chip's addresses; its ROM ignores the rest)
      return;
    }
    if (if1_ != nullptr && addr < 0x4000 && if1_->paged()) [[unlikely]] {
      if1_->write(addr, value);  // (ICE Felix's has RAM; ROM ignores it)
      return;
    }
    if (mgt_ != nullptr && addr < 0x4000 && mgt_->paged()) [[unlikely]] {
      mgt_->write(addr, value);
      return;
    }
    ula_->catch_up();  // the picture so far, drawn from memory as it was
    if (write_map_valid_) {
      if (auto* bank = write_map_[addr >> 14]) {
        bank[addr & 0x3FFF] = value;
      }
      return;
    }
    write_memory(addr, value);
  }
  [[nodiscard]] virtual std::uint8_t read_bus(std::uint16_t addr) = 0;  // no side effects (debuggers)
  virtual void write_bus(std::uint16_t addr, std::uint8_t value) = 0;
  [[nodiscard]] virtual std::uint8_t read_memory(std::uint16_t addr) { return read_bus(addr); }
  virtual void write_memory(std::uint16_t addr, std::uint8_t value) { write_bus(addr, value); }
  [[nodiscard]] virtual std::uint8_t fetch_screen_memory(std::uint16_t addr) {
    return read_bus(static_cast<std::uint16_t>((addr & 0x3FFF) + 0x4000));
  }
  [[nodiscard]] virtual bool is_contended(std::uint16_t addr) const = 0;
  [[nodiscard]] virtual bool contended_bank_paged() const = 0;
  // ULA snow with I at &C0-&FF on the 128 (a contended bank paged at &C000): the bank its snowed
  // pair comes from. As ESPectrum: 1 or 3 with bank 1 or 3 paged, 5 or 7 with 5 or 7 (by the screen).
  [[nodiscard]] virtual std::size_t snow_bank_for_c000() const { return 5; }
  [[nodiscard]] virtual bool is_in_48k_mode() const { return paging_disabled; }
  virtual void rebuild_memory_map();
  virtual void trap_trdos(std::uint16_t) {}
  // As the CPU takes an NMI (Fuse's z80_nmi): a Beta interface pages TR-DOS in, so the NMI runs TR-DOS's &0066 (the
  // Beta 128's "magic" button); the Scorpion pages in ROM 2, its service monitor.
  virtual void on_nmi() {
    if (beta128_) {
      trdos_paged = true;
    }
  }
  [[nodiscard]] virtual std::uint8_t push_bus() { return 0xFF; }
  // Draws the picture's frame cycles `from` to `to`, on the machines whose video isn't a ULA's (Ula::Canvas).
  virtual void draw_picture(const Ula::Canvas& /*canvas*/, int /*from*/, int /*to*/) {}
  // The machine as a snapshot of a Spectrum expects it, after its reset: BASIC's ROM in, a Spectrum's map and screen.
  virtual void prepare_for_snapshot() {}
  // As the CPU accepts an interrupt (called on the Inves and the ATM Turbos only).
  virtual void on_interrupt() {}
  // An M1 cycle has read `opcode`; R isn't stepped yet.
  virtual void on_opcode(std::uint8_t /*opcode*/) {}
  // Before the interrupt is sampled.
  virtual void on_instruction_end() {}

  // ---- ports ----
  [[nodiscard]] virtual std::uint8_t read_port(std::uint16_t port) = 0;
  virtual void write_port(std::uint16_t port, std::uint8_t value) = 0;
  // Told of every OUT before it happens (ExecHooks::set_port_write_hook); not part of the state.
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook;
  // Told of the CPU's data reads and writes (ExecHooks::set_ram_access_hook); not part of the state.
  std::function<void(std::uint64_t, bool)> mem_access_hook;

  // ---- media ----
  void insert_tape(std::vector<devices::TapeBlock> blocks) { tape_->load(std::move(blocks)); }
  void eject_tape() { tape_->eject(); }
  // Loads a snapshot over a freshly reset machine. Throws std::runtime_error if this model cannot
  // run it (a 128K snapshot on a 48K).
  void apply_snapshot(const Snapshot& snapshot);
  // Draws the whole picture from memory now (after a snapshot, before a frame has run).
  void draw_screen_now();
  // A snapshot of the running machine, taken at the next instruction boundary in RAM (frames end
  // inside instructions; see CpuLink::OnExecFetch): request_capture() readies it - outside run_frame, where it can allocate - and
  // the next opcode fetch fills it in. Nothing about the emulation changes, so it is not in the state.
  void request_capture();
  [[nodiscard]] std::optional<Snapshot> take_capture();  // once filled in (then cleared)
  // The same without allocating, for use while frames run: rearm reuses the buffers of the last
  // request_capture(); copy_capture copies a filled-in capture into `out` (same sizes: no allocation).
  void rearm_capture();
  [[nodiscard]] bool capture_ready() const { return capture_ready_; }
  bool copy_capture(Snapshot& out);
  void capture_now(std::uint16_t pc);
  // The Timex machines' own (machine/timex.h): the cartridge connector, or nullptr on a machine without one; port &F4;
  // both ports as a snapshot has them; and what only they have in their state.
  [[nodiscard]] virtual TimexDock* dock() { return nullptr; }
  [[nodiscard]] virtual std::uint8_t horizontal_select() const { return 0; }
  // The IDE interface of an ATM Turbo 2, or nullptr.
  [[nodiscard]] virtual devices::AtaDevice* ata() { return nullptr; }
  virtual void restore_timex(std::uint8_t /*horizontal_select*/, std::uint8_t /*display_control*/) {}
  virtual void sync_model_state(emu::StateArchive& /*ar*/) {}
  virtual void end_model_sound() {} // the frame's sound is about to be taken
  bool capture_pending_ = false;
  bool capture_anywhere_ = false;  // an RZX recording's start: in ROM too

  // ---- flash loading (hardware/flash_load.h) and loader acceleration (hardware/loader_accel.h) ----
  bool flash_load_ = false;
  std::uint16_t flash_trap_ = 0x056B;  // LD-BYTES's first RET NZ (the 2068s' is in their EXROM)
  bool accel_pending_ = false;  // an edge taken: at the next fetch, the loader's loop is left
  void apply_accel() {
    accel_pending_ = false;
    tape_->accel().apply(*this);
  }
  void note_flash_load(int block) {
    ++flash_loads_;
    last_flash_block_ = block;
  }
  // Blocks flash-loaded since power-on, and the last of them (not state: what a host watching the
  // tape needs to know).
  [[nodiscard]] std::uint64_t flash_loads() const { return flash_loads_; }
  [[nodiscard]] int last_flash_block() const { return last_flash_block_; }

  // ---- RZX input recordings (media/rzx.h) ----
  // Playing, each frame ends with an interrupt after the recording's opcode fetches, not at the
  // ULA's own time, and every port read returns the recorded value (the hardware is not read).
  // Recording, each frame's fetches and port values are kept for the core to collect between frames.
  // The buffers are set up outside run_frame.
  enum class RzxMode : std::uint8_t { Off, Playing, Recording };
  RzxMode rzx_mode = RzxMode::Off;
  // playing: the frame (set before it runs)
  std::span<const std::uint8_t> rzx_in;
  std::uint16_t rzx_fetches = 0;
  std::uint32_t rzx_next_fetches = 0xFFFFFFFF;  // the frame after's (none: more than any)
  std::uint32_t rzx_in_pos = 0;
  bool rzx_ran_out = false;  // more port reads than the frame recorded: playback is out of step
  // a value read first, before the frame's own (SPIN 0.5 put a read just after a frame's end in it)
  bool rzx_carry = false;
  std::uint8_t rzx_carry_value = 0;
  // recording: from the start snapshot (start_rzx_recording) on, or from a frame just played
  // (continue_rzx_recording: no snapshot, the next frame counts from here)
  void start_rzx_recording();
  void continue_rzx_recording();
  // Playing ends here (stopped, finished or out of step): the interrupt it offered is withdrawn,
  // and the ULA raises its own again.
  void end_rzx_playback();
  std::vector<std::uint8_t> rzx_rec;  // this frame's port values; 65535 at most
  std::uint32_t rzx_rec_count = 0;
  // the RZX frames that ended in the frame just run: each one's fetches, and how many of rzx_rec's
  // values were read by then (the rest are the next's)
  struct RzxFrameEnd {
    std::uint16_t fetches = 0;
    std::uint32_t values = 0;
  };
  std::array<RzxFrameEnd, 4> rzx_rec_ends{};
  std::size_t rzx_rec_splits = 0;
  bool rzx_split_pending = false;     // the interrupt is raised: the RZX frame ends at the next boundary
  bool rzx_late_pending = false;      // it wasn't taken there: a frame also ends where it is taken
  bool rzx_int_offered = false;       // playing: the interrupt is offered at this boundary only
  bool rzx_int_retry = false;         // playing: offered again at the next boundary (after an EI)
  bool rzx_rec_started = false;       // the snapshot is taken: frames count from it
  bool rzx_rec_overflow = false;      // a frame read more ports than a recording can hold
  bool rzx_forced = false;            // playing: this frame's interrupt has been raised
  bool rzx_iff1_at_end = false;       // playing: IFF1 at the frame's end, before its interrupt is taken
  // At an instruction boundary: playing, the recorded interrupt once the frame's fetches are done;
  // recording, the end of an RZX frame (the interrupt is sampled here, where a player raises it).
  void rzx_boundary();
  bool rzx_restart_segment = false;   // a reset: the next segment starts from a new snapshot
  std::uint8_t rzx_read_port(std::uint16_t port);
  void rzx_reset();

  void sync_state(emu::StateArchive& ar);

  // Settings that change at runtime.
  virtual void set_volumes(int ear, int tape, int ay);
  void set_ay_pan(devices::Ay3891x::Pan pan);

  // ---- state shared with the models (ZXHawk's fields) ----
  std::array<std::array<std::uint8_t, 0x4000>, 4> rom{};
  std::array<std::array<std::uint8_t, 0x4000>, 8> ram{};
  std::array<std::array<std::uint8_t, 0x4000>, 8> ram_high{};  // the Scorpion's pages 8-15 (port &1FFD bit 4)
  std::vector<std::array<std::uint8_t, 0x4000>> ram_extended;  // the ATM Turbo's pages 16 up
  // RAM page n: 0-7 as the 128's, 8-15 the Scorpion's upper 128K, then ram_extended
  [[nodiscard]] std::array<std::uint8_t, 0x4000>& ram_page(int n) {
    return n < 8    ? ram[static_cast<std::size_t>(n)]
           : n < 16 ? ram_high[static_cast<std::size_t>(n - 8)]
                    : ram_extended[static_cast<std::size_t>(n - 16)];
  }
  // 16K pages of RAM that ram_page has.
  [[nodiscard]] int ram_pages() const { return ram_extended.empty() ? 16 : 16 + static_cast<int>(ram_extended.size()); }
  // A 48K's layout: the first of the two RAM banks at &8000 and &C000 (the Didaktik Gama has two such pairs).
  std::size_t upper_banks_at = 1;
  bool shadow_paged = false;    // SHADOWPaged: the screen comes from bank 7 (locking 7FFD keeps it, as Fuse does)
  // A .scr's 6912 bytes into the screen being shown (bank 7 while the 128's shadow screen is, else &4000 as the CPU sees it)
  void load_screen(std::span<const std::uint8_t> screen) {
    for (std::size_t i = 0; i < screen.size() && i < 0x4000; ++i) {
      if (shadow_paged) {
        ram[7][i] = screen[i];
      } else {
        write_bus(static_cast<std::uint16_t>(0x4000 + i), screen[i]);
      }
    }
  }
  bool trdos_paged = false;     // TRDOSPaged (Pentagon)
  int ram_paged = 0;            // RAMPaged: the bank at &C000
  bool paging_disabled = false; // PagingDisabled
  int rom_paged = 0;            // ROMPaged
  bool rom_high = false;        // ROMhigh (+2A/+3)
  bool rom_low = false;         // ROMlow (+2A/+3)
  bool special_paging_mode = false;
  int paging_configuration = 0;
  std::uint8_t last_contended_read_byte = 0;
  std::uint8_t last_7ffd = 0, last_fe = 0, last_1ffd = 0;
  std::uint8_t last_ula_out_byte = 0;
  bool printer_port_strobe = false;
  std::uint8_t printer_data = 0;  // the +2A/+3's Centronics data latch (&0FFD)
  std::vector<std::uint8_t> printed_;
  std::array<bool, 4> page_contended{};
  bool input_read_ = false;  // InputRead: the frame read the keyboard or joystick

  // CPU monitor (contention)
  std::uint16_t last_port_addr = 0;
  bool next_mem_read_contended = false;

  void message(const std::string& text) const {
    if (config_.message) {
      config_.message(text);
    }
  }

protected:
  static constexpr int BORDER_BIT = 0x07;
  static constexpr int EAR_BIT = 0x10;

  void rebuild_page_contention();
  // Port &FE output: border, beeper and the tape's MIC/EAR.
  void ula_out(std::uint16_t port, std::uint8_t value);
  // The AY on 128K-era machines: &FFFD selects (and reads), &BFFD writes.
  bool ay_read_port(std::uint16_t port, int& value);
  bool ay_write_port(std::uint16_t port, std::uint8_t value);
  void ay_data_write(std::uint8_t value);  // a write to the selected register, logged
  // The 16K's and 48K's add-on AY, if one is fitted: true if the port is its.
  bool ay_interface_read(std::uint16_t port, std::uint8_t& value);
  bool ay_interface_write(std::uint16_t port, std::uint8_t value);
  [[nodiscard]] const Joystick* kempston() const;
  // The Fuller Box's joystick at port &7F (a joystick set to Fuller): true if `port` is its.
  bool fuller_read(std::uint16_t port, std::uint8_t& value) {
    if ((port & 0xFF) != 0x7F) {
      return false;
    }
    for (const auto& j : joysticks_) {
      if (j.type() == JoystickType::Fuller) {
        input_read_ = true;
        value = static_cast<std::uint8_t>(~j.line());
        return true;
      }
    }
    return false;
  }
  // The Kempston mouse (when fitted): its ports, &FADF the buttons (0 pressed: bit 0 right, 1 left, 2 middle),
  // &FBDF X (counting up to the right), &FFDF Y (up as the mouse moves up), decoded by the low byte &DF and A8/A10
  // (Fuse's decode within it, the low byte kept from the Kempston joystick's &1F). True if `port` is one.
  bool kempston_mouse_read(std::uint16_t port, std::uint8_t& value) {
    if (!kempston_mouse || (port & 0xFF) != 0xDF) {
      return false;
    }
    input_read_ = true;
    value = (port & 0x0100) == 0 ? mouse_buttons_ : (port & 0x0400) == 0 ? mouse_x_ : mouse_y_;
    return true;
  }
  // The keys of the controller that aren't in the 40-key matrix, each frame: start_extended_keys, then
  // press_extended_key for each one held, then finish_extended_keys. A Spectrum's press matrix keys; some clones have
  // keys of their own.
  virtual void start_extended_keys() {}
  virtual void press_extended_key(const std::string& name) { keyboard_.press_extended(name); }
  virtual void finish_extended_keys() {}

  // Extra clocks for each of the CPU's cycles: 1 on a machine counted in 7 MHz clocks while it runs at 3.5 MHz.
  int extra_clocks_per_cycle_ = 0;
  std::uint32_t even_fetches_from_ = 0x10000; // the address from which instructions start on even T-states
  bool traps_fetches_ = false;     // trap_trdos sees each instruction's first fetch
  bool hears_interrupts_ = false;  // on_interrupt is called
  bool hears_opcodes_ = false;     // on_opcode is called
  bool hears_instructions_ = false;  // on_instruction_end is called

  void zero_ram();
  void reset_cpu(bool full);

  // Fast paths: per 16K page, the bank to read and write, or null (read: model logic; write: ROM).
  std::array<std::uint8_t*, 4> read_map_{};
  std::array<std::uint8_t*, 4> write_map_{};
  bool write_map_valid_ = false;

  MachineConfig config_;
  Cpu cpu_;
  std::unique_ptr<Ula> ula_;
  Keyboard keyboard_;
  std::vector<Joystick> joysticks_;
  devices::StereoSynth synth_;
  devices::OneBitBeeper beeper_{"SystemBuzzer"};
  devices::OneBitBeeper tape_beeper_{"TapeBuzzer"};
  std::optional<devices::Ay3891x> ay_;
  std::optional<devices::Ay3891x> ay2_;  // TurboSound's second chip
  int ay_active_ = 0;                    // ... and which the ports reach
  [[nodiscard]] devices::Ay3891x& active_ay() { return ay_active_ != 0 && ay2_ ? *ay2_ : *ay_; }
  devices::Dac8 specdrum_dac_{"specdrum"};
  std::array<devices::Dac8, 2> covox_dac_{devices::Dac8("covox_a"), devices::Dac8("covox_b")};
  int ay_clock_hz_ = 0;
  std::unique_ptr<Datacorder> tape_;
  std::unique_ptr<FloppyController> disk_;
  std::unique_ptr<MgtInterface> mgt_;
  std::unique_ptr<Interface1> if1_;
  std::unique_ptr<Multiface> mf_;  // over every other interface while paged
  std::unique_ptr<CurrahSpeech> speech_;  // Currah's MicroSpeech
  std::unique_ptr<devices::ZxPrinter> zxp_;        // the ZX Printer
  std::unique_ptr<ZxcCartridge> zxc_;     // a ZXC2/3/4 Interface 2 cartridge
  // the cycle into the frame for the speech chip (whose output is timed in the frame, as the DACs' are)
  [[nodiscard]] int speech_cycle() const {
    return static_cast<int>(std::clamp<std::int64_t>(current_frame_cycle(), 0, ula_->frame_length()));
  }
  bool snapshot_nmi_ = false;      // the snapshot button's hold on the NMI (without a controller on it)
  // the Beta 128 interface on a 48K, 128 or +2: TR-DOS paged in (trdos_paged) by an opcode fetch from &3D00-&3DFF
  // while the 48 BASIC ROM is in, out by one from RAM (&4000 up); its WD1793 is disk_, answering only while paged
  bool beta128_ = false;
  bool opus_ = false;     // the Opus Discovery (mgt_): pages after the fetch
  bool fdc_nmi_ = false;  // the Opus or the Didaktik 80 (mgt_): its controller drives the NMI
  std::vector<std::uint8_t> beta128_rom_;
  void beta128_fetch(std::uint16_t addr);
  // any interface that pages its ROM over the Spectrum's (the slow path for reads)
  bool interfaces_ = false;
  bool fitted_interfaces_ = false;  // (interfaces_ but for a ZXC cartridge, which comes and goes)
  std::unique_ptr<devices::SerialPrinter> serial_printer_;  // the printer on the RS232 port

  // ULA snow (Ula::refresh_cycle): the Z80 calls FetchMemory at T3 of every M1, first ones after
  // OnExecFetch, before R steps; a prefixed opcode's second M1 after R has stepped (FetchCount with
  // it). FetchMemory for a DDCB opcode, no M1, steps neither. A halted CPU's NOPs step FetchCount
  // without a fetch (execute_cycle).
  void on_opcode_fetch();
  void refresh_at(std::int64_t t4, std::uint8_t r);
  bool exec_fetch_ = false;
  std::uint32_t fetch_count_seen_ = 0;

private:
  friend struct CpuLink;
  // A read with a disk interface fitted: the +D's paging reads, then its memory over the ROM.
  std::uint8_t read_with_interface(std::uint16_t addr);
  std::uint8_t read_interfaces(std::uint16_t addr);
  std::uint8_t read_hardware(std::uint16_t a);  // IN, after the Multiface
  std::optional<Snapshot> capture_;
  bool capture_ready_ = false;
  friend class Datacorder;
  friend struct CpuLink;
  std::uint64_t flash_loads_ = 0;
  int last_flash_block_ = -1;
  void execute_cycle();  // CPUMonitor.ExecuteCycle
  std::uint16_t busrq_address(std::uint16_t busrq) const;
  bool check_io(std::uint16_t busrq);
  bool io_cycle_contended(int t) const;
  void poll_input(const emu::InputFrame& input, const Controls& controls);

  int overflow_ = 0;
  std::uint8_t mouse_x_ = 0, mouse_y_ = 0, mouse_buttons_ = 0xFF;  // the Kempston mouse
  std::int64_t last_frame_start_cpu_tick_ = 0;
  std::span<const std::int16_t> audio_;
  // edge detection for the one-shot controls
  std::array<bool, 16> pressed_{};
};

// The control indices of the core's ControllerDefinition, resolved once.
struct SpectrumBase::Controls {
  std::array<int, 40> matrix{};                 // per Keyboard::kMatrix entry
  std::vector<std::pair<int, std::string>> extended;  // "Key Delete" etc.
  std::array<std::array<int, 5>, 3> joystick{};  // per joystick, in its button order
  int play = -1, stop = -1, rtz = -1, next_block = -1, prev_block = -1, tape_status = -1, record = -1;
  int power = -1, reset = -1, disk_status = -1;
  int mouse_x = -1, mouse_y = -1;           // the Kempston mouse's axes (movement a frame), when fitted
  std::array<int, 3> mouse_buttons{-1, -1, -1};  // left, right, middle
};

// ---- the CPU link ----

inline std::uint8_t CpuLink::FetchMemory(std::uint16_t a) {
  m->on_opcode_fetch();
  const std::uint8_t opcode = m->read_memory_mapped(a);
  if (m->hears_opcodes_) [[unlikely]] {
    m->on_opcode(opcode);
  }
  return opcode;
}
inline std::uint8_t CpuLink::ReadMemory(std::uint16_t a) {
  if (m->mem_access_hook) [[unlikely]] {
    m->mem_access_hook(a, false);
  }
  return m->read_memory_mapped(a);
}
inline void CpuLink::WriteMemory(std::uint16_t a, std::uint8_t v) {
  if (m->mem_access_hook) [[unlikely]] {
    m->mem_access_hook(a, true);
  }
  m->write_memory_mapped(a, v);
}
inline std::uint8_t CpuLink::ReadHardware(std::uint16_t a) {
  if (m->speech_ != nullptr) [[unlikely]] {
    m->speech_->on_in(a);  // the MicroSpeech's ROM toggles on IN from &0038 (the ULA answers it)
  }
  if (m->zxp_ != nullptr && devices::ZxPrinter::decodes(a) && m->rzx_mode != SpectrumBase::RzxMode::Playing) [[unlikely]] {
    // (it drives bits 0, 6 and 7; ANDed with whatever else answers, as Fuse does)
    return static_cast<std::uint8_t>(m->zxp_->read(m->cpu_.TotalExecutedCycles) & m->read_hardware(a));
  }
  if (m->mf_ != nullptr) [[unlikely]] {
    // the Multiface pages on the read and drives the bus with the rest (Fuse ANDs the attached devices' values)
    if (std::uint8_t value = 0xFF; m->mf_->read_port(a, m->last_7ffd, value)) {
      return static_cast<std::uint8_t>(value & m->read_hardware(a));
    }
  }
  return m->read_hardware(a);
}
inline std::uint8_t SpectrumBase::read_hardware(std::uint16_t a) {
  auto* m = this;
  if (m->rzx_mode != SpectrumBase::RzxMode::Off) [[unlikely]] {
    return m->rzx_read_port(a);
  }
  if (m->ula().ulaplus && (a == Ula::kUlaplusRegister || a == Ula::kUlaplusData)) [[unlikely]] {
    return m->ula().ulaplus_read(a);
  }
  if (m->beta128_ && m->trdos_paged) [[unlikely]] {
    if (int result = 0xFF; m->disk_->read_port(a, result)) {
      return static_cast<std::uint8_t>(result);
    }
  }
  if (m->if1_ != nullptr && m->if1_->takes(a)) [[unlikely]] {
    // its ULA's ports (with A0 low the Spectrum's ULA answers too: both drive the bus)
    const auto value = m->if1_->read_port(a);
    return (a & 1) == 0 ? static_cast<std::uint8_t>(value & m->read_port(a)) : value;
  }
  if (m->mgt_ != nullptr) [[unlikely]] {
    std::uint8_t value = 0xFF;
    bool paging = false;
    if (m->mgt_->read_port(a, value, paging)) {
      return value;
    }
    if ((a & 0xFF) == 0x1F) {
      return m->mgt_->joystick_port(m->read_port(a));
    }
  }
  return m->read_port(a);
}
inline void CpuLink::WriteHardware(std::uint16_t a, std::uint8_t v) {
  m->ula().catch_up();  // the picture so far, before the border, the paging or ULA+ change
  if (m->port_write_hook) [[unlikely]] {
    m->port_write_hook(a, v);
  }
  if (m->specdrum || m->covox != SpectrumBase::Covox::None) [[unlikely]] {
    m->specdrum_write(a, v);
  }
  if (m->mf_ != nullptr) [[unlikely]] {
    m->mf_->write_port(a, v);  // (it only listens: the write goes on to the rest)
  }
  if (m->zxp_ != nullptr && devices::ZxPrinter::decodes(a)) [[unlikely]] {
    m->zxp_->write(v, m->cpu_.TotalExecutedCycles);  // (likewise)
  }
  if (m->mgt_ != nullptr) [[unlikely]] {
    bool paging = false;
    if (m->mgt_->write_port(a, v, paging)) {
      return;
    }
  }
  if (m->beta128_ && m->trdos_paged && m->disk_->write_port(a, v)) [[unlikely]] {
    return;
  }
  if (m->if1_ != nullptr && m->if1_->takes(a)) [[unlikely]] {
    m->if1_->write_port(a, v);
    if ((a & 1) != 0) {
      return;  // (A0 low: the Spectrum's ULA takes it as well)
    }
  }
  if (m->ula().ulaplus && (a == Ula::kUlaplusRegister || a == Ula::kUlaplusData)) [[unlikely]] {
    m->ula().ulaplus_write(a, v);
    return;
  }
  m->write_port(a, v);
}
inline std::uint8_t CpuLink::FetchDB() { return m->push_bus(); }
inline void CpuLink::OnInstructionEnd() {
  if (m->hears_instructions_) [[unlikely]] {
    m->on_instruction_end();
  }
  if (m->rzx_mode != SpectrumBase::RzxMode::Off) [[unlikely]] {
    m->rzx_boundary();
  }
  if (m->fdc_nmi_) [[unlikely]] {
    // the Opus's or Didaktik's controller on the NMI line, as it stands at this boundary (a rising edge is taken
    // here), with the Multiface's button
    m->cpu_.SetNonMaskableInterrupt(m->mgt_->nmi_now() || (m->mf_ != nullptr && m->mf_->nmi()));
  }
}
inline void CpuLink::NMICallback() { m->on_nmi(); }
inline void CpuLink::IRQCallback() {
  if (m->hears_interrupts_) [[unlikely]] {
    m->on_interrupt();
  }
}

inline void CpuLink::OnExecFetch(std::uint16_t a) {
  m->exec_fetch_ = true;  // (the fetch that follows is an instruction's first M1; see on_opcode_fetch)
  // The Scorpion's M1 cycles start on even T-states (Fuse's EVEN_M1), and a Leningrad's from RAM: one that would start
  // on an odd one waits a T-state. This is T3 of the M1, which has T1's parity.
  if (a >= m->even_fetches_from_ && (m->current_frame_cycle() & 1) != 0) [[unlikely]] {
    m->cpu_.TotalExecutedCycles += 1;
  }
  // loader acceleration: the edge loop's RET done (PC moves on; the fetch is from there)
  if (m->accel_pending_) [[unlikely]] {
    m->apply_accel();
    return;
  }
  // flash loading: LD-BYTES's first RET NZ (a load moves PC on to the RET its edge finder ends with, fetched next);
  // not while an RZX recording plays or records, whose fetch counts it would upset
  if (a == m->flash_trap_ && m->flash_load_ && m->rzx_mode == SpectrumBase::RzxMode::Off) [[unlikely]] {
    flash_load(*m);
    return;
  }
  // in RAM only: code running in ROM (BASIC, after a loader returns to it) has the 128's ROM addresses
  // on its stack, which a +3's different ROMs would not resume
  if (m->capture_pending_ && (a >= 0x4000 || m->capture_anywhere_)) [[unlikely]] {
    m->capture_now(a);
  }
  if (m->traps_fetches_) {
    m->trap_trdos(a);
  }
  if (m->mgt_ != nullptr) [[unlikely]] {
    m->mgt_->on_fetch(a);  // the DISCiPLE pages in on M1 at its addresses
  }
  if (m->if1_ != nullptr) [[unlikely]] {
    m->if1_->on_fetch(a);  // the Interface 1 pages in on M1 at &0008 and &1708, out after &0700
  }
  if (m->mf_ != nullptr) [[unlikely]] {
    m->mf_->on_fetch(a);  // the Multiface pages in at the red button's NMI (&0066)
  }
  if (m->speech_ != nullptr) [[unlikely]] {
    m->speech_->on_fetch(a);  // the MicroSpeech's ROM toggles at each fetch from &0038 (the interrupt's)
  }
  if (m->beta128_) [[unlikely]] {
    m->beta128_fetch(a);
  }
}

// Builds the model.
[[nodiscard]] std::unique_ptr<SpectrumBase> make_machine(const MachineConfig& config);

} // namespace vitrine::cores::zx
