// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/at_machine.h"

#include "cores/ibmpc/at_board.h"
#include "cores/ibmpc/tandy286_board.h"
#include "devices/cpu/i80286/i80286.h"
#include "devices/cpu/i80386/i80386.h"
#include "devices/cpu/x86/x86_trace.h"

#include <algorithm>
#include <array>
#include <functional>
#include <string>
#include <utility>

namespace vitrine::cores::ibmpc {
namespace {

using namespace emu;

constexpr std::int64_t kShortestFrame = kTicksPerSecond / 125;
constexpr std::int64_t kLongestFrame = kTicksPerSecond / 20;

struct ProcessorSpeed {
  std::string_view name;
  std::int64_t ticks;
  int waits; // of the board's memory, for each cycle
};
// By the settings' names. A later board's cache or interleaved memory keeps up with its processor.
constexpr std::array<ProcessorSpeed, 9> kSpeeds{{{"286-6", 4200, 1},
                                                 {"286-8", 3150, 1},
                                                 {"286-10", 2520, 1},
                                                 {"286-12", 2100, 1},
                                                 {"386sx-16", 1575, 1},
                                                 {"386dx-25", 1008, 0},
                                                 {"386dx-33", 756, 0},
                                                 {"486-25", 1008, 0},
                                                 {"486-33", 756, 0}}};

AtVideo video_from(std::string_view name) {
  return name == "cga"                 ? AtVideo::kCga
         : name == "cga-composite-new" ? AtVideo::kCgaComposite
         : name == "mda"               ? AtVideo::kMda
         : name == "hercules"          ? AtVideo::kHercules
         : name == "vga"               ? AtVideo::kVga
         : name == "et4000"            ? AtVideo::kEt4000
                                       : AtVideo::kEga;
}

std::string processor_name(const SettingsValues& settings) {
  switch (model_from(settings.get_string("model"))) {
  case Model::kAt5170:
    return settings.get_string("bios_5170") == "1985-11" ? "286-8" : "286-6"; // which each BIOS was sold with
  case Model::kAt286:
    return settings.get_string("processor_286");
  case Model::kAt386:
    return settings.get_string("processor_386");
  default:
    return settings.get_string("processor_486");
  }
}

AtConfig at_config(const SettingsValues& settings) {
  AtConfig config;
  config.model = model_from(settings.get_string("model"));
  const std::string processor = processor_name(settings);
  const auto speed = std::ranges::find(kSpeeds, processor, &ProcessorSpeed::name);
  config.processor_ticks = speed->ticks;
  config.memory_waits = speed->waits;
  const int kilobytes = std::stoi(settings.get_string(config.model == Model::kAt5170  ? "ram_5170"
                                                      : config.model == Model::kAt486 ? "ram_486"
                                                                                      : "ram_at"));
  config.base_bytes = static_cast<std::uint32_t>(std::min(kilobytes, 640)) << 10;
  // A clone puts the megabyte's upper 384 KB above it, or loses them.
  config.extended_bytes = kilobytes > 1024 ? static_cast<std::uint32_t>(kilobytes - 1024) << 10 : 0;
  config.video = video_from(settings.get_string(at_video_setting(config.model)));
  const bool later = config.model == Model::kAt386 || config.model == Model::kAt486;
  config.drives = {Disks::drive_type(settings.get_string(later ? "drive_a_386" : "drive_a_at")),
                   Disks::drive_type(settings.get_string("drive_b_at"))};
  config.hard_disks = std::stoi(settings.get_string("hard_disks_at"));
  config.ide = config.model != Model::kAt5170;
  config.cdrom = config.ide && settings.get_bool("cdrom");
  config.sound = SoundCards::config(settings, config.ide);
  config.coprocessor = config.model == Model::kAt486 || settings.get_string("coprocessor_at") == "fitted";
  config.mouse = settings.get_string("serial") == "mouse";
  config.award = config.model == Model::kAt486 && settings.get_string("bios_at486") == "award";
  config.ps2_mouse = config.award && !config.mouse;
  config.joysticks = std::stoi(settings.get_string("joysticks"));
  config.clock_year = std::stoi(settings.get_string("clock_year"));
  return config;
}

// What the machines built around those boards differ in.
struct AtTraits {
  using Board = AtBoard;
  using Config = AtConfig;
  static Config config(const SettingsValues& settings) { return at_config(settings); }
  static constexpr const char* kController = "IBM PC AT";
  static constexpr bool kTandy = false;
};
// A Tandy's programs can change the processor's speed, its display is in the memory, and its coprocessor's errors are
// NMIs.
struct TandyTraits {
  using Board = Tandy286Board;
  using Config = BoardConfig;
  static Config config(const SettingsValues& settings) { return board_config(settings); }
  static constexpr const char* kController = "Tandy 1000";
  static constexpr bool kTandy = true;
};

// The processor's side of the board: instructions one after another up to the board's next event.
template <template <class> class Cpu, class Traits = AtTraits>
class AtMachine final : public emu::Core,
                        public MemoryDomains,
                        public Debuggable,
                        public Disassembler,
                        public Tracer,
                        public ExecHooks {
public:
  explicit AtMachine(const CoreCreateParams& params)
      : config_(Traits::config(params.sync_settings)), board_(config_, load_roms(config_.model, params), controller_),
        reset_(controller_.add_button("Reset", "Power")), power_(controller_.add_button("Power", "Power")) {
    ram_domain_.rebind(board_.ram());
    video_domain_.rebind(board_.video_memory());
    put_settings(params.settings);
  }

  // ---- the processor's bus ----

  devices::X86Page page(std::uint32_t address) {
    const std::uint8_t* read = board_.read_page(address);
    std::uint8_t* write = ram_access_ ? nullptr : board_.write_page(address);
    if (ram_access_) {
      read = nullptr;
    }
    return {read, write, static_cast<std::uint8_t>(board_.memory_waits())};
  }
  std::uint8_t read8(std::uint32_t address) {
    const std::int64_t time = access(address, 1);
    if (ram_access_ && address < kConventionalEnd) [[unlikely]] {
      ram_access_(address, false);
    }
    return board_.read_memory(address, time);
  }
  std::uint16_t read16(std::uint32_t address) {
    second_cycle(address);
    const auto low = read8(address);
    return static_cast<std::uint16_t>(low | read8(address + 1) << 8);
  }
  std::uint32_t read32(std::uint32_t address) {
    const std::uint32_t low = read16(address);
    return low | static_cast<std::uint32_t>(read16(address + 2)) << 16;
  }
  void write8(std::uint32_t address, std::uint8_t value) {
    const std::int64_t time = access(address, 1);
    if (ram_access_ && address < kConventionalEnd) [[unlikely]] {
      ram_access_(address, true);
    }
    board_.write_memory(address, value, time);
  }
  void write16(std::uint32_t address, std::uint16_t value) {
    second_cycle(address);
    write8(address, static_cast<std::uint8_t>(value));
    write8(address + 1, static_cast<std::uint8_t>(value >> 8));
  }
  void write32(std::uint32_t address, std::uint32_t value) {
    write16(address, static_cast<std::uint16_t>(value));
    write16(address + 2, static_cast<std::uint16_t>(value >> 16));
  }
  std::uint8_t in8(std::uint16_t port) {
    cpu_.stall(board_.slot_waits(false));
    const std::uint8_t value = board_.read_port(port, now());
    after_access();
    return value;
  }
  std::uint16_t in16(std::uint16_t port) {
    if (board_.wide_port(port)) {
      cpu_.stall(board_.slot_waits(true));
      const std::uint16_t value = board_.read_wide_port(port, now());
      after_access();
      return value;
    }
    const auto low = in8(port);
    return static_cast<std::uint16_t>(low | in8(static_cast<std::uint16_t>(port + 1)) << 8);
  }
  std::uint32_t in32(std::uint16_t port) {
    const std::uint32_t low = in16(port);
    // The data register of a disk takes a long word in two goes at the same place.
    const auto next = static_cast<std::uint16_t>(board_.wide_port(port) ? port : port + 2);
    return low | static_cast<std::uint32_t>(in16(next)) << 16;
  }
  void out8(std::uint16_t port, std::uint8_t value) {
    if (port_write_) [[unlikely]] {
      port_write_(port, value);
    }
    cpu_.stall(board_.slot_waits(false));
    board_.write_port(port, value, now());
    after_access();
  }
  void out16(std::uint16_t port, std::uint16_t value) {
    if (board_.wide_port(port)) {
      cpu_.stall(board_.slot_waits(true));
      board_.write_wide_port(port, value, now());
      after_access();
      return;
    }
    out8(port, static_cast<std::uint8_t>(value));
    out8(static_cast<std::uint16_t>(port + 1), static_cast<std::uint8_t>(value >> 8));
  }
  void out32(std::uint16_t port, std::uint32_t value) {
    out16(port, static_cast<std::uint16_t>(value));
    out16(static_cast<std::uint16_t>(board_.wide_port(port) ? port : port + 2),
          static_cast<std::uint16_t>(value >> 16));
  }
  std::uint8_t interrupt_acknowledge() {
    const std::uint8_t vector = board_.acknowledge_interrupt();
    cpu_.set_intr(board_.interrupt());
    return vector;
  }
  void shutdown() { shut_down_ = reset_due_ = true; }
  devices::X87* coprocessor() { return board_.coprocessor(); }
  void processor_extension_error() {
    board_.coprocessor_error();
    after_access();
  }

  // ---- Core ----

  FrameResult run_frame(const InputFrame& input, RunFlags) override {
    if (input.pressed(power_) || input.pressed(reset_)) {
      board_.reset(now(), input.pressed(power_));
      cpu_.reset();
      cpu_.flush_pages();
    }
    board_.begin_frame();
    board_.update_input(input);
    const std::int64_t start = now();
    const std::uint64_t start_clock = cpu_.cycles();
    while (true) {
      const std::int64_t elapsed = now() - start;
      if ((board_.fields() != field_ && elapsed >= kShortestFrame) || elapsed >= kLongestFrame) {
        break;
      }
      run_to_event();
    }
    field_ = board_.fields();
    board_.end_frame(now());
    audio_.samples = board_.samples();
    const bool polled = board_.polled();
    ++counters_.frame;
    counters_.is_lag = !polled;
    if (!polled) {
      ++counters_.lag_count;
    }
    return {polled, cpu_.cycles() - start_clock};
  }

  const ControllerDefinition& controller() const override { return controller_; }
  VideoView video() const override { return board_.video(); }
  AudioView audio() const override { return audio_; }
  Rational refresh_rate() const override { return board_.refresh_rate(); }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues& settings) override {
    const std::string_view phosphor = settings.get_string("phosphor");
    board_.set_display(phosphor == "amber"   ? Mda::Phosphor::kAmber
                       : phosphor == "white" ? Mda::Phosphor::kWhite
                                             : Mda::Phosphor::kGreen,
                       settings.get_bool("text_color"));
    board_.sound_cards().set_record_midi(settings.get_bool("record_midi"));
  }

