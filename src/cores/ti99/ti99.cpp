// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ti99/ti99.h"

#include "cores/ti99/console.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"

#include <format>

namespace vitrine::cores {
namespace {
using namespace emu;
using ti99::Console;

// Column selection P2..P4, followed by INT3..INT10 in CRU order.
// Both physical SHIFT keys close the same contact.
using Contacts = const char* [8][8];
constexpr Contacts kContacts = {{"=", "Space", "Enter", "", "FCTN", "Shift", "CTRL", ""},
                                {".", "L", "O", "9", "2", "S", "W", "X"},
                                {",", "K", "I", "8", "3", "D", "E", "C"},
                                {"M", "J", "U", "7", "4", "F", "R", "V"},
                                {"N", "H", "Y", "6", "5", "G", "T", "B"},
                                {"/", ";", "P", "0", "1", "A", "Q", "Z"},
                                {"P1 Fire", "P1 Left", "P1 Right", "P1 Down", "P1 Up", "", "", ""},
                                {"P2 Fire", "P2 Left", "P2 Right", "P2 Down", "P2 Up", "", "", ""}};

// The first TI-99/4's 41 keys, after MAME's src/mame/ti/ti99_4x.cpp. Its two SPACE keys close the same contact.
constexpr Contacts kFirstContacts = {{"Enter", "L", "P", "0", "Shift", "Space", "Q", "1"},
                                     {".", "K", "O", "9", "Z", "A", "W", "2"},
                                     {"M", "J", "I", "8", "X", "S", "E", "3"},
                                     {"N", "H", "U", "7", "C", "D", "R", "4"},
                                     {"B", "G", "Y", "6", "V", "F", "T", "5"},
                                     {"P1 Fire", "P1 Left", "P1 Right", "P1 Down", "P1 Up", "", "", ""},
                                     {"P2 Fire", "P2 Left", "P2 Right", "P2 Down", "P2 Up", "", "", ""},
                                     {"", "", "", "", "", "", "", ""}};

// The 4A's frame boundary follows the VDP. Carry an instruction crossing
// that boundary into the next frame without rounding the clock ratio.
class Ti99 final : public Core,
                   public MemoryDomains,
                   public Debuggable,
                   public Disassembler,
                   public Tracer,
                   public ExecHooks,
                   public MediaBay,
                   public DriveActivity,
                   public DriveLight,
                   public SaveRam,
                   public OnScreenKeyboard {
public:
  explicit Ti99(const CoreCreateParams& params)
      : first_(params.sync_settings.get_string("model") == "TI994"), contacts_(first_ ? kFirstContacts : kContacts),
        board_(params) {
    if (first_) {
      left_space_ = controls_.add_button("Key Left Space", "Keyboard");
    } else {
      right_shift_ = controls_.add_button("Key Right Shift", "Keyboard");
    }
    reset_ = controls_.add_button("Reset");
    power_ = controls_.add_button("Power");
    if (!first_) {
      alpha_ = controls_.add_button("Key Alpha Lock", "Keyboard");
    }
    if (board_.disk_) {
      for (int i = 1; i <= board_.disk_->drive_count(); ++i) {
        slots_.push_back({std::format("dsk{}", i), std::format("Disk drive DSK{}", i), ti99::disk_extensions()});
      }
    }
    tape_slot_ = slots_.size();
    board_.tape_.configure(tape_slot_, controls_);
    slots_.push_back({"cs1", "Cassette recorder CS1", {"wav", "csw"}});
    for (int column = 0; column < 8; ++column) {
      for (int row = 0; row < 8; ++row) {
        const std::string key = contacts_[column][row];
        if (!key.empty()) {
          buttons_[column][row] = key.starts_with("P1 ") || key.starts_with("P2 ")
                                      ? controls_.add_button(key, "Joysticks")
                                      : controls_.add_button("Key " + key, "Keyboard");
        }
      }
    }
  }
  const ControllerDefinition& controller() const override { return controls_; }
  KeyboardStyle keyboard_style() const override { return {first_ ? "ti994" : "ti99"}; }
  // After photographs of the keyboard; the words are above the keys, on the case.
  static std::vector<KeyboardRow> first_layout() {
    std::vector<KeyboardRow> layout(5);
    const auto add = [&](int row, std::string_view keys, const std::vector<std::string>& shifted,
                         const std::vector<std::string>& words) {
      for (std::size_t i = 0; i < keys.size(); ++i) {
        KeyCap cap{std::string("Key ") + keys[i], std::string(1, keys[i]), shifted[i]};
        cap.legends = {{KeyLegend::Place::Top, shifted[i]}, {KeyLegend::Place::Main, cap.label}};
        if (!words.empty() && !words[i].empty()) {
          cap.legends.push_back({KeyLegend::Place::Above, words[i]});
        }
        layout[row].keys.push_back(cap);
      }
    };
    add(0, "1234567890", {"!", "@", "#", "$", "%", "'", "&", "*", "(", ")"}, {});
    add(1, "QWERTYUIOP", {"", "", "↑", "", "", ">", "_", "-", "+", "\""},
        {"QUIT", "BEGIN", "UP", "REDO", "ERASE", "", "", "", "", ""});
    layout[1].indent = 0.5f;
    layout[2].keys.push_back({"Key Left Space", "SPACE"});
    add(2, "ASDFGHJKL", {"", "←", "→", "", "", "<", "^", "/", "="},
        {"AID", "LEFT", "RIGHT", "DEL", "INS", "", "", "", ""});
    layout[3].indent = 0.5f;
    layout[3].keys.push_back({"Key Shift", "SHIFT", "", 1, true, {}, false, true});
    add(3, "ZXCVBNM.", {"", "↓", "", "", "?", ":", ";", ","}, {"BACK", "DOWN", "CLEAR", "PROC'D", "", "", "", ""});
    layout[3].keys.push_back({"Key Enter", "ENTER", "", 1, false, {}, false, true});
    layout[4].indent = 2.5f;
    layout[4].keys.push_back({"Key Space", "", "", 5});
    return layout;
  }
  std::vector<KeyboardRow> keyboard_layout() const override {
    if (first_) {
      return first_layout();
    }
    std::vector<KeyboardRow> layout(5);
    const char* rows[] = {"1234567890=", "QWERTYUIOP", "ASDFGHJKL;", "ZXCVBNM,./"};
    const char* functions[] = {"DEL", "INS", "ERASE", "CLEAR", "BEGIN", "PROC'D", "AID", "REDO", "BACK", "", "QUIT"};
    for (int row = 0; row < 4; ++row) {
      auto& keys = layout[row].keys;
      if (row == 2) {
        keys.push_back({"Key Alpha Lock", "ALPHA LOCK", "", 1.6f, true});
      }
      if (row == 3) {
        keys.push_back({"Key Shift", "SHIFT", "", 1.5f, true});
      }
      int index = 0;
      for (char key : std::string_view(rows[row])) {
        keys.push_back({std::string("Key ") + key, std::string(1, key), row == 0 ? functions[index] : ""});
        ++index;
      }
    }
    layout[1].indent = 1.2f;
    layout[2].keys.push_back({"Key Enter", "ENTER", "", 1.5f});
    layout[3].keys.push_back({"Key Right Shift", "SHIFT", "", 1.5f, true});
    layout[4].indent = 1;
    layout[4].keys = {
        {"Key CTRL", "CTRL", "", 1.5f, true}, {"Key Space", "SPACE", "", 8}, {"Key FCTN", "FCTN", "", 1.5f, true}};
    return layout;
  }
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
    board_.alpha_lock_ = !first_ && input.pressed(alpha_);
    board_.rows_.fill(0);
    for (int column = 0; column < 8; ++column) {
      for (int row = 0; row < 8; ++row) {
        if (contacts_[column][row][0] != 0 && input.pressed(buttons_[column][row])) {
          board_.rows_[column] |= static_cast<std::uint8_t>(1 << row);
        }
      }
    }
    if (first_ && input.pressed(left_space_)) {
      board_.rows_[0] |= 0x20;
    }
    if (!first_ && input.pressed(right_shift_)) {
      board_.rows_[0] |= 0x20; // INT8, shared with left SHIFT
    }
    board_.polled_ = false;
    board_.tape_.buttons(input);
    const auto end = board_.frame_end_ * 2 * Console::kCpuHz / crystal();
    while (board_.cycles_ < end) {
      if (!board_.instruction_ready()) {
        continue;
      }
      if (exec_ || trace_ || step_hook_) {
        notify();
      }
      board_.interrupt_taken_ = false;
      const int elapsed = board_.cpu_.step();
      board_.cycles_ += elapsed;
    }
    board_.video_.run_to(board_.frame_end_);
    board_.sound_to(end);
    board_.tape_.advance(board_.cycles_);
    if (board_.disk_) {
      board_.disk_->run_to(end);
    }
    const auto elapsed = static_cast<std::uint32_t>(end - board_.frame_base_);
    audio_ = board_.synth_.end_frame(elapsed);
    if (!flags.render_audio) {
      audio_ = {};
    }
    board_.frame_base_ = end;
    board_.frame_end_ += board_.video_.frame_dots();
    ++counters_.frame;
    counters_.is_lag = !board_.polled_;
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, elapsed};
  }
  VideoView video() const override {
    const int width = devices::Tms9918::kVisibleWidth;
    const int height = board_.video_.visible_lines();
    return {board_.video_.pixels(),
            width,
            height,
            width,
            board_.video_.pal() ? width * 206 / 75 : width * 16 / 7,
            height * 2};
  }
  AudioView audio() const override { return {audio_}; }
  Rational refresh_rate() const override {
    return {static_cast<std::uint64_t>(crystal()), static_cast<std::uint64_t>(2 * board_.video_.frame_dots())};
  }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues&) override {}
  void sync_state(StateArchive& archive) override {
    archive.section("ti99", 1, [&] {
      archive.sync("frame", counters_.frame);
      archive.sync("lag_count", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      archive.sync("reset", reset_held_);
      archive.sync("power", power_held_);
      board_.sync_state(archive);
      archive.section("cartridge", 1, [&] {
        modules_.sync_state(archive, "ti99/cartridge");
        attach();
        for (auto& entry : modules_.entries()) {
          entry.value.sync_state(archive);
        }
        archive.sync_array("battery", std::span(battery_));
      });
    });
  }

  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &scratchpad_; }
  std::string cpu_name() const override { return "TMS9900"; }
  std::string pc_register() const override { return "PC"; }
  std::uint64_t total_cycles() const override { return board_.cycles_; }
  std::vector<RegisterValue> registers() const override {
    const auto& cpu = board_.cpu_;
    std::vector<RegisterValue> values = {
        {"PC", cpu.program_counter_, 16}, {"WP", cpu.workspace_pointer_, 16}, {"ST", cpu.status_, 16}};
    for (int i = 0; i < 16; ++i) {
      values.push_back({std::format("R{}", i), word(cpu.workspace_pointer_ + 2 * i), 16});
    }
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& cpu = board_.cpu_;
    if (name == "PC") {
      cpu.program_counter_ = static_cast<std::uint16_t>(value & 0xfffe);
    } else if (name == "WP") {
      cpu.workspace_pointer_ = static_cast<std::uint16_t>(value & 0xfffe);
    } else if (name == "ST") {
      cpu.status_ = static_cast<std::uint16_t>(value);
    } else {
      for (int i = 0; i < 16; ++i) {
        if (name == std::format("R{}", i)) {
          board_.poke(cpu.workspace_pointer_ + 2 * i, static_cast<std::uint8_t>(value >> 8));
          board_.poke(cpu.workspace_pointer_ + 2 * i + 1, static_cast<std::uint8_t>(value));
          return true;
        }
      }
      return false;
    }
    return true;
  }
  Disassembly disassemble(std::uint64_t address) const override {
    int length = 0;
    auto text = board_.cpu_.disassemble(static_cast<std::uint16_t>(address), word(address), word(address + 2),
                                        word(address + 4), length);
    return {text, length};
  }
  std::string trace_header() const override { return "PC Instruction WP ST"; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override { trace_ = std::move(sink); }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override { exec_ = std::move(hook); }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    board_.access_hook_ = std::move(hook);
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    board_.port_hook_ = std::move(hook);
    return true;
  }
  std::span<const MediaSlot> slots() const override { return slots_; }
  std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                       std::span<const NamedFile> files) const override {
    if (slot == 0) {
      return ti99::Cartridge::merge(files);
    }
    return slot == tape_slot_ ? std::nullopt : devices::merge_flux_streams(files);
  }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot == tape_slot_) {
      return board_.tape_.add(image, std::move(name));
    }
    if (slot != 0) {
      return board_.disk_->add(slot - 1, image, std::move(name));
    }
    auto module = ti99::Cartridge::load(image, name);
    const bool combined = board_.cartridge_ && module.combine(*board_.cartridge_);
    if (module.mini_) {
      module.ram_ = board_.cartridge_ && board_.cartridge_->mini_ ? board_.cartridge_->ram_ : battery_;
    }
    const auto hash = module.hash();
    const auto index = modules_.add(std::move(name), hash, std::move(module));
    attach();
    if (!modules_.current() || combined) {
      select(slot, index);
    }
    return index;
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == tape_slot_) {
      board_.tape_.select(index);
      return;
    }
    if (slot != 0) {
      board_.disk_->select(slot - 1, index);
      return;
    }
    if (index != modules_.current()) {
      if (board_.cartridge_ && board_.cartridge_->mini_) {
        battery_ = board_.cartridge_->ram_;
      }
      modules_.set_current(index);
      attach();
      if (board_.cartridge_ && board_.cartridge_->mini_) {
        board_.cartridge_->ram_ = battery_;
      }
      board_.reset(false);
    }
  }
  void remove(std::size_t slot, std::size_t index) override {
    if (slot == tape_slot_) {
      board_.tape_.remove(index);
      return;
    }
    if (slot != 0) {
      auto& queue = board_.disk_->disks_.at(slot - 1);
      queue.remove(index);
      board_.disk_->select(slot - 1, queue.current());
      return;
    }
    if (modules_.current() == index) {
      select(slot, std::nullopt);
    }
    modules_.remove(index);
    attach();
  }
  std::vector<std::string> queue(std::size_t slot) const override {
    if (slot == tape_slot_) {
      return board_.tape_.tapes_.names();
    }
    return slot == 0 ? modules_.names() : board_.disk_->disks_.at(slot - 1).names();
  }
  std::optional<std::size_t> current(std::size_t slot) const override {
    if (slot == tape_slot_) {
      return board_.tape_.tapes_.current();
    }
    return slot == 0 ? modules_.current() : board_.disk_->disks_.at(slot - 1).current();
  }
  std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == tape_slot_) {
      return board_.tape_.written(index);
    }
    return slot == 0 ? std::nullopt : board_.disk_->written(slot - 1, index);
  }
  std::vector<Drive> drives() const override {
    std::vector<Drive> result;
    if (board_.disk_) {
      for (const auto& drive : board_.disk_->drives_) {
        if (static_cast<int>(result.size()) >= board_.disk_->drive_count()) {
          break;
        }
        result.push_back(
            {"5.25inch", drive.motor_on, drive.disk != nullptr, drive.steps_taken, 6, 0, drive.current_cylinder()});
      }
    }
    return result;
  }
  // The disk card's light: on while a drive's motor runs (the controller card's LED).
  bool light_on() const override {
    if (board_.disk_) {
      for (const auto& drive : board_.disk_->drives_) {
        if (drive.motor_on) {
          return true;
        }
      }
    }
    return false;
  }
  std::string light_label() const override { return "Disk"; }
  std::string save_ram_name() const override { return "TI-99-Mini-Memory"; }
  std::vector<std::uint8_t> save_ram() const override {
    const auto& bytes = board_.cartridge_ && board_.cartridge_->mini_ ? board_.cartridge_->ram_ : battery_;
    return {bytes.begin(), bytes.end()};
  }
  void load_save_ram(std::span<const std::uint8_t> bytes) override {
    if (bytes.size() == battery_.size()) {
      std::copy(bytes.begin(), bytes.end(), battery_.begin());
      if (board_.cartridge_ && board_.cartridge_->mini_) {
        board_.cartridge_->ram_ = battery_;
      }
    }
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
    case TapeDeckStatus::kId:
      return static_cast<TapeDeckStatus*>(&board_.tape_);
    case MediaBay::kId:
      return static_cast<MediaBay*>(this);
    case DriveActivity::kId:
      return board_.disk_ ? static_cast<DriveActivity*>(this) : nullptr;
    case DriveLight::kId:
      return board_.disk_ ? static_cast<DriveLight*>(this) : nullptr;
    case SaveRam::kId:
      return static_cast<SaveRam*>(this);
    case OnScreenKeyboard::kId:
      return static_cast<OnScreenKeyboard*>(this);
    default:
      return nullptr;
    }
  }

