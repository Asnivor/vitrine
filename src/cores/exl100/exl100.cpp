// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Raphael Nabet,Robbbert
// Derived from: MAME @ db241df3f0 src/mame/ti/exelv.cpp (the EXL 100/Exeltel model and firmware declarations,
//               cartridge socket and media set, and the keyboard/timer_k arrangement)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/exl100/exl100.h"

#include "common/hash.h"
#include "cores/exl100/keyboard.h"
#include "cores/exl100/machine.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/tms7000/tms7000_disassembler.h"

#include <array>
#include <format>
#include <limits>
#include <stdexcept>

namespace vitrine::cores {
namespace {
using namespace emu;
using exl100::Machine;

class Exl100 final : public Core,
                     public MemoryDomains,
                     public Debuggable,
                     public Disassembler,
                     public Tracer,
                     public ExecHooks,
                     public MediaBay,
                     public OnScreenKeyboard {
public:
  static constexpr std::size_t kNoButton = std::numeric_limits<std::size_t>::max();
  static constexpr std::size_t kCartSlot = 0;
  static constexpr std::size_t kTapeSlot = 1;
  static constexpr std::size_t kExpansionSlots = 2; // the first of the Exeldisk's and the Exelmemoire's

  explicit Exl100(const CoreCreateParams& params)
      : board_(params),
        system_bus_{&board_},
        ram_domain_{"RAM", std::span<std::uint8_t>(board_.ram())},
        vram_domain_{"VRAM", std::span<std::uint8_t>(board_.video().vram())} {
    key_button_.fill(kNoButton);
    for (const auto& spec : exl100::matrix_keys()) {
      key_button_[static_cast<std::size_t>(spec.channel)] = controls_.add_button(spec.control, "Keyboard");
    }
    for (std::size_t p = 0; p < 2; ++p) {
      const std::string player = p == 0 ? "P1 " : "P2 ";
      for (std::size_t i = 0; i < exl100::kStickContacts.size(); ++i) {
        stick_button_[p][i] =
            controls_.add_button(player + exl100::kStickContacts[i], p == 0 ? "Joystick 1" : "Joystick 2");
      }
    }
    board_.cassette().configure(kTapeSlot, controls_);
    if (auto* unit = board_.disk_unit()) {
      unit->attach(expansion_bay_);
    }
    if (auto* memory = board_.exelmemoire()) {
      expansion_bay_.attach(*memory);
    }
    slots_.insert(slots_.end(), expansion_bay_.slots().begin(), expansion_bay_.slots().end());
  }

  const ControllerDefinition& controller() const override { return controls_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    const bool power = input.pressed(power_);
    const bool reset = input.pressed(reset_);
    if (power && !power_held_) {
      board_.reset(true);
    } else if (reset && !reset_held_) {
      board_.reset(false);
    }
    power_held_ = power;
    reset_held_ = reset;
    board_.cassette().buttons(input);
    std::array<std::uint8_t, 8> rows{};
    for (int channel = 0; channel < 64; ++channel) {
      const std::size_t button = key_button_[static_cast<std::size_t>(channel)];
      if (button != kNoButton && input.pressed(button)) {
        rows[static_cast<std::size_t>(channel / 8)] |= static_cast<std::uint8_t>(1u << (channel % 8));
      }
    }
    std::array<int, 2> sticks{};
    for (std::size_t p = 0; p < 2; ++p) {
      unsigned contacts = 0;
      for (std::size_t i = 0; i < stick_button_[p].size(); ++i) {
        contacts |= input.pressed(stick_button_[p][i]) ? 1u << i : 0u;
      }
      sticks[p] = exl100::stick_channel(contacts);
    }
    board_.run_frame(rows, sticks, flags);
    ++counters_.frame;
    counters_.is_lag = false; // the infrared keyboard receiver is polled asynchronously, never a lag frame
    return {false, static_cast<std::uint64_t>(Machine::kCyclesPerFrame)};
  }

  VideoView video() const override {
    const auto& v = board_.video();
    return {v.pixels(),
            devices::Tms3556::kTotalWidth,
            devices::Tms3556::kTotalHeight,
            devices::Tms3556::kTotalWidth,
            devices::Tms3556::kTotalWidth,
            devices::Tms3556::kTotalHeight};
  }
  AudioView audio() const override { return {board_.audio()}; }
  Rational refresh_rate() const override { return {50, 1}; }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues&) override {}

