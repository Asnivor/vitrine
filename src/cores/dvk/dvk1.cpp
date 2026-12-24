// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The DVK-1 and DVK-2: the MC1201.01 with the 1801VM1 and 56K, and the 15IE terminal beside it. The DVK-1 has BASIC or
// FOCAL in a ROM; the DVK-2 has two 8-inch drives too.
//
//   000000 RAM              140000 the ROM of a language, in place of 8K of the RAM
//   160000 the console's program, in ROM; two bits of 177716 say how much of it answers, and 173000, which starts a
//          disk, always does
//   177170 the disks        177560 the line to the terminal
//   177600 RAM of the console's own
//   177716 bits 0 and 1 are the switches that say what to do at power-on

#include "cores/dvk/dvk1.h"

#include "cores/dvk/console.h"
#include "cores/dvk/disks.h"
#include "cores/dvk/ie15.h"
#include "cores/dvk/ie15_keyboard.h"
#include "cores/dvk/roms.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/pdp11_debug.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/k1801vm1/k1801vm1.h"
#include "devices/sound/beeper/one_bit_beeper.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::dvk {
namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 10'000'000; // the half clocks of the processor's 5 MHz
constexpr int kFrameClocks = kClockHz / 50;
constexpr int kDiskDivider = 10; // the disks are timed at 1 MHz
constexpr int kLineSpeed = 9600;
constexpr int kCharacterBits = 10;

constexpr std::size_t kRamSize = 0160000;
constexpr std::size_t kRomSize = 020000;
constexpr std::size_t kConsoleRamSize = 0100;

constexpr std::uint16_t kLanguage = 0140000;
constexpr std::uint16_t kMonitor = 0160000;
constexpr std::uint16_t kMonitorSecond = 0164000; // the second part, that another bit switches
constexpr std::uint16_t kLoader = 0173000;
constexpr std::uint16_t kLoaderEnd = 0174000;
constexpr std::uint16_t kDisks = 0177170;
constexpr std::uint16_t kConsoleRegisters = 0177560;
constexpr std::uint16_t kConsoleRam = 0177600;
constexpr std::uint16_t kConsoleRamEnd = 0177700;
constexpr std::uint16_t kOutputRegister = 0177714;
constexpr std::uint16_t kSystemRegister = 0177716;

// 177716: where the processor starts, and which of the console's ROM answers.
constexpr std::uint16_t kStartAddress = 0160000;
constexpr std::uint16_t kFirstPart = 0000004;
constexpr std::uint16_t kAllParts = 0000010;
constexpr std::uint16_t kWritable = 0000374;

constexpr std::uint16_t kStartConsole = 1;
constexpr std::uint16_t kStartDisk = 2;
constexpr std::uint16_t kStartLanguage = 3;

constexpr std::uint16_t kReceiverVector = 0060;
constexpr std::uint16_t kSenderVector = 0064;
constexpr std::uint16_t kDiskVector = 0264;

std::vector<std::uint8_t> load_language(const CoreCreateParams& params) {
  const std::string which = params.sync_settings.get_string("rom");
  if (which == "none") {
    return {};
  }
  return load_rom(params, which == "focal" ? kFocalRom : kBasicRom, kRomSize);
}

// The switches. A DVK-1 has no disk to start, and a machine without a language can only start in the console.
std::uint16_t switches(const CoreCreateParams& params, bool disks, bool language) {
  const std::string start = params.sync_settings.get_string("start");
  if (start == "disk" && disks) {
    return kStartDisk;
  }
  return start != "console" && language ? kStartLanguage : kStartConsole;
}

