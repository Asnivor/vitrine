// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:JJ Stacino
// Derived from: MAME src/mame/micronique/hec2hrp.cpp, hec2hrp.h, hec2hrp_m.cpp, hec2hrp_v.cpp (the
//   machines, memory maps, PPI and Disc II wiring, keyboard matrix, SN76477 pin table, palette and
//   video), src/lib/formats/hect_tap.cpp (the Hector/Interact tape), hect_dsk.cpp (the Disc II disk
//   geometries) and hector_minidisc.cpp (the HMD mini-disc geometry); licence: BSD-3-Clause,
//   see licenses/MAME-hector-BSD-3-Clause.txt and THIRD-PARTY-NOTICES.md.
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
//   Vitrine's Core and service interfaces, a master clock with the Z80 clock switching, the Disc II
//   Z80 and uPD765 DMA transfers, the SN76477 and one-bit sound through StereoSynth, tape and disk
//   media slots, savestates, debug services.

#include "cores/hector/hector.h"

#include "common/hash.h"
#include "cores/hector/keyboard.h"
#include "cores/hector/video.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/cpu/i8080/i8080_disassembler.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/sn76477/sn76477.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/controllers/wd1793/wd1793.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/floppy/media/mfm_format.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/hector_tape/hector_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using hector::Keyboard;
using hector::Video;

// The master clock is the least common multiple of the 5 MHz, 4 MHz, 2 MHz and 1.75 MHz CPU
// clocks, so every CPU T-state is a whole number of master ticks: 28 at 5 MHz, 35 at 4 MHz (the
// Disc II), 70 at 2 MHz (the Interact) and 80 at 1.75 MHz.
constexpr std::uint64_t kMasterHz = 140'000'000;
constexpr std::uint64_t kTicks5MHz = kMasterHz / 5'000'000;
constexpr std::uint64_t kTicks4MHz = kMasterHz / 4'000'000;
constexpr std::uint64_t kTicks2MHz = kMasterHz / 2'000'000;
constexpr std::uint64_t kTicks1750kHz = kMasterHz / 1'750'000;
constexpr std::uint64_t kIrqPeriod = kMasterHz / 50; // the 50 Hz keyboard and video interrupt
// The cassette clock MAME sets for its 15,625 Hz counter, starting 100 ms after the machine starts.
constexpr std::uint64_t kCassetteTimerStart = kMasterHz / 10;
constexpr std::uint64_t kCassetteTick = kMasterHz * 64 / 1'000'000;
// The mini-disc's WD1793 is clocked from a 1 MHz crystal.
constexpr std::uint64_t kMiniFdcTick = kMasterHz / 1'000'000;
constexpr int kDisc2ClockHz = 4'000'000;
constexpr int kMainZ80ClockHz = 5'000'000;
constexpr int kSlowZ80ClockHz = 1'750'000;

constexpr double res_k(double k) { return k * 1.0e3; }
constexpr double cap_u(double u) { return u * 1.0e-6; }
constexpr double cap_n(double n) { return n * 1.0e-9; }
constexpr double cap_p(double p) { return p * 1.0e-12; }

enum class Model : int { Interact, Hector1, Hec2hr, Victor, Hec2hrp, Hec2hrx, Hec2Mdhrx, Hec2mx40, Hec2mx80 };

struct ModelInfo {
  const char* id;
  const char* label;
  bool z80;
  int clock_hz;
  int refresh_hz;
  bool reset_hr;     // MAME machine_reset's hector_reset(hr, ...)
  bool reset_hr_key; // MAME m_is_hr: what the Reset key's branch does (and the bank/disc2 reset)
  bool extended;     // banked RAM/ROM (HRX, MX, HRX mini-disc)
  bool has_ppi;
  bool has_disc2;
  bool has_minidisc;
  bool has_bank_switch; // hec2hrp_mem's 0x0800-0x0808 handler (all Z80 models but Hector 1)
  bool mx_mode;
  bool mx80;
  int rom_load_size;
};

constexpr ModelInfo kModels[] = {
    // id, label, z80, clock, refresh, reset_hr, reset_hr_key, extended, ppi, disc2, minidisc, bank switch, mx, mx80, rom
    {"interact", "Interact Family Computer", false, 2'000'000, 60, false, false, false, false, false, false, false,
     false, false, 0x0800},
    {"hector1", "Hector 1", true, 1'750'000, 60, false, false, false, false, false, false, false, false, false,
     0x1000},
    {"hec2hr", "Hector 2HR", true, 5'000'000, 50, true, true, false, true, false, false, true, false, false, 0x1000},
    {"victor", "Victor", true, 5'000'000, 50, true, true, false, true, false, false, true, false, false, 0x1000},
    {"hec2hrp", "Hector 2HR+", true, 5'000'000, 50, true, false, false, true, false, false, true, false, false,
     0x4000},
    {"hec2hrx", "Hector HRX + Disc II", true, 5'000'000, 50, true, false, true, true, true, false, true, false, false,
     0x4000},
    {"hec2mdhrx", "Hector HRX + mini Disc", true, 5'000'000, 50, true, true, true, true, false, true, true, false,
     false,
     0x4000},
    {"hec2mx40", "Hector MX 40c + Disc II", true, 5'000'000, 50, true, true, true, true, true, false, true, true,
     false,
     0x4000},
    {"hec2mx80", "Hector MX 80c + Disc II", true, 5'000'000, 50, true, true, true, true, true, false, true, true,
     true,
     0x4000},
};

Model model_from_string(const std::string& value) {
  for (int i = 0; i < static_cast<int>(std::size(kModels)); ++i) {
    if (value == kModels[i].id) {
      return static_cast<Model>(i);
    }
  }
  throw std::runtime_error("Unknown Hector model: " + value);
}

const ModelInfo& model_info(Model model) { return kModels[static_cast<std::size_t>(model)]; }

std::string lower_extension(std::string_view name) {
  const auto dot = name.rfind('.');
  if (dot == std::string_view::npos) {
    return {};
  }
  std::string ext(name.substr(dot + 1));
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext;
}

// A disk image in a queue: the flux disk, its raw geometry for writing back and a name.
struct DiskMedia {
  std::shared_ptr<devices::FluxDisk> disk;
  int cylinders = 0;
  int sides = 0;
  int sectors = 0;
  int first_sector_id = 0;
  int sector_size = 512;
  bool mini = false;
};

std::string hex_value(unsigned value, int digits) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  std::string out(static_cast<std::size_t>(digits), '0');
  for (int i = 0; i < digits; ++i) {
    out[static_cast<std::size_t>(i)] = kHex[(value >> ((digits - 1 - i) * 4)) & 0xF];
  }
  return out;
}

class Hector;

struct Z80Link {
  Hector* machine_ = nullptr;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};

struct I8080Link {
  Hector* machine_ = nullptr;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, bool interrupt);
};

struct Disc2Link {
  Hector* machine_ = nullptr;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};

struct HectorTapeHost final : devices::TapeHost {
  explicit HectorTapeHost(Hector* machine = nullptr) : machine_(machine) {}
  Hector* machine_ = nullptr;
  [[nodiscard]] std::int64_t total_cycles() const override;
};

struct Disc2FdcHost final : devices::FdcHost {
  explicit Disc2FdcHost(Hector* machine = nullptr) : machine_(machine) {}
  Hector* machine_ = nullptr;
  void on_fdc_interrupt(bool on) override;
  void on_fdc_data_request(bool on) override;
};

class Hector final : public Core,
                     private MemoryDomains,
                     private MediaBay,
                     private OnScreenKeyboard,
                     private DriveLight,
                     private DriveActivity,
                     private DiskInfo,
                     private TapeDeckStatus,
                     private Printer,
                     private Debuggable,
                     private Disassembler,
                     private Tracer,
                     private ExecHooks {
  friend struct Z80Link;
  friend struct I8080Link;
  friend struct Disc2Link;
  friend struct HectorTapeHost;
  friend struct Disc2FdcHost;

public:
  explicit Hector(const CoreCreateParams& params);
  ~Hector() override = default;

  // ---- Core ----
  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_; }
  [[nodiscard]] Rational refresh_rate() const override { return {static_cast<std::uint64_t>(info_.refresh_hz), 1}; }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  AudioView audio() const override { return {audio_}; }
  VideoView video() const override { return video_.view(); }
  void put_settings(const SettingsValues&) override {}

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override;
  void sync_state(StateArchive& archive) override;

  [[nodiscard]] void* query_service(ServiceId id) override;

