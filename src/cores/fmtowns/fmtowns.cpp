// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/fmtowns/fmtowns.h"

#include "cores/fmtowns/board.h"
#include "cores/fmtowns/firmware.h"
#include "cores/fmtowns/processor.h"
#include "devices/cpu/x86/x86_trace.h"
#include "devices/video/multisync_monitor/multisync_monitor.h"

#include <algorithm>
#include <memory>
#include <string>

namespace vitrine::cores {
namespace fmtowns {
using namespace emu;

namespace {

// Fujitsu's FMT-DP displays take the CRTC's three standard line rates (15.7, 24.4 and 31.5 kHz).
devices::MonitorScan monitor_scan() {
  devices::MonitorScan scan;
  scan.line[0] = {1'500'000, 3'250'000};
  scan.field = {4'500, 7'500};
  scan.relock_ms = 200;
  return scan;
}

std::size_t ram_bytes(const Model& model, const std::string& setting) {
  const int megabytes = setting == "standard" ? model.megabytes : std::stoi(setting);
  return static_cast<std::size_t>(std::clamp(megabytes, 1, model.most_megabytes)) << 20;
}

Board::Options board_options(const SettingsValues& settings) {
  Board::Options options;
  options.model = model_from(settings.get_string("model"));
  options.ram_bytes = ram_bytes(options.model, settings.get_string("ram"));
  options.compatible = settings.get_string("speed") == "compatible";
  const auto pad = [&](const char* key) {
    const Gamepads::Kind kind = Gamepads::kind_from(settings.get_string(key));
    return kind == Gamepads::Kind::Pad && options.model.marty ? Gamepads::Kind::MartyPad : kind;
  };
  options.port1 = pad("port1");
  options.port2 = pad("port2");
  options.clock_start = settings.get_string("clock_start");
  return options;
}

} // namespace

// The FM Towns: its board, its processor, and what the host sees of them. Sources are in docs/fmtowns.md.
class Machine final : public emu::Core,
                      public MemoryDomains,
                      public Debuggable,
                      public Disassembler,
                      public Tracer,
                      public ExecHooks,
                      public SaveRam {
public:
  explicit Machine(const CoreCreateParams& params)
      : board_(board_options(params.sync_settings),
               load_roms(model_from(params.sync_settings.get_string("model")), params), controller_),
        processor_(make_processor(board_)) {
    board_.attach(*processor_);
    board_.power_on();
    processor_->power_on();
    ram_domain_.rebind(board_.ram());
    video_domain_.rebind(board_.video().memory());
    sprite_domain_.rebind(board_.video().sprite_memory());
    wave_domain_.rebind(board_.wave_memory());
    cmos_domain_.rebind(board_.cmos());
    rom_domain_.rebind(board_.roms().system);
  }

  FrameResult run_frame(const InputFrame& input, RunFlags) override {
    if (input.pressed(power_)) {
      board_.power_on();
      processor_->power_on();
    } else if (input.pressed(reset_)) {
      board_.reset();
      processor_->reset();
    }
    const std::int64_t start = board_.now();
    const std::uint64_t start_cycles = processor_->cycles();
    board_.begin_frame(input);
    processor_->run(hooks_);
    const Video& video = board_.video();
    const std::int64_t rate = video.line_rate();
    monitor_.frame(rate, rate * 2 / std::max(video.half_lines(), 1), (board_.now() - start) / 2);
    audio_ = board_.end_frame();
    ++counters_.frame;
    counters_.is_lag = !board_.take_polled();
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, processor_->cycles() - start_cycles};
  }

  const ControllerDefinition& controller() const override { return controller_; }
  VideoView video() const override {
    static const std::vector<std::uint32_t> kBlack(static_cast<std::size_t>(Video::kWidth) * Video::kHeight, 0xFF000000);
    // The console converts every mode for a television itself.
    const bool shows = board_.model().marty || monitor_.showing();
    return {shows ? board_.video().pixels() : kBlack.data(), Video::kWidth, Video::kHeight, Video::kWidth,
            Video::kWidth, Video::kVirtualHeight, 1};
  }
  AudioView audio() const override { return audio_; }
  Rational refresh_rate() const override {
    const Video& video = board_.video();
    return {static_cast<std::uint64_t>(video.line_rate()) * 2,
            static_cast<std::uint64_t>(std::max(video.half_lines(), 1)) * 100};
  }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues&) override {}

