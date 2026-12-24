// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/riscpc/riscpc.h"

#include "cores/riscpc/board.h"
#include "devices/video/multisync_monitor/multisync_monitor.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <utility>

namespace vitrine::cores {
namespace riscpc {
namespace {

using namespace emu;

// The system ROMs, each two chips of 16 bits: the first has the low half of each word.
struct RomSet {
  std::string_view id;
  std::string_view label;
  std::uint32_t size; // of a chip
  std::array<const char*, 2> files;
  std::array<const char*, 2> hashes;
  std::array<const char*, 2> joined; // hashes of the same ROM cut in two halves instead, one after the other
};

constexpr RomSet kRomSets[] = {
    {"350",
     "RISC OS 3.50",
     0x100000,
     {"0277,521-01.bin", "0277,522-01.bin"},
     {"d419cae91ad4e040861cf749f60d6f747eabe9ff", "0d204cbe433ab2a7a0962288f34c4f6829ad1dd5"},
     {"1b31d7a6e924bef0e0056c3a00a3fed95e55b175", "f8c6e2a1deb4fda48aac2e9fa21b9e01955331cf"}},
    {"360",
     "RISC OS 3.60",
     0x200000,
     {"1203,101-01.bin", "1203,102-01.bin"},
     {"7217f942cdac55033b9a8eec4a89faa2dd63cd68", "428403ed31682041f1e3d114ea02a688d24b7d94"},
     {}},
    {"370",
     "RISC OS 3.70",
     0x200000,
     {"1203,191-01.bin", "1203,192-01.bin"},
     {"9abc9ddb183a7747d5c6da528538626885987998", "9a86597c54466eb3b76188274f577a5e6f56c155"},
     {}},
    {"371",
     "RISC OS 3.71",
     0x200000,
     {"1203,261-01.bin", "1203,262-01.bin"},
     {"ffccb52fa8e165d3f64545caae1c349c604386e9", "c340f29aeda3557ebd34419fcb28559fc9b620f8"},
     {}},
    {"402",
     "RISC OS 4.02",
     0x200000,
     {"riscos402_1.bin", "riscos402_2.bin"},
     {"d290e29a4de7be9eb36cbafbb2dc99b1c4ce7f72", "67f999c1ccf5419e0a142b7e07f809e13dfed425"},
     {}},
    {"439",
     "RISC OS 4.39",
     0x200000,
     {"riscos439_1.bin", "riscos439_2.bin"},
     {"a81fb7f1a8117f85e82764675445092d769aa9af", "b73b73c87824045130840a19ce16fa12e388c039"},
     {}},
};

constexpr std::size_t kSmallestChip = 2048; // two make the smallest page there is
constexpr std::string_view kOwn = "own"; // the settings' word for what the model came with

const RomSet& find_rom(std::string_view id) {
  const auto* found = std::ranges::find(kRomSets, id, &RomSet::id);
  return found != std::end(kRomSets) ? *found : kRomSets[0];
}

std::string firmware_id(const RomSet& set, int chip) { return std::format("riscpc.{}.{}", set.id, chip); }

int megabytes(const SettingsValues& settings, std::string_view key, int own) {
  const std::string value = settings.get_string(key);
  if (value == kOwn) {
    return own;
  }
  int number = 0;
  std::from_chars(value.data(), value.data() + value.size(), number);
  return number;
}

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, const Model& model) {
  const std::string wanted = params.sync_settings.get_string("rom");
  const RomSet& set = find_rom(wanted == kOwn ? model.rom : std::string_view(wanted));
  if (set.id < model.oldest_rom) {
    throw std::runtime_error(
        std::format("The {} needs {} or later.", model.label, find_rom(model.oldest_rom).label));
  }
  std::array<std::vector<std::uint8_t>, 2> chips;
  for (std::size_t i = 0; i < chips.size(); ++i) {
    auto bytes = params.firmware ? params.firmware(firmware_id(set, static_cast<int>(i))) : std::nullopt;
    // A smaller chip shows again and again in its socket: our own test ROM (tests/roms/riscpc) is one.
    const bool fits = bytes && bytes->size() >= kSmallestChip && bytes->size() <= set.size &&
                      std::has_single_bit(bytes->size()) && (i == 0 || bytes->size() == chips[0].size());
    if (!fits) {
      throw std::runtime_error(std::format("The {} needs the ROM {}, of {}.", model.label, set.files[i], set.label));
    }
    chips[i] = std::move(*bytes);
  }
  // The first instruction, LDR PC, [PC, #n], is all in the first file of a ROM that was cut into halves.
  if (chips[0][2] == 0x9F && chips[0][3] == 0xE5) {
    chips[0].insert(chips[0].end(), chips[1].begin(), chips[1].end());
    return std::move(chips[0]);
  }
  std::vector<std::uint8_t> rom(2 * chips[0].size());
  for (std::size_t i = 0; i < chips[0].size(); i += 2) {
    rom[2 * i] = chips[0][i];
    rom[2 * i + 1] = chips[0][i + 1];
    rom[2 * i + 2] = chips[1][i];
    rom[2 * i + 3] = chips[1][i + 1];
  }
  return rom;
}

std::unique_ptr<Board> make_board(const CoreCreateParams& params, ControllerDefinition& controller) {
  const Model& model = find_model(params.sync_settings.get_string("model"));
  const int video_ram = model.risc_pc() ? megabytes(params.sync_settings, "vram", model.video_ram) : 0;
  return std::make_unique<Board>(model, load_rom(params, model), megabytes(params.sync_settings, "ram", model.ram),
                                 video_ram, params.sync_settings.get_bool("cdrom"), controller);
}

// The Risc PC and the A7000: the board, as a core.
class Machine final : public Core,
                      public MemoryDomains,
                      public Debuggable,
                      public Disassembler,
                      public Tracer,
                      public ExecHooks,
                      public SaveRam {
public:
  explicit Machine(const CoreCreateParams& params) : board_(make_board(params, controller_)) {
    domains_.push_back(&bus_);
    domains_.push_back(&ram_domain_);
    if (!board_->video_ram().empty()) {
      domains_.push_back(&video_ram_domain_);
    }
    domains_.push_back(&rom_domain_);
    board_->cmos().initialise_calendar();
    constexpr std::size_t kSmallestRiscOs = std::size_t{2} << 20;
    if (board_->rom().size() < kSmallestRiscOs) {
      set_up_frames_ = 0; // our own test ROM, which has no settings
    }
    put_settings(params.settings);
  }

  // ---- Core ----
  const ControllerDefinition& controller() const override { return controller_; }
  FrameResult run_frame(const InputFrame& input, RunFlags) override {
    if (input.pressed(power_)) {
      count_hard_disks();
      board_->power_on();
    } else if (input.pressed(reset_)) {
      count_hard_disks();
      board_->reset();
    }
    set_up();
    board_->keyboard().update(input);
    board_->controller().clear_polled();
    const std::int64_t start = board_->cpu().time();
    board_->run_frame();
    const std::int64_t now = board_->cpu().time();
    const Vidc20& video = board_->video();
    audio_ = board_->video().end_audio(now);
    monitor_.frame(video.line_centihz(), video.field_centihz(), video.frame_ns());
    const bool polled = board_->controller().polled();
    ++counters_.frame;
    counters_.is_lag = !polled;
    if (!polled) {
      ++counters_.lag_count;
    }
    return {!polled, static_cast<std::uint64_t>((now - start) / clock())};
  }
  VideoView video() const override {
    return monitor_.showing() ? board_->video().video() : board_->video().blank_video();
  }
  AudioView audio() const override { return audio_; }
  Rational refresh_rate() const override {
    return {static_cast<std::uint64_t>(board_->video().frame_denominator()),
            static_cast<std::uint64_t>(std::max<std::int64_t>(board_->video().frame_numerator(), 1))};
  }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues& settings) override {
    monitor_.set_scan(settings.get_string("monitor") == "vga" ? wide_scan() : devices::MonitorScan::akf18());
  }
  void sync_state(StateArchive& archive) override {
    archive.section("riscpc", 1, [&] {
      archive.sync("Frame", counters_.frame);
      archive.sync("Lag", counters_.lag_count);
      archive.sync("IsLag", counters_.is_lag);
      archive.sync("Interrupt", interrupt_);
      archive.sync("SetUp", set_up_frames_);
      archive.sync("Settled", settled_frames_);
      archive.sync("SettingsSeen", settings_seen_);
      board_->sync_state(archive);
      monitor_.sync_state(archive);
    });
  }