  void sync_state(StateArchive& archive) override {
    archive.section("IBMPC-AT", 1, [&] {
      cpu_.sync_state(archive);
      board_.sync_state(archive);
      archive.sync("frame", counters_.frame);
      archive.sync("lag", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      archive.sync("shut_down", shut_down_);
      archive.sync("field", field_);
      if constexpr (Traits::kTandy) {
        archive.sync("processor_ticks", processor_ticks_);
        archive.sync("speed_time", speed_time_);
        archive.sync("speed_clock", speed_clock_);
      }
    });
    if (archive.is_reading()) {
      (void)board_.take_map_change();
      cpu_.flush_pages();
    }
  }

  // ---- debugging ----

  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }
  std::string cpu_name() const override {
    return Processor::k486 ? "80486" : Processor::k286 ? "80286" : Processor::kBusBytes == 2 ? "80386SX" : "80386";
  }
  std::string pc_register() const override { return "PC"; }
  std::uint64_t total_cycles() const override { return cpu_.cycles(); }
  std::vector<RegisterValue> registers() const override { return devices::x86_registers(cpu_); }
  bool set_register(std::string_view name, std::uint64_t value) override {
    return devices::set_x86_register(cpu_, name, value);
  }
  Disassembly disassemble(std::uint64_t address) const override {
    const std::uint32_t base = cpu_.segment(Processor::kCs).base;
    const std::uint32_t offset = static_cast<std::uint32_t>(address) - base;
    const bool inside = offset <= cpu_.segment(Processor::kCs).limit;
    const std::uint32_t start = inside ? base : static_cast<std::uint32_t>(address) & ~0xFFFFU;
    const auto line = devices::disassemble_as_cpu(
        cpu_, inside ? offset : static_cast<std::uint32_t>(address) & 0xFFFF,
        [&](std::uint32_t at) { return peek_linear(start + at); }, kIsa);
    return {line.text, line.length};
  }
  std::string trace_header() const override { return devices::kX86TraceHeader; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override { trace_ = std::move(sink); }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override { exec_ = std::move(hook); }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_ = std::move(hook);
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_write_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_access_ = std::move(hook);
    cpu_.flush_pages();
    return true;
  }

private:
  using Processor = Cpu<AtMachine>;
  static constexpr devices::X86Isa kIsa = Processor::k486   ? devices::X86Isa::k80486
                                          : Processor::k286 ? devices::X86Isa::k80286
                                                            : devices::X86Isa::k80386;
  static constexpr std::uint32_t kConventionalEnd = 0xA0000;
  static constexpr std::uint32_t kVideoEnd = 0xC0000;

