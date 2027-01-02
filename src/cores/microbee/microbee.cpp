// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Robbbert
// Derived from: MAME @ db241df3f0
//               src/mame/ausnz/mbee.cpp, mbee.h, mbee_m.cpp, mbee_v.cpp and src/lib/formats/mbee_cas.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Applied Technology / Microbee Systems Microbee range: the 16K Standard, 32K IC, PC85, the
// 56K/64K disk model and the 128K. Written from MAME's Microbee driver (BSD-3-Clause, Robbbert;
// mbee.cpp, mbee_m.cpp, mbee_v.cpp, mbee_cas.cpp), the Z80 PIO, WD2793 and SY6545-1 datasheets, and
// the ROMs' own code (the keyboard scan through the CRTC's light pen and update-address registers,
// the tape loader's edge-timing loop). See docs/microbee.md.

#include "cores/microbee/microbee.h"

#include "common/hash.h"
#include "cores/microbee/disk.h"
#include "cores/microbee/keyboard.h"
#include "cores/microbee/microbee_tape.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/rtc/mc146818/mc146818.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/controllers/wd1772/wd1793_states.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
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

constexpr int kCaptureWidth = 1024;
constexpr int kCaptureHeight = 512;
constexpr std::uint32_t kBlack = 0xFF000000u;

enum class Model : int { Mbee, MbeeIc, MbeePc85, Mbee56, Mbee128 };

struct ModelInfo {
  std::string_view id;
  int cpu_hz = 0;
  int cpu_master_ticks = 0;  // master clock ticks a CPU T-state takes (12 MHz / 6, 13.5 MHz / 4)
  int frame_cycles = 0;      // CPU T-states in a frame (the BIOS's 313-line CRTC raster)
  int chars_per_frame = 0;   // CRTC characters in a frame
  bool colour = false;
  std::uint32_t ram_size = 0;
  bool banked = false;
  bool has_fdc = false;
  bool rtc = false;
  std::uint16_t reset_pc = 0x8000;
};

const ModelInfo& info_of(Model model) {
  static const std::array<ModelInfo, 5> kInfo = {{
      {"mbee", 2'000'000, 6, 40'064, 30'048, false, 0x8000, false, false, false, 0x8000},
      {"mbeeic", 3'375'000, 4, 67'608, 33'804, true, 0x8000, false, false, false, 0x8000},
      {"mbeepc85", 3'375'000, 4, 67'608, 33'804, true, 0x8000, false, false, false, 0x8000},
      {"mbee56", 3'375'000, 4, 67'608, 33'804, true, 0xE000, false, true, false, 0xE000},
      {"mbee128", 3'375'000, 4, 67'608, 33'804, true, 0x20000, true, true, true, 0x8000},
  }};
  return kInfo[static_cast<std::size_t>(model)];
}

Model model_from_string(std::string_view id) {
  if (id == "mbeeic") {
    return Model::MbeeIc;
  }
  if (id == "mbeepc85") {
    return Model::MbeePc85;
  }
  if (id == "mbee56") {
    return Model::Mbee56;
  }
  if (id == "mbee128") {
    return Model::Mbee128;
  }
  return Model::Mbee;
}

double tape_ratio(const SettingsValues& sync) {
  const Model model = model_from_string(sync.get_string("model"));
  return static_cast<double>(info_of(model).cpu_hz) / 3'500'000.0;
}

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The Microbee model.", "mbee",
               {{"mbee", "16K Standard (Basic 5.10)"},
                {"mbeeic", "32K IC (Basic 5.22e)"},
                {"mbeepc85", "PC85 (Basic 5.25)"},
                {"mbee56", "56K/64K disk model"},
                {"mbee128", "128K"}});
    s.add_enum("pio_b7", "PIO B7 link",
               "What the PIO B7 pin is wired to on the motherboard: VSYNC (Telcom's clock), the optional RTC's "
               "interrupt, tied high, or reserved.",
               "VS", {{"VS", "VSYNC"}, {"RTC", "RTC"}, {"Tied high", "Tied high"}, {"Reserved", "Reserved"}});
    s.add_bool("accelerate_loaders", "Accelerate tape loaders",
               "While the ROM's tape loader counts the polls of the cassette input to time an edge, the tape is moved "
               "on to just before that edge and the counter adjusted: every edge is still timed from the signal, in "
               "a fraction of the time. Off, the tape loads in real time.", true);
    s.add_bool("quickload_autorun", "Autorun quickloads",
               "A .bee/.com/.mwb quickload starts at once, as MAME's quickload does by default.", true);
    s.add_bool("printer", "Printer",
               "A printer on the PIO's port A, printing to a file (the GUI keeps each print job in userdata/printer).",
               false);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("monitor", "Monitor",
               "The monitor's tube. Auto is colour on a colour machine and amber on the 16K Standard (MAME's "
               "choice when its monochrome monitor switch is left at colour).",
               "Auto",
               {{"Auto", "Auto"}, {"Colour", "Colour"}, {"Green", "Green"}, {"Amber", "Amber"}, {"White", "White"}});
    s.add_int("speaker_volume", "Speaker volume", "The speaker's volume.", 75, 0, 100);
    return s;
  }();
  return schema;
}

class Microbee;

struct Link {
  Microbee* m;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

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

struct Page {
  enum class Kind : std::uint8_t { Open, Ram, Rom, Video };
  Kind kind = Kind::Open;
  std::uint32_t offset = 0;
};

struct TapeMedia {
  std::vector<devices::TapeBlock> blocks;
};

struct TapeLink final : devices::TapeHost {
  explicit TapeLink(Microbee* core) : m(core) {}
  [[nodiscard]] std::int64_t total_cycles() const override;
  Microbee* m = nullptr;
};

class Microbee final : public Core,
                       private MemoryDomains,
                       private MediaBay,
                       private OnScreenKeyboard,
                       private DriveLight,
                       private TapeDeckStatus,
                       private Debuggable,
                       private Disassembler,
                       private Tracer,
                       private ExecHooks,
                       private emu::Printer,
                       private DriveActivity,
                       private DiskInfo {
  friend struct Link;
  friend struct TapeLink;

public:
  explicit Microbee(const CoreCreateParams& params);
  ~Microbee() override = default;

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override;
  [[nodiscard]] VideoView video() const override;
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override;
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void sync_state(StateArchive& archive) override;
  void put_settings(const SettingsValues& settings) override;

protected:
  [[nodiscard]] void* query_service(ServiceId id) override;

private:
  // ---- the machine ----
  void power_on();
  void reset_machine();
  void load_model_roms(const CoreCreateParams& params);
  void build_palette();

  [[nodiscard]] std::int64_t now() const { return cpu_.TotalExecutedCycles; }
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) const;
  void write_memory(std::uint16_t address, std::uint8_t value);
  std::uint8_t read_port(std::uint16_t port);
  void write_port(std::uint16_t port, std::uint8_t value);
  void acknowledge();
  void reti();
  void on_exec_fetch(std::uint16_t address);

  // ---- video, keyboard and sound ----
  void tick_crtc();
  [[nodiscard]] std::int64_t current_frame_cycles() const;
  [[nodiscard]] int current_frame_lines() const;
  [[nodiscard]] int current_chars_per_line() const;
  void draw_character(int column, int ma, int raster, bool display, bool cursor);
  void clear_picture();
  [[nodiscard]] bool key_at(std::uint16_t address) const;
  void scan_keyboard_address(std::uint16_t address);
  void read_controls(const InputFrame& input);
  void pio_port_b_output(std::uint8_t value);
  [[nodiscard]] std::uint8_t pio_port_b_read();
  void set_speaker(bool level);
  void tick_rtc();
  void watch_pio_b7();

  // ---- memory banking (the 128K) ----
  void setup_banks(std::uint8_t data, bool first_time, std::uint8_t bank_mask);
  void port_1c_write(std::uint8_t value);
  void port_50_write(std::uint8_t value);

  // ---- video RAM and attributes ----
  [[nodiscard]] std::uint8_t video_low_read(std::uint16_t offset) const;
  void video_low_write(std::uint16_t offset, std::uint8_t value);
  [[nodiscard]] std::uint8_t video_high_read(std::uint16_t offset) const;
  void video_high_write(std::uint16_t offset, std::uint8_t value);
  void load_character_set(std::uint8_t select);

  // ---- tape and quickload ----
  [[nodiscard]] bool tape_loaded() const { return deck_.loaded(); }
  [[nodiscard]] bool tape_playing() const { return deck_.playing(); }
  void tape_button(int button);
  void load_tape_media();
  void accelerate_loader(std::uint16_t address);
  void apply_quickload(const std::vector<std::uint8_t>& image, const std::string& name);
  void handle_quickload(std::vector<std::uint8_t> image, std::string name);

  // ---- PAK and NET cartridges ----
  [[nodiscard]] ImageSlot* cartridge_slot(std::size_t slot);
  [[nodiscard]] const ImageSlot* cartridge_slot(std::size_t slot) const;
  void fit_cartridge(std::vector<std::uint8_t>& socket, const std::vector<std::uint8_t>& built_in,
                     std::span<const std::uint8_t> image, bool restored);

  // ---- disks ----
  void load_drive(std::size_t drive);
  void fdc_motor_write(std::uint8_t value);
  [[nodiscard]] std::uint8_t fdc_status_read() const;
  [[nodiscard]] bool is_disk_slot(std::size_t slot) const {
    return info_.has_fdc && (slot == disk_slot_ || slot == disk_slot_ + 1);
  }
  [[nodiscard]] std::size_t disk_index(std::size_t slot) const { return slot - disk_slot_; }