  // ---- The CMOS memory's settings ----
  static constexpr std::size_t kSettings = 0x10; // the clock's registers come before them
  static constexpr std::size_t kChecksum = 0x3F;
  static constexpr std::size_t kDrives = 0xC7;       // ADFS's: bits 7 and 6 count the IDE disks
  static constexpr std::size_t kStart = 0x50;
  static constexpr int kStartFromDisk = 0x10;
  static constexpr std::uint8_t kChecksumStart = 1;
  [[nodiscard]] std::uint8_t settings_sum() const {
    const auto& bytes = board_->cmos().bytes_;
    const int sum = std::accumulate(bytes.begin() + kSettings, bytes.end(), int{kChecksumStart}) - bytes[kChecksum];
    return static_cast<std::uint8_t>(sum);
  }
  // ADFS waits a minute for each disk it was told of and can't find, and looks for no others: its owner would say
  // *Configure IDEDiscs after fitting or removing one, and *Configure NoBoot without one, as the later RISC OSes stop with
  // a message when they can't start from it.
  void count_hard_disks() {
    auto& bytes = board_->cmos().bytes_;
    if (bytes[kChecksum] != settings_sum()) {
      return;
    }
    const int count = board_->storage().hard_disk_fitted() ? std::max(bytes[kDrives] >> 6, 1) : 0;
    if (count != bytes[kDrives] >> 6) {
      bytes[kStart] = static_cast<std::uint8_t>((bytes[kStart] & ~kStartFromDisk) | (count != 0 ? kStartFromDisk : 0));
    }
    bytes[kDrives] = static_cast<std::uint8_t>((bytes[kDrives] & 0x3F) | count << 6);
    bytes[kChecksum] = settings_sum();
  }
  // A machine whose CMOS memory has never been filled starts at the Supervisor with a picture for a television. Its owner
  // would switch it on once with Delete held, which puts Acorn's settings in, then set the number of hard disks and start
  // it again: so does this, by itself. (RISC OS keeps a copy of the settings in its memory, so a change needs the start.)
  void set_up() {
    constexpr int kSettled = 25; // frames without a change, when RISC OS has written them all
    if (set_up_frames_ == 0) {
      return;
    }
    const auto& bytes = board_->cmos().bytes_;
    const bool filled = bytes[kChecksum] == settings_sum();
    if (counters_.frame == 0 && filled) {
      set_up_frames_ = 0;
      count_hard_disks();
      return;
    }
    settled_frames_ = filled && bytes[kChecksum] == settings_seen_ ? settled_frames_ + 1 : 0;
    settings_seen_ = bytes[kChecksum];
    --set_up_frames_;
    if (settled_frames_ == kSettled) {
      set_up_frames_ = 0;
      count_hard_disks();
      board_->reset();
    }
    board_->keyboard().hold_delete(set_up_frames_ > 0 && !filled);
  }

