// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Robotron Z 1013 (1985, VEB Robotron-Elektronik Riesa): a single-board computer sold as a kit. A Z80 (U880), a
// PIO, 1K to 64K of RAM, a 2K or 4K monitor at &F000 and a 32x32 character display; the keyboard is a membrane of 32
// keys. There is no sound chip: programs click the cassette output.
//
//   &0000-   RAM (16K, 1K or 64K by model)
//   &EC00    the screen, 1K
//   &F000    the monitor
//   port 0-3   the PIO: A is the user port, B0-B3 the keyboard's rows, B4 its half, B6 tape in, B7 tape out
//   port 4     the 64-character board of J. Peters, where fitted
//   port 8     the keyboard's column
//
// Written from the board's schematics and the monitors' code. See docs/z1013.md.

#include "cores/z1013/z1013.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/shared/z80_tape_skip.h"
#include "cores/z1013/headersave.h"
#include "cores/z1013/keyboard.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

// The machine's clock is counted at 4 MHz, which all the CPU speeds divide (1, 2 and, with the 64-character board, 4).
constexpr int kTickHz = 4'000'000;
constexpr int kTicksPerMicrosecond = kTickHz / 1'000'000;

// The picture (the schematic's sheet 4): 64 us lines from a counter of 512 dots at 8 MHz, and 302 lines, where the
// decoded count resets the line counter. The sync pulses are at dots 352-383 and in lines 270 and 271.
constexpr int kLineMicroseconds = 64;
constexpr int kLines = 302;
constexpr int kFrameTicks = kLines * kLineMicroseconds * kTicksPerMicrosecond;
constexpr int kLineTicks = kLineMicroseconds * kTicksPerMicrosecond;
// What a television shows of it: 52 us from 10.5 us after the line sync's edge, and all but the 23 lines after the
// frame sync's.
constexpr int kLeftBorder = 76;   // dots at 8 MHz before the text
constexpr int kVisibleDots = 416; // 52 us
constexpr int kTopBorder = 9;
constexpr int kVisibleLines = kLines - 23;
constexpr int kTextLines = 256;
constexpr int kVirtualWidth = 384; // 416 dots at 8 MHz are this many square pixels of a 7.375 MHz PAL line
// The 64-character mode of Peters's board runs the same lines from 12 MHz.
constexpr int kWideNumerator = 3;
constexpr int kWideDenominator = 2;
// Its text runs to 1.3 us before the line sync, so the monitor's picture is moved left until all of it shows.
constexpr int kWideLeftBorder = 88;
constexpr int kMaxVisibleDots = kVisibleDots * kWideNumerator / kWideDenominator;

constexpr std::uint16_t kScreenBase = 0xEC00;
constexpr std::uint16_t kScreenEnd = 0xF000;
constexpr std::uint16_t kRomBase = 0xF000;
constexpr std::uint16_t kDefaultModuleBase = 0xC000;
constexpr std::size_t kScreenSize = 1024;
constexpr std::size_t kFontSize = 2048;
constexpr std::size_t kMaxModule = kScreenBase - kDefaultModuleBase;

// A CPU access to the screen memory takes the picture's address away; a monoflop of 1.5 kOhm and 2.2 nF then holds
// the beam dark, about 3 us.
constexpr int kBlankTicks = 3 * kTicksPerMicrosecond;

// The 64-character board's port 4.
constexpr std::uint8_t kPetersRomOff = 0x10;
constexpr std::uint8_t kPetersSecondFont = 0x20;
constexpr std::uint8_t kPetersDoubleSpeed = 0x40;
constexpr std::uint8_t kPetersWide = 0x80;

constexpr std::uint8_t kTapeIn = 0x40;
constexpr std::uint8_t kTapeOut = 0x80;
constexpr std::uint8_t kKeyboardHalf = 0x10;
constexpr std::uint8_t kUserPortSound = 0x80;

constexpr std::uint32_t kWhite = 0xFFFFFFFFu;
constexpr std::uint32_t kBlack = 0xFF000000u;

// A program put straight into memory waits until the monitor is up.
constexpr int kProgramWaitFrames = 60;
constexpr std::uint16_t kMonitorStack = 0x00B0;

