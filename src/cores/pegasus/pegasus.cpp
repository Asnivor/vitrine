// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Aamber Pegasus (Technosys Research Labs, Auckland, 1981): a 6809 at 1 MHz with a monitor in ROM, five sockets for
// more ROMs, 4K of RAM and a black-and-white picture of 32x16 characters, whose shapes a program can change.
//
//   &0000  ROM sockets 1 to 3
//   &5000  the RAM expansion, 24K
//   &B000  RAM, 4K; its last 512 bytes are the picture
//   &C000  ROM sockets 4 and 5
//   &E200  the programmable characters
//   &E400  6821: the user's port
//   &E600  6821: keyboard, cassette and picture
//   &F000  the monitor
//
// There is no video chip: the CPU makes the picture. A field interrupt takes it to a routine that, for each of the
// 256 lines, sets the line of the characters and jumps into &F600 to &F7FF, where every 32 bytes of ROM are
// instructions of no effect that take 32 cycles, one for each address. Those addresses are what fetches the 32
// characters of the line from the picture's RAM. So a program has about a fifth of the CPU's time, or all of it when
// the monitor's count of rows is zero, which blanks the screen.
//
// The connections are documented by MAME's driver (src/mame/tab.nz/pegasus.cpp, BSD-3-Clause, Robbbert), which draws
// the picture by other means; the way above was read from the monitors themselves. See docs/pegasus.md.

#include "cores/pegasus/pegasus.h"

#include "cores/pegasus/keyboard.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/m6809_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6809/m6809.h"
#include "devices/io/mc6821/mc6821.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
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

constexpr int kClockHz = 1'000'000;
constexpr int kLineCycles = 64;
constexpr int kLines = 312;
constexpr int kFrameCycles = kLineCycles * kLines;

constexpr int kColumns = 32;
constexpr int kPictureLines = 256;
constexpr int kDots = 8; // a character's, one cycle
// What a television shows: 52 us and 288 lines, the picture in the middle.
constexpr int kVisibleWidth = 52 * kDots;
constexpr int kVisibleLines = 288;
constexpr int kLeftBorder = (kVisibleWidth - kColumns * kDots) / 2;
constexpr int kTopBorder = (kVisibleLines - kPictureLines) / 2;
constexpr int kVirtualWidth = 384;
// The monitor draws its first line about a line after the interrupt.
constexpr int kFieldInterrupt = (kTopBorder - 1) * kLineCycles;

constexpr std::size_t kRomSize = 0x1000;
constexpr std::size_t kSockets = 5;
constexpr std::size_t kVideoSize = 0x200;
constexpr std::size_t kCharactersSize = 0x800;
constexpr int kCharacterBytes = 16;

constexpr std::uint16_t kRamBase = 0xB000;
constexpr std::uint16_t kExpansionBase = 0x5000;
constexpr std::uint16_t kVideoBase = 0xBE00;
constexpr std::uint16_t kUpperSockets = 0xC000;
constexpr std::uint16_t kNothing = 0xE000;
constexpr std::uint16_t kShapes = 0xE200;
constexpr std::uint16_t kUserPort = 0xE400;
constexpr std::uint16_t kSystemPort = 0xE600;
constexpr std::uint16_t kMonitor = 0xF000;
constexpr std::uint16_t kPictureCode = 0xF600;

// The system PIA's port B outputs.
constexpr std::uint8_t kPictureOff = 0x01;
constexpr std::uint8_t kProgrammable = 0x02;
constexpr std::uint8_t kLowKeys = 0x08;

constexpr const char* kDefaultModel = "pegasus";

struct Monitor {
  const char* id;
  const char* label;
  const char* firmware;
  const char* sha1;
};
constexpr std::array<Monitor, 8> kMonitors = {{
    {"1.1-2674", "Monitor 1.1 (machine 2674)", "pegasus.mon11", "8199643749fb40fb8be05e9f311c75620ca939b1"},
    {"2.3a-2569", "Monitor 2.3A (machine 2569)", "pegasus.mon23a", "adbde27e69b38b29ff89bacf28d0240a8e5d90f3"},
    {"2.3-2601", "Monitor 2.3 (machine 2601)", "pegasus.mon23", "9950cba08996931b9d5a3368b44c7309638b4e08"},
    {"2.2b-2856", "Monitor 2.2B (machine 2856)", "pegasus.mon22b", "f215e51aa8df6aed99c10f3df6a3589cb9f63d46"},
    {"2.2-2856", "Monitor 2.2 (machine 2856)", "pegasus.mon22", "3719eecc347e158dd027ea7aa8a068cdafc00d9b"},
    {"1.1-2669", "Monitor 1.1 (machine 2669)", "pegasus.mon11b", "3ac96935668f5e53799c90db5140393c2ef9ce36"},
    {"1.1-2569", "Monitor 1.1 (machine 2569)", "pegasus.mon11a", "3c434601120870c888944ecd9ade5186432ddbc2"},
    {"1.0-2569", "Monitor 1.0 (machine 2569)", "pegasus.mon10", "a4f6bbe5def0268cc49ee7045616a39017dd8052"},
}};
constexpr const char* kCharacterFirmware = "pegasus.characters";
constexpr const char* kCharacterSha1 = "7b9fee0c8ef2605b85d12b6d9fe8feb82418c63a";

