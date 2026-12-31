// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/apple2gs/apple2gs.h"

#include "common/hash.h"
#include "cores/apple2gs/firmware.h"
#include "cores/apple2gs/keyboard.h"
#include "cores/apple2gs/machine.h"
#include "devices/cpu/w65816/w65816_disassembler.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <stdexcept>

namespace vitrine::cores {

namespace {

using namespace emu;
using namespace apple2gs;

using DiskImage = devices::apple_disk::Image;

constexpr std::array kDirections{"Left", "Right", "Up", "Down"};

// The slots: two 3.5-inch drives, two 5.25-inch ones, two hard disks.
constexpr std::size_t kFirst525 = 2, kFirstHard = 4, kSlots = 6;

// What the clock says at power-on: midnight on 1 January 1989, in seconds from the start of 1904.
constexpr std::uint32_t kPowerOnDate = (85u * 365 + 22) * 86'400;

Model model_of(std::string_view value) {
  if (value == "rom00") {
    return Model::Rom00;
  }
  return value == "rom03" ? Model::Rom03 : Model::Rom01;
}

const SettingsSchema& sync_schema_instance() {
  static const auto schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The machine's ROM, which tells its three versions apart.", "rom01",
               {{"rom00", "Apple IIGS ROM 00"}, {"rom01", "Apple IIGS ROM 01"}, {"rom03", "Apple IIGS ROM 03"}});
    s.add_enum(
        "ram", "Memory card",
        "RAM on a card in the memory expansion slot, on top of the board's 256K (ROM 00 and 01) or 1 MB (ROM 03).", "4",
        {{"0", "None"}, {"1", "1 MB"}, {"2", "2 MB"}, {"4", "4 MB"}, {"7", "7 MB"}});
    s.add_enum("drives35", "3.5-inch drives",
               "How many are plugged in. The machine starts only from the first device on its disk port, so Automatic "
               "unplugs them when it is switched on with a hard disk and no 3.5-inch disk.",
               "auto", {{"auto", "Automatic"}, {"2", "2"}, {"1", "1"}, {"0", "None"}});
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const auto schema = [] {
    SettingsSchema s;
    s.add_enum("sound", "Sound", "A stereo card separates the Ensoniq's channels; the machine's own output mixes them.",
               "stereo", {{"stereo", "Stereo card"}, {"mono", "Built-in"}});
    return s;
  }();
  return schema;
}

std::string extension_of(std::string_view name) {
  const auto dot = name.rfind('.');
  std::string extension(dot == std::string_view::npos ? std::string_view{} : name.substr(dot + 1));
  for (char& c : extension) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return extension;
}

class Apple2Gs final : public Core,
                       private MemoryDomains,
                       private OnScreenKeyboard,
                       private Debuggable,
                       private Disassembler,
                       private Tracer,
                       private ExecHooks,
                       private MediaBay,
                       private DriveLight,
                       private DriveActivity,
                       private DiskInfo,
                       private SaveRam {
public:
  explicit Apple2Gs(const CoreCreateParams& params)
      : model_(model_of(params.sync_settings.get_string("model"))),
        machine_(model_, static_cast<std::size_t>(std::stoi(params.sync_settings.get_string("ram"))) << 20,
                 load_roms(params, model_)),
        drives35_setting_(params.sync_settings.get_string("drives35")), bus_domain_(machine_) {
    for (const Key& key : keys()) {
      key_buttons_.push_back(controller_.add_button(control_name(key), "Keyboard"));
    }
    mouse_x_ = controller_.add_axis("P1 Mouse X", {-127, 127, 0}, "Mouse");
    mouse_y_ = controller_.add_axis("P1 Mouse Y", {-127, 127, 0}, "Mouse");
    mouse_button_ = controller_.add_button("P1 Mouse Left", "Mouse");
    reset_ = controller_.add_button("Reset", "Power");
    power_ = controller_.add_button("Power", "Power");
    for (std::size_t paddle = 0; paddle < paddles_.size(); ++paddle) {
      paddles_[paddle] = controller_.add_axis("Paddle " + std::to_string(paddle), {0, 255, 127}, "Game port");
    }
    for (std::size_t player = 0; player < directions_.size(); ++player) {
      for (std::size_t direction = 0; direction < kDirections.size(); ++direction) {
        directions_[player][direction] =
            controller_.add_button("P" + std::to_string(player + 1) + " " + kDirections[direction], "Game port");
      }
    }
    for (std::size_t button = 0; button < buttons_.size(); ++button) {
      buttons_[button] = controller_.add_button("Button " + std::to_string(button), "Game port");
    }
    fast_domain_.rebind(machine_.fast_ram());
    slow_domain_.rebind(machine_.slow_ram());
    sound_domain_.rebind(machine_.sound().ram());
    battery_domain_.rebind(machine_.clock().ram());
    rom_domain_.rebind(machine_.system_rom());
    machine_.clock().set_seconds(kPowerOnDate);
    put_settings(params.settings);
  }

  const ControllerDefinition& controller() const override { return controller_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    const bool power = input.pressed(power_);
    if ((power && !power_held_) || !started_) {
      power_on();
    }
    power_held_ = power;
    read_controls(input);
    machine_.clear_polled();
    const std::uint64_t cycles = machine_.cpu().cycles;
    const std::uint32_t length = machine_.run_frame(flags.render_video);
    const auto samples = machine_.synth().end_frame(length);
    audio_ = flags.render_audio ? samples : std::span<const std::int16_t>{};
    for (std::size_t drive = 0; drive < 2; ++drive) {
      if (machine_.disks().take_ejected(static_cast<int>(drive))) {
        disks_[drive].set_current(std::nullopt); // the machine let the disk out itself
        mount(drive);
      }
    }
    ++counters_.frame;
    counters_.is_lag = !machine_.polled();
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, machine_.cpu().cycles - cycles};
  }