  void sync_state(StateArchive& archive) override {
    archive.section("FMTowns", 1, [&] {
      archive.sync("frame", counters_.frame);
      archive.sync("lag", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      board_.sync_state(archive);
      processor_->sync_state(archive);
      monitor_.sync_state(archive);
    });
  }

  // ---- the CMOS RAM ----

  std::string save_ram_name() const override { return "FMTowns-cmos"; }
  std::vector<std::uint8_t> save_ram() const override {
    const auto cmos = const_cast<Board&>(board_).cmos();
    return {cmos.begin(), cmos.end()};
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    const auto cmos = board_.cmos();
    std::ranges::fill(cmos, std::uint8_t{0}); // the ROM sets up an empty one
    if (data.size() == cmos.size()) {
      std::ranges::copy(data, cmos.begin());
    }
  }

  // ---- debugging ----

  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }
  std::string cpu_name() const override { return processor_->name(); }
  std::string pc_register() const override { return "EIP"; }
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

private:
  void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::OnScreenKeyboard:
      return board_.model().marty ? nullptr : static_cast<OnScreenKeyboard*>(&board_.keyboard());
    case ServiceId::MediaBay: return static_cast<MediaBay*>(&board_.disks());
    case ServiceId::DriveActivity: return static_cast<DriveActivity*>(&board_.disks());
    case ServiceId::DiskInfo: return static_cast<DiskInfo*>(&board_.disks());
    case ServiceId::DriveLight: return static_cast<DriveLight*>(&board_.disks());
    case ServiceId::SaveRam: return static_cast<SaveRam*>(this);
    case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
    case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
    case ServiceId::Tracer: return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
    default: return nullptr;
    }
  }

  // Physical addresses.
  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(Board& board) : board_(board) {}
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return std::uint64_t{1} << 32; }
    int word_size() const override { return 4; }
    std::uint8_t peek(std::uint64_t address) const override { return board_.peek(static_cast<std::uint32_t>(address)); }
    void poke(std::uint64_t address, std::uint8_t value) override {
      board_.poke(static_cast<std::uint32_t>(address), value);
    }

  private:
    Board& board_;
  };

  ControllerDefinition controller_{"Fujitsu FM Towns"};
  Board board_;
  std::unique_ptr<ProcessorUnit> processor_;
  std::size_t reset_ = controller_.add_button("Reset", "Power");
  std::size_t power_ = controller_.add_button("Power", "Power");
  FrameCounters counters_{};
  devices::MultisyncTimebase monitor_{monitor_scan()};
  AudioView audio_{};
  ProcessorHooks hooks_;

  BusDomain bus_{board_};
  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain video_domain_{"VRAM", {}};
  ByteSpanDomain sprite_domain_{"Sprite RAM", {}};
  ByteSpanDomain wave_domain_{"Wave RAM", {}};
  ByteSpanDomain cmos_domain_{"CMOS RAM", {}};
  ByteSpanDomain rom_domain_{"System ROM", {}, false};
  std::array<MemoryDomain*, 7> domains_{&bus_,         &ram_domain_,  &video_domain_, &sprite_domain_,
                                        &wave_domain_, &cmos_domain_, &rom_domain_};
};

class Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "fmtowns",
        "FM Towns",
        "Fujitsu FM Towns",
        "Fujitsu FM Towns",
        "Vitrine contributors",
        "Fujitsu's CD-ROM multimedia computers: the first FM Towns, the FM Towns II UX and HR, and the Marty console.",
        "Fujitsu",
        1989};
    return kInfo;
  }
  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Intel 80386DX, 16 MHz", "Fujitsu CRTC with two layers, sprites", "Yamaha YM3438, Ricoh RF5C68", "2M",
         "CD-ROM, 3.5-inch disk, SCSI hard disk"},
        {"ux", "Intel 80386SX, 16 MHz", "", "", "", ""},
        {"marty", "Intel 80386SX, 16 MHz", "", "", "", "CD-ROM, 3.5-inch disk"},
        {"hr", "Intel 80486SX, 20 MHz", "", "", "4M", ""},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSchema = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "Choose the computer.", "towns",
                      {{"towns", "FM Towns model 1 and 2"},
                       {"ux", "FM Towns II UX"},
                       {"marty", "FM Towns Marty"},
                       {"hr", "FM Towns II HR"}});
      schema.add_enum("ram", "Memory",
                      "As sold is 2 MB, and 4 MB for the HR. The first models take 6 MB at most, the UX 10 MB, the Marty "
                      "4 MB and the HR 28 MB.",
                      "standard",
                      {{"standard", "As sold"},
                       {"1", "1 MB"},
                       {"2", "2 MB"},
                       {"4", "4 MB"},
                       {"6", "6 MB"},
                       {"8", "8 MB"},
                       {"10", "10 MB"},
                       {"16", "16 MB"},
                       {"28", "28 MB"}});
      schema.add_enum("speed", "Speed",
                      "The later models can run as slowly as the first ones, for programs that were timed on them.", "fast",
                      {{"fast", "Fast"}, {"compatible", "Compatible"}})
          .for_models({"ux", "marty", "hr"});
      const std::vector<SettingOption> kPads{
          {"pad", "Pad"}, {"six_button", "Six-button pad"}, {"mouse", "Mouse"}, {"none", "Nothing"}};
      schema.add_enum("port1", "Pad port 1", "What is plugged into the first port.", "pad", kPads);
      schema.add_enum("port2", "Pad port 2", "What is plugged into the second port.", "mouse", kPads);
      schema.add_string("clock_start", "Clock start",
                        "The date and time when the power comes on (YYYY-MM-DD HH:MM:SS).", "1993-01-01 09:00:00");
      return schema;
    }();
    return kSchema;
  }
  std::vector<MachinePreset> presets() const override { return model_presets(sync_schema(), "model", "Fujitsu "); }
  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = Keyboard::bindings();
    bindings.merge(Gamepads::bindings());
    return bindings;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings;
    return kSettings;
  }
  std::span<const FirmwareRequirement> firmware() const override { return firmware_files(); }
  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(params);
  }
};
} // namespace fmtowns

const emu::CoreFactory& fmtowns_factory() {
  static const fmtowns::Factory kFactory;
  return kFactory;
}
} // namespace vitrine::cores