class Dvk1 final : public MachineBase, private OnScreenKeyboard {
  using Processor = devices::K1801Vm1<Dvk1>;
  friend Processor;

public:
  explicit Dvk1(const CoreCreateParams& params)
      : MachineBase("DVK", kClockHz, kFrameClocks), monitor_(load_rom(params, kFirstMonitorRom, kRomSize)),
        language_(load_language(params)), has_disks_(params.sync_settings.get_string("model") == kModel2),
        switches_(switches(params, has_disks_, !language_.empty())),
        timer_on_(params.sync_settings.get_bool("timer")), cpu_(*this),
        terminal_(load_rom(params, kIe15Rom, Ie15Terminal::kProgramSize),
                  load_rom(params, kIe15Font, Ie15Terminal::kCharactersSize)),
        keyboard_(controller_), disks_(kClockHz / kDiskDivider),
        debug_(cpu_, "1801VM1", [this](std::uint16_t address) { return peek(address); }) {
    halt_button_ = controller_.add_button("Halt", "Power");
    add_power_buttons();

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    monitor_domain_.rebind(std::span<std::uint8_t>(monitor_));
    language_domain_.rebind(std::span<std::uint8_t>(language_));
    text_domain_.rebind(terminal_.memory());
    add_domain(ram_domain_);
    add_domain(monitor_domain_);
    if (!language_.empty()) {
      add_domain(language_domain_);
    }
    add_domain(text_domain_);
    if (has_disks_) {
      disks_.attach(bay_);
      offer<MediaBay>(bay_);
      offer<DriveActivity>(disks_);
      offer<DiskInfo>(disks_);
    }
    offer<OnScreenKeyboard>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input, terminal_.latin());
    terminal_.set_setup(keyboard_.setup());
    polled_ = true; // the terminal looks at its keyboard all the time
    const bool halt = input.pressed(halt_button_);
    halt_request_ = halt && (halt_request_ || !halt_held_); // the console itself holds the request up
    halt_held_ = halt;
    timer_event_ = timer_event_ || timer_on_;
    while (frame_cycle_ < frame_cycles_) {
      cpu_.step();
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
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("dvk1", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("console_ram", std::span(console_ram_));
      archive.sync("system", system_);
      archive.sync("output", output_);
      archive.sync("timer_event", timer_event_);
      archive.sync("halt_request", halt_request_);
      archive.sync("halt_held", halt_held_);
      cpu_.sync_state(archive);
      console_.sync_state(archive);
      terminal_.sync_state(archive);
      keyboard_.sync_state(archive);
      beeper_.sync_state(archive);
      if (has_disks_) {
        disks_.sync_state(archive);
      }
    });
    if (archive.is_reading()) {
      draw();
    }
  }

