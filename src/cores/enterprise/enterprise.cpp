// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Enterprise 64 and 128, Vitrine's own. Written from the machines' own EXOS and the
// programmers' documentation found with the TOSEC set (the Nick demo's notes and sources), plus the
// behaviour observed in EXOS itself. See docs/enterprise.md.
//
// The machine: a Z80A at 4 MHz; 16 KB pages of a 4 MB space mapped into four Z80 segments by Dave
// (ports B0-B3); the top 64 KB (pages FC-FF) is Nick's video RAM; EXOS in pages 00-01; Dave's three
// tone channels, noise stereo and D/A at A0-AF; Dave's interrupt controller at B4 and keyboard rows
// at B5; Nick's line parameter table and video modes at 80-83. 50 Hz PAL, 312 lines, 80,000 T-states
// a frame.

#include "cores/enterprise/enterprise.h"

#include "common/hash.h"
#include "cores/enterprise/program_disk.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/sound/dave/dave.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/formats/pc/fat12_disk.h"
#include "devices/storage/floppy/media/mfm_format.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/nick/nick.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

constexpr int kCpuHz = 4'000'000;
// A frame is the display list's: EXOS's has 312 lines of 64 us (256 Z80 cycles), 79,872 cycles (50.08 Hz).
constexpr int kFrameCycles = devices::Nick::kLines * devices::Nick::kCpuCyclesPerLine;
constexpr int kMaxFrameLines = 400;  // a display list with no vertical sync still ends a frame

enum class Model { Ep64, Ep128 };

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The Enterprise 64 (EXOS 2.0, 64K) or Enterprise 128 (EXOS 2.1, 128K).", "Ep128",
               {{"Ep64", "Enterprise 64"}, {"Ep128", "Enterprise 128"}});
    s.add_enum("ram", "Memory",
               "The RAM fitted. The video RAM is always the top 64 KB (pages FC-FF); extra memory adds system pages "
               "below it.",
               "128K",
               {{"64K", "64K"}, {"128K", "128K"}, {"256K", "256K"}, {"512K", "512K"}, {"1M", "1 MB"}, {"4M", "4 MB"}});
    s.add_bool(
        "basic", "BASIC cartridge",
        "The IS-BASIC cartridge that came with the machine is in the socket, unless another cartridge is. Without "
        "one the machine starts its word processor.",
        true);
    s.add_bool("exdos", "EXDOS disk interface",
               "The optional EXDOS expansion card: its WD1770 and one 3.5-inch drive, with the EXDOS ROM "
               "(enterprise.exdos13 or enterprise.exdos).", false);
    s.add_enum(
        "joystick", "Player 1's joystick",
        "Which joystick player 1 has: the one built into the keyboard, or one in the CONTROL 1 socket. Player 2's "
        "is always in CONTROL 2. A game for two players may need CONTROL 1.",
        "BuiltIn", {{"BuiltIn", "Built in"}, {"Control1", "In CONTROL 1"}});
    s.add_bool("auto_tape", "Auto-play tape",
               "Start the tape when a program reads its EAR input, and stop it when the program stops reading.", true);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("dave_volume", "Dave volume", "The volume of Dave's sound.", 80, 0, 100);
    return s;
  }();
  return schema;
}

const char* exos_id(Model m) { return m == Model::Ep64 ? "enterprise.exos20" : "enterprise.exos21"; }

int ram_bytes_for(const std::string& key) {
  if (key == "64K") return 64 * 1024;
  if (key == "128K") return 128 * 1024;
  if (key == "256K") return 256 * 1024;
  if (key == "512K") return 512 * 1024;
  if (key == "1M") return 1024 * 1024;
  return 4 * 1024 * 1024;
}

struct KeyDef {
  int row = -1;
  int col = -1;
  const char* name = nullptr;
  const char* label = nullptr;
  const char* category = "Keyboard";
};

// The 10 x 8 keyboard matrix, as EXOS's translation table has it (EXOS 2.1 at 0x2F25: the characters of a column's ten
// rows together, from column 7 to column 0). Row 7's four directions are the built-in joystick, whose fire is the space
// bar; EXOS reads them there (0x2FCA).
const std::array<KeyDef, 80>& keyboard_matrix() {
  static const auto table = [] {
    std::array<KeyDef, 80> k{};
    const auto put = [&](int row, int col, const char* name, const char* label = nullptr) {
      k[static_cast<std::size_t>(row * 8 + col)] = KeyDef{row, col, name, label ? label : name + 4};
    };
    put(0, 0, "Key N"); put(0, 1, "Key Backslash"); put(0, 2, "Key B"); put(0, 3, "Key C");
    put(0, 4, "Key V");
    put(0, 5, "Key X");
    put(0, 6, "Key Z");
    put(0, 7, "Key Left Shift", "SHIFT");
    put(1, 0, "Key H");
    put(1, 1, "Key Lock", "LOCK");
    put(1, 2, "Key G");
    put(1, 3, "Key D");
    put(1, 4, "Key F");
    put(1, 5, "Key S");
    put(1, 6, "Key A");
    put(1, 7, "Key Ctrl", "CTRL");
    put(2, 0, "Key U"); put(2, 1, "Key Q"); put(2, 2, "Key Y"); put(2, 3, "Key R");
    put(2, 4, "Key T");
    put(2, 5, "Key E");
    put(2, 6, "Key W");
    put(2, 7, "Key Tab", "TAB");
    put(3, 0, "Key 7"); put(3, 1, "Key 1"); put(3, 2, "Key 6"); put(3, 3, "Key 4");
    put(3, 4, "Key 5");
    put(3, 5, "Key 3");
    put(3, 6, "Key 2");
    put(3, 7, "Key Esc", "ESC");
    put(4, 0, "Key F4");
    put(4, 1, "Key F8");
    put(4, 2, "Key F3");
    put(4, 3, "Key F6");
    put(4, 4, "Key F5");
    put(4, 5, "Key F7");
    put(4, 6, "Key F2");
    put(4, 7, "Key F1");
    put(5, 0, "Key 8");
    put(5, 2, "Key 9");
    put(5, 3, "Key Minus", "-");
    put(5, 4, "Key 0");
    put(5, 5, "Key Caret", "^");
    put(5, 6, "Key Erase", "ERASE");
    put(6, 0, "Key J");
    put(6, 2, "Key K");
    put(6, 3, "Key Semicolon", ";");
    put(6, 4, "Key L");
    put(6, 5, "Key Colon", ":");
    put(6, 6, "Key Right Bracket", "]");
    put(7, 0, "Key Stop", "STOP");
    put(7, 1, "Key Down");
    put(7, 2, "Key Right");
    put(7, 3, "Key Up");
    put(7, 4, "Key Hold", "HOLD");
    put(7, 5, "Key Left");
    put(7, 6, "Key Return", "ENTER");
    put(7, 7, "Key Alt", "ALT");
    put(8, 0, "Key M");
    put(8, 1, "Key Delete", "DEL");
    put(8, 2, "Key Comma", ",");
    put(8, 3, "Key Slash", "/");
    put(8, 4, "Key Period", ".");
    put(8, 5, "Key Right Shift", "SHIFT");
    put(8, 6, "Key Space", "");
    put(8, 7, "Key Insert", "INS");
    put(9, 0, "Key I");
    put(9, 2, "Key O");
    put(9, 3, "Key At", "@");
    put(9, 4, "Key P");
    put(9, 5, "Key Left Bracket", "[");
    return k;
  }();
  return table;
}

