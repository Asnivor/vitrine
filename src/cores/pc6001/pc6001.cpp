// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders: Angelo Salese
// Derived from: MAME @ db241df3f0 src/mame/nec/pc6001.cpp (memory map and I/O)
// Derived from: MAME @ db241df3f0 src/mame/nec/pc6001_v.cpp (VDG attributes and palette)
// Derived from: MAME @ db241df3f0 src/mame/nec/pc6001_kbd.cpp (cursor report and kana table)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/pc6001/pc6001.h"

#include "common/hash.h"
#include "cores/pc6001/cassette.h"
#include "cores/pc6001/internal_disk.h"
#include "devices/cpu/mcs48/mcs48.h"
#include "devices/cpu/mcs48/mcs48_disasm.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/io/upd1990a/upd1990a.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/sound/upd7752/upd7752.h"
#include "devices/sound/ymopn/ymopn.h"
#include "devices/storage/drives/pc80s31/pc80s31.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/d88/d88.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/pc6001_tape/pc6001_tape.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "devices/video/mc6847/mc6847.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <sstream>
#include <stdexcept>

namespace vitrine::cores {
namespace {
using namespace vitrine::emu;

// MAME pc6001.cpp, pc6001_map and pc6001_io.
enum Port {
  kClut = 0x40,
  kBank = 0x60,
  kRevision = 0xB2,
  kVectors = 0xB8,
  kVoiceVector = 0xBB,
  kVrtc = 0xBC,
  kMode = 0xC8,
  kPage = 0xC9,
  kScrollX = 0xCA,
  kScrollY = 0xCC,
  kBitmapY = 0xCE,
  kBitmapX = 0xCF,
  kDriveSelect = 0xB1,
  kInterruptGate = 0xB3,
  kDisk = 0xD0,
  kColour = 0xC0,
  kVideo = 0xC1,
  kOption = 0xC2,
  kSpeech = 0xE0,
  kReadLow = 0xF0,
  kReadHigh = 0xF1,
  kWrite = 0xF2,
  kMask = 0xF3,
  kDivider = 0xF6,
  kTimer = 0xF7,
  kNativeMask = 0xFA,    // the SR's interrupts, a bit each: low for on
  kNativeVectors = 0xFB, // and whether each gives its vector from B8 to BF
};
constexpr int kVoiceInterrupt = 8; // the speech chip's bit of FA and FB
constexpr int kSrClock = 3'579'545, kOpnClock = 4'000'000;
constexpr int kClock = 3'993'600;
constexpr int kCrystal = 28'636'363;
constexpr int kLineTicks = devices::vdg::kLineDuration * 2;
constexpr int kLines = devices::vdg::kFrameDuration;
constexpr int kCart = 0x4000, kCharacters = 0x6000, kExpansion = 0x8000, kRam = 0xC000;
constexpr int kPpi = 0x90, kSound = 0xA0, kSystem = 0xB0;
constexpr int kTimerVector = 6, kKeyVector = 2, kFunctionVector = 0x14;
constexpr int kReadStick = 6, kStickVector = 0x16;
constexpr int kEncoder = 0x782;
// The PC-6601SR's calendar, behind the sub-CPU (systemrom1.68 9A06 asks for it and waits for the vector's routine at
// 99CA to read five bytes; 99E2 sets it).
constexpr int kReadCalendar = 0x32, kSetCalendar = 0x33, kCalendarVector = 0x1A, kCalendarBytes = 5;
constexpr int kWidth = 320, kHeight = 240;
constexpr const char* kMatrix[10][8] = {{"", "CTRL", "SHIFT", "GRAPH", "", "", "", ""},
                                        {"1", "Q", "A", "Z", "K", "I", "8", ","},
                                        {"2", "W", "S", "X", "L", "O", "9", "."},
                                        {"3", "E", "D", "C", ";", "P", "F1", "/"},
                                        {"4", "R", "F", "V", ":", "@", "F2", "_"},
                                        {"5", "T", "G", "B", "]", "[", "F3", "SPACE"},
                                        {"6", "Y", "H", "N", "-", "^", "F4", "0"},
                                        {"7", "U", "J", "M", "", "YEN", "F5", ""},
                                        {"RETURN", "STOP", "UP", "DOWN", "RIGHT", "LEFT", "TAB", "ESC"},
                                        {"KANA", "INS", "DEL", "PAGE", "HOME", "MODE", "CAPS", ""}};

// NTSC timing from pc6001.cpp set_raw, at twice the 7.16 MHz dot
// clock so an SR 80-column raster fits. Two monitor rows per scanline.
devices::CrtMonitor::Profile profile(bool enhanced) {
  devices::CrtMonitor::Profile tube;
  tube.line_pixels = tube.buffer_width = devices::vdg::kLineDuration;
  tube.pixel_hz = kCrystal / 2;
  tube.h_pulse_centre = 44;
  tube.field_lines = kLines;
  tube.buffer_lines = 2 * kLines;
  tube.trim_left = tube.trim_right = (tube.buffer_width - (enhanced ? 768 : 640)) / 2;
  tube.trim_top = kLines - kHeight - 6;
  tube.trim_bottom = kLines - kHeight + 6;
  return tube;
}

class Pc6001;

struct Link {
  Pc6001* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

// The Z80 and the keyboard run from the same crystal. One pass of the
// inner loop clocks one Z80 T-state, including memory and PSG waits.
class Pc6001 final : public Core,
                     private MediaBay,
                     private DriveLight,
                     private DriveActivity,
                     private DiskInfo,
                     private TapeDeckStatus,
                     private MemoryDomains,
                     private OnScreenKeyboard,
                     private Debuggable,
                     private Disassembler,
                     private Tracer,
                     private ExecHooks {
  friend struct Link;

public:
  explicit Pc6001(const CoreCreateParams& params)
      : expanded_(params.sync_settings.get_bool("expanded")),
        internal_(params.sync_settings.get_string("model").starts_with("pc6601")),
        sr_(params.sync_settings.get_string("model").ends_with("sr")), clock_(sr_ ? kSrClock : kClock),
        mk2_(sr_ || internal_ || params.sync_settings.get_string("model") == "pc6001mk2"), monitor_(profile(mk2_)) {
    const bool trek = params.sync_settings.get_string("model") == "pc6001a";
    const auto load = [&](const char* id, std::span<std::uint8_t> target) {
      const auto data = params.firmware ? params.firmware(std::string("pc6001.") + id) : std::nullopt;
      if (!data || data->size() != target.size()) {
        throw std::runtime_error(std::string("Missing or incorrect NEC firmware for ") + id);
      }
      std::copy(data->begin(), data->end(), target.begin());
    };

    if (sr_) {
      load(internal_ ? "pc6601sr_systemrom1.68" : "pc6001mk2sr_systemrom1.64", system1_);
      load(internal_ ? "pc6601sr_systemrom2.68" : "pc6001mk2sr_systemrom2.64", system2_);
      load(internal_ ? "pc6601sr_cgrom68.68" : "pc6001mk2sr_cgrom68.64", sr_font_);
      // MAME ROM_START(pc6001mk2sr) borrows the 6601SR compatibility ROMs.
      load("pc6601sr_basicrom.68", basic_);
      load("pc6601sr_cgrom60.68", std::span(characters_).first(8192));
      load("pc6601sr_cgrom66.68", std::span(characters_).subspan(8192));
      load("pc6601sr_voicerom.68", voice_);
      std::copy_n(system2_.begin() + 32768, kanji_.size(), kanji_.begin());
      opn_.emplace();
      if (const auto disk = internal_ ? std::nullopt : params.firmware("pc6001.disk")) {
        unit_.install(*disk);
        slots_.push_back({"drive_0", "Drive 0", devices::with_flux_extensions({"d88", "88d"})});
        slots_.push_back({"drive_1", "Drive 1", devices::with_flux_extensions({"d88", "88d"})});
        disk_present_ = true;
      }
    } else if (internal_) {
      load("pc6601_basicrom.66", basic_);
      load("pc6601_cgrom60.66", std::span(characters_).first(8192));
      load("pc6601_cgrom66.66", std::span(characters_).subspan(8192));
      load("pc6601_kanjirom.66", kanji_);
      load("pc6601_voicerom.66", voice_);
    } else if (mk2_) {
      load("pc6001mk2_basicrom.62", basic_);
      load("pc6001mk2_cgrom60.62", std::span(characters_).first(8192));
      load("pc6001mk2_cgrom60m.62", std::span(characters_).subspan(8192));
      load("pc6001mk2_kanjirom.62", kanji_);
      load("pc6001mk2_voicerom.62", voice_);
    } else {
      load(trek ? "pc6001a_basicrom.60a" : "pc6001_basicrom.60", std::span(basic_).first(kCart));
      load(trek ? "pc6001a_cgrom60.60a" : "pc6001_cgrom60.60", std::span(characters_).first(4096));
    }
    if (internal_) {
      drive_count_ = params.sync_settings.get_bool("second_drive") ? 2 : 1;
      for (std::size_t d = 0; d < drive_count_; ++d) {
        const auto number = std::to_string(d + 1);
        slots_.push_back({"drive_" + std::to_string(d), "Drive " + number,
                          devices::with_flux_extensions({"d88", "88d", "dsk", "img"})});
      }
      internal_disk_.configure(clock_, sr_, drive_count_ == 2);
      disk_present_ = true;
    }
    speech_.set_clock(sr_ ? kOpnClock : kClock);
    // The original IC17 dump is marked BAD_DUMP (1238 address bytes).
    // Retain it for ROM inspection, with the intact transmitter as default.
    load(params.sync_settings.get_bool("bad_dump") ? "pc6001_upd8049.ic17" : "pc6601sr_d8049hc-016.bin", keyboard_rom_);
    tape_link_.machine_ = this;
    short_leader_ = params.sync_settings.get_bool("fast_tape");
    for (const char* label :
         {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_.add_button(label, "Tape"));
    }
    bus_.machine_ = this;
    synth_.set_rates(sr_ ? kOpnClock : kClock, kAudioSampleRate);
    psg_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
    psg_.init_variable(kClock / 2, kClock);
    for (int row = 0; row < 10; ++row) {
      for (int bit = 0; bit < 8; ++bit) {
        const std::string name = kMatrix[row][bit];
        if (!name.empty()) {
          keys_[row][bit] = controller_.add_button("Key " + name, "Keyboard");
        }
      }
    }
    for (int player = 0; player < 2; ++player) {
      const auto group = "P" + std::to_string(player + 1);
      int bit = 0;
      for (const auto* name : {"Up", "Down", "Left", "Right", "Fire 1", "Fire 2"}) {
        sticks_[player][bit++] = controller_.add_button(group + " " + name, group);
      }
    }
    reset_button_ = controller_.add_button("Reset", "Power");
    power_button_ = controller_.add_button("Power", "Power");
    reset(true);
  }

  void reset(bool power) {
    if (power) {
      ram_.fill(0);
      bitmap_.fill(0);
    }
    cpu_.ResetLine();
    keyboard_.reset();
    psg_.reset();
    if (opn_) {
      opn_->reset();
    }
    ppi_.reset();
    cassette_.reset();
    unit_.reset();
    internal_disk_.reset();
    speech_.reset();
    voice_pending_ = false;
    calendar_delay_ = calendar_left_ = calendar_set_ = 0;
    ports_.fill(0);
    mux_ = sound_register_ = 0;
    ports_[kReadLow] = 0x71;  // BASIC below cartridge
    ports_[kReadHigh] = 0xDD; // upper 32 KB RAM
    ports_[kWrite] = 0x50;
    ports_[kOption] = 2;
    ports_[kVideo] = 2;
    // Reset map from pc6001mk2sr_state::machine_reset.
    constexpr std::uint8_t kBoot[] = {0xF8, 0xFA, 0xC0, 0xB0, 8, 10, 12, 14, 0, 2, 4, 6, 8, 10, 12, 14};
    std::copy(std::begin(kBoot), std::end(kBoot), ports_.begin() + kBank);
    ports_[kMode] = 12;
    ports_[kDivider] = sr_ ? 127 : 3;
    for (int index = 0; index < 16; ++index) {
      clut_[index] = static_cast<std::uint8_t>(index);
    }
    kana_ = caps_ = false;
    vertical_ = false;
    ports_[kTimer] = kTimerVector;
    system_ = 1;
    joy_delay_ = 0;
    timer_ = wait_ = vector_ = 0;
    timer_pending_ = false;
  }

  struct TapeLink final : devices::TapeHost {
    Pc6001* machine_ = nullptr;
    std::int64_t total_cycles() const override { return machine_->now(); }
  };

  void tape_button(int button) {
    switch (button) {
    case 0:
      if (cassette_.motor() && !deck_.recording()) {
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
      deck_.record();
      break;
    default:
      break;
    }
  }

  void load_tape() {
    deck_.eject();
    if (const auto* entry = tapes_.current_entry()) {
      deck_.load(entry->value);
    }
  }

  static constexpr std::size_t kTapeSlot = 1;
  [[nodiscard]] int disk_of(std::size_t slot) const {
    if (!disk_present_) {
      return -1;
    }
    for (int d = 0; d < static_cast<int>(drive_count_); ++d) {
      if (slot == disk_slot_[static_cast<std::size_t>(d)]) {
        return d;
      }
    }
    return -1;
  }
  void load_drive(int drive) {
    const auto d = static_cast<std::size_t>(drive);
    report_disk_[d] = nullptr;
    in_drive_[d] = disks_[d].current();
    const auto* entry = disks_[d].current_entry();
    floppy(d).disk = entry != nullptr ? entry->value : nullptr;
  }
  [[nodiscard]] devices::FloppyDrive& floppy(std::size_t drive) {
    return internal_ ? internal_disk_.drive(drive) : unit_.drives_[drive];
  }
  [[nodiscard]] const devices::FloppyDrive& floppy(std::size_t drive) const {
    return internal_ ? internal_disk_.drive(drive) : unit_.drives_[drive];
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const int drive = disk_of(slot);
    if (drive < 0) {
      return std::nullopt;
    }
    const auto* entry = disks_[static_cast<std::size_t>(drive)].current_entry();
    return entry != nullptr ? std::optional<bool>(entry->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const int drive = disk_of(slot);
    if (drive < 0) {
      return false;
    }
    auto* entry = disks_[static_cast<std::size_t>(drive)].current_entry();
    if (entry == nullptr) {
      return false;
    }
    entry->value->write_protected = on;
    return true;
  }
  [[nodiscard]] bool floppy_active() const {
    if (internal_) {
      return internal_disk_.active(); // the ROM leaves the motors on
    }
    return unit_.active() || unit_.drives_[0].motor_on || unit_.drives_[1].motor_on;
  }
  bool light_on() const override { return deck_.playing() || deck_.recording() || floppy_active(); }
  std::string light_label() const override { return floppy_active() ? "Disk" : "Tape"; }

  // ---- DriveActivity and DiskInfo: the 5.25" minifloppy drives, or the PC-6601's own 3.5" ones ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    for (std::size_t d = 0; d < drive_count_; ++d) {
      const auto& drive = floppy(d);
      DriveActivity::Drive activity;
      activity.kind = internal_ ? "3.5inch" : "5.25inch";
      activity.motor = drive.motor_on;
      activity.disk = drive.disk != nullptr;
      activity.steps = drive.steps_taken;
      activity.step_ms = 6;
      out.push_back(activity);
    }
    return out;
  }

  [[nodiscard]] int disk_drives() const override { return static_cast<int>(drive_count_); }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    const auto& d = floppy(static_cast<std::size_t>(drive & 1));
    return DiskInfo::Live{d.current_cylinder(), d.motor_on};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    const auto d = static_cast<std::size_t>(drive & 1);
    const devices::FluxDisk* disk = floppy(d).disk.get();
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

  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != kTapeSlot || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == kTapeSlot && deck_.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
               : std::nullopt;
  }
  [[nodiscard]] std::size_t media_slot() const override { return kTapeSlot; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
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
  [[nodiscard]] double position_seconds() const override {
    return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] double length_seconds() const override {
    return static_cast<double>(deck_.length_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] bool tape_recording() const override { return deck_.recording(); }
  // A flux dump's files, one for each track, make a disk together.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return disk_of(slot) >= 0 ? devices::merge_flux_streams(files) : std::nullopt;
  }
  std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (const int drive = disk_of(slot); drive >= 0) {
      const auto& queue = disks_[static_cast<std::size_t>(drive)];
      if (index >= queue.entries().size()) {
        return std::nullopt;
      }
      const auto& entry = queue.entries()[index];
      if (!entry.value || !entry.value->has_writes()) {
        return std::nullopt;
      }
      if (auto captured = devices::written_capture(*entry.value, entry.name)) {
        return captured;
      }
      return Written{devices::Pc80s31::encode(*entry.value), "d88"};
    }
    if (slot != kTapeSlot || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  std::span<const MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (const int drive = disk_of(slot); drive >= 0) {
      auto disk = std::make_shared<devices::Pc80s31::Disk>();
      if (internal_) {
        static_cast<devices::FluxDisk&>(*disk) = pc6001::InternalDisk::decode(image, sr_);
      } else {
        *disk = unit_.decode(std::move(image));
      }
      auto& queue = disks_[static_cast<std::size_t>(drive)];
      const auto index = queue.add(std::move(name), hash, std::move(disk));
      if (!queue.current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot == kTapeSlot) {
      auto blocks = devices::read_pc6001_tape(image, name, short_leader_);
      const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
      if (!tapes_.current()) {
        select(slot, index);
      }
      return index;
    }
    if (image.empty() || image.size() > kCart) {
      throw std::runtime_error("Choose a PC-6001 cartridge up to 16 KB.");
    }
    const auto index = carts_.add(std::move(name), hash, std::move(image));
    if (!carts_.current()) {
      select(0, index);
    }
    return index;
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == kTapeSlot) {
      tapes_.set_current(index);
      load_tape();
      return;
    }
    if (const int drive = disk_of(slot); drive >= 0) {
      disks_[static_cast<std::size_t>(drive)].set_current(index);
      load_drive(drive);
      return;
    }
    carts_.set_current(index);
    reset(true);
  }
  void remove(std::size_t slot, std::size_t index) override {
    if (const int drive = disk_of(slot); drive >= 0) {
      auto& queue = disks_[static_cast<std::size_t>(drive)];
      if (queue.current() == index) {
        select(slot, std::nullopt);
      }
      queue.remove(index);
      in_drive_[static_cast<std::size_t>(drive)] = queue.current();
      return;
    }
    if (slot == kTapeSlot) {
      if (tapes_.current() == index) {
        deck_.eject();
      }
      tapes_.remove(index);
    } else {
      carts_.remove(index);
    }
  }
  std::vector<std::string> queue(std::size_t slot) const override {
    if (const int drive = disk_of(slot); drive >= 0) {
      return disks_[static_cast<std::size_t>(drive)].names();
    }
    return slot == kTapeSlot ? tapes_.names() : carts_.names();
  }
  std::optional<std::size_t> current(std::size_t slot) const override {
    if (const int drive = disk_of(slot); drive >= 0) {
      return disks_[static_cast<std::size_t>(drive)].current();
    }
    return slot == kTapeSlot ? tapes_.current() : carts_.current();
  }

  const ControllerDefinition& controller() const override { return controller_; }
  std::vector<std::string> lit_keys() const override {
    std::vector<std::string> result;
    if (kana_) {
      result.emplace_back("Key KANA");
    }
    if (caps_) {
      result.emplace_back("Key CAPS");
    }
    return result;
  }
  KeyboardStyle keyboard_style() const override { return {"pc6001"}; }
  std::vector<KeyboardRow> keyboard_layout() const override {
    std::vector<KeyboardRow> rows;
    for (const auto* line : {"STOP F1 F2 F3 F4 F5 MODE CAPS KANA PAGE HOME INS", "ESC 1 2 3 4 5 6 7 8 9 0 - ^ YEN DEL",
                             "TAB Q W E R T Y U I O P @ [ RETURN", "CTRL A S D F G H J K L ; : ] UP",
                             "SHIFT Z X C V B N M , . / _ LEFT DOWN RIGHT", "GRAPH SPACE"}) {
      std::istringstream input(line);
      auto& row = rows.emplace_back();
      for (std::string name; input >> name;) {
        KeyCap cap;
        cap.control = "Key " + name;
        cap.label = name;
        cap.sticky = name == "SHIFT" || name == "CTRL" || name == "GRAPH";
        cap.modifier = name.size() > 1 && name != "SPACE";
        cap.width = name == "SPACE" ? 8.0f : (cap.sticky || name == "RETURN" ? 2.0f : 1.0f);
        row.keys.push_back(cap);
      }
    }
    return rows;
  }
  Rational refresh_rate() const override { return {kCrystal, kLineTicks * kLines}; }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  AudioView audio() const override { return {audio_}; }

  bool native() const { return sr_ && (ports_[kMode] & 1) == 0; }
  int width() const { return sr_ ? 768 : mk2_ ? 384 : kWidth; }
  VideoView video() const override {
    return {monitor_.picture().data(),
            monitor_.width(),
            monitor_.height(),
            monitor_.width(),
            monitor_.width(),
            monitor_.virtual_height(),
            2};
  }
  void put_settings(const SettingsValues&) override {}

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    if (input.pressed(power_button_) || input.pressed(reset_button_)) {
      reset(input.pressed(power_button_));
    }
    for (int row = 0; row < 10; ++row) {
      matrix_[row] = 0xFF;
      for (int bit = 0; bit < 8; ++bit) {
        if (kMatrix[row][bit][0] != 0 && input.pressed(keys_[row][bit])) {
          matrix_[row] &= static_cast<std::uint8_t>(~(1 << bit));
        }
      }
    }
    for (int player = 0; player < 2; ++player) {
      joystick_[player] = 0x3F;
      for (int bit = 0; bit < 6; ++bit) {
        if (input.pressed(sticks_[player][bit])) {
          joystick_[player] &= static_cast<std::uint8_t>(~(1 << bit));
        }
      }
    }
    for (std::size_t index = 0; index < tape_buttons_.size(); ++index) {
      const bool down = input.pressed(tape_buttons_[index]);
      if (down && tape_held_[index] == 0) {
        tape_button(static_cast<int>(index));
      }
      tape_held_[index] = down;
    }
    polled_ = false;
    start_ = now();
    for (line_ = 0; line_ < kLines; ++line_) {
      if (native() && line_ == kHeight && ports_[kVrtc] != 0) {
        vertical_ = true;
      }
      fraction_ += static_cast<std::int64_t>(clock_) * kLineTicks;
      const int cycles = static_cast<int>(fraction_ / kCrystal);
      fraction_ %= kCrystal;
      // MAME video_sync_cb uses the active area as the BUSREQ window.
      // The SR disables this in native mode. Edges are still provisional.
      const bool wide = mk2_ && (ports_[kVideo] & 10) != 2;
      const int first = wide ? 0 : cycles * 32 / 456;
      const int last = cycles * (wide ? 320 : 288) / 456;
      const bool active = !native() && line_ >= (wide ? 0 : 24) && line_ < (wide ? 240 : 216);
      for (column_ = 0; column_ < cycles; ++column_) {
        if ((system_ & 1) == 0 && (ports_[kMask] & 4) == 0 &&
            ++timer_ >= clock_ * (ports_[kDivider] + 1) / (native() ? 62400 : 1950)) {
          timer_ = 0;
          timer_pending_ = true;
        }
        if (internal_) {
          internal_disk_.clock();
        } else if (disk_present_) {
          disk_phase_ += kClock;
          while (disk_phase_ >= clock_) {
            disk_phase_ -= clock_;
            unit_.clock();
          }
        }
        // The keyboard crystal stays at 7.9872 MHz on the SR.
        sub_phase_ += 2 * kClock;
        if (sub_phase_ >= 15 * clock_) {
          // 6601SR keyboard ROM 0782 sends three type bits then eight data bits.
          const bool sends = keyboard_.pc() == kEncoder && keyboard_.reg(7) != 2;
          if (sends && !can_send()) {
            sub_phase_ -= 15 * clock_;
          } else {
            if (sends) {
              receive_key(keyboard_.reg(7), keyboard_.reg(6));
            }
            sub_phase_ -= 15 * clock_ * keyboard_.step();
          }
        }
        if (joy_delay_ > 0 && can_send() && --joy_delay_ == 0) {
          // BASIC 106D waits for FECA, written by the vector 16h handler.
          vector_ = kStickVector;
          ppi_.strobe_input((~matrix_[5] & 0x80) | (~matrix_[8] & 0x3E) | ((~matrix_[0] & 4) >> 2));
        }
        if (calendar_delay_ > 0 && can_send() && --calendar_delay_ == 0) {
          vector_ = kCalendarVector;
          calendar_left_ = kCalendarBytes;
          send_calendar_byte();
        }
        if (cassette_.motor()) {
          const bool busy = cassette_.busy();
          cassette_.advance(now());
          if (busy && !cassette_.busy()) {
            ppi_.ack_output();
          }
          if (cassette_.ready() && can_send()) {
            constexpr int kTapeVector = 8;
            vector_ = kTapeVector;
            ppi_.strobe_input(cassette_.receive());
          }
        }
        cpu_.FlagI = vector_ != 0 || timer_pending_ || voice_pending_ || vertical_;
        const bool bus_request = active && column_ >= first && column_ < last && (ppi_.port_c_latch() & 2) != 0;
        if (bus_request) {
          ++cpu_.TotalExecutedCycles;
        } else if (wait_ > 0) {
          --wait_;
          ++cpu_.TotalExecutedCycles;
        } else {
          cpu_.ExecuteOne();
        }
      }
      scanline(flags.render_video);
      if (mk2_) {
        run_speech();
      }
    }
    monitor_.end_frame();
    const auto cycles = static_cast<std::uint32_t>(now() - start_);
    if (opn_) {
      const int ticks = sound_time();
      opn_->run_to(ticks, synth_);
      opn_->end_frame();
      speech_.end_frame(ticks, synth_);
      sound_phase_ = (sound_phase_ + static_cast<std::int64_t>(cycles) * kOpnClock) % clock_;
      audio_ = synth_.end_frame(ticks);
    } else {
      psg_.end_frame(synth_, cycles);
      if (mk2_) {
        speech_.end_frame(static_cast<int>(cycles), synth_);
      }
      audio_ = synth_.end_frame(cycles);
    }
    if (internal_ && sr_) {
      calendar_.advance(static_cast<int>(cycles), clock_);
    }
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

  std::int64_t now() const { return cpu_.TotalExecutedCycles; }
  std::uint8_t acknowledge() {
    if (vector_ != 0) {
      const auto result = vector_;
      vector_ = 0;
      return static_cast<std::uint8_t>(result);
    }
    if (timer_pending_) {
      timer_pending_ = false;
      return ports_[kTimer];
    }
    if (voice_pending_) {
      voice_pending_ = false;
      constexpr std::uint8_t kFixedVoiceVector = 0x20;
      return (ports_[kNativeVectors] & kVoiceInterrupt) != 0 ? ports_[kVoiceVector] : kFixedVoiceVector;
    }
    vertical_ = false;
    return ports_[kVrtc];
  }

  // The speech chip up to now. On the SR in its own mode it interrupts for each byte it wants.
  void run_speech() {
    speech_.run_to(opn_ ? sound_time() : static_cast<int>(now() - start_), synth_);
    if (speech_.take_request() && native() && (ports_[kNativeMask] & kVoiceInterrupt) == 0) {
      voice_pending_ = true;
    }
  }

  // The sub-CPU has one byte at a time for the Z80, and waits until the last has been read. An interrupt that has been
  // taken is not enough: its routine (BASIC's 0E78) reads the byte some 20 instructions later, and waits for one that
  // is overwritten until then.
  bool can_send() const { return vector_ == 0 && !ppi_.input_full() && calendar_left_ == 0; }

  // The calendar's month and weekday, day, hour, minute and second, in that order.
  void send_calendar_byte() {
    --calendar_left_;
    ppi_.strobe_input(static_cast<int>((calendar_.calendar() >> (calendar_left_ * 8)) & 0xFF));
  }

  void receive_key(int type, std::uint8_t code) {
    // The edit row uses the separate table at 05E0. FE and FB are
    // lock requests, not printable characters. Type 2 is cursor state.
    constexpr int kKana = 0xFE, kCaps = 0xFB;
    if (type == 1 && code == kKana) {
      kana_ = !kana_;
      return;
    }
    if (type == 1 && code == kCaps) {
      caps_ = !caps_;
      return;
    }
    // RAM 63h is the matrix position assembled at 04A4. The detachable
    // keyboard sends ASCII. Apply the receiver's kana table to printable keys.
    constexpr std::uint8_t kKanaCodes[2][10][8] = {
        {
            {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
            {0xE7, 0xE0, 0xE1, 0xE2, 0xE9, 0xE6, 0xF5, 0xE8},
            {0xEC, 0xE3, 0xE4, 0x9B, 0xF8, 0xF7, 0xF6, 0xF9},
            {0x91, 0x92, 0x9C, 0x9F, 0xFA, 0x9E, 0x70, 0xF2},
            {0x93, 0x9D, 0xEA, 0xEB, 0x99, 0xDE, 0x71, 0xFB},
            {0x94, 0x96, 0x97, 0x9A, 0xF1, 0xDF, 0x72, 0x20},
            {0x95, 0xFD, 0x98, 0xF0, 0xEE, 0xED, 0x73, 0xFC},
            {0xF4, 0xE5, 0xEF, 0xF3, 0x00, 0xB0, 0x74, 0x00},
            {0x0D, 0x7A, 0x1E, 0x1F, 0x1C, 0x1D, 0x09, 0x1B},
            {0x00, 0x00, 0x08, 0x00, 0x0B, 0x00, 0x00, 0x00},
        },
        {
            {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
            {0xE7, 0xE0, 0xE1, 0x8F, 0xE9, 0xE6, 0x8D, 0xA4},
            {0xEC, 0xE3, 0xE4, 0x9B, 0xF8, 0xF7, 0x8E, 0xA1},
            {0x87, 0x88, 0x9C, 0x9F, 0xFA, 0x9E, 0x75, 0xA5},
            {0x89, 0x9D, 0xEA, 0xEB, 0x99, 0xDE, 0x76, 0xFB},
            {0x8A, 0x96, 0x97, 0x9A, 0xA3, 0xA2, 0x77, 0x20},
            {0x95, 0xFD, 0x98, 0xF0, 0xEE, 0xED, 0x78, 0x86},
            {0x8C, 0xE5, 0xEF, 0xF3, 0x00, 0xB0, 0x79, 0x00},
            {0x0D, 0x7A, 0x1E, 0x1F, 0x1C, 0x1D, 0x09, 0x1B},
            {0x00, 0x00, 0x08, 0x00, 0x0C, 0x00, 0x00, 0x00},
        },
    };
    if (kana_ && type == 0 && code >= 0x20 && code < 0x7F) {
      const auto position = keyboard_.ram()[0x63];
      const int row = position >> 4;
      const int column = position & 15;
      if (row >= 1 && row <= 7 && column < 8) {
        code = kKanaCodes[(matrix_[0] & 4) == 0 ? 1 : 0][row][column];
      }
    } else if (type == 0 && caps_ && ((code >= 'A' && code <= 'Z') || (code >= 'a' && code <= 'z'))) {
      code ^= 0x20;
    }
    vector_ = type == 0 ? kKeyVector : kFunctionVector;
    ppi_.strobe_input(code);
  }

  struct KeyboardLink {
    Pc6001* machine_;
    bool irq() const { return false; }
    bool t0() const { return true; }
    bool t1() const { return false; }
    void port_out(int, std::uint8_t) {}
    void bus_out(std::uint8_t) {}
    std::uint8_t port_in(int) const { return 0xFF; }
    std::uint8_t bus_in() const {
      machine_->polled_ = true;
      const auto& chip = machine_->keyboard_;
      // Row strobes from the table at 007D, read by INS A,BUS at 0072.
      for (int row = 0; row < 10; ++row) {
        const int offset = 0x7D + row * 2;
        const auto port = machine_->keyboard_rom_[offset + 1] == 0 ? chip.p2() : chip.p1();
        if (port == machine_->keyboard_rom_[offset]) {
          return machine_->matrix_[row];
        }
      }
      return 0xFF;
    }
  };

  int ppi_port_a_input() const { return 0xFF; }
  int ppi_port_b_input() const { return 0xFF; }
  int ppi_port_c_pins() const { return 0xFF; }
  void ppi_port_c_output(int, bool, bool) {}
  // MAME pc6001_kbd.cpp joy_cmd_w delays the cursor report by about 3.33 ms.
  void ppi_port_a_output(int command) {
    if (internal_ && sr_) {
      if (calendar_set_ > 0) {
        --calendar_set_;
        calendar_.set_calendar(((calendar_.calendar() << 8) | static_cast<std::uint64_t>(command & 0xFF)) &
                               0xFFFFFFFFFF);
        return;
      }
      if (command == kSetCalendar) {
        calendar_set_ = kCalendarBytes;
        return;
      }
      if (command == kReadCalendar) {
        calendar_delay_ = kClock / 300;
        return;
      }
    }
    // The ROM selects PLAY at 1A67 before turning the motor on at 1A6A.
    if (command == kReadStick && !cassette_.motor()) {
      joy_delay_ = kClock / 300;
    } else {
      cassette_.command(command);
    }
  }

  std::uint8_t cartridge(int offset) const {
    const auto* cart = carts_.current_entry();
    return cart ? cart->value[offset % cart->value.size()] : 0xFF;
  }

  // F0/F1 select two 8 KB sources per quadrant (MAME mk2_tv_map and mk2_bank_map).
  std::uint8_t bank_read(std::uint16_t address) const {
    enum Source { Open, BasicLow, BasicHigh, OptionLow, OptionHigh, CartLow, CartHigh, Ram };
    constexpr Source kSources[16][2] = {{Open, Open},
                                        {BasicLow, BasicHigh},
                                        {OptionLow, OptionHigh},
                                        {CartHigh, CartHigh},
                                        {CartLow, CartLow},
                                        {OptionLow, BasicHigh},
                                        {BasicLow, OptionHigh},
                                        {CartLow, CartHigh},
                                        {CartHigh, CartLow},
                                        {CartHigh, BasicHigh},
                                        {BasicLow, CartHigh},
                                        {CartLow, OptionHigh},
                                        {OptionLow, CartLow},
                                        {Ram, Ram},
                                        {Open, Open},
                                        {Open, Open}};
    const int offset = address & 0x1FFF;
    if (address >= kCharacters && address < kExpansion && (ppi_.port_c_latch() & 4) == 0) {
      return characters_[offset + ((ports_[kVideo] & 2) == 0 ? 8192 : 0)];
    }
    const int quadrant = address >> 14;
    const int bank = (ports_[kReadLow + quadrant / 2] >> ((quadrant & 1) * 4)) & 15;
    const auto source = kSources[bank][(address >> 13) & 1];
    switch (source) {
    case BasicLow:
    case BasicHigh:
      return basic_[(address & 0x3FFF) + ((quadrant & 1) != 0 ? kCart : 0)];
    case CartLow:
    case CartHigh:
      return cartridge(offset + (source == CartHigh ? 8192 : 0));
    case OptionLow:
    case OptionHigh: {
      const int index = offset + (source == OptionHigh ? 8192 : 0);
      if ((ports_[kOption] & 1) != 0) {
        return kanji_[index + ((ports_[kOption] & 2) != 0 ? kCart : 0)];
      }
      return quadrant == 0 ? characters_[index] : voice_[index];
    }
    case Ram:
      return ram_[address];
    default:
      return 0xFF;
    }
  }

  // SR banks select an 8 KB slice of a 20-bit address space.
  int sr_address(int address, bool writing) const {
    const int page = ports_[kBank + (writing ? 8 : 0) + (address >> 13)];
    return (page << 12) | (address & 0x1FFF);
  }
  int bitmap_address(int offset) const { return ((ports_[kBitmapX] * 16 + ports_[kBitmapY]) * 320 + offset) & 0xFFFF; }
  std::uint8_t peek_bus(std::uint16_t address) const {
    if (native()) {
      const int physical = sr_address(address, false);
      const int offset = physical & 0xFFFF;
      switch (physical >> 16) {
      case 0:
        return (ports_[kMode] & 8) == 0 && offset < 8192 ? bitmap_[bitmap_address(offset)] : ram_[offset];
      case 0xB:
        return offset >= kCart && offset < kExpansion ? cartridge(offset - kCart) : 0xFF;
      case 0xD:
        return offset < kCart ? sr_font_[offset] : 0xFF;
      case 0xE:
        return system2_[offset];
      case 0xF:
        return system1_[offset];
      default:
        return 0xFF;
      }
    }
    if (mk2_) {
      return bank_read(address);
    }
    if (address < kCart) {
      return basic_[address];
    }
    if (address < kExpansion) {
      if (address >= kCharacters && (ppi_.port_c_latch() & 4) == 0) {
        return characters_[address & 0xFFF];
      }
      return cartridge(address - kCart);
    }
    return expanded_ || address >= kRam ? ram_[address] : 0xFF;
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (native()) {
      const int physical = sr_address(address, true);
      if ((ports_[kMode] & 8) == 0 && physical < 8192) {
        bitmap_[bitmap_address(physical)] = value;
      } else if (physical < 65536) {
        ram_[physical] = value;
      }
      return;
    }
    if (mk2_ ? (ports_[kWrite] & (1 << ((address >> 14) * 2))) != 0 : address >= (expanded_ ? kExpansion : kRam)) {
      ram_[address] = value;
    }
  }
  [[nodiscard]] bool internal_selected() const { return internal_ && (ports_[kDriveSelect] & 4) == 0; }
  std::uint8_t in(int port) {
    const auto full_port = static_cast<std::uint16_t>(port);
    port &= 0xFF;
    if (internal_ && pc6001::InternalDisk::owns(port)) {
      return internal_selected() ? internal_disk_.read(full_port) : 0xFF;
    }
    if (internal_ && port == kRevision) {
      // Bit 0 is the disk controller's interrupt. Bit 1 tells the SR's ROM that this is a PC-6601SR.
      const int interrupt = (ports_[kInterruptGate] & 1) == 0 && internal_disk_.interrupt() ? 1 : 0;
      return static_cast<std::uint8_t>((sr_ ? 0x02 : 0x0E) | interrupt);
    }
    if (disk_present_ && (port & 0xF8) == kDisk && (ports_[kDriveSelect] & 4) != 0) {
      return unit_.read(port & 3);
    }
    if (sr_ && port == kRevision) {
      return 0;
    }
    if (sr_ &&
        ((port & 0xF0) == kBank || (port >= kVectors && port < kColour) || (port >= kScrollX && port <= kScrollY))) {
      return ports_[port];
    }
    if (mk2_ && port >= kReadLow && port <= kWrite) {
      return ports_[port];
    }
    // The BIOS changes a bit of the interrupt mask by reading it, and puts it back (system ROM 1, 9C5A and 9CD6).
    if (sr_ && (port == kNativeMask || port == kNativeVectors)) {
      return ports_[port];
    }
    if (mk2_ && (port & 0xF0) == kSpeech) {
      run_speech();
      return speech_.read(port);
    }
    if ((port & 0xF0) == kPpi) {
      // CSAVE at 1AF3 reads the write-only control address and waits
      // for bits 3 and 7. An undriven bus reads high.
      if ((port & 3) == 3) {
        return 0xFF;
      }
      const int value = ppi_.read(port);
      if ((port & 3) == 0 && calendar_left_ > 0) {
        send_calendar_byte();
      }
      // PC3 INTR accompanies either completed mode 2 transfer (MAME pc6001.cpp).
      return static_cast<std::uint8_t>(value | ((port & 3) == 2 && (value & 0xA0) != 0 ? 8 : 0));
    }
    if ((port & 0xF0) == kSound) {
      ++wait_;
      if (opn_) {
        opn_->run_to(sound_time(), synth_);
        const auto pins = static_cast<std::uint8_t>(joystick_[(mux_ & 0x40) != 0 ? 0 : 1] |
                                                    (line_ >= kHeight ? 0x80 : 0) | (column_ >= 160 ? 0x40 : 0));
        opn_->inputs(pins, mux_);
        return opn_->read((port & 3) == 2 ? 1 : 0);
      }
      if ((port & 3) == 2) {
        if (psg_.selected_register() == 14) {
          polled_ = true;
          return static_cast<std::uint8_t>(joystick_[(mux_ & 0x40) != 0 ? 0 : 1] | (line_ >= kHeight ? 0x80 : 0) |
                                           (column_ >= 180 ? 0x40 : 0));
        }
        return static_cast<std::uint8_t>(psg_.read());
      }
    }
    return 0xFF;
  }
  int sound_time() const { return static_cast<int>(((now() - start_) * kOpnClock + sound_phase_) / clock_); }
  static std::uint8_t rotate_colour(int value) {
    return static_cast<std::uint8_t>((value & 8) | ((value & 1) << 2) | ((value & 6) >> 1));
  }
  void out(int port, std::uint8_t value) {
    const auto full_port = static_cast<std::uint16_t>(port);
    port &= 0xFF;
    if (internal_ && (port & 0xF8) == kSystem && port != kSystem) {
      ports_[port] = value; // B1 selects these drives or an external unit, B3 gates the controller's interrupt
      return;
    }
    if (internal_ && pc6001::InternalDisk::owns(port)) {
      if (internal_selected()) {
        internal_disk_.write(full_port, value);
      }
      return;
    }
    // B1 bit 2 selects the external PPI (MAME pc6601_fdc_io).
    if (sr_ && (port & 0xFB) == kDriveSelect) {
      ports_[kDriveSelect] = value;
      return;
    }
    if (disk_present_ && (port & 0xF8) == kDisk && (ports_[kDriveSelect] & 4) != 0) {
      unit_.write(port & 3, value);
      return;
    }
    if (sr_ && (port & 0xF0) == kBank) {
      ports_[port] = value & 0xFE;
      return;
    }
    if (sr_ && port >= kClut && port < kClut + 4) {
      clut_[rotate_colour(15 - (port - kClut))] = rotate_colour(15 - (value & 15));
      return;
    }
    if (sr_ && port >= kVectors && port < kColour) {
      ports_[port] = value;
      return;
    }
    if (mk2_ && port >= kColour) {
      ports_[port] = value;
      if ((port & 0xF0) == kSpeech) {
        run_speech();
        speech_.write(port, value);
        run_speech();
      }
      return;
    }
    switch (port & 0xF0) {
    case kPpi:
      ppi_.write(port, value);
      if ((port & 3) == 0 && !cassette_.busy()) {
        ppi_.ack_output();
      }
      break;
    case kSound:
      ++wait_;
      if (opn_) {
        opn_->run_to(sound_time(), synth_);
        if ((port & 3) == 0) {
          sound_register_ = value;
        } else if (sound_register_ == 15) {
          mux_ = value;
        }
        opn_->write(port & 1, value);
        break;
      }
      if ((port & 3) == 0) {
        psg_.select_register(value & 15);
      } else if ((port & 3) == 1) {
        psg_.update(synth_, static_cast<int>(now() - start_));
        if (psg_.selected_register() == 15) {
          mux_ = value;
        }
        psg_.write(value);
      }
      break;
    case kSystem:
      cassette_.motor((value & 8) != 0, now());
      system_ = value;
      break;
    }
  }

  void scanline(bool render) {
    constexpr int kDots = devices::vdg::kLineDuration;
    constexpr int kSyncStart = kDots - 76, kSyncEnd = kDots - 12;
    const int y = line_ - (kLines - kHeight) / 2;
    const bool visible = render && y >= 0 && y < kHeight;
    if (visible) {
      draw_line(y);
    }
    const int scale = sr_ ? 1 : 2;
    const int left = (kDots - width() * scale) / 2;
    std::array<std::uint32_t, kDots> dots;
    dots.fill(0xFF000000);
    if (visible) {
      for (int x = 0; x < width() * scale; ++x) {
        dots[left + x] = pixels_[x / scale];
      }
    }
    monitor_.video_line(dots.data(), kDots, kSyncStart, kSyncEnd, line_ < 3, render);
  }

  // MAME pc6001_v.cpp mk2 screen_update: two planes, with the
  // low and high bits of each 160-column pixel going to different guns.
  void draw_mk2(int line, int base) {
    constexpr std::uint32_t kColours[] = {0xFF000000, 0xFFFFAF00, 0xFF00FFAF, 0xFFAFFF00, 0xFFAF00FF, 0xFFFF00AF,
                                          0xFF00AFFF, 0xFFAFAFAF, 0xFF000000, 0xFFFF0000, 0xFF00FF00, 0xFFFFFF00,
                                          0xFF0000FF, 0xFFFF00FF, 0xFF00FFFF, 0xFFFFFFFF};
    auto* output = pixels_.data();
    std::fill_n(output, width(), kColours[0]);
    const int y = line - 20;
    if (y < 0 || y >= 200) {
      return;
    }
    if (native()) {
      // C8 selects 8 or 10 raster rows per character. Character and
      // attribute alternate in SR text RAM (MAME pc6001_v.cpp).
      const int height = (ports_[kMode] & 4) != 0 ? 10 : 8;
      const int columns = (ports_[kVideo] & 2) != 0 ? 40 : 80;
      for (int x = 0; x < 640; ++x) {
        int colour;
        if ((ports_[kMode] & 8) != 0) {
          const int source = x * columns / 80;
          const int cell = (ports_[kPage] & 15) * 4096 + (y / height * columns + source / 8) * 2;
          const int attribute = ram_[cell + 1];
          const int code = ram_[cell] + ((attribute & 0x80) << 1);
          const int glyph = sr_font_[(code * 16 + y % height) | (height == 8 ? 0x1000 : 0x2000)];
          const bool ink = (glyph & (128 >> (source & 7))) != 0;
          colour = clut_[ink ? attribute & 15 : (attribute >> 4) | 8];
        } else {
          const int scroll = ports_[kScrollX] + 256 * ports_[kScrollX + 1];
          const int row = ((y + ports_[kScrollY]) % 204) * 320;
          if ((ports_[kVideo] & 12) == 0) {
            // N66SR 0ACA selects 640 pixels. The plot routine at 116D
            // addresses four nibbles per eight pixels, left half at +1.
            const int source = (x + scroll) % 640;
            const int offset = row + source / 8 * 4 + ((source & 4) == 0 ? 1 : 0);
            const int shift = 3 - (source & 3); // mask table at 11F6
            const int low = (bitmap_[offset] >> shift) & 1;
            const int high = (bitmap_[offset + 2] >> shift) & 1;
            // Palette numbers 1..4 map to ports 43..40 (ROM 141B).
            colour = clut_[rotate_colour(12 + low + 2 * high)];
          } else {
            colour = rotate_colour(bitmap_[row + (x / 2 + scroll) % 320]);
          }
        }
        output[64 + x] = kColours[colour];
      }
      return;
    }
    const int bank = ports_[kColour];
    for (int x = 0; x < 320; ++x) {
      const int offset = base + y * 40 + x / 8;
      const int low = ram_[offset & 0xFFFF];
      const int high = ram_[(offset + 8192) & 0xFFFF];
      int colour;
      if ((ports_[kVideo] & 8) != 0) { // 160 x 200
        const int shift = 6 - (x & 6);
        const int first = (low >> shift) & 3;
        const int second = (high >> shift) & 3;
        colour = (first >> 1) | ((first & 1) << 2) | ((second & 1) << 1) | ((second & 2) << 2);
      } else if ((ports_[kVideo] & 6) == 0) { // 320 x 200
        const int shift = 7 - (x & 7);
        colour = ((high >> shift) & 1) | (((low >> shift) & 1) << 2) | ((bank & 1) << 1) | ((bank & 2) << 2);
      } else { // 40 x 20
        const int cell = base + y / 10 * 40 + x / 8;
        const int attribute = ram_[cell];
        const int code = ram_[cell + 0x400] + ((attribute & 0x80) << 1);
        const int glyph = characters_[8192 + code * 16 + y % 10];
        colour = (glyph & (128 >> (x & 7))) != 0 ? attribute & 15 : ((attribute >> 4) & 7) | ((bank & 2) << 2);
      }
      const int scale = sr_ ? 2 : 1;
      std::fill_n(output + (32 + x) * scale, scale, kColours[colour]);
    }
  }

  // The M5C6847P reads separate attributes per cell. GM2..0 run in reverse
  // order on the attribute bus (MAME pc6001_screen_draw).
  void draw_line(int line) {
    constexpr std::uint32_t kPalette[] = {0xFF07FF00, 0xFFFFFF00, 0xFF3B08FF, 0xFFCC003B, 0xFFFFFFFF, 0xFF07E399,
                                          0xFFFF1CFF, 0xFFFF8100, 0xFF000000, 0xFF007C00, 0xFF910000};
    constexpr int kBlack = 8, kData = 0x200;
    constexpr int kRepeat[] = {3, 3, 3, 2, 2, 1, 1, 1};
    constexpr int kPages[] = {0x8000, 0xC000, 0xC000, 0xE000, 0x0000, 0x8000, 0x4000, 0xA000};
    const int base = mk2_ ? kPages[(system_ & 6) | ((ports_[kVideo] >> 1) & 1)]
                          : kRam ^ (((system_ >> 1) & (expanded_ ? 3 : 1)) << 13);
    if (native() || (mk2_ && (ports_[kVideo] & 10) != 2)) {
      draw_mk2(line, base);
      return;
    }
    const auto* page = ram_.data() + base;
    auto* output = pixels_.data();
    const int border = (page[0] & 0x80) != 0 ? (page[0] & 2) * 2 : kBlack;
    std::fill_n(output, width(), kPalette[border]);
    const int y = line - 24;
    if (y < 0 || y >= 192) {
      return;
    }
    for (int x = 0; x < 256; ++x) {
      const int cell = y / 12 * 32 + x / 8;
      const int attribute = page[cell];
      const int bank = (attribute & 2) * 2;
      const int code = page[kData + cell];
      int colour = kBlack;
      if ((attribute & 0x80) != 0) { // A/G
        const int mode = (attribute & 4) | ((attribute & 8) >> 2) | ((attribute & 16) >> 4);
        const bool mono = (mode & 1) != 0;
        const int scale = (mono ? mode != 7 : mode == 0) ? 2 : 1;
        const int source = x / scale;
        const int data = page[kData + y / kRepeat[mode] * (32 / scale) + source / 8];
        if (mono) {
          colour = (data & (128 >> (source & 7))) != 0 ? bank : kBlack;
        } else {
          colour = bank + ((data >> (6 - (source & 6))) & 3);
        }
      } else if ((attribute & 0x40) != 0) { // A/S
        const bool four = (attribute & 16) != 0;
        const int bit = (11 - y % 12) / (four ? 6 : 4) * 2 + (7 - x % 8) / 4;
        if ((code & (1 << bit)) != 0) {
          colour = four ? (code >> 4) & 7 : bank + (code >> 6);
        }
      } else {
        const int glyph = characters_[code * 16 + y % 12];
        const bool ink = ((glyph >> (7 - x % 8)) & 1) != (attribute & 1);
        colour = bank == 0 ? (ink ? 0 : 9) : (ink ? 7 : 10);
      }
      const int scale = sr_ ? 2 : 1;
      std::fill_n(output + (width() - 256 * scale) / 2 + x * scale, scale, kPalette[colour]);
    }
  }

  void sync_state(StateArchive& archive) override {
    archive.section("pc6001", 2, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("caps", caps_);
      archive.sync("kana", kana_);
      archive.sync("system", system_);
      archive.sync("mux", mux_);
      archive.sync("fraction", fraction_);
      archive.sync("sub_phase", sub_phase_);
      archive.sync("joy_delay", joy_delay_);
      archive.sync("timer", timer_);
      archive.sync("timer_pending", timer_pending_);
      archive.sync("vector", vector_);
      archive.sync("wait", wait_);
      archive.sync("frame", counters_.frame);
      archive.sync("lag_count", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      archive.sync_array("tape_held", std::span(tape_held_));
      const auto previous = tapes_.current();
      tapes_.sync_state(archive, "pc6001/tape");
      if (archive.is_reading() && previous != tapes_.current()) {
        load_tape();
      }
      deck_.sync_state(archive);
      cassette_.sync_state(archive);
      carts_.sync_state(archive, "pc6001/cart");
      cpu_.sync_state(archive);
      keyboard_.sync_state(archive);
      if (archive.is_reading()) {
        sub_ram_.rebind(keyboard_.ram());
      }
      archive.sync_array("ports", std::span(ports_));
      monitor_.sync_state(archive);
      speech_.sync_state(archive);
      ppi_.sync_state(archive);
      if (opn_) {
        archive.sync_array("bitmap", std::span(bitmap_));
        archive.sync_array("clut", std::span(clut_));
        archive.sync("vertical", vertical_);
        archive.sync("sound_phase", sound_phase_);
        archive.sync("sound_register", sound_register_);
        opn_->sync_state(archive);
      } else {
        psg_.sync_state(archive);
      }
      archive.sync("disk_phase", disk_phase_);
      unit_.sync_state(archive);
      for (std::size_t d = 0; d < disks_.size(); ++d) {
        disks_[d].sync_state(archive, "pc6001/disk" + std::to_string(d));
        if (archive.is_reading() && disks_[d].current() != in_drive_[d]) {
          load_drive(static_cast<int>(d));
        }
      }
      for (auto& queue : disks_) {
        for (auto& entry : queue.entries()) {
          entry.value->sync_writes(archive);
        }
      }
      synth_.sync_state(archive);
      if (internal_) {
        internal_disk_.sync_state(archive);
        calendar_.sync_state(archive);
        archive.sync("calendar_delay", calendar_delay_);
        archive.sync("calendar_left", calendar_left_);
        archive.sync("calendar_set", calendar_set_);
      }
      if (sr_ && !(archive.is_reading() && archive.section_version() < 2)) {
        archive.sync("voice_pending", voice_pending_);
      }
    });
  }

  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::DriveActivity:
      return disk_present_ ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo:
      return disk_present_ ? static_cast<DiskInfo*>(this) : nullptr;
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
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
  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& cpu = cpu_;
    using C = Cpu;
    auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return cpu.reg16(lo, hi); };
    return {{"8049 PC", keyboard_.pc(), 12},
            {"8049 P1", keyboard_.p1(), 8},
            {"8049 P2", keyboard_.p2(), 8},
            {"8049 T", keyboard_.timer(), 8},
            {"8049 R0", keyboard_.reg(0), 8},
            {"8049 R1", keyboard_.reg(1), 8},
            {"8049 R2", keyboard_.reg(2), 8},
            {"8049 R3", keyboard_.reg(3), 8},
            {"8049 R4", keyboard_.reg(4), 8},
            {"8049 R5", keyboard_.reg(5), 8},
            {"8049 R6", keyboard_.reg(6), 8},
            {"8049 R7", keyboard_.reg(7), 8},
            {"8049 A", keyboard_.a(), 8},
            {"8049 PSW", keyboard_.psw(), 8},
            {"A", cpu.Regs[C::A], 8},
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
            {"IFF2", cpu.IFF2() ? 1u : 0u, 1}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& cpu = cpu_;
    using C = Cpu;
    const auto v16 = static_cast<std::uint16_t>(value);
    if (name == "8049 PC") {
      keyboard_.set_pc(v16);
      return true;
    }
    if (name == "8049 A") {
      keyboard_.set_a(static_cast<std::uint8_t>(value));
      return true;
    }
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
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }

  [[nodiscard]] std::string cpu_name() const override { return "Z80"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    constexpr int kKeyboardBase = 0x10000;
    if (address >= kKeyboardBase && address < kKeyboardBase + keyboard_rom_.size()) {
      const auto pc = static_cast<std::uint16_t>(address - kKeyboardBase);
      return devices::disassemble_mcs48(pc, keyboard_rom_[pc], keyboard_rom_[(pc + 1) & 0x7FF]);
    }
    auto instruction = devices::disassemble_z80(static_cast<std::uint16_t>(address), peek());
    return {std::move(instruction.text), instruction.length};
  }
  [[nodiscard]] std::string trace_header() const override { return devices::kZ80TraceHeader; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    trace_sink_ = std::move(sink);
    hook_cpu();
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_hook_ = std::move(hook);
    hook_cpu();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    hook_cpu();
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_write_hook_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_access_hook_ = std::move(hook);
    return true;
  }
  void hook_cpu() {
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
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [this](std::uint16_t address) { return peek_bus(address); };
  }

  struct Bus final : MemoryDomain {
    Pc6001* machine_ = nullptr;
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return 65536; }
    std::uint8_t peek(std::uint64_t address) const override {
      return machine_->peek_bus(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_->write(static_cast<std::uint16_t>(address), value);
    }
  };
  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }

  bool kana_ = false, caps_ = false;
  bool expanded_;
  bool internal_; // a PC-6601 or PC-6601SR, with drives of its own
  bool sr_;
  int clock_;
  bool mk2_ = false, vertical_ = false;
  std::optional<devices::YmOpn> opn_;
  std::int64_t sound_phase_ = 0;
  std::uint8_t sound_register_ = 0;
  std::array<std::uint8_t, 65536> system1_{}, system2_{}, bitmap_{};
  std::array<std::uint8_t, 16384> sr_font_{};
  std::array<std::uint8_t, 16> clut_{};
  devices::CrtMonitor monitor_;
  devices::Upd7752 speech_;
  bool voice_pending_ = false;
  pc6001::InternalDisk internal_disk_;
  devices::Upd1990a calendar_;
  int calendar_delay_ = 0; // T-states until the sub-CPU answers
  int calendar_left_ = 0;  // bytes of its answer still to send
  int calendar_set_ = 0;   // bytes of a new date still to come
  std::array<std::uint8_t, 256> ports_{};
  std::array<std::uint8_t, 32768> kanji_{};
  std::array<std::uint8_t, 16384> voice_{};
  Cpu cpu_{Link{this}};
  std::array<std::uint8_t, 65536> ram_{};
  std::array<std::uint8_t, 32768> basic_{};
  std::array<std::uint8_t, 16384> characters_{};
  std::array<std::uint8_t, 2048> keyboard_rom_{};
  devices::Mcs48<KeyboardLink> keyboard_{KeyboardLink{this}, keyboard_rom_, 128};
  devices::Ppi8255<Pc6001> ppi_{*this};
  devices::Ay3891x psg_;
  devices::StereoSynth synth_;
  ControllerDefinition controller_{"NEC PC-6001"};
  FrameCounters counters_{};
  std::span<const std::int16_t> audio_;
  std::array<std::uint32_t, 768> pixels_{};
  std::array<std::uint8_t, 10> matrix_{};
  std::array<std::uint8_t, 2> joystick_{};
  std::size_t keys_[10][8]{}, sticks_[2][6]{};
  std::size_t reset_button_ = 0, power_button_ = 0;
  std::int64_t start_ = 0, fraction_ = 0;
  int joy_delay_ = 0;
  int line_ = 0, column_ = 0, sub_phase_ = 0, wait_ = 0, timer_ = 0, vector_ = 0;
  std::uint8_t system_ = 1, mux_ = 0;
  bool polled_ = false, timer_pending_ = false;
  int disk_phase_ = 0;
  bool disk_present_ = false;
  devices::Pc80s31 unit_;
  std::array<std::size_t, 2> disk_slot_{2, 3};
  std::size_t drive_count_ = 2;
  std::array<MediaQueue<std::shared_ptr<devices::Pc80s31::Disk>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_{};
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};
  bool short_leader_ = true;
  TapeLink tape_link_;
  devices::TapeDeck deck_{tape_link_, clock_ / 3'500'000.0};
  pc6001::Cassette cassette_{deck_, clock_};
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::vector<std::size_t> tape_buttons_;
  std::array<std::uint8_t, 6> tape_held_{};
  MediaQueue<std::vector<std::uint8_t>> carts_;
  std::vector<MediaSlot> slots_{{"cartridge", "Cartridge", {"rom", "bin"}},
                                {"tape", "Cassette", {"p6", "cas", "p6t", "wav", "csw"}}};
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;
  Bus bus_;
  ByteSpanDomain ram_domain_{"RAM", ram_};

