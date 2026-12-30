// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/gba/gba.h"

#include "common/sha1.h"
#include "core.hh"
#include "cores/gba/cartridge.h"
#include "cores/gba/debug.h"
#include "cores/shared/calendar.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/slow_panel.h"

#include <nba/rom/backup/flash.hh>
#include <nba/rom/backup/sram.hh>
#include <nba/rom/gpio/gyro_sensor.hh>
#include <nba/rom/gpio/rtc.hh>
#include <nba/rom/gpio/solar_sensor.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using Machine = nba::core::Core;

constexpr int kClockHz = 16'777'216;
constexpr int kFrameCycles = Machine::kCyclesPerFrame;
// From the power's coming on to the first line that isn't shown, where the host's frames begin: the games look at the
// buttons there, and what they draw then is in that same frame's picture.
constexpr int kFirstBlank = 226 + 1232 * 162;
constexpr int kWidth = 240, kHeight = 160;
constexpr std::size_t kBiosSize = 0x4000;
constexpr const char* kBios = "gba.bios";

struct Model {
  const char* value;
  const char* name;
  bool dark;  // the first panel, without a light of its own
  int speed;  // of the panel: sixteenths of the way that a dot goes in a picture
};
constexpr std::array<Model, 4> kModels = {{{"gba", "Game Boy Advance", true, 9},
                                           {"sp", "Game Boy Advance SP", true, 9},
                                           {"sp_bright", "Game Boy Advance SP (AGS-101)", false, 13},
                                           {"micro", "Game Boy Micro", false, 13}}};

const Model& find_model(std::string_view value) {
  const auto model = std::ranges::find_if(kModels, [&](const Model& each) { return value == each.value; });
  return model == kModels.end() ? kModels.front() : *model;
}

struct Button {
  const char* control;
  nba::Key key;
};
constexpr std::array<Button, 10> kButtons = {{{"P1 Up", nba::Key::Up},
                                              {"P1 Down", nba::Key::Down},
                                              {"P1 Left", nba::Key::Left},
                                              {"P1 Right", nba::Key::Right},
                                              {"P1 Select", nba::Key::Select},
                                              {"P1 Start", nba::Key::Start},
                                              {"P1 B", nba::Key::B},
                                              {"P1 A", nba::Key::A},
                                              {"P1 L", nba::Key::L},
                                              {"P1 R", nba::Key::R}}};
constexpr std::array<const char*, 4> kTiltButtons = {"Tilt Left", "Tilt Right", "Tilt Up", "Tilt Down"};
constexpr std::array<const char*, 2> kSunButtons = {"Less Sun", "More Sun"};

// What the light sensor of Boktai's cartridges reads from the dark to full sun, a step for each of the ten bars.
constexpr std::array<std::uint8_t, 11> kSunLevels = {22, 27, 33, 40, 49, 64, 84, 106, 131, 161, 205};
constexpr int kSunAtStart = 6;

constexpr std::uint32_t rgb(unsigned red, unsigned green, unsigned blue) {
  return 0xFF000000 | red << 16 | green << 8 | blue;
}

std::uint64_t square_root(std::uint64_t value) { // whole numbers only, so that every machine gets the same picture
  std::uint64_t root = 0;
  for (std::uint64_t bit = std::uint64_t{1} << 31; bit != 0; bit >>= 1) {
    const std::uint64_t next = root | bit;
    if (next * next <= value) {
      root = next;
    }
  }
  return root;
}

// What a panel makes of fifteen bits. The first one's steps are far apart at the bright end and its colours run into
// each other, for which games were drawn too bright; the lit ones are near a monitor's.
std::vector<std::uint32_t> panel_colors(bool dark, bool as_on_panel) {
  constexpr unsigned kLevels = 32;
  constexpr std::uint64_t kFull = 31;
  std::vector<std::uint32_t> colors(std::size_t{kLevels} * kLevels * kLevels);
  for (unsigned value = 0; value < colors.size(); ++value) {
    const std::uint64_t red = value % kLevels;
    const std::uint64_t green = value / kLevels % kLevels;
    const std::uint64_t blue = value / (kLevels * kLevels);
    if (as_on_panel && dark) {
      // light goes by the fourth power of a level, and a monitor's by about the square
      const auto light = [](std::uint64_t level) { return level * level * level * level; };
      const auto shown = [&](std::uint64_t from_red, std::uint64_t from_green, std::uint64_t from_blue) {
        constexpr std::uint64_t kParts = 100, kBrightest = 240;
        const std::uint64_t sum = light(red) * from_red + light(green) * from_green + light(blue) * from_blue;
        const std::uint64_t whole = kParts * light(kFull);
        return static_cast<unsigned>(std::min(square_root(sum * kBrightest * kBrightest / whole), kBrightest));
      };
      colors[value] = rgb(shown(82, 18, 0), shown(4, 84, 12), shown(14, 4, 82));
    } else {
      const auto full = [](std::uint64_t level) { return static_cast<unsigned>(level << 3 | level >> 2); };
      colors[value] = rgb(full(red), full(green), full(blue));
    }
  }
  return colors;
}