// Where the ROMs sit in the 4 MB address space, in 16K segments (MAME's ep64.cpp and bus/ep64/exdos.cpp): EXOS in
// segments 0-1 (2-3 on the 128's 64K EXOS), the cartridge slot (BASIC) from segment 4, and the EXDOS card's ROM at
// &80000, segment &20. EXDOS's code expects that segment: mapped elsewhere, EXOS's ROM scan hung in its init.
constexpr std::uint8_t kCartridgeSegment = 0x04;
constexpr std::uint8_t kExdosSegment = 0x20;

// The Enterprise's 720K 3.5-inch image: 80 cylinders, 2 sides, 9 sectors of 512 bytes, in cylinder order
// (the order the media slot loads). The shared .img writer is the MGT's 10-sector layout, so the
// Enterprise serialises its own sectors back off the flux.
std::vector<std::uint8_t> raw_720k_from_flux(const devices::FluxDisk& disk) {
  constexpr int kCylinders = 80;
  constexpr int kSides = 2;
  constexpr int kSectors = 9;
  constexpr std::size_t kSectorSize = 512;
  std::vector<std::uint8_t> out(static_cast<std::size_t>(kCylinders * kSides * kSectors) * kSectorSize, 0);
  devices::WeakBitRng rng{0};
  for (int c = 0; c < kCylinders; ++c) {
    for (int h = 0; h < kSides; ++h) {
      const auto track = disk.track(c, h);
      if (!track) {
        continue;
      }
      for (const auto& sector : devices::mfm_format::decode_sectors(*track, rng)) {
        if (sector.r >= 1 && sector.r <= kSectors && sector.data.size() >= kSectorSize) {
          const auto at =
              (static_cast<std::size_t>((c * kSides + h) * kSectors + (sector.r - 1))) * kSectorSize;
          std::copy_n(sector.data.begin(), kSectorSize, out.begin() + static_cast<std::ptrdiff_t>(at));
        }
      }
    }
  }
  return out;
}

// The built-in joystick's switches in the keyboard matrix.
constexpr std::array<std::pair<int, int>, 5> kJoystickKeys = {{{7, 3}, {7, 1}, {7, 5}, {7, 2}, {8, 6}}};
// The row that shows each switch of a joystick in CONTROL 1 on port B6; one in CONTROL 2 has the next five.
constexpr std::array<int, 5> kControlRows = {1, 2, 3, 4, 0};
constexpr const char* kStick[] = {"Up", "Down", "Left", "Right", "Fire"};

class Enterprise;

struct Link {
  Enterprise* m;
  std::uint8_t FetchMemory(std::uint16_t a);
  std::uint8_t ReadMemory(std::uint16_t a);
  void WriteMemory(std::uint16_t a, std::uint8_t v);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t v);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t a);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

class Enterprise final : public Core,
                         private MemoryDomains,
                         private MediaBay,
                         private OnScreenKeyboard,
                         private DriveLight,
                         private TapeDeckStatus,
                         private DriveActivity,
                         private DiskInfo,
                         private Debuggable,
                         private Disassembler,
                         private Tracer,
                         private ExecHooks {
  friend struct Link;

public:
  explicit Enterprise(const CoreCreateParams& params);
  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override;
  [[nodiscard]] VideoView video() const override;
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override { return Rational{kCpuHz, kFrameCycles}; }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues& s) override { volume_ = static_cast<int>(s.get_int("dave_volume")); }
  void sync_state(StateArchive& ar) override;

protected:
  [[nodiscard]] void* query_service(ServiceId id) override;

private:
  struct Setup {
    Model model = Model::Ep128;
    std::vector<std::uint8_t> exos;
  };
  static Setup make_setup(const CoreCreateParams& params);
  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu_.TotalExecutedCycles; }
  void auto_boot_pages();
  [[nodiscard]] std::uint8_t read(std::uint16_t a) const;
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t a) const { return read(a); }
  void write(std::uint16_t a, std::uint8_t v);
  std::uint8_t in(std::uint16_t port);
  void out(std::uint16_t port, std::uint8_t v);
  void record_tape_out();
  [[nodiscard]] std::uint8_t exdos_status() const;
  void exdos_write(std::uint8_t value);
  void read_controls(const InputFrame& input);
  void power_on();
  void reset_machine();

  // media
  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }
  [[nodiscard]] bool disk_slot(std::size_t s) const { return exdos_fitted_ && s == kDiskSlot; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override;
  void select(std::size_t slot, std::optional<std::size_t> index) override;
  void remove(std::size_t slot, std::size_t index) override;
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override;
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override;
  bool seek(std::size_t slot, std::size_t position) override;
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override;
  // A flux dump's files, one for each track, make a disk together.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    if (!disk_slot(slot)) {
      return std::nullopt;
    }
    auto disk = devices::merge_flux_streams(files);
    return disk ? std::move(disk) : enterprise::disk_of_programs(files);
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override;
  void load_drive();
  void load_tape();
  void tape_button(int b);

  // services
  [[nodiscard]] std::size_t media_slot() const override { return tape_slot_; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override;
  [[nodiscard]] double position_seconds() const override { return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000.0; }
  [[nodiscard]] double length_seconds() const override { return static_cast<double>(deck_.length_tstates()) / 3'500'000.0; }
  [[nodiscard]] Controls controls() const override;
  [[nodiscard]] bool tape_recording() const override;
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override;
  [[nodiscard]] bool light_on() const override { return deck_.playing() || (exdos_fitted_ && fdc_.busy()); }
  [[nodiscard]] std::string light_label() const override { return exdos_fitted_ && fdc_.busy() ? "Disk" : "Tape"; }
  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override;
  [[nodiscard]] int disk_drives() const override { return exdos_fitted_ ? 1 : 0; }
  [[nodiscard]] DiskInfo::Live disk_live(int) const override { return {drive_.current_cylinder(), drive_.motor_on}; }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override;
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override;
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"enterprise"}; }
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
  [[nodiscard]] std::span<MemoryDomain* const> domains() override;
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  // the machine
  // The disk slot is listed only with EXDOS fitted, so the tape and cartridge slots' indices follow it (fixed
  // indices made the list's slot 0, the tape without EXDOS, the disk here: no tape could be put in).
  static constexpr std::size_t kDiskSlot = 0;
  std::size_t tape_slot_ = 1, cart_slot_ = 2;
  Setup setup_;
  Cpu cpu_;
  devices::Dave dave_;
  devices::Nick nick_;
  devices::StereoSynth synth_;
  std::vector<std::uint8_t> exos_, basic_, exdos_, cart_;
  bool exdos_fitted_ = false;
  std::uint8_t exdos_control_ = 0;  // the EXDOS card's control latch at &18
  devices::Wd1772 fdc_;
  devices::FloppyDrive drive_{devices::FloppyDriveProfile::kFloppy35};
  MediaQueue<std::shared_ptr<devices::FluxDisk>> disks_;
  mutable const devices::FluxDisk* report_disk_ = nullptr;
  mutable std::uint64_t report_changes_ = 0;
  mutable std::optional<DiskInfo::Report> report_;
  struct TapeLink final : devices::TapeHost {
    Enterprise* m = nullptr;
    [[nodiscard]] std::int64_t total_cycles() const override { return m->now(); }
  };
  TapeLink tape_link_;
  devices::TapeDeck deck_;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  bool auto_tape_ = true;
  bool tape_playing_ = false;
  bool power_held_ = false, reset_held_ = false;
  std::int64_t frame_base_ = 0;
  bool polled_ = false;
  FrameCounters counters_;
  int volume_ = 80;
  std::span<const std::int16_t> audio_;
  ControllerDefinition controller_def_;
  std::array<std::array<int, 8>, 10> key_index_{};
  std::array<std::array<std::size_t, 5>, 2> stick_index_{};
  bool stick_in_control_1_ = false;
  std::vector<std::size_t> tape_buttons_;
  std::size_t btn_reset_ = 0, btn_power_ = 0;
  std::array<bool, 6> tape_held_{};
  std::vector<MediaSlot> media_slots_;
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;
  struct BusDomain final : MemoryDomain {
    Enterprise* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override { return m->peek_bus(static_cast<std::uint16_t>(a)); }
    void poke(std::uint64_t a, std::uint8_t v) override;
  };
  struct RamDomain final : MemoryDomain {
    Enterprise* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "RAM"; }
    [[nodiscard]] std::uint64_t size() const override { return static_cast<std::uint64_t>(m->dave_.ram().size()); }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override { return m->dave_.ram()[a % m->dave_.ram().size()]; }
    void poke(std::uint64_t a, std::uint8_t v) override { m->dave_.ram()[a % m->dave_.ram().size()] = v; }
  };
  struct VideoDomain final : MemoryDomain {
    Enterprise* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "Video RAM"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override;
    void poke(std::uint64_t a, std::uint8_t v) override;
  };
  struct RomDomain final : MemoryDomain {
    const std::vector<std::uint8_t>* rom = nullptr;
    const char* label = "";
    [[nodiscard]] std::string_view name() const override { return label; }
    [[nodiscard]] std::uint64_t size() const override { return std::max<std::uint64_t>(1, rom->size()); }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return a < rom->size() ? (*rom)[static_cast<std::size_t>(a)] : 0xFF;
    }
    void poke(std::uint64_t, std::uint8_t) override {}
  };
  BusDomain bus_domain_;
  RamDomain ram_domain_;
  VideoDomain video_domain_;
  RomDomain exos_domain_, basic_domain_, exdos_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;
};