  void sync_state(StateArchive& archive) override {
    archive.section("exl100", 1, [&] {
      archive.sync("frame", counters_.frame);
      archive.sync("lag_count", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      archive.sync("reset", reset_held_);
      archive.sync("power", power_held_);
      board_.sync_state(archive);
      archive.section("cartridges", 1, [&] {
        const auto before = cartridges_.current();
        cartridges_.sync_state(archive, "exl100/cart");
        if (before != cartridges_.current()) {
          attach_cartridge(false);
        }
      });
    });
  }

  // ---- MemoryDomains ----

  struct SystemBusDomain final : MemoryDomain {
    explicit SystemBusDomain(Machine* machine) : board(machine) {}
    Machine* board = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] Endian endian() const override { return Endian::Big; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return board->peek_bus(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      board->poke_bus(static_cast<std::uint16_t>(address), value);
    }
  };

  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }

  // ---- Debuggable ----

  std::vector<RegisterValue> registers() const override {
    return {{"PC", board_.main_pc(), 16},
            {"SP", board_.main_sp(), 8},
            {"SR", board_.main_sr(), 8},
            {"A", board_.main_a(), 8},
            {"B", board_.main_b(), 8}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      board_.set_main_pc(static_cast<std::uint16_t>(value));
    } else if (name == "SP") {
      board_.set_main_sp(static_cast<std::uint8_t>(value));
    } else if (name == "SR") {
      board_.set_main_sr(static_cast<std::uint8_t>(value));
    } else if (name == "A") {
      board_.set_main_a(static_cast<std::uint8_t>(value));
    } else if (name == "B") {
      board_.set_main_b(static_cast<std::uint8_t>(value));
    } else {
      return false;
    }
    return true;
  }
  std::uint64_t total_cycles() const override { return board_.total_cycles(); }

  // ---- Disassembler ----

  std::string cpu_name() const override { return board_.exeltel() ? "TMS7040" : "TMS7020"; }
  std::string pc_register() const override { return "PC"; }
  Disassembly disassemble(std::uint64_t address) const override {
    const auto d = devices::disassemble_tms7000(
        static_cast<std::uint16_t>(address), [this](std::uint16_t a) { return board_.peek_bus(a); },
        board_.main_variant());
    return {d.text, d.length};
  }

  // ---- Tracer and ExecHooks ----

  std::string trace_header() const override {
    return board_.exeltel() ? "TMS7040: PC SP SR A B" : "TMS7020: PC SP SR A B";
  }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    trace_sink_ = std::move(sink);
    update_hooks();
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_hook_ = std::move(hook);
    update_hooks();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    update_hooks();
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_hook_ = std::move(hook);
    update_port_hook();
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_hook_ = std::move(hook);
    update_ram_hook();
    return true;
  }

