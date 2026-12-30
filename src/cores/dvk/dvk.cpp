// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The DVK-3 (ДВК-3, диалоговый вычислительный комплекс), a Soviet desk computer of cards on a PDP-11's bus: the
// MC1201.02 with the 1801VM2 and 56K, the КСМ that is its terminal, the КМД for its disks and the КГД for graphics.
//
// The processor has two address spaces:
//   USER mode   000000 RAM, 56K; 160000 device registers
//   HALT mode   140000 the console's program, in ROM; 160000 RAM of its own. Nothing replies below.
//
// The DVK-1 and DVK-2 are other boards: dvk1.cpp. The factory at the end is for all three.

#include "cores/dvk/dvk.h"

#include "cores/dvk/console.h"
#include "cores/dvk/disks.h"
#include "cores/dvk/dvk1.h"
#include "cores/dvk/graphics.h"
#include "cores/dvk/ie15.h"
#include "cores/dvk/ie15_keyboard.h"
#include "cores/dvk/keyboard.h"
#include "cores/dvk/roms.h"
#include "cores/dvk/terminal.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/pdp11_debug.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/k1801vm2/k1801vm2.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 16'000'000; // the half clocks of the processor's 8 MHz
constexpr int kFrameClocks = kClockHz / 50;
constexpr int kDiskDivider = 2; // the disks are timed at 8 MHz
constexpr int kLineSpeed = 9600;
constexpr int kKeyboardSpeed = 4800;
constexpr int kCharacterBits = 10;

constexpr std::uint16_t kRegisters = 0160000;
constexpr std::uint16_t kHaltRom = 0140000;
constexpr std::size_t kRamSize = 0160000;
constexpr std::size_t kHaltRamSize = 020000;
constexpr std::size_t kMonitorSize = 020000;

constexpr std::uint16_t kConsoleRegisters = 0177560;
constexpr std::uint16_t kGraphicsRegisters = 0176640;
constexpr std::uint16_t kDiskControl = 0172140;
constexpr std::uint16_t kDiskData = 0172142;

constexpr std::uint16_t kReceiverVector = 0060;
constexpr std::uint16_t kSenderVector = 0064;
constexpr std::uint16_t kDiskVector = 0170;

// What the switches on the board say to do at power-on.
constexpr std::uint16_t kStartConsole = 1;
constexpr std::uint16_t kStartDisk = 2;

std::vector<std::uint8_t> load_terminal_program(const CoreCreateParams& params) {
  constexpr std::size_t kHalf = dvk::Terminal::kProgramSize / 2;
  auto program = dvk::load_rom(params, dvk::kTerminalRom0, kHalf);
  const auto second = dvk::load_rom(params, dvk::kTerminalRom1, kHalf);
  program.insert(program.end(), second.begin(), second.end());
  return program;
}

class Dvk final : public MachineBase, private OnScreenKeyboard, private devices::KmdHost {
  struct Bus {
    static constexpr std::uint16_t kSelect = kHaltRom;
    Dvk& machine;