// The monitors' wait for an edge (&F4C6 in 2.02 and its copies): IN A,(2); XOR B; BIT 6,A; JR Z.
constexpr std::array<std::uint8_t, 7> kEdgeWait = {0xDB, 0x02, 0xA8, 0xCB, 0x77, 0x28, 0xF9};
constexpr std::array<Z80TapeSkip::PollLoop, 1> kPollLoops = {{{kEdgeWait, 11 + 4 + 8 + 12, 5}}};

// The loader finds its leader over seven half waves (6 ms, twice that at 1 MHz) between such waits.
constexpr std::int64_t kLoaderWindow = 20 * 1000 * kTicksPerMicrosecond;

// The joysticks: contacts to ground on the user port's inputs.
enum class JoystickWiring {
  None,
  Low,  // left, right, down, up, fire on bits 0-4, the rest of the port grounded; two sticks chosen by bits 5 and 6
  High, // down (or fire), left, right, up on bits 4-7
};
enum StickContact { kLeft, kRight, kDown, kUp, kFire, kStickContacts };
constexpr const char* kStickNames[kStickContacts] = {"Left", "Right", "Down", "Up", "Fire"};

struct ModelInfo {
  const char* id;
  int cpu_mhz;
  const char* ram; // the setting's default, in K
  const char* monitor;
};
constexpr ModelInfo kModels[] = {
    {"Z1013.01", 1, "16", "2.02"},
    {"Z1013.12", 2, "1", "2.02"},
    {"Z1013.16", 2, "16", "2.02"},
    {"Z1013.64", 2, "64", "A.2"},
};

struct MonitorInfo {
  const char* id;
  const char* label;
  const char* firmware;
  std::size_t size;
  const char* keyboard; // the keyboard it reads
  KnownDump dump;
};
const std::vector<MonitorInfo>& monitors() {
  static const std::vector<MonitorInfo> kMonitors = {
      {"2.02",
       "Monitor 2.02 (membrane keyboard)",
       "z1013.mon_202",
       2048,
       "membrane",
       {"c3a45ea5cc4da2b7c270068ba1e2d75916960709", 2048, "Monitor 2.02"}},
      {"A.2",
       "Monitor A.2 (8x8 typewriter keyboard)",
       "z1013.mon_a2",
       2048,
       "8x8",
       {"97e158f589198cb96aae1567ee0aa6e47824027e", 2048, "Monitor A.2"}},
      {"JM",
       "J. Müller's Z1013-OS, 1992 (membrane keyboard)",
       "z1013.mon_jm",
       2048,
       "membrane",
       {"b52ccb557c41c96bace7db4c4f5031a0cd736168", 2048, "Z1013-OS, J. Müller 1990-1992"}},
      {"K7659",
       "Brosig 2.028 for the K7659 keyboard",
       "z1013.mon_k7659",
       4096,
       "k7659",
       {"0bcd20338cf0706b384f40901b7f8498c6f6c320", 4096, "Z1013+K7659/2.028 RB"}},
      {"K7652",
       "Brosig 2.028 for the K7652 keyboard",
       "z1013.mon_k7652",
       4096,
       "k7652",
       {"f0847399502b38a73ad26b38ee2d85ba04ab85ec", 4096, "Z1013+K7652/2.028 RB"}},
      {"K7669",
       "Brosig 2.028 for the K7669 keyboard",
       "z1013.mon_k7669",
       4096,
       "k7669",
       {"0b8500320d464469868a6b48db31105f34710c41", 4096, "Z1013+ALPHA/2.028 RB"}},
      {"S6009",
       "Brosig 2.028 for the S6009 keyboard",
       "z1013.mon_s6009",
       4096,
       "s6009",
       {"ce2e69af5378d39284e8b3be23da50416a0b0fbe", 4096, "Z1013+S6009/2.028 RB"}},
  };
  return kMonitors;
}

template <class Table>
const auto& find_by_id(const Table& table, const std::string& id) {
  const auto it = std::find_if(std::begin(table), std::end(table), [&](const auto& entry) { return entry.id == id; });
  if (it == std::end(table)) {
    throw std::runtime_error("Z 1013: no such option: " + id);
  }
  return *it;
}

class Z1013;