  [[nodiscard]] std::int64_t now() const {
    if constexpr (Traits::kTandy) {
      return speed_time_ + static_cast<std::int64_t>(cpu_.cycles() - speed_clock_) * processor_ticks_;
    } else {
      return static_cast<std::int64_t>(cpu_.cycles()) * config_.processor_ticks;
    }
  }
  // The clock by which a halted processor has reached `time`.
  [[nodiscard]] std::uint64_t clock_after(std::int64_t time) const {
    if constexpr (Traits::kTandy) {
      return speed_clock_ + static_cast<std::uint64_t>((time - speed_time_) / processor_ticks_) + 1;
    } else {
      return static_cast<std::uint64_t>(time / config_.processor_ticks) + 1;
    }
  }
  // A word that the bus takes in two halves, where the processor counts one cycle.
  void second_cycle(std::uint32_t address) {
    if constexpr (Traits::kTandy) {
      constexpr int kCycleClocks = 2;
      if (board_.narrow(address)) {
        cpu_.stall(kCycleClocks);
      }
    }
  }
  std::int64_t access(std::uint32_t address, int) {
    if constexpr (Traits::kTandy) {
      cpu_.stall(board_.slow_waits(address, now()));
    } else if (address >= kConventionalEnd && address < kVideoEnd) {
      cpu_.stall(board_.slot_waits(board_.wide_video()));
    }
    return now();
  }
  void after_access() {
    reset_due_ = true;
    if constexpr (Traits::kTandy) {
      if (const std::int64_t ticks = board_.processor_ticks(); ticks != processor_ticks_) {
        speed_time_ = now();
        speed_clock_ = cpu_.cycles();
        processor_ticks_ = ticks;
      }
      cpu_.stall(board_.take_stall());
      cpu_.set_nmi(board_.nmi());
    }
    if (board_.take_map_change()) {
      cpu_.flush_pages();
    }
    cpu_.set_intr(board_.interrupt());
  }