Enterprise::Enterprise(const CoreCreateParams& params)
    : setup_(make_setup(params)), cpu_(Link{this}), tape_link_{}, deck_(tape_link_, static_cast<double>(kCpuHz) / 3'500'000.0),
      controller_def_("Enterprise Controller") {
  const auto& sync = params.sync_settings;
  dave_.configure(ram_bytes_for(sync.get_string("ram")));
  auto_boot_pages();
  exos_ = setup_.exos;
  exdos_fitted_ = sync.get_bool("exdos");
  if (exdos_fitted_) {
    // EXDOS 1.3 is the 32 KB card ROM MAME uses (pages &20-&21 in the 4 MB space); the earlier
    // EX-DOS EPROM is 16 KB (page &20). Prefer 1.3 when both are present.
    const auto load = [&](std::string_view id) {
      return params.firmware ? params.firmware(id) : std::optional<std::vector<std::uint8_t>>{};
    };
    if (auto rom = load("enterprise.exdos13"); rom && rom->size() == 0x8000) {
      exdos_ = std::move(*rom);
    } else if (auto rom16 = load("enterprise.exdos"); rom16 && rom16->size() == 0x4000) {
      exdos_ = std::move(*rom16);
    } else {
      exdos_fitted_ = false;
      if (params.message) {
        params.message("The EXDOS ROM (enterprise.exdos13 or enterprise.exdos) is missing: no disk interface.");
      }
    }
  }
  if (sync.get_bool("basic") && params.firmware) {
    if (auto rom = params.firmware("enterprise.basic"); rom && rom->size() == 0x4000) {
      basic_ = std::move(*rom);
    }
  }
  auto_tape_ = sync.get_bool("auto_tape");
  stick_in_control_1_ = sync.get_string("joystick") == "Control1";
  tape_link_.m = this;
  for (const auto& k : keyboard_matrix()) {
    if (k.name != nullptr) {
      key_index_[static_cast<std::size_t>(k.row)][static_cast<std::size_t>(k.col)] =
          static_cast<int>(controller_def_.add_button(k.name, k.category));
    }
  }
  for (std::size_t p = 0; p < stick_index_.size(); ++p) {
    for (std::size_t b = 0; b < stick_index_[p].size(); ++b) {
      stick_index_[p][b] = controller_def_.add_button((p == 0 ? "P1 " : "P2 ") + std::string(kStick[b]), "Joystick");
    }
  }
  for (const char* t : {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
    tape_buttons_.push_back(controller_def_.add_button(t, "Tape"));
  }
  btn_reset_ = controller_def_.add_button("Reset", "Power");
  btn_power_ = controller_def_.add_button("Power", "Power");
  if (exdos_fitted_) {
    fdc_.drives = {&drive_, nullptr};
    fdc_.set_1770(true);
    fdc_.configure_timing(kCpuHz);
    drive_.configure_timing(kCpuHz);
    fdc_.select(-1, 0, true);
    fdc_.reset();
    media_slots_.push_back({"disk", "Disk drive", devices::with_flux_extensions({"img", "dsk", "com", "bas"})});
  }
  tape_slot_ = media_slots_.size();
  media_slots_.push_back({"tape", "Tape", {"tap", "tzx", "wav", "csw", "pzx", "cdt"}});
  cart_slot_ = media_slots_.size();
  media_slots_.push_back({"cart", "Cartridge", {"rom", "bin"}, false});
  synth_.set_rates(kCpuHz, kAudioSampleRate);
  dave_.attach(&synth_);
  put_settings(params.settings);
  power_on();
}

FrameResult Enterprise::run_frame(const InputFrame& input, RunFlags flags) {
  const bool power = input.pressed(btn_power_), reset = input.pressed(btn_reset_);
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
  // Nick a scanline at a time, Dave's time bases and sound after every 16 cycles, until the display list's
  // vertical sync starts a new picture: the whole picture is drawn within the frame, so a state replays exactly
  std::int64_t ticked = 0, line_end = 0;
  for (int lines = 1;; ++lines) {
    line_end += devices::Nick::kCpuCyclesPerLine;
    while (cpu_.TotalExecutedCycles < line_end) {
      if (reset_held_) {
        cpu_.TotalExecutedCycles = line_end;
        break;
      }
      cpu_.FlagI = dave_.irq();
      cpu_.ExecuteOne();
      if (cpu_.TotalExecutedCycles - ticked >= 16) {
        const auto tstates = static_cast<int>(cpu_.TotalExecutedCycles - ticked);
        dave_.tick(tstates, static_cast<std::uint32_t>(cpu_.TotalExecutedCycles));
        if (exdos_fitted_) {
          fdc_.clock(tstates);
        }
        ticked = cpu_.TotalExecutedCycles;
      }
    }
    if (const auto* vram = dave_.video_ram()) {
      dave_.set_int1(nick_.line(vram));
    }
    if ((nick_.new_frame() && lines > 1) || lines >= kMaxFrameLines) {
      if (!nick_.new_frame()) {
        nick_.end_frame();
      }
      break;
    }
  }
  const auto frame_cycles = static_cast<int>(std::max<std::int64_t>(line_end, cpu_.TotalExecutedCycles));
  if (ticked < frame_cycles) {
    const auto tstates = static_cast<int>(frame_cycles - ticked);
    dave_.tick(tstates, static_cast<std::uint32_t>(frame_cycles));
    if (exdos_fitted_) {
      fdc_.clock(tstates);
    }
  }
  dave_.set_tape_ear(deck_.playing() && deck_.ear_bit(now()));
  cpu_.TotalExecutedCycles -= frame_cycles;
  frame_base_ += frame_cycles;
  audio_ = synth_.end_frame(static_cast<std::uint32_t>(frame_cycles));
  if (!flags.render_audio) {
    audio_ = {};
  }
  ++counters_.frame;
  counters_.is_lag = !polled_;
  if (!polled_) {
    ++counters_.lag_count;
  }
  return {counters_.is_lag, static_cast<std::uint32_t>(frame_cycles)};
}

VideoView Enterprise::video() const {
  using devices::Nick;
  // the part of the 1024 x 312 raster a TV shows (MAME's visible area), at 4:3
  return {nick_.frame() + Nick::kVisibleTop * Nick::kLineWidth + Nick::kVisibleLeft, Nick::kVisibleWidth,
          Nick::kVisibleHeight, Nick::kLineWidth, Nick::kVisibleHeight * 4 / 3, Nick::kVisibleHeight};
}

void Enterprise::sync_state(StateArchive& ar) {
  ar.section("enterprise", 1, [&] {
    ar.section("counters", 1, [&] {
      ar.sync("frame", counters_.frame);
      ar.sync("lag_count", counters_.lag_count);
      ar.sync("is_lag", counters_.is_lag);
    });
    ar.section("machine", 2, [&] {
      ar.sync("frame_base", frame_base_);
      ar.sync("power_held", power_held_);
      ar.sync("reset_held", reset_held_);
      // (five transport buttons before version 2, which added Record Tape)
      ar.sync_array("tape_held", ar.section_version() >= 2 ? std::span(tape_held_) : std::span(tape_held_).first(5));
      ar.sync_vector("ram", dave_.ram_vector());
    });
    dave_.sync_state(ar);
    nick_.sync_state(ar);
    cpu_.sync_state(ar);
    synth_.sync_state(ar);
    if (exdos_fitted_) {
      ar.section("disk", 1, [&] {
        ar.sync("exdos_control", exdos_control_);
        fdc_.sync_state(ar);
        drive_.sync_state(ar);
        disks_.sync_state(ar, "enterprise/disk");
        if (ar.is_reading()) {
          load_drive();
        }
        for (auto& e : disks_.entries()) {
          e.value->sync_writes(ar);
        }
      });
    }
    ar.section("tape", 1, [&] {
      tapes_.sync_state(ar, "enterprise/tape");
      if (ar.is_reading()) {
        load_tape();
      }
      deck_.sync_state(ar);
    });
  });
}

std::uint8_t Enterprise::read(std::uint16_t a) const {
  const auto page = dave_.page(static_cast<int>(a >> 14));
  if (page == 0x00) {
    return exos_[a & 0x3FFF];
  }
  if (page == 0x01) {
    return exos_[0x4000 + (a & 0x3FFF)];
  }
  if (page == kCartridgeSegment) {
    if (!cart_.empty()) {
      return cart_[a & 0x3FFF];
    }
    if (!basic_.empty()) {
      return basic_[a & 0x3FFF];
    }
  }
  if (page == kExdosSegment && !exdos_.empty()) {
    return exdos_[a & 0x3FFF];
  }
  if (page == kExdosSegment + 1 && exdos_.size() > 0x4000) {
    return exdos_[0x4000 + (a & 0x3FFF)];
  }
  return dave_.read(a);
}

void Enterprise::write(std::uint16_t a, std::uint8_t v) {
  if (ram_access_hook_) [[unlikely]] {
    ram_access_hook_(a, true);
  }
  const auto page = dave_.page(static_cast<int>(a >> 14));
  if (page == 0x00 || page == 0x01 || (page == kCartridgeSegment && (!cart_.empty() || !basic_.empty())) ||
      (page == kExdosSegment && !exdos_.empty()) ||
      (page == kExdosSegment + 1 && exdos_.size() > 0x4000)) {
    return;
  }
  dave_.write(a, v);
}

std::uint8_t Enterprise::in(std::uint16_t port) {
  const auto lo = static_cast<std::uint8_t>(port & 0xFF);
  if (exdos_fitted_ && lo >= 0x10 && lo <= 0x1F) {
    // A0-A1 pick the WD1770's register (A2 ignored) at 0x10-0x17; A3 selects the card's control latch
    // and status register at 0x18-0x1F.
    return (lo & 0x18) == 0x10 ? fdc_.read(lo & 3) : exdos_status();
  }
  if (lo >= 0x80 && lo <= 0x8F) {
    return 0xFF;  // Nick's registers are write-only
  }
  if (lo >= 0xA0 && lo <= 0xAF) {
    return dave_.read_port(lo);
  }
  if (lo >= 0xB0 && lo <= 0xBF) {
    if (lo == 0xB5) {
      polled_ = true;
    }
    if (lo == 0xB6) {
      if (auto_tape_ && deck_.loaded() && !deck_.playing()) {
        deck_.play();
        tape_playing_ = true;
      }
      dave_.set_tape_ear(deck_.playing() && deck_.ear_bit(now()));
      polled_ = true;
    }
    return dave_.read_port(lo);
  }
  return 0xFF;
}

void Enterprise::out(std::uint16_t port, std::uint8_t v) {
  if (port_write_hook_) [[unlikely]] {
    port_write_hook_(port, v);
  }
  const auto lo = static_cast<std::uint8_t>(port & 0xFF);
  if (exdos_fitted_ && lo >= 0x10 && lo <= 0x1F) {
    if ((lo & 0x18) == 0x10) {
      fdc_.write(lo & 3, v);
    } else {
      exdos_write(v);
    }
    return;
  }
  if (lo >= 0x80 && lo <= 0x8F) {
    nick_.write_port(lo, v);  // (mirrored every four)
    return;
  }
  if (lo >= 0xA0 && lo <= 0xAF) {
    dave_.write_port(lo, v);
    if (lo == 0xA7 || lo == 0xA8) {
      record_tape_out();
    }
    return;
  }
  if (lo >= 0xB0 && lo <= 0xBF) {
    if (lo == 0xB5 && auto_tape_ && deck_.loaded()) {
      const bool motor = (v & 0x40) != 0;  // REMOTE 1 (MAME's wr0_w)
      if (motor && !deck_.playing()) {
        deck_.play();
        tape_playing_ = true;
      } else if (!motor && deck_.playing()) {
        deck_.stop(false);
        tape_playing_ = false;
      }
    }
    dave_.write_port(lo, v);
    if (lo == 0xB5) {
      record_tape_out();
    }
    return;
  }
}

// The tape output is Dave's left-hand audio output (MAME's ep64.cpp, dave_lh_w: the cassette's level is whether the
// left D/A is non-zero). EXOS writes the tape with the left channel in D/A mode (register 7 bit 3), the level in
// register 8; the tone channels' contribution to the left output is not followed here. Recorded while REMOTE 1 (B5
// bit 6) runs the motor.
void Enterprise::record_tape_out() {
  if (!deck_.recording()) {
    return;
  }
  const auto& regs = dave_.registers();
  const bool motor = (dave_.keyboard_control() & 0x40) != 0;
  const bool dac = (regs[7] & 0x08) != 0 && (regs[8] & 0x3F) != 0;
  deck_.record_level(motor && dac, now());
}

void* Enterprise::query_service(ServiceId id) {
  switch (id) {
  case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
  case ServiceId::MediaBay: return static_cast<MediaBay*>(this);
  case ServiceId::OnScreenKeyboard: return static_cast<OnScreenKeyboard*>(this);
  case ServiceId::DriveLight: return static_cast<DriveLight*>(this);
  case ServiceId::TapeDeck: return static_cast<TapeDeckStatus*>(this);
  case ServiceId::DriveActivity: return exdos_fitted_ ? static_cast<DriveActivity*>(this) : nullptr;
  case ServiceId::DiskInfo: return exdos_fitted_ ? static_cast<DiskInfo*>(this) : nullptr;
  case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
  case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
  case ServiceId::Tracer: return static_cast<Tracer*>(this);
  case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
  default: return nullptr;
  }
}

Enterprise::Setup Enterprise::make_setup(const CoreCreateParams& params) {
  Setup s;
  s.model = params.sync_settings.get_string("model") == "Ep64" ? Model::Ep64 : Model::Ep128;
  const auto id = exos_id(s.model);
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (!rom || rom->size() != 0x8000) {
    throw std::runtime_error(std::string("The Enterprise needs its EXOS ROM (") + id +
                             "): see the firmware manager.");
  }
  s.exos = std::move(*rom);
  return s;
}

void Enterprise::auto_boot_pages() {
  dave_.set_page(0, 0x00);
  dave_.set_page(1, 0x01);
  dave_.set_page(2, 0x01);
  dave_.set_page(3, 0x00);
}

// The EXDOS card's status byte (MAME's ep64_exdos_device::read): bit 1 the WD1770's INTRQ, bit 6 the
// selected drive's disk-change line (high with no disk), bit 7 its DRQ; the rest read 0.
std::uint8_t Enterprise::exdos_status() const {
  std::uint8_t data = 0;
  if (fdc_.intrq()) {
    data |= 0x02;
  }
  if (fdc_.drq()) {
    data |= 0x80;
  }
  const bool drive_selected = (exdos_control_ & 0x0F) != 0;
  if (!drive_selected || drive_.disk == nullptr) {
    data |= 0x40;
  }
  return data;
}

// The control latch (MAME's ep64_exdos_device::write): bits 0-3 select a drive (only drive 0 is fitted),
// bit 4 the head, bit 5 selects single density when high (_DDEN), bit 6 resets the disk-change line and
// bit 7 is the card's IN USE lamp.
void Enterprise::exdos_write(std::uint8_t value) {
  exdos_control_ = value;
  const int selected = (value & 0x01) != 0 ? 0 : -1;
  fdc_.select(selected, (value >> 4) & 1, (value & 0x20) == 0);
}


void Enterprise::read_controls(const InputFrame& input) {
  std::array<std::uint8_t, 10> rows{};
  rows.fill(0xFF);
  for (const auto& k : keyboard_matrix()) {
    if (k.name == nullptr) {
      continue;
    }
    const auto idx = static_cast<std::size_t>(key_index_[static_cast<std::size_t>(k.row)][static_cast<std::size_t>(k.col)]);
    if (input.pressed(idx)) {
      rows[static_cast<std::size_t>(k.row)] &= static_cast<std::uint8_t>(~(1u << k.col));
    }
  }
  for (std::size_t b = 0; b < kJoystickKeys.size(); ++b) {
    const bool first = input.pressed(stick_index_[0][b]);
    if (first && !stick_in_control_1_) {
      rows[static_cast<std::size_t>(kJoystickKeys[b].first)] &=
          static_cast<std::uint8_t>(~(1u << kJoystickKeys[b].second));
    }
    dave_.set_joystick(kControlRows[b], first && stick_in_control_1_);
    dave_.set_joystick(5 + kControlRows[b], input.pressed(stick_index_[1][b]));
  }
  for (std::size_t r = 0; r < rows.size(); ++r) {
    for (std::size_t c = 0; c < 8; ++c) {
      dave_.set_key(static_cast<int>(r), static_cast<int>(c), (rows[r] & (1u << c)) == 0);
    }
  }
}

void Enterprise::tape_button(int b) {
  switch (b) {
  case 0: deck_.play(); tape_playing_ = true; break;
  case 1: deck_.stop(); tape_playing_ = false; break;
  case 2: deck_.rewind(); break;
  case 3: deck_.skip_block(true); break;
  case 4: deck_.skip_block(false); break;
  case 5:
    deck_.record();
    break;
  default: break;
  }
}

void Enterprise::load_tape() {
  deck_.eject();
  if (const auto* e = tapes_.current_entry()) {
    deck_.load(e->value);
  }
}

void Enterprise::load_drive() {
  drive_.disk = disks_.current_entry() != nullptr ? disks_.current_entry()->value : nullptr;
}

std::size_t Enterprise::add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) {
  if (disk_slot(slot)) {
    if (enterprise::is_program(image)) {
      const std::array<NamedFile, 1> alone{{{name, image}}};
      if (auto disk = enterprise::disk_of_programs(alone)) {
        image = std::move(*disk);
      }
    } else if (name.ends_with(".com") || name.ends_with(".COM") || name.ends_with(".bas") || name.ends_with(".BAS")) {
      throw std::runtime_error("it isn't a program for EXOS (a program for IS-DOS needs a disk with IS-DOS on it)");
    }
    devices::FluxDisk flux;
    try {
      if (image.size() == 737280) {
        flux = devices::flux_from_raw_sectors(image, {80, 2, 9, 512, 1, 78});
      } else {
        flux = devices::load_disk_image(image, nullptr);
      }
    } catch (const devices::DiskFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = disks_.add(std::move(name), hash, std::make_shared<devices::FluxDisk>(std::move(flux)));
    if (!disks_.current()) {
      select(slot, index);
    }
    return index;
  }
  if (slot == tape_slot_) {
    std::vector<devices::TapeBlock> blocks;
    try {
      blocks = devices::read_tape(image);
    } catch (const devices::TapeFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) {
      select(slot, index);
    }
    return index;
  }
  if (slot == cart_slot_) {
    if (image.empty() || image.size() > 0x4000) {
      throw std::runtime_error("the cartridge is not a 16 KB ROM");
    }
    cart_ = std::move(image);
    power_on();
    return 0;
  }
  throw std::out_of_range("no such slot on the Enterprise");
}

void Enterprise::select(std::size_t slot, std::optional<std::size_t> index) {
  if (disk_slot(slot)) {
    disks_.set_current(index);
    load_drive();
    return;
  }
  if (slot == tape_slot_) {
    tapes_.set_current(index);
    load_tape();
    return;
  }
  if (slot == cart_slot_ && !index) {
    cart_.clear();
    power_on();
  }
}

void Enterprise::remove(std::size_t slot, std::size_t index) {
  if (disk_slot(slot)) {
    if (disks_.current() == index) {
      select(slot, std::nullopt);
    }
    disks_.remove(index);
    return;
  }
  if (slot == tape_slot_) {
    if (tapes_.current() == index) {
      select(slot, std::nullopt);
    }
    tapes_.remove(index);
    return;
  }
  if (slot == cart_slot_) {
    select(slot, std::nullopt);
  }
}

std::vector<std::string> Enterprise::queue(std::size_t slot) const {
  if (disk_slot(slot)) return disks_.names();
  if (slot == tape_slot_)
    return tapes_.names();
  if (slot == cart_slot_)
    return cart_.empty() ? std::vector<std::string>{} : std::vector<std::string>{"cartridge"};
  return {};
}

std::optional<std::size_t> Enterprise::current(std::size_t slot) const {
  if (disk_slot(slot)) return disks_.current();
  if (slot == tape_slot_)
    return tapes_.current();
  if (slot == cart_slot_)
    return cart_.empty() ? std::nullopt : std::optional<std::size_t>(0);
  return std::nullopt;
}

bool Enterprise::seek(std::size_t slot, std::size_t position) {
  if (slot != tape_slot_ || position >= deck_.blocks().size()) {
    return false;
  }
  deck_.set_current_block(static_cast<int>(position));
  return true;
}

std::optional<std::size_t> Enterprise::position(std::size_t slot) const {
  return slot == tape_slot_ && deck_.loaded()
             ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
             : std::nullopt;
}

std::optional<MediaBay::Written> Enterprise::written(std::size_t slot, std::size_t index) const {
  if (disk_slot(slot)) {
    if (index >= disks_.entries().size() || !disks_.entries()[index].value->has_writes()) {
      return std::nullopt;
    }
    const auto& disk = *disks_.entries()[index].value;
    if (auto captured = devices::written_capture(disk, disks_.entries()[index].name)) {
      return captured;
    }
    if (disk.cylinders() == 80 && disk.sides() == 2) {
      return devices::checked_disk(disk, raw_720k_from_flux(disk), "img",
                                   [](auto d) { return devices::flux_from_raw_sectors(d, {80, 2, 9, 512, 1, 78}); });
    }
    return Written{devices::edsk_from_flux(disk), "dsk"};  // (no other raw shape goes in the drive)
  }
  if (slot != tape_slot_ || tapes_.current() != index || !deck_.has_recordings()) {
    return std::nullopt;
  }
  return Written{devices::write_csw(deck_.blocks()), "csw"};
}

std::vector<std::string> Enterprise::blocks() const {
  std::vector<std::string> out;
  for (const auto& b : deck_.blocks()) {
    out.push_back(devices::tape_block_type_name(b.type));
  }
  return out;
}

TapeDeckStatus::Controls Enterprise::controls() const {
  return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
}
bool Enterprise::tape_recording() const { return deck_.recording(); }
std::optional<TapeDeckStatus::BlankTape> Enterprise::blank_tape() const {
  return TapeDeckStatus::BlankTape{devices::write_csw({}), "csw"};
}

std::vector<DriveActivity::Drive> Enterprise::drives() const {
  if (!exdos_fitted_) return {};
  DriveActivity::Drive a;
  a.kind = "3.5inch";
  a.motor = drive_.motor_on;
  a.disk = drive_.disk != nullptr;
  a.steps = drive_.steps_taken;
  a.step_ms = 3;
  return {a};
}

std::optional<DiskInfo::Report> Enterprise::disk_report(int) const {
  const devices::FluxDisk* disk = drive_.disk.get();
  if (disk == nullptr) {
    return std::nullopt;
  }
  if (disk != report_disk_ || disk->changes() != report_changes_) {
    report_disk_ = disk;
    report_changes_ = disk->changes();
    std::string name;
    if (const auto c = disks_.current(); c && *c < disks_.entries().size()) {
      name = disks_.entries()[*c].name;
    }
    report_ = devices::disk_info_report(devices::analyse_disk(*disk), std::move(name));
  }
  return report_;
}

// The Enterprise 64/128's keyboard as it is laid out (not the matrix's order): the function-key strip with HOLD and
// STOP beside it, the four typewriter rows and the space bar, with the built-in joystick's directions on the right.
// Every key is a controller button; the matrix behind them is keyboard_matrix().
std::vector<KeyboardRow> Enterprise::keyboard_layout() const {
  const auto find = [](const char* control) {
    for (const auto& k : keyboard_matrix()) {
      if (k.name != nullptr && std::string_view(k.name) == control) {
        return k;
      }
    }
    return KeyDef{};
  };
  const auto key = [&](const char* control, float width = 1.0f, const char* label = nullptr) {
    KeyCap cap;
    const auto k = find(control);
    cap.control = control;
    cap.label = label != nullptr ? label : (k.label != nullptr ? k.label : control + 4);
    cap.width = width;
    return cap;
  };
  const auto gap = [](float width) {
    KeyCap cap;
    cap.width = width;
    return cap;
  };
  std::vector<KeyboardRow> rows;
  rows.push_back({{key("Key F1", 1.75f), key("Key F2", 1.75f), key("Key F3", 1.75f), key("Key F4", 1.75f),
                   key("Key F5", 1.75f), key("Key F6", 1.75f), key("Key F7", 1.75f), key("Key F8", 1.75f), gap(0.25f),
                   key("Key Hold"), key("Key Stop", 1.5f)},
                  0.25f});
  rows.push_back({{key("Key Esc"), key("Key 1"), key("Key 2"), key("Key 3"), key("Key 4"), key("Key 5"), key("Key 6"),
                   key("Key 7"), key("Key 8"), key("Key 9"), key("Key 0"), key("Key Minus"), key("Key Caret"),
                   key("Key Erase", 1.5f), key("Key Delete", 1.5f), key("Key Insert")},
                  0.0f});
  rows.push_back({{key("Key Tab", 1.5f), key("Key Q"), key("Key W"), key("Key E"), key("Key R"), key("Key T"),
                   key("Key Y"), key("Key U"), key("Key I"), key("Key O"), key("Key P"), key("Key At"),
                   key("Key Left Bracket"), key("Key Return", 1.25f), gap(1.0f), key("Key Up", 1.0f, "\u25B2")},
                  0.0f});
  rows.push_back(
      {{key("Key Ctrl", 1.0f), key("Key Lock", 1.0f), key("Key A"), key("Key S"), key("Key D"), key("Key F"),
        key("Key G"), key("Key H"), key("Key J"), key("Key K"), key("Key L"), key("Key Semicolon"), key("Key Colon"),
        key("Key Right Bracket"), gap(0.75f), key("Key Left", 1.0f, "\u25C0"), key("Key Right", 1.0f, "\u25B6")},
       0.0f});
  rows.push_back(
      {{key("Key Left Shift", 1.5f), key("Key Backslash", 1.0f, "\\"), key("Key Z"), key("Key X"), key("Key C"),
        key("Key V"), key("Key B"), key("Key N"), key("Key M"), key("Key Comma"), key("Key Period"), key("Key Slash"),
        key("Key Right Shift", 1.5f), key("Key Alt"), gap(0.75f), key("Key Down", 1.0f, "\u25BC")},
       0.0f});
  rows.push_back({{key("Key Space", 8.0f)}, 4.0f});
  return rows;
}

std::vector<RegisterValue> Enterprise::registers() const {
  const auto& c = cpu_;
  using C = Cpu;
  const auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return c.reg16(lo, hi); };
  return {{"A", c.Regs[C::A], 8},          {"F", c.Regs[C::F], 8},          {"AF", r16(C::F, C::A), 16},
          {"BC", r16(C::C, C::B), 16},     {"DE", r16(C::E, C::D), 16},     {"HL", r16(C::L, C::H), 16},
          {"IX", r16(C::Ixl, C::Ixh), 16}, {"IY", r16(C::Iyl, C::Iyh), 16}, {"SP", r16(C::SPl, C::SPh), 16},
          {"PC", r16(C::PCl, C::PCh), 16}, {"I", c.Regs[C::I], 8},          {"R", c.Regs[C::R], 8},
          {"Shadow AF", r16(C::F_s, C::A_s), 16}, {"Shadow BC", r16(C::C_s, C::B_s), 16},
          {"Shadow DE", r16(C::E_s, C::D_s), 16}, {"Shadow HL", r16(C::L_s, C::H_s), 16},
          {"IM", static_cast<std::uint64_t>(c.InterruptMode()), 8}, {"IFF1", c.IFF1() ? 1u : 0u, 1},
          {"IFF2", c.IFF2() ? 1u : 0u, 1},
          {"Segments", (static_cast<std::uint64_t>(dave_.page(0)) << 24) |
                           (static_cast<std::uint64_t>(dave_.page(1)) << 16) |
                           (static_cast<std::uint64_t>(dave_.page(2)) << 8) | dave_.page(3), 32}};
}