struct Link {
  Z1013* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

class Z1013 final : public Core, private MemoryDomains, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Z1013(const CoreCreateParams& params)
      : model_(find_by_id(kModels, params.sync_settings.get_string("model"))),
        monitor_(find_by_id(monitors(), params.sync_settings.get_string("monitor"))), cpu_(Link{this}),
        controller_("Robotron Z 1013"), keyboard_(controller_, z1013::keyboard_kind(monitor_.keyboard)),
        cassette_(
            {"z80", "z13", "tap"},
            [this](std::span<const std::uint8_t> image, std::string_view name) {
              return z1013::tape_blocks(z1013::read_program(image, name), model_.cpu_mhz);
            },
            clock_, kTickHz),
        program_slot_(
            {"program", "Program (straight into memory)", {"z80", "z13", "tap"}, false},
            [](std::span<const std::uint8_t> image, const std::string& name) {
              try {
                static_cast<void>(z1013::read_program(image, name));
              } catch (const devices::TapeFormatError& error) {
                throw std::runtime_error(error.what());
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string& name, bool restored) {
              set_program(image, name, restored);
            }),
        module_slot_(
            {"rom", "ROM module", {"rom", "bin"}, true},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.empty() || image.size() > kMaxModule) {
                throw std::runtime_error("A ROM module holds up to 11K, from &C000 to the screen");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool) {
              module_.assign(image.begin(), image.end());
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    const auto load = [&](const char* id, std::size_t size) {
      const auto data = params.firmware ? params.firmware(id) : std::nullopt;
      if (!data || data->size() != size) {
        throw std::runtime_error(std::string("The Z 1013 needs its firmware (") + id + "): see the firmware manager.");
      }
      return *data;
    };
    rom_ = load(monitor_.firmware, monitor_.size);
    font_ = load("z1013.font", kFontSize);
    peters_fitted_ = sync.get_bool("peters");
    if (peters_fitted_) {
      second_font_ = load("z1013.font2", kFontSize);
    } else {
      second_font_ = font_;
    }
    ram_.resize(static_cast<std::size_t>(std::stoi(sync.get_string("ram"))) * 1024);
    const std::string joysticks = sync.get_string("joysticks");
    wiring_ = joysticks == "low"    ? JoystickWiring::Low
              : joysticks == "high" ? JoystickWiring::High
                                    : JoystickWiring::None;
    accelerate_ = sync.get_bool("accelerate");

    const int sticks = wiring_ == JoystickWiring::Low ? 2 : wiring_ == JoystickWiring::High ? 1 : 0;
    for (int stick = 0; stick < sticks; ++stick) {
      for (const char* contact : kStickNames) {
        stick_buttons_.push_back(controller_.add_button("P" + std::to_string(stick + 1) + " " + contact, "Joystick"));
      }
    }
    cassette_.add_buttons(controller_);
    reset_button_ = controller_.add_button("Reset", "Power");
    power_button_ = controller_.add_button("Power", "Power");

    cassette_.set_slot_number(bay_.attach(cassette_));
    bay_.attach(program_slot_);
    bay_.attach(module_slot_);

    pio_.int_callback = [this](bool) { cpu_.FlagI = pio_.interrupt_request(); };
    pio_.in_pa = [this] { return user_port(); };
    pio_.in_pb = [this] { return port_b_pins(); };
    pio_.out_pa = [this](std::uint8_t value) {
      user_port_out_ = value;
      user_port_driven_ = true;
      update_sound();
    };
    pio_.out_pb = [this](std::uint8_t value) {
      port_b_out_ = value;
      cassette_.output((value & kTapeOut) != 0);
      update_sound();
    };

    synth_.set_rates(kTickHz, kAudioSampleRate);
    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    font_domain_.rebind(std::span<std::uint8_t>(font_));
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    const bool power = input.pressed(power_button_);
    const bool reset = input.pressed(reset_button_);
    if (power && !power_held_) {
      power_on();
    } else if (reset && !reset_held_) {
      reset_line();
    }
    power_held_ = power;
    reset_held_ = reset;
    keyboard_.sample(input);
    cassette_.sample(input);
    for (std::size_t index = 0; index < stick_buttons_.size(); ++index) {
      sticks_[index] = input.pressed(stick_buttons_[index]);
    }
    polled_ = false;
    if (program_wait_ > 0 && --program_wait_ == 0) {
      load_program();
    }

    wide_ = (peters_ & kPetersWide) != 0;
    next_cell_ = 0;
    std::fill(framebuffer_.begin(), framebuffer_.end(), kBlack);
    while (frame_tick_ < kFrameTicks) {
      const int step = ticks_per_cycle();
      if (!reset_held_) {
        cpu_.ExecuteOne();
      }
      frame_tick_ += step;
      clock_ += step;
    }
    draw_until(kFrameTicks);
    frame_tick_ -= kFrameTicks;
    blank_until_ -= kFrameTicks;

    const auto samples = synth_.end_frame(kFrameTicks);
    audio_ = flags.render_audio ? samples : std::span<const std::int16_t>{};
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, kFrameTicks};
  }

