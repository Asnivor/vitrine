// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Commodore CBM-II range (B128/B256, CBM 610/620, B128-80HP/CBM 710/720 and the P500): settings,
// firmware, the controller, media and debugging services, around the board in machine.*

#include "cores/cbm2/cbm2.h"

#include "common/hash.h"
#include "cores/cbm2/keyboard.h"
#include "cores/cbm2/machine.h"
#include "cores/cbm2/media.h"
#include "cores/cbm2/osk.h"
#include "devices/cpu/m6502/m6502_disassembler.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace emu;
using cbm2::Disk;
using cbm2::find_model;
using cbm2::IeeeDrive;
using cbm2::kModels;
using cbm2::kRows;
using cbm2::Machine;
using cbm2::MachineInput;
using cbm2::Model;
using cbm2::Roms;

constexpr std::uint32_t kGreen = 0xFF64EF80;
constexpr std::uint32_t kAmber = 0xFFFFB000;
constexpr std::uint32_t kWhite = 0xFFDCE6FF;

std::uint32_t phosphor_colour(const std::string& name) {
  if (name == "Amber") {
    return kAmber;
  }
  if (name == "White") {
    return kWhite;
  }
  return kGreen;
}

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, std::string_view id, std::size_t size,
                                   bool required = true) {
  const auto bytes = params.firmware ? params.firmware("cbm2." + std::string(id)) : std::nullopt;
  if (bytes && bytes->size() == size) {
    return *bytes;
  }
  if (required) {
    throw std::runtime_error("Missing or wrong-sized CBM-II firmware: cbm2." + std::string(id));
  }
  return {};
}

class BusDomain final : public MemoryDomain {
public:
  explicit BusDomain(Machine& machine) : machine_(machine) {}
  [[nodiscard]] std::string_view name() const override { return "System Bus"; }
  [[nodiscard]] std::uint64_t size() const override { return 65536; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
    return machine_.peek_cpu(static_cast<std::uint16_t>(address));
  }
  void poke(std::uint64_t address, std::uint8_t value) override {
    machine_.poke_cpu(static_cast<std::uint16_t>(address), value);
  }

private:
  Machine& machine_;
};

