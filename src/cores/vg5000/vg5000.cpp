// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Sandro Ronco
// Derived from: MAME @ db241df3f0 src/mame/philips/vg5k.cpp (the models, ROMs, firmware, ports and keyboard wiring)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/vg5000/vg5000.h"

#include "common/hash.h"
#include "cores/vg5000/keyboard.h"
#include "cores/vg5000/machine.h"
#include "cores/vg5000/tape.h"
#include "devices/cpu/z80/z80_disassembler.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

constexpr std::array<const char*, 6> kTapeControls = {"Play Tape",       "Stop Tape",       "RTZ Tape",
                                                      "Next Tape Block", "Prev Tape Block", "Record Tape"};

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "ROM version",
               "The VG-5000's BASIC and monitor ROM: version 1.1 (a single 16K ROM, the default) or version 1.0 "
               "(the two 8K ROMs of the first machines). The Radiola and Schneider VG-5000 use the same ROMs.",
               "Basic11",
               {{"Basic11", "VG-5000 BASIC 1.1"}, {"Basic10", "VG-5000 BASIC 1.0"}});
    s.add_enum("ram", "RAM",
               "The machine's 24K (16K of system RAM at &4000 and 8K for the video processor) or that with the "
               "16K or 32K memory expansion at &8000-&BFFF or &8000-&FFFF.",
               "24K",
               {{"24K", "24K (no expansion)"},
                {"40K", "24K + 16K expansion"},
                {"56K", "24K + 32K expansion"}});
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "While the ROM's cassette routine waits for the signal's next edge, the tape is moved on to it: "
               "every bit is still read from the signal, in a fraction of the time. Off, it loads in real time.",
               true);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("volume", "Volume", "The 1-bit sound output's volume.", 75, 0, 100);
    s.add_int("tape_volume", "Tape volume", "The cassette's signal while it plays.", 0, 0, 100);
    return s;
  }();
  return schema;
}


class Vg5000Core final : public Core,
                        private MemoryDomains,
                        private MediaBay,
                        private TapeDeckStatus,
                        private DriveLight,
                        private OnScreenKeyboard,
                        private Debuggable,
                        private Disassembler,
                        private Tracer,
                        private ExecHooks {
public:
  explicit Vg5000Core(const CoreCreateParams& params) : controller_def_("Philips VG-5000 Controller") {
    const auto& sync = params.sync_settings;
    const auto firmware = [&](const char* id, std::size_t bytes, const char* what) {
      auto data = params.firmware ? params.firmware(id) : std::nullopt;
      if (!data || data->size() != bytes) {
        throw std::runtime_error(std::string("The VG-5000 needs its ") + what + " (" + id +
                                 "): see the firmware manager.");
      }
      return std::move(*data);
    };
    vg5000::Config config;
    config.model = sync.get_string("model") == "Basic10" ? vg5000::Model::Basic10 : vg5000::Model::Basic11;
    config.rom = firmware(config.model == vg5000::Model::Basic10 ? "vg5000.basic10" : "vg5000.basic11", 0x4000,
                          "BASIC and monitor ROM");
    config.charset = firmware("vg5000.charset", 0x2000, "EF9345 character generator ROM");
    const auto& ram = sync.get_string("ram");
    config.expansion_kb = ram == "40K" ? 16 : ram == "56K" ? 32 : 0;
    config.accelerate_loaders = sync.get_bool("accelerate_loaders");
    machine_ = std::make_unique<vg5000::Machine>(std::move(config));
    build_controller();
    media_slots_.push_back({"tape", "Tape", {"k7", "wav", "csw"}});
    put_settings(params.settings);
  }

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    poll_input(input);
    machine_->printer.begin_frame();
    machine_->execute_frame(flags.render_video);
    audio_ = machine_->end_audio_frame();
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !machine_->input_read;
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(vg5000::Machine::kFrameCycles)};
  }

  [[nodiscard]] VideoView video() const override {
    const int width = machine_->picture_width();
    const int height = machine_->picture_height();
    return {machine_->picture(), width, height, width, width, machine_->virtual_height(), 1};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(vg5000::Machine::kCpuHz),
                    static_cast<std::uint64_t>(vg5000::Machine::kFrameCycles)};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    volume_ = static_cast<int>(s.get_int("volume"));
    machine_->set_volume(volume_);
    tape_volume_ = static_cast<int>(s.get_int("tape_volume"));
    machine_->set_tape_volume(tape_volume_);
  }

  void sync_state(StateArchive& ar) override {
    ar.section("vg5000", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.sync_array("held", std::span(held_));
      ar.section("media", 1, [&] {
        tapes_.sync_state(ar, "vg5000/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
      });
      machine_->sync_state(ar);
    });
  }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::Printer:
      return static_cast<Printer*>(&machine_->printer);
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