bool Enterprise::set_register(std::string_view name, std::uint64_t value) {
  auto& c = cpu_;
  using C = Cpu;
  const auto v16 = static_cast<std::uint16_t>(value);
  const auto v8 = static_cast<std::uint16_t>(value & 0xFF);
  struct Pair { std::string_view name; std::uint16_t lo, hi; };
  static constexpr Pair kPairs[] = {{"AF", C::F, C::A},     {"BC", C::C, C::B},     {"DE", C::E, C::D},
                                    {"HL", C::L, C::H},     {"IX", C::Ixl, C::Ixh}, {"IY", C::Iyl, C::Iyh},
                                    {"SP", C::SPl, C::SPh}, {"PC", C::PCl, C::PCh}};
  for (const auto& p : kPairs) {
    if (name == p.name) {
      c.set_reg16(p.lo, p.hi, v16);
      return true;
    }
  }
  struct Single { std::string_view name; std::uint16_t r; };
  static constexpr Single kSingles[] = {{"A", C::A}, {"F", C::F}, {"I", C::I}, {"R", C::R}};
  for (const auto& s : kSingles) {
    if (name == s.name) {
      c.Regs[s.r] = v8;
      return true;
    }
  }
  return false;
}

Disassembly Enterprise::disassemble(std::uint64_t address) const {
  auto d = devices::disassemble_z80(static_cast<std::uint16_t>(address), peek());
  return {std::move(d.text), d.length};
}