class Cbm2Core final : public Core,
                       private MemoryDomains,
                       private Debuggable,
                       private Disassembler,
                       private Tracer,
                       private ExecHooks,
                       private OnScreenKeyboard,
                       private MediaBay,
                       private DriveLight,
                       private DriveActivity,
                       private Printer {
public:
  explicit Cbm2Core(const CoreCreateParams& params)
      : model_(find_model(params.sync_settings.get_string("model"))),
        controller_def_("Commodore CBM-II") {
    Roms roms;
    if (model_.p500) {
      roms.basic_lo = load_rom(params, "p500.basic_lo", 0x2000);
      roms.basic_hi = load_rom(params, "p500.basic_hi", 0x2000);
      roms.kernal = load_rom(params, "p500.kernal", 0x2000);
      roms.charom = load_rom(params, "p500.char", 0x1000);
    } else {
      if (model_.ram_kb == 256) {
        roms.basic_lo = load_rom(params, "b256.basic_lo", 0x2000);
        roms.basic_hi = load_rom(params, "b256.basic_hi", 0x2000);
      } else {
        roms.basic_lo = load_rom(params, "b128.basic_lo", 0x2000);
        roms.basic_hi = load_rom(params, "b128.basic_hi", 0x2000);
      }
      roms.kernal = load_rom(params, "kernal", 0x2000);
      roms.charom = load_rom(params, model_.hp ? "char_hp" : "char", 0x1000);
    }
    machine_ = std::make_unique<Machine>(model_, std::move(roms), &ieee_);
    build_controller();
    bus_domain_ = std::make_unique<BusDomain>(*machine_);
    ramp_ = std::make_unique<ByteSpanDomain>("Main RAM", machine_->ram());
    auto video = machine_->video_ram();
    if (model_.p500) {
      video = video.first(0x400);
    }
    video_domain_ = std::make_unique<ByteSpanDomain>("Video RAM", video);
    domains_[domain_count_++] = bus_domain_.get();
    domains_[domain_count_++] = ramp_.get();
    domains_[domain_count_++] = video_domain_.get();
    if (model_.p500) {
      color_domain_ = std::make_unique<ByteSpanDomain>("Colour RAM", machine_->color_ram());
      domains_[domain_count_++] = color_domain_.get();
    }
    put_settings(params.settings);
    printer_ = params.sync_settings.get_bool("printer");
    machine_->set_printer(printer_);
  }

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  [[nodiscard]] FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    const bool reset = input.pressed(reset_button_);
    const bool power = input.pressed(power_button_);
    if (power && !power_held_) {
      power_on();
    } else if (reset && !reset_held_) {
      reset_board();
    }
    power_held_ = power;
    reset_held_ = reset;

    MachineInput mi;
    for (const auto& bind : key_binds_) {
      if (input.pressed(bind.button)) {
        mi.key_columns[bind.row] |= static_cast<std::uint8_t>(1u << bind.bit);
      }
    }
    const bool lock = input.pressed(shift_lock_button_);
    if (lock && !shift_lock_held_) {
      shift_lock_on_ = !shift_lock_on_;
    }
    shift_lock_held_ = lock;
    mi.shift_lock = shift_lock_on_;
    for (std::size_t j = 0; j < 2; ++j) {
      for (std::size_t b = 0; b < 5; ++b) {
        if (input.pressed(joy_buttons_[j][b])) {
          mi.joystick[j] |= static_cast<std::uint8_t>(1u << b);
        }
      }
    }
    machine_->set_input(mi);
    const auto result = machine_->run_frame(flags);
    ++counters_.frame;
    counters_.is_lag = result.lagged;
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    return result;
  }

  [[nodiscard]] VideoView video() const override {
    return {machine_->picture(),
            machine_->picture_width(),
            machine_->picture_height(),
            machine_->picture_width(),
            machine_->virtual_width(),
            machine_->virtual_height(),
            machine_->rows_per_line()};
  }
  [[nodiscard]] AudioView audio() const override { return {machine_->audio()}; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return machine_->printed(); }
  [[nodiscard]] Rational refresh_rate() const override { return machine_->refresh_rate(); }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& settings) override {
    if (!model_.p500) {
      machine_->set_ink_color(phosphor_colour(settings.get_string("phosphor")));
    }
  }

  void sync_state(StateArchive& ar) override {
    ar.section("cbm2", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.sync("PowerHeld", power_held_);
      ar.sync("ResetHeld", reset_held_);
      ar.sync("ShiftLockOn", shift_lock_on_);
      ar.sync("ShiftLockHeld", shift_lock_held_);
      machine_->sync_state(ar);
      ar.section("drives", 1, [&] {
        disks_.sync_state(ar, "CBM-II drive 8");
        for (auto& entry : disks_.entries()) {
          auto changed = entry.value.changed;
          ar.sync("Changed", changed);
          if (changed) {
            auto image = entry.value.image;
            ar.sync_vector("Image", image);
            if (ar.is_reading()) {
              auto original = std::move(entry.value.original);
              auto ext = entry.value.ext;
              entry.value = cbm2::read_disk(image, "disk." + ext);
              entry.value.original = std::move(original);
              entry.value.changed = true;
            }
          } else if (ar.is_reading() && entry.value.changed) {
            auto ext = entry.value.ext;
            entry.value = cbm2::read_disk(entry.value.original, "disk." + ext);
          }
        }
        if (ar.is_reading()) {
          machine_->rebind_disk(disks_.current_entry() ? &disks_.current_entry()->value : nullptr);
        }
        machine_->sync_ieee(ar);
      });
      if (ar.is_reading() && disks_.current_entry()) {
        machine_->rebind_disk(&disks_.current_entry()->value);
      }
    });
  }

  // ---- debugging ----
  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& cpu = machine_->cpu();
    return {{"A", cpu.A, 8},      {"X", cpu.X, 8},  {"Y", cpu.Y, 8},         {"S", cpu.S, 8},
            {"P", cpu.P, 8},      {"PC", cpu.PC, 16}, {"BI", cpu.bank_i(), 4}, {"BY", cpu.bank_y(), 4}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& cpu = machine_->cpu();
    auto v = static_cast<std::uint8_t>(value);
    if (name == "A") {
      cpu.A = v;
    } else if (name == "X") {
      cpu.X = v;
    } else if (name == "Y") {
      cpu.Y = v;
    } else if (name == "S") {
      cpu.S = v;
    } else if (name == "P") {
      cpu.P = v;
    } else if (name == "BI") {
      cpu.set_bank_i(v);
    } else if (name == "BY") {
      cpu.set_bank_y(v);
    } else if (name == "PC") {
      const auto pc = static_cast<std::uint16_t>(value);
      cpu.jump(pc, machine_->peek_cpu(pc));
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return machine_->cycles(); }
  [[nodiscard]] std::string cpu_name() const override { return "6509"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto d = devices::disassemble_m6502(
        static_cast<std::uint16_t>(address), [this](std::uint16_t a) { return machine_->peek_cpu(a); },
        devices::M6502Variant::Nmos6502);
    return {std::move(d.text), d.length};
  }
  [[nodiscard]] std::string trace_header() const override {
    return "6509: PC, instruction, A, X, Y, S, P, BI, BY, cycles";
  }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    machine_->set_trace_sink(std::move(sink));
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    machine_->set_exec_hook(std::move(hook));
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    machine_->set_step_hook(std::move(hook));
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    machine_->set_port_write_hook(std::move(hook));
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    machine_->set_ram_access_hook(std::move(hook));
    return true;
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return cbm2::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"cbm2"}; }