private:
  struct KeyButton {
    std::size_t index = 0;
    int port = 0;
    int bit = 0;
    bool direct = false;
  };

  void build_controller() {
    for (const auto& key : vg5000::keys()) {
      KeyButton button;
      button.index = controller_def_.add_button(key.control, "Keyboard");
      button.port = key.port;
      button.bit = key.bit;
      button.direct = key.direct;
      key_buttons_.push_back(button);
    }
    for (int p = 0; p < 2; ++p) {
      const std::string prefix = "P" + std::to_string(p + 1) + " ";
      const std::string category = "Joystick " + std::to_string(p + 1);
      for (const char* direction : {"Up", "Down", "Left", "Right", "Fire"}) {
        joy_buttons_[static_cast<std::size_t>(p)].push_back(
            controller_def_.add_button(prefix + direction, category));
      }
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");
    for (const char* control : kTapeControls) {
      tape_buttons_.push_back(controller_def_.add_button(control, "Cassette"));
    }
  }

  [[nodiscard]] bool edge(std::size_t index, bool down) {
    const bool fresh = down && held_.at(index) == 0;
    held_.at(index) = down ? 1 : 0;
    return fresh;
  }

  void tape_button(int button) {
    auto& deck = machine_->deck();
    switch (button) {
    case 0:
      deck.play();
      break;
    case 1:
      deck.stop(false);
      break;
    case 2:
      deck.rewind();
      break;
    case 3:
      deck.skip_block(true);
      break;
    case 4:
      deck.skip_block(false);
      break;
    case 5:
      deck.record();
      break;
    default:
      break;
    }
  }

  void poll_input(const InputFrame& input) {
    auto& m = *machine_;
    if (edge(0, input.pressed(btn_power_))) {
      m.power_on();
    }
    const bool reset_down = input.pressed(btn_reset_);
    if (edge(1, reset_down)) {
      m.reset_machine();
    }
    m.set_reset_held(reset_down);
    for (std::size_t t = 0; t < tape_buttons_.size(); ++t) {
      if (edge(2 + t, input.pressed(tape_buttons_[t]))) {
        tape_button(static_cast<int>(t));
      }
    }
    m.clear_keys();
    bool delta_down = false;
    for (const auto& key : key_buttons_) {
      const bool down = input.pressed(key.index);
      if (key.direct) {
        delta_down = delta_down || down;
      } else if (down) {
        m.set_key(key.port, key.bit, true);
      }
    }
    if (edge(8, delta_down)) {
      m.pulse_nmi();
    }
    for (int p = 0; p < 2; ++p) {
      const auto& b = joy_buttons_[static_cast<std::size_t>(p)];
      m.set_joystick(p, input.pressed(b[0]), input.pressed(b[1]), input.pressed(b[2]), input.pressed(b[3]),
                     input.pressed(b[4]));
    }
  }

  // ---- media: the tape ----

  void load_tape() {
    in_deck_ = tapes_.current();
    if (const auto* entry = tapes_.current_entry()) {
      machine_->deck().load(entry->value);
    } else {
      machine_->deck().eject();
    }
  }

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot != 0) {
      throw std::out_of_range("no such media slot");
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    std::vector<devices::TapeBlock> blocks;
    try {
      blocks = vg5000::read_vg5000_tape(image, name);
    } catch (const devices::TapeFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) {
      select(slot, index);
    }
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot != 0) {
      return;
    }
    tapes_.set_current(index);
    load_tape();
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (slot != 0) {
      return;
    }
    if (tapes_.current() == index) {
      select(slot, std::nullopt);
    }
    tapes_.remove(index);
    in_deck_ = tapes_.current();
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    return slot == 0 ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    return slot == 0 ? tapes_.current() : std::nullopt;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != 0 || position >= machine_->deck().blocks().size()) {
      return false;
    }
    machine_->deck().set_current_block(static_cast<int>(position));
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    if (slot != 0 || !machine_->deck().loaded() || machine_->deck().current_block() < 0) {
      return std::nullopt;
    }
    return static_cast<std::size_t>(machine_->deck().current_block());
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot != 0 || tapes_.current() != index || !machine_->deck().has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(machine_->deck().blocks()), "csw"};
  }

  // ---- TapeDeckStatus ----

  [[nodiscard]] std::size_t media_slot() const override { return 0; }
  [[nodiscard]] bool loaded() const override { return machine_->deck().loaded(); }
  [[nodiscard]] bool playing() const override { return machine_->deck().playing(); }
  [[nodiscard]] bool tape_recording() const override { return machine_->deck().recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }
  [[nodiscard]] int current_block() const override { return machine_->deck().current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& block : machine_->deck().blocks()) {
      std::string name = devices::tape_block_type_name(block.type);
      for (const auto& [kind, value] : block.info) {
        if (kind == devices::TapeInfo::Title) {
          name += ": " + value;
          break;
        }
      }
      out.push_back(std::move(name));
    }
    return out;
  }
  [[nodiscard]] double position_seconds() const override {
    return static_cast<double>(machine_->deck().elapsed_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] double length_seconds() const override {
    return static_cast<double>(machine_->deck().length_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }

  // ---- DriveLight ----

  [[nodiscard]] bool light_on() const override { return machine_->tape_motor() || machine_->deck().playing(); }
  [[nodiscard]] std::string light_label() const override { return "Tape"; }

  // ---- OnScreenKeyboard ----

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return vg5000::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"vg5000"}; }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = machine_->cpu;
    using C = vg5000::Cpu;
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
            {"R", c.Regs[C::R], 8}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& c = machine_->cpu;
    using C = vg5000::Cpu;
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
        c.set_reg16(pair.lo, pair.hi, v16);
        return true;
      }
    }
    struct Single {
      std::string_view name;
      std::uint16_t reg;
    };
    static constexpr Single kSingles[] = {{"A", C::A}, {"F", C::F}, {"I", C::I}, {"R", C::R}};
    for (const auto& single : kSingles) {
      if (name == single.name) {
        c.Regs[single.reg] = v8;
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(machine_->now()); }

  [[nodiscard]] std::string cpu_name() const override { return "Z80"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto d = devices::disassemble_z80(static_cast<std::uint16_t>(address), peek());
    return {std::move(d.text), d.length};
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
    hook_cpu();
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_access_hook_ = std::move(hook);
    hook_cpu();
    return true;
  }
  void hook_cpu() {
    auto& m = *machine_;
    m.mem_access_hook = ram_access_hook_;
    if (port_write_hook_) {
      m.io_write_hook = [this](std::uint16_t port, std::uint8_t value) { port_write_hook_(port, value); };
    } else {
      m.io_write_hook = nullptr;
    }
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      m.cpu.TraceCallback = nullptr;
      return;
    }
    m.cpu.TraceCallback = [this](const char* event) {
      if (event != nullptr) {
        if (trace_sink_) {
          trace_sink_({event, {}});
        }
        interrupt_taken_ = true;
        return;
      }
      const auto pc = machine_->cpu.reg16(vg5000::Cpu::PCl, vg5000::Cpu::PCh);
      if (trace_sink_) {
        trace_sink_({devices::z80_trace_disassembly(pc, peek()), devices::z80_trace_registers(machine_->cpu)});
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, machine_->cpu.reg16(vg5000::Cpu::SPl, vg5000::Cpu::SPh), interrupt_taken_});
      }
      interrupt_taken_ = false;
    };
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [m = machine_.get()](std::uint16_t a) { return m->peek(a); };
  }

  // ---- MemoryDomains ----

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(machine_->ram());
      expansion_domain_.rebind(machine_->expansion());
      vram_domain_.rebind(machine_->ef9345().video_ram());
      rom_domain_.rebind(std::span(const_cast<std::vector<std::uint8_t>&>(machine_->rom())));
      charset_domain_.rebind(std::span(const_cast<std::vector<std::uint8_t>&>(machine_->charset())));
      domain_ptrs_ = {&ram_domain_, &vram_domain_, &rom_domain_, &charset_domain_, &bus_domain_};
      if (!machine_->expansion().empty()) {
        domain_ptrs_.insert(domain_ptrs_.begin() + 1, &expansion_domain_);
      }
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return &ram_domain_; }

  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(const std::unique_ptr<vg5000::Machine>& machine) : machine_(machine) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return machine_->peek(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_->poke_ram(static_cast<std::uint16_t>(address), value);
    }

  private:
    const std::unique_ptr<vg5000::Machine>& machine_;
  };

  std::unique_ptr<vg5000::Machine> machine_;
  int volume_ = 75;
  int tape_volume_ = 0;
  FrameCounters counters_;
  std::span<const std::int16_t> audio_;

  ControllerDefinition controller_def_;
  std::vector<KeyButton> key_buttons_;
  std::array<std::vector<std::size_t>, 2> joy_buttons_;
  std::size_t btn_reset_ = 0;
  std::size_t btn_power_ = 0;
  std::array<std::uint8_t, 12> held_{};
  std::vector<std::size_t> tape_buttons_;

  std::vector<MediaSlot> media_slots_;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain expansion_domain_{"Expansion RAM", {}};
  ByteSpanDomain vram_domain_{"Video RAM", {}};
  ByteSpanDomain rom_domain_{"BASIC ROM", {}, false};
  ByteSpanDomain charset_domain_{"Character ROM", {}, false};
  BusDomain bus_domain_{machine_};
  std::vector<MemoryDomain*> domain_ptrs_;
};