void Enterprise::set_trace_sink(std::function<void(const TraceLine&)> sink) {
  trace_sink_ = std::move(sink);
  hook_cpu();
}
void Enterprise::set_exec_hook(std::function<void(std::uint64_t)> hook) {
  exec_hook_ = std::move(hook);
  hook_cpu();
}
bool Enterprise::set_step_hook(std::function<void(const Step&)> hook) {
  step_hook_ = std::move(hook);
  hook_cpu();
  return true;
}
bool Enterprise::set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) {
  port_write_hook_ = std::move(hook);
  return true;
}
bool Enterprise::set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) {
  ram_access_hook_ = std::move(hook);
  return true;
}

void Enterprise::hook_cpu() {
  if (!trace_sink_ && !exec_hook_ && !step_hook_) {
    cpu_.TraceCallback = nullptr;
    return;
  }
  cpu_.TraceCallback = [this](const char* event) {
    if (event != nullptr) {
      if (trace_sink_) trace_sink_({event, {}});
      interrupt_taken_ = true;
      return;
    }
    const auto pc = cpu_.reg16(Cpu::PCl, Cpu::PCh);
    if (trace_sink_) trace_sink_({devices::z80_trace_disassembly(pc, peek()), devices::z80_trace_registers(cpu_)});
    if (exec_hook_) exec_hook_(pc);
    if (step_hook_) step_hook_({pc, cpu_.reg16(Cpu::SPl, Cpu::SPh), interrupt_taken_});
    interrupt_taken_ = false;
  };
}