private:
  struct KeyBind {
    std::size_t button = 0;
    std::uint8_t row = 0, bit = 0;
  };

  void build_controller() {
    for (const auto& key : cbm2::kKeys) {
      const auto index = controller_def_.add_button(key.control, "Keyboard");
      key_binds_.push_back({index, static_cast<std::uint8_t>(key.row), static_cast<std::uint8_t>(key.bit)});
    }
    shift_lock_button_ = controller_def_.add_button(cbm2::kShiftLockControl, "Keyboard");
    static constexpr std::array<const char*, 5> kPadNames{"Up", "Down", "Left", "Right", "Fire"};
    for (std::size_t j = 0; j < 2; ++j) {
      for (std::size_t b = 0; b < 5; ++b) {
        joy_buttons_[j][b] = controller_def_.add_button(
            "P" + std::to_string(j + 1) + " " + kPadNames[b], "Joystick");
      }
    }
    reset_button_ = controller_def_.add_button("Reset", "Machine");
    power_button_ = controller_def_.add_button("Power", "Machine");
  }

  void power_on() {
    machine_->power_on();
    machine_->set_printer(printer_);
    machine_->mount_disk(disks_.current_entry() ? &disks_.current_entry()->value : nullptr);
    shift_lock_on_ = false;
    shift_lock_held_ = false;
    power_held_ = false;
    reset_held_ = false;
  }

  void reset_board() {
    machine_->reset();
    machine_->set_printer(printer_);
    machine_->mount_disk(disks_.current_entry() ? &disks_.current_entry()->value : nullptr);
  }

  // ---- MediaBay ----
  [[nodiscard]] std::span<const MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot != 0) {
      throw std::runtime_error("Unknown CBM-II media slot");
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    auto disk = cbm2::read_disk(image, name);
    const auto index = disks_.add(std::move(name), hash, std::move(disk));
    machine_->rebind_disk(disks_.current_entry() ? &disks_.current_entry()->value : nullptr);
    if (!current(0)) {
      select(0, index);
    }
    return index;
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot != 0 || index == disks_.current()) {
      return;
    }
    disks_.set_current(index);
    machine_->mount_disk(disks_.current_entry() ? &disks_.current_entry()->value : nullptr);
  }
  void remove(std::size_t slot, std::size_t index) override {
    if (slot != 0) {
      return;
    }
    if (current(0) == index) {
      select(0, std::nullopt);
    }
    disks_.remove(index);
    machine_->rebind_disk(disks_.current_entry() ? &disks_.current_entry()->value : nullptr);
  }
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    return slot == 0 ? disks_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    return slot == 0 ? disks_.current() : std::nullopt;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    return slot == 0 && disks_.current() ? std::optional(false) : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot != 0 || index >= disks_.entries().size() || !disks_.entries()[index].value.changed) {
      return std::nullopt;
    }
    const auto& disk = disks_.entries()[index].value;
    return Written{disk.image, disk.ext};
  }

  [[nodiscard]] bool light_on() const override { return machine_->ieee_active(); }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }
  [[nodiscard]] std::vector<Drive> drives() const override {
    return {{"5.25inch", machine_->ieee_active(), disks_.current().has_value()}};
  }

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    return {domains_.data(), domain_count_};
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return ramp_.get(); }
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::DriveActivity:
      return static_cast<DriveActivity*>(this);
    case ServiceId::Printer:
      return printer_ ? static_cast<Printer*>(this) : nullptr;
    default:
      return nullptr;
    }
  }

  Model model_;
  ControllerDefinition controller_def_;
  IeeeDrive ieee_;
  std::unique_ptr<Machine> machine_;
  std::vector<KeyBind> key_binds_;
  std::size_t shift_lock_button_ = 0;
  std::array<std::array<std::size_t, 5>, 2> joy_buttons_{};
  std::size_t reset_button_ = 0, power_button_ = 0;
  bool shift_lock_on_ = false, shift_lock_held_ = false;
  bool power_held_ = false, reset_held_ = false;
  bool printer_ = true;
  FrameCounters counters_;
  const std::array<MediaSlot, 1> slots_{{
      {"drive_8", "IEEE-488 Drive 8", {"d64", "d80", "d82"}},
  }};
  MediaQueue<Disk> disks_;
  std::unique_ptr<BusDomain> bus_domain_;
  std::unique_ptr<ByteSpanDomain> ramp_, video_domain_, color_domain_;
  std::array<MemoryDomain*, 4> domains_{};
  std::size_t domain_count_ = 0;
};