  void update_hooks() {
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      board_.set_instruction_hook({});
      return;
    }
    board_.set_instruction_hook([this](std::uint16_t pc, std::uint8_t sp, bool interrupt) {
      if (trace_sink_) {
        if (interrupt) {
          trace_sink_({"====IRQ====", {}});
        }
        trace_sink_({std::format("{:04X} {}", pc, disassemble(pc).text),
                     std::format("PC:{:04X} SP:{:02X} SR:{:02X} A:{:02X} B:{:02X}", pc, sp, board_.main_sr(),
                                 board_.main_a(), board_.main_b())});
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, sp, interrupt});
      }
    });
  }
  void update_ram_hook() {
    if (!ram_hook_) {
      board_.set_ram_access_hook({});
      return;
    }
    board_.set_ram_access_hook([this](std::uint16_t address, bool write) {
      if (ram_hook_) {
        ram_hook_(address, write);
      }
    });
  }
  void update_port_hook() {
    if (!port_hook_) {
      board_.set_port_write_hook({});
      return;
    }
    board_.set_port_write_hook([this](std::uint16_t address, std::uint8_t value) {
      if (port_hook_) {
        port_hook_(address, value);
      }
    });
  }

  // ---- OnScreenKeyboard ----

  std::vector<KeyboardRow> keyboard_layout() const override { return exl100::keyboard_rows(); }
  KeyboardStyle keyboard_style() const override { return {"exl100"}; }

  // ---- MediaBay ----

  std::span<const MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot == kCartSlot) {
      if (image.empty()) {
        throw std::runtime_error("empty cartridge image");
      }
      const auto hash = fnv1a64(std::as_bytes(std::span<const std::uint8_t>(image)));
      const auto index = cartridges_.add(std::move(name), hash, std::move(image));
      if (!cartridges_.current()) {
        select(kCartSlot, index);
      }
      return index;
    }
    if (slot == kTapeSlot) {
      return board_.cassette().add(image, std::move(name));
    }
    return expansion_bay_.add(slot - kExpansionSlots, std::move(image), std::move(name));
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == kCartSlot) {
      if (cartridges_.current() == index) {
        return;
      }
      cartridges_.set_current(index);
      attach_cartridge(true);
      return;
    }
    if (slot == kTapeSlot) {
      board_.cassette().select(index);
      return;
    }
    expansion_bay_.select(slot - kExpansionSlots, index);
  }
  void remove(std::size_t slot, std::size_t index) override {
    if (slot == kCartSlot) {
      if (cartridges_.current() == index) {
        cartridges_.set_current(std::nullopt);
        attach_cartridge(true);
      }
      cartridges_.remove(index);
      return;
    }
    if (slot == kTapeSlot) {
      board_.cassette().remove(index);
      return;
    }
    expansion_bay_.remove(slot - kExpansionSlots, index);
  }
  std::vector<std::string> queue(std::size_t slot) const override {
    if (slot == kCartSlot) {
      return cartridges_.names();
    }
    if (slot == kTapeSlot) {
      return board_.cassette().names();
    }
    return expansion_bay_.queue(slot - kExpansionSlots);
  }
  std::optional<std::size_t> current(std::size_t slot) const override {
    if (slot == kCartSlot) {
      return cartridges_.current();
    }
    if (slot == kTapeSlot) {
      return board_.cassette().current();
    }
    return expansion_bay_.current(slot - kExpansionSlots);
  }
  std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == kTapeSlot) {
      return board_.cassette().written(index);
    }
    return slot >= kExpansionSlots ? expansion_bay_.written(slot - kExpansionSlots, index) : std::nullopt;
  }
  std::optional<bool> write_protected(std::size_t slot) const override {
    return slot >= kExpansionSlots ? expansion_bay_.write_protected(slot - kExpansionSlots) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    return slot >= kExpansionSlots && expansion_bay_.set_write_protected(slot - kExpansionSlots, on);
  }
  bool seek(std::size_t slot, std::size_t position) override {
    return slot == kTapeSlot && board_.cassette().seek(position);
  }
  std::optional<std::size_t> position(std::size_t slot) const override {
    if (slot == kTapeSlot) {
      const int block = board_.cassette().current_block();
      if (block >= 0) {
        return static_cast<std::size_t>(block);
      }
    }
    return std::nullopt;
  }

  void* query_service(ServiceId id) override {
    switch (id) {
    case MemoryDomains::kId:
      return static_cast<MemoryDomains*>(this);
    case Debuggable::kId:
      return static_cast<Debuggable*>(this);
    case Disassembler::kId:
      return static_cast<Disassembler*>(this);
    case Tracer::kId:
      return static_cast<Tracer*>(this);
    case ExecHooks::kId:
      return static_cast<ExecHooks*>(this);
    case SaveRam::kId:
      return static_cast<SaveRam*>(board_.exelmemoire());
    case MediaBay::kId:
      return static_cast<MediaBay*>(this);
    case TapeDeckStatus::kId:
      return static_cast<TapeDeckStatus*>(&board_.cassette());
    case OnScreenKeyboard::kId:
      return static_cast<OnScreenKeyboard*>(this);
    case DriveActivity::kId:
      return board_.disk_unit() != nullptr ? static_cast<DriveActivity*>(&board_.disk_unit()->station()) : nullptr;
    case DiskInfo::kId:
      return board_.disk_unit() != nullptr ? static_cast<DiskInfo*>(&board_.disk_unit()->station()) : nullptr;
    case DriveLight::kId:
      return board_.disk_unit() != nullptr ? static_cast<DriveLight*>(&board_.disk_unit()->station()) : nullptr;
    default:
      return nullptr;
    }
  }