  VideoView video() const override { return machine_.video().view(machine_.lines() == kLinesPal); }
  AudioView audio() const override { return {audio_}; }
  Rational refresh_rate() const override {
    return {kMasterNumerator, kMasterDenominator * kLineClocks * static_cast<std::uint64_t>(machine_.lines())};
  }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues& settings) override {
    machine_.set_stereo(settings.get_string("sound") != "mono");
  }

  void sync_state(StateArchive& archive) override {
    archive.section("Apple2GS", 1, [&] {
      for (std::size_t slot = 0; slot < disks_.size(); ++slot) {
        disks_[slot].sync_state(archive, slot < kFirst525 ? "3.5-inch disk" : "5.25-inch disk");
        for (auto& entry : disks_[slot].entries()) {
          entry.value->sync_state(archive);
        }
      }
      for (auto& queue : hard_disks_) {
        queue.sync_state(archive, "Hard disk");
        for (auto& entry : queue.entries()) {
          entry.value->sync_state(archive);
        }
      }
      if (archive.is_reading()) {
        for (std::size_t slot = 0; slot < kSlots; ++slot) {
          mount(slot);
        }
      }
      machine_.sync_state(archive);
      archive.sync("Drives35", drives35_);
      archive.sync("Started", started_);
      archive.sync("PowerHeld", power_held_);
      archive.sync("ResetHeld", reset_held_);
      archive.sync("CapsHeld", caps_held_);
      archive.sync("CapsLocked", caps_locked_);
      archive.sync("Frame", counters_.frame);
      archive.sync("Lag", counters_.lag_count);
      archive.sync("IsLag", counters_.is_lag);
      if (archive.is_reading()) {
        if (drives35_ < 0 || drives35_ > 2) {
          throw StateError("Apple IIGS drive count out of range");
        }
        machine_.disks().set_drives_35(drives35_);
      }
    });
  }