private:
  using Z80 = devices::Z80<Z80Link>;
  using I8080 = devices::I8080<I8080Link>;
  using Disc2Cpu = devices::Z80<Disc2Link>;

  // ---- timing ----
  [[nodiscard]] std::uint64_t next_frame_end();
  [[nodiscard]] std::uint64_t ticks_per_z80_cycle() const {
    return flag_clk_ || info_.clock_hz == kSlowZ80ClockHz ? kTicks1750kHz : kTicks5MHz; // the Hector 1 has no switch
  }
  [[nodiscard]] std::uint32_t frame_time() const {
    return master_time_ >= frame_start_ ? static_cast<std::uint32_t>(master_time_ - frame_start_) : 0;
  }
  void advance_disc2();
  void advance_mini_fdc();
  void flush_disc2_fdc();

  // ---- reset ----
  void power_on();
  void reset_key();
  void hector_disc2_reset(bool power);
  void init_sn76477();

  // ---- memory and I/O ----
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const;
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address);
  void write_memory(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] bool is_ram_address(std::uint16_t address) const { return address >= 0x4000; }
  [[nodiscard]] std::uint8_t rom_byte(std::uint16_t address) const;
  [[nodiscard]] std::uint8_t in_port(std::uint16_t port);
  void out_port(std::uint16_t port, std::uint8_t value);

  // ---- Disc II ----
  [[nodiscard]] std::uint8_t disc2_read(std::uint16_t address) const;
  void disc2_write(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t disc2_in(std::uint8_t port);
  void disc2_out(std::uint8_t port, std::uint8_t value);
  void update_disc2_lines();
  void hector_disc2_reset_state();

  // ---- mini-disc ----
  void minidisc_control_w(std::uint8_t data);

  // ---- PPI 8255 ----
  [[nodiscard]] std::uint8_t io_8255_r(int offset);
  void io_8255_w(int offset, std::uint8_t value);
  void mx_io_port_w(int offset, std::uint8_t value);

  // ---- the machine's registers ----
  void switch_bank_w(int offset, std::uint8_t data);
  void color_a_w(std::uint8_t data);
  void color_b_w(std::uint8_t data);
  void sn_2000_w(int offset, std::uint8_t data);
  void sn_2800_w(int offset, std::uint8_t data);
  void sn_3000_w(std::uint8_t data);
  void update_state(int address, int value);
  void update_sound();
  void flush_sn();
  [[nodiscard]] std::uint8_t cassette_read();
  [[nodiscard]] std::uint8_t cassette_peek() const;
  [[nodiscard]] std::uint8_t ck_signal() const;
  [[nodiscard]] std::uint8_t keyboard_read(int offset);
  [[nodiscard]] std::uint8_t keyboard_peek(int offset) const;

  // ---- video ----
  void draw_video();

  // ---- tape ----
  void tape_button(int button);
  void load_tape();
  [[nodiscard]] static std::vector<devices::TapeBlock> parse_tape(const std::vector<std::uint8_t>& image,
                                                                  const std::string& name);

  // ---- disks ----
  [[nodiscard]] int drive_of(std::size_t slot) const;
  void load_drive(int drive);
  void load_program();
  [[nodiscard]] static DiskMedia decode_disk(std::vector<std::uint8_t> image, const std::string& name, bool mini);
  [[nodiscard]] static std::vector<std::uint8_t> encode_disk(const DiskMedia& media);

  // ---- services ----
  // MemoryDomains
  std::span<MemoryDomain* const> domains() override {
    return std::span(domains_).first(info_.has_disc2 ? 4U : 3U);
  }
  MemoryDomain* main_memory() override { return &ram_domain_; }
  // MediaBay
  std::span<const MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override;
  void select(std::size_t slot, std::optional<std::size_t> index) override;
  void remove(std::size_t slot, std::size_t index) override;
  std::vector<std::string> queue(std::size_t slot) const override;
  std::optional<std::size_t> current(std::size_t slot) const override;
  std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                       std::span<const NamedFile> files) const override;
  std::optional<Written> written(std::size_t slot, std::size_t index) const override;
  std::optional<BlankTape> blank_tape() const override;
  bool seek(std::size_t slot, std::size_t position) override;
  std::optional<std::size_t> position(std::size_t slot) const override;
  std::optional<bool> write_protected(std::size_t slot) const override;
  bool set_write_protected(std::size_t slot, bool on) override;
  // OnScreenKeyboard
  std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  KeyboardStyle keyboard_style() const override { return {"hector"}; }
  // DriveLight
  bool light_on() const override;
  std::string light_label() const override;
  // DriveActivity
  std::vector<DriveActivity::Drive> drives() const override;
  // DiskInfo
  int disk_drives() const override;
  DiskInfo::Live disk_live(int drive) const override;
  std::optional<DiskInfo::Report> disk_report(int drive) const override;
  // TapeDeckStatus
  std::size_t media_slot() const override { return kTapeSlot; }
  bool loaded() const override { return deck_.loaded(); }
  bool playing() const override { return deck_.playing(); }
  bool tape_recording() const override { return deck_.recording(); }
  int current_block() const override { return deck_.current_block(); }
  std::vector<std::string> blocks() const override;
  double position_seconds() const override { return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000.0; }
  double length_seconds() const override { return static_cast<double>(deck_.length_tstates()) / 3'500'000.0; }
  Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  // Printer
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }
  // Debuggable
  std::vector<RegisterValue> registers() const override;
  bool set_register(std::string_view name, std::uint64_t value) override;
  std::uint64_t total_cycles() const override {
    return z80_model_ ? static_cast<std::uint64_t>(cpu_z80_.TotalExecutedCycles)
                      : static_cast<std::uint64_t>(cpu_8080_.cycles);
  }
  // Disassembler
  std::string cpu_name() const override { return z80_model_ ? "Z80" : "8080"; }
  std::string pc_register() const override { return "PC"; }
  Disassembly disassemble(std::uint64_t address) const override;
  // Tracer
  std::string trace_header() const override;
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override;
  // ExecHooks
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override;
  bool set_step_hook(std::function<void(const Step&)> hook) override;
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override;
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override;
  void hook_cpu();
  void instruction_start_8080(std::uint16_t pc, bool interrupt);
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [this](std::uint16_t address) { return peek_bus(address); };
  }

  static constexpr std::size_t kTapeSlot = 0;

  struct BusDomain final : MemoryDomain {
    Hector* machine_ = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 65536; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return machine_->peek_bus(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_->write_memory(static_cast<std::uint16_t>(address), value);
    }
  };

  Model model_;
  ModelInfo info_;
  bool z80_model_ = false;
  ControllerDefinition controller_;
  Keyboard keyboard_;
  std::vector<std::size_t> tape_buttons_;
  std::size_t reset_button_ = 0;
  std::size_t power_button_ = 0;
  std::array<std::uint8_t, 6> tape_held_{};

  // memory
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_main_;
  std::vector<std::uint8_t> page1_;
  std::vector<std::uint8_t> page2_;
  std::vector<std::uint8_t> hector_vram_;
  std::vector<std::uint8_t> disc2_rom_;
  std::vector<std::uint8_t> disc2_ram_; // the Disc II box's own
  ByteSpanDomain ram_domain_;
  ByteSpanDomain vram_domain_;
  ByteSpanDomain disc2_domain_;
  BusDomain bus_;
  std::array<MemoryDomain*, 4> domains_{&bus_, &ram_domain_, &vram_domain_, &disc2_domain_};

  // CPUs
  Z80Link z80_link_{this};
  I8080Link i8080_link_{this};
  Disc2Link disc2_link_{this};
  Z80 cpu_z80_{z80_link_};
  I8080 cpu_8080_{i8080_link_};
  Disc2Cpu disc2_cpu_{disc2_link_};

  // timing and flags
  std::uint64_t master_time_ = 0;
  std::uint64_t frame_start_ = 0;
  std::uint64_t frame_end_ = 0;
  std::uint64_t frame_rem_ = 0;
  std::uint64_t next_irq_time_ = kIrqPeriod;
  bool irq_pending_ = false;
  FrameCounters counters_{};
  bool polled_ = false;
  bool power_held_ = false;
  bool reset_held_ = false;

  // machine registers
  bool flag_hr_ = false;
  bool flag_clk_ = false;
  bool flag_80c_ = false;
  bool bank_video_ = false;
  int rom_page_ = 0;
  bool bank3_ram_ = false;
  std::uint8_t ppi_a_ = 0, ppi_b_ = 0, ppi_c_h_ = 0, ppi_c_l_ = 0, ppi_cmd_ = 0;
  bool printer_strobe_ = false;
  std::uint8_t state3000_ = 0, oldstate3000_ = 0, oldstate1000_ = 0;
  bool write_cassette_ = false;
  int counter_write_ = 0;
  bool cassette_bit_ = false, cassette_bit_mem_ = false;
  std::uint8_t data_k7_ = 0;
  bool motor_on_ = false;
  std::uint8_t actions_ = 0;
  std::uint8_t pot0_ = 0x40, pot1_ = 0x40;
  std::array<std::uint8_t, 16> au_{};
  std::uint8_t val_mixer_ = 0;
  double pin_value_[29][2]{};

  // Disc II
  std::uint8_t data_r_ready_ = 0, data_w_ready_ = 0, data_read_ = 0, data_write_ = 0;
  bool rnmi_ = false;
  bool disc2_irq_state_ = false, disc2_nmi_state_ = false;
  bool disc2_irq_line_ = false, disc2_nmi_line_ = false;
  std::uint64_t disc2_time_ = 0;
  int disc2_fdc_pending_ = 0;
  bool tc_written_ = false;
  devices::Upd765 upd765_;
  Disc2FdcHost fdc_host_{this};

  // disks
  std::array<devices::FloppyDrive, 2> drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525),
                                              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525)};
  std::array<MediaQueue<DiskMedia>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_{};
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};
  devices::Wd1793 mini_fdc_;
  std::uint64_t mini_fdc_time_ = 0;
  std::vector<MediaSlot> slots_;

  // sound
  devices::StereoSynth synth_;
  devices::Sn76477 sn_{48000};
  devices::OneBitBeeper beeper_{"hector"};
  std::span<const std::int16_t> audio_;

  // printer (output only; the room is reserved so run_frame does not allocate)
  bool printer_fitted_ = false;
  std::vector<std::uint8_t> printed_;
  static constexpr std::size_t kPrintedRoom = 32768;

  // video
  Video video_;

  // tape
  HectorTapeHost tape_link_{this};
  devices::TapeDeck deck_{tape_link_, static_cast<double>(kMasterHz) / 3'500'000.0};
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::size_t program_slot_ = 0;
  MediaQueue<std::vector<std::uint8_t>> programs_;

  // debug hooks
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;
};

// ---- the machine's construction ----