const Monitor& monitor_of(std::string_view id) {
  for (const Monitor& monitor : kMonitors) {
    if (monitor.id == id) {
      return monitor;
    }
  }
  throw std::runtime_error("Aamber Pegasus: no such monitor: " + std::string(id));
}

std::vector<std::uint8_t> firmware_data(const CoreCreateParams& params, const char* id, std::size_t size) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    throw std::runtime_error(std::string("The Aamber Pegasus needs its firmware (") + id +
                             "): see the firmware manager.");
  }
  return std::move(*data);
}

// The board crosses the lines of its ROM sockets: the low eight address lines are in the opposite order and the data's
// halves are swapped. A dump taken in a programmer is so, one read by the machine isn't. The first ROM of a program
// starts with a BRA (&20); the later ones are known by their first bytes, from MAME's driver.
bool is_scrambled(std::span<const std::uint8_t> rom) {
  constexpr std::array<std::array<std::uint8_t, 4>, 4> kLaterRoms = {{
      {0x1E, 0xFA, 0x60, 0x71}, // XBASIC's second
      {0x72, 0x62, 0xC6, 0x36}, // and third
      {0xF0, 0x40, 0xCE, 0x80}, // FORTH's second
      {0x80, 0x06, 0x68, 0x14}, // Pascal's
  }};
  constexpr std::uint8_t kSwappedBranch = 0x02;
  if (rom.front() == kSwappedBranch) {
    return true;
  }
  return std::ranges::any_of(kLaterRoms, [&](const auto& start) {
    return rom.size() >= start.size() && std::equal(start.begin(), start.end(), rom.begin());
  });
}

std::array<std::uint8_t, kRomSize> as_the_cpu_sees(std::span<const std::uint8_t> rom) {
  std::array<std::uint8_t, kRomSize> out{};
  out.fill(0xFF);
  const bool scrambled = !rom.empty() && is_scrambled(rom);
  for (std::size_t from = 0; from < rom.size(); ++from) {
    if (!scrambled) {
      out[from] = rom[from];
      continue;
    }
    std::size_t to = from & 0xF00;
    for (int bit = 0; bit < 8; ++bit) {
      to |= ((from >> bit) & 1) << (7 - bit);
    }
    out[to] = static_cast<std::uint8_t>((rom[from] << 4) | (rom[from] >> 4));
  }
  return out;
}

// The generator's ten lines, three lower for the letters whose tails hang. (The MCM6571 lowers them itself.)
bool is_lowered(int code) {
  constexpr std::string_view kLowered = "\x01\x02\x06\x0B\x10\x16\x2C\x3B\x67\x6A\x70\x71\x79";
  return kLowered.find(static_cast<char>(code)) != std::string_view::npos;
}

std::vector<devices::TapeBlock> no_tape_format(std::span<const std::uint8_t> /*image*/, std::string_view /*name*/) {
  throw devices::TapeFormatError("The Pegasus takes recordings (WAV or CSW)");
}

class Pegasus;

struct Link {
  Pegasus* machine_;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  void instruction_start(std::uint16_t pc);
  void interrupt_taken(std::uint16_t vector);
};
using Cpu = devices::M6809<Link>;