protected:
  void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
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
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::DriveActivity:
      return static_cast<DriveActivity*>(this);
    case ServiceId::DiskInfo:
      return static_cast<DiskInfo*>(this);
    case ServiceId::SaveRam:
      return static_cast<SaveRam*>(this);
    default:
      return nullptr;
    }
  }

private:
  // ---- power and input ----

  // The drives are counted at the first frame, once the media are in.
  void power_on() {
    if (drives35_setting_ == "auto") {
      const bool hard = hard_disks_[0].current() || hard_disks_[1].current();
      drives35_ = hard && !disks_[0].current() && !disks_[1].current() ? 0 : 2;
    } else {
      drives35_ = std::stoi(drives35_setting_);
    }
    machine_.disks().set_drives_35(drives35_);
    if (started_) {
      machine_.power_on();
    }
    started_ = true;
  }

  void read_controls(const InputFrame& input) {
    auto& keyboard = machine_.keys().keyboard();
    const bool reset = input.pressed(reset_);
    const auto list = keys();
    std::array<bool, 128> held{};
    for (std::size_t i = 0; i < list.size(); ++i) {
      bool down = input.pressed(key_buttons_[i]);
      if (list[i].code == kCapsLockCode) { // the key locks down
        if (down && !caps_held_) {
          caps_locked_ = !caps_locked_;
        }
        caps_held_ = down;
        down = caps_locked_;
      } else if (list[i].code == kControlCode) {
        down = down || reset;
      } else if (list[i].code == devices::AdbGsKeyboard::kResetKey) {
        down = down || (reset && reset_held_); // a frame behind Control
      }
      held[list[i].code] = down;
    }
    // The keys of one frame go out one after another. A chord pressed and released in single frames keeps its
    // meaning if keys come up first, then the modifiers change, then keys go down.
    for (const auto& key : list) {
      if (!is_modifier(key.code) && !held[key.code]) {
        keyboard.set_key(key.code, false);
      }
    }
    for (const auto& key : list) {
      if (is_modifier(key.code)) {
        keyboard.set_key(key.code, held[key.code]);
      }
    }
    for (const auto& key : list) {
      if (!is_modifier(key.code) && held[key.code]) {
        keyboard.set_key(key.code, true);
      }
    }
    reset_held_ = reset;
    auto& mouse = machine_.keys().mouse();
    mouse.move(input.axis(mouse_x_), input.axis(mouse_y_));
    mouse.set_button(input.pressed(mouse_button_));
    for (std::size_t paddle = 0; paddle < paddles_.size(); ++paddle) {
      const std::size_t direction = (paddle % 2) * 2;
      const bool low = input.pressed(directions_[paddle / 2][direction]);
      const bool high = input.pressed(directions_[paddle / 2][direction + 1]);
      std::int32_t value = std::clamp(input.axis(paddles_[paddle]), 0, 255);
      if (low != high) {
        value = low ? 0 : 255;
      }
      machine_.set_paddle(static_cast<int>(paddle), static_cast<std::uint8_t>(value));
    }
    for (std::size_t button = 0; button < buttons_.size(); ++button) {
      machine_.set_button(static_cast<int>(button), input.pressed(buttons_[button]));
    }
  }

  // ---- media ----

  void mount(std::size_t slot) {
    auto& disks = machine_.disks();
    if (slot >= kFirstHard) {
      auto* entry = hard_disks_[slot - kFirstHard].current_entry();
      disks.hard_disks().set_disk(static_cast<int>(slot - kFirstHard), entry != nullptr ? entry->value.get() : nullptr);
      return;
    }
    auto* entry = disks_[slot].current_entry();
    DiskImage* image = entry != nullptr ? entry->value.get() : nullptr;
    if (slot < kFirst525) {
      disks.drive35(static_cast<int>(slot)).set_image(image, machine_.time());
    } else {
      disks.drive525(static_cast<int>(slot - kFirst525)).set_image(image, machine_.time());
    }
  }

  std::span<const MediaSlot> slots() const override { return media_slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const std::string extension = extension_of(name);
    std::size_t index = 0;
    if (slot < kFirstHard) {
      const auto medium = slot < kFirst525 ? devices::apple_disk::Medium::Inch35 : devices::apple_disk::Medium::Inch525;
      index = disks_[slot].add(std::move(name), hash,
                               std::make_unique<DiskImage>(DiskImage::load(image, extension, medium)));
    } else if (slot < kSlots) {
      index = hard_disks_[slot - kFirstHard].add(
          std::move(name), hash, std::make_unique<BlockDisk>(BlockDisk::load(std::move(image), extension)));
    } else {
      throw std::runtime_error("Invalid Apple IIGS media slot");
    }
    if (!current(slot)) {
      select(slot, index);
    }
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot < kFirstHard) {
      disks_[slot].set_current(index);
    } else if (slot < kSlots) {
      hard_disks_[slot - kFirstHard].set_current(index);
    } else {
      return;
    }
    mount(slot);
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (slot >= kSlots) {
      return;
    }
    if (current(slot) == index) {
      select(slot, std::nullopt);
    }
    if (slot < kFirstHard) {
      disks_[slot].remove(index);
    } else {
      hard_disks_[slot - kFirstHard].remove(index);
    }
  }

  std::vector<std::string> queue(std::size_t slot) const override {
    if (slot >= kSlots) {
      return {};
    }
    return slot < kFirstHard ? disks_[slot].names() : hard_disks_[slot - kFirstHard].names();
  }

  std::optional<std::size_t> current(std::size_t slot) const override {
    if (slot >= kSlots) {
      return std::nullopt;
    }
    return slot < kFirstHard ? disks_[slot].current() : hard_disks_[slot - kFirstHard].current();
  }

  std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot < kFirstHard && index < disks_[slot].size()) {
      const DiskImage& image = *disks_[slot].entries()[index].value;
      if (auto data = image.export_image()) {
        return Written{std::move(*data), image.extension()};
      }
    } else if (slot >= kFirstHard && slot < kSlots && index < hard_disks_[slot - kFirstHard].size()) {
      const BlockDisk& disk = *hard_disks_[slot - kFirstHard].entries()[index].value;
      if (auto data = disk.written()) {
        return Written{std::move(*data), disk.extension()};
      }
    }
    return std::nullopt;
  }

  std::optional<bool> write_protected(std::size_t slot) const override {
    if (slot < kFirstHard) {
      const auto* entry = disks_[slot].current_entry();
      return entry != nullptr ? std::optional<bool>(entry->value->write_protected()) : std::nullopt;
    }
    if (slot < kSlots) {
      const auto* entry = hard_disks_[slot - kFirstHard].current_entry();
      return entry != nullptr ? std::optional<bool>(entry->value->write_protected()) : std::nullopt;
    }
    return std::nullopt;
  }

  bool set_write_protected(std::size_t slot, bool protect) override {
    if (!write_protected(slot)) {
      return false;
    }
    if (slot < kFirstHard) {
      disks_[slot].current_entry()->value->set_write_protected(protect);
    } else {
      hard_disks_[slot - kFirstHard].current_entry()->value->set_write_protected(protect);
    }
    return true;
  }

  // ---- the drives ----

  bool light_on() const override {
    const auto& disks = machine_.disks();
    return disks.drive35(0).turning() || disks.drive35(1).turning() || disks.drive525(0).turning() ||
           disks.drive525(1).turning() || disks.hard_disks().busy(machine_.time());
  }
  std::string light_label() const override { return "Disk"; }

  std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> list;
    for (int drive = 0; drive < 2; ++drive) {
      const auto& d = machine_.disks().drive35(drive);
      list.push_back({"3.5inch", d.turning(), d.image() != nullptr, d.steps(), 12, 0});
    }
    for (int drive = 0; drive < 2; ++drive) {
      const auto& d = machine_.disks().drive525(drive);
      list.push_back({"5.25inch", d.turning(), d.image() != nullptr, d.steps(), 6, 0});
    }
    return list;
  }

  int disk_drives() const override { return static_cast<int>(kFirstHard); }
  std::string drive_slot_id(int drive) const override {
    return drive >= 0 && drive < disk_drives() ? media_slots_[static_cast<std::size_t>(drive)].id : std::string{};
  }
  DiskInfo::Live disk_live(int drive) const override {
    if (drive < 0 || drive >= disk_drives()) {
      return {};
    }
    if (drive < static_cast<int>(kFirst525)) {
      const auto& d = machine_.disks().drive35(drive);
      return {static_cast<int>(d.cylinder()), d.turning()};
    }
    const auto& d = machine_.disks().drive525(drive - static_cast<int>(kFirst525));
    return {static_cast<int>(d.quarter_track() / 4), d.turning()};
  }
  std::optional<DiskInfo::Report> disk_report(int drive) const override {
    if (drive < 0 || drive >= disk_drives()) {
      return std::nullopt;
    }
    const auto* entry = disks_[static_cast<std::size_t>(drive)].current_entry();
    if (entry == nullptr) {
      return std::nullopt;
    }
    DiskInfo::Report report;
    report.name = entry->name;
    report.cylinders = static_cast<int>(entry->value->cylinders());
    report.sides = static_cast<int>(entry->value->sides());
    const std::string& extension = entry->value->extension();
    if (extension == "woz") {
      report.layout = "WOZ bitstream";
    } else if (extension == "a2r") {
      report.layout = "A2R flux";
    } else if (extension == "nib") {
      report.layout = "Raw nibbles";
    } else if (drive < static_cast<int>(kFirst525)) {
      report.layout = "12 to 8 sectors of 512 bytes";
    } else {
      report.layout = "16 sectors of 256 bytes";
    }
    return report;
  }

  // ---- the battery RAM: the control panel's settings ----

  std::string save_ram_name() const override {
    switch (model_) {
    case Model::Rom00:
      return "AppleIIGS-rom00";
    case Model::Rom01:
      return "AppleIIGS-rom01";
    default:
      return "AppleIIGS-rom03";
    }
  }
  std::vector<std::uint8_t> save_ram() const override {
    const auto ram = machine_.clock().ram();
    return {ram.begin(), ram.end()};
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    const auto ram = machine_.clock().ram();
    if (data.size() == ram.size()) {
      std::ranges::copy(data, ram.begin());
    } else {
      std::ranges::fill(ram, std::uint8_t{0}); // the ROM puts its defaults in, as with a flat battery
    }
  }

  // ---- the keyboard ----

  std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_rows(); }
  KeyboardStyle keyboard_style() const override { return {"apple2gs"}; }
  std::vector<std::string> lit_keys() const override {
    return {}; // Caps Lock stays down, but has no lamp
  }

  // ---- debugging ----

  std::vector<RegisterValue> registers() const override {
    const auto& cpu = machine_.cpu();
    return {{"PC", static_cast<std::uint32_t>(cpu.pbr) << 16 | cpu.pc, 24},
            {"A", cpu.a, 16},
            {"X", cpu.x, 16},
            {"Y", cpu.y, 16},
            {"S", cpu.s, 16},
            {"D", cpu.d, 16},
            {"DBR", cpu.dbr, 8},
            {"P", cpu.p, 8},
            {"E", cpu.e ? 1u : 0u, 1}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& cpu = machine_.cpu();
    const auto word = static_cast<std::uint16_t>(value);
    const auto byte = static_cast<std::uint8_t>(value);
    if (name == "PC") {
      cpu.pbr = static_cast<std::uint8_t>(value >> 16);
      cpu.pc = word;
    } else if (name == "A") {
      cpu.a = word;
    } else if (name == "X") {
      cpu.x = word;
    } else if (name == "Y") {
      cpu.y = word;
    } else if (name == "S") {
      cpu.s = word;
    } else if (name == "D") {
      cpu.d = word;
    } else if (name == "DBR") {
      cpu.dbr = byte;
    } else if (name == "P") {
      cpu.set_p(byte);
    } else if (name == "E") {
      cpu.set_e(value != 0);
    } else {
      return false;
    }
    if (name == "E" || name == "P") {
      cpu.set_p(cpu.p); // the index registers lose their high bytes with X set
    }
    return true;
  }
  std::uint64_t total_cycles() const override { return machine_.cpu().cycles; }

  std::string cpu_name() const override { return "65816"; }
  std::string pc_register() const override { return "PC"; }
  Disassembly disassemble(std::uint64_t address) const override {
    auto& machine = const_cast<Machine&>(machine_); // peek() has no side effects
    const auto& cpu = machine_.cpu();
    const auto decoded = devices::disassemble_w65816(
        static_cast<std::uint32_t>(address), [&machine](std::uint32_t a) { return machine.peek(a); },
        (cpu.p & Machine::Cpu::kMemory8) != 0, (cpu.p & Machine::Cpu::kIndex8) != 0);
    return {decoded.text, decoded.length};
  }

  std::string trace_header() const override { return "65816 PC, opcode, A X Y S D B P E, cycles, scanline"; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    trace_ = std::move(sink);
    set_instruction_hook();
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_hook_ = std::move(hook);
    set_instruction_hook();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    set_instruction_hook();
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    if (hook) {
      machine_.hooks.ram = [hook = std::move(hook)](std::uint32_t address, bool write) { hook(address, write); };
    } else {
      machine_.hooks.ram = nullptr;
    }
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    if (hook) {
      machine_.hooks.port_write = [hook = std::move(hook)](std::uint32_t address, std::uint8_t value) {
        hook(address & 0xFFFF, value);
      };
    } else {
      machine_.hooks.port_write = nullptr;
    }
    return true;
  }

  void set_instruction_hook() {
    interrupted_ = false;
    if (trace_ || exec_hook_ || step_hook_) {
      machine_.hooks.instruction = [this] { before_instruction(); };
    } else {
      machine_.hooks.instruction = nullptr;
    }
  }

  void before_instruction() {
    const auto& cpu = machine_.cpu();
    if (cpu.interrupt_due()) {
      interrupted_ = true;
      if (trace_) {
        trace_({"====interrupt====", ""});
      }
      return;
    }
    if (cpu.waiting() || cpu.stopped()) {
      return;
    }
    const std::uint32_t pc = static_cast<std::uint32_t>(cpu.pbr) << 16 | cpu.pc;
    if (exec_hook_) {
      exec_hook_(pc);
    }
    if (step_hook_) {
      step_hook_({pc, cpu.s, interrupted_});
    }
    interrupted_ = false;
    if (trace_) {
      std::array<char, 128> registers{};
      std::snprintf(registers.data(), registers.size(),
                    "A:%04X X:%04X Y:%04X S:%04X D:%04X B:%02X P:%02X E:%d Cy:%llu Ln:%03d", cpu.a, cpu.x, cpu.y, cpu.s,
                    cpu.d, cpu.dbr, cpu.p, cpu.e ? 1 : 0, static_cast<unsigned long long>(cpu.cycles), machine_.line());
      std::array<char, 16> at{};
      std::snprintf(at.data(), at.size(), "$%02X/%04X", cpu.pbr, cpu.pc);
      trace_({std::string(at.data()) + "  " + disassemble(pc).text, registers.data()});
    }
  }

  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(Machine& machine) : machine_(machine) {}
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return 0x1000000; }
    std::uint8_t peek(std::uint64_t address) const override {
      return machine_.peek(static_cast<std::uint32_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_.poke(static_cast<std::uint32_t>(address), value);
    }

  private:
    Machine& machine_;
  };

  std::span<MemoryDomain* const> domains() override { return domain_list_; }
  MemoryDomain* main_memory() override { return &fast_domain_; }

  Model model_;
  Machine machine_;
  std::string drives35_setting_;
  std::int32_t drives35_ = 2;

  std::array<MediaQueue<std::unique_ptr<DiskImage>>, kFirstHard> disks_;
  std::array<MediaQueue<std::unique_ptr<BlockDisk>>, kSlots - kFirstHard> hard_disks_;
  std::vector<MediaSlot> media_slots_{
      {"disk1", "3.5\" drive 1", {"2mg", "po", "dsk", "do", "woz", "a2r", "dc42", "image", "img"}},
      {"disk2", "3.5\" drive 2", {"2mg", "po", "dsk", "do", "woz", "a2r", "dc42", "image", "img"}},
      {"disk525_1", "5.25\" drive 1", {"dsk", "do", "po", "nib", "woz", "a2r", "2mg"}},
      {"disk525_2", "5.25\" drive 2", {"dsk", "do", "po", "nib", "woz", "a2r", "2mg"}},
      {"hard1", "Hard disk 1", {"hdv", "2mg", "po"}},
      {"hard2", "Hard disk 2", {"hdv", "2mg", "po"}}};

  ControllerDefinition controller_{"Apple IIGS Controller"};
  std::vector<std::size_t> key_buttons_;
  std::size_t mouse_x_ = 0, mouse_y_ = 0, mouse_button_ = 0, reset_ = 0, power_ = 0;
  std::array<std::size_t, 4> paddles_{};
  std::array<std::array<std::size_t, 4>, 2> directions_{};
  std::array<std::size_t, 4> buttons_{};
  bool started_ = false, power_held_ = false, reset_held_ = false, caps_held_ = false, caps_locked_ = false;

  std::span<const std::int16_t> audio_;
  FrameCounters counters_;

  BusDomain bus_domain_;
  ByteSpanDomain fast_domain_{"Main RAM", {}}, slow_domain_{"Mega II RAM", {}}, sound_domain_{"Sound RAM", {}};
  ByteSpanDomain battery_domain_{"Battery RAM", {}}, rom_domain_{"System ROM", {}, false};
  std::vector<MemoryDomain*> domain_list_{&fast_domain_,  &bus_domain_,     &slow_domain_,
                                          &sound_domain_, &battery_domain_, &rom_domain_};
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(const TraceLine&)> trace_;
  bool interrupted_ = false;
};

