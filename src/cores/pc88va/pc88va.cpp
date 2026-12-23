// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pc88va/pc88va.h"

#include "cores/pc88va/board.h"
#include "devices/cpu/v30/v30.h"
#include "devices/cpu/x86/x86_trace.h"
#include "devices/video/multisync_monitor/multisync_monitor.h"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace vitrine::cores {
namespace pc88va {
namespace {

using namespace emu;
using devices::X86Isa;
using devices::x86::BusCycle;

std::string checked_date(const std::string& text) {
  constexpr std::string_view kPattern = "0000-00-00 00:00:00";
  const bool good = text.size() == kPattern.size() && std::ranges::equal(text, kPattern, [](char c, char pattern) {
                      return pattern == '0' ? c >= '0' && c <= '9' : c == pattern;
                    });
  if (!good) {
    throw std::runtime_error("The PC-88VA's clock start is not a date and time (YYYY-MM-DD HH:MM:SS): " + text);
  }
  return text;
}

Board::Options board_options(const SettingsValues& settings) {
  Board::Options options;
  options.ram_bytes = settings.get_string("memory") == "512" ? 0x80000U : 0xA0000U;
  options.high_scan = settings.get_string("monitor") == "24";
  options.mouse = settings.get_string("port") == "mouse";
  options.clock_start = checked_date(settings.get_string("clock_start"));
  return options;
}

devices::MonitorScan monitor_scan() {
  // NEC's own take the machine's 24.8 kHz and a television's 15.7.
  devices::MonitorScan scan;
  scan.line[0] = {1'500'000, 1'650'000};
  scan.line[1] = {2'400'000, 2'600'000};
  scan.line_bands = 2;
  scan.field = {4'500, 7'500};
  scan.relock_ms = 200;
  return scan;
}

// What the debugger has asked to be told.
struct Hooks {
  std::function<void(const TraceLine&)> trace;
  std::function<void(std::uint64_t)> exec;
  std::function<void(const ExecHooks::Step&)> step;

  [[nodiscard]] bool any() const { return trace || exec || step; }
};

// The uPD9002: a V50, which is a V30 with its peripherals, those being the board's here. It also has a Z80, for the
// PC-8801's modes, which isn't emulated: the instruction that starts it (0F FE) does nothing.
class Processor {
public:
  explicit Processor(Board& board) : board_(board) {}

  // ---- the V30's bus ----
  void bus_start(BusCycle kind, std::uint32_t address, bool) {
    const bool memory = kind == BusCycle::kFetch || kind == BusCycle::kMemoryRead || kind == BusCycle::kMemoryWrite;
    waits_ = board_.take_waits(memory ? address : 0);
  }
  bool ready() {
    if (waits_ > 0) {
      --waits_;
      return false;
    }
    return true;
  }
  std::uint16_t bus_read(BusCycle kind, std::uint32_t address, bool word) {
    if (kind == BusCycle::kInterruptAcknowledge) {
      return board_.acknowledge_interrupt();
    }
    if (kind == BusCycle::kIoRead) {
      const int port = static_cast<int>(address & 0xFFFF);
      const int low = board_.in8(port);
      return static_cast<std::uint16_t>(word ? low | board_.in8(port + 1) << 8 : low);
    }
    const int low = board_.read8(address);
    return static_cast<std::uint16_t>(word ? low | board_.read8(address + 1) << 8 : low);
  }
  void bus_write(BusCycle kind, std::uint32_t address, std::uint16_t value, bool word) {
    if (kind == BusCycle::kIoWrite) {
      const int port = static_cast<int>(address & 0xFFFF);
      if (word) {
        board_.out16(port, value);
      } else {
        board_.out8(port, static_cast<std::uint8_t>(value));
      }
      return;
    }
    board_.write8(address, static_cast<std::uint8_t>(value));
    if (word) {
      board_.write8(address + 1, static_cast<std::uint8_t>(value >> 8));
    }
  }
  void tick() {
    board_.advance_to(board_.now() + kProcessorTicks);
    cpu_.set_intr(board_.interrupt());
  }

  void power_on() {
    cpu_.power_on();
    reset();
  }
  void reset() {
    waits_ = 0;
    cpu_.reset();
  }

  void run(const Hooks& hooks) {
    const bool hooked = hooks.any();
    while (!board_.frame_over()) {
      if (hooked) {
        call_hooks(hooks);
      }
      cpu_.step();
    }
  }