  // ---- MediaBay ----
  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override;
  void select(std::size_t slot, std::optional<std::size_t> index) override;
  void remove(std::size_t slot, std::size_t index) override;
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override;
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override;
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override;
  bool set_write_protected(std::size_t slot, bool on) override;
  bool seek(std::size_t slot, std::size_t position) override;
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override;
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override;
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return is_disk_slot(slot) ? devices::merge_flux_streams(files) : std::nullopt;
  }

  // ---- TapeDeckStatus ----
  [[nodiscard]] std::size_t media_slot() const override { return kTapeSlot; }
  [[nodiscard]] bool loaded() const override { return tape_loaded(); }
  [[nodiscard]] bool playing() const override { return tape_playing(); }
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override;
  [[nodiscard]] double position_seconds() const override;
  [[nodiscard]] double length_seconds() const override;
  [[nodiscard]] Controls controls() const override;
  [[nodiscard]] bool tape_recording() const override { return deck_.recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  // ---- DriveLight ----
  [[nodiscard]] bool light_on() const override;
  [[nodiscard]] std::string light_label() const override;

  // ---- OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return microbee::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"microbee"}; }

  // ---- DriveActivity and DiskInfo ----
  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return info_.has_fdc ? 2 : 0; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override;
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override;
  [[nodiscard]] std::string drive_slot_id(int drive) const override {
    if (!info_.has_fdc || drive < 0 || drive >= 2) {
      return {};
    }
    return media_slots_[disk_slot_ + static_cast<std::size_t>(drive)].id;
  }

  // ---- printer ----
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----
  [[nodiscard]] std::vector<RegisterValue> registers() const override;
  bool set_register(std::string_view name, std::uint64_t value) override;
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }
  [[nodiscard]] std::string cpu_name() const override { return "Z80"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override;
  [[nodiscard]] std::string trace_header() const override { return devices::kZ80TraceHeader; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override;
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override;
  bool set_step_hook(std::function<void(const Step&)> hook) override;
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override;
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override;
  void hook_cpu();
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const;

  // ---- memory domains ----
  struct SystemBusDomain final : MemoryDomain {
    Microbee* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return m->read_memory(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      m->write_memory(static_cast<std::uint16_t>(address), value);
    }
  };
  [[nodiscard]] std::span<MemoryDomain* const> domains() override;
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  // ---- state ----
  ControllerDefinition controller_def_;
  Model model_ = Model::Mbee;
  ModelInfo info_ = info_of(Model::Mbee);
  enum class PioB7 : std::uint8_t { Vsync, Rtc, High, Low };
  PioB7 pio_b7_link_ = PioB7::Vsync;
  bool accelerate_ = true;
  bool quickload_autorun_ = true;
  bool printer_fitted_ = false;
  int mono_palette_ = 0;  // 0 colour, 1 green, 2 amber, 3 white

  CrtcListener crtc_listener_;
  Cpu cpu_;
  devices::Z80Pio pio_;
  Crtc crtc_;
  devices::StereoSynth synth_;
  devices::Mc146818 rtc_;
  devices::Wd1772 fdc_; // as a WD1793
  std::array<devices::FloppyDrive, 2> floppy_;
  TapeLink tape_link_;
  devices::TapeDeck deck_;

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> basic_rom_;
  std::vector<std::uint8_t> rom_low_;   // the 128K's maincpu region (bn54 at the start)
  std::vector<std::uint8_t> pal_;
  std::vector<std::uint8_t> net_rom_;
  std::vector<std::uint8_t> pak_rom_;
  std::vector<std::uint8_t> chargen_;
  std::vector<std::uint8_t> prom_;
  std::vector<std::uint8_t> vram_;
  std::vector<std::uint8_t> pram_;
  std::vector<std::uint8_t> cram_;

  std::uint8_t m_08_ = 0;
  bool m_09_ = false;
  std::uint8_t m_0a_ = 0;
  bool m_0b_ = false;
  std::uint8_t m_1c_ = 0;
  bool pio_b7_vsync_ = false; // the levels the PIO last saw
  bool pio_b7_rtc_ = false;

  std::array<Page, 16> read_pages_{};
  std::array<Page, 16> write_pages_{};
  std::array<std::uint8_t, 33> bank_array_{};
  std::uint8_t last_fetch_ = 0;
  std::uint8_t ack_vector_ = 0xFF;

  std::array<std::uint8_t, 8> matrix_{};
  std::array<std::array<int, 8>, 8> key_index_{};
  std::vector<std::size_t> tape_buttons_;
  std::array<bool, 6> tape_held_{};
  std::size_t btn_reset_ = 0;
  std::size_t btn_power_ = 0;
  bool reset_held_ = false;
  bool power_held_ = false;
  bool polled_ = false;

  std::int64_t crtc_next_master_ = 8;
  std::int64_t frame_start_cycle_ = 0;
  int64_t video_row_ = 0;
  int frame_width_ = 8;
  int frame_height_ = 1;
  bool render_video_frame_ = true;

  std::vector<std::uint32_t> pixels_;
  std::array<std::uint32_t, 100> palette_{};
  std::vector<std::int16_t> audio_output_;
  std::span<const std::int16_t> audio_;
  int speaker_level_ = 0;
  int speaker_volume_ = 4500;
  bool speaker_on_ = false;

  // the printer
  std::uint8_t printer_data_ = 0;
  std::vector<std::uint8_t> printed_;
  static constexpr std::size_t kPrintedRoom = 32768;

  // the RTC's microseconds
  int rtc_accumulator_ = 0;

  // the cartridges' sockets
  static constexpr std::size_t kPakSize = 0x2000, kPakBanks = 16, kNetSize = 0x1000;

  // the tape
  static constexpr std::size_t kTapeSlot = 0;
  MediaQueue<TapeMedia> tapes_;
  std::optional<std::size_t> in_deck_;
  std::uint64_t accelerate_hits_ = 0;

  // the quickload (a snapshot-like slot)
  std::string quick_name_;
  std::vector<std::uint8_t> quick_pending_image_;
  std::string quick_pending_name_;
  bool quick_pending_ = false;
  std::size_t quick_slot_ = 0;

  // the cartridges, of the models that start in BASIC, and the ROMs they come with in the same sockets
  std::size_t pak_slot_ = 0, net_slot_ = 0;
  std::vector<std::uint8_t> built_in_pak_, built_in_net_;
  ImageSlot pak_{{"pak", "PAK cartridge", {"mbp"}, false},
                 [](std::span<const std::uint8_t> image, const std::string&) {
                   if (image.empty() || image.size() > 2 * kPakSize || image.size() % 0x1000 != 0) {
                     throw std::runtime_error("Not a Microbee PAK cartridge: it has 4K, 8K or 16K");
                   }
                 },
                 [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
                   fit_cartridge(pak_rom_, built_in_pak_, image, restored);
                 }};
  ImageSlot net_{{"net", "NET cartridge", {"mbn"}, false},
                 [this](std::span<const std::uint8_t> image, const std::string&) {
                   if (image.size() != kNetSize && (image.size() != 2 * kNetSize || model_ == Model::Mbee)) {
                     throw std::runtime_error(model_ == Model::Mbee ? "This Microbee's NET cartridges have 4K"
                                                                    : "Not a Microbee NET cartridge: it has 4K or 8K");
                   }
                 },
                 [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
                   fit_cartridge(net_rom_, built_in_net_, image, restored);
                 }};

  // the disks
  std::size_t disk_slot_ = 0;
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_;
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};

  FrameCounters counters_;

  // the debug hooks (not state)
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain vram_domain_{"VRAM", {}};
  ByteSpanDomain pram_domain_{"PCG RAM", {}};
  ByteSpanDomain cram_domain_{"Colour RAM", {}};
  ByteSpanDomain rom_domain_{"BASIC ROM", {}, false};
  SystemBusDomain bus_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;
  std::vector<MediaSlot> media_slots_;
};

// ---- helpers ----

std::uint8_t bit_swap8(std::uint8_t value, int b7, int b6, int b5, int b4, int b3, int b2, int b1, int b0) {
  return static_cast<std::uint8_t>(((value >> b7) & 1) << 7 | ((value >> b6) & 1) << 6 |
                                   ((value >> b5) & 1) << 5 | ((value >> b4) & 1) << 4 |
                                   ((value >> b3) & 1) << 3 | ((value >> b2) & 1) << 2 |
                                   ((value >> b1) & 1) << 1 | ((value >> b0) & 1));
}

std::uint32_t rgb(std::uint8_t r, std::uint8_t g, std::uint8_t b) {
  return 0xFF000000u | (static_cast<std::uint32_t>(r) << 16) | (static_cast<std::uint32_t>(g) << 8) | b;
}

std::string lower_extension(const std::string& name) {
  const auto dot = name.rfind('.');
  std::string ext = dot == std::string::npos ? std::string() : name.substr(dot + 1);
  for (auto& c : ext) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return ext;
}

// ---- Core ----