  void run_to_event() {
    const std::int64_t event = board_.next_event();
    if (exec_ || step_ || trace_) [[unlikely]] {
      while (now() < event) {
        const std::uint32_t linear = cpu_.segment(Processor::kCs).base + cpu_.ip();
        if (exec_) {
          exec_(linear);
        }
        if (step_) {
          step_({linear, cpu_.regs[Processor::kSp], false});
        }
        if (trace_) {
          trace_({devices::x86_trace_disassembly(cpu_, code_reader(), kIsa), devices::x86_trace_registers(cpu_)});
        }
        cpu_.step();
        check_reset();
      }
    } else {
      // A port access can bring the event forward.
      while (now() < board_.next_event()) {
        if (cpu_.halted() && !board_.interrupt()) {
          cpu_.skip_to(clock_after(event));
          break;
        }
        cpu_.step();
        if (reset_due_) [[unlikely]] {
          check_reset();
        }
      }
    }
    board_.run_events(now());
    if (const int clocks = board_.take_stall(); clocks > 0) {
      cpu_.stall(clocks);
    }
    check_reset();
    after_access();
  }

  // The keyboard controller resets the processor alone, for programs that want to leave protected mode; so does a
  // fault that it can't get out of.
  void check_reset() {
    reset_due_ = false;
    if (shut_down_ || board_.take_processor_reset()) {
      shut_down_ = false;
      cpu_.reset();
      cpu_.flush_pages();
    }
  }

