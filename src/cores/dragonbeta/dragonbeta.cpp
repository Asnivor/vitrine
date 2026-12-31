// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Dragon Beta (docs/dragonbeta.md). The machine is in machine.h; this is the core round it: its settings, the
// controller, the firmware, the disk drives and the services.

#include "cores/dragonbeta/dragonbeta.h"

#include "common/hash.h"
#include "cores/dragonbeta/keyboard.h"
#include "cores/dragonbeta/machine.h"
#include "devices/cpu/m6809/m6809_disassembler.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/formats/jvc_vdk/jvc_vdk.h"
#include "devices/storage/floppy/formats/trs80/trs80_formats.h"
#include "emu/media_queue.h"

#include <array>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using dragonbeta::Machine;

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The Dragon Beta, or Dragon 128: the business machine Dragon Data had in development when it closed in "
               "1984. Two 6809s share its memory, one of them for the disk drives; it has 80-column text, graphics of "
               "640 by 512, and runs OS-9 Level 2.",
               "DragonBeta", {{"DragonBeta", "Dragon Beta (128)"}});
    s.add_enum("ram", "RAM",
               "128K was to be the least; the machine that survives has 256K. The board was to take up to 768K.",
               "256K",
               {{"128K", "128K"}, {"256K", "256K"}, {"512K", "512K"}, {"768K", "768K"}});
    s.add_bool("printer", "Printer",
               "A printer on the parallel port, printing to a file (the GUI keeps each print job in userdata/printer; "
               "the CLI's --printer names the file): OS-9's /p. Without it, what is sent there waits for ever.",
               false);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("volume", "Volume", "The beeper's volume.", 75, 0, 100);
    return s;
  }();
  return schema;
}

std::string hex(std::uint64_t value, int digits) {
  std::array<char, 24> text{};
  std::snprintf(text.data(), text.size(), "%0*llX", digits, static_cast<unsigned long long>(value));
  return text.data();
}

class DragonBeta final : public Core,
                         private MemoryDomains,
                         private MediaBay,
                         private DriveLight,
                         private DriveActivity,
                         private DiskInfo,
                         private OnScreenKeyboard,
                         private Debuggable,
                         private Disassembler,
                         private Tracer,
                         private ExecHooks,
                         private emu::Printer {
public:
  explicit DragonBeta(const CoreCreateParams& params) : controller_def_("Dragon Beta Controller") {
    const auto firmware = [&](std::string_view id, const char* what) {
      auto rom = params.firmware ? params.firmware(id) : std::nullopt;
      if (!rom) {
        throw std::runtime_error(std::string("The ") + what + " is missing (" + std::string(id) +
                                 "): see the firmware manager.");
      }
      return std::move(*rom);
    };
    dragonbeta::Config config;
    config.boot_rom = firmware("dragonbeta.boot", "Dragon Beta boot ROM");
    config.character_rom = firmware("dragonbeta.chars", "Dragon Beta character ROM");
    config.ram_kb = std::stoi(params.sync_settings.get_string("ram"));  // (it stops at the K)
    config.printer = params.sync_settings.get_bool("printer");
    machine_ = std::make_unique<Machine>(std::move(config));

    for (const auto& key : dragonbeta::keys()) {
      key_buttons_.push_back({controller_def_.add_button(key.control, "Keyboard"), key.row, key.bit});
    }
    reset_button_ = controller_def_.add_button("Reset", "Power");
    power_button_ = controller_def_.add_button("Power", "Power");
    const std::vector<std::string> extensions = devices::with_flux_extensions({"dmk", "vdk", "td0", "imd", "dsk"});
    media_slots_.push_back({"drive_1", "Drive 1", extensions});
    media_slots_.push_back({"drive_2", "Drive 2", extensions});
    put_settings(params.settings);
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    poll_input(input);
    auto& m = *machine_;
    m.input_read = false;
    m.execute_frame(flags.render_video);
    audio_ = m.end_audio_frame();
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !m.input_read;
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(m.last_frame_ticks() / Machine::kCpuTicks)};
  }

  [[nodiscard]] VideoView video() const override {
    // a dot is 1/14 MHz, where a square one of a 576-line picture is 1/14.75
    constexpr int kSquareWidth = 742;
    return {machine_->picture().data(), Machine::kPictureWidth, Machine::kPictureHeight, Machine::kPictureWidth,
            kSquareWidth, Machine::kPictureHeight, 1};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(Machine::kTickHz), static_cast<std::uint64_t>(Machine::kFrameTicks)};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues& s) override {
    machine_->set_volume(static_cast<int>(s.get_int("volume")));
  }

  void sync_state(StateArchive& ar) override {
    ar.section("dragonbeta", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.sync("power_held", power_held_);
      ar.sync("reset_held", reset_held_);
      ar.section("media", 1, [&] {
        for (std::size_t d = 0; d < disks_.size(); ++d) {
          disks_[d].sync_state(ar, "dragonbeta/disk" + std::to_string(d));
          if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
            load_drive(d);
          }
        }
      });
      machine_->sync_state(ar);
      for (auto& queue : disks_) {
        for (auto& entry : queue.entries()) {
          entry.value->sync_writes(ar);
        }
      }
    });
  }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay: return static_cast<MediaBay*>(this);
    case ServiceId::DriveLight: return static_cast<DriveLight*>(this);
    case ServiceId::DriveActivity: return static_cast<DriveActivity*>(this);
    case ServiceId::DiskInfo: return static_cast<DiskInfo*>(this);
    case ServiceId::OnScreenKeyboard: return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
    case ServiceId::Tracer: return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
    case ServiceId::Printer: return machine_->config().printer ? static_cast<emu::Printer*>(this) : nullptr;
    default: return nullptr;
    }
  }