std::function<std::uint8_t(std::uint16_t)> Enterprise::peek() const {
  return [this](std::uint16_t a) { return peek_bus(a); };
}

void Enterprise::BusDomain::poke(std::uint64_t a, std::uint8_t v) {
  const auto page = m->dave_.page(static_cast<int>((a & 0xFFFF) >> 14));
  if (page != 0x00 && page != 0x01) {
    m->dave_.write(static_cast<std::uint16_t>(a), v);
  }
}

std::uint8_t Enterprise::VideoDomain::peek(std::uint64_t a) const {
  const auto* r = m->dave_.video_ram();
  return r != nullptr ? r[a & 0xFFFF] : 0xFF;
}
void Enterprise::VideoDomain::poke(std::uint64_t a, std::uint8_t v) {
  if (auto* r = m->dave_.video_ram()) r[a & 0xFFFF] = v;
}

std::span<MemoryDomain* const> Enterprise::domains() {
  if (domain_ptrs_.empty()) {
    bus_domain_.m = this;
    ram_domain_.m = this;
    video_domain_.m = this;
    exos_domain_.rom = &exos_;
    exos_domain_.label = "EXOS ROM";
    basic_domain_.rom = &basic_;
    basic_domain_.label = "BASIC ROM";
    exdos_domain_.rom = &exdos_;
    exdos_domain_.label = "EXDOS ROM";
    domain_ptrs_ = {&ram_domain_, &bus_domain_, &video_domain_, &exos_domain_, &basic_domain_, &exdos_domain_};
  }
  return domain_ptrs_;
}