  [[nodiscard]] std::uint8_t peek_linear(std::uint32_t linear) const {
    std::uint32_t physical = 0;
    // Only the accessed bits would change, which this leaves alone.
    auto& cpu = const_cast<Processor&>(cpu_);
    return cpu.peek_translate(linear, physical) ? board_.peek(physical) : std::uint8_t{0xFF};
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint32_t)> code_reader() const {
    return [this](std::uint32_t offset) { return peek_linear(cpu_.segment(Processor::kCs).base + offset); };
  }

  void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(&board_.keys());
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(&board_.disks());
    case ServiceId::DriveActivity:
      return static_cast<DriveActivity*>(&board_.disks());
    case ServiceId::DiskInfo:
      return static_cast<DiskInfo*>(&board_.disks());
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(&board_.disks());
    case ServiceId::Printer:
      return static_cast<Printer*>(&board_.printer());
    case ServiceId::MidiOut:
      return board_.sound_cards().has_midi() ? static_cast<MidiOut*>(&board_.sound_cards()) : nullptr;
    case ServiceId::SaveRam:
      if constexpr (Traits::kTandy) {
        return board_.keeps_settings() ? static_cast<SaveRam*>(&board_) : nullptr;
      } else {
        return static_cast<SaveRam*>(&board_);
      }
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

  // Linear addresses, as the disassembler has them: a program's own once it has turned paging on.
  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(AtMachine& machine) : machine_(machine) {}
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return Traits::Board::kAddressSpace; }
    std::uint8_t peek(std::uint64_t address) const override {
      return machine_.peek_linear(static_cast<std::uint32_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      std::uint32_t physical = 0;
      if (machine_.cpu_.peek_translate(static_cast<std::uint32_t>(address), physical)) {
        machine_.board_.poke(physical, value);
      }
    }

  private:
    AtMachine& machine_;
  };

  typename Traits::Config config_;
  ControllerDefinition controller_{Traits::kController};
  typename Traits::Board board_;
  std::size_t reset_;
  std::size_t power_;
  FrameCounters counters_{};
  bool shut_down_ = false;
  bool reset_due_ = false; // to be looked at after this instruction, which has used a port or shut the processor down
  std::uint32_t field_ = 0;
  // A Tandy's speed, and when it last changed.
  std::int64_t processor_ticks_ = kProcessor8;
  std::int64_t speed_time_ = 0;
  std::uint64_t speed_clock_ = 0;
  AudioView audio_{};
  std::function<void(std::uint64_t)> exec_;
  std::function<void(const Step&)> step_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_;
  std::function<void(std::uint64_t, bool)> ram_access_;
  std::function<void(const TraceLine&)> trace_;
  Processor cpu_{*this};

  BusDomain bus_{*this};
  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain video_domain_{"Video RAM", {}};
  std::array<MemoryDomain*, 3> domains_{&bus_, &ram_domain_, &video_domain_};
};

} // namespace

std::unique_ptr<emu::Core> make_at_machine(const CoreCreateParams& params) {
  if (is_tandy_286(model_from(params.sync_settings.get_string("model")))) {
    return std::make_unique<AtMachine<devices::I80286, TandyTraits>>(params);
  }
  const std::string processor = processor_name(params.sync_settings);
  if (processor.starts_with("286")) {
    return std::make_unique<AtMachine<devices::I80286>>(params);
  }
  if (processor.starts_with("386sx")) {
    return std::make_unique<AtMachine<devices::I80386Sx>>(params);
  }
  if (processor.starts_with("386")) {
    return std::make_unique<AtMachine<devices::I80386Dx>>(params);
  }
  return std::make_unique<AtMachine<devices::I80486>>(params);
}

} // namespace vitrine::cores::ibmpc
