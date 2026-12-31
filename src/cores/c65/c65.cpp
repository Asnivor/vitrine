// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/c65/c65.h"

#include "common/hash.h"
#include "cores/c64/c64.h"
#include "cores/c64/cartridge.h"
#include "cores/c64/keyboard.h"
#include "cores/c64/tape_media.h"
#include "cores/c65/machine.h"
#include "cores/c65/osk.h"
#include "devices/cpu/csg4510/csg4510_disassembler.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/d81/d81.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/media/gcr_disk.h"
#include "emu/media_queue.h"
#include "emu/services.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <functional>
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
using namespace c65;

struct ExtraKey {
  const char* control;
  const char* binding;
};

// The C65's own keys: its ninth column (C8) from row 0 to row 7, then those that aren't in the matrix.
constexpr std::array kExtraKeys{
    ExtraKey{"Key No Scroll", "ScrollLock"}, ExtraKey{"Key Tab", "Tab"},
    ExtraKey{"Key Alt", "Right Alt"},        ExtraKey{"Key Help", "Page Up"},
    ExtraKey{"Key F9", "Right Alt+9"},       ExtraKey{"Key F11", "Right Alt+0"},
    ExtraKey{"Key F13", "Right Alt+-"},      ExtraKey{"Key Esc", "`"},
    ExtraKey{"Key Caps Lock", "CapsLock"},   ExtraKey{"Key Cursor Up", "Up"},
    ExtraKey{"Key Cursor Left", "Left"},
};
constexpr unsigned kMatrixKeys = 8, kCapsLock = 8, kCursorUp = 9, kCursorLeft = 10;

constexpr std::array kDirections{"Up", "Down", "Left", "Right", "Fire"};
constexpr unsigned kBaseKeys = static_cast<unsigned>(c64::kKeys.size());
constexpr unsigned kKeys = kBaseKeys + static_cast<unsigned>(kExtraKeys.size());

enum Button : unsigned { Power = kKeys, Reset, Freeze, Joysticks, ButtonCount = Joysticks + 10 };
enum Slot : std::size_t { InternalDisk, SerialDisk, Cartridge, Program, SlotCount };

// ---- the system ROMs ----

struct RomVersion {
  const char* id;  // the setting's value, and the end of the firmware's id
  const char* label;
  const char* sha1;
  std::uint32_t size;
  devices::F018::Revision dma;
};

using DmaRevision = devices::F018::Revision;
constexpr std::uint32_t kRomSize = 0x20000, kEarlyRomSize = 0x10000;
// The DMA controller goes with the ROM: up to 910429 the ROMs' lists are the first F018's, of eleven bytes.
constexpr std::array kRoms{
    RomVersion{"911001", "V0.9B.911001 (C65)", "129b9a2611edaebaa028ac3e3f444927c8b1fc5d", kRomSize, DmaRevision::F018B},
    RomVersion{"911001-bobek", "V0.9B.911001, without the demo in its spare space",
               "fcad6302e315bc84d9ddc2766ea00f08a6237383", kRomSize, DmaRevision::F018B},
    RomVersion{"910828", "V0.9B.910828 (C64DX)", "b63d970727a2b8da72a0a8e234f3c30a20cbcb26", kRomSize,
               DmaRevision::F018B},
    RomVersion{"910725", "V0.9B.910722 (C64DX)", "0e2ffda542eb813ff2af18d02e70be78b5d66690", kRomSize,
               DmaRevision::F018B},
    RomVersion{"910626", "V0.9B.910626 (C64DX)", "07c185b3bc58410183422f7ac13a37ddd330881b", kRomSize,
               DmaRevision::F018B},
    RomVersion{"910624", "V0.9B.910624 (C64DX)", "fcc21fe6efdb38fce85c2550cd50b6bd5b662897", kRomSize,
               DmaRevision::F018B},
    RomVersion{"910523", "V0.9B.910523 (C64DX)", "e453a8e7e5b95de65a70952e9d48012191e1b3e7", kRomSize,
               DmaRevision::F018B},
    RomVersion{"910429", "V0.9B.910429 (C64DX)", "c3b05665684f74adbe33052a2d10170a1063ee7d", kRomSize,
               DmaRevision::F018},
    RomVersion{"910111", "V0.9.910111 (C65, 390488-01)", "71c05f098eff29d306b0170e2c1cdeadb1a5f206", kRomSize,
               DmaRevision::F018},
    RomVersion{"6ep1", "AER.6EP1 (C65, 1990, 64K)", "0d88fc439076e279f379c502b45ca6ebf543f6bc", kEarlyRomSize,
               DmaRevision::F018},
};