Microbee::Microbee(const CoreCreateParams& params)
    : controller_def_("Microbee Controller"),
      cpu_(Link{this}),
      crtc_(Crtc::Type::Sy6545, crtc_listener_),
      tape_link_(this),
      deck_(tape_link_, tape_ratio(params.sync_settings)) {
  const auto& sync = params.sync_settings;
  model_ = model_from_string(sync.get_string("model"));
  info_ = info_of(model_);
  const std::string& link = sync.get_string("pio_b7");
  pio_b7_link_ = link == "VS"          ? PioB7::Vsync
                 : link == "RTC"       ? PioB7::Rtc
                 : link == "Tied high" ? PioB7::High
                                       : PioB7::Low;
  accelerate_ = sync.get_bool("accelerate_loaders");
  quickload_autorun_ = sync.get_bool("quickload_autorun");
  printer_fitted_ = sync.get_bool("printer");

  ram_.assign(info_.ram_size, 0);
  vram_.assign(0x800, 0);
  pram_.assign(0x1000, 0);
  if (info_.colour) {
    cram_.assign(0x800, 0);
  }
  pixels_.assign(static_cast<std::size_t>(kCaptureWidth) * kCaptureHeight, kBlack);
  printed_.reserve(kPrintedRoom);
  load_model_roms(params);
  build_palette();

  for (auto& row : key_index_) {
    row.fill(-1);
  }
  for (std::size_t port = 0; port < microbee::kMatrix.size(); ++port) {
    for (std::size_t bit = 0; bit < 8; ++bit) {
      if (microbee::kMatrix[port][bit] != nullptr) {
        key_index_[port][bit] =
            static_cast<int>(controller_def_.add_button(microbee::kMatrix[port][bit], "Keyboard"));
      }
    }
  }
  for (const char* name : {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
    tape_buttons_.push_back(controller_def_.add_button(name, "Tape"));
  }
  btn_reset_ = controller_def_.add_button("Reset", "Power");
  btn_power_ = controller_def_.add_button("Power", "Power");

  pio_.in_pb = [this] { return pio_port_b_read(); };
  pio_.out_pb = [this](std::uint8_t value) { pio_port_b_output(value); };
  pio_.out_pa = [this](std::uint8_t value) { printer_data_ = value; };
  pio_.out_ardy = [this](bool ready) {
    if (ready && printer_fitted_ && printed_.size() < kPrintedRoom) {
      printed_.push_back(printer_data_);
    }
  };
  pio_.int_callback = [this](bool state) {
    cpu_.FlagI = state;
  };

  if (info_.has_fdc) {
    floppy_[0].set_profile(devices::FloppyDriveProfile::kFloppy35);
    floppy_[1].set_profile(devices::FloppyDriveProfile::kFloppy35);
    fdc_.drives = {&floppy_[0], &floppy_[1]};
    fdc_.set_1793(true);
    fdc_.set_drive_ready(true);
    fdc_.set_type1_commit_us(32);
    fdc_.set_external_motor(true);
    fdc_.configure_timing(info_.cpu_hz);
  }
  synth_.set_rates(static_cast<double>(info_.cpu_hz), static_cast<double>(kAudioSampleRate));

  media_slots_.push_back({"tape", "Tape", {"tap", "wav", "csw"}});
  if (info_.has_fdc) {
    disk_slot_ = media_slots_.size();
    media_slots_.push_back(
        {"disk1", "Drive A", devices::with_flux_extensions({"dsk", "edsk", "img", "ss80", "ds40", "ds80"})});
    media_slots_.push_back(
        {"disk2", "Drive B", devices::with_flux_extensions({"dsk", "edsk", "img", "ss80", "ds40", "ds80"})});
  } else {
    quick_slot_ = media_slots_.size();
    media_slots_.push_back({"quickload", "Quickload", {"bee", "com", "mwb", "bin"}, false});
    pak_slot_ = media_slots_.size();
    media_slots_.push_back(pak_.slot());
    net_slot_ = media_slots_.size();
    media_slots_.push_back(net_.slot());
    built_in_pak_ = pak_rom_;
    built_in_net_ = net_rom_;
  }

  put_settings(params.settings);
  power_on();
}

void Microbee::load_model_roms(const CoreCreateParams& params) {
  const auto load = [&](const char* id, std::size_t expected) {
    auto bytes = params.firmware ? params.firmware(id) : std::nullopt;
    if (!bytes || bytes->size() != expected) {
      throw std::runtime_error(std::string("The Microbee needs its firmware (") + id +
                               "): see the firmware manager.");
    }
    return std::move(*bytes);
  };
  const auto append = [](std::vector<std::uint8_t>& to, const std::vector<std::uint8_t>& from) {
    to.insert(to.end(), from.begin(), from.end());
  };
  switch (model_) {
  case Model::Mbee: {
    for (const char* id : {"microbee.bas510a", "microbee.bas510b", "microbee.bas510c", "microbee.bas510d"}) {
      append(basic_rom_, load(id, 0x1000));
    }
    const auto font = load("microbee.charrom.ic13", 0x800);
    chargen_.resize(0x1000);
    std::copy_n(font.begin(), 0x800, chargen_.begin());
    std::copy_n(font.begin(), 0x800, chargen_.begin() + 0x800);
    prom_ = load("microbee.prom.ic16", 0x20);
    break;
  }
  case Model::MbeeIc: {
    basic_rom_ = load("microbee.bas522.low", 0x2000);
    append(basic_rom_, load("microbee.bas522e.high", 0x2000));
    net_rom_ = load("microbee.telcom10", 0x1000);
    pak_rom_.assign(0x20000, 0xFF);
    const auto wbee = load("microbee.wbee12", 0x2000);
    const auto help = load("microbee.help1", 0x2000);
    std::copy(wbee.begin(), wbee.end(), pak_rom_.begin());
    std::copy(help.begin(), help.end(), pak_rom_.begin() + 0x2000);
    chargen_ = load("microbee.charrom", 0x1000);
    prom_ = load("microbee.prom.ic7", 0x20);
    break;
  }
  case Model::MbeePc85: {
    basic_rom_ = load("microbee.bas525a", 0x2000);
    append(basic_rom_, load("microbee.bas525b", 0x2000));
    net_rom_ = load("microbee.telcom321a", 0x2000);
    pak_rom_.assign(0x20000, 0xFF);
    const auto wbee = load("microbee.wbee13r3", 0x2000);
    const auto help = load("microbee.help2", 0x2000);
    const auto shell = load("microbee.shell", 0x2000);
    std::copy(wbee.begin(), wbee.end(), pak_rom_.begin());
    std::copy(help.begin(), help.end(), pak_rom_.begin() + 0x2000);
    std::copy(shell.begin(), shell.end(), pak_rom_.begin() + 0xa000);
    chargen_ = load("microbee.charrom", 0x1000);
    prom_ = load("microbee.prom.ic7", 0x20);
    break;
  }
  case Model::Mbee56: {
    basic_rom_ = load("microbee.56kb", 0x1000);
    chargen_ = load("microbee.charrom", 0x1000);
    prom_ = load("microbee.prom.ic7", 0x20);
    break;
  }
  case Model::Mbee128: {
    rom_low_.assign(0x8000, 0);
    const auto bn54 = load("microbee.bn54", 0x2000);
    std::copy(bn54.begin(), bn54.end(), rom_low_.begin());
    pal_ = load("microbee.silver", 0x4000);
    chargen_ = load("microbee.charrom", 0x1000);
    prom_ = load("microbee.prom.ic7", 0x20);
    break;
  }
  }
}

void Microbee::build_palette() {
  palette_.fill(kBlack);
  constexpr std::uint8_t kBgLevel[4] = {0x00, 0x54, 0xA0, 0xFF};
  constexpr std::uint8_t kFgLevel[4] = {0x00, 0xA0, 0xFF, 0xFF};
  for (int index = 0; index < 64; ++index) {
    const int red = ((index >> 3) & 1) * 2 + (index & 1);
    const int green = ((index >> 4) & 1) * 2 + ((index >> 1) & 1);
    const int blue = ((index >> 5) & 1) * 2 + ((index >> 2) & 1);
    palette_[static_cast<std::size_t>(index)] =
        rgb(kBgLevel[red], kBgLevel[green], kBgLevel[blue]);
  }
  for (int index = 0; index < 32 && index < static_cast<int>(prom_.size()); ++index) {
    const std::uint8_t bits = prom_[static_cast<std::size_t>(index)];
    const int red = ((bits >> 2) & 1) | (((bits >> 5) & 1) << 1);
    const int green = ((bits >> 1) & 1) | (((bits >> 4) & 1) << 1);
    const int blue = (bits & 1) | (((bits >> 3) & 1) << 1);
    palette_[static_cast<std::size_t>(64 + index)] =
        rgb(kFgLevel[red], kFgLevel[green], kFgLevel[blue]);
  }
  palette_[96] = rgb(0x00, 0x00, 0x00);
  palette_[97] = rgb(0x00, 0xFF, 0x00);
  palette_[98] = rgb(0xF7, 0xAA, 0x00);
  palette_[99] = rgb(0xFF, 0xFF, 0xFF);
}

void Microbee::power_on() {
  std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
  std::fill(vram_.begin(), vram_.end(), std::uint8_t{0});
  std::fill(pram_.begin(), pram_.end(), std::uint8_t{0});
  if (!cram_.empty()) {
    std::fill(cram_.begin(), cram_.end(), std::uint8_t{0});
  }
  bank_array_.fill(0);
  for (auto& page : read_pages_) {
    page = Page{};
  }
  for (auto& page : write_pages_) {
    page = Page{};
  }
  const std::int64_t cycles = cpu_.TotalExecutedCycles;
  cpu_.Reset();
  cpu_.TotalExecutedCycles = cycles;
  pio_.reset();
  crtc_.hard_reset();
  if (info_.has_fdc) {
    fdc_.reset();
    for (auto& drive : floppy_) {
      drive.motor_on = false;
    }
  }
  if (info_.rtc) {
    rtc_ = devices::Mc146818();
  }
  rtc_accumulator_ = 0;
  speaker_on_ = false;
  speaker_level_ = 0;
  synth_.clear();
  printed_.clear();
  crtc_next_master_ = (cycles * info_.cpu_master_ticks / 8 + 1) * 8;
  frame_start_cycle_ = cycles;
  reset_machine();
}

void Microbee::reset_machine() {
  cpu_.ResetLine();
  cpu_.set_reg16(Cpu::PCl, Cpu::PCh, info_.reset_pc);
  pio_.reset();
  crtc_.reset();
  m_08_ = 0;
  m_09_ = false;
  m_0a_ = 0;
  m_0b_ = false;
  m_1c_ = 0;
  pio_b7_vsync_ = false;
  pio_b7_rtc_ = false;
  std::copy_n(chargen_.begin(), std::min<std::size_t>(0x800, chargen_.size()), pram_.begin());
  if (info_.has_fdc) {
    fdc_.reset();
    for (auto& drive : floppy_) {
      drive.motor_on = false;
    }
  }
  if (info_.banked) {
    bank_array_.fill(0);
    setup_banks(0, true, 3);
  }
  cpu_.FlagI = pio_.interrupt_request();
  polled_ = false;
}

void Microbee::put_settings(const SettingsValues& settings) {
  const auto& monitor = settings.get_string("monitor");
  if (monitor == "Green") {
    mono_palette_ = 1;
  } else if (monitor == "Amber") {
    mono_palette_ = 2;
  } else if (monitor == "White") {
    mono_palette_ = 3;
  } else if (monitor == "Colour") {
    mono_palette_ = info_.colour ? 0 : 2;
  } else {
    mono_palette_ = info_.colour ? 0 : 2;
  }
  speaker_volume_ = static_cast<int>(std::clamp<std::int64_t>(settings.get_int("speaker_volume"), 0, 100) * 60);
}

// ---- memory ----

std::uint8_t Microbee::read_memory(std::uint16_t address) const {
  if (info_.banked) {
    const auto& page = read_pages_[address >> 12];
    const int offset = address & 0x0FFF;
    switch (page.kind) {
    case Page::Kind::Ram:
      return ram_[page.offset + static_cast<std::uint32_t>(offset)];
    case Page::Kind::Rom:
      return page.offset + static_cast<std::uint32_t>(offset) < rom_low_.size()
                 ? rom_low_[page.offset + static_cast<std::uint32_t>(offset)]
                 : 0x00;
    case Page::Kind::Video:
      return offset < 0x800 ? video_low_read(static_cast<std::uint16_t>(offset))
                            : video_high_read(static_cast<std::uint16_t>(offset - 0x800));
    case Page::Kind::Open:
    default:
      return 0xFF;
    }
  }
  if (model_ == Model::Mbee56) {
    if (address < 0xE000) {
      return ram_[address];
    }
    if (address < 0xF000) {
      return address - 0xE000 < basic_rom_.size() ? basic_rom_[address - 0xE000] : 0xFF;
    }
    if (address < 0xF800) {
      return video_low_read(static_cast<std::uint16_t>(address - 0xF000));
    }
    return video_high_read(static_cast<std::uint16_t>(address - 0xF800));
  }
  if (address < 0x8000) {
    return ram_[address];
  }
  if (address < 0xC000) {
    return basic_rom_[address - 0x8000];
  }
  if (address < 0xE000) {
    if (pak_rom_.empty()) {
      return 0xFF;
    }
    const std::size_t at = static_cast<std::size_t>(m_0a_ & 0x0F) * 0x2000 + (address - 0xC000);
    return at < pak_rom_.size() ? pak_rom_[at] : 0xFF;
  }
  if (address < 0xF000) {
    if (net_rom_.empty()) {
      return 0xFF;
    }
    const std::size_t offset = address - 0xE000;
    if (net_rom_.size() > 0x1000 && m_09_) {
      return net_rom_[0x1000 + offset];
    }
    return net_rom_[offset];
  }
  if (address < 0xF800) {
    return video_low_read(static_cast<std::uint16_t>(address - 0xF000));
  }
  return video_high_read(static_cast<std::uint16_t>(address - 0xF800));
}

void Microbee::write_memory(std::uint16_t address, std::uint8_t value) {
  if (info_.banked) {
    const auto& page = write_pages_[address >> 12];
    const int offset = address & 0x0FFF;
    switch (page.kind) {
    case Page::Kind::Ram:
      ram_[page.offset + static_cast<std::uint32_t>(offset)] = value;
      break;
    case Page::Kind::Video:
      if (offset < 0x800) {
        video_low_write(static_cast<std::uint16_t>(offset), value);
      } else {
        video_high_write(static_cast<std::uint16_t>(offset - 0x800), value);
      }
      break;
    default:
      break;
    }
    return;
  }
  if (model_ == Model::Mbee56) {
    if (address < 0xE000) {
      ram_[address] = value;
      return;
    }
    if (address < 0xF000) {
      return;
    }
    if (address < 0xF800) {
      video_low_write(static_cast<std::uint16_t>(address - 0xF000), value);
    } else {
      video_high_write(static_cast<std::uint16_t>(address - 0xF800), value);
    }
    return;
  }
  if (address < 0x8000) {
    ram_[address] = value;
    return;
  }
  if (address < 0xF000) {
    return;
  }
  if (address < 0xF800) {
    video_low_write(static_cast<std::uint16_t>(address - 0xF000), value);
  } else {
    video_high_write(static_cast<std::uint16_t>(address - 0xF800), value);
  }
}

std::uint8_t Microbee::video_low_read(std::uint16_t offset) const {
  if ((m_1c_ & 0x9F) == 0x90) {
    return 0xFF;  // (premium attribute RAM; the premium models are not part of this core)
  }
  if (m_0b_) {
    return pram_[offset & 0x07FF];
  }
  return vram_[offset & 0x07FF];
}

void Microbee::video_low_write(std::uint16_t offset, std::uint8_t value) {
  if ((m_1c_ & 0x10) != 0) {
    return;  // non-premium attribute writes are discarded
  }
  vram_[offset & 0x07FF] = value;
}

std::uint8_t Microbee::video_high_read(std::uint16_t offset) const {
  if ((m_08_ & 0x40) != 0 && info_.colour) {
    return cram_[offset & 0x07FF];
  }
  const std::size_t bank = static_cast<std::size_t>(((m_1c_ & 15) + 1) << 11);
  return pram_[(bank | (offset & 0x07FF)) & 0x0FFF];
}

void Microbee::video_high_write(std::uint16_t offset, std::uint8_t value) {
  if ((m_08_ & 0x40) != 0 && !m_0b_ && info_.colour) {
    cram_[offset & 0x07FF] = value;
    return;
  }
  const std::size_t bank = static_cast<std::size_t>(((m_1c_ & 15) + 1) << 11);
  pram_[(bank | (offset & 0x07FF)) & 0x0FFF] = value;
}

void Microbee::load_character_set(std::uint8_t select) {
  const std::size_t source = ((select & 0x30) == 0x20) ? 0x800 : 0x000;
  std::copy_n(chargen_.begin() + static_cast<std::ptrdiff_t>(source), 0x800, pram_.begin());
}

void Microbee::setup_banks(std::uint8_t data, bool first_time, std::uint8_t bank_mask) {
  (void)first_time;
  bank_mask &= 7;
  const int dbank = static_cast<int>(info_.ram_size / 0x1000);
  const std::uint8_t extra_bits = static_cast<std::uint8_t>((data & 0xC0) & (dbank - 1));
  data &= 0x3F;
  const std::uint8_t bank_data = static_cast<std::uint8_t>(bit_swap8(data, 7, 5, 3, 2, 4, 6, 1, 0) & 0x3B);
  bank_array_[0] = bank_data;
  int p_bank = 1;
  for (int b_bank = 0; b_bank < 16; ++b_bank) {
    const std::uint8_t bank_address =
        static_cast<std::uint8_t>(bit_swap8(static_cast<std::uint8_t>(b_bank), 7, 4, 5, 3, 1, 2, 6, 0) & 0x1F);
    std::uint8_t byte = pal_[bank_address | (bank_data << 8) | 0x82];
    byte = bit_swap8(byte, 7, 5, 0, 3, 6, 2, 1, 4);
    bank_array_[static_cast<std::size_t>(p_bank)] = byte;
    std::uint8_t bank_byte = byte;
    if ((data & 0x20) == 0) {
      bank_byte &= static_cast<std::uint8_t>(~0x04);
    }
    Page read_page;
    if ((bank_byte & 0x10) == 0) {
      read_page.kind = Page::Kind::Video;
    } else if ((bank_byte & 0x08) == 0) {
      read_page.kind = Page::Kind::Rom;
      read_page.offset = static_cast<std::uint32_t>(b_bank & 3) * 0x1000u;
    } else {
      const std::uint32_t ram_bank = extra_bits + static_cast<std::uint32_t>(b_bank & 7) +
                                     (static_cast<std::uint32_t>(bank_byte & bank_mask) << 3);
      read_page.kind = Page::Kind::Ram;
      read_page.offset = ram_bank * 0x1000u;
    }
    read_pages_[static_cast<std::size_t>(b_bank)] = read_page;
    ++p_bank;

    byte = pal_[bank_address | (bank_data << 8) | 0xC0];
    byte = bit_swap8(byte, 7, 5, 0, 3, 6, 2, 1, 4);
    bank_array_[static_cast<std::size_t>(p_bank)] = byte;
    bank_byte = byte;
    if ((data & 0x20) == 0) {
      bank_byte &= static_cast<std::uint8_t>(~0x04);
    }
    Page write_page;
    if ((bank_byte & 0x10) == 0) {
      write_page.kind = Page::Kind::Video;
    } else {
      const std::uint32_t ram_bank = extra_bits + static_cast<std::uint32_t>(b_bank & 7) +
                                     (static_cast<std::uint32_t>(bank_byte & bank_mask) << 3);
      write_page.kind = Page::Kind::Ram;
      write_page.offset = ram_bank * 0x1000u;
    }
    write_pages_[static_cast<std::size_t>(b_bank)] = write_page;
    ++p_bank;
  }
}

void Microbee::port_1c_write(std::uint8_t value) {
  m_1c_ = static_cast<std::uint8_t>(value & 0x30);
}

void Microbee::port_50_write(std::uint8_t value) {
  const std::uint8_t mask = static_cast<std::uint8_t>(((info_.ram_size / 0x8000) - 1) & 7);
  setup_banks(value, false, mask);
}

// ---- the bus ----

std::uint8_t Microbee::read_port(std::uint16_t port) {
  const auto low = static_cast<std::uint8_t>(port & 0xFF);
  switch (low) {
  case 0x00: case 0x01: case 0x02: case 0x03:
    return pio_.read_alt(static_cast<int>(low & 0x03));
  case 0x04:
    return 0xFF;
  case 0x06:
    return 0xFF;
  case 0x07:
    return info_.rtc ? rtc_.read() : 0xFF;
  case 0x08:
    return (model_ == Model::Mbee) ? 0xFF : m_08_;
  case 0x09:
    return 0xFF;
  case 0x0A:
    if (model_ == Model::MbeeIc || model_ == Model::MbeePc85) {
      m_09_ = ((port >> 8) & 1) != 0;
      return m_09_ ? 1 : 0;
    }
    return 0xFF;
  case 0x0B:
    return 0xFF;
  case 0x0C:
    polled_ = true;
    return crtc_.status_read();
  case 0x0D:
    return static_cast<std::uint8_t>(crtc_.read_data());
  case 0x1C: case 0x1D: case 0x1E: case 0x1F:
    return model_ == Model::Mbee128 ? m_1c_ : 0xFF;
  case 0x44: case 0x45: case 0x46: case 0x47:
    if (!info_.has_fdc) {
      return 0xFF;
    }
    switch (low & 0x03) {
    case 0:
      return fdc_.read(0);
    case 1:
      return fdc_.read(1);
    case 2:
      return fdc_.read(2);
    default:
      return fdc_.read(3);
    }
  case 0x48: case 0x49: case 0x4A: case 0x4B:
  case 0x4C: case 0x4D: case 0x4E: case 0x4F:
    return info_.has_fdc ? fdc_status_read() : 0xFF;
  default:
    return 0xFF;
  }
}

void Microbee::write_port(std::uint16_t port, std::uint8_t value) {
  if (port_write_hook_) [[unlikely]] {
    port_write_hook_(port, value);
  }
  const auto low = static_cast<std::uint8_t>(port & 0xFF);
  switch (low) {
  case 0x00: case 0x01: case 0x02: case 0x03: {
    pio_.write_alt(static_cast<int>(low & 0x03), value);
    if ((low & 0x03) == 0x02) {
      pio_port_b_output(pio_.output_b());
    }
    break;
  }
  case 0x04:
    if (info_.rtc) {
      rtc_.set_address(value);
    }
    break;
  case 0x06:
    if (info_.rtc) {
      rtc_.write(value);
    }
    break;
  case 0x08:
    if (model_ != Model::Mbee) {
      m_08_ = static_cast<std::uint8_t>(value & 0x4E);
    }
    break;
  case 0x09:
    break;
  case 0x0A:
    if (model_ == Model::MbeeIc || model_ == Model::MbeePc85) {
      m_0a_ = static_cast<std::uint8_t>(value & 0x0F);
    }
    break;
  case 0x0B:
    m_0b_ = (value & 0x01) != 0;
    break;
  case 0x0C:
    crtc_.write_index(value & 0x1F);
    break;
  case 0x0D: {
    const int index = crtc_.index();
    if (index == 12) {
      const int before = crtc_.reg(12) & 0x3F;
      crtc_.write_data(value);
      if ((crtc_.reg(12) & 0x3F) != before) {
        load_character_set(static_cast<std::uint8_t>(crtc_.reg(12)));
      }
    } else {
      crtc_.write_data(value);
      if (index == 31) {
        polled_ = true;
        const std::uint16_t update = crtc_.update_address();
        if (key_at(update)) {
          crtc_.assert_light_pen(update);
        }
      }
    }
    break;
  }
  case 0x1C: case 0x1D: case 0x1E: case 0x1F:
    if (model_ == Model::Mbee128) {
      port_1c_write(value);
    }
    break;
  case 0x44: case 0x45: case 0x46: case 0x47:
    if (info_.has_fdc) {
      switch (low & 0x03) {
      case 0:
        fdc_.write(0, value);
        break;
      case 1:
        fdc_.write(1, value);
        break;
      case 2:
        fdc_.write(2, value);
        break;
      default:
        fdc_.write(3, value);
        break;
      }
    }
    break;
  case 0x48: case 0x49: case 0x4A: case 0x4B:
  case 0x4C: case 0x4D: case 0x4E: case 0x4F:
    if (info_.has_fdc) {
      fdc_motor_write(value);
    }
    break;
  case 0x50: case 0x51: case 0x52: case 0x53:
  case 0x54: case 0x55: case 0x56: case 0x57:
    if (model_ == Model::Mbee128) {
      port_50_write(value);
    }
    break;
  default:
    break;
  }
}

void Microbee::acknowledge() {
  ack_vector_ = pio_.interrupt_request() ? pio_.acknowledge() : 0xFF;
  cpu_.FlagI = pio_.interrupt_request();
}

void Microbee::reti() {
  pio_.reti();
  cpu_.FlagI = pio_.interrupt_request();
}

void Microbee::on_exec_fetch(std::uint16_t address) {
  if (accelerate_ && tape_playing()) {
    accelerate_loader(address);
  }
}

std::uint8_t Link::FetchMemory(std::uint16_t address) {
  const std::uint8_t value = m->read_memory(address);
  if (value == 0x4D && m->last_fetch_ == 0xED) {
    m->reti();
  }
  m->last_fetch_ = value;
  return value;
}

std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (m->ram_access_hook_) [[unlikely]] {
    m->ram_access_hook_(address, false);
  }
  return m->read_memory(address);
}