Hector::Hector(const CoreCreateParams& params)
    : model_(model_from_string(params.sync_settings.get_string("model"))), info_(model_info(model_)),
      z80_model_(info_.z80), controller_("Micronique Hector"), keyboard_(controller_, model_ == Model::Interact),
      ram_(0x14000, 0), rom_main_(0x4000, 0xFF), page1_(0x4000, 0xFF), page2_(0x4000, 0xFF), hector_vram_(0x4000, 0),
      disc2_rom_(0x4000, 0xFF), disc2_ram_(info_.has_disc2 ? 0x10000 : 0),
      ram_domain_("RAM", std::span<std::uint8_t>(ram_)),
      vram_domain_("Video RAM", std::span<std::uint8_t>(hector_vram_)),
      disc2_domain_("Disc II RAM", std::span<std::uint8_t>(disc2_ram_)), synth_(2048) {
  bus_.machine_ = this;
  tape_link_.machine_ = this;
  fdc_host_.machine_ = this;
  printer_fitted_ = info_.has_ppi && params.sync_settings.get_bool("printer");
  printed_.reserve(kPrintedRoom);

  const auto fetch = [&](const char* id, std::size_t expected, std::vector<std::uint8_t>& target, std::size_t offset) {
    const auto data = params.firmware ? params.firmware(id) : std::nullopt;
    if (!data) {
      throw std::runtime_error(std::string("The Hector needs its firmware (") + id + "): see the firmware manager.");
    }
    if (data->size() != expected || offset + expected > target.size()) {
      throw std::runtime_error(std::string("The Hector firmware has the wrong size (") + id + ").");
    }
    std::copy(data->begin(), data->end(), target.begin() + static_cast<std::ptrdiff_t>(offset));
  };
  switch (model_) {
  case Model::Interact:
    fetch("hector.interact_interact.rom", 0x0800, rom_main_, 0);
    break;
  case Model::Hector1:
    fetch("hector.hector1_hector1.rom", 0x1000, rom_main_, 0);
    break;
  case Model::Hec2hr:
    fetch("hector.hec2hr_2hr.bin", 0x1000, rom_main_, 0);
    break;
  case Model::Victor:
    fetch("hector.victor_victor.rom", 0x1000, rom_main_, 0);
    break;
  case Model::Hec2hrp:
    fetch("hector.hec2hrp_hector2hrp.rom", 0x4000, rom_main_, 0);
    break;
  case Model::Hec2hrx:
    fetch("hector.hec2hrx_hector2hrx.rom", 0x4000, rom_main_, 0);
    fetch("hector.hec2hrx_d800k.bin", 0x1000, disc2_rom_, 0);
    break;
  case Model::Hec2Mdhrx:
    fetch("hector.hec2mdhrx_mdic1.bin", 0x2000, rom_main_, 0);
    fetch("hector.hec2mdhrx_mdicmb.bin", 0x2000, rom_main_, 0x2000);
    fetch("hector.hec2mdhrx_mdic3.bin", 0x2000, page2_, 0);
    fetch("hector.hec2mdhrx_mdicmb.bin", 0x2000, page2_, 0x2000);
    break;
  case Model::Hec2mx40:
    fetch("hector.hec2mx40_mx40c_page0.rom", 0x4000, rom_main_, 0);
    fetch("hector.hec2mx40_mx40c_page1.rom", 0x4000, page1_, 0);
    fetch("hector.hec2mx40_mx40c_page2.rom", 0x4000, page2_, 0);
    fetch("hector.hec2mx40_d800k.bin", 0x1000, disc2_rom_, 0);
    break;
  case Model::Hec2mx80:
    fetch("hector.hec2mx80_mx80c_page0.rom", 0x4000, rom_main_, 0);
    fetch("hector.hec2mx80_mx80c_page1.rom", 0x4000, page1_, 0);
    fetch("hector.hec2mx80_mx80c_page2.rom", 0x4000, page2_, 0);
    fetch("hector.hec2mx80_d800k.bin", 0x1000, disc2_rom_, 0);
    break;
  }

  // The media slots: the cassette, then the drives the model has.
  slots_.push_back({"tape", "Cassette", {"k7", "cin", "for", "wav", "csw"}});
  if (info_.has_disc2) {
    slots_.push_back({"drive_0", "Drive A", devices::with_flux_extensions({"he2", "he7", "he8", "img"})});
    slots_.push_back({"drive_1", "Drive B", devices::with_flux_extensions({"he2", "he7", "he8", "img"})});
    upd765_.drives = {&drives_[0], &drives_[1], nullptr, nullptr};
    upd765_.configure_timing(kDisc2ClockHz);
    upd765_.host = &fdc_host_;
    upd765_.reset();
  } else if (info_.has_minidisc) {
    slots_.push_back({"drive_0", "Drive", devices::with_flux_extensions({"hmd", "img"})});
    drives_[0].set_profile(devices::FloppyDriveProfile::kFloppy35);
    drives_[0].configure_timing(1'000'000);
    mini_fdc_.drives = {&drives_[0], nullptr, nullptr, nullptr};
    mini_fdc_.paced_reads = true;
    mini_fdc_.configure_timing(1'000'000);
    mini_fdc_.reset();
  }

  program_slot_ = slots_.size();
  slots_.push_back({"program", "Program", {"bin"}});

  for (const char* label :
       {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
    tape_buttons_.push_back(controller_.add_button(label, "Tape"));
  }
  reset_button_ = controller_.add_button("Reset", "Power");
  power_button_ = controller_.add_button("Power", "Power");

  synth_.set_rates(static_cast<double>(kMasterHz), static_cast<double>(kAudioSampleRate));
  beeper_.set_volume(25);
  sn_.set_host_clock(kMasterHz);
  sn_.set_output_scale(12000);

  power_on();
}

void Hector::power_on() {
  std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
  std::fill(disc2_ram_.begin(), disc2_ram_.end(), std::uint8_t{0});
  std::fill(hector_vram_.begin(), hector_vram_.end(), std::uint8_t{0});
  video_.reset_colours();
  ppi_a_ = ppi_b_ = ppi_c_h_ = ppi_c_l_ = ppi_cmd_ = 0;
  printer_strobe_ = false;
  flag_hr_ = info_.reset_hr;
  flag_clk_ = false;
  flag_80c_ = false;
  bank_video_ = false;
  rom_page_ = 0;
  bank3_ram_ = false;
  state3000_ = 0;
  oldstate3000_ = 0;
  oldstate1000_ = 0;
  write_cassette_ = false;
  counter_write_ = 0;
  cassette_bit_ = false;
  cassette_bit_mem_ = false;
  data_k7_ = 0;
  motor_on_ = false;
  actions_ = 0;
  pot0_ = pot1_ = 0x40;
  au_.fill(0);
  val_mixer_ = 0;
  irq_pending_ = false;
  polled_ = false;
  for (auto& drive : drives_) {
    drive.motor_on = false;
    drive.seek_to(0);
  }
  if (deck_.playing() || deck_.recording()) {
    deck_.stop(false);
  }
  init_sn76477();
  sn_.reset();
  beeper_.set_level(synth_, 0, false);
  synth_.clear();
  if (z80_model_) {
    cpu_z80_.Reset();
  } else {
    cpu_8080_.reset();
  }
  if (info_.has_disc2) {
    disc2_time_ = master_time_;
    hector_disc2_reset(true);
  }
  if (info_.has_minidisc) {
    mini_fdc_.reset();
    mini_fdc_time_ = master_time_;
  }
  frame_start_ = master_time_;
  draw_video();
}

void Hector::hector_disc2_reset_state() {
  bank3_ram_ = false;
  data_r_ready_ = 0;
  data_w_ready_ = 0;
  data_read_ = 0;
  data_write_ = 0;
  rnmi_ = false;
  disc2_irq_state_ = false;
  disc2_nmi_state_ = false;
  disc2_irq_line_ = false;
  disc2_nmi_line_ = false;
  disc2_fdc_pending_ = 0;
  tc_written_ = false;
  disc2_cpu_.FlagI = false;
  disc2_cpu_.SetNonMaskableInterrupt(false);
}

void Hector::hector_disc2_reset(bool power) {
  if (power) {
    disc2_cpu_.Reset();
  } else {
    disc2_cpu_.ResetLine();
  }
  upd765_.reset();
  hector_disc2_reset_state();
}

void Hector::reset_key() {
  // MAME hec2hrp_m.cpp keyboard_r's reset key: m_is_hr decides the high-resolution flag and the
  // resets that go with it (banks, the Disc II or the mini-disc's controller).
  if (info_.reset_hr_key) {
    flag_hr_ = true;
    if (info_.extended) {
      bank_video_ = false;
      rom_page_ = 0;
    }
    if (info_.has_disc2) {
      hector_disc2_reset(false);
    }
    if (info_.has_minidisc) {
      mini_fdc_.reset();
      drives_[0].motor_on = false;
    }
  } else {
    flag_hr_ = false;
  }
  flag_80c_ = false;
  flag_clk_ = false;
  write_cassette_ = false;
  counter_write_ = 0;
  irq_pending_ = false;
  if (z80_model_) {
    cpu_z80_.ResetLine();
  } else {
    cpu_8080_.reset();
  }
  draw_video();
}

void Hector::init_sn76477() {
  // MAME hec2hrp_m.cpp init_sn76477: the Hector's resistor and capacitor values, the R/C pairs indexed
  // by the AU lines. Index 0 of each pair is the component without the AU bit, 1 with it.
  pin_value_[7][1] = res_k(680.0);
  pin_value_[7][0] = res_k(252.325);
  pin_value_[8][0] = cap_u(0.47);
  pin_value_[8][1] = cap_u(1.47);
  pin_value_[10][1] = res_k(180.0);
  pin_value_[10][0] = res_k(32.054);
  pin_value_[21][0] = cap_u(0.1);
  pin_value_[21][1] = cap_u(1.1);
  pin_value_[20][1] = res_k(180);
  pin_value_[20][0] = res_k(37.268);
  pin_value_[17][0] = cap_n(47.0);
  pin_value_[17][1] = cap_n(580.0);
  pin_value_[18][1] = res_k(1400.0);
  pin_value_[18][0] = res_k(203.548);
  pin_value_[16][0] = 0.0;
  pin_value_[16][1] = 1.41;
  pin_value_[19][0] = 0.0;
  pin_value_[19][1] = 1.41;
  pin_value_[22][0] = 0;
  pin_value_[22][1] = 1;
  pin_value_[24][1] = res_k(100);
  pin_value_[24][0] = res_k(1000);
  pin_value_[23][0] = 1.0;
  pin_value_[23][1] = 0.0;
  pin_value_[9][0] = 0;
  pin_value_[9][1] = 1;
  pin_value_[11][0] = 128;
  pin_value_[11][1] = 255;
  pin_value_[6][0] = cap_u(0.390);
  pin_value_[6][1] = cap_u(8.60);
  pin_value_[5][1] = res_k(3.30);
  pin_value_[5][0] = res_k(1.76);
  pin_value_[4][0] = res_k(47);
  pin_value_[12][0] = res_k(100);
  pin_value_[3][0] = 0;
  pin_value_[1][0] = 0;
  pin_value_[1][1] = 1;
  pin_value_[28][0] = 0;
  pin_value_[28][1] = 1;
  au_.fill(0);
  val_mixer_ = 0;
}

// ---- timing ----

std::uint64_t Hector::next_frame_end() {
  const auto hz = static_cast<std::uint64_t>(info_.refresh_hz);
  frame_end_ += kMasterHz / hz;
  frame_rem_ += kMasterHz % hz;
  if (frame_rem_ >= hz) {
    frame_rem_ -= hz;
    ++frame_end_;
  }
  return frame_end_;
}

void Hector::flush_disc2_fdc() {
  if (disc2_fdc_pending_ > 0) {
    upd765_.clock(disc2_fdc_pending_);
    disc2_fdc_pending_ = 0;
  }
}

void Hector::advance_disc2() {
  if (!info_.has_disc2) {
    return;
  }
  while (disc2_time_ + kTicks4MHz <= master_time_) {
    disc2_cpu_.FlagI = disc2_irq_line_;
    disc2_cpu_.ExecuteOne();
    disc2_time_ += kTicks4MHz;
    ++disc2_fdc_pending_;
    if (disc2_fdc_pending_ >= 4) {
      upd765_.clock(disc2_fdc_pending_);
      disc2_fdc_pending_ = 0;
    }
  }
}

void Hector::advance_mini_fdc() {
  if (!info_.has_minidisc) {
    return;
  }
  if (mini_fdc_time_ + kMiniFdcTick <= master_time_) {
    const std::uint64_t delta = master_time_ - mini_fdc_time_;
    const int cycles = static_cast<int>(delta / kMiniFdcTick);
    mini_fdc_time_ += static_cast<std::uint64_t>(cycles) * kMiniFdcTick;
    mini_fdc_.clock(cycles);
  }
}

// ---- memory and I/O ----

std::uint8_t Hector::rom_byte(std::uint16_t address) const {
  if (!info_.extended) {
    return rom_main_[address];
  }
  switch (model_) {
  case Model::Hec2Mdhrx:
    return rom_page_ == 0 ? rom_main_[address] : page2_[address];
  case Model::Hec2mx40:
  case Model::Hec2mx80:
    return rom_page_ == 1 ? page1_[address] : rom_page_ == 2 ? page2_[address] : rom_main_[address];
  case Model::Hec2hrx:
    return rom_page_ == 1 ? page1_[address] : rom_page_ == 2 ? page2_[address] : rom_main_[address];
  default:
    return rom_main_[address];
  }
}

std::uint8_t Hector::peek_bus(std::uint16_t address) const {
  if (address == 0x3000) {
    return cassette_peek();
  }
  if (address >= 0x3800 && address <= 0x3807) {
    return keyboard_peek(address - 0x3800);
  }
  if (address < 0x4000) {
    return rom_byte(address);
  }
  if (address >= 0xC000) {
    if (info_.extended) {
      return bank_video_ ? hector_vram_[address - 0xC000] : ram_[0x10000 + (address - 0xC000)];
    }
    if (model_ == Model::Hec2hrp || model_ == Model::Hec2hr || model_ == Model::Victor) {
      return hector_vram_[address - 0xC000];
    }
    return ram_[address];
  }
  return ram_[address];
}

std::uint8_t Hector::read_memory(std::uint16_t address) {
  if (address == 0x3000) {
    return cassette_read();
  }
  if (address >= 0x3800 && address <= 0x3807) {
    return keyboard_read(address - 0x3800);
  }
  if (address < 0x4000) {
    return rom_byte(address);
  }
  if (address >= 0xC000) {
    if (info_.extended) {
      return bank_video_ ? hector_vram_[address - 0xC000] : ram_[0x10000 + (address - 0xC000)];
    }
    if (model_ == Model::Hec2hrp || model_ == Model::Hec2hr || model_ == Model::Victor) {
      return hector_vram_[address - 0xC000];
    }
    return ram_[address];
  }
  return ram_[address];
}

void Hector::write_memory(std::uint16_t address, std::uint8_t value) {
  if (address == 0x1000) {
    color_a_w(value);
    return;
  }
  if (address == 0x1800) {
    color_b_w(value);
    return;
  }
  if (address >= 0x2000 && address <= 0x2003) {
    sn_2000_w(address - 0x2000, value);
    return;
  }
  if (address >= 0x2800 && address <= 0x2803) {
    sn_2800_w(address - 0x2800, value);
    return;
  }
  if (address == 0x3000) {
    sn_3000_w(value);
    return;
  }
  if (address >= 0x3800 && address <= 0x3807) {
    return; // keyboard_w does nothing
  }
  if (info_.has_bank_switch && address >= 0x0800 && address <= 0x0808) {
    switch_bank_w(address - 0x0800, value);
    return;
  }
  if (address < 0x4000) {
    return; // ROM
  }
  if (address >= 0xC000) {
    if (info_.extended) {
      if (bank_video_) {
        hector_vram_[address - 0xC000] = value;
      } else {
        ram_[0x10000 + (address - 0xC000)] = value;
      }
      return;
    }
    if (model_ == Model::Hec2hrp || model_ == Model::Hec2hr || model_ == Model::Victor) {
      hector_vram_[address - 0xC000] = value;
      return;
    }
    ram_[address] = value;
    return;
  }
  ram_[address] = value;
}

std::uint8_t Hector::in_port(std::uint16_t port) {
  const auto low = static_cast<std::uint8_t>(port & 0xFF);
  switch (model_) {
  case Model::Hec2hr:
  case Model::Victor:
  case Model::Hec2hrp:
    return io_8255_r(low & 3);
  case Model::Hec2hrx:
    return low >= 0xF0 ? io_8255_r(low & 3) : 0xFF;
  case Model::Hec2Mdhrx:
    if (low >= 0x04 && low <= 0x07) {
      advance_mini_fdc();
      switch (low & 3) {
      case 0:
        return mini_fdc_.read_status();
      case 1:
        return mini_fdc_.read_track();
      case 2:
        return mini_fdc_.read_sector();
      default:
        return mini_fdc_.read_data();
      }
    }
    if (low >= 0xF0) {
      return io_8255_r(low & 3);
    }
    return 0xFF;
  case Model::Hec2mx40:
  case Model::Hec2mx80:
    if (low >= 0xF0 && low <= 0xF3) {
      return io_8255_r(low & 3);
    }
    return 0xFF;
  default:
    return 0xFF;
  }
}

void Hector::out_port(std::uint16_t port, std::uint8_t value) {
  const auto low = static_cast<std::uint8_t>(port & 0xFF);
  switch (model_) {
  case Model::Hec2hr:
  case Model::Victor:
  case Model::Hec2hrp:
    io_8255_w(low & 3, value);
    break;
  case Model::Hec2hrx:
    if (low >= 0xF0) {
      io_8255_w(low & 3, value);
    }
    break;
  case Model::Hec2Mdhrx:
    if (low >= 0x04 && low <= 0x07) {
      advance_mini_fdc();
      switch (low & 3) {
      case 0:
        mini_fdc_.write_command(value);
        break;
      case 1:
        mini_fdc_.write_track(value);
        break;
      case 2:
        mini_fdc_.write_sector(value);
        break;
      default:
        mini_fdc_.write_data(value);
        break;
      }
    } else if (low == 0x08) {
      minidisc_control_w(value);
    } else if (low >= 0xF0) {
      io_8255_w(low & 3, value);
    }
    break;
  case Model::Hec2mx40:
  case Model::Hec2mx80:
    if (low <= 0xEF) {
      mx_io_port_w(low, value);
    } else if (low <= 0xF3) {
      io_8255_w(low & 3, value);
    }
    break;
  default:
    break;
  }
}

// ---- Disc II ----

std::uint8_t Hector::disc2_read(std::uint16_t address) const {
  if (address < 0x4000) {
    return bank3_ram_ ? disc2_ram_[address] : disc2_rom_[address];
  }
  return disc2_ram_[address];
}

void Hector::disc2_write(std::uint16_t address, std::uint8_t value) {
  if (address < 0x4000) {
    if (bank3_ram_) {
      disc2_ram_[address] = value;
    }
    return;
  }
  disc2_ram_[address] = value;
}

void Hector::update_disc2_lines() {
  const bool irq = disc2_irq_state_ && rnmi_;
  if (irq != disc2_irq_line_) {
    disc2_irq_line_ = irq;
    disc2_cpu_.FlagI = irq;
  }
  const bool nmi = disc2_nmi_state_ && rnmi_;
  if (nmi != disc2_nmi_line_) {
    disc2_nmi_line_ = nmi;
    disc2_cpu_.SetNonMaskableInterrupt(nmi);
  }
}

std::uint8_t Hector::disc2_in(std::uint8_t port) {
  if (port <= 0x0F) {
    bank3_ram_ = true;
    return 0;
  }
  if (port <= 0x2F) {
    return 0; // the 8251 serial port is not fitted
  }
  if (port <= 0x3F) {
    return data_r_ready_;
  }
  if (port <= 0x4F) {
    data_r_ready_ = 0;
    return data_read_;
  }
  if (port <= 0x5F) {
    return data_w_ready_;
  }
  if (port == 0x60) {
    flush_disc2_fdc();
    return upd765_.read_status();
  }
  if (port == 0x61) {
    flush_disc2_fdc();
    return upd765_.read_data();
  }
  if ((port & 0xF0) == 0x70) {
    flush_disc2_fdc();
    return upd765_.dma_read();
  }
  return 0xFF;
}

void Hector::disc2_out(std::uint8_t port, std::uint8_t value) {
  if (port <= 0x0F) {
    bank3_ram_ = true;
    return;
  }
  if (port <= 0x2F) {
    return; // 8251 stub
  }
  if (port <= 0x3F) {
    return;
  }
  if (port <= 0x4F) {
    data_write_ = value;
    data_w_ready_ = 0x80;
    return;
  }
  if (port <= 0x5F) {
    flush_disc2_fdc();
    drives_[0].motor_on = (value & 0x01) != 0;
    drives_[1].motor_on = (value & 0x02) != 0;
    const bool tc = (value & 0x10) != 0;
    if (tc && !tc_written_) {
      upd765_.terminal_count();
    }
    tc_written_ = tc;
    rnmi_ = (value & 0x20) != 0;
    update_disc2_lines();
    return;
  }
  if (port == 0x60) {
    return;
  }
  if (port == 0x61) {
    flush_disc2_fdc();
    upd765_.write_data(value);
    return;
  }
  if ((port & 0xF0) == 0x70) {
    flush_disc2_fdc();
    upd765_.dma_write(value);
  }
}

void Hector::minidisc_control_w(std::uint8_t data) {
  if ((data & 0x40) != 0) {
    drives_[0].motor_on = true;
    mini_fdc_.set_system(0, (data & 0x10) != 0 ? 1 : 0, true);
  } else {
    drives_[0].motor_on = false;
    mini_fdc_.set_system(3, 0, true); // no drive
  }
  // Bit 5: 1 selects the base ROM, 0 the mini-disc page (MAME's minidisc_control_w).
  rom_page_ = (data & 0x20) != 0 ? 0 : 1;
}

// ---- the 8255 PPI ----

std::uint8_t Hector::io_8255_r(int offset) {
  offset &= 3;
  if (offset == 0) {
    return ppi_a_;
  }
  if (offset == 1) {
    return ppi_b_;
  }
  if (offset == 2) {
    std::uint8_t data_l = static_cast<std::uint8_t>(ppi_c_l_ & 0x0F);
    std::uint8_t data_h = static_cast<std::uint8_t>(ppi_c_h_ & 0xF0);
    if ((ppi_cmd_ & 0x01) != 0) {
      data_l = static_cast<std::uint8_t>(ppi_c_l_ & 0x0F);
    }
    if ((ppi_cmd_ & 0x08) != 0) {
      ppi_c_h_ = static_cast<std::uint8_t>(ppi_c_h_ & 0xC0);
      if (data_w_ready_ != 0) {
        ppi_c_h_ = static_cast<std::uint8_t>(ppi_c_h_ + 0x10); // PC4
      }
      if (data_r_ready_ != 0) {
        ppi_c_h_ = static_cast<std::uint8_t>(ppi_c_h_ + 0x20); // PC5
      }
      // PC7: the printer's BUSY, always ready (MAME's): with no printer fitted the bytes go nowhere, and LPRINT
      // does not wait.
      ppi_c_h_ = static_cast<std::uint8_t>(ppi_c_h_ & 0x7F);
      data_h = ppi_c_h_;
    }
    return static_cast<std::uint8_t>(data_l | data_h);
  }
  return 0;
}

void Hector::io_8255_w(int offset, std::uint8_t value) {
  offset &= 3;
  if (offset == 0) {
    ppi_a_ = value; // (the printer's data, and the byte for the Disc II)
  } else if (offset == 1) {
    ppi_b_ = value;
  } else if (offset == 2) {
    if ((ppi_cmd_ & 0x01) == 0) {
      ppi_c_l_ = static_cast<std::uint8_t>(value & 0x0F);
      printer_strobe_ = (ppi_c_l_ & 0x01) != 0;
      // PC1 low: Hector takes the byte the Disc II wrote at port 40.
      if ((ppi_c_l_ & 0x02) == 0) {
        ppi_b_ = data_write_;
        data_w_ready_ = 0;
      }
      // PC2 low: Hector hands its port A byte to the Disc II.
      if ((ppi_c_l_ & 0x04) == 0) {
        data_read_ = ppi_a_;
        data_r_ready_ = 0x08;
      }
    }
    if ((ppi_cmd_ & 0x08) == 0) {
      ppi_c_h_ = static_cast<std::uint8_t>(value & 0xF0);
    }
  } else if ((value & 0x80) != 0) {
    ppi_cmd_ = value;
  } else {
    // A control word with bit 7 clear is the 8255's bit set/reset of port C: the BASIC ROM strobes the printer this
    // way, writing the byte to port A, then setting and clearing PC0 (MAME stores such a word as the mode and prints
    // only when port A is written with PC0 already high, so LPRINT prints nothing there). The printer takes port A
    // as PC0 rises. Only PC0 is followed: PC1 and PC2's Disc II handshakes are driven by port C writes.
    if (((value >> 1) & 0x07) == 0) {
      const bool strobe = (value & 0x01) != 0;
      if (strobe && !printer_strobe_ && printer_fitted_ && printed_.size() < kPrintedRoom) {
        printed_.push_back(ppi_a_);
      }
      printer_strobe_ = strobe;
      ppi_c_l_ = static_cast<std::uint8_t>((ppi_c_l_ & 0x0E) | (strobe ? 0x01 : 0x00));
    }
  }
}

void Hector::mx_io_port_w(int offset, std::uint8_t /*value*/) {
  if (offset == 0x40) {
    rom_page_ = 0;
  } else if (offset == 0x41) {
    rom_page_ = 1;
    flag_80c_ = false;
  } else if (offset == (info_.mx80 ? 0x42 : 0x44)) {
    rom_page_ = 2;
  } else if (offset == 0x49) {
    flag_80c_ = info_.mx80;
  }
}

// ---- the machine's registers ----

void Hector::switch_bank_w(int offset, std::uint8_t /*data*/) {
  // MAME hec2hrp_m.cpp switch_bank_w: the bank is only switched on the extended machines, the
  // BR/HR flag and the Z80 clock follow the writes on every machine with this latch.
  if (offset == 0x00) {
    if (info_.extended) {
      bank_video_ = true;
    }
    flag_clk_ = false; // 5 MHz
  } else if (offset == 0x04) {
    flag_hr_ = false;
    if (info_.extended) {
      bank_video_ = true;
    }
    flag_clk_ = true; // 1.75 MHz
  } else if (offset == 0x08) {
    if (info_.extended) {
      bank_video_ = false;
    }
    flag_clk_ = false;
  } else if (offset == 0x0C) {
    flag_hr_ = false;
    if (info_.extended) {
      bank_video_ = false;
    }
    flag_clk_ = true;
  }
}

void Hector::color_a_w(std::uint8_t data) {
  // Bit 6: the cassette motor; bit 7: the write bit; bits 0-2 colour 0; bits 3-5 colour 2.
  if ((data & 0x40) != 0) {
    if (!write_cassette_) {
      motor_on_ = true;
      if (deck_.loaded() && !deck_.recording() && !deck_.playing()) {
        deck_.play();
      }
    }
  } else {
    if (deck_.playing()) {
      deck_.stop(false);
    }
    if (deck_.recording()) {
      deck_.stop(false);
    }
    motor_on_ = false;
    write_cassette_ = false;
    counter_write_ = 0;
  }
  if (((data & 0x80) != (oldstate1000_ & 0x80)) && ((oldstate1000_ & 7) == (data & 7))) {
    ++counter_write_;
    if (counter_write_ > 5) {
      counter_write_ = 6;
      if (!write_cassette_) {
        motor_on_ = true;
        if (!deck_.recording()) {
          deck_.record();
        }
        write_cassette_ = true;
      }
    }
    // MAME cassette->output: bit 7 high is -1 (low), low is +1 (high).
    const bool level = (data & 0x80) == 0;
    deck_.record_level(level, static_cast<std::int64_t>(master_time_));
  }
  video_.set_colour(0, static_cast<std::uint8_t>(data & 7));
  video_.set_colour(2, static_cast<std::uint8_t>(((data >> 3) & 7) | (video_.colour(2) & 0x40)));
  oldstate1000_ = data;
}

void Hector::color_b_w(std::uint8_t data) {
  video_.set_colour(1, static_cast<std::uint8_t>(data & 7));
  video_.set_colour(3, static_cast<std::uint8_t>((data >> 3) & 7));
  std::uint8_t colour2 = video_.colour(2);
  if ((data & 0x40) != 0) {
    colour2 = static_cast<std::uint8_t>(colour2 | 8);
  } else {
    colour2 = static_cast<std::uint8_t>(colour2 & 7);
  }
  video_.set_colour(2, colour2);
  // Bit 7 is the one-bit sound (the discrete NODE_01 in MAME): low is on.
  beeper_.set_level(synth_, frame_time(), (data & 0x80) == 0);
}

void Hector::sn_2000_w(int offset, std::uint8_t data) {
  update_state(0x2000 + offset, data);
  update_sound();
}

void Hector::sn_2800_w(int offset, std::uint8_t data) {
  update_state(0x2800 + offset, data);
  update_sound();
}

void Hector::sn_3000_w(std::uint8_t data) {
  state3000_ = static_cast<std::uint8_t>(data & 0xF8);
  const std::uint8_t low = static_cast<std::uint8_t>(data & 7);
  if (low != oldstate3000_) {
    update_state(0x3000, low);
    update_sound();
  }
  oldstate3000_ = low;
}

void Hector::update_state(int address, int value) {
  switch (address) {
  case 0x2000:
    au_[0] = static_cast<std::uint8_t>((value >> 7) & 1);
    au_[8] = static_cast<std::uint8_t>((value >> 6) & 1);
    break;
  case 0x2001:
    au_[1] = static_cast<std::uint8_t>((value >> 7) & 1);
    au_[9] = static_cast<std::uint8_t>((value >> 6) & 1);
    break;
  case 0x2002:
    au_[2] = static_cast<std::uint8_t>((value >> 7) & 1);
    au_[10] = static_cast<std::uint8_t>((value >> 6) & 1);
    break;
  case 0x2003:
    au_[3] = static_cast<std::uint8_t>((value >> 7) & 1);
    au_[11] = static_cast<std::uint8_t>((value >> 6) & 1);
    break;
  case 0x2800:
    au_[4] = static_cast<std::uint8_t>((value >> 7) & 1);
    au_[12] = static_cast<std::uint8_t>((value >> 6) & 1);
    break;
  case 0x2801:
    au_[5] = static_cast<std::uint8_t>((value >> 7) & 1);
    au_[13] = static_cast<std::uint8_t>((value >> 6) & 1);
    break;
  case 0x2802:
    au_[6] = static_cast<std::uint8_t>((value >> 7) & 1);
    au_[14] = static_cast<std::uint8_t>((value >> 6) & 1);
    break;
  case 0x2803:
    au_[7] = static_cast<std::uint8_t>((value >> 7) & 1);
    au_[15] = static_cast<std::uint8_t>((value >> 6) & 1);
    break;
  case 0x3000:
    val_mixer_ = static_cast<std::uint8_t>(value & 7);
    break;
  default:
    break;
  }
}

void Hector::update_sound() {
  flush_sn();
  // MAME hec2hrp_m.cpp update_sound: the AU lines select the components and the mixer.
  sn_.mixer_a_w((val_mixer_ >> 2) & 1);
  sn_.mixer_b_w((val_mixer_ >> 0) & 1);
  sn_.mixer_c_w((val_mixer_ >> 1) & 1);
  if (au_[12] == 1) {
    sn_.vco_res_w(pin_value_[18][au_[10]] / 12.0);
  } else {
    sn_.vco_res_w(pin_value_[18][au_[10]]);
  }
  sn_.vco_cap_w(pin_value_[17][au_[2]]);
  sn_.pitch_voltage_w(pin_value_[19][au_[15]]);
  sn_.vco_voltage_w(pin_value_[16][au_[15]]);
  sn_.vco_w(static_cast<int>(pin_value_[22][au_[12]]));
  sn_.slf_res_w(pin_value_[20][au_[9]]);
  sn_.slf_cap_w(pin_value_[21][au_[1]]);
  sn_.one_shot_res_w(pin_value_[24][0]);
  sn_.one_shot_cap_w(pin_value_[23][au_[13]]);
  sn_.amplitude_res_w(pin_value_[11][au_[5]]);
  sn_.attack_res_w(pin_value_[10][au_[8]]);
  sn_.decay_res_w(pin_value_[7][au_[11]]);
  sn_.attack_decay_cap_w(pin_value_[8][au_[0]]);
  sn_.noise_filter_res_w(pin_value_[5][au_[4]]);
  sn_.noise_filter_cap_w(pin_value_[6][au_[3]]);
  sn_.noise_clock_res_w(pin_value_[4][0]);
  sn_.feedback_res_w(pin_value_[12][0]);
  sn_.envelope_1_w(static_cast<int>(pin_value_[1][au_[6]]));
  sn_.envelope_2_w(static_cast<int>(pin_value_[28][au_[7]]));
  sn_.enable_w(static_cast<int>(pin_value_[9][au_[14]]));
}

void Hector::flush_sn() { sn_.run_to(master_time_, frame_start_, synth_); }

std::uint8_t Hector::ck_signal() const {
  std::uint64_t count = 0;
  if (master_time_ >= kCassetteTimerStart) {
    count = 1 + (master_time_ - kCassetteTimerStart) / kCassetteTick;
  }
  return static_cast<std::uint8_t>(count & 0xFF);
}

std::uint8_t Hector::cassette_read() {
  std::uint8_t value = 0;
  if ((state3000_ & 0x38) != 0x38) {
    data_k7_ = 0;
    switch (state3000_ & 0x38) {
    case 0x08:
      value = (actions_ & 1) != 0 ? 0x80 : 0;
      break;
    case 0x10:
      value = pot0_;
      break;
    case 0x20:
      value = (actions_ & 2) != 0 ? 0x80 : 0;
      break;
    case 0x28:
      value = pot1_;
      break;
    default:
      value = 0;
      break;
    }
  } else {
    if (!write_cassette_) {
      double level = 0.0;
      if (deck_.playing()) {
        level = deck_.ear_bit(static_cast<std::int64_t>(master_time_)) ? 1.0 : -1.0;
      }
      if (level < -0.08) {
        cassette_bit_ = false;
      }
      if (level > 0.08) {
        cassette_bit_ = true;
      }
    }
    if (cassette_bit_ != cassette_bit_mem_ && cassette_bit_) {
      data_k7_ = data_k7_ != 0 ? 0 : 0x80;
    }
    value = static_cast<std::uint8_t>((ck_signal() & 0x7F) + data_k7_);
    cassette_bit_mem_ = cassette_bit_;
  }
  return value;
}

std::uint8_t Hector::cassette_peek() const {
  if ((state3000_ & 0x38) != 0x38) {
    switch (state3000_ & 0x38) {
    case 0x08:
      return (actions_ & 1) != 0 ? 0x80 : 0;
    case 0x10:
      return pot0_;
    case 0x20:
      return (actions_ & 2) != 0 ? 0x80 : 0;
    case 0x28:
      return pot1_;
    default:
      return 0;
    }
  }
  return static_cast<std::uint8_t>((ck_signal() & 0x7F) + data_k7_);
}

std::uint8_t Hector::keyboard_read(int offset) {
  if (offset == 7) {
    // MAME keyboard_r reads its keyboard[8] here for the emulator's fire buttons, paddles and reset.
    actions_ = 0;
    if (keyboard_.fire(0)) {
      actions_ = static_cast<std::uint8_t>(actions_ + 1);
    }
    if (keyboard_.fire(1)) {
      actions_ = static_cast<std::uint8_t>(actions_ + 2);
    }
    if (keyboard_.pot_plus(0)) {
      pot0_ = static_cast<std::uint8_t>(pot0_ + 1);
    }
    if (pot0_ > 128) {
      pot0_ = 128;
    }
    if (keyboard_.pot_minus(0)) {
      pot0_ = static_cast<std::uint8_t>(pot0_ - 1);
    }
    if (pot0_ > 250) {
      pot0_ = 0;
    }
    if (keyboard_.pot_plus(1)) {
      pot1_ = static_cast<std::uint8_t>(pot1_ + 1);
    }
    if (pot1_ > 128) {
      pot1_ = 128;
    }
    if (keyboard_.pot_minus(1)) {
      pot1_ = static_cast<std::uint8_t>(pot1_ - 1);
    }
    if (pot1_ > 250) {
      pot1_ = 0;
    }
  }
  polled_ = true;
  return keyboard_.port(offset);
}

std::uint8_t Hector::keyboard_peek(int offset) const { return keyboard_.port(offset); }

// ---- video ----

void Hector::draw_video() {
  video_.render(std::span<const std::uint8_t>(ram_.data() + 0x4000, 0x0A00),
                std::span<const std::uint8_t>(hector_vram_.data(), hector_vram_.size()), flag_hr_, flag_80c_);
}

// ---- cassette ----

void Hector::tape_button(int button) {
  switch (button) {
  case 0:
    if (deck_.loaded() && !deck_.recording()) {
      deck_.play();
    }
    break;
  case 1:
    deck_.stop();
    break;
  case 2:
    deck_.rewind();
    break;
  case 3:
    deck_.skip_block(true);
    break;
  case 4:
    deck_.skip_block(false);
    break;
  case 5:
    if (deck_.recording()) {
      deck_.stop(false);
    } else {
      deck_.record();
    }
    break;
  default:
    break;
  }
}

void Hector::load_tape() {
  deck_.eject();
  if (const auto* entry = tapes_.current_entry()) {
    deck_.load(entry->value);
  }
}

std::vector<devices::TapeBlock> Hector::parse_tape(const std::vector<std::uint8_t>& image, const std::string& name) {
  if (devices::is_wav(image)) {
    return devices::read_wav(image);
  }
  if (devices::is_csw(image)) {
    return devices::read_csw(image);
  }
  const std::string ext = lower_extension(name);
  if (ext == "wav") {
    return devices::read_wav(image);
  }
  if (ext == "csw") {
    return devices::read_csw(image);
  }
  if (ext == "k7" || ext == "cin" || ext == "for") {
    return devices::read_hector_tape(image, name);
  }
  throw std::runtime_error("Unrecognised Hector tape image format: ." + ext);
}

// ---- disks ----

int Hector::drive_of(std::size_t slot) const {
  if (slot == kTapeSlot) {
    return -1;
  }
  if (info_.has_disc2) {
    if (slot == 1) {
      return 0;
    }
    if (slot == 2) {
      return 1;
    }
    return -1;
  }
  if (info_.has_minidisc && slot == 1) {
    return 0;
  }
  return -1;
}

void Hector::load_drive(int drive) {
  const auto d = static_cast<std::size_t>(drive);
  report_disk_[d] = nullptr;
  in_drive_[d] = disks_[d].current();
  const auto* entry = disks_[d].current_entry();
  drives_[d].disk = entry != nullptr ? entry->value.disk : nullptr;
}

void Hector::load_program() {
  const auto* entry = programs_.current_entry();
  if (entry == nullptr) {
    return;
  }
  const auto& image = entry->value;
  std::copy(image.begin(), image.end(), ram_.begin() + 0x6000);
  if (z80_model_) {
    cpu_z80_.ResetLine();
    cpu_z80_.set_reg16(Z80::PCl, Z80::PCh, 0x6000);
    cpu_z80_.set_reg16(Z80::SPl, Z80::SPh, 0xC000);
  } else {
    cpu_8080_.reset();
    cpu_8080_.PC = 0x6000;
    cpu_8080_.SP = 0xC000;
  }
}

DiskMedia Hector::decode_disk(std::vector<std::uint8_t> image, const std::string& /*name*/, bool mini) {
  DiskMedia media;
  media.mini = mini;
  if (devices::is_flux_image(image)) {
    media.disk = std::make_shared<devices::FluxDisk>(devices::load_disk_image(image));
    return media;
  }
  devices::DiskGeometry geometry;
  if (mini) {
    // MAME hector_minidisc.cpp: 70 tracks, two heads, nine 512-byte sectors from sector 1.
    if (image.size() == static_cast<std::size_t>(70 * 2 * 9 * 512)) {
      geometry = {70, 2, 9, 512, 1, 54};
    } else if (image.size() == static_cast<std::size_t>(80 * 2 * 9 * 512)) {
      geometry = {80, 2, 9, 512, 1, 54};
    } else {
      throw devices::DiskFormatError(
          "Not a Hector mini-disc image: 70 or 80 tracks of nine 512-byte sectors are expected");
    }
  } else if (image.size() == static_cast<std::size_t>(40 * 1 * 10 * 512)) {
    geometry = {40, 1, 10, 512, 0, 78}; // MAME hect_dsk.cpp's 200K (.HE2)
  } else if (image.size() == static_cast<std::size_t>(80 * 2 * 9 * 512)) {
    geometry = {80, 2, 9, 512, 0, 78}; // 720K (.HE7)
  } else if (image.size() == static_cast<std::size_t>(80 * 2 * 10 * 512)) {
    geometry = {80, 2, 10, 512, 0, 78}; // 800K (.HE8)
  } else {
    throw devices::DiskFormatError("Not a Hector Disc II image: 200K, 720K or 800K are expected");
  }
  media.cylinders = geometry.cylinders;
  media.sides = geometry.heads;
  media.sectors = geometry.sectors_per_track;
  media.first_sector_id = geometry.first_sector_id;
  media.sector_size = geometry.sector_size;
  media.disk = std::make_shared<devices::FluxDisk>(devices::flux_from_raw_sectors(image, geometry));
  return media;
}

std::vector<std::uint8_t> Hector::encode_disk(const DiskMedia& media) {
  std::vector<std::uint8_t> out(
      static_cast<std::size_t>(media.cylinders * media.sides * media.sectors * media.sector_size), 0);
  if (!media.disk) {
    return out;
  }
  devices::WeakBitRng rng(0);
  for (int c = 0; c < media.cylinders; ++c) {
    for (int h = 0; h < media.sides; ++h) {
      const auto track = media.disk->track(c, h);
      if (!track) {
        continue;
      }
      for (const auto& s : devices::mfm_format::decode_sectors(*track, rng)) {
        if (!s.has_data || s.r < media.first_sector_id || s.r >= media.first_sector_id + media.sectors) {
          continue;
        }
        const auto at =
            static_cast<std::size_t>((c * media.sides + h) * media.sectors + (s.r - media.first_sector_id)) *
            static_cast<std::size_t>(media.sector_size);
        std::copy_n(s.data.begin(), std::min<std::size_t>(static_cast<std::size_t>(media.sector_size), s.data.size()),
                    out.begin() + static_cast<std::ptrdiff_t>(at));
      }
    }
  }
  return out;
}

// ---- MediaBay ----

std::optional<std::vector<std::uint8_t>> Hector::merge_files(std::size_t slot, std::span<const NamedFile> files) const {
  return drive_of(slot) >= 0 ? devices::merge_flux_streams(files) : std::nullopt;
}

std::size_t Hector::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  const auto hash = fnv1a64(std::as_bytes(std::span(image)));
  if (slot == kTapeSlot) {
    auto blocks = parse_tape(image, name);
    const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) {
      select(slot, index);
    }
    return index;
  }
  if (slot == program_slot_) {
    if (image.empty() || image.size() > 0x6000) {
      throw std::runtime_error("Choose a Hector program image up to 24 KB (.bin)");
    }
    const auto index = programs_.add(std::move(name), hash, std::move(image));
    if (!programs_.current()) {
      select(slot, index);
    }
    return index;
  }
  const int drive = drive_of(slot);
  if (drive < 0) {
    throw std::out_of_range("No such media slot");
  }
  DiskMedia media = decode_disk(std::move(image), name, info_.has_minidisc);
  auto& queue = disks_[static_cast<std::size_t>(drive)];
  const auto index = queue.add(std::move(name), hash, std::move(media));
  if (!queue.current()) {
    select(slot, index);
  }
  return index;
}