private:
  int crystal() const { return board_.video_.pal() ? 10687500 : 10738635; }
  std::uint16_t word(std::uint64_t address) const {
    return static_cast<std::uint16_t>((board_.peek(address) << 8) | board_.peek(address + 1));
  }
  void notify() {
    const auto& cpu = board_.cpu_;
    const auto pc = cpu.program_counter_;
    if (exec_) {
      exec_(pc);
    }
    if (step_hook_) {
      step_hook_({pc, cpu.workspace_pointer_, board_.interrupt_taken_});
    }
    if (trace_) {
      if (board_.interrupt_taken_) {
        trace_({"====IRQ 1====", {}});
      }
      trace_({std::format("{:04X} {}", pc, disassemble(pc).text),
              std::format("WP:{:04X} ST:{:04X}", cpu.workspace_pointer_, cpu.status_)});
    }
  }
  void attach() {
    auto* entry = modules_.current_entry();
    board_.cartridge_ = entry ? &entry->value : nullptr;
  }
  std::vector<MediaSlot> slots_{{"cart", "Command module", {"c", "d", "g", "rpk"}}};
  MediaQueue<ti99::Cartridge> modules_;
  std::array<std::uint8_t, 4096> battery_{};
  bool first_;
  const Contacts& contacts_;
  Console board_;
  std::size_t tape_slot_ = 0;
  FrameCounters counters_{};
  ControllerDefinition controls_{"TI-99/4A"};
  std::size_t right_shift_ = 0, reset_ = 0, power_ = 0, alpha_ = 0, left_space_ = 0;
  bool reset_held_ = false, power_held_ = false;
  std::size_t buttons_[8][8]{};
  std::span<const std::int16_t> audio_;
  ByteSpanDomain scratchpad_{"Scratchpad", board_.scratchpad_}, vram_{"VRAM", board_.video_.vram()};
  MemoryDomain* domains_[3] = {&board_, &scratchpad_, &vram_};
  std::function<void(const TraceLine&)> trace_;
  std::function<void(std::uint64_t)> exec_;
  std::function<void(const Step&)> step_hook_;
};