  // ---- SaveRam: the CMOS memory, with its clock ----
  std::string save_ram_name() const override { return std::format("riscpc-{}-cmos", board_->model().id); }
  std::vector<std::uint8_t> save_ram() const override {
    const auto& bytes = board_->cmos().bytes_;
    return {bytes.begin(), bytes.end()};
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    auto& bytes = board_->cmos().bytes_;
    if (data.size() == bytes.size()) {
      std::ranges::copy(data, bytes.begin());
    } else {
      bytes.fill(0); // the system finds its sum wrong, and puts its own settings in
    }
    board_->cmos().initialise_calendar();
  }

  // ---- The tools' services ----
  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }
  std::string cpu_name() const override { return std::string(board_->model().processor); }
  std::string pc_register() const override { return "PC"; }
  std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(board_->cpu().time() / clock()); }
  std::vector<RegisterValue> registers() const override {
    std::vector<RegisterValue> values;
    for (unsigned i = 0; i < 15; ++i) {
      values.push_back({std::format("R{}", i), board_->cpu().reg(i), 32});
    }
    values.push_back({"PC", board_->cpu().pc(), 32});
    values.push_back({"CPSR", board_->cpu().cpsr(), 32});
    values.push_back({"SPSR", board_->cpu().spsr(), 32});
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto word = static_cast<std::uint32_t>(value);
    if (name == "CPSR") {
      board_->cpu().set_cpsr(word);
      return true;
    }
    for (unsigned i = 0; i < 16; ++i) {
      if (name == (i == 15 ? "PC" : std::format("R{}", i))) {
        board_->cpu().set_register(i, word);
        return true;
      }
    }
    return false;
  }
  Disassembly disassemble(std::uint64_t address) const override {
    const auto location = static_cast<std::uint32_t>(address) & ~3u;
    return {devices::arm32_disassemble(location, peek_word(location)), 4};
  }
  std::string trace_header() const override { return "PC        Opcode    Instruction    ARM registers"; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    trace_ = std::move(sink);
    update_hook();
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_ = std::move(hook);
    update_hook();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_ = std::move(hook);
    update_hook();
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    if (hook) {
      board_->cpu().set_access_hook(
          [hook = std::move(hook)](std::uint32_t address, bool write) { hook(address, write); });
    } else {
      board_->cpu().set_access_hook({});
    }
    return true;
  }

