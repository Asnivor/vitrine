// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/pc98/pc98.h"

#include "cores/pc98/board.h"
#include "cores/pc98/processors.h"
#include "devices/cpu/x86/x86_trace.h"
#include "devices/video/multisync_monitor/multisync_monitor.h"
#include "emu/midi_module.h"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace vitrine::cores {
namespace pc98 {
namespace {

using namespace emu;

constexpr std::uint32_t kConventional = 0xA0000;

Machine machine_from(const SettingsValues& settings) {
  const std::string& model = settings.get_string("model");
  Machine machine{};
  machine.address_mask = 0xFFFFF;
  if (model == "ux") {
    machine.model = "ux";
    machine.three_half_inch = true;
    machine.egc = true;
    machine.has_itf = true;
    if (settings.get_string("processor") == "v30") {
      machine.processor = Processor::V30;
      machine.cpu_ticks = 160;
      machine.family = ClockFamily::k8MHz;
    } else {
      machine.processor = Processor::I80286;
      machine.cpu_ticks = 130;
      machine.family = ClockFamily::k5MHz;
      machine.address_mask = 0xFFFFFF;
    }
    return machine;
  }
  if (model == "as" || model == "ce2") {
    const bool as = model == "as";
    machine.model = as ? "as" : "ce2";
    machine.processor = Processor::I80486;
    machine.cpu_ticks = as ? 39 : 52;
    machine.family = ClockFamily::k5MHz;
    machine.address_mask = 0xFFFFFFFF;
    machine.egc = true;
    machine.has_itf = true;
    machine.keyboard_commands = true;
    machine.three_mode = true;
    machine.three_half_inch = true;
    machine.hard_disks = HardDiskBus::Ide;
    machine.soft_switches = !as;
    machine.hidden_switches = as;
    machine.rom_overlay = true;
    machine.scan_31khz = true;
    machine.pegc = true;
    machine.cd = !as;
    machine.coprocessor = as;
    return machine;
  }
  if (model == "us" || model == "fs" || model == "bx2") {
    machine.egc = true;
    machine.has_itf = true;
    machine.keyboard_commands = true;
    machine.three_mode = true;
    machine.three_half_inch = true;
    machine.soft_switches = true;
    if (model == "bx2") {
      machine.model = "bx2";
      machine.processor = Processor::I80486;
      machine.cpu_ticks = 52;
      machine.family = ClockFamily::k5MHz;
      machine.address_mask = 0xFFFFFFFF;
      machine.hard_disks = HardDiskBus::Ide;
      machine.rom_overlay = true;
      machine.scan_31khz = true;
      return machine;
    }
    machine.model = model == "us" ? "us" : "fs";
    machine.processor = Processor::I80386Sx;
    machine.cpu_ticks = model == "us" ? 80 : 65;
    machine.family = model == "us" ? ClockFamily::k8MHz : ClockFamily::k5MHz;
    machine.address_mask = 0xFFFFFF;
    machine.hard_disks = model == "us" ? HardDiskBus::Ide : HardDiskBus::Sasi;
    return machine;
  }
  machine.model = "vm";
  machine.processor = Processor::V30;
  const bool slow = settings.get_string("speed") == "8";
  machine.cpu_ticks = slow ? 160 : 130;
  machine.family = slow ? ClockFamily::k8MHz : ClockFamily::k5MHz;
  return machine;
}

SoundKind sound_from(std::string_view name) {
  return name == "26k"          ? SoundKind::k26K
         : name == "86"         ? SoundKind::k86
         : name == "speakboard" ? SoundKind::SpeakBoard
                                : SoundKind::None;
}

std::string checked_date(const std::string& text) {
  constexpr std::string_view kPattern = "0000-00-00 00:00:00";
  const bool good = text.size() == kPattern.size() && std::ranges::equal(text, kPattern, [](char c, char pattern) {
                      return pattern == '0' ? c >= '0' && c <= '9' : c == pattern;
                    });
  if (!good) {
    throw std::runtime_error("The PC-98's clock start is not a date and time (YYYY-MM-DD HH:MM:SS): " + text);
  }
  return text;
}

Board::Options board_options(const SettingsValues& settings) {
  Board::Options options;
  options.machine = machine_from(settings);
  options.ram_bytes = kConventional;
  if (options.machine.address_mask != 0xFFFFF) {
    const int megabytes =
        std::stoi(settings.get_string(options.machine.rom_overlay ? "extended_ram_486" : "extended_ram"));
    options.ram_bytes += static_cast<std::uint32_t>(megabytes) << 20;
  }
  // The PC-9821s have the -86 built in.
  options.sound = options.machine.pegc ? SoundKind::k86 : sound_from(settings.get_string("sound"));
  options.midi = settings.get_bool("midi");
  options.scan = settings.get_string("monitor") == "15" ? Video::Scan::k15kHz : Video::Scan::k24kHz;
  options.gdc_5mhz = settings.get_string("gdc_clock") == "5";
  options.eight_colours = settings.get_string("colours") == "8";
  options.rom_basic = settings.get_bool("rom_basic");
  options.clock_start = checked_date(settings.get_string("clock_start"));
  return options;
}

devices::MonitorScan monitor_scan() {
  // NEC's own take the text screen's 24.83 kHz and a television's 15.73 kHz.
  devices::MonitorScan scan;
  scan.line[0] = {1'500'000, 1'650'000};
  scan.line[1] = {2'400'000, 3'250'000};
  scan.line_bands = 2;
  scan.field = {4'500, 7'500};
  scan.relock_ms = 200;
  return scan;
}

// The PC-98: a board, a processor and a monitor. Sources are in docs/pc98.md.
class Pc98 final : public emu::Core,
                   public MemoryDomains,
                   public Debuggable,
                   public Disassembler,
                   public Tracer,
                   public ExecHooks,
                   public SaveRam,
                   public MidiOut {
public:
  explicit Pc98(const CoreCreateParams& params)
      : options_(board_options(params.sync_settings)),
        board_(options_, load_roms(options_.machine, options_.sound, params), controller_),
        processor_(make_processor(board_)) {
    midi_sent_.reserve(kMidiRoom);
    reset_ = controller_.add_button("Reset", "Power");
    power_ = controller_.add_button("Power", "Power");
    board_.attach(*processor_);
    set_default_switches();
    put_settings(params.settings);
    board_.power_on();
    processor_->power_on();
  }

  // ---- Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags) override {
    const std::uint64_t start_cycles = processor_->cycles();
    const std::int64_t start = board_.now();
    if (input.pressed(power_)) {
      board_.power_on();
      processor_->power_on();
    } else if (input.pressed(reset_)) {
      board_.reset();
      processor_->reset();
    }
    board_.begin_frame(input);
    processor_->run(hooks_);

    const Video& video = board_.video();
    // A tick is less than a nanosecond.
    monitor_.frame(video.line_rate(), video.line_rate() / video.lines_per_field(),
                   (board_.now() - start) * 1000 / kMicrosecond);
    audio_.samples = board_.end_frame();
    take_midi();
    const bool polled = board_.take_polled();
    ++counters_.frame;
    counters_.is_lag = !polled;
    if (!polled) {
      ++counters_.lag_count;
    }
    return {!polled, processor_->cycles() - start_cycles};
  }

