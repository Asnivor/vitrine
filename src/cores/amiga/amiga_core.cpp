// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// The Amiga core: Vitrine's contract (controls, media, savestates, debugging) around vAmiga's emulation, which
// machine.h wraps. The chips, their timing and the drives are vAmiga's; see docs/amiga.md.

#include "cores/amiga/amiga_core.h"

#include "common/compress.h"
#include "common/hash.h"
#include "cores/amiga/amiga_keyboard.h"
#include "cores/amiga/amiga_media.h"
#include "cores/amiga/machine.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace emu;
using amiga::Machine;
using amiga::MachineConfig;
using amiga::Model;

constexpr int kDriveCount = 4;
constexpr std::uint32_t kAddressSpace = 0x1000000; // the 68000's 24-bit bus

// ---- Firmware --------------------------------------------------------------------------------------------------
//
// The Kickstart ROMs, as MAME's sets have them (SHA-1s from MAME's amiga.cpp). The A500, A2000, A500 Plus and A600
// share the files; each model has its usual default.

struct Kickstart {
  const char* setting;
  const char* firmware_id;
  const char* description;
  const char* sha1;
  std::uint64_t size;
  const char* label;
};

constexpr std::array kKickstarts = {
    Kickstart{"1.2", "amiga.kick12", "Kickstart 1.2 (33.180)", "11f9e62cf299f72184835b7b2a70a16333fc0d88", 262144,
              "315093-01"},
    Kickstart{"1.3", "amiga.kick13", "Kickstart 1.3 (34.5)", "891e9a547772fe0c6c19b610baf8bc4ea7fcb785", 262144,
              "315093-02"},
    Kickstart{"2.04", "amiga.kick204", "Kickstart 2.04 (37.175)", "c5839f5cb98a7a8947065c3ed2f14f5f42e334a1", 524288,
              "390979-01"},
    Kickstart{"2.05-299", "amiga.kick205_299", "Kickstart 2.05 (37.299)", "87508de834dc7eb47359cede72d2e3c8a2e5d8db",
              524288, "391388-01"},
    Kickstart{"2.05-300", "amiga.kick205_300", "Kickstart 2.05 (37.300)", "f72d89148dac39c696e30b10859ebc859226637b",
              524288, "391304-01"},
    Kickstart{"2.05-350", "amiga.kick205_350", "Kickstart 2.05 (37.350)", "02843c4253bbd29aba535b0aa3bd9a85034ecde4",
              524288, "391304-02"},
    Kickstart{"3.1", "amiga.kick31", "Kickstart 3.1 (40.63)", "3b7f1493b27e212830f989f26ca76c02049f09ca", 524288,
              "kick40063"},
};

std::span<const FirmwareRequirement> amiga_firmware() {
  static const std::vector<FirmwareRequirement> kFirmware = [] {
    std::vector<FirmwareRequirement> list;
    for (const Kickstart& kickstart : kKickstarts) {
      list.push_back(
          {kickstart.firmware_id, kickstart.description, false, {{kickstart.sha1, kickstart.size, kickstart.label}}});
    }
    return list;
  }();
  return kFirmware;
}

struct ModelInfo {
  const char* setting;
  const char* name;
  Model model;
  const char* default_kickstart;
  int chip_ram_kb;
  int slow_ram_kb;
};

constexpr std::array kModels = {
    ModelInfo{"a500", "Amiga 500", Model::A500, "1.3", 512, 512},
    ModelInfo{"a500plus", "Amiga 500 Plus", Model::A500Plus, "2.04", 1024, 0},
    ModelInfo{"a600", "Amiga 600", Model::A600, "2.05-350", 1024, 0},
    ModelInfo{"a2000", "Amiga 2000", Model::A2000, "1.3", 512, 512},
};

const ModelInfo& model_info(std::string_view setting) {
  for (const ModelInfo& info : kModels) {
    if (setting == info.setting) {
      return info;
    }
  }
  return kModels[0];
}