// The 64K ROM of 1990 fills the upper half of the space: the C65's own code is at its addresses there, and is what a machine
// without a map shows. The C64's BASIC and Kernal are in its lower half, and the ROM goes to C64 mode by mapping them in
// (MAP, then a jump through the reset vector). Worked out from the ROM.
constexpr RomLayout kEarlyLayout{0x30000, 0x3A000, 0x3E000, 0x3D000, 0x33000, 0x3C000};

[[nodiscard]] const RomVersion& rom_version(std::string_view id) {
  const auto found = std::ranges::find_if(kRoms, [&](const RomVersion& rom) { return id == rom.id; });
  return found != kRoms.end() ? *found : kRoms.front();
}

// ---- a program put into memory ----

constexpr std::uint16_t kBasic2Start = 0x0801, kBasic10Start = 0x2001;
constexpr std::uint16_t kBasic10TextTop = 0x82;  // the end of the program (as Xemu's notes on injecting one have it)
constexpr std::uint16_t kLoadEnd = 0xAE;
constexpr std::array<std::size_t, 3> kBasic2Pointers{0x2D, 0x2F, 0x31};  // the variables', arrays' and their end
constexpr int kKeyFrames = 4;  // down, and as many up
struct MatrixKey {
  std::uint8_t column, row;
};
constexpr std::array kRunKeys{MatrixKey{2, 1}, MatrixKey{3, 6}, MatrixKey{4, 7}, MatrixKey{0, 1}};  // RUN, RETURN
constexpr MatrixKey kCommodoreKey{7, 5};

class BusDomain final : public MemoryDomain {
public:
  explicit BusDomain(Machine& board) : board_(board) {}
  [[nodiscard]] std::string_view name() const override { return "System Bus"; }
  [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
    return board_.peek(static_cast<std::uint16_t>(address));
  }
  void poke(std::uint64_t address, std::uint8_t value) override {
    board_.poke(static_cast<std::uint16_t>(address), value);
  }

private:
  Machine& board_;
};