void Enterprise::power_on() {
  auto ram = dave_.ram();
  for (std::size_t i = 0; i < ram.size(); ++i) {
    ram[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
  }
  const auto cycles = cpu_.TotalExecutedCycles;
  cpu_.Reset();
  cpu_.TotalExecutedCycles = cycles;
  dave_.reset();
  nick_.reset();
  auto_boot_pages();
  tape_playing_ = false;
  if (exdos_fitted_) {
    exdos_control_ = 0;
    fdc_.select(-1, 0, true);
    fdc_.reset();
    load_drive();
  }
}

void Enterprise::reset_machine() {
  cpu_.ResetLine();
  dave_.reset();
  nick_.reset();
  auto_boot_pages();
  if (exdos_fitted_) {
    exdos_control_ = 0;
    fdc_.select(-1, 0, true);
    fdc_.reset();
    load_drive();
  }
}

std::uint8_t Link::FetchMemory(std::uint16_t a) {
  if (const int wait = m->dave_.wait_states(a); wait != 0) {
    m->cpu_.TotalExecutedCycles += wait;
  }
  return m->read(a);
}

std::uint8_t Link::ReadMemory(std::uint16_t a) {
  if (m->ram_access_hook_) [[unlikely]] {
    m->ram_access_hook_(a, false);
  }
  if (const int wait = m->dave_.wait_states(a); wait != 0) {
    m->cpu_.TotalExecutedCycles += wait;
  }
  return m->read(a);
}

void Link::WriteMemory(std::uint16_t a, std::uint8_t v) { m->write(a, v); }
std::uint8_t Link::ReadHardware(std::uint16_t port) { return m->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t v) { m->out(port, v); }
void Link::IRQACKCallback() {}

void Link::OnExecFetch(std::uint16_t) {}

class EnterpriseFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "");
    presets.push_back({"ep128-exdos",
                       "Enterprise 128 with EXDOS",
                       "The Enterprise 128 with the EXDOS disk interface.",
                       {{"model", emu::SettingValue(std::string("Ep128"))}, {"exdos", emu::SettingValue(true)}}});
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"enterprise",
                                "Enterprise",
                                "Enterprise 64/128",
                                "Enterprise 64/128",
                                "Vitrine contributors",
                                "The Enterprise 64 and Enterprise 128 home computers: EXOS, Nick's video and Dave's "
                                "sound.",
                                "Enterprise", 1985};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 4 MHz", "Nick", "Dave", "128K", "cassette, disk (WD1770), cartridge"},
        {"Ep64", "", "", "", "64K", ""},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"enterprise.exos20", "Enterprise 64 EXOS 2.0 (32K)", true,
         {{"6033a0535136c40c47137e4d1cd9273c06d5fdff", 32768, "ep64_9256ds-0038_enter05-23-a.u2", S::Ideal}}},
        {"enterprise.exos21", "Enterprise 128 EXOS 2.1 (32K)", true,
         {{"55315b20fecb4441a07ee4bc5dc7153f396e0a2e", 32768, "ep64_ep128_9256ds-0019_enter08-45-a.u2", S::Ideal}}},
        {"enterprise.basic", "BASIC cartridge (16K)", false,
         {{"03bbb386cf530e804363acdfc1d13e64cf28af2e", 16384, "BASIC Interpreter v2.1 (Intelligent Software)",
           S::Ideal}}},
        {"enterprise.exdos13", "EXDOS 1.3 ROM for the WD1770 interface (32K)", false,
         {{"31c8be089526aa8aa019c380cdf51ddd3ee76454", 32768,
           "Disk Controller v1.3 (Intelligent Software)", S::Ideal}}},
        {"enterprise.exdos", "EX-DOS ROM for the WD1770 interface (16K)", false,
         {{"05ba161aa8796c04f227eb2d52496943ada814f2", 16384, "EX-DOS EPROM (Enterprise)", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Enterprise>(params);
  }
  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override { return {"ram"}; }
  [[nodiscard]] std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    return {{"ram", std::string(model == "Ep64" ? "64K" : "128K")}};
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key Return", "Return"},
        {"Key Space", "Space"},
        {"Key Tab", "Tab"},
        {"Key Esc", "Escape"},
        {"Key Left Shift", "Left Shift"},
        {"Key Right Shift", "Right Shift"},
        {"Key Ctrl", "Left Ctrl"},
        {"Key Lock", "Caps Lock"},
        {"Key Alt", "Left Alt"},
        {"Key Erase", "Backspace"},
        {"Key Delete", "Delete"},
        {"Key Insert", "Insert"},
        {"Key Stop", "End"},
        {"Key Hold", "Pause"},
        {"Key Up", "Up"},
        {"Key Down", "Down"},
        {"Key Left", "Left"},
        {"Key Right", "Right"},
        {"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
        {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
        {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
        {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
        {"P1 Fire", "Space, Pad1 A"},
        {"P2 Up", "Pad2 Up, Pad2 LStickUp"},
        {"P2 Down", "Pad2 Down, Pad2 LStickDown"},
        {"P2 Left", "Pad2 Left, Pad2 LStickLeft"},
        {"P2 Right", "Pad2 Right, Pad2 LStickRight"},
        {"P2 Fire", "Pad2 A"},
    };
    for (char c = '1'; c <= '8'; ++c)
      b[std::string("Key F") + c] = std::string("F") + c;
    for (char c = '0'; c <= '9'; ++c) b[std::string("Key ") + c] = std::string(1, c);
    for (char c = 'A'; c <= 'Z'; ++c) b[std::string("Key ") + c] = std::string(1, c);
    b["Key Backslash"] = "\\"; b["Key Minus"] = "-"; b["Key Semicolon"] = ";"; b["Key Colon"] = "'";
    b["Key Comma"] = ","; b["Key Period"] = "."; b["Key Slash"] = "/"; b["Key At"] = "`";
    b["Key Left Bracket"] = "["; b["Key Right Bracket"] = "]"; b["Key Caret"] = "=";
    return b;
  }
};

} // namespace

const emu::CoreFactory& enterprise_factory() {
  static const EnterpriseFactory factory;
  return factory;
}

} // namespace vitrine::cores