private:
  void poll_input(const InputFrame& input) {
    auto& m = *machine_;
    const bool power = input.pressed(power_button_);
    if (power && !power_held_) {
      m.power_on();
    }
    power_held_ = power;
    const bool reset = input.pressed(reset_button_);
    if (reset && !reset_held_) {
      m.reset_button();
    }
    reset_held_ = reset;
    m.clear_keys();
    for (const auto& key : key_buttons_) {
      if (input.pressed(key.index)) {
        m.press_key(key.row, key.bit);
      }
    }
  }

  // ---- MediaBay ----

  void load_drive(std::size_t d) {
    in_drive_[d] = disks_[d].current();
    const auto* entry = disks_[d].current_entry();
    machine_->insert_disk(static_cast<int>(d), entry != nullptr ? entry->value : nullptr);
  }

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    auto& queue = disks_.at(slot);
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    std::shared_ptr<devices::FluxDisk> disk;
    try {
      if (devices::is_vdk(image)) {
        disk = std::make_shared<devices::FluxDisk>(devices::flux_from_vdk(image));
      } else if (devices::is_dmk(image)) {
        disk = std::make_shared<devices::FluxDisk>(devices::load_trs80_disk(image, name));
      } else if (devices::is_known_disk_image(image)) {
        disk = std::make_shared<devices::FluxDisk>(devices::load_disk_image(image));
      } else {
        throw std::runtime_error(name + " is not a disk image the Dragon Beta reads");
      }
    } catch (const devices::DiskFormatError& error) {
      throw std::runtime_error(error.what());
    }
    const auto index = queue.add(std::move(name), hash, std::move(disk));
    if (!queue.current()) {
      select(slot, index);
    }
    return index;
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    disks_.at(slot).set_current(index);
    load_drive(slot);
  }
  void remove(std::size_t slot, std::size_t index) override {
    auto& queue = disks_.at(slot);
    if (queue.current() == index) {
      select(slot, std::nullopt);
    }
    queue.remove(index);
    in_drive_[slot] = queue.current();
  }
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    return slot < disks_.size() ? disks_[slot].names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    return slot < disks_.size() ? disks_[slot].current() : std::nullopt;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const auto* entry = slot < disks_.size() ? disks_[slot].current_entry() : nullptr;
    return entry != nullptr ? std::optional<bool>(entry->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const auto* entry = slot < disks_.size() ? disks_[slot].current_entry() : nullptr;
    if (entry == nullptr) {
      return false;
    }
    entry->value->write_protected = on;
    return true;
  }
  // As an HFE: a disk's first track is in single density and the others in double, which no sector image can say.
  // A flux dump's files, one for each track, make a disk together.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return slot < disks_.size() ? devices::merge_flux_streams(files) : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot >= disks_.size() || index >= disks_[slot].entries().size()) {
      return std::nullopt;
    }
    const auto& entry = disks_[slot].entries()[index];
    const auto& disk = entry.value;
    if (!disk || !disk->has_writes()) {
      return std::nullopt;
    }
    return Written{devices::hfe_from_flux(*disk), "hfe", !entry.name.ends_with(".hfe"), {}};
  }

  // ---- DriveLight, DriveActivity and DiskInfo ----

  [[nodiscard]] bool light_on() const override { return machine_->disk_active(); }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

  [[nodiscard]] bool drive_busy(int number) const {
    return machine_->disk_active() && machine_->selected_drive() == number;
  }
  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    for (int d = 0; d < Machine::kDrives; ++d) {
      const auto& drive = machine_->drive(d);
      DriveActivity::Drive activity;
      activity.kind = "3.5inch";
      activity.motor = drive_busy(d);
      activity.disk = drive.disk != nullptr;
      activity.steps = drive.steps_taken;
      activity.step_ms = 6;
      out.push_back(activity);
    }
    return out;
  }
  [[nodiscard]] int disk_drives() const override { return Machine::kDrives; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    return DiskInfo::Live{machine_->drive(drive).current_cylinder(), drive_busy(drive)};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    const auto d = static_cast<std::size_t>(drive);
    const devices::FluxDisk* disk = machine_->drive(drive).disk.get();
    if (disk == nullptr) {
      return std::nullopt;
    }
    if (disk != report_disk_[d] || disk->changes() != report_changes_[d]) {
      report_disk_[d] = disk;
      report_changes_[d] = disk->changes();
      const auto* entry = disks_[d].current_entry();
      report_[d] = devices::disk_info_report(devices::analyse_disk(*disk), entry != nullptr ? entry->name : "");
    }
    return report_[d];
  }

  // ---- Printer ----

  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return machine_->printed; }

  // ---- OnScreenKeyboard ----

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return dragonbeta::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"dragonbeta"}; }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks: the first processor's ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = machine_->cpu;
    return {{"A", c.A, 8},  {"B", c.B, 8},  {"D", c.d(), 16}, {"X", c.X, 16}, {"Y", c.Y, 16},
            {"U", c.U, 16}, {"S", c.S, 16}, {"PC", c.PC, 16}, {"DP", c.DP, 8}, {"CC", c.CC, 8},
            {"DMA PC", machine_->dma_cpu.PC, 16}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& c = machine_->cpu;
    const auto byte = static_cast<std::uint8_t>(value);
    const auto word = static_cast<std::uint16_t>(value);
    if (name == "A") {
      c.A = byte;
    } else if (name == "B") {
      c.B = byte;
    } else if (name == "D") {
      c.set_d(word);
    } else if (name == "X") {
      c.X = word;
    } else if (name == "Y") {
      c.Y = word;
    } else if (name == "U") {
      c.U = word;
    } else if (name == "S") {
      c.S = word;
    } else if (name == "PC") {
      c.PC = word;
    } else if (name == "DP") {
      c.DP = byte;
    } else if (name == "CC") {
      c.CC = byte;
    } else {
      return false;
    }
    return true;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override {
    return static_cast<std::uint64_t>(machine_->ticks() / Machine::kCpuTicks);
  }
  [[nodiscard]] std::string cpu_name() const override { return "6809"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto d = devices::disassemble_m6809(static_cast<std::uint16_t>(address), peek());
    return {std::move(d.text), d.length};
  }
  [[nodiscard]] std::string trace_header() const override {
    return "6809: PC, opcode, registers (A, B, X, Y, U, S, DP, CC), cycles";
  }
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
    machine_->io_write_hook = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t address, bool write)> hook) override {
    machine_->mem_access_hook = std::move(hook);
    return true;
  }
  void hook_cpu() {
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      machine_->step_hook = nullptr;
      return;
    }
    machine_->step_hook = [this](std::uint16_t pc, bool interrupt) {
      if (trace_sink_) {
        trace(pc, interrupt);
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, machine_->cpu.S, interrupt});
      }
    };
  }
  void trace(std::uint16_t pc, bool interrupt) const {
    if (interrupt) {
      trace_sink_({"====IRQ====", {}});
    }
    const auto& c = machine_->cpu;
    const auto d = devices::disassemble_m6809(pc, peek());
    constexpr std::string_view kSet = "EFHINZVC";
    std::string flags = "efhinzvc";
    for (std::size_t i = 0; i < flags.size(); ++i) {
      if ((c.CC & (0x80 >> i)) != 0) {
        flags[i] = kSet[i];
      }
    }
    trace_sink_({"$" + hex(pc, 4) + "  " + d.text,
                 "A:" + hex(c.A, 2) + " B:" + hex(c.B, 2) + " X:" + hex(c.X, 4) + " Y:" + hex(c.Y, 4) + " U:" +
                     hex(c.U, 4) + " S:" + hex(c.S, 4) + " DP:" + hex(c.DP, 2) + " CC:" + flags + " Cy:" +
                     std::to_string(machine_->ticks() / Machine::kCpuTicks)});
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [m = machine_.get()](std::uint16_t address) { return m->peek(address); };
  }

  // ---- MemoryDomains ----

  // The processors' 64K as the page registers have it now, read without side effects; writes reach only RAM.
  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(const std::unique_ptr<Machine>& machine) : machine_(machine) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] Endian endian() const override { return Endian::Big; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return machine_->peek(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_->poke_ram(static_cast<std::uint16_t>(address), value);
    }

  private:
    const std::unique_ptr<Machine>& machine_;
  };

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_list_.empty()) {
      ram_domain_.rebind(std::span(machine_->ram));
      domain_list_ = {&ram_domain_, &bus_domain_};
    }
    return domain_list_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  std::unique_ptr<Machine> machine_;
  FrameCounters counters_;
  std::span<const std::int16_t> audio_;

  ControllerDefinition controller_def_;
  struct KeyButton {
    std::size_t index;
    int row, bit;
  };
  std::vector<KeyButton> key_buttons_;
  std::size_t reset_button_ = 0, power_button_ = 0;
  bool power_held_ = false, reset_held_ = false;

  static constexpr auto kDriveCount = static_cast<std::size_t>(Machine::kDrives);
  std::vector<MediaSlot> media_slots_;
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, kDriveCount> disks_;
  std::array<std::optional<std::size_t>, kDriveCount> in_drive_;
  mutable std::array<const devices::FluxDisk*, kDriveCount> report_disk_{};
  mutable std::array<std::uint64_t, kDriveCount> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, kDriveCount> report_{};

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;

  ByteSpanDomain ram_domain_{"RAM", {}};
  BusDomain bus_domain_{machine_};
  std::vector<MemoryDomain*> domain_list_;
};

class DragonBetaFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    const auto setting = [](const char* value) { return SettingValue(std::string(value)); };
    return {{"dragonbeta",
             "Dragon Beta",
             "The Dragon 128 prototype with 256K, starting OS-9 Level 2 from its first drive.",
             {{"model", setting("DragonBeta")}}}};
  }
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"dragonbeta",
                                "Dragon Beta",
                                "DragonBeta",
                                "Dragon Beta",
                                "Vitrine contributors",
                                "The Dragon Beta, or Dragon 128, a prototype from Dragon Data, which closed in 1984 "
                                "before it could be sold. It has two 6809 processors and runs OS-9 Level 2.",
                                "Dragon Data",
                                1984};
    return kInfo;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "2 x Motorola 68B09E, 2 MHz", "Motorola 6845", "beeper", "128K to 768K", "3.5-inch disk (WD2797)"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using Status = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"dragonbeta.boot", "Dragon Beta boot ROM (OS-9, 15.6.84)", true,
         {{"141d9fcd2d187c305dff83fce2902a30072aed76", 16384, "beta_bt.rom", Status::Ideal}}},
        {"dragonbeta.chars", "Dragon Beta character generator", true,
         {{"8e2090d471dd97a53785a7f44a49d3c8c85b41f2", 8192, "betachar.rom", Status::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<DragonBeta>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings{
        {"Key Right Bracket", "#"},
        {"Key Pad Asterisk", "Keypad *"},
        {"Key Pad Hash", "Keypad /"},
        {"Key Pad Period", "Keypad ."},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key SemiColon", ";"},
        {"Key Colon", "'"},
        {"Key Minus", "-"},
        {"Key Caret", "="},
        {"Key At", "["},
        {"Key Backslash", "\\"},
        {"Key Left Bracket", "]"},
        {"Key ENTER", "Return"},
        {"Key SPACE", "Space"},
        {"Key TAB", "Tab"},
        {"Key ESC", "End"},
        {"Key DELETE", "Backspace"},
        {"Key CLEAR", "Home"},
        {"Key CAPS LOCK", "CapsLock"},
        {"Key ALT", "Left Alt"},
        {"Key CTRL", "Left Ctrl"},
        {"Key SHIFT", "Left Shift, Right Shift"},
    };
    for (char c = '0'; c <= '9'; ++c) {
      bindings[std::string("Key ") + c] = std::string(1, c);
      bindings[std::string("Key Pad ") + c] = std::string("Keypad ") + c;
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      bindings[std::string("Key ") + c] = std::string(1, c);
    }
    return bindings;
  }
};

} // namespace

const emu::CoreFactory& dragonbeta_factory() {
  static const DragonBetaFactory factory;
  return factory;
}

} // namespace vitrine::cores