  [[nodiscard]] std::uint64_t cycles() const { return cpu_.cycles(); }
  [[nodiscard]] std::vector<RegisterValue> registers() const { return devices::x86_registers(cpu_); }
  bool set_register(std::string_view name, std::uint64_t value) {
    return devices::set_x86_register(cpu_, name, value);
  }
  [[nodiscard]] Disassembly disassemble(std::uint32_t address) const {
    auto line = devices::disassemble_as_cpu(cpu_, address - code_base(), code_reader(), X86Isa::kV20);
    return {std::move(line.text), line.length};
  }

  void sync_state(StateArchive& archive) {
    cpu_.sync_state(archive);
    archive.sync("waits", waits_);
  }

private:
  [[nodiscard]] std::uint32_t code_base() const { return static_cast<std::uint32_t>(cpu_.segments[1]) << 4; }
  [[nodiscard]] std::function<std::uint8_t(std::uint32_t)> code_reader() const {
    return [this, base = code_base()](std::uint32_t offset) { return board_.peek(base + offset); };
  }

  void call_hooks(const Hooks& hooks) const {
    const std::uint32_t address = code_base() + cpu_.ip();
    if (hooks.exec) {
      hooks.exec(address);
    }
    if (hooks.step) {
      hooks.step({address, (static_cast<std::uint32_t>(cpu_.segments[2]) << 4) + cpu_.regs[4], false});
    }
    if (hooks.trace) {
      hooks.trace(
          {devices::x86_trace_disassembly(cpu_, code_reader(), X86Isa::kV20), devices::x86_trace_registers(cpu_)});
    }
  }

  Board& board_;
  int waits_ = 0;
  devices::V30<Processor> cpu_{*this};
};

// NEC's PC-88VA. Sources are in docs/pc88va.md.
class Pc88Va final : public emu::Core,
                     public MemoryDomains,
                     public Debuggable,
                     public Disassembler,
                     public Tracer,
                     public ExecHooks,
                     public SaveRam {
public:
  explicit Pc88Va(const CoreCreateParams& params)
      : board_(board_options(params.sync_settings), load_roms(params.sync_settings.get_string("model"), params),
               controller_),
        processor_(board_) {
    reset_ = controller_.add_button("Reset", "Power");
    power_ = controller_.add_button("Power", "Power");
    std::ranges::fill(board_.switches(), std::uint8_t{0xFF});
    board_.power_on();
    processor_.power_on();
  }

  // ---- Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags) override {
    const std::uint64_t start_cycles = processor_.cycles();
    const std::int64_t start = board_.now();
    if (input.pressed(power_)) {
      board_.power_on();
      processor_.power_on();
    } else if (input.pressed(reset_)) {
      board_.reset();
      processor_.reset();
    }
    board_.begin_frame(input);
    processor_.run(hooks_);

    const Video& video = board_.video();
    monitor_.frame(video.line_rate(), video.line_rate() / video.lines_per_field(),
                   (board_.now() - start) * 1'000'000 / kMillisecond);
    audio_.samples = board_.end_frame();
    const bool polled = board_.take_polled();
    ++counters_.frame;
    counters_.is_lag = !polled;
    if (!polled) {
      ++counters_.lag_count;
    }
    return {!polled, processor_.cycles() - start_cycles};
  }

  const ControllerDefinition& controller() const override { return controller_; }
  VideoView video() const override {
    static const std::vector<std::uint32_t> kBlack(static_cast<std::size_t>(Video::kWidth) * Video::kMaxHeight,
                                                   0xFF000000);
    const Video& video = board_.video();
    // The monitor's picture is four by three whatever its lines.
    return {monitor_.showing() ? video.pixels() : kBlack.data(),
            Video::kWidth,
            video.height(),
            Video::kWidth,
            Video::kWidth,
            480,
            1};
  }
  AudioView audio() const override { return audio_; }
  Rational refresh_rate() const override {
    const Video& video = board_.video();
    return {static_cast<std::uint64_t>(video.line_rate()), static_cast<std::uint64_t>(video.lines_per_field()) * 100};
  }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues&) override {}