// "YYYY-MM-DD HH:MM:SS" (1978 to 2077, the years the clock chip and AmigaOS's battclock.resource keep) as seconds
// since 1970, UTC; nothing if it isn't one.
std::optional<std::int64_t> parse_rtc_start(std::string_view text) {
  if (text.size() != 19 || text[4] != '-' || text[7] != '-' || text[10] != ' ' || text[13] != ':' || text[16] != ':') {
    return std::nullopt;
  }
  for (std::size_t index = 0; index < text.size(); ++index) {
    const bool separator = index == 4 || index == 7 || index == 10 || index == 13 || index == 16;
    if (!separator && (text[index] < '0' || text[index] > '9')) {
      return std::nullopt;
    }
  }
  const auto number = [&](std::size_t at, std::size_t digits) {
    int value = 0;
    for (std::size_t index = 0; index < digits; ++index) {
      value = value * 10 + (text[at + index] - '0');
    }
    return value;
  };
  const int year = number(0, 4);
  const int hours = number(11, 2);
  const int minutes = number(14, 2);
  const int seconds = number(17, 2);
  const std::chrono::year_month_day date{std::chrono::year{year},
                                         std::chrono::month{static_cast<unsigned>(number(5, 2))},
                                         std::chrono::day{static_cast<unsigned>(number(8, 2))}};
  if (!date.ok() || year < 1978 || year > 2077 || hours > 23 || minutes > 59 || seconds > 59) {
    return std::nullopt;
  }
  const auto days = std::chrono::sys_days(date).time_since_epoch().count();
  return static_cast<std::int64_t>(days) * 86400 + hours * 3600 + minutes * 60 + seconds;
}

const Kickstart& kickstart_for(std::string_view setting) {
  for (const Kickstart& kickstart : kKickstarts) {
    if (setting == kickstart.setting) {
      return kickstart;
    }
  }
  throw std::runtime_error("Unknown Kickstart version: " + std::string(setting));
}

// ---- The core --------------------------------------------------------------------------------------------------