    [[nodiscard]] std::uint16_t select_register() const {
      return static_cast<std::uint16_t>(kSelect | machine.start_);
    }
    bool read_word(std::uint16_t address, bool halt, std::uint16_t& value) {
      return halt ? machine.read_halt(address, value) : machine.read_user(address, value);
    }
    bool write_word(std::uint16_t address, bool halt, std::uint16_t value) {
      if (!halt && (address == kDiskControl || address == kDiskData)) {
        machine.write_disk(address, value);
        return true;
      }
      const bool low = machine.write(address, halt, static_cast<std::uint8_t>(value & 0xFF));
      return machine.write(static_cast<std::uint16_t>(address | 1), halt, static_cast<std::uint8_t>(value >> 8)) && low;
    }
    bool write_byte(std::uint16_t address, bool halt, std::uint8_t value) {
      return machine.write(address, halt, value);
    }
    [[nodiscard]] int bus_time(std::uint16_t /*address*/, bool /*halt*/, devices::K1801Vm2Cycle /*cycle*/) const {
      return 0;
    }
    [[nodiscard]] std::uint8_t interrupt_requests() const { return machine.requests(); }
    std::uint16_t take_interrupt(devices::K1801Vm2Request request) { return machine.take(request); }
    void bus_reset() { machine.bus_reset(); }
    void instruction(std::uint16_t pc) { machine.debug_.instruction(pc); }
  };
  using Processor = devices::K1801Vm2<Bus>;

public:
  explicit Dvk(const CoreCreateParams& params)
      : MachineBase("DVK", kClockHz, kFrameClocks), monitor_(dvk::load_rom(params, dvk::kMonitorRom, kMonitorSize)),
        start_(params.sync_settings.get_string("start") == "disk" ? kStartDisk : kStartConsole),
        timer_on_(params.sync_settings.get_bool("timer")), has_graphics_(params.sync_settings.get_bool("graphics")),
        cpu_(bus_), terminal_(load_terminal_program(params),
                              dvk::load_rom(params, dvk::kTerminalFont, dvk::Terminal::kCharactersSize)),
        keyboard_(controller_), disks_(*this, kClockHz / kDiskDivider),
        debug_(cpu_, "1801VM2", [this](std::uint16_t address) { return peek(address); }) {
    halt_button_ = controller_.add_button("Halt", "Power");
    add_power_buttons();
    disks_.attach(bay_);

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    halt_ram_domain_.rebind(std::span<std::uint8_t>(halt_ram_));
    monitor_domain_.rebind(std::span<std::uint8_t>(monitor_));
    text_domain_.rebind(terminal_.picture());
    graphics_domain_.rebind(graphics_.memory());
    add_domain(ram_domain_);
    add_domain(halt_ram_domain_);
    add_domain(monitor_domain_);
    add_domain(text_domain_);
    if (has_graphics_) {
      add_domain(graphics_domain_);
    }
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<DriveActivity>(disks_);
    offer<DiskInfo>(disks_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    polled_ = true; // the keyboard's own processor looks at its keys all the time
    const bool halt = input.pressed(halt_button_);
    halt_request_ = halt_request_ || (halt && !halt_held_);
    halt_held_ = halt;
    timer_event_ = timer_event_ || timer_on_;
    while (frame_cycle_ < frame_cycles_) {
      cpu_.step();
      if (cpu_.halt_mode()) {
        halt_request_ = false;
      }
      catch_up(cpu_.time());
    }
    disks_.catch_up(clock_ / kDiskDivider);
    if (flags.render_video) {
      draw();
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kWidth, kHeight, kWidth, kVirtualWidth, kHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    constexpr std::uint32_t kGreen = 0xFF40FF60u;
    constexpr std::uint32_t kWhite = 0xFFE8F0FFu;
    ink_ = settings.get_string("phosphor") == "white" ? kWhite : kGreen;
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("dvk", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("halt_ram", std::span(halt_ram_));
      archive.sync("next_key", next_key_);
      archive.sync("timer_event", timer_event_);
      archive.sync("halt_request", halt_request_);
      archive.sync("halt_held", halt_held_);
      cpu_.sync_state(archive);
      console_.sync_state(archive);
      terminal_.sync_state(archive);
      keyboard_.sync_state(archive);
      graphics_.sync_state(archive);
      disks_.sync_state(archive);
    });
    if (archive.is_reading()) {
      draw();
    }
  }

private:
  static constexpr int kWidth = dvk::Terminal::kWidth;
  static constexpr int kHeight = dvk::Graphics::kHeight;
  static constexpr int kVirtualWidth = kHeight * 4 / 3;
  // The graphics' last line is the text's: an estimate, from where dvk-fpga puts them.
  static constexpr int kTextTop = kHeight - dvk::Terminal::kHeight;

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    halt_ram_.fill(0);
    graphics_.power_on();
    terminal_.power_on();
    keyboard_.reset();
    cpu_.power_on();
    reset_line();
  }
  // The processor's; the terminal goes on.
  void reset_line() override {
    timer_event_ = false;
    halt_request_ = false;
    bus_reset();
    cpu_.restart();
  }
  void bus_reset() {
    console_.reset();
    graphics_.reset();
    disks_.catch_up(clock_ / kDiskDivider);
    disks_.controller().reset();
  }

  // ---- time ----
  void catch_up(std::int64_t time) {
    if (time > clock_) {
      advance_clock(static_cast<int>(time - clock_));
    }
    constexpr std::int64_t kKeyTime = std::int64_t{kClockHz} * kCharacterBits / kKeyboardSpeed;
    if (clock_ >= next_key_) {
      if (const int code = keyboard_.next(); code >= 0) {
        terminal_.receive_key(static_cast<std::uint8_t>(code));
        next_key_ = clock_ + kKeyTime;
      }
    }
    terminal_.run_to(clock_ * dvk::Terminal::kFrameClocks / kFrameClocks);
    if (const int typed = terminal_.take_sent(); typed >= 0) {
      console_.receive(static_cast<std::uint8_t>(typed));
    }
    std::uint8_t sent = 0;
    if (console_.catch_up(clock_, sent)) {
      terminal_.receive(sent);
    }
    if (disks_.busy()) {
      disks_.catch_up(clock_ / kDiskDivider);
    }
  }