class C65Core final : public Core,
                      public MemoryDomains,
                      public Debuggable,
                      public Disassembler,
                      public Tracer,
                      public ExecHooks,
                      public OnScreenKeyboard,
                      public MediaBay,
                      public DriveActivity,
                      public DriveLight,
                      public DiskInfo {
public:
  C65Core(Config config, const SettingsValues& settings) : machine_(std::move(config)) {
    for (const auto& key : c64::kKeys) {
      controller_.add_button(key.control, "Keyboard");
    }
    for (const auto& key : kExtraKeys) {
      controller_.add_button(key.control, "Keyboard");
    }
    controller_.add_button("Power", "Machine");
    controller_.add_button("Reset", "Machine");
    controller_.add_button("Freeze", "Cartridge");
    for (int port = 1; port <= 2; ++port) {
      for (const auto* direction : kDirections) {
        controller_.add_button("P" + std::to_string(port) + " " + direction, "Joystick");
      }
    }
    slots_ = {{"disk", "Internal drive (8)", devices::disk_extensions_1581()},
              {"serial", machine_.drive1581 ? "Commodore 1581" : "Commodore 1541",
               machine_.drive1581 ? devices::disk_extensions_1581() : std::vector<std::string>{"d64", "g64"}},
              {"cartridge", "C64 cartridge", {"crt", "bin"}},
              {"program", "Quick-load program", {"prg", "p00"}}};
    domains_ = {&bus_, &bank0_, &bank1_};
    if (!machine_.expansion.empty()) {
      expansion_domain_.emplace("Expansion RAM", std::span(machine_.expansion));
      domains_.push_back(&*expansion_domain_);
    }
    pixels_.resize(static_cast<std::size_t>(devices::Vic3::kWidth) * 2 * devices::Vic3::kMaxRows * 2);
    put_settings(settings);
    render();
  }

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    const auto pressed = [&](unsigned button) { return input.pressed(button) && !previous_[button]; };
    read_keyboard(input);
    if (pressed(Power)) {
      machine_.power_on();
    } else if (pressed(Reset)) {
      machine_.reset();
    }
    if (pressed(Freeze) && machine_.cart) {
      machine_.cart->press_freeze();
    }
    for (unsigned i = 0; i < ButtonCount; ++i) {
      previous_[i] = input.pressed(i) ? 1 : 0;
    }
    program_keys();
    const unsigned cycles = machine_.frame();
    load_program();
    if (machine_.drive1541) {
      serial_steps_ += static_cast<std::uint64_t>(machine_.drive1541->take_steps());
      serial_bumps_ += machine_.drive1541->take_bump() ? 1 : 0;
    }
    ++counters_.frame;
    counters_.is_lag = !machine_.input_read;
    counters_.lag_count += counters_.is_lag ? 1 : 0;
    if (flags.render_video) {
      render();
    }
    audio_size_ = 0;
    if (flags.render_audio) {
      mix();
    }
    return {counters_.is_lag, cycles};
  }

  [[nodiscard]] VideoView video() const override {
    // a dot lasts 1.75 periods of the 14.3 MHz clock (8.18 MHz) in NTSC, 1.746 (8.12 MHz) in PAL: its shape is 0.75
    // and 0.91, against square pixels' 6.14 and 7.375 MHz
    const int rows = machine_.vic.rows();
    const int dots = devices::Vic3::kWidth / 2;
    const int virtual_width = machine_.pal() ? dots * 91 / 50 : dots * 3 / 2;
    return {pixels_.data(), width_, height_, width_, virtual_width, rows * 2, height_ / rows};
  }

  [[nodiscard]] AudioView audio() const override { return {{stereo_.data(), static_cast<std::size_t>(audio_size_)}}; }
  [[nodiscard]] Rational refresh_rate() const override {
    // (with interlace on, every other field is a line longer)
    return {machine_.master_hz(),
            2 * static_cast<std::uint64_t>(machine_.vic.clocks_per_line() * machine_.vic.lines_per_field())};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues& settings) override { mono_ = settings.get_string("sound") == "mono"; }

  void sync_state(StateArchive& ar) override {
    ar.section("C65", 1, [&] {
      ar.sync("Frame", counters_.frame);
      ar.sync("Lag count", counters_.lag_count);
      ar.sync("Lag", counters_.is_lag);
      ar.sync_array("Previous input", std::span(previous_));
      ar.sync("Shift lock", shift_lock_);
      ar.sync("Serial steps", serial_steps_);
      ar.sync("Serial bumps", serial_bumps_);
      sync_queue(ar, disks_, InternalDisk);
      for (auto& entry : disks_.entries()) {
        entry.value->sync_writes(ar);
      }
      sync_queue(ar, serial_mfm_, SerialDisk);
      for (auto& entry : serial_mfm_.entries()) {
        entry.value->sync_writes(ar);
      }
      sync_queue(ar, serial_gcr_, SerialDisk);
      for (auto& entry : serial_gcr_.entries()) {
        entry.value->sync_writes(ar);
      }
      sync_queue(ar, cartridges_, Cartridge);
      programs_.sync_state(ar, slots_[Program].id);
      ar.sync("Program pending", program_pending_);
      ar.sync("Program keys", program_key_);
      machine_.sync_state(ar);
    });
    if (ar.is_reading()) {
      audio_size_ = 0;
      render();
    }
  }

  // ---- debugging ----

  [[nodiscard]] std::span<MemoryDomain* const> domains() override { return domains_; }
  [[nodiscard]] MemoryDomain* main_memory() override { return &bank0_; }
  [[nodiscard]] std::string cpu_name() const override { return "4510"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] std::uint64_t total_cycles() const override { return machine_.cpu_cycles; }

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& cpu = machine_.cpu;
    return {{"A", cpu.A, 8}, {"X", cpu.X, 8}, {"Y", cpu.Y, 8},   {"Z", cpu.Z, 8},
            {"B", cpu.B, 8}, {"P", cpu.P, 8}, {"SP", cpu.SP, 16}, {"PC", cpu.PC, 16}};
  }

  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& cpu = machine_.cpu;
    if (name == "PC") {
      cpu.PC = static_cast<std::uint16_t>(value);
      return true;
    }
    if (name == "SP") {
      cpu.SP = static_cast<std::uint16_t>(value);
      return true;
    }
    constexpr std::array<std::string_view, 6> kNames{"A", "X", "Y", "Z", "B", "P"};
    const std::array targets{&cpu.A, &cpu.X, &cpu.Y, &cpu.Z, &cpu.B, &cpu.P};
    for (std::size_t i = 0; i < kNames.size(); ++i) {
      if (kNames[i] == name) {
        *targets[i] = static_cast<std::uint8_t>(value);
        return true;
      }
    }
    return false;
  }

  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto result = devices::disassemble_csg4510(static_cast<std::uint16_t>(address),
                                               [this](std::uint16_t a) { return machine_.peek(a); });
    return {std::move(result.text), result.length};
  }

  [[nodiscard]] std::string trace_header() const override { return "4510 instruction, its 20-bit address, registers"; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    trace_ = std::move(sink);
    update_instruction_hook();
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_ = std::move(hook);
    update_instruction_hook();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_ = std::move(hook);
    update_instruction_hook();
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    machine_.port_write = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    machine_.ram_access = std::move(hook);
    return true;
  }

  // ---- the keyboard ----

  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"c65"}; }
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return c65::keyboard_rows(); }

  // ---- media ----

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    std::size_t index = 0;
    switch (slot) {
    case InternalDisk: {
      auto disk = mfm_disk(image, name);
      index = disks_.add(std::move(name), hash, std::move(disk));
      break;
    }
    case SerialDisk:
      if (machine_.drive1581) {
        auto disk = mfm_disk(image, name);
        index = serial_mfm_.add(std::move(name), hash, std::move(disk));
      } else if (machine_.drive1541) {
        index = serial_gcr_.add(std::move(name), hash,
                                std::make_shared<devices::GcrDisk>(devices::load_gcr_disk(image)));
      } else {
        throw std::runtime_error("No drive is fitted to the serial bus: choose one in the machine's settings");
      }
      break;
    case Cartridge:
      (void)c64::Cartridge::from_image(image);  // (throws for an image that isn't one)
      index = cartridges_.add(std::move(name), hash, std::move(image));
      break;
    case Program: {
      auto files = c64::program_files(image, name);
      if (files.empty() || files.front().data.empty()) {
        throw std::runtime_error("The program file is empty");
      }
      index = programs_.add(std::move(name), hash, std::move(files.front()));
      break;
    }
    default: throw std::runtime_error("The C65 has no such media slot");
    }
    if (!current(slot) || slot == Program) {
      select(slot, index);
    }
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    switch (slot) {
    case InternalDisk: disks_.set_current(index); break;
    case SerialDisk:
      if (machine_.drive1581) {
        serial_mfm_.set_current(index);
      } else {
        serial_gcr_.set_current(index);
      }
      break;
    case Cartridge: cartridges_.set_current(index); break;
    case Program:
      programs_.set_current(index);
      program_pending_ = index.has_value();
      program_key_ = 0;
      if (program_pending_ && programs_.current_entry()->value.load == kBasic2Start) {
        machine_.power_on();  // into C64 mode, with the Commodore key held
      }
      return;
    default: return;
    }
    mount(slot);
    if (slot == Cartridge) {
      machine_.power_on();
    }
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (current(slot) == index) {
      select(slot, std::nullopt);
    }
    switch (slot) {
    case InternalDisk: disks_.remove(index); break;
    case SerialDisk:
      if (machine_.drive1581) {
        serial_mfm_.remove(index);
      } else {
        serial_gcr_.remove(index);
      }
      break;
    case Cartridge: cartridges_.remove(index); break;
    case Program: programs_.remove(index); break;
    default: break;
    }
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    switch (slot) {
    case InternalDisk: return disks_.names();
    case SerialDisk: return machine_.drive1581 ? serial_mfm_.names() : serial_gcr_.names();
    case Cartridge: return cartridges_.names();
    case Program: return programs_.names();
    default: return {};
    }
  }

  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    switch (slot) {
    case InternalDisk: return disks_.current();
    case SerialDisk: return machine_.drive1581 ? serial_mfm_.current() : serial_gcr_.current();
    case Cartridge: return cartridges_.current();
    case Program: return programs_.current();
    default: return std::nullopt;
    }
  }

  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    if (const auto* disk = mfm_in(slot)) {
      return disk->write_protected;
    }
    if (const auto* entry = serial_gcr_.current_entry(); slot == SerialDisk && entry != nullptr) {
      return entry->value->write_protected;
    }
    return std::nullopt;
  }

  bool set_write_protected(std::size_t slot, bool on) override {
    if (auto* disk = mfm_in(slot)) {
      disk->write_protected = on;
      return true;
    }
    if (auto* entry = serial_gcr_.current_entry(); slot == SerialDisk && entry != nullptr) {
      entry->value->write_protected = on;
      return true;
    }
    return false;
  }

  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return slot == InternalDisk || (slot == SerialDisk && machine_.drive1581) ? devices::merge_flux_streams(files)
                                                                              : std::nullopt;
  }

  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    const auto& media = slot == InternalDisk ? disks_ : serial_mfm_;
    if (slot == InternalDisk || (slot == SerialDisk && machine_.drive1581)) {
      if (index >= media.size() || !media.entries()[index].value->has_writes()) {
        return std::nullopt;
      }
      const devices::FluxDisk& disk = *media.entries()[index].value;
      return devices::written_1581_disk(disk, media.entries()[index].name);
    }
    if (slot == SerialDisk && index < serial_gcr_.size() && serial_gcr_.entries()[index].value->dirty) {
      return Written{devices::to_g64(*serial_gcr_.entries()[index].value), "g64"};
    }
    return std::nullopt;
  }

  // ---- the drives, for the front end ----

  [[nodiscard]] std::vector<Drive> drives() const override {
    std::vector<Drive> result{
        {"3.5inch", machine_.drive.motor_on, machine_.drive.disk != nullptr, machine_.drive.steps_taken, 3, 0}};
    if (machine_.drive1541) {
      result.push_back({"1541", machine_.drive1541->motor(), serial_gcr_.current().has_value(), serial_steps_, 12,
                        serial_bumps_});
    } else if (machine_.drive1581) {
      result.push_back({"3.5inch", machine_.drive1581->motor(), serial_mfm_.current().has_value(),
                        machine_.drive1581->steps_taken(), 3, 0});
    }
    return result;
  }

  [[nodiscard]] bool light_on() const override {
    return machine_.fdc.led() || (machine_.drive1541 && machine_.drive1541->led()) ||
           (machine_.drive1581 && machine_.drive1581->led());
  }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

  [[nodiscard]] int disk_drives() const override { return 1; }
  [[nodiscard]] DiskInfo::Live disk_live(int /*drive*/) const override {
    return {machine_.drive.current_cylinder(), machine_.drive.motor_on};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int /*drive*/) const override {
    const auto* entry = disks_.current_entry();
    if (entry == nullptr) {
      return std::nullopt;
    }
    const devices::FluxDisk& disk = *entry->value;
    if (&disk != report_disk_ || disk.changes() != report_changes_) {
      report_disk_ = &disk;
      report_changes_ = disk.changes();  // (read again once the machine has written to it)
      report_ = devices::disk_info_report(devices::analyse_disk(disk), entry->name);
    }
    return report_;
  }