  void sync_state(StateArchive& archive) override {
    archive.section("PC88VA", 1, [&] {
      archive.sync("frame", counters_.frame);
      archive.sync("lag", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      processor_.sync_state(archive);
      board_.sync_state(archive);
      monitor_.sync_state(archive);
    });
  }

  // ---- debugging ----
  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }
  std::string cpu_name() const override { return "uPD9002"; }
  std::string pc_register() const override { return "PC"; }
  std::uint64_t total_cycles() const override { return processor_.cycles(); }
  std::vector<RegisterValue> registers() const override { return processor_.registers(); }
  bool set_register(std::string_view name, std::uint64_t value) override {
    return processor_.set_register(name, value);
  }
  Disassembly disassemble(std::uint64_t address) const override {
    return processor_.disassemble(static_cast<std::uint32_t>(address));
  }
  std::string trace_header() const override { return devices::kX86TraceHeader; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override { hooks_.trace = std::move(sink); }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override { hooks_.exec = std::move(hook); }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    hooks_.step = std::move(hook);
    return true;
  }

  // ---- the memory switches ----
  std::string save_ram_name() const override { return "PC88VA-switches"; }
  std::vector<std::uint8_t> save_ram() const override {
    const auto switches = board_.switches();
    return {switches.begin(), switches.end()};
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    if (data.size() == Board::kSwitchBytes) {
      std::ranges::copy(data, board_.switches().begin());
    }
  }

private:
  void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(&board_.keyboard());
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(&board_.disks());
    case ServiceId::DriveActivity:
      return static_cast<DriveActivity*>(&board_.disks());
    case ServiceId::DiskInfo:
      return static_cast<DiskInfo*>(&board_.disks());
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(&board_.disks());
    case ServiceId::SaveRam:
      return static_cast<SaveRam*>(this);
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
    default:
      return nullptr;
    }
  }

  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(Board& board) : board_(board) {}
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return 0x100000; }
    int word_size() const override { return 2; }
    std::uint8_t peek(std::uint64_t address) const override { return board_.peek(static_cast<std::uint32_t>(address)); }
    void poke(std::uint64_t address, std::uint8_t value) override {
      board_.poke(static_cast<std::uint32_t>(address), value);
    }

  private:
    Board& board_;
  };

  ControllerDefinition controller_{"NEC PC-88VA"};
  Board board_;
  Processor processor_;
  Hooks hooks_;
  devices::MultisyncTimebase monitor_{monitor_scan()};
  std::size_t reset_ = 0;
  std::size_t power_ = 0;
  FrameCounters counters_{};
  AudioView audio_{};

  BusDomain bus_{board_};
  ByteSpanDomain ram_domain_{"RAM", board_.ram()};
  ByteSpanDomain text_domain_{"Text VRAM", board_.text()};
  ByteSpanDomain graphics_domain_{"Graphics VRAM", board_.graphics()};
  std::array<MemoryDomain*, 4> domains_{&bus_, &ram_domain_, &text_domain_, &graphics_domain_};
};

class Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"pc88va",
                                "NEC PC-88VA",
                                "NEC PC-88VA",
                                "NEC PC-88VA",
                                "Vitrine contributors",
                                "NEC's 16-bit successor to the PC-8801, with 65,536 colours, sprites, a graphics "
                                "processor and FM sound. It runs its own V3 mode's software.",
                                "NEC",
                                1987};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "NEC uPD9002 (V50), 8 MHz", "NEC uPD72022 with sprites, blitter, 65,536 colours", "Yamaha YM2608, beeper",
         "640K", "Two 5.25-inch 1.2 MB disks"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSchema = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "Choose the computer.", "va2", {{"va2", "PC-88VA2"}, {"va", "PC-88VA"}});
      schema.add_enum("memory", "Memory", "The machine's own 512 KB, or with the expansion that some games ask for.",
                      "640", {{"640", "640 KB"}, {"512", "512 KB"}});
      schema.add_enum("monitor", "Monitor",
                      "The 24.8 kHz monitor shows 400 lines; the 15.7 kHz one, or a television, shows 200.", "24",
                      {{"24", "24.8 kHz, 400 lines"}, {"15", "15.7 kHz, 200 lines"}});
      schema.add_enum("port", "Joystick or mouse", "What is plugged into the socket on the front.", "joystick",
                      {{"joystick", "Joystick"}, {"mouse", "Mouse"}});
      schema.add_string("clock_start", "Clock start",
                        "The calendar's date and time when the computer is switched on, as YYYY-MM-DD HH:MM:SS. It "
                        "never reads the real time, so that recordings play back the same.",
                        "1990-01-01 09:00:00");
      return schema;
    }();
    return kSchema;
  }

  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model", "NEC "); }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = Keyboard::bindings();
    bindings.merge(Sound::bindings());
    return bindings;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings{};
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override { return firmware_files(); }

  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Pc88Va>(params);
  }
};

} // namespace
} // namespace pc88va

const emu::CoreFactory& pc88va_factory() {
  static const pc88va::Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