  // ---- the address spaces ----
  static std::uint16_t word(std::uint8_t low, std::uint8_t high) {
    return static_cast<std::uint16_t>(low | (high << 8));
  }

  bool read_halt(std::uint16_t address, std::uint16_t& value) {
    value = 0;
    if (address >= kRegisters) {
      const std::size_t offset = address - kRegisters;
      value = word(halt_ram_[offset], halt_ram_[offset + 1]);
      return true;
    }
    if (address >= kHaltRom) {
      const std::size_t offset = address - kHaltRom;
      value = word(monitor_[offset], monitor_[offset + 1]);
      return true;
    }
    return false;
  }
  bool read_user(std::uint16_t address, std::uint16_t& value) {
    if (address >= kRegisters) {
      return read_register(address, value);
    }
    debug_.ram_access(address, false);
    value = word(ram_[address], ram_[address + std::size_t{1}]);
    return true;
  }
  bool read_register(std::uint16_t address, std::uint16_t& value) {
    value = 0;
    if ((address & 0xFFF8) == kConsoleRegisters) {
      value = console_.read(address & 6);
      return true;
    }
    if (has_graphics_ && (address & 0xFFF8) == kGraphicsRegisters) {
      value = graphics_.read(address & 6, beam());
      return true;
    }
    if (address == kDiskControl || address == kDiskData) {
      disks_.catch_up(clock_ / kDiskDivider);
      value = address == kDiskControl ? disks_.controller().read_control() : disks_.controller().read_data();
      return true;
    }
    return false;
  }

  bool write(std::uint16_t address, bool halt, std::uint8_t value) {
    if (halt) {
      if (address >= kRegisters) {
        halt_ram_[static_cast<std::size_t>(address - kRegisters)] = value;
      }
      return address >= kRegisters;
    }
    if (address < kRegisters) {
      debug_.ram_access(address, true);
      ram_[address] = value;
      return true;
    }
    debug_.port_write(address, value);
    return write_register(address, value);
  }
  // A word is written as its low byte and then its high one, which suits every register but the disks'.
  bool write_register(std::uint16_t address, std::uint8_t value) {
    const bool high = (address & 1) != 0;
    if ((address & 0xFFF8) == kConsoleRegisters) {
      if (!high) {
        console_.write(address & 6, value, clock_);
      }
      return true;
    }
    if (has_graphics_ && (address & 0xFFF8) == kGraphicsRegisters) {
      if (high) {
        graphics_.write_high(address & 6, value);
      } else {
        graphics_.write_low(address & 6, value);
      }
      return true;
    }
    if (address == kDiskControl) { // its low byte has all but the high address bits
      write_disk(kDiskControl, value);
      return true;
    }
    return (address & 0xFFFC) == (kDiskControl & 0xFFFC);
  }
  void write_disk(std::uint16_t address, std::uint16_t value) {
    debug_.port_write(address, static_cast<std::uint8_t>(value & 0xFF));
    disks_.catch_up(clock_ / kDiskDivider);
    if (address == kDiskControl) {
      disks_.controller().write_control(value);
    } else {
      disks_.controller().write_data(value);
    }
  }
  // 176646: the beam's place, of which programs use that it changes.
  [[nodiscard]] std::uint16_t beam() const {
    constexpr int kLines = 308;
    constexpr int kColumns = 1000;
    constexpr int kLineShift = 11;
    const std::int64_t dot = std::int64_t{frame_cycle_} * kLines * kColumns / kFrameClocks;
    return static_cast<std::uint16_t>(((dot / kColumns) << kLineShift) | (dot % kColumns));
  }

  // ---- interrupts ----
  [[nodiscard]] std::uint8_t requests() const {
    const bool vectored =
        console_.receiver_interrupt() || console_.sender_interrupt() || disks_.controller().interrupt();
    return static_cast<std::uint8_t>((halt_request_ ? devices::kVm2Halt : 0) |
                                     (timer_event_ ? devices::kVm2Event : 0) | (vectored ? devices::kVm2Vectored : 0));
  }
  std::uint16_t take(devices::K1801Vm2Request request) {
    debug_.interrupt();
    if (request == devices::kVm2Event) {
      timer_event_ = false;
      return 0;
    }
    if (request != devices::kVm2Vectored) {
      return 0;
    }
    if (disks_.controller().interrupt()) {
      disks_.controller().take_interrupt();
      return kDiskVector;
    }
    if (console_.receiver_interrupt()) {
      console_.take_receiver_interrupt();
      return kReceiverVector;
    }
    console_.take_sender_interrupt();
    return kSenderVector;
  }