private:
  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(Machine& machine) : machine_(machine) {}
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return std::uint64_t{1} << 32; }
    int word_size() const override { return 4; }
    std::uint8_t peek(std::uint64_t address) const override {
      return machine_.board_->peek(static_cast<std::uint32_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_.board_->poke(static_cast<std::uint32_t>(address), value);
    }

  private:
    Machine& machine_;
  };

  // A multiscan monitor with Super VGA's rates, for the modes past what the AKF18 takes.
  static devices::MonitorScan wide_scan() {
    devices::MonitorScan scan = devices::MonitorScan::akf18();
    scan.line = {};
    scan.line[0] = {1'500'000, 8'500'000};
    scan.line_bands = 1;
    scan.field = {4'700, 12'000};
    return scan;
  }

  void* query_service(ServiceId id) override {
    switch (id) {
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
    case ServiceId::SaveRam:
      return static_cast<SaveRam*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(&board_->storage());
    case ServiceId::DriveActivity:
      return static_cast<DriveActivity*>(&board_->storage());
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(&board_->storage());
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(&board_->keyboard());
    default:
      return nullptr;
    }
  }

  std::int64_t clock() const { return kTicksPerSecond / 1'000'000 / board_->model().clock; }
  std::uint32_t peek_word(std::uint32_t address) const {
    std::uint32_t word = 0;
    for (std::uint32_t i = 0; i < 4; ++i) {
      word |= static_cast<std::uint32_t>(board_->peek(address + i)) << (8 * i);
    }
    return word;
  }

  void update_hook() {
    if (exec_ || step_ || trace_) {
      board_->cpu().set_step_hook([this](std::int64_t address) { on_step(address); });
    } else {
      board_->cpu().set_step_hook({});
    }
  }
  void on_step(std::int64_t address) {
    if (address < 0) {
      interrupt_ = true;
      return;
    }
    const auto at = static_cast<std::uint32_t>(address);
    if (exec_) {
      exec_(at);
    }
    if (step_) {
      step_({at, board_->cpu().reg(13), interrupt_});
    }
    interrupt_ = false;
    if (trace_) {
      std::string values;
      for (unsigned i = 0; i < 15; ++i) {
        values += std::format(" R{}={:08X}", i, board_->cpu().reg(i));
      }
      values += std::format(" CPSR={:08X}", board_->cpu().cpsr());
      trace_({std::format("{:08X}  {:08X}  {}", at, peek_word(at), disassemble(at).text), values});
    }
  }

  ControllerDefinition controller_{"Acorn Risc PC"};
  std::unique_ptr<Board> board_;
  std::size_t reset_ = controller_.add_button("Reset", "Power");
  std::size_t power_ = controller_.add_button("Power", "Power");
  FrameCounters counters_{};
  devices::MultisyncTimebase monitor_{devices::MonitorScan::akf18()};
  AudioView audio_{};
  bool interrupt_ = false; // one has just been taken
  int set_up_frames_ = 500; // how many more a first start may take
  int settled_frames_ = 0;
  std::uint8_t settings_seen_ = 0;
  BusDomain bus_{*this};
  ByteSpanDomain ram_domain_{"DRAM", board_->ram()};
  ByteSpanDomain video_ram_domain_{"VRAM", board_->video_ram()};
  ByteSpanDomain rom_domain_{"ROM", board_->rom(), false};
  std::vector<MemoryDomain*> domains_;
  std::function<void(std::uint64_t)> exec_;
  std::function<void(const Step&)> step_;
  std::function<void(const TraceLine&)> trace_;
};

class Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"riscpc",
                                "Risc PC",
                                "Acorn Risc PC",
                                "Acorn Risc PC",
                                "Vitrine contributors",
                                "The Risc PC 600 and 700, the A7000 and the A7000+, with RISC OS 3.5 to 4.",
                                "Acorn",
                                1994};
    return kInfo;
  }

  std::vector<MachinePreset> presets() const override {
    const auto value = [](const char* text) { return SettingValue(std::string(text)); };
    return {
        {"rpc600", "Risc PC 600", "The first Risc PC, with an ARM610 and RISC OS 3.50.", {{"model", value("rpc600")}}},
        {"rpc700", "Risc PC 700", "The Risc PC with an ARM710 and RISC OS 3.60.", {{"model", value("rpc700")}}},
        {"a7000", "A7000", "The Risc PC's little brother, with an ARM7500.", {{"model", value("a7000")}}},
        {"a7000p", "A7000+", "The faster A7000, with an ARM7500FE and RISC OS 3.71.", {{"model", value("a7000p")}}},
        {"rpc700-ro4",
         "Risc PC 700 with RISC OS 4",
         "A Risc PC with 32 MB and RISC OS Ltd's RISC OS 4.02.",
         {{"model", value("rpc700")}, {"rom", value("402")}, {"ram", value("32")}, {"vram", value("2")}}},
    };
  }

  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "ARM610, 30 MHz", "Acorn VIDC20", "Acorn VIDC20, 8 and 16 bits", "8M, 1M video",
         "3.5-inch disk (FDC37C665), IDE hard disk, CD-ROM"},
        {"rpc700", "ARM710, 40 MHz", "", "", "", ""},
        {"a7000", "ARM7500, 32 MHz", "ARM7500 (VIDC20)", "ARM7500, 16 bits", "4M", ""},
        {"a7000p", "ARM7500FE, 48 MHz", "ARM7500FE (VIDC20)", "ARM7500FE, 16 bits", "8M", ""},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      const std::string own(kOwn);
      SettingsSchema schema;
      std::vector<SettingOption> choices;
      for (const Model& model : models()) {
        choices.push_back({std::string(model.id), std::string(model.label)});
      }
      schema.add_enum("model", "Model", "The computer.", std::string(models()[0].id), choices);
      std::vector<SettingOption> roms = {{own, "The model's own"}};
      for (const RomSet& set : kRomSets) {
        roms.push_back({std::string(set.id), std::string(set.label)});
      }
      schema.add_enum("rom", "Operating system",
                      "The system ROM. The Risc PC 700 and the A7000 need RISC OS 3.60 or later, and the A7000+ needs "
                      "3.71.",
                      own, roms);
      schema.add_enum("ram", "Memory", "The memory fitted. The A7000 came with 4 MB, and the others with 8.", own,
                      {{own, "The model's own"},
                       {"4", "4 MB"},
                       {"8", "8 MB"},
                       {"16", "16 MB"},
                       {"32", "32 MB"},
                       {"64", "64 MB"},
                       {"128", "128 MB"}});
      schema.add_enum("vram", "Video memory",
                      "The Risc PC's video memory: more of it gives more colours in the large modes. The A7000 has "
                      "none, and shows its picture from the main memory.",
                      own, {{own, "The model's own"}, {"0", "None"}, {"1", "1 MB"}, {"2", "2 MB"}});
      schema.add_bool("cdrom", "CD-ROM drive", "An ATAPI CD-ROM drive beside the hard disk.", true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_enum("monitor", "Monitor",
                      "The monitor: Acorn's AKF18 multiscan (15 to 38 kHz, so up to 800 by 600), or a later one that "
                      "takes every mode. One that it can't take shows nothing.",
                      "vga", {{"vga", "Multiscan (15 to 85 kHz)"}, {"akf18", "AKF18 (15 to 38 kHz)"}});
      return schema;
    }();
    return kSettings;
  }

  std::map<std::string, std::string> default_bindings() const override { return Keyboard::bindings(); }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> files;
      for (const RomSet& set : kRomSets) {
        for (std::size_t i = 0; i < set.files.size(); ++i) {
          files.push_back({firmware_id(set, static_cast<int>(i)),
                           set.files[i],
                           set.id == models()[0].rom,
                           {{set.hashes[i], set.size, set.files[i]}}});
          if (set.joined[i] != nullptr) {
            files.back().known_dumps.push_back({set.joined[i], set.size, set.files[i]});
          }
        }
      }
      return files;
    }();
    return kFirmware;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(params);
  }
};

} // namespace
} // namespace riscpc

const emu::CoreFactory& riscpc_factory() {
  static const riscpc::Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