  const ControllerDefinition& controller() const override { return controller_; }
  VideoView video() const override {
    static const std::vector<std::uint32_t> kBlack(static_cast<std::size_t>(Video::kWidth) * Video::kMaxHeight,
                                                   0xFF000000);
    const Video& video = board_.video();
    const int height = video.height();
    // The monitor's picture is four by three whatever its lines.
    return {monitor_.showing() ? video.pixels() : kBlack.data(),
            Video::kWidth,
            height,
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
  void put_settings(const SettingsValues& settings) override {
    board_.video().fill_gaps(settings.get_bool("fill_lines"));
    record_midi_ = settings.get_bool("record_midi");
  }

  void sync_state(StateArchive& archive) override {
    archive.section("PC98", 1, [&] {
      archive.sync("frame", counters_.frame);
      archive.sync("lag", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      processor_->sync_state(archive);
      board_.sync_state(archive);
      if (archive.is_reading()) {
        processor_->refresh_pages(); // the memory map is only now the state's
      }
      monitor_.sync_state(archive);
    });
  }

  // ---- debugging ----
  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }
  std::string cpu_name() const override { return processor_->name(); }
  std::string pc_register() const override { return "PC"; }
  std::uint64_t total_cycles() const override { return processor_->cycles(); }
  std::vector<RegisterValue> registers() const override { return processor_->registers(); }
  bool set_register(std::string_view name, std::uint64_t value) override {
    return processor_->set_register(name, value);
  }
  Disassembly disassemble(std::uint64_t address) const override {
    return processor_->disassemble(static_cast<std::uint32_t>(address));
  }
  std::string trace_header() const override { return devices::kX86TraceHeader; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override { hooks_.trace = std::move(sink); }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override { hooks_.exec = std::move(hook); }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    hooks_.step = std::move(hook);
    return true;
  }

  // ---- the memory switches ----
  std::string save_ram_name() const override { return "PC98-switches"; }
  std::vector<std::uint8_t> save_ram() const override {
    const auto switches = board_.video().text_memory().last(kSwitchBytes);
    std::vector<std::uint8_t> saved(switches.begin(), switches.end());
    if (options_.machine.soft_switches) {
      const auto soft = board_.soft_switches();
      saved.insert(saved.end(), soft.begin(), soft.end());
    }
    return saved;
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    const std::size_t soft = options_.machine.soft_switches ? board_.soft_switches().size() : 0;
    if (data.size() == kSwitchBytes + soft) {
      std::ranges::copy(data.first(kSwitchBytes), board_.video().text_memory().last(kSwitchBytes).begin());
      std::ranges::copy(data.subspan(kSwitchBytes), board_.soft_switches().begin());
      board_.fill_battery_memory();
    }
  }

  // ---- the MIDI interface ----
  std::span<const Byte> midi_sent() const override { return midi_sent_; }
  bool record_midi() const override { return record_midi_; }

private:
  static constexpr std::size_t kSwitchBytes = 32;
  static constexpr std::size_t kMidiRoom = 4096;

  void take_midi() {
    midi_sent_.clear();
    for (const auto& sent : board_.midi().sent()) {
      if (midi_sent_.size() < kMidiRoom) {
        midi_sent_.push_back({static_cast<std::uint64_t>(sent.clock / kMillisecond * 1000 +
                                                         sent.clock % kMillisecond * 1000 / kMillisecond),
                              sent.value});
      }
    }
    board_.midi().sent().clear();
  }

  // What NEC sends the machine out with: 640 KB, starting from the floppy disks, 80 columns.
  void set_default_switches() {
    static constexpr std::array<std::uint8_t, 8> kDefaults{0x48, 0x05, 0x04, 0x00, 0x01, 0x00, 0x00, 0x00};
    const auto switches = board_.video().text_memory().last(kSwitchBytes);
    for (std::size_t i = 0; i < kDefaults.size(); ++i) {
      switches[i * 4] = 0xE1;
      switches[i * 4 + 2] = kDefaults[i];
    }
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
    case ServiceId::SaveRam:
      return static_cast<SaveRam*>(this);
    case ServiceId::MidiOut:
      return options_.midi ? static_cast<MidiOut*>(this) : nullptr;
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
    std::uint64_t size() const override { return std::uint64_t{board_.machine().address_mask} + 1; }
    int word_size() const override { return 2; }
    std::uint8_t peek(std::uint64_t address) const override { return board_.peek(static_cast<std::uint32_t>(address)); }
    void poke(std::uint64_t address, std::uint8_t value) override {
      board_.poke(static_cast<std::uint32_t>(address), value);
    }

  private:
    Board& board_;
  };

  Board::Options options_;
  ControllerDefinition controller_{"NEC PC-98"};
  Board board_;
  std::unique_ptr<ProcessorUnit> processor_;
  ProcessorHooks hooks_;
  devices::MultisyncTimebase monitor_{monitor_scan()};
  std::size_t reset_ = 0;
  std::size_t power_ = 0;
  FrameCounters counters_{};
  AudioView audio_{};
  std::vector<Byte> midi_sent_;
  bool record_midi_ = false;

  BusDomain bus_{board_};
  ByteSpanDomain ram_domain_{"RAM", board_.ram()};
  ByteSpanDomain text_domain_{"Text VRAM", board_.video().text_memory()};
  std::array<MemoryDomain*, 3> domains_{&bus_, &ram_domain_, &text_domain_};
};

class Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "pc98",
        "NEC PC-98",
        "NEC PC-98",
        "NEC PC-98",
        "Vitrine contributors",
        "NEC's PC-9801s and PC-9821s, from the V30 to the 80486, with FM sound, hard disks, CDs and Japanese text.",
        "NEC",
        1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "NEC V30, 10 MHz", "Two NEC uPD7220s, GRCG, 16 of 4096 colours", "Yamaha YM2203 or YM2608 board, beeper",
         "640K", "5.25-inch 1.2 MB disk"},
        {"ux", "Intel 80286, 10 MHz, and NEC V30, 8 MHz", "Two NEC uPD7220s, EGC, 16 of 4096 colours", "", "640K",
         "3.5-inch 1.2 MB disk"},
        {"us", "Intel 80386SX, 16 MHz", "Two NEC uPD7220s, EGC, 16 of 4096 colours", "", "640K",
         "3.5-inch 1.44 MB disk, IDE hard disk"},
        {"fs", "Intel 80386SX, 20 MHz", "Two NEC uPD7220s, EGC, 16 of 4096 colours", "", "640K",
         "3.5-inch 1.44 MB disk, SASI hard disk"},
        {"bx2", "Intel 80486SX, 25 MHz", "Two NEC uPD7220s, EGC, 16 of 4096 colours", "", "7.6M",
         "3.5-inch 1.44 MB disk, IDE hard disk"},
        {"as", "Intel 80486DX, 33 MHz", "Two NEC uPD7220s, EGC, PEGC, 256 of 16.7 million colours",
         "Yamaha YM2608, 16-bit PCM, beeper", "7.6M", "3.5-inch 1.44 MB disk, IDE hard disk"},
        {"ce2", "Intel 80486SX, 25 MHz", "Two NEC uPD7220s, EGC, PEGC, 256 of 16.7 million colours",
         "Yamaha YM2608, 16-bit PCM, beeper", "7.6M", "3.5-inch 1.44 MB disk, IDE hard disk, CD-ROM"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSchema = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "Choose the computer.", "vm",
                      {{"vm", "PC-9801VM"},
                       {"ux", "PC-9801UX"},
                       {"us", "PC-9801US"},
                       {"fs", "PC-9801FS"},
                       {"bx2", "PC-9801BX2"},
                       {"as", "PC-9821As"},
                       {"ce2", "PC-9821Ce2"}});
      schema
          .add_enum("speed", "Speed", "The VM's clock switch. Games made for the first machines expect 8 MHz or less.",
                    "10", {{"10", "10 MHz"}, {"8", "8 MHz"}})
          .for_models({"vm"});
      schema
          .add_enum("processor", "Processor",
                    "Which of the UX's two processors runs: a switch on the machine. The V30 is for older software.",
                    "286", {{"286", "80286, 10 MHz"}, {"v30", "V30, 8 MHz"}})
          .for_models({"ux"});
      schema
          .add_enum("extended_ram", "Extended memory",
                    "Memory above the first 640 KB, for the 80286 and later processors.", "1",
                    {{"0", "None"}, {"1", "1 MB"}, {"2", "2 MB"}, {"4", "4 MB"}, {"8", "8 MB"}})
          .for_models({"ux", "us", "fs"});
      schema
          .add_enum("extended_ram_486", "Extended memory",
                    "Memory above the first 640 KB. The picture's memory can be put at 15 MB, so 14 MB is the most.",
                    "7", {{"3", "3 MB"}, {"7", "7 MB"}, {"14", "14 MB"}})
          .for_models({"bx2", "as", "ce2"});
      schema
          .add_enum("sound", "Sound board",
                    "The PC-9801-26K has FM and three square waves; the -86 adds stereo, drums and sampled sound; the "
                    "Speak Board plays samples from its own memory.",
                    "26k",
                    {{"26k", "PC-9801-26K (YM2203)"},
                     {"86", "PC-9801-86 (YM2608)"},
                     {"speakboard", "Speak Board (YM2608)"},
                     {"none", "None"}})
          .for_models({"vm", "ux", "us", "fs", "bx2"});
      schema.add_bool("midi", "MIDI interface",
                      "Roland's MPU-PC98, for games with music for an MT-32 or a Sound Canvas. Vitrine plays it on "
                      "the MIDI sound module chosen under Sound, and can keep it as a MIDI file.",
                      false);
      schema.add_enum("monitor", "Monitor",
                      "The 24.8 kHz monitor shows 400 lines; the 15.7 kHz one, or a television, shows 200.", "24",
                      {{"24", "24.8 kHz, 400 lines"}, {"15", "15.7 kHz, 200 lines"}});
      schema.add_enum(
          "gdc_clock", "Graphics clock",
          "DIP switch 2-8, the graphics chip's clock at switch-on. Most games ask for 2.5 MHz; a few need 5.", "2.5",
          {{"2.5", "2.5 MHz"}, {"5", "5 MHz"}});
      schema.add_enum(
          "colours", "Graphics colours",
          "DIP switch 1-8. A few of the first games go wrong unless the computer says that it has 8 colours.", "16",
          {{"16", "16 of 4096"}, {"8", "8"}});
      schema
          .add_bool(
              "rom_basic", "ROM BASIC",
              "Go to BASIC when no disk is found, instead of asking for one: a choice of the machine's own set-up "
              "menu, off when it was new. Hold HELP at switch-on for that menu.",
              false)
          .for_models({"bx2", "as", "ce2"});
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
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_bool(
          "fill_lines", "Fill the gaps of 200-line pictures",
          "On the 24.8 kHz monitor a 200-line picture has a dark line under each of its own. This draws the "
          "line above there instead.",
          false);
      emu::add_midi_module_settings(schema);
      schema.add_bool("record_midi", "Record MIDI out",
                      "Keep what the MIDI interface sends as a MIDI file, in userdata/midi.", false);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override { return firmware_files(); }

  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Pc98>(params);
  }
};

} // namespace
} // namespace pc98

const emu::CoreFactory& pc98_factory() {
  static const pc98::Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