void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (m->ram_access_hook_) [[unlikely]] {
    m->ram_access_hook_(address, true);
  }
  m->write_memory(address, value);
}

std::uint8_t Link::ReadHardware(std::uint16_t port) { return m->read_port(port); }

void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { m->write_port(port, value); }

std::uint8_t Link::FetchDB() { return m->ack_vector_; }

void Link::IRQACKCallback() { m->acknowledge(); }

void Link::OnExecFetch(std::uint16_t address) { m->on_exec_fetch(address); }

// ---- video, keyboard and sound ----

int Microbee::current_chars_per_line() const {
  const int chars = static_cast<int>(crtc_.reg(0)) + 1;
  return chars > 1 ? chars : (model_ == Model::Mbee ? 96 : 108);
}

int Microbee::current_frame_lines() const {
  const int row_lines = (static_cast<int>(crtc_.reg(9)) & 0x1F) + 1;
  const int lines = (static_cast<int>(crtc_.reg(4)) + 1) * row_lines + (static_cast<int>(crtc_.reg(5)) & 0x1F);
  return lines > 1 ? lines : 313;
}

std::int64_t Microbee::current_frame_cycles() const {
  const std::int64_t chars = static_cast<std::int64_t>(current_chars_per_line()) * current_frame_lines();
  if (model_ == Model::Mbee) {
    return (chars * 4 + 2) / 3;  // the 2 MHz CPU's 4/3 T-states a 1.5 MHz CRTC character
  }
  return chars * 2;  // 3.375 MHz CPU, 1.6875 MHz CRTC
}