void Hector::select(std::size_t slot, std::optional<std::size_t> index) {
  if (slot == kTapeSlot) {
    tapes_.set_current(index);
    load_tape();
    return;
  }
  if (slot == program_slot_) {
    programs_.set_current(index);
    load_program();
    return;
  }
  const int drive = drive_of(slot);
  if (drive < 0) {
    throw std::out_of_range("No such media slot");
  }
  disks_[static_cast<std::size_t>(drive)].set_current(index);
  load_drive(drive);
}

void Hector::remove(std::size_t slot, std::size_t index) {
  if (slot == kTapeSlot) {
    if (tapes_.current() == index) {
      deck_.eject();
    }
    tapes_.remove(index);
    return;
  }
  if (slot == program_slot_) {
    if (programs_.current() == index) {
      select(slot, std::nullopt);
    }
    programs_.remove(index);
    return;
  }
  const int drive = drive_of(slot);
  if (drive < 0) {
    throw std::out_of_range("No such media slot");
  }
  auto& queue = disks_[static_cast<std::size_t>(drive)];
  if (queue.current() == index) {
    select(slot, std::nullopt);
  }
  queue.remove(index);
  in_drive_[static_cast<std::size_t>(drive)] = queue.current();
}

std::vector<std::string> Hector::queue(std::size_t slot) const {
  if (slot == kTapeSlot) {
    return tapes_.names();
  }
  if (slot == program_slot_) {
    return programs_.names();
  }
  const int drive = drive_of(slot);
  if (drive < 0) {
    throw std::out_of_range("No such media slot");
  }
  return disks_[static_cast<std::size_t>(drive)].names();
}

