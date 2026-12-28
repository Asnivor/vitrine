// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/ibmpc.h"

#include "cores/ibmpc/at_machine.h"
#include "cores/ibmpc/board.h"
#include "devices/cpu/i8086/i8086.h"
#include "devices/cpu/x86/x86_trace.h"
#include "emu/midi_module.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <string>

namespace vitrine::cores {
namespace ibmpc {
using namespace emu;
namespace x86 = devices::x86;

// The least and most a host frame lasts: a field, unless the display is set to something no monitor would show.
constexpr std::int64_t kShortestFrame = kTicksPerSecond / 125;
constexpr std::int64_t kLongestFrame = kTicksPerSecond / 20;

BoardConfig board_config(const SettingsValues& settings) {
  BoardConfig config;
  config.model = model_from(settings.get_string("model"));
  const bool pcjr = config.model == Model::kPcjr;
  const char* memory = pcjr                                   ? "ram_pcjr"
                       : config.model == Model::kTandy1000Sl2 ? "ram_1000sl"
                       : is_tandy_286(config.model)           ? "ram_1000tx"
                       : is_tandy(config.model)               ? "ram_tandy"
                       : is_amstrad(config.model)             ? "ram_amstrad"
                       : config.model == Model::kM24          ? "ram_m24"
                       : is_es(config.model)                  ? "ram_es"
                                                              : "ram";
  config.ram_bytes = static_cast<std::uint32_t>(std::stoi(settings.get_string(memory))) << 10;
  const bool own_video = pcjr || is_tandy(config.model);
  const std::string video = config.model == Model::kEs1840 ? settings.get_string("video_es")
                            : is_soviet(config.model)      ? std::string("cga")
                                                           : settings.get_string(own_video ? "video_jr" : "video");
  config.monochrome = video == "mda" || video == "hercules";
  config.hercules = video == "hercules";
  config.cga_output = video == "cga-composite"       ? Cga::Output::kComposite
                      : video == "cga-composite-new" ? Cga::Output::kCompositeNew
                                                     : Cga::Output::kRgb;
  const bool own_drive = is_tandy(config.model) && config.model != Model::kTandy1000Sx;
  config.drives = {own_drive ? Disks::DriveType::k720K : Disks::drive_type(settings.get_string("drive_a")),
                   pcjr ? Disks::DriveType::kNone : Disks::drive_type(settings.get_string("drive_b"))};
  const bool in_bios = is_soviet(config.model) && config.model != Model::kEs1840;
  const std::string& adapter = settings.get_string(in_bios ? "hard_disk_in_bios" : "hard_disk");
  config.fixed_disk = own_video || adapter == "none" ? FixedDiskAdapter::kNone
                      : in_bios                      ? FixedDiskAdapter::kInBios
                      : adapter == "ibm-1982"        ? FixedDiskAdapter::kIbm1982
                      : adapter == "ibm-1985"        ? FixedDiskAdapter::kIbm1985
                                                     : FixedDiskAdapter::kWesternDigital;
  config.coprocessor = is_tandy_286(config.model) ? settings.get_string("coprocessor_at") == "fitted"
                                                  : !pcjr && settings.get_string("coprocessor") == "8087";
  if (config.model == Model::kPc1640) {
    const std::string& display = settings.get_string("video_pc1640");
    config.iga_emulating = display == "cga" || display == "hercules";
    config.iga_monitor = display == "hercules" ? Iga::Monitor::kMonochrome
                         : display == "ecd"    ? Iga::Monitor::kEnhanced
                                               : Iga::Monitor::kColor;
  }
  config.start_from_rom = settings.get_string("start_1000") == "rom";
  config.mouse = !is_fast_8086(config.model) && settings.get_string("serial") == "mouse";
  if (is_amstrad(config.model)) {
    config.digital_joystick = settings.get_string("joystick_amstrad") == "keyboard";
    config.joysticks = settings.get_string("joystick_amstrad") == "card" ? 1 : 0;
  } else {
    config.joysticks = std::stoi(settings.get_string("joysticks"));
  }
  config.clock_year = std::stoi(settings.get_string("clock_year"));
  if (!pcjr && config.model != Model::kTandy1000Hx) { // which have slots
    config.sound = SoundCards::config(settings, false);
  }
  return config;
}

// A PC built on an 8088 or 8086, whose bus is followed clock by clock: the processor's side of the board, with the wait
// states and the DMA controller's turns on the bus.
template <template <class> class Cpu>
class Machine final : public emu::Core,
                      public MemoryDomains,
                      public Debuggable,
                      public Disassembler,
                      public Tracer,
                      public ExecHooks {
public:
  explicit Machine(const CoreCreateParams& params)
      : board_(board_config(params.sync_settings),
               load_roms(model_from(params.sync_settings.get_string("model")), params), controller_),
        reset_(controller_.add_button("Reset", "Power")), power_(controller_.add_button("Power", "Power")) {
    ram_domain_.rebind(board_.ram());
    video_domain_.rebind(board_.video_memory());
    cpu_.power_on();
    put_settings(params.settings);
  }

  // ---- the processor's bus ----

  void bus_start(x86::BusCycle kind, std::uint32_t address, bool word) {
    bus_clocks_ = 0;
    cycle_start_ = now_;
    waits_ = 0;
    if (kind == x86::BusCycle::kIoRead || kind == x86::BusCycle::kIoWrite) {
      waits_ = board_.port_wait(address, kind == x86::BusCycle::kIoWrite, word);
    } else if (kind != x86::BusCycle::kInterruptAcknowledge) {
      waits_ = board_.memory_wait(address, now_, word);
    }
  }
  bool ready() {
    if (dma_waits_ > 0) {
      return false;
    }
    if (waits_ > 0) {
      --waits_;
      return false;
    }
    return true;
  }
  std::uint16_t bus_read(x86::BusCycle kind, std::uint32_t address, bool word) {
    switch (kind) {
    case x86::BusCycle::kInterruptAcknowledge: {
      const std::uint8_t vector = board_.acknowledge_interrupt();
      update_lines();
      return vector;
    }
    case x86::BusCycle::kIoRead: {
      std::uint16_t value = board_.read_port(static_cast<std::uint16_t>(address), now_);
      if (word) {
        value |= static_cast<std::uint16_t>(board_.read_port(static_cast<std::uint16_t>(address + 1), now_) << 8);
      }
      update_lines();
      return value;
    }
    default: {
      if (ram_access_ && kind == x86::BusCycle::kMemoryRead && address < kConventionalEnd) [[unlikely]] {
        ram_access_(address, false);
      }
      const std::uint8_t* page = board_.read_page(address);
      if (page != nullptr) {
        const std::uint8_t* at = page + (address & kPageMask);
        return word ? static_cast<std::uint16_t>(at[0] | at[1] << 8) : at[0];
      }
      const std::uint8_t low = board_.read_memory(address, now_);
      return word ? static_cast<std::uint16_t>(low | board_.read_memory(address + 1, now_) << 8) : low;
    }
    }
  }
  void bus_write(x86::BusCycle kind, std::uint32_t address, std::uint16_t value, bool word) {
    if (kind == x86::BusCycle::kIoWrite) {
      if (port_write_) [[unlikely]] {
        port_write_(address, static_cast<std::uint8_t>(value));
      }
      board_.write_port(static_cast<std::uint16_t>(address), static_cast<std::uint8_t>(value), now_);
      if (word) {
        if (port_write_) [[unlikely]] {
          port_write_(address + 1, static_cast<std::uint8_t>(value >> 8));
        }
        board_.write_port(static_cast<std::uint16_t>(address + 1), static_cast<std::uint8_t>(value >> 8), now_);
      }
      update_lines();
      return;
    }
    if (ram_access_ && address < kConventionalEnd) [[unlikely]] {
      ram_access_(address, true);
    }
    if (std::uint8_t* page = board_.write_page(address); page != nullptr) {
      page[address & kPageMask] = static_cast<std::uint8_t>(value);
      if (word) {
        page[(address & kPageMask) + 1] = static_cast<std::uint8_t>(value >> 8);
      }
    } else {
      board_.write_memory(address, static_cast<std::uint8_t>(value), now_);
      if (word) {
        board_.write_memory(address + 1, static_cast<std::uint8_t>(value >> 8), now_);
      }
    }
  }
  void tick() {
    now_ += board_.processor_ticks();
    ++bus_clocks_;
    if (now_ >= board_.next_event()) {
      board_.run_events(now_);
      update_lines();
    }
    if (dma_waits_ > 0) {
      --dma_waits_;
    }
    if (interrupt_delay_ > 0 && --interrupt_delay_ == 0) {
      cpu_.set_intr(true);
    }
    if (board_.dma().active()) {
      if constexpr (kDmaClocks > 1) {
        dma_clock_ = !dma_clock_;
        if (dma_clock_) {
          return;
        }
      }
      clock_dma();
    }
  }
  void lock(bool active) { locked_ = active; }
  void escape(std::uint8_t opcode, std::uint8_t modrm, std::uint32_t address) {
    board_.escape(opcode, modrm, address, linear(cpu_.ip()), now_);
    update_lines();
  }

  // ---- Core ----

  FrameResult run_frame(const InputFrame& input, RunFlags) override {
    const bool restart = board_.take_reset();
    if (input.pressed(power_) || restart) {
      board_.clear_memory();
    }
    if (input.pressed(power_) || input.pressed(reset_) || restart) {
      board_.reset(now_);
      dma_waits_ = 0;
      cpu_.reset();
    }
    board_.begin_frame();
    board_.update_input(input);
    update_lines();
    const std::int64_t start = now_;
    const std::uint64_t start_clock = cpu_.cycles();
    while (true) {
      const std::int64_t elapsed = now_ - start;
      if ((board_.fields() != field_ && elapsed >= kShortestFrame) || elapsed >= kLongestFrame) {
        break;
      }
      if (exec_) {
        exec_(linear(cpu_.ip()));
      }
      if (step_) {
        step_({linear(cpu_.ip()), cpu_.regs[Processor::kSp], false});
      }
      if (trace_) {
        trace_({devices::x86_trace_disassembly(cpu_, code_reader(), kIsa), devices::x86_trace_registers(cpu_)});
      }
      cpu_.step();
      if (board_.reset_requested()) {
        board_.reset(now_);
        dma_waits_ = 0;
        cpu_.reset();
      }
    }
    field_ = board_.fields();
    board_.end_frame(now_);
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
    archive.section("IBMPC", 1, [&] {
      cpu_.sync_state(archive);
      board_.sync_state(archive);
      archive.sync("frame", counters_.frame);
      archive.sync("lag", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      archive.sync("now", now_);
      archive.sync("cycle_start", cycle_start_);
      archive.sync("bus_clocks", bus_clocks_);
      archive.sync("waits", waits_);
      archive.sync("dma_waits", dma_waits_);
      archive.sync("dma_clock", dma_clock_);
      archive.sync("interrupt_delay", interrupt_delay_);
      archive.sync("interrupt", interrupt_);
      archive.sync("holding", holding_);
      archive.sync("locked", locked_);
      archive.sync("field", field_);
    });
  }

  // ---- debugging ----

  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }
  std::string cpu_name() const override { return kWordBus ? "8086" : "8088"; }
  std::string pc_register() const override { return "PC"; }
  std::uint64_t total_cycles() const override { return cpu_.cycles(); }
  std::vector<RegisterValue> registers() const override { return devices::x86_registers(cpu_); }
  bool set_register(std::string_view name, std::uint64_t value) override {
    return devices::set_x86_register(cpu_, name, value);
  }
  Disassembly disassemble(std::uint64_t address) const override {
    // An address in the present code segment is shown with its offset there.
    const std::uint32_t base = linear(0);
    const auto offset = static_cast<std::uint32_t>(address) - base;
    const bool inside = offset < 0x10000;
    const std::uint32_t start = inside ? base : static_cast<std::uint32_t>(address) & 0xF0000;
    const auto line = devices::disassemble_as_cpu(
        cpu_, inside ? offset : static_cast<std::uint32_t>(address) & 0xFFFF,
        [&](std::uint32_t at) { return board_.peek(start + (at & 0xFFFF)); }, kIsa);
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
    return true;
  }

private:
  using Processor = Cpu<Machine>;
  static constexpr devices::X86Isa kIsa = devices::X86Isa::k8086;
  static constexpr std::uint32_t kConventionalEnd = 0xA0000;
  static constexpr std::uint32_t kPageMask = (1U << Board::kPageBits) - 1;
  static constexpr bool kWordBus = Processor::kQueueSize == 6;
  // The controller's clock is the processor's, or half an 8086's at 8 MHz.
  static constexpr int kDmaClocks = kWordBus ? 2 : 1;
  // From a request at the 8259 to the processor: up to 350 ns in the chip, then the processor's synchroniser.
  static constexpr int kInterruptDelay = 4;

  void update_lines() {
    if (!board_.interrupt()) {
      interrupt_delay_ = 0;
      cpu_.set_intr(false);
    } else if (!interrupt_) {
      interrupt_delay_ = kInterruptDelay;
    }
    interrupt_ = board_.interrupt();
    cpu_.set_nmi(board_.nmi());
    cpu_.set_busy(board_.coprocessor_busy());
  }

  // The controller has the bus while the processor isn't in the first two clocks of a cycle of its own; it isn't told,
  // but finds READY low.
  void clock_dma() {
    using State = devices::I8237A<>::State;
    devices::I8237A<>& dma = board_.dma();
    const State before = dma.state();
    if (before == State::kRequest && holding_ && waits_ >= 2) {
      return;
    }
    dma.set_hlda(holding_);
    dma.clock(board_);
    board_.after_dma_clock();
    if (before == State::k1 && dma.state() == State::k2) {
      dma_waits_ = board_.dma_waits();
    }
    if (!dma.hrq()) {
      holding_ = false;
    } else if (!holding_ && bus_clocks_ >= 2 && !locked_) {
      holding_ = true;
    }
  }

  [[nodiscard]] std::uint32_t linear(std::uint16_t offset) const {
    return ((static_cast<std::uint32_t>(cpu_.segments[Processor::kCs]) << 4) + offset) & (Board::kAddressSpace - 1);
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint32_t)> code_reader() const {
    return [this](std::uint32_t offset) { return board_.peek(linear(static_cast<std::uint16_t>(offset))); };
  }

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
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(board_.disks().cassette());
    case ServiceId::Printer:
      return static_cast<Printer*>(&board_);
    case ServiceId::MidiOut:
      return board_.sound_cards().has_midi() ? static_cast<MidiOut*>(&board_.sound_cards()) : nullptr;
    case ServiceId::SaveRam:
      return board_.keeps_settings() ? static_cast<SaveRam*>(&board_) : nullptr;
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
    std::uint64_t size() const override { return Board::kAddressSpace; }
    std::uint8_t peek(std::uint64_t address) const override { return board_.peek(static_cast<std::uint32_t>(address)); }
    void poke(std::uint64_t address, std::uint8_t value) override {
      board_.poke(static_cast<std::uint32_t>(address), value);
    }

  private:
    Board& board_;
  };