  // ---- devices::KmdHost ----
  bool kmd_read(std::uint32_t address, std::uint16_t& value) override {
    if (address >= kRamSize) {
      return false;
    }
    value = word(ram_[address], ram_[address + 1]);
    return true;
  }
  bool kmd_write(std::uint32_t address, std::uint16_t value) override {
    if (address >= kRamSize) {
      return false;
    }
    ram_[address] = static_cast<std::uint8_t>(value & 0xFF);
    ram_[address + 1] = static_cast<std::uint8_t>(value >> 8);
    return true;
  }

  // ---- the picture ----
  void draw() {
    std::fill(dots_.begin(), dots_.end(), std::uint8_t{0});
    if (!graphics_.hides_text()) {
      terminal_.draw(std::span(dots_).subspan(static_cast<std::size_t>(kTextTop) * kWidth), kWidth,
                     static_cast<std::uint64_t>(clock_ / kFrameClocks));
    }
    if (graphics_.shown()) {
      graphics_.draw(dots_, kWidth);
    }
    constexpr std::uint32_t kBlack = 0xFF000000u;
    std::ranges::transform(dots_, framebuffer_.begin(),
                           [this](std::uint8_t dot) { return dot != 0 ? ink_ : kBlack; });
  }

  // ---- for the debugger ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (cpu_.halt_mode()) {
      if (address >= kRegisters) {
        return halt_ram_[static_cast<std::size_t>(address - kRegisters)];
      }
      return address >= kHaltRom ? monitor_[static_cast<std::size_t>(address - kHaltRom)] : std::uint8_t{0xFF};
    }
    return address < kRamSize ? ram_[address] : std::uint8_t{0xFF};
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"dvk"}; }

  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kHaltRamSize> halt_ram_{};
  std::vector<std::uint8_t> monitor_;
  const std::uint16_t start_;
  const bool timer_on_;
  const bool has_graphics_;

  Bus bus_{*this};
  Processor cpu_;
  dvk::Console console_{std::int64_t{kClockHz} * kCharacterBits / kLineSpeed};
  dvk::Terminal terminal_;
  dvk::Graphics graphics_;
  dvk::Keyboard keyboard_;
  dvk::KmdStation disks_;
  SlotBay bay_;
  Pdp11Debug<Processor> debug_;

  std::size_t halt_button_ = 0;
  std::int64_t next_key_ = 0; // when the keyboard's line is free
  bool timer_event_ = false;
  bool halt_request_ = false;
  bool halt_held_ = false;

  std::uint32_t ink_ = 0;
  std::vector<std::uint8_t> dots_ = std::vector<std::uint8_t>(static_cast<std::size_t>(kWidth) * kHeight);
  std::vector<std::uint32_t> framebuffer_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(kWidth) * kHeight, 0xFF000000u);

  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain halt_ram_domain_{"HALT RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain monitor_domain_{"ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain text_domain_{"Terminal", std::span<std::uint8_t>{}};
  ByteSpanDomain graphics_domain_{"Graphics", std::span<std::uint8_t>{}};
};

class DvkFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"dvk",
                                "",
                                "DVK",
                                "DVK",
                                "Vitrine contributors",
                                "Soviet desktop computers compatible with the PDP-11. The DVK-1 has a separate "
                                "terminal, with BASIC or FOCAL in ROM. The DVK-2 adds two 8-inch drives. The DVK-3 has "
                                "a faster processor, two 800K drives and 400 x 286 graphics. They run RT-11.",
                                "Elektronika",
                                1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Soviet 1801VM2 (DEC PDP-11), 8 MHz; an 8080 in the terminal",
         "terminal card, 80x24 characters; graphics card, 400x286 in one colour", "", "56K",
         "floppy disk (KMD, 800K)"},
        {"dvk-1|dvk-2", "Soviet 1801VM1 (DEC PDP-11), 5 MHz; the terminal's own of TTL chips",
         "15IE-00-013 terminal, 80x24 characters", "a beeper in the terminal", "56K", ""},
        {"dvk-1", "", "", "", "", "BASIC or FOCAL in ROM"},
        {"dvk-2", "", "", "", "", "8-inch floppy disk (RX01, 256K); BASIC or FOCAL in ROM"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine.", dvk::kModel3,
                      {{dvk::kModel1, "DVK-1"}, {dvk::kModel2, "DVK-2"}, {dvk::kModel3, "DVK-3"}});
      schema.add_enum("start", "At power-on",
                      "The switches on the processor's board: start the disk in drive A, waiting for one, start the "
                      "language in ROM, or stop in the console.",
                      "disk",
                      {{"disk", "Start the disk"}, {"rom", "Start the language in ROM"}, {"console", "Console"}});
      schema.option_models("start", "disk", {dvk::kModel2, dvk::kModel3});
      schema.option_models("start", "rom", {dvk::kModel1, dvk::kModel2});
      schema
          .add_enum("rom", "Language in ROM",
                    "It takes the place of 8K of the memory, which RT-11 then can't use: leave it out to start a disk.",
                    "none",
                    {{"basic", "BASIC"}, {"focal", "FOCAL"}, {"none", "None"}})
          .for_models({dvk::kModel1, dvk::kModel2});
      schema.add_bool("timer", "50 Hz timer",
                      "The switch for the clock's interrupts. BASIC in ROM needs it off: "
                      "its own code lies at their vector.",
                      true);
      schema.add_bool("graphics", "Graphics card", "The KGD, 400x286 dots over the text.", true)
          .for_models({dvk::kModel3});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_enum("phosphor", "Phosphor", "The monitor's colour.", "green",
                      {{"green", "Green"}, {"white", "White"}});
      schema.add_int("volume", "Beeper volume", "The beeper in the terminal.", 50, 0, 100)
          .for_models({dvk::kModel1, dvk::kModel2});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kList = {
        {dvk::kMonitorRom,
         "MC1201.02 console and boot ROM (K1801RE2-279)",
         true,
         {{"d4e54a607bac99661b58cef4e87e8036851c5452", kMonitorSize, "K1801RE2-279"}}},
        {dvk::kTerminalRom0,
         "KSM terminal, first ROM",
         true,
         {{"20f8f95119bc7fc6e0f16c67864e339a86edb44d", 0x800, "KSM D32"}}},
        {dvk::kTerminalRom1,
         "KSM terminal, second ROM",
         true,
         {{"1f4f82c2f88f1e8615ec02076559dc606497e654", 0x800, "KSM D33"}}},
        {dvk::kTerminalFont,
         "KSM terminal, characters",
         true,
         {{"c7871a96f135db05c3c8d718fbdf1728e22e72b7", 0x800, "KSM D31"}}},
        {dvk::kFirstMonitorRom,
         "MC1201.01 console and boot ROM (K1801RE2-000), for the DVK-1 and DVK-2",
         false,
         {{"8603c99d99237d3dec4a022118f4ad0af358e899", kMonitorSize, "K1801RE2-000"}}},
        {dvk::kIe15Rom,
         "15IE-00-013 terminal, program, for the DVK-1 and DVK-2",
         false,
         {{"5ac4159fbb1c3b81445605e26cd97a713ae12b5f", dvk::Ie15Terminal::kProgramSize, "five chips, the later one"},
          {"2b72dc0594e38a528400cd25aed0c47e0c432895", dvk::Ie15Terminal::kProgramSize, "six chips, the earlier one"}}},
        {dvk::kIe15Font,
         "15IE-00-013 terminal, characters, for the DVK-1 and DVK-2",
         false,
         {{"6af9fb75f5375943d5c0ce9ed408e0fb4621b17e", dvk::Ie15Terminal::kCharactersSize, "15IE characters"}}},
        {dvk::kBasicRom,
         "BASIC in ROM (013), for the DVK-1 and DVK-2",
         false,
         {{"f5914b62061674c44dd281ccc829eb1e347faa38", kMonitorSize, "BASIC 013"}}},
        {dvk::kFocalRom,
         "FOCAL in ROM (058), for the DVK-1 and DVK-2",
         false,
         {{"4475ec055ceb45d368e1494af020049f2d2d0bd7", kMonitorSize, "FOCAL 058"}}}};
    return kList;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = dvk::Ie15Keyboard::bindings();
    for (const auto& [control, host] : dvk::Keyboard::bindings()) {
      bindings[control] = host;
    }
    return bindings;
  }

  std::vector<std::string> per_model_sync_keys() const override { return {"rom", "start", "timer"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    if (model == dvk::kModel1) {
      return {{"rom", SettingValue(std::string("basic"))},
              {"start", SettingValue(std::string("rom"))},
              {"timer", SettingValue(false)}};
    }
    return {};
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    if (params.sync_settings.get_string("model") != dvk::kModel3) {
      return dvk::create_dvk1(params);
    }
    return std::make_unique<Dvk>(params);
  }
};

} // namespace

const emu::CoreFactory& dvk_factory() {
  static const DvkFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