class AmigaCore final : public Core,
                        private MediaBay,
                        private DriveActivity,
                        private DriveLight,
                        private MemoryDomains,
                        private OnScreenKeyboard,
                        private Debuggable,
                        private Disassembler {
public:
  explicit AmigaCore(const CoreCreateParams& params) {
    const SettingsValues& sync = params.sync_settings;
    const ModelInfo& info = model_info(sync.get_string("model"));
    std::string kickstart_setting = sync.get_string("kickstart");
    if (kickstart_setting == "auto") {
      kickstart_setting = info.default_kickstart;
    }
    const Kickstart& kickstart = kickstart_for(kickstart_setting);
    std::optional<std::vector<std::uint8_t>> rom =
        params.firmware ? params.firmware(kickstart.firmware_id) : std::nullopt;
    if (!rom) {
      throw std::runtime_error(std::string("Missing Amiga firmware: ") + kickstart.description + " (" +
                               kickstart.firmware_id + ")");
    }

    MachineConfig config;
    config.model = info.model;
    config.ntsc = sync.get_string("video") == "ntsc";
    config.chip_ram_kb = std::stoi(sync.get_string("chip_ram"));
    config.slow_ram_kb = std::stoi(sync.get_string("slow_ram"));
    config.floppy_drives = std::stoi(sync.get_string("drives"));
    config.kickstart = std::move(*rom);
    const auto rtc_start = parse_rtc_start(sync.get_string("rtc_start"));
    if (!rtc_start) {
      throw std::runtime_error("The Amiga clock's start is not a date and time from 1978 to 2077 (YYYY-MM-DD "
                               "HH:MM:SS): " +
                               sync.get_string("rtc_start"));
    }
    config.rtc_start = *rtc_start;
    drive_count_ = config.floppy_drives;
    machine_ = std::make_unique<Machine>(config);
    // The colour clock over the cycles of a frame: PAL 313 lines of 227 cycles (49.92 Hz), NTSC 263 lines of 227 and
    // 228 alternately (59.83 Hz); Amiga Hardware Reference Manual, chapter 6, and vAmiga's Constants.h.
    refresh_rate_ = config.ntsc ? Rational(3'579'545 * 2, 263 * 455) : Rational(3'546'895, 313 * 227);

    // ---- the controls ----
    for (const amiga::AmigaKey& key : amiga::keys()) {
      key_buttons_.push_back({controller_.add_button(key.control, "Keyboard"), key.raw_code});
    }
    for (const char* name : {"Up", "Down", "Left", "Right", "Fire"}) {
      joystick_buttons_.push_back(controller_.add_button(std::string("P2 ") + name, "Joystick"));
    }
    mouse_x_ = controller_.add_axis("P1 Mouse X", {-127, 127, 0}, "Mouse");
    mouse_y_ = controller_.add_axis("P1 Mouse Y", {-127, 127, 0}, "Mouse");
    mouse_left_ = controller_.add_button("P1 Mouse Left", "Mouse");
    mouse_right_ = controller_.add_button("P1 Mouse Right", "Mouse");
    reset_button_ = controller_.add_button("Reset", "Power");
    power_button_ = controller_.add_button("Power", "Power");

    // ---- media ----
    for (int drive = 0; drive < drive_count_; ++drive) {
      slots_.push_back(
          {"df" + std::to_string(drive), "DF" + std::to_string(drive) + ":", {"adf", "adz", "dms", "ipf"}});
    }
    hard_drive_slot_ = slots_.size();
    slots_.push_back({"dh0", "Hard disk (DH0:)", {"hdf", "hdz"}});

    chip_domain_.emplace("Chip RAM", std::span<std::uint8_t>(machine_->chip_ram(), machine_->chip_ram_size()));
    domains_.push_back(&bus_);
    domains_.push_back(&*chip_domain_);
    bus_.machine_ = machine_.get();
    previous_keys_.assign(key_buttons_.size(), false);
  }

  // ---- Core ----

  const ControllerDefinition& controller() const override { return controller_; }
  [[nodiscard]] Rational refresh_rate() const override { return refresh_rate_; }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues&) override {}

  VideoView video() const override {
    VideoView view;
    view.pixels = machine_->frame();
    view.width = amiga::Frame::kWidth;
    view.height = amiga::Frame::kHeight;
    view.pitch = amiga::Frame::kWidth;
    view.virtual_width = 768; // the overscan area at 4:3
    view.virtual_height = 576;
    view.rows_per_line = 2;
    return view;
  }

  AudioView audio() const override { return {machine_->audio()}; }

  FrameResult run_frame(const InputFrame& input, RunFlags) override {
    apply_input(input);
    // A lag frame is one in which the machine read none of its controls (the custom chips' JOYxDAT, POTxDAT and
    // POTGOR, CIA-A's port A and the keyboard's serial register).
    counters_.is_lag = !machine_->run_frame();
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    ++counters_.frame;
    return {counters_.is_lag, 0};
  }

  void sync_state(StateArchive& archive) override {
    archive.section("amiga", 2, [&] {
      archive.sync("frame", counters_.frame);
      archive.sync("lag_count", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      for (int drive = 0; drive < drive_count_; ++drive) {
        disks_[static_cast<std::size_t>(drive)].sync_state(archive, "df" + std::to_string(drive));
      }
      if (archive.section_version() >= 2) {
        disks_[hard_drive_slot_].sync_state(archive, "dh0");
        // The controls as last sent to the machine, which is told of changes only (its own side of them is in the
        // snapshot below).
        std::vector<std::uint8_t> keys(previous_keys_.begin(), previous_keys_.end());
        archive.sync_vector("keys_down", keys);
        std::vector<std::uint8_t> latches = machine_->input_latches();
        archive.sync_vector("input_latches", latches);
        archive.sync("reset_down", reset_down_);
        archive.sync("power_down", power_down_);
        if (archive.is_reading()) {
          if (keys.size() != previous_keys_.size()) {
            throw std::runtime_error("The Amiga state has a different keyboard");
          }
          std::copy(keys.begin(), keys.end(), previous_keys_.begin());
          machine_->set_input_latches(latches);
        }
      }
      // The machine itself, as vAmiga's snapshot (the chips, memory, the drives and the disks in them).
      std::vector<std::uint8_t> snapshot;
      if (archive.mode() != StateArchive::Mode::Read) {
        snapshot = machine_->save_state();
      }
      if (archive.mode() == StateArchive::Mode::Text) {
        std::uint64_t digest = fnv1a64(std::as_bytes(std::span(snapshot)));
        archive.sync("snapshot_hash", digest);
      } else {
        archive.sync_vector("snapshot", snapshot);
      }
      if (archive.is_reading() && !machine_->load_state(snapshot)) {
        throw std::runtime_error("The Amiga state could not be restored");
      }
    });
  }

protected:
  void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::DriveActivity:
      return static_cast<DriveActivity*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    default:
      return nullptr;
    }
  }