std::optional<std::size_t> Hector::current(std::size_t slot) const {
  if (slot == kTapeSlot) {
    return tapes_.current();
  }
  if (slot == program_slot_) {
    return programs_.current();
  }
  const int drive = drive_of(slot);
  if (drive < 0) {
    throw std::out_of_range("No such media slot");
  }
  return disks_[static_cast<std::size_t>(drive)].current();
}

std::optional<MediaBay::Written> Hector::written(std::size_t slot, std::size_t index) const {
  if (slot == kTapeSlot) {
    if (tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }
  const int drive = drive_of(slot);
  if (drive < 0) {
    return std::nullopt;
  }
  const auto& queue = disks_[static_cast<std::size_t>(drive)];
  if (index >= queue.entries().size()) {
    return std::nullopt;
  }
  const auto& media = queue.entries()[index].value;
  if (!media.disk || !media.disk->has_writes()) {
    return std::nullopt;
  }
  if (auto captured = devices::written_capture(*media.disk, queue.entries()[index].name)) {
    return captured;
  }
  std::string extension = "hmd";
  if (!media.mini) {
    if (media.cylinders == 40) {
      extension = "he2";
    } else if (media.sectors == 9) {
      extension = "he7";
    } else {
      extension = "he8";
    }
  }
  return Written{encode_disk(media), extension};
}

std::optional<TapeDeckStatus::BlankTape> Hector::blank_tape() const { return BlankTape{devices::write_csw({}), "csw"}; }

bool Hector::seek(std::size_t slot, std::size_t position) {
  if (slot != kTapeSlot || position >= deck_.blocks().size()) {
    return false;
  }
  deck_.set_current_block(static_cast<int>(position));
  return true;
}

std::optional<std::size_t> Hector::position(std::size_t slot) const {
  return slot == kTapeSlot && deck_.loaded()
             ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
             : std::nullopt;
}

std::optional<bool> Hector::write_protected(std::size_t slot) const {
  const int drive = drive_of(slot);
  if (drive < 0) {
    return std::nullopt;
  }
  const auto* entry = disks_[static_cast<std::size_t>(drive)].current_entry();
  return entry != nullptr && entry->value.disk ? std::optional<bool>(entry->value.disk->write_protected) : std::nullopt;
}

bool Hector::set_write_protected(std::size_t slot, bool on) {
  const int drive = drive_of(slot);
  if (drive < 0) {
    return false;
  }
  auto* entry = disks_[static_cast<std::size_t>(drive)].current_entry();
  if (entry == nullptr || !entry->value.disk) {
    return false;
  }
  entry->value.disk->write_protected = on;
  return true;
}

// ---- DriveLight, DriveActivity and DiskInfo ----

bool Hector::light_on() const {
  if (deck_.playing() || deck_.recording()) {
    return true;
  }
  if (info_.has_disc2 && (upd765_.active() || drives_[0].motor_on || drives_[1].motor_on)) {
    return true;
  }
  if (info_.has_minidisc && (mini_fdc_.active() || drives_[0].motor_on)) {
    return true;
  }
  return false;
}

std::string Hector::light_label() const {
  if (info_.has_disc2 && (upd765_.active() || drives_[0].motor_on || drives_[1].motor_on)) {
    return "Disk";
  }
  if (info_.has_minidisc && (mini_fdc_.active() || drives_[0].motor_on)) {
    return "Disk";
  }
  return "Tape";
}

std::vector<DriveActivity::Drive> Hector::drives() const {
  std::vector<DriveActivity::Drive> out;
  if (info_.has_disc2) {
    for (std::size_t i = 0; i < 2; ++i) {
      DriveActivity::Drive activity;
      activity.kind = "5.25inch";
      activity.motor = drives_[i].motor_on;
      activity.disk = drives_[i].disk != nullptr;
      activity.steps = drives_[i].steps_taken;
      activity.step_ms = 6;
      out.push_back(activity);
    }
  } else if (info_.has_minidisc) {
    DriveActivity::Drive activity;
    activity.kind = "3.5inch";
    activity.motor = drives_[0].motor_on;
    activity.disk = drives_[0].disk != nullptr;
    activity.steps = drives_[0].steps_taken;
    activity.step_ms = 3;
    out.push_back(activity);
  }
  return out;
}

int Hector::disk_drives() const {
  if (info_.has_disc2) {
    return 2;
  }
  if (info_.has_minidisc) {
    return 1;
  }
  return 0;
}

DiskInfo::Live Hector::disk_live(int drive) const {
  const auto& d = drives_[static_cast<std::size_t>(std::clamp(drive, 0, 1))];
  return DiskInfo::Live{d.current_cylinder(), d.motor_on};
}

std::optional<DiskInfo::Report> Hector::disk_report(int drive) const {
  const int clamped = std::clamp(drive, 0, 1);
  const auto d = static_cast<std::size_t>(clamped);
  const devices::FluxDisk* disk = drives_[d].disk.get();
  if (disk == nullptr) {
    return std::nullopt;
  }
  if (disk != report_disk_[d] || disk->changes() != report_changes_[d]) {
    report_disk_[d] = disk;
    report_changes_[d] = disk->changes();
    std::string name;
    if (const auto c = disks_[d].current(); c && *c < disks_[d].entries().size()) {
      name = disks_[d].entries()[*c].name;
    }
    report_[d] = devices::disk_info_report(devices::analyse_disk(*disk), std::move(name));
  }
  return report_[d];
}

std::vector<std::string> Hector::blocks() const {
  std::vector<std::string> out;
  for (const auto& block : deck_.blocks()) {
    std::string title;
    for (const auto& [kind, value] : block.info) {
      if (kind == devices::TapeInfo::Title) {
        title = value;
      } else if (kind == devices::TapeInfo::DataBytes && title.empty()) {
        title = "Data, " + value;
      }
    }
    out.push_back(title.empty() ? devices::tape_block_type_name(block.type) : title);
  }
  return out;
}

// ---- Core::run_frame and state ----

FrameResult Hector::run_frame(const InputFrame& input, RunFlags flags) {
  printed_.clear();
  const bool power = input.pressed(power_button_);
  const bool reset = input.pressed(reset_button_);
  if (power && !power_held_) {
    power_on();
  } else if (reset && !reset_held_) {
    reset_key();
  }
  power_held_ = power;
  reset_held_ = reset;
  keyboard_.sample(input);
  for (std::size_t index = 0; index < tape_buttons_.size(); ++index) {
    const bool down = input.pressed(tape_buttons_[index]);
    if (down && tape_held_[index] == 0) {
      tape_button(static_cast<int>(index));
    }
    tape_held_[index] = down ? 1 : 0;
  }
  polled_ = false;
  frame_start_ = master_time_;
  frame_end_ = next_frame_end();

  while (master_time_ < frame_end_) {
    while (next_irq_time_ <= master_time_) {
      irq_pending_ = true;
      next_irq_time_ += kIrqPeriod;
    }
    if (z80_model_) {
      const std::uint64_t ticks = ticks_per_z80_cycle();
      cpu_z80_.FlagI = irq_pending_;
      cpu_z80_.ExecuteOne();
      master_time_ += ticks;
    } else {
      cpu_8080_.set_interrupt(irq_pending_, 0xFF);
      const std::uint32_t cycles = cpu_8080_.step();
      if (irq_pending_ && !cpu_8080_.interrupt_pending()) {
        irq_pending_ = false;
      }
      master_time_ += static_cast<std::uint64_t>(cycles) * kTicks2MHz;
    }
    advance_disc2();
    advance_mini_fdc();
  }
  flush_disc2_fdc();
  flush_sn();
  const auto frame_ticks = static_cast<std::uint32_t>(master_time_ - frame_start_);
  audio_ = synth_.end_frame(frame_ticks);
  if (!flags.render_audio) {
    audio_ = {};
  }
  if (flags.render_video) {
    draw_video();
  }
  ++counters_.frame;
  counters_.is_lag = !polled_;
  if (!polled_) {
    ++counters_.lag_count;
  }
  return {counters_.is_lag, master_time_ - frame_start_};
}

void Hector::sync_state(StateArchive& archive) {
  archive.section("hector", 3, [&] {
    archive.sync_vector("ram", ram_);
    if (archive.section_version() >= 3) {
      archive.sync_vector("disc2_ram", disc2_ram_);
    } else if (info_.has_disc2) {
      std::copy_n(ram_.begin(), disc2_ram_.size(), disc2_ram_.begin()); // older states had one memory for both
    }
    archive.sync_vector("video_ram", hector_vram_);
    archive.sync("master_time", master_time_);
    archive.sync("frame_start", frame_start_);
    archive.sync("frame_end", frame_end_);
    archive.sync("frame_rem", frame_rem_);
    archive.sync("next_irq_time", next_irq_time_);
    archive.sync("irq_pending", irq_pending_);
    archive.sync("frame", counters_.frame);
    archive.sync("lag_count", counters_.lag_count);
    archive.sync("is_lag", counters_.is_lag);
    archive.sync("polled", polled_);
    archive.sync("power_held", power_held_);
    archive.sync("reset_held", reset_held_);
    archive.sync("flag_hr", flag_hr_);
    archive.sync("flag_clk", flag_clk_);
    archive.sync("flag_80c", flag_80c_);
    archive.sync("bank_video", bank_video_);
    archive.sync("rom_page", rom_page_);
    archive.sync("bank3_ram", bank3_ram_);
    archive.sync("ppi_a", ppi_a_);
    archive.sync("ppi_b", ppi_b_);
    archive.sync("ppi_c_h", ppi_c_h_);
    archive.sync("ppi_c_l", ppi_c_l_);
    archive.sync("ppi_cmd", ppi_cmd_);
    if (archive.section_version() >= 2) {
      archive.sync("printer_strobe", printer_strobe_);
    }
    archive.sync("state3000", state3000_);
    archive.sync("oldstate3000", oldstate3000_);
    archive.sync("oldstate1000", oldstate1000_);
    archive.sync("write_cassette", write_cassette_);
    archive.sync("counter_write", counter_write_);
    archive.sync("cassette_bit", cassette_bit_);
    archive.sync("cassette_bit_mem", cassette_bit_mem_);
    archive.sync("data_k7", data_k7_);
    archive.sync("motor_on", motor_on_);
    archive.sync("actions", actions_);
    archive.sync("pot0", pot0_);
    archive.sync("pot1", pot1_);
    archive.sync_array("au", std::span(au_));
    archive.sync("val_mixer", val_mixer_);
    archive.sync("data_r_ready", data_r_ready_);
    archive.sync("data_w_ready", data_w_ready_);
    archive.sync("data_read", data_read_);
    archive.sync("data_write", data_write_);
    archive.sync("rnmi", rnmi_);
    archive.sync("disc2_irq_state", disc2_irq_state_);
    archive.sync("disc2_nmi_state", disc2_nmi_state_);
    archive.sync("disc2_irq_line", disc2_irq_line_);
    archive.sync("disc2_nmi_line", disc2_nmi_line_);
    archive.sync("disc2_time", disc2_time_);
    archive.sync("disc2_fdc_pending", disc2_fdc_pending_);
    archive.sync("tc_written", tc_written_);
    archive.sync("mini_fdc_time", mini_fdc_time_);
    archive.sync_array("tape_held", std::span(tape_held_));
    std::array<std::uint8_t, 4> colours{};
    for (int i = 0; i < 4; ++i) {
      colours[static_cast<std::size_t>(i)] = video_.colour(i);
    }
    archive.sync_array("colours", std::span(colours));
    if (archive.is_reading()) {
      for (int i = 0; i < 4; ++i) {
        video_.set_colour(i, colours[static_cast<std::size_t>(i)]);
      }
    }
    if (z80_model_) {
      cpu_z80_.sync_state(archive);
    } else {
      cpu_8080_.sync_state(archive);
    }
    if (info_.has_disc2) {
      disc2_cpu_.sync_state(archive);
    }
    sn_.sync_state(archive);
    beeper_.sync_state(archive);
    synth_.sync_state(archive);
    programs_.sync_state(archive, "hector/program");
    const auto previous_tapes = tapes_.current();
    tapes_.sync_state(archive, "hector/tape");
    if (archive.is_reading() && previous_tapes != tapes_.current()) {
      load_tape();
    }
    deck_.sync_state(archive);
    for (std::size_t i = 0; i < 2; ++i) {
      disks_[i].sync_state(archive, "hector/disk" + std::to_string(i));
      if (archive.is_reading() && disks_[i].current() != in_drive_[i]) {
        load_drive(static_cast<int>(i));
      }
    }
    if (info_.has_disc2) {
      upd765_.sync_state(archive);
    }
    if (info_.has_minidisc) {
      mini_fdc_.sync_state(archive);
    }
    for (auto& drive : drives_) {
      drive.sync_state(archive);
    }
    if (info_.has_disc2 || info_.has_minidisc) {
      for (auto& queue : disks_) {
        for (auto& entry : queue.entries()) {
          if (entry.value.disk) {
            entry.value.disk->sync_writes(archive);
          }
        }
      }
    }
  });
  if (archive.is_reading()) {
    draw_video();
  }
}

// ---- debug services ----

std::vector<RegisterValue> Hector::registers() const {
  if (z80_model_) {
    const auto& cpu = cpu_z80_;
    using C = Z80;
    const auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return cpu.reg16(lo, hi); };
    return {{"A", cpu.Regs[C::A], 8},
            {"F", cpu.Regs[C::F], 8},
            {"AF", r16(C::F, C::A), 16},
            {"BC", r16(C::C, C::B), 16},
            {"DE", r16(C::E, C::D), 16},
            {"HL", r16(C::L, C::H), 16},
            {"IX", r16(C::Ixl, C::Ixh), 16},
            {"IY", r16(C::Iyl, C::Iyh), 16},
            {"SP", r16(C::SPl, C::SPh), 16},
            {"PC", r16(C::PCl, C::PCh), 16},
            {"I", cpu.Regs[C::I], 8},
            {"R", cpu.Regs[C::R], 8},
            {"Shadow AF", r16(C::F_s, C::A_s), 16},
            {"Shadow BC", r16(C::C_s, C::B_s), 16},
            {"Shadow DE", r16(C::E_s, C::D_s), 16},
            {"Shadow HL", r16(C::L_s, C::H_s), 16},
            {"IM", static_cast<std::uint64_t>(cpu.InterruptMode()), 8},
            {"IFF1", cpu.IFF1() ? 1u : 0u, 1},
            {"IFF2", cpu.IFF2() ? 1u : 0u, 1},
            {"Halted", cpu.halted ? 1u : 0u, 1}};
  }
  const auto& cpu = cpu_8080_;
  return {{"A", cpu.A, 8},
          {"F", cpu.psw(), 8},
          {"AF", static_cast<std::uint64_t>((cpu.A << 8) | cpu.psw()), 16},
          {"B", cpu.B, 8},
          {"C", cpu.C, 8},
          {"BC", cpu.bc(), 16},
          {"D", cpu.D, 8},
          {"E", cpu.E, 8},
          {"DE", cpu.de(), 16},
          {"H", cpu.H, 8},
          {"L", cpu.L, 8},
          {"HL", cpu.hl(), 16},
          {"SP", cpu.SP, 16},
          {"PC", cpu.PC, 16},
          {"SF", cpu.SF ? 1u : 0u, 1},
          {"ZF", cpu.ZF ? 1u : 0u, 1},
          {"HF", cpu.HF ? 1u : 0u, 1},
          {"PF", cpu.PF ? 1u : 0u, 1},
          {"CF", cpu.CF ? 1u : 0u, 1},
          {"IFF", cpu.IFF ? 1u : 0u, 1},
          {"Halted", cpu.Halted ? 1u : 0u, 1}};
}