  [[nodiscard]] VideoView video() const override {
    const int width = wide_ ? kMaxVisibleDots : kVisibleDots;
    return {framebuffer_.data(), width, kVisibleLines, kMaxVisibleDots, kVirtualWidth, kVisibleLines, 1};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override { return {kTickHz, kFrameTicks}; }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
    click_.set_volume(static_cast<int>(settings.get_int("click_volume")));
    show_blanking_ = settings.get_bool("blanking");
  }

  void sync_state(StateArchive& archive) override {
    archive.section("z1013", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("screen", std::span(screen_));
      archive.sync("clock", clock_);
      archive.sync("frame_tick", frame_tick_);
      archive.sync("frame", counters_.frame);
      archive.sync("lag_count", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      archive.sync("starting", starting_);
      archive.sync("peters", peters_);
      archive.sync("blank_until", blank_until_);
      archive.sync("port_b_out", port_b_out_);
      archive.sync("user_port_out", user_port_out_);
      archive.sync("user_port_driven", user_port_driven_);
      archive.sync("last_fetch", last_fetch_);
      archive.sync("interrupt_vector", interrupt_vector_);
      archive.sync("reset_held", reset_held_);
      archive.sync("power_held", power_held_);
      archive.sync("program_wait", program_wait_);
      cpu_.sync_state(archive);
      pio_.sync_state(archive);
      keyboard_.sync_state(archive);
      beeper_.sync_state(archive);
      click_.sync_state(archive);
      synth_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
      program_slot_.sync_state(archive);
      module_slot_.sync_state(archive);
    });
  }

private:
  // ---- the clock ----
  [[nodiscard]] int ticks_per_cycle() const {
    const int mhz = (peters_ & kPetersDoubleSpeed) != 0 ? 4 : model_.cpu_mhz;
    return kTickHz / 1'000'000 / mhz;
  }

  // ---- power and reset ----
  void power_on() {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    // the screen's static RAM comes up with whatever it holds: a fixed mix of characters
    for (std::size_t index = 0; index < screen_.size(); ++index) {
      screen_[index] = static_cast<std::uint8_t>(index * 0x9D ^ (index >> 3));
    }
    program_wait_ = program_ ? kProgramWaitFrames : 0;
    reset_line();
  }

  // The reset flip-flop cuts the CPU off the data bus, whose pull-down resistors then read as NOPs: the CPU runs
  // through them from &0000 up to the monitor, whose select signal ends it.
  void reset_line() {
    starting_ = true;
    peters_ = 0;
    pio_.reset();
    port_b_out_ = 0;
    user_port_out_ = 0;
    user_port_driven_ = false;
    keyboard_.select(0);
    cpu_.ResetLine();
    cpu_.FlagI = false;
    update_sound();
  }

  // ---- memory ----
  [[nodiscard]] bool rom_at(std::uint16_t address) const {
    return address >= kRomBase && static_cast<std::size_t>(address - kRomBase) < rom_.size() &&
           (peters_ & kPetersRomOff) == 0;
  }
  [[nodiscard]] static bool screen_at(std::uint16_t address) { return address >= kScreenBase && address < kScreenEnd; }
  [[nodiscard]] bool module_at(std::uint16_t address) const {
    return address >= kDefaultModuleBase && static_cast<std::size_t>(address - kDefaultModuleBase) < module_.size();
  }
  [[nodiscard]] bool ram_at(std::uint16_t address) const {
    return address < ram_.size() && !rom_at(address) && !screen_at(address) && !module_at(address);
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (rom_at(address)) {
      return rom_[address - kRomBase];
    }
    if (screen_at(address)) {
      return screen_[address - kScreenBase];
    }
    if (module_at(address)) {
      return module_[address - kDefaultModuleBase];
    }
    return address < ram_.size() ? ram_[address] : 0xFF;
  }

