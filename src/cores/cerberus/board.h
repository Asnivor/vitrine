// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/cerberus/cat.h"
#include "cores/cerberus/keyboard.h"
#include "cores/cerberus/media.h"
#include "cores/cerberus/programs.h"
#include "cores/cerberus/video.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/controller.h"
#include "emu/core.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cerberus {

using namespace vitrine::emu;

constexpr int kMasterClock = Video::kPixelClock;
constexpr int kFrameTicks = Video::kFrameTicks;
// The CPU clock against the pixel clock: 8 MHz is 25.175 MHz x 320 / 1007, 4 MHz x 160 / 1007.
constexpr int kCpuDenominator = 1007;
constexpr int kCpuNumeratorFast = 320;
constexpr int kCpuNumeratorSlow = 160;
constexpr int kTypedGapMs = 40; // between two keys the core types for a program put on a card
constexpr int kNmi6502Cycles = 2; // how long the 6502's NMI line is held, in its own clocks

constexpr const char* kChardefs = "cerberus.chardefs";
constexpr const char* kBanner = "cerberus.banner";
constexpr const char* kBasicZ80 = "cerberus.basicz80";
constexpr const char* kBasic65 = "cerberus.basic65";
constexpr const char* kCapitan = "cerberus.capitan";
constexpr const char* kHelp = "cerberus.help";

enum class Model { k2100, k2080 };

class Cerberus;


struct Z80Bus {
  Cerberus& machine;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t pc);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Z80 = devices::Z80<Z80Bus>;

struct Cpu65Bus {
  Cerberus& machine;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};
using Cpu65 = devices::M6502<Cpu65Bus>;

// One key or wait of the script that starts a program put on a card.
struct ScriptItem {
  enum class Kind : std::uint8_t { kChar, kWaitRest, kDelayMs };
  Kind kind = Kind::kChar;
  std::uint16_t value = 0;
};


class Cerberus final : public Core,
                           public MemoryDomains,
                           public Debuggable,
                           public Disassembler,
                           public Tracer,
                           public ExecHooks {
public:
  explicit Cerberus(const CoreCreateParams& params);
  ~Cerberus() override = default;

  // ---- emu::Core ----
  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_; }
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override;
  [[nodiscard]] VideoView video() const override;
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override { return {kMasterClock, kFrameTicks}; }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void sync_state(StateArchive& archive) override;
  void put_settings(const SettingsValues& /*settings*/) override {}

  // ---- what Cat asks of the machine ----
  [[nodiscard]] std::uint8_t* ram() { return ram_.data(); }
  void cpu_hold() { cpu_go_ = false; }
  void cpu_go() { cpu_go_ = true; }
  void cpu_arm_run();
  void cpu_start();
  void cpu_stop();
  void cpu_stop_both();
  void nmi_pulse();
  [[nodiscard]] std::uint32_t contention(std::uint16_t address) const;
  [[nodiscard]] Buzzer& buzzer() { return buzzer_; }
  [[nodiscard]] devices::DiskImage* card_image() const { return media_.image(); }
  [[nodiscard]] bool cpu65_fetching() const { return cpu65_.sync(); }

  // ---- the processors' buses ----
  std::uint8_t cpu_read(std::uint16_t address, bool fetch);
  void cpu_write(std::uint16_t address, std::uint8_t value);
  void z80_fetch(std::uint16_t pc);
  void z80_hardware_out(std::uint16_t port, std::uint8_t value);