class Factory final : public CoreFactory {
public:
  Factory() {
    std::vector<SettingOption> models;
    for (const auto& model : kModels) {
      models.push_back({model.id, model.label});
    }
    sync_.add_enum("model", "Model",
                   "The Commodore CBM-II to emulate: the 80-column B128 and B256, their European versions "
                   "the CBM 610 and 620, the high-profile B128-80HP and CBM 710/720, and the 40-column VIC-II "
                   "P500 (NTSC or PAL).",
                   "B128", std::move(models));
    sync_.add_bool("printer", "Printer",
                   "A serial printer on the 6551 ACIA. Bytes sent by the machine are kept in a print job.", true);
    settings_.add_enum("phosphor", "Phosphor",
                       "The colour of the 80-column machines' characters (the P500 shows the VIC-II's colours).",
                       "Green", {{"Green", "Green"}, {"Amber", "Amber"}, {"White", "White"}});

    const auto add = [&](std::string_view id, std::string description, bool required, std::string file,
                         std::uint64_t size, std::string sha1) {
      firmware_.push_back({"cbm2." + std::string(id), std::move(description), required,
                           {{std::move(sha1), size, std::move(file)}}});
    };
    add("b128.basic_lo", "B128/CBM 610 BASIC, low 8K (901243-04a)", true,
        "b500_b128_901243-04a.u59", 0x2000, "08d333208060ee2ce84d4532028d94f71c016b96");
    add("b128.basic_hi", "B128/CBM 610 BASIC, high 8K (901242-04a)", true,
        "b500_b128_901242-04a.u60", 0x2000, "7c6de17d46a3343dc597d9b9519cf63037b31908");
    add("b256.basic_lo", "B256/CBM 620 BASIC, low 8K (901241-03)", false,
        "b500_b256_901241-03.u59", 0x2000, "2d46be2cd89594b718cdd0a86d51b6f628343f42");
    add("b256.basic_hi", "B256/CBM 620 BASIC, high 8K (901240-03)", false,
        "b500_b256_901240-03.u60", 0x2000, "0d7f77746290afba8d0abeb87c9caab9a3ad89ce");
    add("kernal", "B-series KERNAL (901244-04a)", true,
        "b500_b128_901244-04a.u61", 0x2000, "abb26418b9e1614a8f52bdeee0822d4a96071439");
    add("char", "80-column character generator (901237-01)", true,
        "b500_901237-01.u25", 0x1000, "e63bf18da48e5a53c99ef127c1ae721333d1d102");
    add("char_hp", "High-profile character generator (901232-01)", false,
        "b128hp_901232-01.u25", 0x1000, "e7f3cbc8e282f79a00c3e95d75c8d725ee3c6287");
    add("p500.basic_lo", "P500 BASIC, low 8K (901236-02)", false,
        "p500_901236-02.u84", 0x2000, "f50240407bade901144f7e9f489fa9c607834eca");
    add("p500.basic_hi", "P500 BASIC, high 8K (901235-02)", false,
        "p500_901235-02.u83", 0x2000, "1b9a55f12f8cf025754d8029cc5324b474c35841");
    add("p500.kernal", "P500 KERNAL (901234-02)", false,
        "p500_901234-02.u82", 0x2000, "097197d4d08e0b82e0466a5f1fbd49a24f3d2523");
    add("p500.char", "P500 character generator (901225-01)", false,
        "p500_901225-01.u76", 0x1000, "adc7c31e18c7c7413d54802ef2f4193da14711aa");
  }

  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Commodore ");
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override { return info_; }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "MOS 6509 (a 6502), 2 MHz", "Motorola 6845 CRTC", "MOS SID 6581", "128K", "5.25-inch disk, cartridge"},
        {"B256|CBM620|CBM720", "", "", "", "256K", ""},
        {"P500|P500P", "MOS 6509 (a 6502), 1 MHz", "MOS VIC-II 6567", "", "", ""},
        {"P500P", "", "MOS VIC-II 6569", "", "", ""},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_; }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_; }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override { return firmware_; }

  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key F1", "F1"},
        {"Key F2", "F2"},
        {"Key F3", "F3"},
        {"Key F4", "F4"},
        {"Key F5", "F5"},
        {"Key F6", "F6"},
        {"Key F7", "F7"},
        {"Key F8", "F8"},
        {"Key F9", "F9"},
        {"Key F10", "F10"},
        {"Key KP ?", "Insert"},
        {"Key Left Shift", "Left Shift"},
        {"Key Right Shift", "Right Shift"},
        {"Key Shift Lock", "CapsLock"},
        {"Key Return", "Return"},
        {"Key Space", "Space"},
        {"Key Esc", "Esc"},
        {"Key Tab", "Tab"},
        {"Key Ctrl", "Left Ctrl"},
        {"Key C=", "Right Ctrl"},
        {"Key CLR/HOME", "Home"},
        {"Key INS/DEL", "Backspace"},
        {"Key RUN/STOP", "End"},
        {"Key NORM/GRAPH", "Page Up"},
        {"Key OFF/RVS", "Left Alt"},
        {"Key Up Arrow", "Up"},
        {"Key Down Arrow", "Down"},
        {"Key Left Arrow", "Left"},
        {"Key Right Arrow", "Right"},
        {"Key Semicolon", ";"},
        {"Key Slash", "/, Keypad /"},
        {"Key Minus", "-"},
        {"Key Equals", "="},
        {"Key Left Bracket", "["},
        {"Key Right Bracket", "]"},
        {"Key Apostrophe", "'"},
        {"Key Pound", "\\"},
        {"Key Pi", "NonUSBackslash"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key KP .", "Keypad ."},
        {"Key KP 00", "Keypad 00"},
        {"Key KP CE", "Keypad Clear"},
        {"Key KP /", "Keypad /"},
        {"Key KP *", "Keypad *"},
        {"Key KP -", "Keypad -"},
        {"Key KP +", "Keypad +"},
        {"Key KP Enter", "Keypad Enter"},
    };
    for (char c = 'A'; c <= 'Z'; ++c) {
      b["Key " + std::string(1, c)] = std::string(1, c);
    }
    for (char c = '0'; c <= '9'; ++c) {
      const std::string d(1, c);
      b["Key " + d] = d;
      b["Key KP " + d] = "Keypad " + d;
    }
    static constexpr std::array<const char*, 5> kPadNames{"Up", "Down", "Left", "Right", "Fire"};
    for (std::size_t j = 0; j < 2; ++j) {
      const std::string n = std::to_string(j + 1);
      const std::string pad = j == 0 ? "Pad2 " : "Pad1 ";
      for (std::size_t k = 0; k < 5; ++k) {
        if (k < 4) {
          b["P" + n + " " + kPadNames[k]] =
              pad + kPadNames[k] + ", " + pad + "LStick" + kPadNames[k];
        } else {
          b["P" + n + " Fire"] = pad + "A";
        }
      }
    }
    return b;
  }

  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Cbm2Core>(params);
  }

private:
  CoreInfo info_{"cbm2",
                 "CBM-II",
                 "Commodore CBM-II",
                 "Commodore CBM-II",
                 "Vitrine contributors",
                 "Commodore's CBM-II range: the B128 and B256, CBM 610/620, B128-80HP and CBM 710/720 "
                 "80-column machines, and the 40-column VIC-II P500.",
                 "Commodore", 1982};
  SettingsSchema sync_, settings_;
  std::vector<FirmwareRequirement> firmware_;
};

} // namespace

const emu::CoreFactory& cbm2_factory() {
  static const Factory factory;
  return factory;
}

} // namespace vitrine::cores