class Apple2GsFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo info{"apple2gs",
                               "AppleIIGS",
                               "Apple IIGS",
                               "Apple IIGS",
                               "Vitrine contributors",
                               "The 16-bit Apple II, with Super Hi-Res graphics and the Ensoniq's 32 voices.",
                               "Apple",
                               1986};
    return info;
  }
  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "65C816, 2.8 MHz", "Apple VGC and Mega II, Super Hi-Res", "Ensoniq 5503, beeper", "256K",
         "3.5-inch and 5.25-inch disk drives, hard disk"},
        {"rom03", "", "", "", "1 MB", ""},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  std::span<const FirmwareRequirement> firmware() const override { return firmware_requirements(); }
  std::vector<std::string> per_model_sync_keys() const override { return {"ram", "drives35"}; }
  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model", ""); }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Apple2Gs>(params);
  }
  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings;
    add_key_bindings(bindings);
    bindings["P1 Mouse Left"] = "Mouse Left";
    bindings["Reset"] = "Ctrl+Pause";
    bindings["Button 0"] = "Pad1 A";
    bindings["Button 1"] = "Pad1 B";
    bindings["Button 2"] = "Pad2 A";
    bindings["Button 3"] = "Pad2 B";
    for (int player = 1; player <= 2; ++player) {
      const std::string pad = "Pad" + std::to_string(player) + " ";
      for (const char* direction : kDirections) {
        bindings["P" + std::to_string(player) + " " + direction] = pad + direction + ", " + pad + "LStick" + direction;
      }
    }
    return bindings;
  }
};

} // namespace

const emu::CoreFactory& apple2gs_factory() {
  static const Apple2GsFactory factory;
  return factory;
}

} // namespace vitrine::cores