private:
  void attach_cartridge(bool reset_machine) {
    const auto* entry = cartridges_.current_entry();
    if (entry != nullptr) {
      board_.set_cartridge(entry->value, reset_machine);
    } else {
      board_.eject_cartridge(reset_machine);
    }
  }

  ControllerDefinition controls_{"EXL 100"};
  std::size_t reset_ = controls_.add_button("Reset");
  std::size_t power_ = controls_.add_button("Power");
  std::array<std::size_t, 64> key_button_{};
  std::array<std::array<std::size_t, exl100::kStickContacts.size()>, 2> stick_button_{};
  Machine board_;
  SlotBay expansion_bay_;
  std::vector<MediaSlot> slots_{{"cart", "Cartridge", {"rom", "bin"}}, {"tape", "Cassette", {"wav", "csw", "k7"}}};
  MediaQueue<std::vector<std::uint8_t>> cartridges_;
  SystemBusDomain system_bus_;
  ByteSpanDomain ram_domain_;
  ByteSpanDomain vram_domain_;
  MemoryDomain* domains_[3] = {&system_bus_, &ram_domain_, &vram_domain_};
  FrameCounters counters_{};
  bool power_held_ = false;
  bool reset_held_ = false;
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_hook_;
  std::function<void(std::uint64_t, bool)> ram_hook_;
};