void Microbee::clear_picture() {
  for (int row = 0; row < frame_height_; ++row) {
    auto* line = pixels_.data() + static_cast<std::size_t>(row) * kCaptureWidth;
    std::fill_n(line, frame_width_, kBlack);
  }
}

void Microbee::tick_crtc() {
  const std::int64_t master = now() * info_.cpu_master_ticks;
  while (crtc_next_master_ <= master) {
    crtc_next_master_ += 8;
    const int column = crtc_.c0();
    const int address = crtc_.vma() & 0x3FFF;
    const int raster = crtc_.ra();
    const bool display = crtc_.disptmg();
    const bool cursor = crtc_.cudisp();
    if (display && !m_0b_ && (address & 0x0F) == 0) {
      scan_keyboard_address(static_cast<std::uint16_t>(address));
    }
    if (render_video_frame_) {
      draw_character(column, address, raster, display, cursor);
    }
    crtc_.clock();
    if (crtc_.c0() == 0) {
      ++video_row_;
    }
  }
}

void Microbee::draw_character(int column, int address, int raster, bool display, bool cursor) {
  const int chars = std::max(1, static_cast<int>(crtc_.reg(0)) + 1);
  const int sync_column = static_cast<int>(crtc_.reg(2)) % chars;
  const int screen_column = ((column - sync_column) % chars + chars) % chars;
  const int screen_x = screen_column * 8;
  if (screen_x < 0 || screen_x + 8 > frame_width_) {
    return;
  }
  const int height = std::max(1, frame_height_);
  const int row_lines = (static_cast<int>(crtc_.reg(9)) & 0x1F) + 1;
  const int sync_line = (static_cast<int>(crtc_.reg(7)) * row_lines) % height;
  const int crtc_line = crtc_.c4() * row_lines + crtc_.c9();
  const int screen_row = static_cast<int>(((crtc_line - sync_line) % height + height) % height);
  auto* line = pixels_.data() + static_cast<std::size_t>(screen_row) * kCaptureWidth + screen_x;
  if (!display) {
    for (int i = 0; i < 8; ++i) {
      line[i] = kBlack;
    }
    return;
  }
  const int memory = address & 0x07FF;
  const std::uint8_t character = vram_[static_cast<std::size_t>(memory)];
  const std::uint8_t glyph = static_cast<std::uint8_t>(
      pram_[(static_cast<std::size_t>(character) << 4) | static_cast<std::size_t>(raster & 0x0F)]);
  const std::uint8_t bits = cursor ? static_cast<std::uint8_t>(glyph ^ 0xFF) : glyph;
  std::uint32_t foreground = 0;
  std::uint32_t background = 0;
  if (mono_palette_ != 0) {
    foreground = palette_[static_cast<std::size_t>(96 + mono_palette_)];
    background = palette_[96];
  } else {
    const std::uint8_t colour = cram_[static_cast<std::size_t>(memory)];
    const std::uint8_t colourm = static_cast<std::uint8_t>((m_08_ >> 1) & 0x07);
    foreground = palette_[static_cast<std::size_t>(64 + (colour & 0x1F))];
    background = palette_[static_cast<std::size_t>(((colour & 0xE0) >> 2) | colourm)];
  }
  for (int i = 0; i < 8; ++i) {
    line[i] = ((bits >> (7 - i)) & 1) != 0 ? foreground : background;
  }
}

bool Microbee::key_at(std::uint16_t address) const {
  const int port = (address >> 7) & 7;
  const int bit = (address >> 4) & 7;
  bool keydown = ((matrix_[static_cast<std::size_t>(port)] >> bit) & 1) != 0;
  if (!keydown) {
    // MAME's oldkb_matrix_r: the premium-style cursor keys also act as Ctrl+E/X/S/D on the old keyboard.
    std::uint8_t extra = 0;
    if (port == 0 || port == 2 || port == 3) {
      extra = matrix_[7];
    } else if (port == 7) {
      extra = matrix_[7];
    }
    if (extra != 0) {
      if ((extra & 0x01) != 0) {
        if (port == 7 && bit == 1) {
          keydown = true;
        }
        if (port == 0 && bit == 5) {
          keydown = true;
        }
      } else if ((extra & 0x04) != 0) {
        if (port == 7 && bit == 1) {
          keydown = true;
        }
        if (port == 3 && bit == 0) {
          keydown = true;
        }
      } else if ((extra & 0x08) != 0) {
        if (port == 7 && bit == 1) {
          keydown = true;
        }
        if (port == 2 && bit == 3) {
          keydown = true;
        }
      } else if ((extra & 0x40) != 0) {
        if (port == 7 && bit == 1) {
          keydown = true;
        }
        if (port == 0 && bit == 4) {
          keydown = true;
        }
      }
    }
  }
  return keydown;
}

void Microbee::scan_keyboard_address(std::uint16_t address) {
  if (key_at(address)) {
    crtc_.assert_light_pen(address);
  }
}

void Microbee::read_controls(const InputFrame& input) {
  for (std::size_t port = 0; port < 8; ++port) {
    std::uint8_t bits = 0;
    for (std::size_t bit = 0; bit < 8; ++bit) {
      const int index = key_index_[port][bit];
      if (index >= 0 && input.pressed(static_cast<std::size_t>(index))) {
        bits = static_cast<std::uint8_t>(bits | (1u << bit));
      }
    }
    matrix_[port] = bits;
  }
}

std::uint8_t Microbee::pio_port_b_read() {
  std::uint8_t data = 0;
  if (deck_.ear_bit(now())) {
    data = static_cast<std::uint8_t>(data | 0x01);
  }
  data = static_cast<std::uint8_t>(data | 0x08);  // CTS held high
  const bool high = (pio_b7_link_ == PioB7::Vsync && crtc_.vsync()) ||
                    (pio_b7_link_ == PioB7::Rtc && info_.rtc && rtc_.irq()) || pio_b7_link_ == PioB7::High;
  return static_cast<std::uint8_t>(data | (high ? 0x80 : 0));
}

// The PIO can interrupt as B7 changes: Telcom's clock counts the vertical syncs so.
void Microbee::watch_pio_b7() {
  const bool vsync = pio_b7_link_ == PioB7::Vsync && crtc_.vsync();
  const bool rtc = pio_b7_link_ == PioB7::Rtc && info_.rtc && rtc_.irq();
  if (vsync != pio_b7_vsync_ || rtc != pio_b7_rtc_) {
    pio_b7_vsync_ = vsync;
    pio_b7_rtc_ = rtc;
    pio_.port_b_write(pio_port_b_read());
  }
}

void Microbee::pio_port_b_output(std::uint8_t value) {
  constexpr std::uint8_t kSpeaker = 0x40, kCassetteOut = 0x02;
  set_speaker((value & kSpeaker) != 0);
  if (deck_.recording()) {
    deck_.record_level((value & kCassetteOut) == 0, now());
  }
}

void Microbee::set_speaker(bool level) {
  if (level == speaker_on_) {
    return;
  }
  speaker_on_ = level;
  const int target = level ? speaker_volume_ : 0;
  const int delta = target - speaker_level_;
  speaker_level_ = target;
  const auto time = static_cast<std::uint32_t>(std::max<std::int64_t>(now() - frame_start_cycle_, 0));
  synth_.add_delta(time, delta, delta);
}

void Microbee::tick_rtc() {
  rtc_accumulator_ += 1'000'000;
  if (rtc_accumulator_ >= info_.cpu_hz) {
    rtc_accumulator_ -= info_.cpu_hz;
    rtc_.tick();
  }
}

// ---- tape ----

std::int64_t TapeLink::total_cycles() const { return m->now(); }

void Microbee::tape_button(int button) {
  switch (button) {
  case 0: deck_.play(); break;
  case 1: deck_.stop(false); break;
  case 2: deck_.rewind(); break;
  case 3: deck_.skip_block(true); break;
  case 4: deck_.skip_block(false); break;
  case 5:
    deck_.record();
    break;
  default: break;
  }
}

void Microbee::load_tape_media() {
  in_deck_ = tapes_.current();
  deck_.eject();
  const auto* entry = tapes_.current_entry();
  if (entry != nullptr) {
    deck_.load(entry->value.blocks);
  }
}

void Microbee::accelerate_loader(std::uint16_t address) {
  // The ROM's edge timer (CALL bd4b): LD B,0 / INC B; IN A,(02); XOR C; AND 01; JP Z,loop.
  if (read_memory(address) != 0x04 || read_memory(static_cast<std::uint16_t>(address + 1)) != 0xDB ||
      read_memory(static_cast<std::uint16_t>(address + 2)) != 0x02 ||
      read_memory(static_cast<std::uint16_t>(address + 3)) != 0xA9 ||
      read_memory(static_cast<std::uint16_t>(address + 4)) != 0xE6 ||
      read_memory(static_cast<std::uint16_t>(address + 5)) != 0x01) {
    return;
  }
  constexpr std::int64_t kLoopCycles = 36;  // INC B, IN A,(n), XOR C, AND 01, JP Z taken
  constexpr std::int64_t kMargin = 4;
  const std::int64_t time = now();
  // An edge that has already gone by is about to end the loop: do not move past it.
  if (deck_.ear_bit(time) != ((cpu_.Regs[Cpu::C] & 0x01) != 0)) {
    return;
  }
  const std::int64_t to_edge = deck_.cycles_to_next_edge(time);
  if (to_edge < 0 || to_edge <= kMargin + kLoopCycles) {
    return;
  }
  const std::int64_t skipped = (to_edge - kMargin) / kLoopCycles;
  if (skipped <= 0) {
    return;
  }
  deck_.advance(time, skipped * kLoopCycles);
  cpu_.Regs[Cpu::B] =
      static_cast<std::uint16_t>((cpu_.Regs[Cpu::B] + static_cast<std::uint16_t>(skipped & 0xFF)) & 0xFF);
  ++accelerate_hits_;
}