// The processor's 32 bits of addresses, up to the end of the cartridge.
class AddressDomain final : public MemoryDomain {
public:
  using Peek = std::function<std::uint8_t(std::uint32_t)>;
  using Poke = std::function<void(std::uint32_t, std::uint8_t)>;

  AddressDomain(Peek peek, Poke poke) : peek_(std::move(peek)), poke_(std::move(poke)) {}

  [[nodiscard]] std::string_view name() const override { return "System Bus"; }
  [[nodiscard]] std::uint64_t size() const override { return 0x10000000; }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
    return peek_(static_cast<std::uint32_t>(address));
  }
  void poke(std::uint64_t address, std::uint8_t value) override { poke_(static_cast<std::uint32_t>(address), value); }

private:
  Peek peek_;
  Poke poke_;
};

// The motor of Drill Dozer and WarioWare: Twisted!, on the cartridge port's fourth pin. Not in the states: a game sets
// the pin again soon enough.
class Motor final : public nba::GPIODevice {
public:
  void Reset() override { on_ = false; }
  int Read() override { return 0; }
  void Write(int value) override { on_ = GetPortDirection(kPin) == PortDirection::Out && (value >> kPin & 1) != 0; }
  void Sync(nba::Archive&) override { on_ = false; }
  [[nodiscard]] bool on() const { return on_; }

private:
  static constexpr int kPin = 3;
  bool on_ = false;
};