  ByteSpanDomain basic_domain_{"N60-BASIC", basic_, false};
  ByteSpanDomain keyboard_domain_{"8049 ROM", keyboard_rom_, false};
  ByteSpanDomain port_domain_{"I/O latches", ports_, false};
  ByteSpanDomain sub_ram_{"8049 RAM", keyboard_.ram()};
  std::array<MemoryDomain*, 6> domains_{&ram_domain_,      &bus_,         &basic_domain_,
                                        &keyboard_domain_, &port_domain_, &sub_ram_};
};

void Link::OnExecFetch(std::uint16_t) {}
std::uint8_t Link::FetchDB() { return machine_->acknowledge(); }

std::uint8_t Link::FetchMemory(std::uint16_t address) {
  machine_->wait_ += address < kExpansion ? 1 : 0;
  return machine_->peek_bus(address);
}

std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (machine_->ram_access_hook_) {
    machine_->ram_access_hook_(address, false);
  }
  machine_->wait_ += address < kExpansion ? 1 : 0;
  return machine_->peek_bus(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (machine_->ram_access_hook_) {
    machine_->ram_access_hook_(address, true);
  }
  machine_->wait_ += address < kExpansion ? 1 : 0;
  machine_->write(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  if (machine_->port_write_hook_) {
    machine_->port_write_hook_(port, value);
  }
  machine_->out(port, value);
}

class Pc6001Factory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "NEC ");
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"pc6001",
                                "PC6001",
                                "NEC PC-6001",
                                "PC-6001",
                                "Vitrine contributors",
                                "NEC PC-6001, American PC-6001A Trek, PC-6001mkII and mkIISR, and the PC-6601 and "
                                "PC-6601SR with their own 3.5-inch drives.",
                                "NEC", 1981};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "NEC uPD780C (a Z80), 4 MHz", "Mitsubishi M5C6847 (an MC6847)", "General Instrument AY-3-8910", "16K",
         "cassette, cartridge, disk"},
        {"pc6001mk2", "", "NEC gate array", "General Instrument AY-3-8910, NEC uPD7752 speech", "64K", ""},
        {"pc6001mk2sr", "", "NEC gate array", "Yamaha YM2203 (OPN), NEC uPD7752 speech", "64K",
         "cassette, cartridge, 5.25-inch disk"},
        {"pc6601", "", "NEC gate array", "General Instrument AY-3-8910, NEC uPD7752 speech", "64K",
         "3.5-inch disk, cassette, cartridge"},
        {"pc6601sr", "", "NEC gate array", "Yamaha YM2203 (OPN), NEC uPD7752 speech", "64K",
         "3.5-inch disk, cassette, cartridge"},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "Choose the NEC computer.", "pc6001",
                      {{"pc6001", "PC-6001"},
                       {"pc6001a", "PC-6001A Trek"},
                       {"pc6001mk2", "PC-6001mkII"},
                       {"pc6001mk2sr", "PC-6001mkIISR"},
                       {"pc6601", "PC-6601"},
                       {"pc6601sr", "PC-6601SR"}});
      schema.add_bool("second_drive", "Second drive", "Fit the second 3.5-inch drive inside the case.", true)
          .for_models({"pc6601", "pc6601sr"});
      schema.add_bool("expanded", "32 KB RAM", "Add 16 KB of expansion RAM.", false);
      schema.add_bool("bad_dump", "Run damaged IC17 ROM",
                      "For debugging only. The original keyboard ROM dump is corrupt and prevents typing.", false);
      schema.add_bool("fast_tape", "Short tape leader", "Skip most of the carrier before the first file.", true);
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
        {"pc6001.disk",
         "NEC PC-80S31K disk unit",
         false,
         {{"1492116f15c426f9796dc2bb6fcccf2656c0ca75", 8192, "pc80s31k_m2mr_disk.rom"},
          {"79e9c0786a14142f7a83690bf41fb4f60c5c1004", 8192, "pc80s31k_ma_disk.rom"}}},