// ---- quickload ----

void Microbee::apply_quickload(const std::vector<std::uint8_t>& image, const std::string& name) {
  const std::string ext = lower_extension(name);
  std::size_t start = 0;
  if (ext == "bee" || ext == "bin") {
    start = 0x0900;
  } else if (ext == "com") {
    start = 0x0100;
  } else if (ext == "mwb") {
    start = 0x08C0;
  } else {
    throw std::runtime_error("Not a Microbee quickload: ." + ext + " (use .bee, .com, .mwb or .bin)");
  }
  const int memory_limit = model_ == Model::Mbee56 ? 0xE000 : 0x8000;
  for (std::size_t i = 0; i < image.size(); ++i) {
    const auto address = start + i;
    if (address > 0xFFFF || !((static_cast<int>(address) < memory_limit) || address > 0xEFFF)) {
      throw std::runtime_error("Not enough memory in this Microbee for the quickload");
    }
    write_memory(static_cast<std::uint16_t>(address), image[i]);
  }
  if (quickload_autorun_) {
    if (ext == "mwb") {
      write_memory(0x00A2, 0x1E);
      write_memory(0x00A3, 0x80);
      cpu_.set_reg16(Cpu::PCl, Cpu::PCh, 0x801E);
    } else if (ext == "bee" || ext == "bin") {
      cpu_.set_reg16(Cpu::PCl, Cpu::PCh, 0x0900);
    } else {
      cpu_.set_reg16(Cpu::PCl, Cpu::PCh, 0x0100);
    }
  } else if (ext == "mwb") {
    write_memory(0x00A2, 0x17);
    write_memory(0x00A3, 0x85);
  }
  quick_name_ = name;
}

// ---- PAK and NET cartridges ----

ImageSlot* Microbee::cartridge_slot(std::size_t slot) {
  return info_.has_fdc ? nullptr : slot == pak_slot_ ? &pak_ : slot == net_slot_ ? &net_ : nullptr;
}
const ImageSlot* Microbee::cartridge_slot(std::size_t slot) const {
  return info_.has_fdc ? nullptr : slot == pak_slot_ ? &pak_ : slot == net_slot_ ? &net_ : nullptr;
}

// The cartridge takes the place of the ROM in the first socket, PAK 0 or NET. The second half of a PAK of 16K is what
// its socket gives with the bank's highest bit set.
void Microbee::fit_cartridge(std::vector<std::uint8_t>& socket, const std::vector<std::uint8_t>& built_in,
                             std::span<const std::uint8_t> image, bool restored) {
  socket = built_in;
  if (!image.empty()) {
    const bool pak = &socket == &pak_rom_;
    socket.resize(pak ? kPakBanks * kPakSize : image.size(), 0xFF);
    const auto first = image.first(std::min(image.size(), pak ? kPakSize : image.size()));
    if (pak) {
      std::fill_n(socket.begin(), kPakSize, std::uint8_t{0xFF});
      std::ranges::copy(image.subspan(first.size()), socket.begin() + kPakBanks / 2 * kPakSize);
    }
    std::ranges::copy(first, socket.begin());
  }
  if (!restored) {
    power_on(); // they go in with the power off
  }
}

// ---- MediaBay ----

std::size_t Microbee::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  if (slot >= media_slots_.size()) {
    throw std::out_of_range("no such slot on this Microbee");
  }
  if (!info_.has_fdc && slot == quick_slot_) {
    if (counters_.frame < 120) {
      // (at power-on, wait for the BIOS to come up, as MAME's quickload delay does)
      quick_pending_image_ = std::move(image);
      quick_pending_name_ = name;
      quick_pending_ = true;
      quick_name_ = std::move(name);
    } else {
      apply_quickload(image, name);
    }
    return 0;
  }
  if (ImageSlot* cartridge = cartridge_slot(slot)) {
    return cartridge->add(std::move(image), std::move(name));
  }
  if (is_disk_slot(slot)) {
    devices::FluxDisk flux;
    try {
      flux = microbee::load_microbee_disk(image, name);
    } catch (const devices::DiskFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto disk_index_value = disk_index(slot);
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index =
        disks_[disk_index_value].add(name, hash, std::make_shared<devices::FluxDisk>(std::move(flux)));
    if (!disks_[disk_index_value].current()) {
      select(slot, index);
    }
    return index;
  }
  if (slot != kTapeSlot) {
    throw std::out_of_range("no such slot on this Microbee");
  }
  TapeMedia media;
  const std::string ext = lower_extension(name);
  try {
    if (microbee::is_microbee_tap(image) || ext == "tap") {
      media.blocks = microbee::read_microbee_tap(image);
    } else {
      media.blocks = devices::read_tape(image);
    }
  } catch (const devices::TapeFormatError& e) {
    throw std::runtime_error(e.what());
  }
  const auto hash = fnv1a64(std::as_bytes(std::span(image)));
  const auto index = tapes_.add(name, hash, std::move(media));
  if (!tapes_.current()) {
    select(slot, index);
  }
  return index;
}

void Microbee::select(std::size_t slot, std::optional<std::size_t> index) {
  if (!info_.has_fdc && slot == quick_slot_) {
    if (!index) {
      quick_name_.clear();
      quick_pending_ = false;
      quick_pending_image_.clear();
      quick_pending_name_.clear();
    }
    return;
  }
  if (ImageSlot* cartridge = cartridge_slot(slot)) {
    cartridge->select(index);
    return;
  }
  if (is_disk_slot(slot)) {
    const auto drive_index = disk_index(slot);
    disks_[drive_index].set_current(index);
    load_drive(drive_index);
    return;
  }
  if (slot != kTapeSlot) {
    return;
  }
  tapes_.set_current(index);
  load_tape_media();
}

void Microbee::remove(std::size_t slot, std::size_t index) {
  if (!info_.has_fdc && slot == quick_slot_) {
    if (index == 0) {
      quick_name_.clear();
      quick_pending_ = false;
      quick_pending_image_.clear();
      quick_pending_name_.clear();
    }
    return;
  }
  if (ImageSlot* cartridge = cartridge_slot(slot)) {
    cartridge->remove(index);
    return;
  }
  if (is_disk_slot(slot)) {
    auto& q = disks_[disk_index(slot)];
    if (q.current() == index) {
      select(slot, std::nullopt);
    }
    q.remove(index);
    in_drive_[disk_index(slot)] = q.current();
    return;
  }
  if (slot != kTapeSlot) {
    return;
  }
  if (tapes_.current() == index) {
    select(slot, std::nullopt);
  }
  tapes_.remove(index);
  in_deck_ = tapes_.current();
}

std::vector<std::string> Microbee::queue(std::size_t slot) const {
  if (!info_.has_fdc && slot == quick_slot_) {
    return quick_name_.empty() ? std::vector<std::string>{} : std::vector<std::string>{quick_name_};
  }
  if (const ImageSlot* cartridge = cartridge_slot(slot)) {
    return cartridge->names();
  }
  if (is_disk_slot(slot)) {
    return disks_[disk_index(slot)].names();
  }
  return slot == kTapeSlot ? tapes_.names() : std::vector<std::string>{};
}

std::optional<std::size_t> Microbee::current(std::size_t slot) const {
  if (!info_.has_fdc && slot == quick_slot_) {
    return quick_name_.empty() ? std::nullopt : std::optional<std::size_t>(0);
  }
  if (const ImageSlot* cartridge = cartridge_slot(slot)) {
    return cartridge->current();
  }
  if (is_disk_slot(slot)) {
    return disks_[disk_index(slot)].current();
  }
  return slot == kTapeSlot ? tapes_.current() : std::nullopt;
}

std::optional<bool> Microbee::write_protected(std::size_t slot) const {
  const auto* entry = is_disk_slot(slot) ? disks_[disk_index(slot)].current_entry() : nullptr;
  return entry != nullptr ? std::optional<bool>(entry->value->write_protected) : std::nullopt;
}

bool Microbee::set_write_protected(std::size_t slot, bool on) {
  const auto* entry = is_disk_slot(slot) ? disks_[disk_index(slot)].current_entry() : nullptr;
  if (entry == nullptr) {
    return false;
  }
  entry->value->write_protected = on;
  return true;
}

bool Microbee::seek(std::size_t slot, std::size_t position) {
  if (slot != kTapeSlot || position >= deck_.blocks().size()) {
    return false;
  }
  deck_.set_current_block(static_cast<int>(position));
  return true;
}

std::optional<std::size_t> Microbee::position(std::size_t slot) const {
  return slot == kTapeSlot && deck_.loaded()
             ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
             : std::nullopt;
}