private:
  static constexpr int kWidth = Ie15Terminal::kWidth;
  static constexpr int kHeight = Ie15Terminal::kHeight;
  static constexpr int kVirtualWidth = kHeight * 4 / 3;

  enum class Place : std::uint8_t { Ram, Language, Monitor, ConsoleRam, Console, Disks, Select, Nothing };

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    console_ram_.fill(0);
    output_ = 0;
    terminal_.power_on();
    keyboard_.reset();
    reset_requests();
    cpu_.power_on();
    catch_up(cpu_.time());
  }
  // The processor's; the terminal goes on.
  void reset_line() override {
    reset_requests();
    cpu_.restart();
    catch_up(cpu_.time());
  }
  void reset_requests() {
    system_ = static_cast<std::uint16_t>(kStartAddress | kFirstPart | switches_);
    timer_event_ = false;
    halt_request_ = false;
  }

  // ---- time ----
  void catch_up(std::int64_t time) {
    if (time > clock_) {
      advance_clock(static_cast<int>(time - clock_));
    }
    if (terminal_.takes_key()) {
      if (const int key = keyboard_.next(); key >= 0) {
        terminal_.receive_key(static_cast<std::uint16_t>(key));
      }
    }
    terminal_.run_to(clock_ * Ie15Terminal::kFrameClocks / kFrameClocks);
    beeper_.set_level(synth_, sound_time(), terminal_.sound());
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

  // ---- the bus ----
  [[nodiscard]] Place place_of(std::uint16_t address) const {
    if (address < kLanguage || (address < kMonitor && language_.empty())) {
      return Place::Ram;
    }
    if (address < kMonitor) {
      return Place::Language;
    }
    if (address < kLoaderEnd) {
      const bool answers = address >= kLoader || (system_ & kAllParts) != 0 ||
                           (address < kMonitorSecond && (system_ & kFirstPart) != 0);
      return answers ? Place::Monitor : Place::Nothing;
    }
    if (address >= kConsoleRam && address < kConsoleRamEnd) {
      return Place::ConsoleRam;
    }
    if ((address & 0xFFF8) == kConsoleRegisters) {
      return Place::Console;
    }
    if (has_disks_ && (address & 0xFFFC) == kDisks) {
      return Place::Disks;
    }
    return (address & 0xFFFC) == kOutputRegister ? Place::Select : Place::Nothing;
  }

  // ---- what K1801Vm1 asks ----
  [[nodiscard]] std::int64_t read_reply(std::uint16_t address, std::int64_t strobe) const {
    return place_of(address) != Place::Nothing ? strobe + Processor::kReadAtOnce : devices::kK1801NoReply;
  }
  [[nodiscard]] std::int64_t write_reply(std::uint16_t address, std::int64_t strobe) const {
    const Place place = place_of(address);
    const bool answers = place != Place::Nothing && place != Place::Language && place != Place::Monitor;
    return answers ? strobe + Processor::kWriteAtOnce : devices::kK1801NoReply;
  }
  std::uint16_t read_word(std::uint16_t address, std::int64_t time) {
    catch_up(time);
    const auto even = static_cast<std::uint16_t>(address & 0xFFFE);
    switch (place_of(even)) {
    case Place::Ram:
      debug_.ram_access(even, false);
      return word(peek(even), peek(static_cast<std::uint16_t>(even + 1)));
    case Place::Console:
      return console_.read(even & 6);
    case Place::Disks:
      disks_.catch_up(clock_ / kDiskDivider);
      return even == kDisks ? disks_.controller().read_control() : disks_.controller().read_data();
    default:
      return word(peek(even), peek(static_cast<std::uint16_t>(even + 1)));
    }
  }
  void write_word(std::uint16_t address, std::uint16_t value, std::int64_t time) {
    catch_up(time);
    const auto even = static_cast<std::uint16_t>(address & 0xFFFE);
    switch (place_of(even)) {
    case Place::Ram:
    case Place::ConsoleRam:
      store(even, static_cast<std::uint8_t>(value & 0xFF));
      store(static_cast<std::uint16_t>(even + 1), static_cast<std::uint8_t>(value >> 8));
      break;
    default:
      write_register(even, value);
      break;
    }
  }
  void write_byte(std::uint16_t address, std::uint8_t value, std::int64_t time) {
    catch_up(time);
    const Place place = place_of(address);
    if (place == Place::Ram || place == Place::ConsoleRam) {
      store(address, value);
    } else if ((address & 1) == 0) { // the registers have nothing to be written in their high bytes
      write_register(address, value);
    }
  }
  [[nodiscard]] std::uint8_t interrupt_requests(std::int64_t time) {
    catch_up(time);
    const bool vectored =
        console_.receiver_interrupt() || console_.sender_interrupt() || disks_.controller().interrupt();
    return static_cast<std::uint8_t>((halt_request_ ? devices::kK1801Halt : 0) |
                                     (timer_event_ ? devices::kK1801Radial2 : 0) |
                                     (vectored ? devices::kK1801Vectored : 0));
  }
  std::uint16_t take_interrupt(devices::K1801Vm1Request request, std::int64_t time) {
    catch_up(time);
    debug_.interrupt();
    if (request == devices::kK1801Halt) {
      halt_request_ = false;
      return 0;
    }
    if (request == devices::kK1801Radial2) {
      timer_event_ = false;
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
  void bus_reset(std::int64_t time) {
    catch_up(time);
    console_.reset();
    disks_.catch_up(clock_ / kDiskDivider);
    disks_.controller().reset();
  }
  void instruction(std::uint16_t pc) { debug_.instruction(pc); }

  static std::uint16_t word(std::uint8_t low, std::uint8_t high) {
    return static_cast<std::uint16_t>(low | (high << 8));
  }

  void store(std::uint16_t address, std::uint8_t value) {
    if (address >= kConsoleRam) {
      console_ram_[static_cast<std::size_t>(address - kConsoleRam)] = value;
      return;
    }
    debug_.ram_access(address, true);
    ram_[address] = value;
  }
  void write_register(std::uint16_t address, std::uint16_t value) {
    debug_.port_write(address, static_cast<std::uint8_t>(value & 0xFF));
    switch (place_of(address)) {
    case Place::Console:
      console_.write(address & 6, value, clock_);
      break;
    case Place::Disks:
      disks_.catch_up(clock_ / kDiskDivider);
      if (address == kDisks) {
        disks_.controller().write_control(value);
      } else {
        disks_.controller().write_data(static_cast<std::uint8_t>(value & 0xFF));
      }
      break;
    case Place::Select:
      if (address == kSystemRegister) {
        system_ = static_cast<std::uint16_t>((system_ & ~kWritable) | (value & kWritable));
      } else {
        output_ = value;
      }
      break;
    default:
      break;
    }
  }

  // The memories' bytes, for the bus and for the debugger. The registers aren't read here: that can change them.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    switch (place_of(address)) {
    case Place::Ram:
      return ram_[address];
    case Place::Language:
      return language_[static_cast<std::size_t>(address - kLanguage)];
    case Place::Monitor:
      return monitor_[static_cast<std::size_t>(address - kMonitor)];
    case Place::ConsoleRam:
      return console_ram_[static_cast<std::size_t>(address - kConsoleRam)];
    case Place::Select: {
      const std::uint16_t value = address >= kSystemRegister ? system_ : output_;
      return static_cast<std::uint8_t>((address & 1) != 0 ? value >> 8 : value & 0xFF);
    }
    default:
      return 0;
    }
  }

  // ---- the picture ----
  void draw() {
    constexpr std::uint32_t kBlack = 0xFF000000u;
    terminal_.draw(dots_);
    std::ranges::transform(dots_, framebuffer_.begin(),
                           [this](std::uint8_t dot) { return dot != 0 ? ink_ : kBlack; });
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"ie15"}; }

  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kConsoleRamSize> console_ram_{};
  std::vector<std::uint8_t> monitor_;
  std::vector<std::uint8_t> language_;
  const bool has_disks_;
  const std::uint16_t switches_;
  const bool timer_on_;
  std::uint16_t system_ = 0; // 177716
  std::uint16_t output_ = 0; // 177714

  Processor cpu_;
  Console console_{std::int64_t{kClockHz} * kCharacterBits / kLineSpeed};
  Ie15Terminal terminal_;
  Ie15Keyboard keyboard_;
  DxStation disks_;
  SlotBay bay_;
  Pdp11Debug<Processor> debug_;
  devices::OneBitBeeper beeper_{"terminal"};

  std::size_t halt_button_ = 0;
  bool timer_event_ = false;
  bool halt_request_ = false;
  bool halt_held_ = false;

  std::uint32_t ink_ = 0;
  std::vector<std::uint8_t> dots_ = std::vector<std::uint8_t>(static_cast<std::size_t>(kWidth) * kHeight);
  std::vector<std::uint32_t> framebuffer_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(kWidth) * kHeight, 0xFF000000u);

  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain monitor_domain_{"ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain language_domain_{"Language ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain text_domain_{"Terminal", std::span<std::uint8_t>{}};
};

} // namespace

std::unique_ptr<Core> create_dvk1(const CoreCreateParams& params) { return std::make_unique<Dvk1>(params); }

} // namespace vitrine::cores::dvk