#include "cores/pc6001/firmware.inc"
    };
    return kFirmware;
  }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Pc6001>(params);
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings;
    for (const auto& row : kMatrix) {
      for (const std::string key : row) {
        if (!key.empty()) {
          bindings["Key " + key] = key;
        }
      }
    }
    bindings["Key SHIFT"] = "Left Shift, Right Shift";
    bindings["Key ESC"] = "Escape";
    bindings["Key UP"] = "Up";
    bindings["Key DOWN"] = "Down";
    bindings["Key LEFT"] = "Left";
    bindings["Key RIGHT"] = "Right";
    bindings["Key CAPS"] = "CapsLock";
    bindings["Key KANA"] = "Right Alt";
    bindings["Key GRAPH"] = "Left Alt";
    bindings["Key STOP"] = "End";
    bindings["Key MODE"] = "F11";
    bindings["Key PAGE"] = "PageUp";
    bindings["Key DEL"] = "Backspace, Delete";
    bindings["Key INS"] = "Insert";
    bindings["Key YEN"] = "`";
    bindings["Key ^"] = "=";
    bindings["Key ["] = "]";
    bindings["Key ]"] = "\\";
    bindings["Key _"] = "PageDown";
    bindings["Key TAB"] = "Tab";
    bindings["Key HOME"] = "Home";
    bindings["Key :"] = "'";
    bindings["Key @"] = "[";
    bindings["Key CTRL"] = "Left Ctrl";
    bindings["Key RETURN"] = "Return";
    bindings["Key SPACE"] = "Space";
    for (int player = 1; player <= 2; ++player) {
      const auto prefix = "P" + std::to_string(player) + " ";
      const auto pad = "Pad" + std::to_string(player) + " ";
      for (const std::string direction : {"Up", "Down", "Left", "Right"}) {
        bindings[prefix + direction] = pad + direction + ", " + pad + "LStick" + direction;
      }
      bindings[prefix + "Fire 1"] = pad + "A";
      bindings[prefix + "Fire 2"] = pad + "B";
    }
    return bindings;
  }
};
} // namespace

const emu::CoreFactory& pc6001_factory() {
  static const Pc6001Factory kFactory;
  return kFactory;
}
} // namespace vitrine::cores