class Exl100Factory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "");
    presets.push_back(
        {"exl100-disk",
         "EXL 100 with an Exeldisk",
         "The EXL 100 with Exelvision's disk drive, which starts ExelDOS, and the 16K of memory that its games load "
         "into.",
         {{"model", std::string("EXL100")}, {"disk_unit", std::string("200")}, {"exelmemoire", std::string("16k")}}});
    presets.push_back({"exl100-exelmemoire",
                       "EXL 100 with an Exelmemoire",
                       "The EXL 100 with 16K of battery-backed memory, which keeps programs and starts them.",
                       {{"model", std::string("EXL100")}, {"exelmemoire", std::string("16k")}}});
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "exl100",
        "EXL100",
        "Exelvision EXL 100 / Exeltel",
        "Exelvision EXL 100 / Exeltel",
        "Vitrine contributors",
        "The Exelvision EXL 100 (1984) and Exeltel (1986), the French home computers built around TI's TMS7000 "
        "microcontrollers: an infrared keyboard and joysticks, the TMS3556 display processor and TMS5220 speech.",
        "Exelvision", 1984};
    return kInfo;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings{};
    return kSettings;
  }

  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Texas Instruments TMS7020, 2.46 MHz", "Texas Instruments TMS3556", "Texas Instruments TMS5220 speech",
         "34K", "cassette, cartridge, 3.5-inch disks"},
        {"Exeltel", "Texas Instruments TMS7040, 2.46 MHz", "", "", "64K", "cartridge, 3.5-inch disks"},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "Choose the machine.", "EXL100",
                      {{"EXL100", "Exelvision EXL 100"}, {"Exeltel", "Exelvision Exeltel"}});
      schema.add_enum("bios", "Exeltel system ROM", "The Exeltel's built-in system ROM: French v1.4 or Spanish (Amper).",
                      "FR", {{"FR", "French v1.4"}, {"ES", "Spanish (Amper)"}});
      schema.add_enum("disk_unit", "Exeldisk",
                      "Exelvision's disk drive with its 40K of memory, by the version of its ROM.", "none",
                      {{"none", "Not plugged in"},
                       {"200", "ROM 2.00"},
                       {"150", "ROM 1.50"},
                       {"131", "ROM 1.31"},
                       {"120", "ROM 1.20"}});
      schema.add_enum("exelmemoire", "Exelmemoire",
                      "The cartridge of battery-backed memory, with its own small system, CROS.", "none",
                      {{"none", "Not plugged in"}, {"16k", "16K"}, {"64k", "Two volumes of 16K (the 64K model)"}});
      return schema;
    }();
    return kSync;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"exl100.main",
         "EXL 100 TMS7020 internal ROM",
         true,
         {{"98a07297dcdacef41c793c197b6496dac1e8e744", 2048, "exl100in.bin"}}},
        {"exl100.sub",
         "EXL 100 TMS7041 I/O processor internal ROM",
         true,
         {{"b71d545664a974d8ad39bdf600c5b9884c3efab6", 4096, "exl100_7041.bin"}}},
        {"exl100.exeltel.main",
         "Exeltel TMS7040 internal ROM",
         false,
         {{"442a852eb68ef78974733d169084752a131de23d", 4096, "exeltel_7040.bin"}}},
        {"exl100.exeltel.sub",
         "Exeltel TMS7042 I/O processor internal ROM (rebuilt from the TMS7041 at load)",
         false,
         {{"8452849df7eac8a89cf03ee98e2306047c1c4c38", 4096,
           "exeltel_7042.bin (address-swapped TMS7041 dump, un-swapped at load)", KnownDump::Status::Acceptable},
          {"b71d545664a974d8ad39bdf600c5b9884c3efab6", 4096,
           "exl100_7041.bin (good TMS7041, rebuilt as a TMS7042 at load)", KnownDump::Status::Acceptable}}},
        {"exl100.exeltel.fr",
         "Exeltel French system ROM v1.4",
         false,
         {{"2cb4c784fba3aec52770999bb99a9a303269bf89", 65536, "exeltel14.bin"}}},
        {"exl100.exeltel.es",
         "Exeltel Spanish system ROM (Amper)",
         false,
         {{"3bff16542f8ac55b9841084ea38034132459facb", 65536, "amper.bin"}}},
        {"exl100.speech",
         "Exeltel system speech ROM (TMS6100)",
         false,
         {{"03863087a071b8f22d36a52d18243f1c33e17ff7", 16384, "cm62312.bin"}}},
        {"exl100.exeldisk.200",
         "Exeldisk ROM 2.00",
         false,
         {{"16926a7b370ed5df879a0f16c3afa339228de4eb", 8192, "exeldisk_200.rom"}}},
        {"exl100.exeldisk.150",
         "Exeldisk ROM 1.50",
         false,
         {{"c1020ef723b78bf186bd13e726ea2c4f13e303e5", 8192, "exeldisk_150.rom"}}},
        {"exl100.exeldisk.131",
         "Exeldisk ROM 1.31",
         false,
         {{"4b69de67548d1f8492a9ad2b4675111a920d7fb2", 8192, "exeldisk_131.rom"}}},
        {"exl100.exeldisk.120",
         "Exeldisk ROM 1.20",
         false,
         {{"52ae0530b035f7f3abb257193ac5a78e75130279", 8192, "exeldisk_120.rom"}}},
        {"exl100.exelmemoire.16k",
         "CROS 1.5, the 16K Exelmemoire's ROM",
         false,
         {{"a7876519fad866b7611e03d1ec9abb25b70e590d", 8192, "exelmemoire_16k.rom"}}},
        {"exl100.exelmemoire.64k",
         "CROS 1.1, the 64K Exelmemoire's ROM",
         false,
         {{"413ba715e75a29fa4c2243683393c4f49bbb0a10", 8192, "exelmemoire_64k.rom"}}},
        {"exl100.basic",
         "ExelBASIC cartridge (32K), put in for a tape that is started",
         false,
         {{"96b02b357f647be250603367091055ae7b8b5cc0", 32256, "exelbasic.bin"}}},
    };
    return kFirmware;
  }

  std::vector<std::string> per_model_sync_keys() const override { return {"bios"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view) const override {
    return {{"bios", std::string("FR")}};
  }

  std::map<std::string, std::string> default_bindings() const override { return exl100::default_bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Exl100>(params);
  }
};
} // namespace

const emu::CoreFactory& exl100_factory() {
  static const Exl100Factory kFactory;
  return kFactory;
}
} // namespace vitrine::cores