protected:
  void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
    case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
    case ServiceId::Tracer: return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
    case ServiceId::OnScreenKeyboard: return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::MediaBay: return static_cast<MediaBay*>(this);
    case ServiceId::DriveActivity: return static_cast<DriveActivity*>(this);
    case ServiceId::DriveLight: return static_cast<DriveLight*>(this);
    case ServiceId::DiskInfo: return static_cast<DiskInfo*>(this);
    default: return nullptr;
    }
  }

private:
  using MfmQueue = MediaQueue<std::shared_ptr<devices::FluxDisk>>;

  void hold(MatrixKey key) { machine_.keyboard[key.column] |= static_cast<std::uint8_t>(1 << key.row); }

  void read_keyboard(const InputFrame& input) {
    constexpr MatrixKey kLeftShift{1, 7}, kRightShift{6, 4}, kVertical{0, 7}, kHorizontal{0, 2};
    machine_.keyboard.fill(0);
    machine_.restore = false;
    for (unsigned i = 0; i < kBaseKeys; ++i) {
      if (!input.pressed(i)) {
        continue;
      }
      const auto& key = c64::kKeys[i];
      if (key.column >= 0) {
        hold({static_cast<std::uint8_t>(key.column), static_cast<std::uint8_t>(key.row)});
      } else if (key.row == c64::kRestore) {
        machine_.restore = true;
      } else if (key.row == c64::kShiftLock && previous_[i] == 0) {
        shift_lock_ = !shift_lock_;
      }
    }
    if (shift_lock_) {
      hold(kLeftShift);
    }
    for (unsigned i = 0; i < kMatrixKeys; ++i) {
      if (input.pressed(kBaseKeys + i)) {
        hold({8, static_cast<std::uint8_t>(i)});
      }
    }
    if (input.pressed(kBaseKeys + kCapsLock) && previous_[kBaseKeys + kCapsLock] == 0) {
      machine_.caps_lock = !machine_.caps_lock;
    }
    // cursor up and left are the C64's keys with the right shift, on one contact
    if (input.pressed(kBaseKeys + kCursorUp)) {
      hold(kRightShift);
      hold(kVertical);
    }
    if (input.pressed(kBaseKeys + kCursorLeft)) {
      hold(kRightShift);
      hold(kHorizontal);
    }
    machine_.joysticks.fill(0);
    for (unsigned i = 0; i < 10; ++i) {
      if (input.pressed(Joysticks + i)) {
        machine_.joysticks[i / 5] |= static_cast<std::uint8_t>(1 << (i % 5));
      }
    }
  }

  [[nodiscard]] static std::shared_ptr<devices::FluxDisk> mfm_disk(std::span<const std::uint8_t> image,
                                                                   const std::string& name) {
    return std::make_shared<devices::FluxDisk>(devices::load_1581_disk(image, name));
  }

  [[nodiscard]] devices::FluxDisk* mfm_in(std::size_t slot) const {
    if (slot == InternalDisk && disks_.current_entry() != nullptr) {
      return disks_.current_entry()->value.get();
    }
    if (slot == SerialDisk && serial_mfm_.current_entry() != nullptr) {
      return serial_mfm_.current_entry()->value.get();
    }
    return nullptr;
  }

  // Puts the slot's current medium into the machine.
  void mount(std::size_t slot) {
    switch (slot) {
    case InternalDisk: machine_.set_disk(disks_.current_entry() ? disks_.current_entry()->value : nullptr); break;
    case SerialDisk:
      if (machine_.drive1581) {
        machine_.drive1581->insert(serial_mfm_.current_entry() ? serial_mfm_.current_entry()->value : nullptr);
      } else if (machine_.drive1541) {
        machine_.drive1541->insert(serial_gcr_.current_entry() ? serial_gcr_.current_entry()->value : nullptr);
      }
      break;
    case Cartridge:
      if (const auto* entry = cartridges_.current_entry()) {
        machine_.cart = c64::Cartridge::from_image(entry->value);
      } else {
        machine_.cart.reset();
      }
      machine_.cartridge_changed();
      break;
    default: break;
    }
  }

  template <class Queue>
  void sync_queue(StateArchive& ar, Queue& media, std::size_t slot) {
    const auto hash = [&] {
      return media.current_entry() ? std::optional(media.current_entry()->hash) : std::nullopt;
    };
    const auto before = hash();
    media.sync_state(ar, slots_[slot].id);
    if (ar.is_reading() && before != hash()) {
      mount(slot);
    }
  }

  // ---- a program put into memory ----

  // C64 programs start with the Commodore key held, for C64 mode; then RUN and RETURN are typed.
  void program_keys() {
    const auto* entry = programs_.current_entry();
    if (program_pending_ && entry != nullptr && entry->value.load == kBasic2Start) {
      hold(kCommodoreKey);
    }
    if (program_key_ == 0) {
      return;
    }
    const int step = program_key_ - 1;
    const auto key = static_cast<std::size_t>(step / (2 * kKeyFrames));
    if (key >= kRunKeys.size()) {
      program_key_ = 0;
      return;
    }
    if (step % (2 * kKeyFrames) >= kKeyFrames) {
      hold(kRunKeys[key]);
    }
    ++program_key_;
  }

  void load_program() {
    const auto* entry = programs_.current_entry();
    if (!program_pending_ || entry == nullptr) {
      return;
    }
    const auto& file = entry->value;
    const bool mode64 = machine_.c64_mode();
    if (mode64 != (file.load == kBasic2Start)) {
      return;
    }
    constexpr std::array<std::uint8_t, 6> kReady{18, 5, 1, 4, 25, 46};  // in screen codes
    auto& ram = machine_.ram;
    const auto screen = std::span<const std::uint8_t>(ram).subspan(mode64 ? 0x400 : 0x800, mode64 ? 1000 : 2000);
    if (std::ranges::search(screen, kReady).empty()) {
      return;
    }
    const auto length = std::min<std::size_t>(file.data.size(), 0x10000u - file.load);
    std::copy_n(file.data.begin(), length, ram.begin() + file.load);
    const auto end = static_cast<std::uint16_t>(file.load + length);
    const auto set_pointer = [&](std::size_t address) {
      ram[address] = static_cast<std::uint8_t>(end);
      ram[address + 1] = static_cast<std::uint8_t>(end >> 8);
    };
    set_pointer(kLoadEnd);
    program_pending_ = false;
    if (mode64) {
      for (const std::size_t pointer : kBasic2Pointers) {
        set_pointer(pointer);
      }
      program_key_ = 1;
    } else if (file.load == kBasic10Start) {
      set_pointer(kBasic10TextTop);
      program_key_ = 1;
    }
  }

  void update_instruction_hook() {
    machine_.instruction = {};
    if (!trace_ && !exec_ && !step_) {
      return;
    }
    machine_.instruction = [this](std::uint16_t pc, bool interrupt) {
      const auto& cpu = machine_.cpu;
      if (trace_) {
        std::array<char, 96> place{}, values{};
        std::snprintf(place.data(), place.size(), "%05X $%04X  ", static_cast<unsigned>(machine_.physical(pc)), pc);
        std::snprintf(values.data(), values.size(), "A:%02X X:%02X Y:%02X Z:%02X B:%02X SP:%04X P:%02X", cpu.A, cpu.X,
                      cpu.Y, cpu.Z, cpu.B, cpu.SP, cpu.P);
        trace_({std::string(place.data()) + disassemble(pc).text, std::string(values.data())});
      }
      if (exec_) {
        exec_(pc);
      }
      if (step_) {
        step_({pc, cpu.SP, interrupt});
      }
    };
  }

  // ---- picture and sound ----

  void render() {
    const auto& vic = machine_.vic;
    const bool fine = vic.shown_1280();
    const int fields = vic.shown_interlaced() ? 2 : 1;
    width_ = devices::Vic3::kWidth * (fine ? 2 : 1);
    height_ = vic.rows() * fields;
    std::uint32_t* out = pixels_.data();
    for (int y = 0; y < height_; ++y) {
      const auto early = vic.row(y % fields, y / fields, false);
      if (!fine) {
        for (const std::uint16_t colour : early) {
          *out++ = pixel(colour);
        }
        continue;
      }
      const auto late = vic.row(y % fields, y / fields, true);
      for (std::size_t x = 0; x < early.size(); ++x) {
        *out++ = pixel(early[x]);
        *out++ = pixel(late[x]);
      }
    }
  }
  [[nodiscard]] static std::uint32_t pixel(std::uint16_t colour) {
    const auto spread = static_cast<std::uint32_t>((colour & 0xF00) << 8 | (colour & 0x0F0) << 4 | (colour & 0x00F));
    return 0xFF000000u | spread * 0x11u;
  }

  void mix() {
    audio_size_ = machine_.samples * 2;
    for (std::size_t i = 0; i < static_cast<std::size_t>(machine_.samples); ++i) {
      const int left = machine_.left[i], right = machine_.right[i];
      const int both = (left + right) / 2;
      stereo_[2 * i] = static_cast<std::int16_t>(mono_ ? both : left);
      stereo_[2 * i + 1] = static_cast<std::int16_t>(mono_ ? both : right);
    }
  }

  Machine machine_;
  ControllerDefinition controller_{"Commodore 65"};
  FrameCounters counters_{};
  std::array<std::uint8_t, ButtonCount> previous_{};
  bool shift_lock_ = false;

  std::vector<std::uint32_t> pixels_;
  int width_ = 0, height_ = 0;
  std::array<std::int16_t, 2 * Machine::kMaxSamples> stereo_{};
  int audio_size_ = 0;
  bool mono_ = false;

  std::vector<MediaSlot> slots_;
  MfmQueue disks_, serial_mfm_;
  MediaQueue<std::shared_ptr<devices::GcrDisk>> serial_gcr_;
  MediaQueue<std::vector<std::uint8_t>> cartridges_;
  MediaQueue<c64::ProgramFile> programs_;
  bool program_pending_ = false;
  int program_key_ = 0;  // frames into the typing, or 0
  std::uint64_t serial_steps_ = 0, serial_bumps_ = 0;

  mutable const devices::FluxDisk* report_disk_ = nullptr;
  mutable std::uint64_t report_changes_ = 0;
  mutable std::optional<DiskInfo::Report> report_;

  BusDomain bus_{machine_};
  ByteSpanDomain bank0_{"RAM Bank 0", std::span(machine_.ram).first(0x10000)};
  ByteSpanDomain bank1_{"RAM Bank 1", std::span(machine_.ram).subspan(0x10000)};
  std::optional<ByteSpanDomain> expansion_domain_;
  std::vector<MemoryDomain*> domains_;
  std::function<void(const TraceLine&)> trace_;
  std::function<void(std::uint64_t)> exec_;
  std::function<void(const Step&)> step_;
};

class Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    auto presets = model_presets(sync_schema(), "model", "Commodore ");
    presets.push_back({"c65-1mb",
                       "Commodore C65 (NTSC), 1 MB expansion",
                       "The C65 with the RAM expansion card in the slot underneath.",
                       {{"model", SettingValue(std::string("C65Ntsc"))}, {"expansion", SettingValue(std::string("1024"))}}});
    presets.push_back({"c65-910111",
                       "Commodore C65 (NTSC), the ROM of January 1991",
                       "The oldest of the 128K ROMs, with the first DMA controller.",
                       {{"model", SettingValue(std::string("C65Ntsc"))}, {"rom", SettingValue(std::string("910111"))}}});
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo info{"c65",
                               "C65",
                               "Commodore 65",
                               "Commodore 65",
                               "Vitrine contributors",
                               "The Commodore 65 (C64DX), the prototype of 1991 that never went on sale: BASIC 10, 256 "
                               "colours, two SIDs, a built-in 3.5-inch drive and a C64 mode.",
                               "Commodore",
                               1991};
    return info;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "CSG 4510 (a 65CE02), 1.02 or 3.54 MHz", "CSG 4567 (VIC-III), CSG F018 DMAgic", "2 x CSG 8580 SID", "128K",
         "3.5-inch disk (CSG F011), cartridge"},
    };
    return kParts;
  }

  [[nodiscard]] const SettingsSchema& sync_schema() const override {
    static const auto schema = [] {
      std::vector<SettingOption> roms;
      for (const RomVersion& rom : kRoms) {
        roms.push_back({rom.id, rom.label});
      }
      return SettingsSchema{}
          .add_enum("model", "Model", "The prototype's video standard", "C65Ntsc",
                    {{"C65Ntsc", "C65 (NTSC)"}, {"C65Pal", "C65 (PAL)"}})
          .add_enum("rom", "System ROM", "The KERNAL, BASIC and DOS, by date. The DMA controller's revision goes with it.",
                    kRoms.front().id, std::move(roms))
          .add_enum("expansion", "RAM expansion", "The RAM card in the slot underneath, at $80000", "0",
                    {{"0", "None (128 KB)"}, {"512", "512 KB"}, {"1024", "1 MB"}})
          .add_enum("drive", "Serial drive", "A drive on the serial bus, besides the built-in one", "1541",
                    {{"none", "None"}, {"1541", "Commodore 1541-II"}, {"1581", "Commodore 1581"}})
          .add_enum("drive_unit", "Serial drive's number",
                    "In C65 mode the built-in DOS keeps 8 for its own drive and 9 for a 1565", "10",
                    {{"8", "8"}, {"9", "9"}, {"10", "10"}});
    }();
    return schema;
  }

  [[nodiscard]] const SettingsSchema& settings_schema() const override {
    static const auto schema = SettingsSchema{}.add_enum(
        "sound", "Sound", "The two SIDs have a socket each", "stereo", {{"stereo", "Stereo"}, {"mono", "Mono"}});
    return schema;
  }

  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    static const auto items = [] {
      std::vector<FirmwareRequirement> list;
      for (const RomVersion& rom : kRoms) {
        list.push_back({std::string("c65.rom.") + rom.id, std::string("C65 system ROM ") + rom.label,
                        &rom == &kRoms.front(), {{rom.sha1, rom.size, rom.id}}});
      }
      list.push_back({"c65.1541ii", "1541-II DOS ROM", false,
                      {{"d3b78c3dbac55f5199f33f3fe0036439811f7fb3", 16384, "251968-03"}}});
      list.push_back({"c65.1581", "1581 DOS ROM", false,
                      {{"01228eae6f066bd9b7b2b6a7fa3f667e41dad393", 32768, "318045-02"}}});
      return list;
    }();
    return items;
  }

  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    auto bindings = c64_factory().default_bindings();
    std::erase_if(bindings, [](const auto& binding) {
      const auto& name = binding.first;
      return name.find("Paddle") != std::string::npos || name.find("Mouse") != std::string::npos ||
             name.ends_with(" Button");
    });
    for (const auto& key : kExtraKeys) {
      bindings[key.control] = key.binding;
    }
    bindings["Key F1"] = "Right Alt+1";
    bindings["Key F3"] = "Right Alt+3";
    bindings["Key F5"] = "Right Alt+5";
    bindings["Key F7"] = "Right Alt+7";
    bindings["Key Left Arrow"] = "Insert";
    bindings["Key Control"] = "Left Ctrl";
    bindings["Key Commodore"] = "Left Alt";
    bindings["Key Restore"] = "PrintScreen";
    bindings["Key Lck"] = "Right Ctrl";
    bindings["Freeze"] = "Ctrl+Page Down";
    bindings["P1 Fire"] = "Pad2 A";
    bindings["P2 Fire"] = "Pad1 A";
    return bindings;
  }

  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    const auto firmware = [&](const std::string& id, std::size_t size, const std::string& what) {
      auto bytes = params.firmware ? params.firmware(id) : std::nullopt;
      if (!bytes || bytes->size() != size) {
        throw std::runtime_error("The " + what + " is missing (" + id + "): see the firmware manager");
      }
      return std::move(*bytes);
    };
    const RomVersion& rom = rom_version(params.sync_settings.get_string("rom"));
    Config config;
    config.pal = params.sync_settings.get_string("model") == "C65Pal";
    config.rom = firmware(std::string("c65.rom.") + rom.id, rom.size, "C65's system ROM");
    if (rom.size == kEarlyRomSize) {
      config.layout = kEarlyLayout;
    }
    config.dma = rom.dma;
    const auto& expansion = params.sync_settings.get_string("expansion");
    config.expansion = expansion == "1024" ? 0x100000 : expansion == "512" ? 0x80000 : 0;
    const auto& drive = params.sync_settings.get_string("drive");
    if (drive == "1541") {
      config.dos1541 = firmware("c65.1541ii", 16384, "1541-II's DOS ROM");
    } else if (drive == "1581") {
      config.dos1581 = firmware("c65.1581", 32768, "1581's DOS ROM");
    }
    config.drive_unit = std::stoi(params.sync_settings.get_string("drive_unit"));
    return std::make_unique<C65Core>(std::move(config), params.settings);
  }
};

} // namespace

const CoreFactory& c65_factory() {
  static const Factory factory;
  return factory;
}

} // namespace vitrine::cores