bool Hector::set_register(std::string_view name, std::uint64_t value) {
  if (z80_model_) {
    auto& cpu = cpu_z80_;
    using C = Z80;
    const auto v16 = static_cast<std::uint16_t>(value);
    const auto v8 = static_cast<std::uint16_t>(value & 0xFF);
    struct Pair {
      std::string_view name;
      std::uint16_t lo, hi;
    };
    static constexpr Pair kPairs[] = {{"AF", C::F, C::A},     {"BC", C::C, C::B},     {"DE", C::E, C::D},
                                      {"HL", C::L, C::H},     {"IX", C::Ixl, C::Ixh}, {"IY", C::Iyl, C::Iyh},
                                      {"SP", C::SPl, C::SPh}, {"PC", C::PCl, C::PCh}};
    for (const auto& pair : kPairs) {
      if (name == pair.name) {
        cpu.set_reg16(pair.lo, pair.hi, v16);
        return true;
      }
    }
    struct Single {
      std::string_view name;
      std::uint16_t r;
    };
    static constexpr Single kSingles[] = {{"A", C::A}, {"F", C::F}, {"I", C::I}, {"R", C::R}};
    for (const auto& single : kSingles) {
      if (name == single.name) {
        cpu.Regs[single.r] = v8;
        return true;
      }
    }
    if (name == "Halted") {
      cpu.halted = value != 0;
      return true;
    }
    if (name == "IFF1") {
      cpu.SetIFF1(value != 0);
      return true;
    }
    if (name == "IFF2") {
      cpu.SetIFF2(value != 0);
      return true;
    }
    if (name == "IM") {
      cpu.SetInterruptMode(static_cast<int>(value));
      return true;
    }
    return false;
  }
  auto& cpu = cpu_8080_;
  const auto v8 = static_cast<std::uint8_t>(value & 0xFF);
  const auto v16 = static_cast<std::uint16_t>(value & 0xFFFF);
  if (name == "A") {
    cpu.A = v8;
    return true;
  }
  if (name == "B") {
    cpu.B = v8;
    return true;
  }
  if (name == "C") {
    cpu.C = v8;
    return true;
  }
  if (name == "D") {
    cpu.D = v8;
    return true;
  }
  if (name == "E") {
    cpu.E = v8;
    return true;
  }
  if (name == "H") {
    cpu.H = v8;
    return true;
  }
  if (name == "L") {
    cpu.L = v8;
    return true;
  }
  if (name == "SP") {
    cpu.SP = v16;
    return true;
  }
  if (name == "PC") {
    cpu.PC = v16;
    return true;
  }
  if (name == "F" || name == "AF") {
    const std::uint8_t f = name == "AF" ? static_cast<std::uint8_t>(v16 & 0xFF) : v8;
    if (name == "AF") {
      cpu.A = static_cast<std::uint8_t>(v16 >> 8);
    }
    cpu.SF = (f & 0x80) != 0;
    cpu.ZF = (f & 0x40) != 0;
    cpu.HF = (f & 0x10) != 0;
    cpu.PF = (f & 0x04) != 0;
    cpu.CF = (f & 0x01) != 0;
    return true;
  }
  if (name == "BC") {
    cpu.set_bc(v16);
    return true;
  }
  if (name == "DE") {
    cpu.set_de(v16);
    return true;
  }
  if (name == "HL") {
    cpu.set_hl(v16);
    return true;
  }
  if (name == "SF") {
    cpu.SF = value != 0;
    return true;
  }
  if (name == "ZF") {
    cpu.ZF = value != 0;
    return true;
  }
  if (name == "HF") {
    cpu.HF = value != 0;
    return true;
  }
  if (name == "PF") {
    cpu.PF = value != 0;
    return true;
  }
  if (name == "CF") {
    cpu.CF = value != 0;
    return true;
  }
  if (name == "IFF") {
    cpu.IFF = value != 0;
    return true;
  }
  if (name == "Halted") {
    cpu.Halted = value != 0;
    return true;
  }
  return false;
}