class Pegasus final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Pegasus(const CoreCreateParams& params)
      : MachineBase("Aamber Pegasus", kClockHz, kFrameCycles), link_{this}, cpu_(link_),
        keyboard_(controller_, pegasus::keyboard_rows()), cassette_({}, no_tape_format, clock_, kClockHz),
        debug_(cpu_, clock_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    const auto monitor = firmware_data(params, monitor_of(sync.get_string("monitor")).firmware, kRomSize);
    monitor_ = as_the_cpu_sees(monitor);
    const auto characters = firmware_data(params, kCharacterFirmware, kCharactersSize);
    std::copy(characters.begin(), characters.end(), characters_.begin());
    ram_base_ = sync.get_string("ram") == "28" ? kExpansionBase : kRamBase;
    make_sockets();

    cassette_.add_buttons(controller_);
    add_power_buttons();
    for (ImageSlot& socket : sockets_) {
      bay_.attach(socket);
    }
    cassette_.set_slot_number(bay_.attach(cassette_));

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(shapes_domain_);
    add_domain(monitor_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    framebuffer_.fill(kBlack);
    picture_start_ = kNoPicture;
    interrupt_due_ = true;
    while (frame_cycle_ < kFrameCycles) {
      if (cassette_.playing()) {
        system_port_.set_ca1(cassette_.ear());
        update_interrupts();
      }
      if (reset_held_) {
        advance_clock(kLineCycles);
      } else {
        cpu_.step();
      }
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kVisibleWidth, kVisibleLines, kVisibleWidth, kVirtualWidth, kVisibleLines, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("pegasus", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("shapes", std::span(shapes_));
      archive.sync("field_interrupt", field_interrupt_);
      archive.sync("picture_on", picture_on_);
      cpu_.sync_state(archive);
      system_port_.sync_state(archive);
      user_port_.sync_state(archive);
      tape_sound_.sync_state(archive);
      for (ImageSlot& socket : sockets_) {
        socket.sync_state(archive);
      }
      cassette_.sync_state(archive);
    });
  }

private:
  static constexpr std::uint32_t kBlack = 0xFF000000u;
  static constexpr std::uint32_t kWhite = 0xFFFFFFFFu;
  static constexpr int kNoPicture = -1;

  void make_sockets() {
    constexpr std::size_t kLowSockets = 3; // which follow one another in the memory
    sockets_.reserve(kSockets);
    for (std::size_t index = 0; index < kSockets; ++index) {
      const std::size_t most = index < kLowSockets ? (kLowSockets - index) * kRomSize : kRomSize;
      const auto check = [most](std::span<const std::uint8_t> image, const std::string& /*name*/) {
        if (image.empty() || image.size() > most || (image.size() > kRomSize && image.size() % kRomSize != 0)) {
          throw std::runtime_error("A Pegasus ROM is of 4K; a program in several can be one file in the first socket");
        }
      };
      const auto apply = [this, index](std::span<const std::uint8_t> image, const std::string& /*name*/,
                                       bool restored) { socket_changed(index, image, restored); };
      const std::string number = std::to_string(index + 1);
      sockets_.emplace_back(MediaSlot{"rom" + number, "ROM socket " + number, {"bin", "rom"}, false}, check, apply);
    }
  }
  // An image of more than one ROM goes on into the sockets after its own.
  void socket_changed(std::size_t index, std::span<const std::uint8_t> image, bool restored) {
    const std::size_t count = std::max(filled_[index], (image.size() + kRomSize - 1) / kRomSize);
    for (std::size_t rom = 0; rom < count; ++rom) {
      const std::size_t start = std::min(rom * kRomSize, image.size());
      roms_[index + rom] = as_the_cpu_sees(image.subspan(start, std::min(kRomSize, image.size() - start)));
    }
    filled_[index] = (image.size() + kRomSize - 1) / kRomSize;
    if (!restored) {
      power_on(); // the sockets are inside: the machine is off while a ROM goes in
    }
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    shapes_.fill(0);
    cpu_.power_on();
    reset_line();
  }
  void reset_line() override {
    system_port_.reset();
    user_port_.reset();
    system_port_.set_cb1(true);
    field_interrupt_ = false;
    cpu_.reset();
    ports_changed();
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t& shape_at(std::uint16_t address) {
    const int code = ram_[kVideoOffset + (address & (kVideoSize - 1))] & 0x7F;
    return shapes_[static_cast<std::size_t>(code * kCharacterBytes + (~system_port_.a_output() & 0x0F))];
  }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) {
    if (address >= kMonitor) {
      return monitor_[address - kMonitor];
    }
    if (address >= kSystemPort) {
      return system_port_.read(address & 3);
    }
    if (address >= kUserPort) {
      return user_port_.read(address & 3);
    }
    if (address >= kShapes) {
      return shape_at(address);
    }
    if (address >= kNothing) {
      // Nothing answers, and a ROM's search for others counts on that. MAME: the accumulator, but never a BRA.
      constexpr std::uint8_t kBranch = 0x20;
      return cpu_.A == kBranch ? 0xFF : cpu_.A;
    }
    if (address >= kUpperSockets) {
      return roms_[3 + static_cast<std::size_t>(address - kUpperSockets) / kRomSize][address % kRomSize];
    }
    if (address >= ram_base_) {
      return ram_[address - kExpansionBase];
    }
    return address < kExpansionBase && address / kRomSize < 3 ? roms_[address / kRomSize][address % kRomSize] : 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address >= ram_base_ && address < kUpperSockets) {
      ram_[address - kExpansionBase] = value;
    } else if (address >= kShapes && address < kUserPort) {
      shape_at(address) = value;
    }
  }

  [[nodiscard]] std::uint8_t read_bus(std::uint16_t address) {
    tick();
    if (address >= kSystemPort && address < kMonitor) {
      if ((address & 3) == 2) {
        read_keys();
      }
      const std::uint8_t value = system_port_.read_access(address & 3);
      update_interrupts();
      return value;
    }
    if (address >= kUserPort && address < kSystemPort) {
      const std::uint8_t value = user_port_.read_access(address & 3);
      update_interrupts();
      return value;
    }
    if (address >= kPictureCode && address < kPictureCode + kVideoSize && picture_on_) {
      draw_character(address & (kVideoSize - 1));
    }
    return peek(address);
  }
  void write_bus(std::uint16_t address, std::uint8_t value) {
    tick();
    if (address >= kSystemPort && address < kMonitor) {
      debug_.port_write(address, value);
      system_port_.write(address & 3, value);
      ports_changed();
    } else if (address >= kUserPort && address < kSystemPort) {
      debug_.port_write(address, value);
      user_port_.write(address & 3, value);
      ports_changed();
    } else {
      poke(address, value);
    }
  }

  // A cycle passes.
  void tick() {
    advance_clock(1);
    if (interrupt_due_ && frame_cycle_ >= kFieldInterrupt) {
      interrupt_due_ = false;
      field_interrupt_ = true;
      cpu_.firq = true;
    }
  }

  void ports_changed() {
    // CB2 low clears the field's interrupt
    if (system_port_.cb2_fell() || !system_port_.cb2()) {
      field_interrupt_ = false;
    }
    picture_on_ = (system_port_.b_output() & kPictureOff) == 0;
    const bool level = system_port_.ca2();
    cassette_.output(level);
    tape_sound_.set_level(synth_, sound_time(), level);
    update_interrupts();
  }
  void update_interrupts() {
    cpu_.firq = field_interrupt_;
    cpu_.irq = system_port_.irq_a() || system_port_.irq_b() || user_port_.irq_a() || user_port_.irq_b();
  }

  // ---- the keyboard: eight lines, low to choose one, read in two halves on port B's upper pins ----
  void read_keys() {
    polled_ = true;
    const std::uint8_t lines = system_port_.a_output();
    std::uint32_t contacts = 0;
    for (std::size_t line = 0; line < 8; ++line) {
      if (((lines >> line) & 1) == 0) {
        contacts |= keyboard_.line(line);
      }
    }
    const auto keys = static_cast<std::uint8_t>(~contacts);
    system_port_.set_cb1(keys == 0xFF);
    const bool low = (system_port_.b_output() & kLowKeys) != 0;
    system_port_.input_b = static_cast<std::uint8_t>(low ? keys << 4 : keys);
  }

  // ---- the picture ----
  // The character at this place of the picture's RAM goes out in this cycle. The first one of a field starts the
  // picture: the line's own timing, which the board takes from the same clock, isn't known.
  void draw_character(int place) {
    if (picture_start_ == kNoPicture) {
      picture_start_ = frame_cycle_;
    }
    const int since = frame_cycle_ - picture_start_;
    const int line = since / kLineCycles;
    const int column = since % kLineCycles;
    if (line >= kPictureLines || column >= kColumns) {
      return;
    }
    const std::uint8_t code = ram_[kVideoOffset + static_cast<std::size_t>(place)];
    const int row = ~system_port_.a_output() & 0x0F;
    const bool lit_background = (code & 0x80) == 0;
    const std::uint8_t dots = dots_of(code & 0x7F, row);
    std::uint32_t* out = framebuffer_.data() + static_cast<std::ptrdiff_t>(line + kTopBorder) * kVisibleWidth +
                         kLeftBorder + static_cast<std::ptrdiff_t>(column) * kDots;
    for (int dot = 0; dot < kDots; ++dot) {
      out[dot] = (((dots << dot) & 0x80) != 0) != lit_background ? kWhite : kBlack;
    }
  }
  [[nodiscard]] std::uint8_t dots_of(int code, int row) const {
    constexpr int kGeneratorLines = 10;
    constexpr int kLowering = 3;
    const auto at = static_cast<std::size_t>(code * kCharacterBytes);
    if ((system_port_.b_output() & kProgrammable) != 0) {
      return shapes_[at + static_cast<std::size_t>(row)];
    }
    if (is_lowered(code)) {
      return row < kLowering ? 0 : characters_[at + static_cast<std::size_t>(row - kLowering)];
    }
    return row < kGeneratorLines ? characters_[at + static_cast<std::size_t>(row)] : 0;
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"pegasus"}; }

  static constexpr std::size_t kRamSize = kUpperSockets - kExpansionBase;
  static constexpr std::size_t kVideoOffset = kVideoBase - kExpansionBase;

  Link link_;
  Cpu cpu_;
  devices::Mc6821 system_port_;
  devices::Mc6821 user_port_; // nothing is connected to it
  MatrixKeyboard keyboard_;
  std::vector<ImageSlot> sockets_;
  Cassette cassette_;
  SlotBay bay_;
  devices::OneBitBeeper tape_sound_{"tape_out"};

  std::array<std::uint8_t, kRamSize> ram_{}; // with the expansion's
  std::array<std::uint8_t, kCharactersSize> shapes_{};
  std::array<std::uint8_t, kCharactersSize> characters_{};
  std::array<std::uint8_t, kRomSize> monitor_{};
  std::array<std::array<std::uint8_t, kRomSize>, kSockets> roms_ = [] {
    std::array<std::array<std::uint8_t, kRomSize>, kSockets> empty{};
    for (auto& rom : empty) {
      rom.fill(0xFF);
    }
    return empty;
  }();
  std::array<std::size_t, kSockets> filled_{}; // how many ROMs the image in each socket has
  std::array<std::uint32_t, static_cast<std::size_t>(kVisibleWidth) * kVisibleLines> framebuffer_{};

  std::uint16_t ram_base_ = kRamBase;
  bool field_interrupt_ = false;
  bool interrupt_due_ = false; // this frame's is still to come
  bool picture_on_ = false;
  int picture_start_ = kNoPicture; // the frame's cycle at which its first character went out

  M6809Debug<Cpu> debug_;
  bool interrupt_entered_ = false;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain shapes_domain_{"Characters", std::span(shapes_)};
  ByteSpanDomain monitor_domain_{"Monitor ROM", std::span(monitor_), false};
};