private:
  void apply_input(const InputFrame& input) {
    for (std::size_t index = 0; index < key_buttons_.size(); ++index) {
      const bool down = input.pressed(key_buttons_[index].button);
      if (down != previous_keys_[index]) {
        machine_->set_key(key_buttons_[index].raw_code, down);
        previous_keys_[index] = down;
      }
    }
    machine_->set_joystick(2, input.pressed(joystick_buttons_[0]), input.pressed(joystick_buttons_[1]),
                           input.pressed(joystick_buttons_[2]), input.pressed(joystick_buttons_[3]),
                           input.pressed(joystick_buttons_[4]));
    machine_->set_mouse(1, input.axis(mouse_x_), input.axis(mouse_y_), input.pressed(mouse_left_),
                        input.pressed(mouse_right_));
    const bool reset = input.pressed(reset_button_);
    if (reset && !reset_down_) {
      machine_->soft_reset();
    }
    reset_down_ = reset;
    const bool power = input.pressed(power_button_);
    if (power && !power_down_) {
      machine_->hard_reset();
    }
    power_down_ = power;
  }

  // ---- MediaBay ----

  std::span<const MediaSlot> slots() const override { return slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot >= slots_.size()) {
      throw std::out_of_range("No such media slot");
    }
    const std::uint64_t hash = fnv1a64(std::as_bytes(std::span(image)));
    const std::size_t index = disks_[slot].add(std::move(name), hash, std::move(image));
    if (!disks_[slot].current()) {
      select(slot, index);
    }
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot >= slots_.size()) {
      return;
    }
    disks_[slot].set_current(index);
    load_slot(slot);
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (slot >= slots_.size()) {
      return;
    }
    const bool was_in = disks_[slot].current() == index;
    disks_[slot].remove(index);
    if (was_in) {
      load_slot(slot);
    }
  }

  std::vector<std::string> queue(std::size_t slot) const override {
    return slot < slots_.size() ? disks_[slot].names() : std::vector<std::string>{};
  }

  std::optional<std::size_t> current(std::size_t slot) const override {
    return slot < slots_.size() ? disks_[slot].current() : std::nullopt;
  }

  // A gzipped image (.adz, .hdz) unpacked; an IPF converted to an extended ADF (see eadf_from_flux).
  static std::vector<std::uint8_t> prepare(std::span<const std::uint8_t> image) {
    std::vector<std::uint8_t> data;
    if (is_gzip(image)) {
      auto unpacked = gunzip(image);
      if (!unpacked) {
        throw std::runtime_error("The image could not be unpacked");
      }
      data = std::move(*unpacked);
    } else {
      data.assign(image.begin(), image.end());
    }
    if (devices::is_ipf(data)) {
      return amiga::eadf_from_flux(devices::flux_from_ipf(data));
    }
    return data;
  }

  void load_slot(std::size_t slot) {
    const auto* entry = disks_[slot].current_entry();
    if (slot == hard_drive_slot_) {
      // Fitting or removing the drive restarts the machine (see Machine::attach_hard_drive).
      if (entry == nullptr) {
        machine_->detach_hard_drive();
      } else if (const auto error = machine_->attach_hard_drive(prepare(entry->value))) {
        throw std::runtime_error("The hard disk image could not be used: " + *error);
      }
      return;
    }
    const int drive = static_cast<int>(slot);
    if (entry == nullptr) {
      machine_->eject_disk(drive);
      return;
    }
    if (const auto error = machine_->insert_disk(drive, prepare(entry->value), entry->name)) {
      throw std::runtime_error("The disk image could not be read: " + *error);
    }
  }

  // ---- DriveActivity, DriveLight ----

  std::vector<Drive> drives() const override {
    std::vector<Drive> list;
    for (int drive = 0; drive < drive_count_; ++drive) {
      Drive state;
      state.kind = "3.5inch";
      state.motor = machine_->drive_motor(drive);
      state.disk = disks_[static_cast<std::size_t>(drive)].current().has_value();
      state.steps = static_cast<std::uint64_t>(machine_->drive_cylinder(drive));
      list.push_back(state);
    }
    return list;
  }

  bool light_on() const override {
    for (int drive = 0; drive < drive_count_; ++drive) {
      if (machine_->drive_motor(drive)) {
        return true;
      }
    }
    return false;
  }
  std::string light_label() const override { return "Disk"; }

  // ---- MemoryDomains ----

  class BusDomain final : public MemoryDomain {
  public:
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return kAddressSpace; }
    Endian endian() const override { return Endian::Big; }
    std::uint8_t peek(std::uint64_t address) const override {
      return machine_->peek(static_cast<std::uint32_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_->poke(static_cast<std::uint32_t>(address), value);
    }
    Machine* machine_ = nullptr;
  };

  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &*chip_domain_; }

  // ---- OnScreenKeyboard ----

  std::vector<KeyboardRow> keyboard_layout() const override { return amiga::keyboard_layout(); }
  KeyboardStyle keyboard_style() const override { return {"amiga"}; }

  // ---- Debuggable, Disassembler ----

  std::vector<RegisterValue> registers() const override {
    const amiga::CpuRegisters cpu = machine_->registers();
    std::vector<RegisterValue> list;
    for (int index = 0; index < 8; ++index) {
      list.push_back({"D" + std::to_string(index), cpu.d[index], 32});
    }
    for (int index = 0; index < 8; ++index) {
      list.push_back({"A" + std::to_string(index), cpu.a[index], 32});
    }
    list.push_back({"PC", cpu.pc, 32});
    list.push_back({"SR", cpu.sr, 16});
    list.push_back({"USP", cpu.usp, 32});
    list.push_back({"ISP", cpu.isp, 32});
    return list;
  }
  bool set_register(std::string_view, std::uint64_t) override { return false; }
  std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(machine_->cpu_cycles()); }

  std::string cpu_name() const override { return "68000"; }
  std::string pc_register() const override { return "PC"; }
  Disassembly disassemble(std::uint64_t address) const override {
    int length = 2;
    std::string text = machine_->disassemble(static_cast<std::uint32_t>(address), length);
    return {std::move(text), length};
  }

  struct KeyButton {
    std::size_t button;
    std::uint8_t raw_code;
  };

  std::unique_ptr<Machine> machine_;
  int drive_count_ = 1;
  Rational refresh_rate_{50, 1};
  ControllerDefinition controller_{"Commodore Amiga"};
  FrameCounters counters_{};
  std::vector<KeyButton> key_buttons_;
  std::vector<bool> previous_keys_;
  std::vector<std::size_t> joystick_buttons_;
  std::size_t mouse_x_ = 0;
  std::size_t mouse_y_ = 0;
  std::size_t mouse_left_ = 0;
  std::size_t mouse_right_ = 0;
  std::size_t reset_button_ = 0;
  std::size_t power_button_ = 0;
  bool reset_down_ = false;
  bool power_down_ = false;
  std::vector<MediaSlot> slots_;
  std::size_t hard_drive_slot_ = 0;                                            // after the floppy drives
  std::array<MediaQueue<std::vector<std::uint8_t>>, kDriveCount + 1> disks_{}; // by slot
  BusDomain bus_;
  std::optional<ByteSpanDomain> chip_domain_;
  std::vector<MemoryDomain*> domains_;
};

class AmigaFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"amiga",
                                "Amiga",
                                "Commodore Amiga",
                                "Amiga",
                                "Vitrine contributors; emulation by vAmiga (Dirk W. Hoffmann)",
                                "Commodore's Amiga 500, 500 Plus, 600 and 2000, with the OCS and ECS chipsets, "
                                "Kickstart 1.2 to 3.1, up to four floppy drives and a hard disk.",
                                "Commodore"};
    return kInfo;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSchema = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const ModelInfo& info : kModels) {
        models.push_back({info.setting, info.name});
      }
      schema.add_enum("model", "Model", "Choose the Amiga model.", "a500", models);
      std::vector<SettingOption> kickstarts{{"auto", "Default for the model"}};
      for (const Kickstart& kickstart : kKickstarts) {
        kickstarts.push_back({kickstart.setting, kickstart.description});
      }
      schema.add_enum("kickstart", "Kickstart", "The Kickstart ROM fitted; the default is the model's usual one.",
                      "auto", kickstarts);
      schema.add_enum("video", "Video standard", "PAL (50 Hz) or NTSC (60 Hz).", "pal",
                      {{"pal", "PAL"}, {"ntsc", "NTSC"}});
      schema.add_enum("chip_ram", "Chip RAM", "The chip RAM fitted.", "512",
                      {{"256", "256 KB"}, {"512", "512 KB"}, {"1024", "1 MB"}, {"2048", "2 MB"}});
      schema.add_enum("slow_ram", "Slow RAM", "The trapdoor (\"slow\") RAM at 0xC00000, as the A501 adds.", "512",
                      {{"0", "None"}, {"512", "512 KB"}, {"1024", "1 MB"}, {"1536", "1.5 MB"}});
      schema.add_enum("drives", "Floppy drives", "The floppy drives connected (DF0 is built in).", "1",
                      {{"1", "DF0 only"}, {"2", "DF0 and DF1"}, {"3", "DF0 to DF2"}, {"4", "DF0 to DF3"}});
      schema.add_string("rtc_start", "Clock start",
                        "The date and time the battery-backed clock (the A2000's and A500 Plus's) starts at, as "
                        "YYYY-MM-DD HH:MM:SS (1978 to 2077). It counts emulated time from there, never the "
                        "computer's, so a run repeats.",
                        "1990-01-01 00:00:00");
      return schema;
    }();
    return kSchema;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings{};
    return kSettings;
  }

  std::vector<std::string> per_model_sync_keys() const override { return {"chip_ram", "slow_ram"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    const ModelInfo& info = model_info(model);
    return {{"chip_ram", SettingValue(std::to_string(info.chip_ram_kb))},
            {"slow_ram", SettingValue(std::to_string(info.slow_ram_kb))}};
  }

  std::span<const FirmwareRequirement> firmware() const override { return amiga_firmware(); }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<AmigaCore>(params);
  }
  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings = amiga::default_bindings();
    return bindings;
  }
};

} // namespace

const emu::CoreFactory& amiga_factory() {
  static const AmigaFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