class Vg5000Factory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Philips ");
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"vg5000",
                                "VG5000",
                                "Philips VG5000",
                                "Philips VG5000",
                                "Vitrine contributors",
                                "The Philips VG5000 and the Radiola and Schneider VG5000 versions: a Z80 with the "
                                "EF9345 video controller (40 columns, 8 colours, semigraphics), 24K of RAM, 1-bit "
                                "sound and cassette.",
                                "Philips", 1984};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 4 MHz", "Thomson EF9345", "beeper", "24K", "cassette"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"vg5000.basic11", "VG-5000 BASIC 1.1 ROM (16K)", true,
         {{"58eccce33cc21fc17bc83921018f531b8001eda3", 16384, "vg5k11.bin", S::Ideal}}},
        {"vg5000.basic10", "VG-5000 BASIC 1.0 ROM (16K, MAME marks it a bad dump)", false,
         {{"5ad1787a6a597b5c3eedb7c3704b649faa9be4ca", 16384, "vg5k10.bin", S::Bad}}},
        {"vg5000.charset", "EF9345 character generator ROM (8K, MAME marks it a bad dump)", true,
         {{"d0ef530be33bfc296314e7152302d95fdf9520fc", 8192, "charset.rom", S::Bad}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Vg5000Core>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key Run Stop", "Escape"},
        {"Key Print", "Page Up"},
        {"Key Space", "Space"},
        {"Key Return", "Return"},
        {"Key Shift", "Left Shift"},
        {"Key Right Shift", "Right Shift"},
        {"Key Ctrl", "Left Ctrl, Right Ctrl"},
        {"Key Caps Lock", "CapsLock"},
        {"Key Delete", "Backspace"},
        {"Key List", "Home"},
        {"Key Insert", "Insert"},
        {"Key Delta", "End"},
        {"Key Left", "Left"},
        {"Key Right", "Right"},
        {"Key Up", "Up"},
        {"Key Down", "Down"},
        {"Key Minus", "-"},
        {"Key Equals", "="},
        {"Key Divide", "/"},
        {"Key Multiply", "`, Keypad *"},
        {"Key Colon", ";"},
        {"Key Semicolon", "'"},
        {"Key Comma", ","},
        {"Key Plus", "\\"},
        {"Key Less", "."},
        {"Key Bracket", "["},
        {"Key Ellipsis", "]"},
        {"P1 Fire", "Pad1 A"},
        {"P2 Fire", "Pad2 A"},
    };
    for (int p = 1; p <= 2; ++p) {
      const auto pad = "Pad" + std::to_string(p) + " ";
      const auto name = "P" + std::to_string(p) + " ";
      b[name + "Up"] = pad + "Up, " + pad + "LStickUp";
      b[name + "Down"] = pad + "Down, " + pad + "LStickDown";
      b[name + "Left"] = pad + "Left, " + pad + "LStickLeft";
      b[name + "Right"] = pad + "Right, " + pad + "LStickRight";
    }
    for (char c = '0'; c <= '9'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    return b;
  }
};

} // namespace

const emu::CoreFactory& vg5000_factory() {
  static const Vg5000Factory factory;
  return factory;
}

} // namespace vitrine::cores