std::uint8_t Link::read(std::uint16_t address) {
  if (address >= kExpansionBase && address < kUpperSockets && machine_->cpu_.data_cycle()) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->read_bus(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  if (address >= kExpansionBase && address < kUpperSockets) {
    machine_->debug_.ram_access(address, true);
  }
  machine_->write_bus(address, value);
}
void Link::instruction_start(std::uint16_t pc) {
  machine_->debug_.instruction(pc, std::exchange(machine_->interrupt_entered_, false));
}
void Link::interrupt_taken(std::uint16_t /*vector*/) { machine_->interrupt_entered_ = true; }

class PegasusFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"pegasus",
                                "",
                                "Aamber Pegasus",
                                "Aamber Pegasus",
                                "Vitrine contributors",
                                "The Aamber Pegasus of New Zealand: a 6809 that draws its own picture, with BASIC, "
                                "FORTH, Pascal and games in ROMs.",
                                "Technosys",
                                1981};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Motorola 6809, 1 MHz", "drawn by the CPU, 32x16 characters of 8x16 dots, programmable", "none",
         "4K, 28K expanded", "ROM sockets, cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The one machine there was.", kDefaultModel, {{"pegasus", "Aamber Pegasus"}});
      std::vector<SettingOption> options;
      for (const Monitor& monitor : kMonitors) {
        options.push_back({monitor.id, monitor.label});
      }
      schema.add_enum("monitor", "Monitor ROM", "Its version. Each was made for one machine and bears its number.",
                      kMonitors.front().id, std::move(options));
      schema.add_enum("ram", "Memory", "The machine's own 4K, or with the expansion's 24K.", "28",
                      {{"4", "4K"}, {"28", "28K"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("tape_volume", "Tape output volume",
                     "The signal sent to the cassette recorder. The machine has no other sound.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const Monitor& monitor : kMonitors) {
        const std::string label = std::string("Aamber Pegasus ") + monitor.label;
        const bool required = list.empty();
        list.push_back({monitor.firmware, label, required, {{monitor.sha1, kRomSize, label}}});
      }
      const char* label = "Aamber Pegasus character generator (MCM66710)";
      list.push_back({kCharacterFirmware, label, true, {{kCharacterSha1, kCharactersSize, label}}});
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(pegasus::keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Pegasus>(params);
  }
};

} // namespace

const emu::CoreFactory& pegasus_factory() {
  static const PegasusFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