Disassembly Hector::disassemble(std::uint64_t address) const {
  if (z80_model_) {
    auto instruction = devices::disassemble_z80(static_cast<std::uint16_t>(address), peek());
    return {std::move(instruction.text), instruction.length};
  }
  const auto instruction = devices::disassemble_i8080(static_cast<std::uint16_t>(address), peek());
  return {instruction.text, instruction.length};
}

std::string Hector::trace_header() const {
  if (z80_model_) {
    return devices::kZ80TraceHeader;
  }
  return "8080 PC, opcode bytes, instruction; A F BC DE HL SP PC CY";
}

void Hector::set_trace_sink(std::function<void(const TraceLine&)> sink) {
  trace_sink_ = std::move(sink);
  hook_cpu();
}

void Hector::set_exec_hook(std::function<void(std::uint64_t)> hook) {
  exec_hook_ = std::move(hook);
  hook_cpu();
}

bool Hector::set_step_hook(std::function<void(const Step&)> hook) {
  step_hook_ = std::move(hook);
  hook_cpu();
  return true;
}

bool Hector::set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) {
  port_write_hook_ = std::move(hook);
  return true;
}

bool Hector::set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) {
  ram_access_hook_ = std::move(hook);
  return true;
}

void Hector::hook_cpu() {
  if (!z80_model_) {
    return;
  }
  if (!trace_sink_ && !exec_hook_ && !step_hook_) {
    cpu_z80_.TraceCallback = nullptr;
    return;
  }
  cpu_z80_.TraceCallback = [this](const char* event) {
    if (event != nullptr) {
      if (trace_sink_) {
        trace_sink_({event, {}});
      }
      interrupt_taken_ = true;
      return;
    }
    const auto pc = cpu_z80_.reg16(Z80::PCl, Z80::PCh);
    if (trace_sink_) {
      trace_sink_({devices::z80_trace_disassembly(pc, peek()), devices::z80_trace_registers(cpu_z80_)});
    }
    if (exec_hook_) {
      exec_hook_(pc);
    }
    if (step_hook_) {
      step_hook_({pc, cpu_z80_.reg16(Z80::SPl, Z80::SPh), interrupt_taken_});
    }
    interrupt_taken_ = false;
  };
}