private:
  // ---- emu::MemoryDomains ----
  [[nodiscard]] std::span<MemoryDomain* const> domains() override { return domains_; }
  [[nodiscard]] MemoryDomain* main_memory() override { return &ram_domain_; }
  // ---- emu::Debuggable ----
  [[nodiscard]] std::vector<RegisterValue> registers() const override;
  bool set_register(std::string_view name, std::uint64_t value) override;
  [[nodiscard]] std::uint64_t total_cycles() const override { return cpu_cycles_; }
  // ---- emu::Disassembler ----
  [[nodiscard]] std::string cpu_name() const override { return cat_.z80() ? "Z80" : "65C02"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override;
  // ---- emu::Tracer and emu::ExecHooks ----
  [[nodiscard]] std::string trace_header() const override {
    return "CERBERUS instruction; registers of the processor that CAT has selected";
  }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    trace_ = std::move(sink);
    update_watching();
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_ = std::move(hook);
    update_watching();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_ = std::move(hook);
    update_watching();
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_write_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_access_ = std::move(hook);
    return true;
  }
  [[nodiscard]] void* query_service(ServiceId id) override;

  // ---- the machine ----
  void power_on();
  void reset_line();
  void read_input(const InputFrame& input);
  void tick();
  void pass_quiet();
  void cpu_cycle();
  void instruction(std::uint16_t pc, bool interrupt);
  void update_watching() { watching_ = trace_ || exec_ || step_; }

  // ---- starting a program put on a card ----
  void plan_start();
  void append_text_script(std::string_view text);
  void append_delay(int ms);
  void append_wait_rest();
  void run_script();

  class Bus final : public MemoryDomain {
  public:
    explicit Bus(Cerberus& machine) : machine_(machine) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 65536; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return machine_.ram_[static_cast<std::uint16_t>(address)];
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_.ram_[static_cast<std::uint16_t>(address)] = value;
    }

  private:
    Cerberus& machine_;
  };

  Model model_;
  ControllerDefinition controller_{"CERBERUS"};
  FrameCounters counters_{};
  std::span<const std::int16_t> audio_;
  devices::StereoSynth synth_;
  devices::OneBitBeeper buzzer_out_{"buzzer"};
  Buzzer buzzer_;

  std::array<std::uint8_t, 65536> ram_{};
  Video video_{ram_.data()};

  // Firmware files for the cards the core makes; the spans in `firmware_` point into these and never move.
  std::vector<std::uint8_t> chardefs_bytes_;
  std::vector<std::uint8_t> banner_bytes_;
  std::vector<std::uint8_t> basicz80_bytes_;
  std::vector<std::uint8_t> basic65_bytes_;
  std::vector<std::uint8_t> capitan_bytes_;
  std::vector<std::uint8_t> help_bytes_;
  CardFirmware firmware_{};
  Media media_{firmware_};
  Keys keys_{controller_};
  Cat cat_;
  devices::DiskImage* card_ = nullptr; // in the socket during this frame

  Z80Bus z80_bus_{*this};
  Z80 z80_{z80_bus_};
  Cpu65Bus cpu65_bus_{*this};
  Cpu65 cpu65_{cpu65_bus_, devices::M6502Variant::Wdc65C02};
  std::int64_t cpu_cycles_ = 0;
  bool cpu_go_ = false;        // CPUGO high and the reset line released: the selected CPU's clock ticks
  bool cpu_ever_started_ = false; // a program has run: there is a processor for the debugger to look at
  int cpu_accumulator_ = 0;
  std::uint32_t cpu_stall_ = 0; // pixel clocks the selected CPU is held by a dual-ported memory
  int nmi_release_ = 0;         // 6502 clocks of NMI still held high
  bool interrupt_pending_ = false;

  std::int64_t clock_ = 0;
  int frame_cycle_ = 0;
  std::size_t reset_button_ = 0;
  std::size_t power_button_ = 0;
  bool reset_held_ = false;
  bool power_held_ = false;

  // The typed start of a program put on a card.
  std::array<ScriptItem, 96> script_{};
  int script_length_ = 0;
  int script_index_ = 0;
  std::int64_t script_next_ = 0; // master clocks
  std::uint64_t started_hash_ = 0;
  const Media::Card* last_entry_ = nullptr;

  // Debugger hooks and what they watch.
  std::function<void(const TraceLine&)> trace_;
  std::function<void(std::uint64_t)> exec_;
  std::function<void(const Step&)> step_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_;
  std::function<void(std::uint64_t, bool)> ram_access_;
  bool watching_ = false;

  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  Bus bus_{*this};
  std::array<MemoryDomain*, 2> domains_{&ram_domain_, &bus_};
};

} // namespace vitrine::cerberus