  void poke(std::uint16_t address, std::uint8_t value) {
    if (screen_at(address)) {
      screen_[address - kScreenBase] = value;
    } else if (ram_at(address)) {
      ram_[address] = value;
    }
  }

  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    if (starting_) [[unlikely]] {
      if (address < kRomBase) {
        return 0x00;
      }
      starting_ = false;
    }
    if (screen_at(address)) {
      screen_accessed();
    }
    return peek(address);
  }

  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (screen_at(address)) {
      screen_accessed();
    }
    poke(address, value);
  }

  // ---- ports (A2-A4 decoded: the board's own repeat every 32) ----
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) {
    switch ((port >> 2) & 7) {
    case 0:
      return pio_.read_alt(port & 3);
    case 1:
      return peters_fitted_ ? peters_ : 0xFF;
    default:
      return 0xFF;
    }
  }

  void write_port(std::uint16_t port, std::uint8_t value) {
    switch ((port >> 2) & 7) {
    case 0:
      pio_.write_alt(port & 3, value);
      break;
    case 1:
      if (peters_fitted_) {
        draw_until(frame_tick_);
        peters_ = value;
      }
      break;
    case 2:
      keyboard_.select(value);
      update_sound();
      break;
    default:
      break;
    }
  }

  [[nodiscard]] std::uint8_t port_b_pins() {
    polled_ = true;
    const std::uint8_t rows = keyboard_.rows((port_b_out_ & kKeyboardHalf) != 0);
    const bool tape = cassette_.playing() && cassette_.ear();
    tape_skip_.seen(tape);
    return static_cast<std::uint8_t>(rows | 0x30 | (tape ? kTapeIn : 0) | (port_b_out_ & kTapeOut));
  }

  [[nodiscard]] std::uint8_t user_port() {
    polled_ = polled_ || wiring_ != JoystickWiring::None;
    const auto held = [this](std::size_t stick, StickContact contact) {
      return sticks_[stick * kStickContacts + static_cast<std::size_t>(contact)];
    };
    switch (wiring_) {
    case JoystickWiring::None:
      return 0xFF;
    case JoystickWiring::Low: {
      // A stick's common is the port's bit 6 (the first) or 5 (the second), low while it is read. Programs for one
      // stick leave the port as inputs: the first then answers.
      const bool second = user_port_driven_ && (user_port_out_ & 0x60) == 0x40;
      std::uint8_t contacts = 0x1F;
      for (int contact = kLeft; contact < kStickContacts; ++contact) {
        if (held(second ? 1 : 0, static_cast<StickContact>(contact))) {
          contacts = static_cast<std::uint8_t>(contacts & ~(1 << contact));
        }
      }
      return contacts;
    }
    case JoystickWiring::High: {
      std::uint8_t contacts = 0xFF;
      const auto close = [&](bool down, int bit) {
        if (down) {
          contacts = static_cast<std::uint8_t>(contacts & ~(1 << bit));
        }
      };
      close(held(0, kDown), 4);
      close(held(0, kLeft), 5);
      close(held(0, kRight), 6);
      close(held(0, kUp) || held(0, kFire), 7);
      return contacts;
    }
    }
    return 0xFF;
  }

  // ---- sound ----
  void update_sound() {
    const auto now = static_cast<std::uint32_t>(std::clamp(frame_tick_, 0, kFrameTicks - 1));
    beeper_.set_level(synth_, now, ((port_b_out_ & kTapeOut) != 0) != ((user_port_out_ & kUserPortSound) != 0));
    click_.set_level(synth_, now, keyboard_.click());
  }

  // ---- interrupts ----
  void acknowledge_interrupt() {
    interrupt_vector_ = pio_.interrupt_request() ? pio_.acknowledge() : 0xFF;
    cpu_.FlagI = pio_.interrupt_request();
  }
  void return_from_interrupt() {
    pio_.reti();
    cpu_.FlagI = pio_.interrupt_request();
  }

  // ---- the picture ----
  // Draws every character cell that begins before `tick`.
  void draw_until(int tick) {
    const int cells_per_line = wide_ ? 96 : 64;
    const int end = std::min(tick, kFrameTicks);
    // cell n of a line begins at n * kLineTicks / cells_per_line
    while (true) {
      const int line = next_cell_ / cells_per_line;
      const int column = next_cell_ % cells_per_line;
      if (line >= kTextLines) {
        return;
      }
      const int start = line * kLineTicks + column * kLineTicks / cells_per_line;
      if (start >= end) {
        return;
      }
      draw_cell(line, column, start);
      const int columns = cells_per_line * 2 / 3;
      next_cell_ += column + 1 >= (wide_ ? columns : 32) ? cells_per_line - column : 1;
    }
  }

  void draw_cell(int line, int column, int start) {
    std::size_t address = 0;
    int row = line & 7;
    if (wide_) {
      // 16 rows of 64: eight lines of characters, eight dark
      if ((line & 8) != 0) {
        return;
      }
      address = static_cast<std::size_t>((line >> 4) * 64 + column);
    } else {
      address = static_cast<std::size_t>((line >> 3) * 32 + column);
    }
    const auto& font = (peters_ & kPetersSecondFont) != 0 ? second_font_ : font_;
    const std::uint8_t pattern = font[static_cast<std::size_t>(screen_[address] * 8 + row)];
    std::uint32_t* dots = cell_dots(line, column);
    for (int dot = 0; dot < 8; ++dot) {
      const bool dark = show_blanking_ && start + dot_ticks(dot) < blank_until_;
      dots[dot] = ((pattern << dot) & 0x80) != 0 && !dark ? kWhite : kBlack;
    }
  }

  [[nodiscard]] std::uint32_t* cell_dots(int line, int column) {
    const int left = wide_ ? kWideLeftBorder : kLeftBorder;
    return framebuffer_.data() + static_cast<std::ptrdiff_t>(line + kTopBorder) * kMaxVisibleDots + left + column * 8;
  }
  [[nodiscard]] int dot_ticks(int dot) const { return wide_ ? dot / 3 : dot / 2; }

  void screen_accessed() {
    draw_until(frame_tick_);
    // the rest of the cell being shown goes dark too
    if (show_blanking_ && next_cell_ > 0) {
      darken_current_cell();
    }
    blank_until_ = frame_tick_ + kBlankTicks;
  }

  void darken_current_cell() {
    const int line = frame_tick_ / kLineTicks;
    if (line >= kTextLines) {
      return;
    }
    const int position = frame_tick_ % kLineTicks;
    const int cells_per_line = wide_ ? 96 : 64;
    const int column = position * cells_per_line / kLineTicks;
    if (column >= (wide_ ? 64 : 32)) {
      return;
    }
    const int start = column * kLineTicks / cells_per_line;
    std::uint32_t* dots = cell_dots(line, column);
    for (int dot = 0; dot < 8; ++dot) {
      if (start + dot_ticks(dot) >= position) {
        dots[dot] = kBlack;
      }
    }
  }

  // ---- a program put straight into memory ----
  void set_program(std::span<const std::uint8_t> image, const std::string& name, bool restored) {
    if (image.empty()) {
      program_.reset();
      program_wait_ = 0;
      return;
    }
    program_ = z1013::read_program(image, name);
    if (!restored) {
      program_wait_ = static_cast<int>(std::max<std::int64_t>(1, kProgramWaitFrames - clock_ / kFrameTicks));
    }
  }

  // Memory as the monitor's L would leave it, the header where Headersave keeps it, and the program started as J does.
  void load_program() {
    if (!program_) {
      return;
    }
    for (std::size_t index = 0; index < program_->data.size(); ++index) {
      poke(static_cast<std::uint16_t>(program_->load + index), program_->data[index]);
    }
    constexpr std::uint16_t kHeader = 0x00E0;
    for (std::size_t index = 0; index < program_->header.size(); ++index) {
      poke(static_cast<std::uint16_t>(kHeader + index), program_->header[index]);
    }
    // BASIC programs and texts have an address of their own there at times, but nothing to start.
    const bool code = std::string_view("BTDIPS").find(program_->type) == std::string_view::npos;
    const bool runs = code && program_->start >= program_->load && program_->start <= program_->end;
    if (runs) {
      starting_ = false;
      cpu_.ResetLine();
      cpu_.DiscardResetSequence();
      cpu_.set_reg16(Cpu::SPl, Cpu::SPh, kMonitorStack);
      cpu_.set_reg16(Cpu::L, Cpu::H, program_->start);
      cpu_.set_reg16(Cpu::PCl, Cpu::PCh, program_->start);
    }
  }

  // ---- services ----
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(&bay_);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(&cassette_);
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(&cassette_);
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(&debug_);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(&debug_);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(&debug_);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(&debug_);
    default:
      return nullptr;
    }
  }

  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {z1013::keyboard_shape(keyboard_.kind())}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override { return keyboard_.lit_keys(); }

  const ModelInfo& model_;
  const MonitorInfo& monitor_;
  Cpu cpu_;
  devices::Z80Pio pio_;
  ControllerDefinition controller_;
  z1013::Keyboard keyboard_;
  std::int64_t clock_ = 0; // since power-on, at kTickHz
  Cassette cassette_;
  ImageSlot program_slot_;
  ImageSlot module_slot_;
  SlotBay bay_;
  devices::StereoSynth synth_;
  devices::OneBitBeeper beeper_{"tape_out"};
  devices::OneBitBeeper click_{"key_click"};
  FrameCounters counters_{};
  std::span<const std::int16_t> audio_;

  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kScreenSize> screen_{};
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> font_;
  std::vector<std::uint8_t> second_font_;
  std::vector<std::uint8_t> module_;
  std::array<std::uint32_t, static_cast<std::size_t>(kMaxVisibleDots* kVisibleLines)> framebuffer_{};

  int frame_tick_ = 0;
  int next_cell_ = 0; // the next character cell to draw, counting every cell of the frame
  int blank_until_ = 0;
  bool wide_ = false; // this frame has 64 characters a line
  bool show_blanking_ = true;
  bool starting_ = true;
  std::uint8_t peters_ = 0;
  bool peters_fitted_ = false;
  std::uint8_t port_b_out_ = 0;
  std::uint8_t user_port_out_ = 0;
  bool user_port_driven_ = false;
  std::uint8_t last_fetch_ = 0;
  std::uint8_t interrupt_vector_ = 0xFF;
  bool accelerate_ = true;
  bool polled_ = false;

  JoystickWiring wiring_ = JoystickWiring::None;
  std::vector<std::size_t> stick_buttons_;
  std::array<bool, 2 * kStickContacts> sticks_{};
  std::size_t reset_button_ = 0;
  std::size_t power_button_ = 0;
  bool reset_held_ = false;
  bool power_held_ = false;

  std::optional<z1013::Program> program_;
  int program_wait_ = 0; // frames until it goes into memory

  Z80TapeSkip tape_skip_{kPollLoops, kLoaderWindow};
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain screen_domain_{"Screen", std::span(screen_)};
  ByteSpanDomain rom_domain_{"Monitor ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain font_domain_{"Character ROM", std::span<std::uint8_t>{}, false};
  std::array<MemoryDomain*, 5> domains_{&ram_domain_, &bus_, &screen_domain_, &rom_domain_, &font_domain_};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) {
  const std::uint8_t value = machine_->read_memory(address);
  if (value == 0x4D && machine_->last_fetch_ == 0xED) {
    machine_->return_from_interrupt();
  }
  machine_->last_fetch_ = value;
  return value;
}
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (machine_->ram_at(address)) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->read_memory(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (machine_->ram_at(address)) {
    machine_->debug_.ram_access(address, true);
  }
  machine_->write_memory(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->debug_.port_write(port, value);
  machine_->write_port(port, value);
}
std::uint8_t Link::FetchDB() { return machine_->interrupt_vector_; }
void Link::OnExecFetch(std::uint16_t address) {
  if (machine_->accelerate_ && machine_->cassette_.playing()) {
    machine_->tape_skip_.at_instruction(machine_->cpu_, machine_->cassette_.deck(),
                                        {machine_->clock_, machine_->ticks_per_cycle()}, address,
                                        [this](std::uint16_t at) { return machine_->peek(at); });
  }
}
void Link::IRQACKCallback() { machine_->acknowledge_interrupt(); }

class Z1013Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    auto presets = model_presets(sync_schema(), "model", "");
    presets.push_back({"z1013-64-peters",
                       "Z1013.64 with the 64-character board",
                       "The Z1013.64 with J. Peters's board: 64x16 characters, a second character set and 4 MHz.",
                       {{"model", std::string("Z1013.64")}, {"peters", true}}});
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "z1013",
        "",
        "Z 1013",
        "Robotron Z 1013",
        "Vitrine contributors",
        "The Robotron Z 1013, East Germany's kit computer: a Z80 board with a membrane keyboard "
        "and 32x32 characters.",
        "Robotron",
        1985};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "U880 (a Zilog Z80), 2 MHz", "discrete logic, 32x32 characters", "beeper", "16K", "cassette"},
        {"Z1013.01", "U880 (a Zilog Z80), 1 MHz", "", "", "", ""},
        {"Z1013.12", "", "", "", "1K", ""},
        {"Z1013.64", "", "", "", "64K", ""},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The board. The .01 of 1985 runs at 1 MHz, the later ones at 2 MHz; the number is the RAM.",
                      "Z1013.64",
                      {{"Z1013.01", "Z1013.01 (1 MHz, 16K)"},
                       {"Z1013.12", "Z1013.12 (1K)"},
                       {"Z1013.16", "Z1013.16 (16K)"},
                       {"Z1013.64", "Z1013.64 (64K)"}});
      std::vector<SettingOption> options;
      for (const auto& monitor : monitors()) {
        options.push_back({monitor.id, monitor.label});
      }
      schema.add_enum("monitor", "Monitor and keyboard",
                      "The monitor ROM, with the keyboard it reads. Brosig's monitors take 4K and were each made for a "
                      "keyboard from an office computer.",
                      "A.2", std::move(options));
      schema.add_enum("ram", "RAM", "The RAM on the board and on modules behind it, from &0000.", "64",
                      {{"1", "1K"}, {"16", "16K"}, {"32", "32K"}, {"48", "48K"}, {"64", "64K"}});
      schema.add_bool("peters", "64-character board",
                      "J. Peters's board (1989) at port 4: 64x16 characters, a second character set, 4 MHz and the "
                      "monitor switched off, all by program.",
                      false);
      schema.add_enum(
          "joysticks", "Joysticks",
          "Joysticks on the user port. Programs were written for one of two wirings; most ask, and one with "
          "joystick support takes the first.",
          "none", {{"none", "None"}, {"low", "Two, on bits 0 to 4"}, {"high", "One, on bits 4 to 7"}});
      schema.add_bool(
          "accelerate", "Accelerate cassette loading",
          "The loaders' waiting loops are cut short while a tape plays; the memory loaded is identical. Off, "
          "a tape loads in real time.",
          true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The cassette output and user port, which programs click for sound.", 50,
                     0, 100);
      schema.add_int("click_volume", "Key click volume", "The speaker in Brosig's keyboards.", 25, 0, 100);
      schema.add_bool("blanking", "Dark while the screen memory is used",
                      "The board holds the beam dark for about 3 us when a program reads or writes the screen memory, "
                      "which shows as short black dashes. Off, the picture stays whole.",
                      true);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const auto& monitor : monitors()) {
        list.push_back({monitor.firmware, std::string("Z 1013: ") + monitor.dump.label, false, {monitor.dump}});
      }
      list.push_back({"z1013.font",
                      "Z 1013 character ROM",
                      true,
                      {{"8b197a51c070efeba173d10be197bd41e764358c", kFontSize, "Z 1013 character ROM"}}});
      list.push_back({"z1013.font2",
                      "Z 1013 second character ROM (the 64-character board)",
                      false,
                      {{"d0b9b0751cc1e91be731547f6442c649b6dd6979", kFontSize, "Z 1013 second character ROM"}}});
      return list;
    }();
    return kFirmware;
  }

  std::vector<std::string> per_model_sync_keys() const override { return {"monitor", "ram"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    const auto& info = find_by_id(kModels, std::string(model));
    return {{"monitor", std::string(info.monitor)}, {"ram", std::string(info.ram)}};
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = z1013::Keyboard::bindings();
    bindings.insert({{"P1 Left", "Keypad 4"},
                     {"P1 Right", "Keypad 6"},
                     {"P1 Down", "Keypad 2"},
                     {"P1 Up", "Keypad 8"},
                     {"P1 Fire", "Keypad 0"}});
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Z1013>(params);
  }
};

} // namespace

const emu::CoreFactory& z1013_factory() {
  static const Z1013Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