std::optional<MediaBay::Written> Microbee::written(std::size_t slot, std::size_t index) const {
  if (slot == kTapeSlot) {
    if (tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }
  if (!is_disk_slot(slot)) {
    return std::nullopt;
  }
  const auto& q = disks_[disk_index(slot)];
  if (index >= q.entries().size() || !q.entries()[index].value->has_writes()) {
    return std::nullopt;
  }
  if (auto captured = devices::written_capture(*q.entries()[index].value, q.entries()[index].name)) {
    return captured;
  }
  return microbee::write_microbee_disk(*q.entries()[index].value, q.entries()[index].name);
}

// ---- TapeDeckStatus ----

std::vector<std::string> Microbee::blocks() const {
  std::vector<std::string> out;
  for (const auto& block : deck_.blocks()) {
    std::string title;
    for (const auto& [kind, value] : block.info) {
      if (kind == devices::TapeInfo::Title) {
        title = value;
      }
    }
    out.push_back(title.empty() ? devices::tape_block_type_name(block.type) : title);
  }
  return out;
}

double Microbee::position_seconds() const {
  return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000.0;
}

double Microbee::length_seconds() const {
  return static_cast<double>(deck_.length_tstates()) / 3'500'000.0;
}

TapeDeckStatus::Controls Microbee::controls() const {
  return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
}

// ---- DriveLight ----

bool Microbee::light_on() const { return tape_playing() || (info_.has_fdc && fdc_.busy()); }

std::string Microbee::light_label() const { return info_.has_fdc && fdc_.busy() ? "Disk" : "Tape"; }

// ---- disks ----

void Microbee::load_drive(std::size_t drive) {
  in_drive_[drive] = disks_[drive].current();
  const auto* entry = disks_[drive].current_entry();
  floppy_[drive].disk = entry != nullptr ? entry->value : nullptr;
}

void Microbee::fdc_motor_write(std::uint8_t value) {
  floppy_[0].motor_on = true;
  floppy_[1].motor_on = true;
  const int drive = (value & 0x03) == 0x01 ? 1 : 0;
  const int side = (value >> 2) & 1;
  const bool double_density = (value & 0x08) != 0;
  fdc_.select(drive, side, double_density);
}

std::uint8_t Microbee::fdc_status_read() const { return (fdc_.intrq() || fdc_.drq()) ? 0xFF : 0x7F; }

std::vector<DriveActivity::Drive> Microbee::drives() const {
  std::vector<DriveActivity::Drive> out;
  if (!info_.has_fdc) {
    return out;
  }
  for (int drive = 0; drive < 2; ++drive) {
    const auto& floppy = floppy_[static_cast<std::size_t>(drive)];
    DriveActivity::Drive activity;
    activity.kind = "3.5inch";
    activity.motor = floppy.motor_on;
    activity.disk = floppy.disk != nullptr;
    activity.steps = floppy.steps_taken;
    activity.step_ms = 6;
    out.push_back(activity);
  }
  return out;
}

DiskInfo::Live Microbee::disk_live(int drive) const {
  const auto drive_index = static_cast<std::size_t>(drive & 1);
  return {floppy_[drive_index].current_cylinder(), floppy_[drive_index].motor_on};
}

std::optional<DiskInfo::Report> Microbee::disk_report(int drive) const {
  if (!info_.has_fdc || drive < 0 || drive >= 2) {
    return std::nullopt;
  }
  const auto drive_index = static_cast<std::size_t>(drive);
  const devices::FluxDisk* disk = floppy_[drive_index].disk.get();
  if (disk == nullptr) {
    return std::nullopt;
  }
  if (disk != report_disk_[drive_index] || disk->changes() != report_changes_[drive_index]) {
    report_disk_[drive_index] = disk;
    report_changes_[drive_index] = disk->changes();
    std::string name;
    if (const auto current = disks_[drive_index].current();
        current && *current < disks_[drive_index].entries().size()) {
      name = disks_[drive_index].entries()[*current].name;
    }
    report_[drive_index] = devices::disk_info_report(devices::analyse_disk(*disk), std::move(name));
  }
  return report_[drive_index];
}

// ---- debug services ----

std::vector<RegisterValue> Microbee::registers() const {
  const auto& c = cpu_;
  using C = Cpu;
  const auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return c.reg16(lo, hi); };
  return {{"A", c.Regs[C::A], 8},
          {"F", c.Regs[C::F], 8},
          {"AF", r16(C::F, C::A), 16},
          {"BC", r16(C::C, C::B), 16},
          {"DE", r16(C::E, C::D), 16},
          {"HL", r16(C::L, C::H), 16},
          {"IX", r16(C::Ixl, C::Ixh), 16},
          {"IY", r16(C::Iyl, C::Iyh), 16},
          {"SP", r16(C::SPl, C::SPh), 16},
          {"PC", r16(C::PCl, C::PCh), 16},
          {"I", c.Regs[C::I], 8},
          {"R", c.Regs[C::R], 8},
          {"Shadow AF", r16(C::F_s, C::A_s), 16},
          {"Shadow BC", r16(C::C_s, C::B_s), 16},
          {"Shadow DE", r16(C::E_s, C::D_s), 16},
          {"Shadow HL", r16(C::L_s, C::H_s), 16},
          {"IM", static_cast<std::uint64_t>(c.InterruptMode()), 8},
          {"IFF1", c.IFF1() ? 1u : 0u, 1},
          {"IFF2", c.IFF2() ? 1u : 0u, 1}};
}

bool Microbee::set_register(std::string_view name, std::uint64_t value) {
  auto& c = cpu_;
  using C = Cpu;
  const auto v16 = static_cast<std::uint16_t>(value);
  const auto v8 = static_cast<std::uint16_t>(value & 0xFF);
  if (name == "A") {
    c.Regs[C::A] = v8;
    return true;
  }
  if (name == "F") {
    c.Regs[C::F] = v8;
    return true;
  }
  if (name == "AF") {
    c.set_reg16(C::F, C::A, v16);
    return true;
  }
  if (name == "BC") {
    c.set_reg16(C::C, C::B, v16);
    return true;
  }
  if (name == "DE") {
    c.set_reg16(C::E, C::D, v16);
    return true;
  }
  if (name == "HL") {
    c.set_reg16(C::L, C::H, v16);
    return true;
  }
  if (name == "IX") {
    c.set_reg16(C::Ixl, C::Ixh, v16);
    return true;
  }
  if (name == "IY") {
    c.set_reg16(C::Iyl, C::Iyh, v16);
    return true;
  }
  if (name == "SP") {
    c.set_reg16(C::SPl, C::SPh, v16);
    return true;
  }
  if (name == "PC") {
    c.set_reg16(C::PCl, C::PCh, v16);
    return true;
  }
  if (name == "I") {
    c.Regs[C::I] = v8;
    return true;
  }
  if (name == "R") {
    c.Regs[C::R] = v8;
    return true;
  }
  return false;
}

Disassembly Microbee::disassemble(std::uint64_t address) const {
  auto line = devices::disassemble_z80(static_cast<std::uint16_t>(address), peek());
  return {std::move(line.text), line.length};
}

void Microbee::set_trace_sink(std::function<void(const TraceLine&)> sink) {
  trace_sink_ = std::move(sink);
  hook_cpu();
}

void Microbee::set_exec_hook(std::function<void(std::uint64_t)> hook) {
  exec_hook_ = std::move(hook);
  hook_cpu();
}

bool Microbee::set_step_hook(std::function<void(const Step&)> hook) {
  step_hook_ = std::move(hook);
  hook_cpu();
  return true;
}

bool Microbee::set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) {
  port_write_hook_ = std::move(hook);
  return true;
}

bool Microbee::set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) {
  ram_access_hook_ = std::move(hook);
  return true;
}

void Microbee::hook_cpu() {
  if (!trace_sink_ && !exec_hook_ && !step_hook_) {
    cpu_.TraceCallback = nullptr;
    return;
  }
  cpu_.TraceCallback = [this](const char* event) {
    if (event != nullptr) {
      if (trace_sink_) {
        trace_sink_({event, {}});
      }
      interrupt_taken_ = true;
      return;
    }
    const auto pc = cpu_.reg16(Cpu::PCl, Cpu::PCh);
    if (trace_sink_) {
      trace_sink_({devices::z80_trace_disassembly(pc, peek()), devices::z80_trace_registers(cpu_)});
    }
    if (exec_hook_) {
      exec_hook_(pc);
    }
    if (step_hook_) {
      step_hook_({pc, cpu_.reg16(Cpu::SPl, Cpu::SPh), interrupt_taken_});
    }
    interrupt_taken_ = false;
  };
}

std::function<std::uint8_t(std::uint16_t)> Microbee::peek() const {
  return [this](std::uint16_t address) { return read_memory(address); };
}

std::span<MemoryDomain* const> Microbee::domains() {
  if (domain_ptrs_.empty()) {
    ram_domain_.rebind(ram_);
    vram_domain_.rebind(vram_);
    pram_domain_.rebind(pram_);
    bus_domain_.m = this;
    domain_ptrs_ = {&ram_domain_, &bus_domain_, &vram_domain_, &pram_domain_};
    if (!cram_.empty()) {
      cram_domain_.rebind(cram_);
      domain_ptrs_.push_back(&cram_domain_);
    }
    if (!basic_rom_.empty()) {
      rom_domain_.rebind(basic_rom_);
      domain_ptrs_.push_back(&rom_domain_);
    }
  }
  return domain_ptrs_;
}

// ---- state ----