void Hector::instruction_start_8080(std::uint16_t pc, bool interrupt) {
  if (!trace_sink_ && !exec_hook_ && !step_hook_) {
    return;
  }
  if (trace_sink_) {
    if (interrupt) {
      trace_sink_({"====IRQ====", {}});
    }
    const auto instruction = devices::disassemble_i8080(pc, peek());
    std::string bytes;
    const int length = std::clamp(instruction.length, 1, 3);
    for (int i = 0; i < length; ++i) {
      if (i != 0) {
        bytes += ' ';
      }
      bytes += hex_value(peek_bus(static_cast<std::uint16_t>(pc + i)), 2);
    }
    while (bytes.size() < 12) {
      bytes += ' ';
    }
    const std::string line = hex_value(pc, 4) + ": " + bytes + " " + instruction.text;
    const std::string regs = "A=" + hex_value(cpu_8080_.A, 2) + " F=" + hex_value(cpu_8080_.psw(), 2) +
                             " BC=" + hex_value(cpu_8080_.bc(), 4) + " DE=" + hex_value(cpu_8080_.de(), 4) +
                             " HL=" + hex_value(cpu_8080_.hl(), 4) + " SP=" + hex_value(cpu_8080_.SP, 4) +
                             " PC=" + hex_value(cpu_8080_.PC, 4) + " CY=" + std::to_string(cpu_8080_.cycles);
    trace_sink_({line, regs});
  }
  if (exec_hook_) {
    exec_hook_(pc);
  }
  if (step_hook_) {
    step_hook_({pc, cpu_8080_.SP, interrupt});
  }
}

// ---- the CPU links ----

std::uint8_t Z80Link::FetchMemory(std::uint16_t address) { return machine_->peek_bus(address); }

std::uint8_t Z80Link::ReadMemory(std::uint16_t address) {
  if (machine_->ram_access_hook_ && machine_->is_ram_address(address)) {
    machine_->ram_access_hook_(address, false);
  }
  return machine_->read_memory(address);
}

void Z80Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (machine_->ram_access_hook_ && machine_->is_ram_address(address)) {
    machine_->ram_access_hook_(address, true);
  }
  machine_->write_memory(address, value);
}

std::uint8_t Z80Link::ReadHardware(std::uint16_t port) { return machine_->in_port(port); }

void Z80Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  if (machine_->port_write_hook_) {
    machine_->port_write_hook_(port, value);
  }
  machine_->out_port(port, value);
}

std::uint8_t Z80Link::FetchDB() { return 0xFF; }
void Z80Link::IRQACKCallback() { machine_->irq_pending_ = false; }

std::uint8_t I8080Link::fetch(std::uint16_t address) { return machine_->peek_bus(address); }

std::uint8_t I8080Link::read(std::uint16_t address) {
  if (machine_->ram_access_hook_ && machine_->is_ram_address(address)) {
    machine_->ram_access_hook_(address, false);
  }
  return machine_->read_memory(address);
}

void I8080Link::write(std::uint16_t address, std::uint8_t value) {
  if (machine_->ram_access_hook_ && machine_->is_ram_address(address)) {
    machine_->ram_access_hook_(address, true);
  }
  machine_->write_memory(address, value);
}

std::uint8_t I8080Link::input(std::uint8_t port) { return machine_->in_port(port); }

void I8080Link::output(std::uint8_t port, std::uint8_t value) {
  if (machine_->port_write_hook_) {
    machine_->port_write_hook_(port, value);
  }
  machine_->out_port(port, value);
}

void I8080Link::instruction_start(std::uint16_t pc, bool interrupt) { machine_->instruction_start_8080(pc, interrupt); }

std::uint8_t Disc2Link::FetchMemory(std::uint16_t address) { return machine_->disc2_read(address); }
std::uint8_t Disc2Link::ReadMemory(std::uint16_t address) { return machine_->disc2_read(address); }
void Disc2Link::WriteMemory(std::uint16_t address, std::uint8_t value) { machine_->disc2_write(address, value); }
std::uint8_t Disc2Link::ReadHardware(std::uint16_t port) {
  return machine_->disc2_in(static_cast<std::uint8_t>(port & 0xFF));
}
void Disc2Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->disc2_out(static_cast<std::uint8_t>(port & 0xFF), value);
}

std::int64_t HectorTapeHost::total_cycles() const { return static_cast<std::int64_t>(machine_->master_time_); }

void Disc2FdcHost::on_fdc_interrupt(bool on) {
  machine_->disc2_irq_state_ = on;
  machine_->update_disc2_lines();
}

void Disc2FdcHost::on_fdc_data_request(bool on) {
  machine_->disc2_nmi_state_ = on;
  machine_->update_disc2_lines();
}

// ---- Core::query_service ----

void* Hector::query_service(ServiceId id) {
  switch (id) {
  case ServiceId::MemoryDomains:
    return static_cast<MemoryDomains*>(this);
  case ServiceId::MediaBay:
    return static_cast<MediaBay*>(this);
  case ServiceId::OnScreenKeyboard:
    return static_cast<OnScreenKeyboard*>(this);
  case ServiceId::DriveLight:
    return static_cast<DriveLight*>(this);
  case ServiceId::DriveActivity:
    return info_.has_disc2 || info_.has_minidisc ? static_cast<DriveActivity*>(this) : nullptr;
  case ServiceId::DiskInfo:
    return info_.has_disc2 || info_.has_minidisc ? static_cast<DiskInfo*>(this) : nullptr;
  case ServiceId::TapeDeck:
    return static_cast<TapeDeckStatus*>(this);
  case ServiceId::Printer:
    return printer_fitted_ ? static_cast<Printer*>(this) : nullptr;
  case ServiceId::Debuggable:
    return static_cast<Debuggable*>(this);
  case ServiceId::Disassembler:
    return static_cast<Disassembler*>(this);
  case ServiceId::Tracer:
    return static_cast<Tracer*>(this);
  case ServiceId::ExecHooks:
    return static_cast<ExecHooks*>(this);
  default:
    return nullptr;
  }
}

// ---- the core factory ----

class HectorFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "");
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"hector",
                                "Hector",
                                "Micronique Hector",
                                "Micronique Hector",
                                "Vitrine contributors",
                                "Micronique Hector: the Interact Family Computer, Victor, Hector 1, 2HR, 2HR+, "
                                "HRX (with the Disc II or mini Disc) and MX 40c/MX 80c, in 4-colour bitmap video with "
                                "SN76477 sound and cassette.",
                                "Micronique", 1983};
    return kInfo;
  }

  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 5 MHz", "discrete logic", "Texas Instruments SN76477", "48K", "cassette"},
        {"interact", "Intel 8080A, 2 MHz", "", "", "16K", ""},
        {"hector1", "Zilog Z80, 1.75 MHz", "", "", "16K", ""},
        {"victor", "", "", "", "16K", ""},
        {"hec2mdhrx", "", "", "", "", "cassette, mini disk (WD1793)"},
        {"hec2mx40|hec2mx80", "", "", "", "", "cassette, 5.25-inch disk (NEC uPD765A)"},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const auto& model : kModels) {
        models.push_back({model.id, model.label});
      }
      schema.add_enum("model", "Model", "Choose the Micronique or Interact machine.", "hec2hrp", models);
      schema.add_bool("printer", "Printer",
                      "A printer on the 8255 PPI port: the bytes the machine strobes out on port A are written to a file. "
                      "The setting has effect on Hector 2HR/Victor/2HR+/HRX/MX models; Interact and Hector 1 have no "
                      "8255 printer port.",
                      false);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings{};
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware{
        {"hector.interact_interact.rom",
         "Interact Family Computer ROM",
         false,
         {{"405806c97378abcf7c7b0d549430c78c7fc60ba2", 2048, "interact_interact.rom"}}},
        {"hector.hector1_hector1.rom",
         "Hector 1 ROM",
         false,
         {{"1c106d6732bed743d8283d39e5b8248271f18c42", 4096, "hector1_hector1.rom"}}},
        {"hector.hec2hr_2hr.bin",
         "Hector 2HR ROM",
         false,
         {{"8c8b089166122eee565addaed10f84c5ce6d849b", 4096, "hec2hr_2hr.bin"}}},
        {"hector.victor_victor.rom",
         "Victor ROM",
         false,
         {{"d0f1bdcd39917fafc8859223ab38eee2a7dc85ff", 4096, "victor_victor.rom"}}},
        {"hector.hec2hrp_hector2hrp.rom",
         "Hector 2HR+ ROM",
         false,
         {{"71695941d689827356042ee52ffe55ce7e6b8ecd", 16384, "hec2hrp_hector2hrp.rom"}}},
        {"hector.hec2hrx_hector2hrx.rom",
         "Hector HRX ROM",
         false,
         {{"744336b2acc76acd7c245b562bdc96dca155b066", 16384, "hec2hrx_hector2hrx.rom"}}},
        {"hector.hec2hrx_d800k.bin",
         "Hector Disc II ROM",
         false,
         {{"9782ee58f570042608d9d568b2c3fc4c6d87d8b9", 4096, "hec2hrx_d800k.bin"}}},
        {"hector.hec2mdhrx_mdic1.bin",
         "Hector HRX mini-disc ROM 1",
         false,
         {{"e7bba14a72605238d2f8299da029b8320a563254", 8192, "hec2mdhrx_mdic1.bin"}}},
        {"hector.hec2mdhrx_mdic3.bin",
         "Hector HRX mini-disc ROM 3",
         false,
         {{"ddf441f40df014b237cdf17430d1989f3a452d04", 8192, "hec2mdhrx_mdic3.bin"}}},
        {"hector.hec2mdhrx_mdicmb.bin",
         "Hector HRX mini-disc Forth ROM",
         false,
         {{"f2925b68002307562e2ea5e36b740e5458f0f0eb", 8192, "hec2mdhrx_mdicmb.bin"}}},
        {"hector.hec2mx40_mx40c_page0.rom",
         "Hector MX 40c ROM page 0",
         false,
         {{"0c8c2e396ec8eb995d2b621abe06b6968ca5d0aa", 16384, "hec2mx40_mx40c_page0.rom"}}},
        {"hector.hec2mx40_mx40c_page1.rom",
         "Hector MX 40c ROM page 1",
         false,
         {{"062aa6df0b554b85774d4b5edeea8496a4baca35", 16384, "hec2mx40_mx40c_page1.rom"}}},
        {"hector.hec2mx40_mx40c_page2.rom",
         "Hector MX 40c ROM page 2",
         false,
         {{"66624ea040cb7ede4720ad2eca0738d0d3bad89a", 16384, "hec2mx40_mx40c_page2.rom"}}},
        {"hector.hec2mx40_d800k.bin",
         "Hector MX 40c Disc II ROM",
         false,
         {{"9782ee58f570042608d9d568b2c3fc4c6d87d8b9", 4096, "hec2mx40_d800k.bin"}}},
        {"hector.hec2mx80_mx80c_page0.rom",
         "Hector MX 80c ROM page 0",
         false,
         {{"542391e482271be0997b069cf13c8b5dae28feec", 16384, "hec2mx80_mx80c_page0.rom"}}},
        {"hector.hec2mx80_mx80c_page1.rom",
         "Hector MX 80c ROM page 1",
         false,
         {{"5de291bf3ae0320915133b99f1a088cb56c41658", 16384, "hec2mx80_mx80c_page1.rom"}}},
        {"hector.hec2mx80_mx80c_page2.rom",
         "Hector MX 80c ROM page 2",
         false,
         {{"48307132e0f3fad0262859bb8142d108f694a436", 16384, "hec2mx80_mx80c_page2.rom"}}},
        {"hector.hec2mx80_d800k.bin",
         "Hector MX 80c Disc II ROM",
         false,
         {{"9782ee58f570042608d9d568b2c3fc4c6d87d8b9", 4096, "hec2mx80_d800k.bin"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Hector>(params);
  }
};

} // namespace

const emu::CoreFactory& hector_factory() {
  static const HectorFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