class Console final : public MachineBase, public Vibration {
public:
  Console(const Model& model, const CoreCreateParams& params)
      : MachineBase(model.name, kClockHz, kFrameCycles), model_(model), machine_(std::make_unique<Machine>()),
        pixels_(static_cast<std::size_t>(kWidth) * kHeight, rgb(0, 0, 0)),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"gba", "agb", "bin"}, false},
            [](std::span<const std::uint8_t> image, const std::string&) { gba::check_cartridge(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              insert(image);
              if (!restored) {
                power_on(); // it goes in with the power off
              }
            }),
        debug_(*machine_, clock_, [this](std::uint32_t address) { return peek(address); }),
        bus_([this](std::uint32_t address) { return peek(address); },
             [this](std::uint32_t address, std::uint8_t value) { poke(address, value); }),
        work_domain_("EWRAM", std::span(machine_->bus.memory.wram)),
        fast_domain_("IWRAM", std::span(machine_->bus.memory.iram)),
        palette_domain_("PALRAM", std::span(machine_->ppu.GetPRAM(), 0x400)),
        video_domain_("VRAM", std::span(machine_->ppu.GetVRAM(), 0x18000)),
        oam_domain_("OAM", std::span(machine_->ppu.GetOAM(), 0x400)) {
    const auto bios = params.firmware ? params.firmware(kBios) : std::nullopt;
    if (!bios || bios->size() != kBiosSize) {
      throw std::runtime_error("The Game Boy Advance needs its BIOS, or the free one that comes with Vitrine.");
    }
    std::ranges::copy(*bios, machine_->bus.memory.bios.begin());
    skip_bios_ = !params.sync_settings.get_bool("boot_rom");
    clock_start_ = Calendar::from_text(params.sync_settings.get_string("clock_start")).value_or(Calendar{});
    if (clock_start_.year < kFirstYear) {
      throw std::runtime_error("The Game Boy Advance's clock setting must be a date and time from 2000: "
                               "YYYY-MM-DD HH:MM:SS.");
    }
    for (std::size_t index = 0; index < kButtons.size(); ++index) {
      buttons_[index] = controller_.add_button(kButtons[index].control, "Controls");
    }
    for (std::size_t index = 0; index < tilt_.size(); ++index) {
      tilt_[index] = controller_.add_axis(index == 0 ? "Tilt X" : "Tilt Y", {-kFullTilt, kFullTilt, 0}, "Sensors");
    }
    for (std::size_t index = 0; index < kTiltButtons.size(); ++index) {
      tilt_buttons_[index] = controller_.add_button(kTiltButtons[index], "Sensors");
    }
    for (std::size_t index = 0; index < kSunButtons.size(); ++index) {
      sun_buttons_[index] = controller_.add_button(kSunButtons[index], "Sensors");
    }
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(fast_domain_);
    add_domain(work_domain_);
    add_domain(bus_);
    add_domain(palette_domain_);
    add_domain(video_domain_);
    add_domain(oam_domain_);
    add_domain(rom_domain_);
    add_domain(save_domain_);
    offer<MediaBay>(bay_);
    offer<Vibration>(*this);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    put_settings(params.settings);
    insert({});
    power_on();
  }

  // ---- emu::Core ----
  std::span<const Motors> motors() const override { return motors_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    auto& scheduler = machine_->scheduler;
    const std::uint64_t end = scheduler.GetTimestampNow() + static_cast<std::uint64_t>(kFrameCycles - frame_cycle_);
    machine_->apu.BeginFrame(end - static_cast<std::uint64_t>(kFrameCycles));
    machine_->keypad.input.polled = false;
    machine_->keypad.SetKeys(keys(input));
    move_sensors(input);
    std::uint64_t before = scheduler.GetTimestampNow();
    int motor_cycles = 0; // games switch it on and off within a frame for less than its full strength
    while (before < end) {
      if (!machine_->Halted()) {
        debug_.instruction(debug_.pc(), machine_->cpu.IRQLine() && machine_->cpu.state.cpsr.f.mask_irq == 0);
      }
      machine_->Step(end);
      const std::uint64_t now = scheduler.GetTimestampNow();
      advance_clock(static_cast<int>(now - before));
      motor_cycles += motor_ && motor_->on() ? static_cast<int>(now - before) : 0;
      before = now;
    }
    motors_[0].strong = std::min(1.0f, static_cast<float>(motor_cycles) / static_cast<float>(kFrameCycles));
    run_clock();
    polled_ = machine_->keypad.input.polled;
    draw();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {pixels_.data(), kWidth, kHeight, kWidth, kWidth, kHeight};
  }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kLoudest = 56;
    machine_->apu.SetOutput(&synth_, static_cast<int>(settings.get_int("volume")) * kLoudest / 100);
    slow_ = settings.get_bool("slow_lcd");
    colors_ = panel_colors(model_.dark, settings.get_bool("panel_colors"));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("gba", 1, [&] {
      cartridge_slot_.sync_state(archive);
      batteries_.sync_state(archive);
      machine_->Sync(archive);
      archive.sync("clock_part", clock_part_);
      archive.sync("sun", sun_);
      archive.sync("sun_held", sun_held_);
      archive.sync_array("tilted", std::span(tilted_));
      archive.sync_array("pixels", std::span(pixels_));
    });
  }