void Microbee::sync_state(StateArchive& archive) {
  archive.section("microbee", 2, [&] {
    const bool current = archive.section_version() >= 2; // (1: another model of the disk controller)
    archive.section("counters", 1, [&] {
      archive.sync("frame", counters_.frame);
      archive.sync("lag_count", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
    });
    archive.section("machine", 2, [&] {
      archive.sync("frame_start_cycle", frame_start_cycle_);
      archive.sync("crtc_next_master", crtc_next_master_);
      archive.sync("video_row", video_row_);
      archive.sync("m_08", m_08_);
      archive.sync("m_09", m_09_);
      archive.sync("m_0a", m_0a_);
      archive.sync("m_0b", m_0b_);
      archive.sync("m_1c", m_1c_);
      archive.sync("pio_b7_vsync", pio_b7_vsync_);
      archive.sync("pio_b7_rtc", pio_b7_rtc_);
      archive.sync("speaker_on", speaker_on_);
      archive.sync("speaker_level", speaker_level_);
      archive.sync("rtc_accumulator", rtc_accumulator_);
      archive.sync("reset_held", reset_held_);
      archive.sync("power_held", power_held_);
      archive.sync("polled", polled_);
      archive.sync("last_fetch", last_fetch_);
      archive.sync("ack_vector", ack_vector_);
      archive.sync("quick_name", quick_name_);
      archive.sync("quick_pending", quick_pending_);
      archive.sync("quick_pending_name", quick_pending_name_);
      archive.sync_vector("quick_pending_image", quick_pending_image_);
      archive.sync_array("tape_held", std::span(tape_held_).first<5>());
      if (archive.section_version() >= 2) {
        archive.sync("tape_record_down", tape_held_[5]);
      }
      archive.sync_array("matrix", std::span(matrix_));
      archive.sync_vector("ram", ram_);
      archive.sync_vector("vram", vram_);
      archive.sync_vector("pram", pram_);
      if (!cram_.empty()) {
        archive.sync_vector("cram", cram_);
      }
      archive.sync_array("bank_array", std::span(bank_array_));
      for (std::size_t i = 0; i < 16; ++i) {
        const std::string n = std::to_string(i);
        auto& rp = read_pages_[i];
        archive.sync("r_kind_" + n, rp.kind);
        archive.sync("r_off_" + n, rp.offset);
        auto& wp = write_pages_[i];
        archive.sync("w_kind_" + n, wp.kind);
        archive.sync("w_off_" + n, wp.offset);
      }
    });
    cpu_.sync_state(archive);
    pio_.sync_state(archive);
    crtc_.sync_state(archive);
    if (info_.has_fdc) {
      devices::sync_1793_state(fdc_, archive, current);
      for (auto& drive : floppy_) {
        drive.sync_state(archive);
      }
    }
    if (info_.rtc) {
      rtc_.sync_state(archive);
    }
    synth_.sync_state(archive);
    archive.section("media", 2, [&] {
      if (!info_.has_fdc && archive.section_version() >= 2) {
        pak_.sync_state(archive);
        net_.sync_state(archive);
      }
      tapes_.sync_state(archive, "microbee/tape");
      if (archive.is_reading() && tapes_.current() != in_deck_) {
        load_tape_media();
      }
      deck_.sync_state(archive);
      if (info_.has_fdc) {
        for (std::size_t d = 0; d < 2; ++d) {
          disks_[d].sync_state(archive, "microbee/disk" + std::to_string(d + 1));
          if (archive.is_reading() && disks_[d].current() != in_drive_[d]) {
            load_drive(d);
          }
          for (auto& entry : disks_[d].entries()) {
            entry.value->sync_writes(archive);
          }
        }
      }
    });
  });
  if (archive.is_reading()) {
    cpu_.FlagI = pio_.interrupt_request();
    report_disk_ = {};
    report_changes_ = {};
    report_ = {};
  }
}

// ---- the frame ----

FrameResult Microbee::run_frame(const InputFrame& input, RunFlags flags) {
  printed_.clear();
  const bool power = input.pressed(btn_power_);
  const bool reset = input.pressed(btn_reset_);
  if (power && !power_held_) {
    power_on();
  } else if (!reset && reset_held_) {
    reset_machine();
  }
  power_held_ = power;
  reset_held_ = reset;
  for (std::size_t b = 0; b < tape_buttons_.size(); ++b) {
    const bool down = input.pressed(tape_buttons_[b]);
    if (down && !tape_held_[b]) {
      tape_button(static_cast<int>(b));
    }
    tape_held_[b] = down;
  }
  read_controls(input);
  polled_ = false;
  if (quick_pending_ && counters_.frame >= 120) {
    quick_pending_ = false;
    apply_quickload(quick_pending_image_, quick_pending_name_);
    quick_pending_image_.clear();
  }
  render_video_frame_ = flags.render_video;
  frame_start_cycle_ = now();
  const int chars = current_chars_per_line();
  const int lines = current_frame_lines();
  frame_width_ = std::clamp(chars * 8, 8, kCaptureWidth);
  frame_height_ = std::clamp(lines, 1, kCaptureHeight);
  if (render_video_frame_) {
    clear_picture();
  }
  video_row_ = 0;
  const std::int64_t frame_end = frame_start_cycle_ + current_frame_cycles();
  while (now() < frame_end) {
    if (reset_held_) {
      ++cpu_.TotalExecutedCycles;
    } else {
      cpu_.ExecuteOne();
    }
    tick_crtc();
    if (info_.has_fdc) {
      fdc_.clock(1);
    }
    if (info_.rtc) {
      tick_rtc();
    }
    watch_pio_b7();
    cpu_.FlagI = pio_.interrupt_request();
  }
  if (deck_.playing()) {
    deck_.ear_bit(now());
  }
  const auto cycles = static_cast<std::uint32_t>(now() - frame_start_cycle_);
  audio_ = synth_.end_frame(cycles);
  if (!flags.render_audio) {
    audio_ = {};
  }
  ++counters_.frame;
  counters_.is_lag = !polled_;
  if (!polled_) {
    ++counters_.lag_count;
  }
  return {counters_.is_lag, cycles};
}

VideoView Microbee::video() const {
  // The raster fills a 4:3 monitor: its 768/864-dot line and ~313 lines are the CRT's whole scan.
  return {pixels_.data(), frame_width_, frame_height_, kCaptureWidth, frame_width_, frame_width_ * 3 / 4, 1};
}

Rational Microbee::refresh_rate() const {
  return Rational{static_cast<std::uint64_t>(info_.cpu_hz), static_cast<std::uint64_t>(current_frame_cycles())};
}

void* Microbee::query_service(ServiceId id) {
  switch (id) {
  case ServiceId::MemoryDomains:
    return static_cast<MemoryDomains*>(this);
  case ServiceId::MediaBay:
    return static_cast<MediaBay*>(this);
  case ServiceId::OnScreenKeyboard:
    return static_cast<OnScreenKeyboard*>(this);
  case ServiceId::DriveLight:
    return static_cast<DriveLight*>(this);
  case ServiceId::TapeDeck:
    return static_cast<TapeDeckStatus*>(this);
  case ServiceId::Debuggable:
    return static_cast<Debuggable*>(this);
  case ServiceId::Disassembler:
    return static_cast<Disassembler*>(this);
  case ServiceId::Tracer:
    return static_cast<Tracer*>(this);
  case ServiceId::ExecHooks:
    return static_cast<ExecHooks*>(this);
  case ServiceId::Printer:
    return printer_fitted_ ? static_cast<emu::Printer*>(this) : nullptr;
  case ServiceId::DriveActivity:
    return info_.has_fdc ? static_cast<DriveActivity*>(this) : nullptr;
  case ServiceId::DiskInfo:
    return info_.has_fdc ? static_cast<DiskInfo*>(this) : nullptr;
  default:
    return nullptr;
  }
}

// ---- the factory ----

class MicrobeeFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Microbee ");
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "microbee", "", "Microbee", "Microbee", "Vitrine contributors",
        "The Applied Technology and Microbee Systems Microbee range: the 16K Standard, 32K IC, PC85, "
        "56K/64K disk model and 128K.",
        "Applied Technology", 1982};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.375 MHz", "Synertek SY6545 CRTC (a 6845)", "beeper", "16K", "cassette"},
        {"mbeeic|mbeepc85", "", "", "", "32K", ""},
        {"mbee56", "", "", "", "64K", "5.25-inch disk (WD2793)"},
        {"mbee128", "", "", "", "128K", "5.25-inch disk (WD2793)"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"microbee.bas510a", "MICROBEE Basic 5.10 ROM (4K, ic25)", true,
         {{"f36fd0afb3f1df26edc67919e78000b762b6cbcb", 4096, "bas510a.ic25"}}},
        {"microbee.bas510b", "MICROBEE Basic 5.10 ROM (4K, ic27)", true,
         {{"dcbdd9df78b4b6b2972de2e4050dabb8ae9c3f5a", 4096, "bas510b.ic27"}}},
        {"microbee.bas510c", "MICROBEE Basic 5.10 ROM (4K, ic28)", true,
         {{"9b46458e5755e2c16cdb191a6a70df6de9fe0271", 4096, "bas510c.ic28"}}},
        {"microbee.bas510d", "MICROBEE Basic 5.10 ROM (4K, ic30)", true,
         {{"c0fea9fd0e25beb9faa7424db8efd07cf8d26c1b", 4096, "bas510d.ic30"}}},
        {"microbee.charrom.ic13", "MICROBEE 16K Standard character ROM (2K, ic13)", true,
         {{"a3cd4f5d0d3c71137cd1f0f650db83333a2e3597", 2048, "charrom.ic13"}}},
        {"microbee.prom.ic16", "MICROBEE foreground colour PROM (32 bytes, 82s123.ic16)", true,
         {{"0454051697b23e4561744466fb31e7a133d02246", 32, "82s123.ic16"}}},
        {"microbee.bas522.low", "MICROBEE 32K IC/PC85 Basic ROM, low half (8K, ic5)", false,
         {{"a158f7803296766160e1f258dfc46134735a9477", 8192, "bas522e.ic5 / bas522d.ic5", S::Ideal}}},
        {"microbee.bas522e.high", "MICROBEE 32K IC/PC85 Basic ROM, high half (8K, ic10)", false,
         {{"332844433763331e9483409cd7da3f90ac58259d", 8192, "bas522e.ic10", S::Ideal},
          {"a5383067bc712123849710d8b69cbd879d17a61f", 8192, "bas522d.ic10", S::Acceptable}}},
        {"microbee.telcom10", "MICROBEE Telcom 1.0 NET ROM (4K, telcom10.mbn)", false,
         {{"c73dc4dcf4c69419842fa4b52aa92e86924a2e2b", 4096, "telcom10.mbn"}}},
        {"microbee.wbee12", "MICROBEE Wordbee 1.2 PAK ROM (8K, wbee12.mbp)", false,
         {{"33b3995988fc51ddef1568e160dfe699867adbd5", 8192, "wbee12.mbp"}}},
        {"microbee.help1", "MICROBEE Help 1 PAK ROM (8K, help1.mbp)", false,
         {{"5ed30636f48e9d208ce2da367ba4425782a5bce3", 8192, "help1.mbp"}}},
        {"microbee.bas525a", "MICROBEE PC85 Basic ROM, low half (8K, bas525a.rom)", false,
         {{"0495308c7e1d84b5989a3af6d3b881f4580b2641", 8192, "bas525a.rom"}}},
        {"microbee.bas525b", "MICROBEE PC85 Basic ROM, high half (8K, bas525b.rom)", false,
         {{"dd288f3e6737627f50d3d2a49df3e57c423d3118", 8192, "bas525b.rom"}}},
        {"microbee.telcom321a", "MICROBEE Telcom 3.21a NET ROM (8K, telcom321a.mbn)", false,
         {{"c45b8d03629e86231c6b256a7435abd87d8872a4", 8192, "telcom321a.mbn"}}},
        {"microbee.wbee13r3", "MICROBEE Wordbee 1.3r3 PAK ROM (8K, wbee13r3.mbp)", false,
         {{"5af1b8d21a0f21534ed1833ae919dbbc6ca973e2", 8192, "wbee13r3.mbp"}}},
        {"microbee.help2", "MICROBEE Help 2 PAK ROM (8K, help2.mbp)", false,
         {{"1456abc6ed0501a3b15a99b4302750843293ae5f", 8192, "help2.mbp"}}},
        {"microbee.shell", "MICROBEE Shell PAK ROM (8K, shell.mbp)", false,
         {{"8edc086710cb558f2146d660eddc8a18ba6a141c", 8192, "shell.mbp"}}},
        {"microbee.charrom", "MICROBEE character ROM (4K, charrom.bin)", false,
         {{"e57ac94e03638075dde68a0a8c834a4f84ba47b0", 4096, "charrom.bin"}}},
        {"microbee.prom.ic7", "MICROBEE foreground colour PROM (32 bytes, 82s123.ic7)", false,
         {{"0ee72377831c21339360c376f7248861d476dc20", 32, "82s123.ic7"}}},
        {"microbee.56kb", "MICROBEE 56K/64K disk model BIOS ROM (4K, 56kb.rom)", false,
         {{"b6056339402a6b2677b0e6c57bd9b78a62d20e4f", 4096, "56kb.rom"}}},
        {"microbee.bn54", "MICROBEE 128K BIOS ROM (8K, bn54.bin)", false,
         {{"46e1a5cfd5795b8cf528bacf9dc79398ff7d64af", 8192, "bn54.bin"}}},
        {"microbee.silver", "MICROBEE 128K banking PAL (16K, silver.u39; undumped, the 256TC's is used)", false,
         {{"781fe648488dec90185760f8e081e488b73b68bf", 16384, "silver.u39", S::Bad}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Microbee>(params);
  }
  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override { return {"pio_b7"}; }
  [[nodiscard]] std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    if (model == "mbee128") {
      return {{"pio_b7", std::string("Tied high")}};
    }
    return {{"pio_b7", std::string("VS")}};
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    return microbee::default_bindings();
  }
};

} // namespace

const emu::CoreFactory& microbee_factory() {
  static const MicrobeeFactory factory;
  return factory;
}

} // namespace vitrine::cores