class Ti99Factory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "");
    presets.push_back({"ti99-disk",
                       "TI-99/4A with the disk controller",
                       "The TI-99/4A (60 Hz) with the 32K expansion, speech and TI's disk controller.",
                       {{"model", emu::SettingValue(std::string("NTSC"))}, {"disk", emu::SettingValue(true)}}});
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "ti99",
        "TI99",
        "TI-99/4A",
        "TI-99/4A",
        "Vitrine contributors",
        "The TI-99/4A with TI BASIC, including the European and QI consoles, and the first TI-99/4.",
        "Texas Instruments",
        1981};
    return kInfo;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings{};
    return kSettings;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Texas Instruments TMS9900, 3 MHz", "Texas Instruments TMS9918A",
         "Texas Instruments SN76489, TMS5200 speech", "16K", "cassette, cartridge, 5.25-inch disk"},
        {"PAL", "", "Texas Instruments TMS9929A", "Texas Instruments SN76489, TMS5200 speech", "", ""},
        {"TI994", "", "Texas Instruments TMS9918", "", "", ""},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "Choose the console and its video standard.", "NTSC",
                      {{"NTSC", "TI-99/4A (60 Hz)"},
                       {"PAL", "European TI-99/4A (50 Hz)"},
                       {"QI", "TI-99/4A QI (60 Hz)"},
                       {"TI994", "TI-99/4 (1979)"}});
      schema.add_bool("ram32", "32K memory expansion", "Fit the 32K RAM card in the peripheral expansion box.", true);
      schema.add_bool("disk", "Disk controller",
                      "Connect the peripheral expansion box's disk card with its drives. Its DSR ROMs are required.",
                      false);
      schema.add_enum("disk_card", "Disk controller card",
                      "The disk card fitted: the original TI controller (single density, three drives), or the SNUG "
                      "BwG, the CorComp or the Myarc (all double density, four drives).",
                      "TI",
                      {{"TI", "TI Disk Controller"},
                       {"BwG", "SNUG BwG"},
                       {"CorComp", "CorComp"},
                       {"Myarc", "Myarc DDCC-1"}});
      schema.add_bool("speech", "Speech Synthesizer",
                      "Connect the speech unit when both vocabulary ROMs are available.", true);
      return schema;
    }();
    return kSync;
  }
  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"ti99.high",
         "TI-99/4A Console ROM high byte",
         true,
         {{"a45245707c3dccea902b718554a882d214a82504", 4096, "Console ROM high byte"}}},
        {"ti99.low",
         "TI-99/4A Console ROM low byte",
         true,
         {{"f4e774fd5913b387a763f1b8de5524c54b255434", 4096, "Console ROM low byte"}}},
        {"ti99.grom0",
         "TI-99/4A GPL monitor",
         true,
         {{"ea15d8b0ac52112dc0d5f4ab9a79ac8ca1cc1bbc", 6144, "GPL monitor"}}},
        {"ti99.grom1",
         "TI-99/4A TI BASIC first GROM",
         true,
         {{"3ecead4b83ec525084c70b6123d4053f8a80e1f7", 6144, "TI BASIC first GROM"}}},
        {"ti99.grom2",
         "TI-99/4A TI BASIC second GROM",
         true,
         {{"e255f0d65d69b927cecb8fcfac7a4c17d585ea96", 6144, "TI BASIC second GROM"}}},
        {"ti99.eu",
         "TI-99/4A European TI BASIC first GROM",
         false,
         {{"1a98de5ee886dce705de5cce11034a7be31aceac", 6144, "European TI BASIC first GROM"}}},
        {"ti99.qi",
         "TI-99/4A QI GPL monitor",
         false,
         {{"95dcf5b7350ade65297eadd2d680c27561cc975c", 6144, "QI GPL monitor"}}},
        {"ti99.4high",
         "TI-99/4 Console ROM high byte",
         false,
         {{"d085213c64701d429ae535f9a4ac8a50427a8343", 4096, "994_rom_hb.u610"}}},
        {"ti99.4low",
         "TI-99/4 Console ROM low byte",
         false,
         {{"7741ae9294c51a44a78033d1b77c01568a6bbfb9", 4096, "994_rom_lb.u611"}}},
        {"ti99.4grom0",
         "TI-99/4 GPL monitor",
         false,
         {{"4658d3d01c0131c283a30cebd12e76754d41a84a", 6144, "994_grom0.u500"}}},
        {"ti99.4grom1",
         "TI-99/4 TI BASIC first GROM",
         false,
         {{"6d849a76011273a069a98ed0c3feaf13831c942f", 6144, "994_grom1.u501"}}},
        {"ti99.4grom2",
         "TI-99/4 TI BASIC second GROM",
         false,
         {{"725e3f26f8c819f356e4bb405b4102b5ae1e0e70", 6144, "994_grom2.u502"}}},
        {"ti99.speech1",
         "TI-99/4A Speech Synthesizer first vocabulary ROM",
         false,
         {{"0ef4f178716b575a1c0c970c56af8a8d97561ffe", 16384, "Speech Synthesizer first vocabulary ROM"}}},
        {"ti99.speech2",
         "TI-99/4A Speech Synthesizer second vocabulary ROM",
         false,
         {{"a367242c2c96cebf0e2bf21862f3f6734b2b3020", 16384, "Speech Synthesizer second vocabulary ROM"}}},
        {"ti99.disk1",
         "TI-99/4A Disk controller first DSR ROM",
         false,
         {{"0c24fb4944843ad3f08b0b139244a6bb05e1c6c2", 4096, "Disk controller first DSR ROM"}}},
        {"ti99.disk2",
         "TI-99/4A Disk controller second DSR ROM",
         false,
         {{"3646c3bcd2dce16b918ee01ea65312f36ae811d2", 4096, "Disk controller second DSR ROM"}}},
        {"ti99.bwg",
         "SNUG BwG disk controller DSR ROM",
         false,
         {{"6ad77033ed268f986d9a5439e65f7d391c4b7651", 32768, "BwG DSR ROM"}}},
        {"ti99.corcomp1",
         "CorComp disk controller first DSR ROM",
         false,
         {{"bd30103d80c43d4b35e0669145cef7b5c6b9813b", 8192, "CorComp first DSR ROM"}}},
        {"ti99.corcomp2",
         "CorComp disk controller second DSR ROM",
         false,
         {{"7744f777b51eedf614f766576bbc3f8c2c2e0042", 8192, "CorComp second DSR ROM"}}},
        {"ti99.myarc",
         "Myarc DDCC-1 disk controller DSR ROM",
         false,
         {{"17af3130d3631b1bc1aa4d7e32a1b1feb66bbfb6", 8192, "Myarc DDCC-1 DSR ROM"}}},
        {"ti99.xb_c",
         "TI Extended BASIC v110 module, ROM at &6000 (part C), put in for a disk that is started",
         false,
         {{"d0be337b61552f7ac49d52872f66eb6ef549a774", 8192, "phm3026c.bin"}}},
        {"ti99.xb_d",
         "TI Extended BASIC v110 module, its second ROM bank (part D)",
         false,
         {{"db2850db78431d89de85dd573e6df76151b25aba", 8192, "phm3026d.bin"}}},
        {"ti99.xb_g",
         "TI Extended BASIC v110 module, GROMs (part G)",
         false,
         {{"ac30cc0ba075661b9c853b3fda47b4f4accbe25c", 32768, "phm3026g.bin"}}},
    };
    return kFirmware;
  }
  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> bindings = {{"Key Left Space", "Left Alt"},
                                                   {"Key FCTN", "Right Alt"},
                                                   {"Key CTRL", "Left Ctrl"},
                                                   {"Key Shift", "Left Shift"},
                                                   {"Key Right Shift", "Right Shift"},
                                                   {"Key Alpha Lock", "CapsLock"},
                                                   {"Key Enter", "Return"},
                                                   {"Key Space", "Space"},
                                                   {"Key ,", ","}};
    for (char key : std::string_view("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789=.;/")) {
      bindings[std::string("Key ") + key] = std::string(1, key);
    }
    for (int player = 1; player <= 2; ++player) {
      for (const auto* action : {"Up", "Down", "Left", "Right", "Fire"}) {
        bindings[std::format("P{} {}", player, action)] =
            std::format("Pad{} {}", player, std::string_view(action) == "Fire" ? "A" : action);
      }
    }
    return bindings;
  }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Ti99>(params); }
};
} // namespace

const emu::CoreFactory& ti99_factory() {
  static const Ti99Factory kFactory;
  return kFactory;
}
} // namespace vitrine::cores