  ControllerDefinition controller_{"IBM PC"};
  Board board_;
  std::size_t reset_;
  std::size_t power_;
  FrameCounters counters_{};

  std::int64_t now_ = 0;
  std::int64_t cycle_start_ = 0;
  int bus_clocks_ = 0; // since the processor's cycle began
  int waits_ = 0;
  int dma_waits_ = 0;
  bool dma_clock_ = false;  // half way through one of a controller's at half speed
  int interrupt_delay_ = 0; // clocks until the processor sees the request
  bool interrupt_ = false;
  bool holding_ = false; // the DMA controller has been given the bus
  bool locked_ = false;
  std::uint32_t field_ = 0;
  AudioView audio_{};
  Processor cpu_{*this};

  BusDomain bus_{board_};
  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain video_domain_{"Video RAM", {}};
  std::array<MemoryDomain*, 3> domains_{&bus_, &ram_domain_, &video_domain_};
  std::function<void(std::uint64_t)> exec_;
  std::function<void(const Step&)> step_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_;
  std::function<void(std::uint64_t, bool)> ram_access_;
  std::function<void(const TraceLine&)> trace_;
};

class Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "ibmpc",
        "IBM PC",
        "IBM PC",
        "IBM PC",
        "Vitrine contributors",
        "The IBM Personal Computer, PC XT and PCjr, Tandy's 1000 SX, HX, TX, TL and SL/2, and "
        "Amstrad's PC1512 and PC1640, Olivetti's M24, Thomson's TO16, and the Soviet ES-1840, ES-1841, "
        "ES-1845 and Iskra 1030M and 1031.",
        "IBM",
        1981};
    return kInfo;
  }
  // The memory test takes a minute with 640K, and its count hardly changes the picture. BASIC looks the same with 64K.
  // The Tandy and the Amstrad then look for a diskette for a while before they ask for one.
  [[nodiscard]] emu::StartupHint startup_hint(const emu::SettingsValues& sync) const override {
    constexpr std::uint64_t kSelfTest = 800;
    constexpr std::uint64_t kDisketteAsked = 1900;
    constexpr std::uint64_t kSovietMemoryTest = 1500; // its count of the memory is all there is to see
    const Model model = model_from(sync.get_string("model"));
    // The AT has a slow test of its memory before it gives up on the disks; the others wait for a diskette.
    const bool asks = (is_tandy(model) && model != Model::kTandy1000Hx) || is_amstrad(model) || model == Model::kM24 ||
                      model == Model::kAt5170 || model == Model::kAt386;
    return {{{"ram", std::string("64")},
             {"ram_tandy", std::string("256")},
             {"ram_at", std::string("1024")},
             {"ram_486", std::string("4096")},
             {"ram_m24", std::string("256")},
             {"ram_es", std::string("512")}},
            is_es(model) ? kSovietMemoryTest
            : asks       ? kDisketteAsked
                         : kSelfTest};
  }
  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Intel 8088, 4.77 MHz", "IBM CGA, MDA or Hercules (Motorola 6845)", "Speaker", "640K",
         "5.25-inch disk, cassette"},
        {"5160", "", "", "", "", "5.25-inch disk, hard disk"},
        {"pcjr", "", "PCjr video gate array (Motorola 6845)", "Texas Instruments SN76496N, speaker", "128K",
         "5.25-inch disk, cartridge, cassette"},
        {"1000sx", "Intel 8088-2, 7.16 MHz", "Tandy video array (Motorola 6845)", "NCR 8496, speaker", "",
         "5.25-inch disk"},
        {"1000hx", "Intel 8088-2, 7.16 MHz", "Tandy video array (Motorola 6845)", "NCR 8496, speaker", "",
         "3.5-inch disk"},
        {"1000tx", "Intel 80286, 8 MHz", "Tandy video array (Motorola 6845)", "NCR 8496, speaker", "768K",
         "3.5-inch disk, 5.25-inch disk"},
        {"1000tl", "Intel 80286, 8 MHz", "Tandy video array (Motorola 6845)", "Tandy PSSJ (NCR 8496, DAC), speaker",
         "768K", "3.5-inch disk, 5.25-inch disk"},
        {"1000sl2", "Intel 8086, 8 MHz", "Tandy video array (Motorola 6845)", "Tandy PSSJ (NCR 8496, DAC), speaker", "",
         "3.5-inch disk, 5.25-inch disk"},
        {"pc1512", "Intel 8086, 8 MHz", "Amstrad 40041", "Speaker", "", "5.25-inch disk, hard disk"},
        {"pc1640", "Intel 8086, 8 MHz", "Paradise PEGA1A (EGA, CGA, Hercules)", "Speaker", "",
         "5.25-inch disk, hard disk"},
        {"m24", "Intel 8086, 8 MHz", "HD6845 (CGA, 640x400)", "Speaker", "", "5.25-inch disk, hard disk"},
        {"es1840", "K1810VM86 (8086), 4.77 MHz", "ES-1840.0002 (Motorola 6845 kind), text", "Speaker", "",
         "5.25-inch disk"},
        {"es1841", "K1810VM86 (8086), 4.77 MHz", "ES-1841.0002 (CGA)", "Speaker", "", "5.25-inch disk, hard disk"},
        {"es1845", "K1810VM86 (8086), 4.77 MHz", "CGA (Motorola 6845 kind)", "Speaker", "",
         "5.25-inch disk, hard disk"},
        {"iskra1030", "K1810VM86 (8086), 4.77 MHz", "CGA (Motorola 6845 kind)", "Speaker", "",
         "5.25-inch disk, hard disk"},
        {"iskra1031", "K1810VM86 (8086), 4.77 MHz", "CGA (Motorola 6845 kind)", "Speaker", "",
         "5.25-inch disk, hard disk"},
        {"to16", "Intel 8088, 4.77 MHz", "CGA (Motorola 6845)", "Speaker", "", "5.25-inch disk, hard disk"},
        {"5170", "Intel 80286, 6 MHz", "IBM EGA", "Speaker", "3 MB", "5.25-inch HD disk, hard disk"},
        {"at286", "Intel 80286, 12 MHz", "IBM VGA", "Sound Blaster 16 (Yamaha YMF262), speaker", "16 MB",
         "5.25-inch HD disk, 3.5-inch HD disk, hard disk, CD-ROM"},
        {"at386", "Intel 80386, 33 MHz", "IBM VGA or Tseng ET4000", "Sound Blaster 16 (Yamaha YMF262), speaker",
         "16 MB", "5.25-inch HD disk, 3.5-inch HD disk, hard disk, CD-ROM"},
        {"at486", "Intel 80486, 33 MHz", "IBM VGA or Tseng ET4000", "Sound Blaster 16 (Yamaha YMF262), speaker",
         "16 MB", "5.25-inch HD disk, 3.5-inch HD disk, hard disk, CD-ROM"},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSchema = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "Choose the computer.", "5150",
                      {{"5150", "IBM Personal Computer (5150)"},
                       {"5160", "IBM PC XT (5160)"},
                       {"pcjr", "IBM PCjr (4860)"},
                       {"1000sx", "Tandy 1000 SX"},
                       {"1000hx", "Tandy 1000 HX"},
                       {"1000tx", "Tandy 1000 TX"},
                       {"1000tl", "Tandy 1000 TL"},
                       {"1000sl2", "Tandy 1000 SL/2"},
                       {"pc1512", "Amstrad PC1512"},
                       {"pc1640", "Amstrad PC1640"},
                       {"m24", "Olivetti M24 (AT&T 6300)"},
                       {"es1840", "ES-1840"},
                       {"es1841", "ES-1841"},
                       {"es1845", "ES-1845"},
                       {"iskra1030", "Iskra 1030M"},
                       {"iskra1031", "Iskra 1031"},
                       {"to16", "Thomson TO16"},
                       {"5170", "IBM PC AT (5170)"},
                       {"at286", "286 clone"},
                       {"at386", "386 clone"},
                       {"at486", "486 clone"}});
      schema
          .add_enum("bios_5150", "BIOS", "The first two only know 544 KB of memory and no hard disk.", "1982",
                    {{"1982", "27 October 1982"},
                     {"1981-10", "19 October 1981"},
                     {"1981-04", "24 April 1981"},
                     {"landmark", "Supersoft/Landmark diagnostics"}})
          .for_models({"5150"});
      schema
          .add_enum(
              "bios_5160", "BIOS", "The later one knows 3.5-inch drives.", "1986",
              {{"1986", "9 May 1986"}, {"1982", "8 November 1982"}, {"landmark", "Supersoft/Landmark diagnostics"}})
          .for_models({"5160"});
      schema
          .add_enum("bios_m24", "BIOS", "Olivetti's, or that of the same machine as AT&T sold it.", "1.43",
                    {{"1.43", "Olivetti 1.43"}, {"att-1.1", "AT&T PC 6300, 1.1"}})
          .for_models({"m24"});
      schema
          .add_enum("bios_es1840", "BIOS", "The first one only knows the monochrome display.", "4",
                    {{"4", "Version 4"}, {"1", "Version 1"}})
          .for_models({"es1840"});
      schema
          .add_enum("bios_es1841", "BIOS", "The maker's own.", "2",
                    {{"3", "Version 3"}, {"2", "Version 2"}, {"1", "Version 1"}})
          .for_models({"es1841"});
      schema.add_enum("bios_iskra1031", "BIOS", "The maker's own.", "2", {{"2", "Version 2"}, {"1", "Version 1"}})
          .for_models({"iskra1031"});
      schema
          .add_enum("video_es", "Display", "Both have their characters in memory, so that a program can load others.",
                    "mda", {{"mda", "Monochrome adapter (ES-1840.0002)"}, {"cga", "Colour adapter (ES-1841.0002)"}})
          .for_models({"es1840"});
      schema
          .add_enum("bios_pc1512", "BIOS", "Amstrad's own.", "1987",
                    {{"1987", "1987, version 2"}, {"1986", "1986, version 1"}})
          .for_models({"pc1512"});
      schema
          .add_enum("bios_pc1640", "BIOS", "Amstrad's own, by the week it was made.", "8809",
                    {{"88xx", "1988, version 3.1"}, {"8809", "Week 9 of 1988"}, {"8738", "Week 38 of 1987"}})
          .for_models({"pc1640"});
      schema
          .add_enum("bios_at486", "BIOS", "The later one has a mouse on the keyboard controller, as a PS/2 has.", "ami",
                    {{"ami", "AMI, 7 July 1991"}, {"award", "Award 4.50G, with a PS/2 mouse"}})
          .for_models({"at486"});
      schema
          .add_enum("bios_5170", "BIOS", "Those of 1985 know 3.5-inch drives of 720 KB and larger hard disks.", "1985",
                    {{"1984", "10 January 1984, 6 MHz"},
                     {"1985", "10 June 1985, 6 MHz"},
                     {"1985-11", "15 November 1985, 8 MHz"},
                     {"landmark", "Supersoft/Landmark diagnostics, 6 MHz"}})
          .for_models({"5170"});
      schema
          .add_enum("processor_286", "Processor", "And how fast it runs.", "286-12",
                    {{"286-10", "80286, 10 MHz"}, {"286-12", "80286, 12 MHz"}})
          .for_models({"at286"});
      schema
          .add_enum("processor_386", "Processor", "And how fast it runs. The SX has a bus half as wide.", "386dx-33",
                    {{"386sx-16", "80386SX, 16 MHz"}, {"386dx-25", "80386DX, 25 MHz"}, {"386dx-33", "80386DX, 33 MHz"}})
          .for_models({"at386"});
      schema
          .add_enum("processor_486", "Processor", "And how fast it runs.", "486-33",
                    {{"486-25", "80486DX, 25 MHz"}, {"486-33", "80486DX, 33 MHz"}})
          .for_models({"at486"});
      schema
          .add_enum("ram_5170", "Memory", "The system board's, and cards'.", "512",
                    {{"512", "512 KB"},
                     {"640", "640 KB"},
                     {"1536", "640 KB and 512 KB extended"},
                     {"3072", "640 KB and 2 MB extended"}})
          .for_models({"5170"});
      schema
          .add_enum("ram_at", "Memory", "", "4096",
                    {{"1024", "1 MB"}, {"2048", "2 MB"}, {"4096", "4 MB"}, {"8192", "8 MB"}, {"16384", "16 MB"}})
          .for_models({"at286", "at386"});
      schema.add_enum("ram_486", "Memory", "", "8192", {{"4096", "4 MB"}, {"8192", "8 MB"}, {"16384", "16 MB"}})
          .for_models({"at486"});
      schema
          .add_enum("ram", "Memory", "The system board's and the cards' together.", "640",
                    {{"64", "64 KB"}, {"128", "128 KB"}, {"256", "256 KB"}, {"512", "512 KB"}, {"640", "640 KB"}})
          .for_models({"iskra1030", "iskra1031", "to16", "5150", "5160"});
      schema
          .add_enum(
              "ram_pcjr", "Memory",
              "With 64 KB the 80-column and best colour modes don't work. What is beyond 128 KB is in the expansion "
              "units on its side, and DOS needs a driver to use it.",
              "128", {{"64", "64 KB"}, {"128", "128 KB"}, {"256", "256 KB"}, {"512", "512 KB"}, {"640", "640 KB"}})
          .for_models({"pcjr"});
      schema
          .add_enum("ram_tandy", "Memory", "The display uses the top 16 or 32 KB of it.", "640",
                    {{"256", "256 KB"}, {"384", "384 KB"}, {"640", "640 KB"}})
          .for_models({"1000sx", "1000hx"});
      schema
          .add_enum("ram_1000tx", "Memory", "With 768 KB the display's 128 KB are apart from the programs' 640 KB.",
                    "640", {{"640", "640 KB"}, {"768", "768 KB"}})
          .for_models({"1000tx", "1000tl"});
      schema
          .add_enum("ram_1000sl", "Memory", "The display uses the top 16 to 64 KB of it.", "640",
                    {{"512", "512 KB"}, {"640", "640 KB"}})
          .for_models({"1000sl2"});
      schema
          .add_enum("start_1000", "Starts from",
                    "With a diskette in the drive. Without one, the MS-DOS and DeskMate in the ROM.", "disk",
                    {{"disk", "The diskette"}, {"rom", "DeskMate in the ROM"}})
          .for_models({"1000tl", "1000sl2"});
      schema
          .add_enum("ram_m24", "Memory", "What fits on the system board.", "640",
                    {{"128", "128 KB"}, {"256", "256 KB"}, {"512", "512 KB"}, {"640", "640 KB"}})
          .for_models({"m24"});
      schema.add_enum("ram_es", "Memory", "On boards in the slots.", "640", {{"512", "512 KB"}, {"640", "640 KB"}})
          .for_models({"es1840", "es1841", "es1845"});
      schema
          .add_enum("ram_amstrad", "Memory", "The last 128 KB were an upgrade.", "640",
                    {{"512", "512 KB"}, {"640", "640 KB"}})
          .for_models({"pc1512", "pc1640"});
      schema
          .add_enum("video", "Display",
                    "The display adapter and how its monitor is connected. Many games made for a television or "
                    "composite monitor get their colours from it.",
                    "cga",
                    {{"cga", "Color/Graphics Adapter, RGB monitor"},
                     {"cga-composite", "Color/Graphics Adapter, composite monitor"},
                     {"cga-composite-new", "Color/Graphics Adapter, later revision, composite monitor"},
                     {"mda", "Monochrome Display Adapter"},
                     {"hercules", "Hercules Graphics Card"}})
          .for_models({"to16", "5150", "5160"});
      schema
          .add_enum("video_pc1640", "Display",
                    "The monitor, and what the switches on the back make of the internal adapter.", "ecd",
                    {{"ecd", "Enhanced colour monitor (PC-ECD), EGA"},
                     {"cd", "Colour monitor (PC-CD), EGA"},
                     {"cga", "Colour monitor (PC-CD), CGA"},
                     {"hercules", "Monochrome monitor (PC-MD), Hercules"}})
          .for_models({"pc1640"});
      schema
          .add_enum("video_5170", "Display", "The display adapter, with the monitor that goes with it.", "ega",
                    {{"ega", "Enhanced Graphics Adapter"},
                     {"vga", "PS/2 Display Adapter (VGA)"},
                     {"cga", "Color/Graphics Adapter, RGB monitor"},
                     {"cga-composite-new", "Color/Graphics Adapter, composite monitor"},
                     {"mda", "Monochrome Display Adapter"},
                     {"hercules", "Hercules Graphics Card"}})
          .for_models({"5170"});
      schema
          .add_enum("video_at", "Display", "The display adapter, with the monitor that goes with it.", "vga",
                    {{"ega", "Enhanced Graphics Adapter"},
                     {"vga", "PS/2 Display Adapter (VGA)"},
                     {"et4000", "Tseng ET4000AX, 1 MB"}})
          .for_models({"at286", "at386", "at486"});
      schema
          .add_enum("video_jr", "Display", "How the monitor is connected.", "cga",
                    {{"cga", "RGB monitor"}, {"cga-composite-new", "Composite monitor or television"}})
          .for_models({"pcjr", "1000sx", "1000hx", "1000tx", "1000tl", "1000sl2"});
      schema
          .add_enum("drive_a", "Drive A", "The first diskette drive.", "360",
                    {{"360", "5.25-inch, 360 KB"}, {"720", "3.5-inch, 720 KB"}})
          .for_models({"es1840", "es1841", "es1845", "iskra1030", "iskra1031", "to16", "5150", "5160", "pcjr", "1000sx",
                       "pc1512", "pc1640", "m24"});
      schema
          .add_enum("drive_b", "Drive B", "The second diskette drive.", "360",
                    {{"360", "5.25-inch, 360 KB"}, {"720", "3.5-inch, 720 KB"}, {"none", "None"}})
          .for_models({"es1840", "es1841", "es1845", "iskra1030", "iskra1031", "to16", "5150", "5160", "1000sx",
                       "1000hx", "1000tx", "1000tl", "1000sl2", "pc1512", "pc1640", "m24"});
      schema
          .add_enum("drive_a_at", "Drive A", "The first diskette drive.", "1200",
                    {{"1200", "5.25-inch, 1.2 MB"},
                     {"1440", "3.5-inch, 1.44 MB"},
                     {"360", "5.25-inch, 360 KB"},
                     {"720", "3.5-inch, 720 KB"}})
          .for_models({"5170", "at286"});
      schema
          .add_enum("drive_a_386", "Drive A", "The first diskette drive.", "1440",
                    {{"1440", "3.5-inch, 1.44 MB"},
                     {"1200", "5.25-inch, 1.2 MB"},
                     {"720", "3.5-inch, 720 KB"},
                     {"360", "5.25-inch, 360 KB"}})
          .for_models({"at386", "at486"});
      schema
          .add_enum("drive_b_at", "Drive B", "The second diskette drive.", "none",
                    {{"none", "None"},
                     {"360", "5.25-inch, 360 KB"},
                     {"720", "3.5-inch, 720 KB"},
                     {"1200", "5.25-inch, 1.2 MB"},
                     {"1440", "3.5-inch, 1.44 MB"}})
          .for_models({"5170", "at286", "at386", "at486"});
      schema
          .add_enum("hard_disks_at", "Hard disks",
                    "How many the machine has room for. A disk put in is set up at the next start.", "1",
                    {{"0", "None"}, {"1", "One"}, {"2", "Two"}})
          .for_models({"5170", "at286", "at386", "at486"});
      schema
          .add_enum("hard_disk", "Hard disk", "The adapter in the machine, with one drive on it.", "none",
                    {{"none", "None"},
                     {"ibm-1982", "IBM Fixed Disk Adapter, 1982"},
                     {"ibm-1985", "IBM Fixed Disk Adapter, 1985"},
                     {"wd1002", "Western Digital WD1002A-WX1"}})
          .for_models({"es1840", "to16", "5150", "5160", "pc1512", "pc1640", "m24"});
      schema
          .add_enum("hard_disk_in_bios", "Hard disk",
                    "The maker's adapter with one drive on it. Its program is in the BIOS.", "none",
                    {{"none", "None"}, {"fitted", "The maker's adapter"}})
          .for_models({"es1841", "es1845", "iskra1030", "iskra1031"});
      schema.add_bool("cdrom", "CD-ROM drive", "An IDE drive on a cable of its own. DOS needs its driver.", true)
          .for_models({"at286", "at386", "at486"});
      schema
          .add_enum("sound", "Sound card", "Beside the machine's own speaker.", "none",
                    {{"none", "None"},
                     {"adlib", "AdLib"},
                     {"game-blaster", "Creative Game Blaster"},
                     {"sb-1.5", "Sound Blaster 1.5"},
                     {"sb-2.0", "Sound Blaster 2.0"}})
          .for_models({"es1840", "es1841", "es1845", "iskra1030", "iskra1031", "to16", "5150", "5160", "1000sx",
                       "1000tx", "1000tl", "1000sl2", "pc1512", "pc1640", "m24", "5170"});
      schema
          .add_enum("sound_at", "Sound card",
                    "Beside the machine's own speaker. The Sound Blasters are at 220h with DMA channel 1 (and 5), on "
                    "interrupt 7, or 5 for the 16.",
                    "sb-16",
                    {{"none", "None"},
                     {"adlib", "AdLib"},
                     {"sb-2.0", "Sound Blaster 2.0"},
                     {"sb-pro", "Sound Blaster Pro 2"},
                     {"sb-16", "Sound Blaster 16"}})
          .for_models({"at286", "at386", "at486"});
      schema
          .add_enum("printer_port", "Printer port", "What is plugged into it.", "printer",
                    {{"printer", "A printer"}, {"covox", "Covox Speech Thing"}, {"disney", "Disney Sound Source"}})
          .for_models({"es1840", "es1841", "es1845", "iskra1030", "iskra1031", "to16", "5150", "5160", "1000sx",
                       "1000tx", "1000tl", "1000sl2", "pc1512", "pc1640", "m24", "5170", "at286", "at386", "at486"});
      schema
          .add_bool(
              "ultrasound", "Gravis UltraSound",
              "With 1 MB, at 240h beside the sound card. A program chooses its interrupt and its DMA channel: SET "
              "ULTRASND=240,3,3,11,12.",
              false)
          .for_models({"at286", "at386", "at486"});
      schema.add_bool("mpu401", "MIDI interface", "Roland's MPU-401 at 330h, with the MIDI sound module on it.", false)
          .for_models({"es1840", "es1841", "es1845", "iskra1030", "iskra1031", "to16", "5150", "5160", "1000sx",
                       "1000tx", "1000tl", "1000sl2", "pc1512", "pc1640", "m24", "5170", "at286", "at386", "at486"});
      schema
          .add_enum("coprocessor", "Maths coprocessor", "The empty socket beside the processor.", "none",
                    {{"none", "None"}, {"8087", "Intel 8087"}})
          .for_models({"es1840", "es1841", "es1845", "iskra1030", "iskra1031", "to16", "5150", "5160", "1000sx",
                       "1000sl2", "pc1512", "pc1640", "m24"});
      schema
          .add_enum("coprocessor_at", "Maths coprocessor", "The empty socket beside the processor. A 486 has its own.",
                    "none", {{"none", "None"}, {"fitted", "Intel 80287 or 80387"}})
          .for_models({"1000tx", "1000tl", "5170", "at286", "at386"});
      schema
          .add_enum("serial", "Serial port", "What is plugged into COM1.", "none",
                    {{"none", "Nothing"}, {"mouse", "Microsoft mouse"}})
          .for_models({"es1840", "es1841", "es1845", "iskra1030", "iskra1031", "to16", "5150", "5160", "pcjr", "1000sx",
                       "1000hx", "1000tx", "1000tl", "1000sl2", "5170", "at286", "at386", "at486"});
      schema
          .add_enum("joysticks", "Joysticks", "How many are plugged into the game port.", "1",
                    {{"0", "None"}, {"1", "One"}, {"2", "Two"}})
          .for_models({"es1840", "es1841", "es1845", "iskra1030", "iskra1031", "to16", "5150", "5160", "pcjr", "1000sx",
                       "1000hx", "1000tx", "1000tl", "1000sl2", "m24", "5170", "at286", "at386", "at486"});
      schema
          .add_enum(
              "joystick_amstrad", "Joystick",
              "Amstrad's own plugs into the keyboard, and most programs see its movements as the arrow keys. Games "
              "that ask for a PC's joystick need the card.",
              "keyboard", {{"none", "None"}, {"keyboard", "Amstrad joystick"}, {"card", "PC joystick on a game card"}})
          .for_models({"pc1512", "pc1640"});
      schema
          .add_enum("clock_year", "Clock starts in", "The year that the clock has when the machine is first turned on.",
                    "1987",
                    {{"1980", "1980"},
                     {"1987", "1987"},
                     {"1989", "1989"},
                     {"1991", "1991"},
                     {"1993", "1993"},
                     {"1995", "1995"}})
          .for_models({"pc1512", "pc1640", "m24", "5170", "at286", "at386", "at486"});
      return schema;
    }();
    return kSchema;
  }
  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model", ""); }
  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = Keyboard::bindings();
    bindings.merge(GamePort::bindings());
    bindings["Mouse Left"] = "Mouse Left";
    bindings["Mouse Right"] = "Mouse Right";
    bindings["Mouse Middle"] = "Mouse Middle";
    return bindings;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSchema = [] {
      SettingsSchema schema;
      schema.add_enum("phosphor", "Monochrome phosphor", "What colour the monochrome display glows.", "green",
                      {{"green", "Green"}, {"amber", "Amber"}, {"white", "White"}});
      schema.add_bool("text_color", "Composite colour in 80 columns",
                      "The CGA's colour burst is badly placed in its 80-column modes. Some composite displays find it "
                      "all the same; others show grey unless the program sets a border colour. Off: grey.",
                      true);
      emu::add_midi_module_settings(schema);
      schema.add_bool("record_midi", "Record MIDI out",
                      "With a MIDI interface: what a program sends is kept as a MIDI file in userdata/midi.", true);
      return schema;
    }();
    return kSchema;
  }
  std::span<const FirmwareRequirement> firmware() const override { return firmware_files(); }
  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    const Model model = model_from(params.sync_settings.get_string("model"));
    if (is_at(model) || is_tandy_286(model)) {
      return make_at_machine(params);
    }
    if (has_narrow_slots(model) || model == Model::kTandy1000Sl2) {
      return std::make_unique<Machine<devices::I8086>>(params);
    }
    return std::make_unique<Machine<devices::I8088>>(params);
  }
};

} // namespace ibmpc

const emu::CoreFactory& ibmpc_factory() {
  static const ibmpc::Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