private:
  static constexpr int kFirstYear = 2000;
  static constexpr int kFullTilt = 100;

  // ---- power: the console has a switch for it and nothing else ----
  void power_on() override {
    machine_->Reset(skip_bios_);
    if (clock_chip_) {
      clock_chip_->Chip().power_on();
      clock_chip_->Chip().set_time(clock_start_.year, clock_start_.month, clock_start_.day, clock_start_.weekday,
                                   clock_start_.hour, clock_start_.minute, clock_start_.second);
    }
    clock_part_ = 0;
    frame_cycle_ = kFrameCycles - kFirstBlank;
  }
  void reset_line() override { power_on(); }

  // ---- the cartridge ----
  void insert(std::span<const std::uint8_t> image) {
    batteries_.remove();
    const gba::Board board = gba::identify_board(image);
    std::unique_ptr<nba::Backup> sram;
    std::unique_ptr<nba::EEPROM> eeprom;
    switch (board.save) {
    case gba::Board::Save::kSram:
      sram = std::make_unique<nba::SRAM>();
      break;
    case gba::Board::Save::kFlash64:
      sram = std::make_unique<nba::FLASH>(nba::FLASH::SIZE_64K);
      break;
    case gba::Board::Save::kFlash128:
      sram = std::make_unique<nba::FLASH>(nba::FLASH::SIZE_128K);
      break;
    case gba::Board::Save::kEeprom:
      eeprom = std::make_unique<nba::EEPROM>(nba::EEPROM::DETECT, machine_->scheduler);
      break;
    case gba::Board::Save::kNone:
      break;
    }
    clock_chip_ = board.clock ? std::make_shared<nba::RTC>(machine_->irq) : nullptr;
    sun_sensor_ = board.sun ? std::make_shared<nba::SolarSensor>() : nullptr;
    gyro_sensor_ = board.gyro ? std::make_shared<nba::GyroSensor>() : nullptr;
    motor_ = board.gyro ? std::make_shared<Motor>() : nullptr;
    std::unique_ptr<nba::GPIO> pins;
    if (clock_chip_ || sun_sensor_ || gyro_sensor_) {
      pins = std::make_unique<nba::GPIO>();
      for (const std::shared_ptr<nba::GPIODevice>& device :
           {std::shared_ptr<nba::GPIODevice>(clock_chip_), std::shared_ptr<nba::GPIODevice>(sun_sensor_),
            std::shared_ptr<nba::GPIODevice>(gyro_sensor_), std::shared_ptr<nba::GPIODevice>(motor_)}) {
        if (device) {
          pins->Attach(device);
        }
      }
    }
    auto tilt = board.tilt ? std::make_unique<nba::TiltSensor>() : nullptr;
    tilt_sensor_ = tilt.get();
    const std::size_t mask = board.mirrors ? std::bit_ceil(image.size()) - 1 : gba::kLargestRom - 1;
    auto& rom = machine_->bus.memory.rom;
    rom = nba::ROM({image.begin(), image.end()}, std::move(sram), std::move(eeprom), std::move(pins), std::move(tilt),
                   static_cast<std::uint32_t>(mask));
    if (const auto memory = rom.BackupMemory(); !memory.empty()) {
      const std::vector<std::uint8_t> empty(memory.size(), 0xFF);
      batteries_.add(sha1_hex(std::as_bytes(image)), memory, empty);
    }
    rom_domain_.rebind(rom.GetRawROM());
    save_domain_.rebind(rom.BackupMemory());
  }

  // The clock chip has a crystal of its own, 512 of the console's clocks to one of its.
  void run_clock() {
    constexpr int kConsoleClocks = kClockHz / devices::S3511::kClockHz;
    if (clock_chip_) {
      clock_part_ += kFrameCycles;
      clock_chip_->Clock(clock_part_ / kConsoleClocks);
      clock_part_ %= kConsoleClocks;
    }
  }

  // ---- what the player does ----
  [[nodiscard]] std::uint16_t keys(const InputFrame& input) const {
    constexpr auto bit = [](nba::Key key) { return 1U << static_cast<unsigned>(key); };
    unsigned held = 0;
    for (std::size_t index = 0; index < kButtons.size(); ++index) {
      if (input.pressed(buttons_[index])) {
        held |= bit(kButtons[index].key);
      }
    }
    // The cross rocks: it can't be down on both sides.
    for (const unsigned both : {bit(nba::Key::Left) | bit(nba::Key::Right), bit(nba::Key::Up) | bit(nba::Key::Down)}) {
      if ((held & both) == both) {
        held &= ~both;
      }
    }
    return static_cast<std::uint16_t>(held);
  }

  // Buttons turn the console bit by bit, and it comes back when they are let go.
  void move_sensors(const InputFrame& input) {
    constexpr int kFurthest = 60;
    constexpr int kStep = 6;
    std::array<int, 2> now{};
    for (std::size_t axis = 0; axis < now.size(); ++axis) {
      const int wanted = (input.pressed(tilt_buttons_[axis * 2 + 1]) ? kFurthest : 0) -
                         (input.pressed(tilt_buttons_[axis * 2]) ? kFurthest : 0);
      tilted_[axis] += std::clamp(wanted - tilted_[axis], -kStep, kStep);
      now[axis] = std::clamp(tilted_[axis] + input.axis(tilt_[axis]), -kFullTilt, kFullTilt);
    }
    if (tilt_sensor_ != nullptr) {
      constexpr int kGravity = 0xD0;
      tilt_sensor_->SetTilt(-now[0] * kGravity / kFullTilt, -now[1] * kGravity / kFullTilt);
    }
    if (gyro_sensor_) {
      constexpr int kFastest = 0x320;
      gyro_sensor_->SetTurn(now[0] * kFastest / kFullTilt);
    }
    const int change = (input.pressed(sun_buttons_[1]) ? 1 : 0) - (input.pressed(sun_buttons_[0]) ? 1 : 0);
    if (change != 0 && !sun_held_) {
      sun_ = std::clamp(sun_ + change, 0, static_cast<int>(kSunLevels.size()) - 1);
    }
    sun_held_ = change != 0;
    if (sun_sensor_) {
      sun_sensor_->SetLightLevel(kSunLevels[static_cast<std::size_t>(sun_)]);
    }
  }

  // ---- the debugger's view, which changes nothing ----
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    auto& bus = machine_->bus;
    switch (address >> 24) {
    case 0x02:
      return bus.memory.wram[address & 0x3FFFF];
    case 0x03:
      return bus.memory.iram[address & 0x7FFF];
    case 0x04: {
      const bool polled = machine_->keypad.input.polled;
      const std::uint8_t value = bus.hw.ReadByte(address);
      machine_->keypad.input.polled = polled;
      return value;
    }
    case 0x05:
      return machine_->ppu.GetPRAM()[address & 0x3FF];
    case 0x06: {
      const std::uint32_t at = address & 0x1FFFF;
      return machine_->ppu.GetVRAM()[at < 0x18000 ? at : at - 0x8000];
    }
    case 0x07:
      return machine_->ppu.GetOAM()[address & 0x3FF];
    default: {
      const std::uint8_t* const byte = bus.GetHostAddress(address, 1);
      return byte != nullptr ? *byte : std::uint8_t{0xFF};
    }
    }
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    switch (address >> 24) {
    case 0x02:
      machine_->bus.memory.wram[address & 0x3FFFF] = value;
      break;
    case 0x03:
      machine_->bus.memory.iram[address & 0x7FFF] = value;
      break;
    case 0x05:
      machine_->ppu.GetPRAM()[address & 0x3FF] = value;
      break;
    case 0x06:
      machine_->ppu.GetVRAM()[(address & 0x1FFFF) < 0x18000 ? address & 0x1FFFF : (address & 0x1FFFF) - 0x8000] = value;
      break;
    case 0x07:
      machine_->ppu.GetOAM()[address & 0x3FF] = value;
      break;
    default:
      break;
    }
  }

  // ---- the panel, whose dots take some pictures to follow ----
  void draw() {
    const std::span picture(machine_->ppu.Picture(), pixels_.size());
    for (std::size_t at = 0; at < pixels_.size(); ++at) {
      const std::uint32_t wanted = colors_[picture[at]];
      pixels_[at] = slow_ ? slow_dot(pixels_[at], wanted, model_.speed) : wanted;
    }
  }

  const Model& model_;
  std::unique_ptr<Machine> machine_;
  std::shared_ptr<nba::RTC> clock_chip_;
  std::shared_ptr<nba::SolarSensor> sun_sensor_;
  std::shared_ptr<nba::GyroSensor> gyro_sensor_;
  std::shared_ptr<Motor> motor_;
  std::array<Motors, 1> motors_{};
  nba::TiltSensor* tilt_sensor_ = nullptr; // the cartridge's
  CartridgeBatteries batteries_{"GameBoyAdvance-cartridges"};
  Calendar clock_start_;
  bool skip_bios_ = false;
  std::vector<std::uint32_t> colors_; // of the fifteen bits
  std::vector<std::uint32_t> pixels_;
  std::array<std::size_t, kButtons.size()> buttons_{};
  std::array<std::size_t, 2> tilt_{};
  std::array<std::size_t, kTiltButtons.size()> tilt_buttons_{};
  std::array<std::size_t, kSunButtons.size()> sun_buttons_{};
  std::array<int, 2> tilted_{};
  int sun_ = kSunAtStart;
  bool sun_held_ = false;
  int clock_part_ = 0;
  bool slow_ = true;

  ImageSlot cartridge_slot_;
  SlotBay bay_;
  gba::Debug debug_;
  AddressDomain bus_;
  ByteSpanDomain work_domain_;
  ByteSpanDomain fast_domain_;
  ByteSpanDomain palette_domain_;
  ByteSpanDomain video_domain_;
  ByteSpanDomain oam_domain_;
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain save_domain_{"SRAM", std::span<std::uint8_t>{}};
};

class GbaFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"gba",
                                "NanoBoyAdvance",
                                "Game Boy Advance",
                                "Nintendo Game Boy Advance, SP and Micro",
                                "fleroviux and the NanoBoyAdvance contributors; Vitrine contributors",
                                "Nintendo's 32-bit handheld of 2001, the folding SP with a light, and the small Game "
                                "Boy Micro of 2005.",
                                "Nintendo",
                                2001};
    return kInfo;
  }

  [[nodiscard]] bool flat_screen(std::string_view /*model*/) const override { return true; }
  [[nodiscard]] emu::LcdDots lcd_dots(std::string_view /*model*/) const override { return emu::LcdDots::Dark; }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr const char* kProcessor = "ARM7TDMI, 16.78 MHz";
    static constexpr const char* kSound = "2 pulses, 4-bit samples and noise, and 2 channels of 8-bit samples, in stereo";
    static constexpr const char* kMemory = "32K and 256K, 96K for the picture";
    static constexpr ModelParts kParts[] = {
        {"gba", kProcessor, "liquid crystal display of 240 by 160 dots, 32768 colours", kSound, kMemory, "cartridge"},
        {"sp", kProcessor, "liquid crystal display of 240 by 160 dots with a light in front, 32768 colours", kSound,
         kMemory, "cartridge"},
        {"sp_bright", kProcessor, "liquid crystal display of 240 by 160 dots with a light behind, 32768 colours", kSound,
         kMemory, "cartridge"},
        {"micro", kProcessor, "liquid crystal display of 240 by 160 dots with a light behind, 32768 colours", kSound,
         kMemory, "cartridge"}};
    return kParts;
  }

  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const Model& model : kModels) {
        models.push_back({model.value, model.name});
      }
      schema.add_enum("model", "Model",
                      "They all run the same games. The first and the SP have a darker screen, for which most games "
                      "were drawn; the later SP and the Micro have a brighter one that follows faster.",
                      "gba", std::move(models));
      schema.add_bool("boot_rom", "Start-up", "Start with the console's own program, which shows the logo. Off, the "
                      "game starts at once.",
                      true);
      schema.add_string("clock_start", "Clock start",
                        "The date and time that a cartridge's clock starts at, as YYYY-MM-DD HH:MM:SS, from the year "
                        "2000.",
                        "2004-01-01 12:00:00");
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_bool("slow_lcd", "Slow LCD",
                      "The panels are slow: what moves leaves a trail. Games that show something in every other picture "
                      "to make it look transparent flicker without this.",
                      true);
      schema.add_bool("panel_colors", "Colours as on the panel",
                      "The first console's and the SP's panels are darker and paler than a monitor, and games are drawn "
                      "for them. Off shows the numbers as they are, as the later panels nearly do.",
                      true);
      schema.add_int("volume", "Volume", "", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kBios,
         "Game Boy Advance BIOS",
         false, // a free one is shipped
         {{"300c20df6731a33952ded8c436f7f186d25d3492", kBiosSize, "gba_bios.bin", KnownDump::Status::Ideal},
          {"756f7e25a6204d224b3cd5212f4db60c85d05889", kBiosSize, "cult_of_gba_bios.bin",
           KnownDump::Status::Acceptable}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return {{"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
            {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
            {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
            {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
            {"P1 A", "X, Pad1 A"},
            {"P1 B", "Z, Pad1 X, Pad1 B"},
            {"P1 L", "A, Pad1 LB"},
            {"P1 R", "S, Pad1 RB"},
            {"P1 Select", "Backspace, Pad1 Back"},
            {"P1 Start", "Return, Pad1 Start"},
            {"Tilt Left", "J, Pad1 RStickLeft"},
            {"Tilt Right", "L, Pad1 RStickRight"},
            {"Tilt Up", "I, Pad1 RStickUp"},
            {"Tilt Down", "K, Pad1 RStickDown"},
            {"Less Sun", "O"},
            {"More Sun", "P"}};
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(find_model(params.sync_settings.get_string("model")), params);
  }
};

} // namespace

const emu::CoreFactory& gba_factory() {
  static const GbaFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
