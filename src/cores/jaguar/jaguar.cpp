// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Atari's Jaguar of 1993: Tom and Jerry, each with a RISC processor of its own, and a 68000 that Atari called the
// manager. Everything but the 68000 is in board.h.
//
//   000000h  2M of DRAM; until the memory has been set up, the boot ROM
//   800000h  the cartridge, up to 6M
//   E00000h  the boot ROM, 128K
//   F00000h  Tom: the registers, the colours, the line buffers, the GPU with 4K of memory, the blitter
//   F10000h  Jerry: the timers, the controllers, the DSP with 8K of memory, the serial port, 1K of waves
//
// Time is in ticks of 26.59 MHz, two to a cycle of the 68000. See docs/jaguar.md.

#include "cores/jaguar/jaguar.h"

#include "Moira.h"
#include "common/sha1.h"
#include "cores/jaguar/board.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/m68000_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"

#include <algorithm>
#include <array>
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
namespace atarijaguar {

using namespace vitrine::emu;
using jaguar::Board;
using jaguar::Jerry;
using jaguar::Memory;
using jaguar::Tom;

struct Model {
  const char* value;
  const char* name;
  int clock_hz;
  bool ntsc;
};
constexpr std::array<Model, 2> kModels = {{{"ntsc", "Atari Jaguar (America, NTSC)", 26'590'906, true},
                                           {"pal", "Atari Jaguar (Europe, PAL)", 26'593'900, false}}};
constexpr const char* kBootRom = "jaguar.boot";
constexpr const char* kWaveRom = "jaguar.wave";
constexpr std::size_t kWaveSize = 0x1000;
constexpr std::uint32_t kAddressMask = 0xFFFFFF;

const Model& find_model(std::string_view value) {
  const auto found = std::ranges::find(kModels, value, &Model::value);
  return found != kModels.end() ? *found : kModels.front();
}

constexpr int field_ticks(const Model& model) {
  const Tom::Region region = model.ntsc ? Tom::kNtsc : Tom::kPal;
  return region.half_line * region.half_lines;
}

class Machine;

class Processor final : public Moira {
public:
  explicit Processor(Machine& machine) : machine_(machine) {}

  using Moira::sync;

  void execute_instruction() {
    try {
      execute();
    } catch (const BusError&) {
      // A second fault while the first is taken stops a 68000 (MC68000 User's Manual, "Double Bus Fault").
      flags |= State::HALTED;
      setPC(getPC0());
    }
  }
  [[nodiscard]] bool stopped() const { return (flags & State::STOPPED) != 0; }

  Machine& machine_;
};

struct CpuArchive {
  StateArchive& archive;

  template <class T>
  CpuArchive& operator<<(T& value) {
    archive.sync("CPU", value);
    return *this;
  }
};

struct ButtonName {
  const char* name;
  std::uint32_t bit;
  const char* keys; // the first player's
  const char* pad;  // of a gamepad
};
constexpr std::array<ButtonName, 21> kButtons = {{{"Up", Jerry::kUp, "Up", "Up"},
                                                  {"Down", Jerry::kDown, "Down", "Down"},
                                                  {"Left", Jerry::kLeft, "Left", "Left"},
                                                  {"Right", Jerry::kRight, "Right", "Right"},
                                                  {"A", Jerry::kA, "Z", "A"},
                                                  {"B", Jerry::kB, "X", "B"},
                                                  {"C", Jerry::kC, "C", "X"},
                                                  {"Option", Jerry::kOption, "Return", "Start"},
                                                  {"Pause", Jerry::kPause, "Tab", "Back"},
                                                  {"1", Jerry::k1, "1", ""},
                                                  {"2", Jerry::k2, "2", ""},
                                                  {"3", Jerry::k3, "3", ""},
                                                  {"4", Jerry::k4, "4", ""},
                                                  {"5", Jerry::k5, "5", ""},
                                                  {"6", Jerry::k6, "6", ""},
                                                  {"7", Jerry::k7, "7", ""},
                                                  {"8", Jerry::k8, "8", ""},
                                                  {"9", Jerry::k9, "9", ""},
                                                  {"Star", Jerry::kStar, "Q", "LB"},
                                                  {"0", Jerry::k0, "0", "Y"},
                                                  {"Hash", Jerry::kHash, "W", "RB"}}};

void check_cartridge(std::span<const std::uint8_t> image, const std::string& /*name*/) {
  constexpr std::size_t kSmallest = 0x2000;
  if (image.size() < kSmallest || image.size() > Memory::kCartridgeSize)
    throw std::runtime_error("A Jaguar cartridge has between 8K and 6M.");
}

// The class is in this file because Moira is built in a private namespace for this core.
class Machine final : public MachineBase {
public:
  Machine(const Model& model, const CoreCreateParams& params)
      : MachineBase(model.name, model.clock_hz, field_ticks(model)), pal_(!model.ntsc),
        board_(std::make_unique<Board>(model.ntsc)),
        cartridge_slot_({"cartridge", "Cartridge", {"j64", "jag"}, false}, check_cartridge,
                        [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
                          insert(image, restored);
                        }) {
    load_roms(params);
    for (std::size_t player = 0; player < buttons_.size(); ++player) {
      for (std::size_t index = 0; index < kButtons.size(); ++index)
        buttons_[player][index] =
            controller_.add_button("P" + std::to_string(player + 1) + " " + kButtons[index].name, "Controls");
    }
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(bus_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(batteries_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    read_pads(input);
    put_eeprom();
    // With its picture turned off the console makes no fields.
    constexpr int kLongest = 1'000'000;
    const std::int64_t begun = clock_;
    while (!board_->tom().take_field() && clock_ - begun < kLongest)
      run_slice();
    const auto ticks = static_cast<int>(clock_ - begun);
    play(begun, ticks);
    take_eeprom();
    polled_ = board_->jerry().take_polled();
    return end_frame(flags, ticks);
  }

  [[nodiscard]] VideoView video() const override {
    const Tom& tom = board_->tom();
    return {tom.pixels().data(), tom.width(), tom.rows(), Tom::kShownTicks, pal_ ? 768 : 640, tom.rows() * 2};
  }

  void put_settings(const SettingsValues& settings) override { volume_ = static_cast<int>(settings.get_int("volume")); }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("jaguar", 1, [&] {
      cartridge_slot_.sync_state(archive);
      batteries_.sync_state(archive);
      CpuArchive adapter{archive};
      cpu_.serialize(adapter);
      board_->sync_state(archive);
      archive.sync_array("ram", board_->memory().ram());
      archive.sync("host_time", host_time_);
      archive.sync("level", level_);
      archive.sync_array("output", std::span(output_));
    });
    if (archive.is_reading())
      take_eeprom();
  }

  // ---- the 68000's bus ----
  void advance(int cycles) { host_time_ += std::int64_t{cycles} * kTicksPerCycle * kPart; }

  std::uint16_t bus_read(std::uint32_t address) {
    debug_.ram_access(address & kAddressMask, false);
    host_time_ += board_->host_wait(address, false);
    return board_->host_read(address, now());
  }
  void bus_write(std::uint32_t address, std::uint16_t value) {
    debug_.ram_access(address & kAddressMask, true);
    host_time_ += board_->host_wait(address, true);
    board_->host_write(address, value, now());
    set_level();
  }
  void bus_write_byte(std::uint32_t address, std::uint8_t value) {
    debug_.ram_access(address & kAddressMask, true);
    host_time_ += board_->host_wait(address, true);
    board_->host_write_byte(address, value, now());
    set_level();
  }
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    address &= kAddressMask;
    if (address < Memory::kCartridgeStart && board_->tom().boot_everywhere())
      address = Memory::kBootStart | (address & (Memory::kBootSize - 1));
    return board_->peek(address);
  }
  void poke(std::uint32_t address, std::uint8_t value) { board_->poke(address, value); }

private:
  static constexpr int kPart = 100; // the 68000's time is in hundredths of a tick
  static constexpr int kTicksPerCycle = 2;
  static constexpr int kInterruptLevel = 2;

  [[nodiscard]] std::int64_t now() const { return host_time_ / kPart; }

  void run_slice() {
    const std::int64_t end = board_->begin_slice(clock_);
    set_level();
    const bool first = board_->host_first();
    if (!first)
      board_->run_rest();
    host_time_ += std::int64_t{board_->taken()} * kPart;
    set_level();
    while (host_time_ < end * kPart) {
      debug_.instruction(cpu_.getPC(), false);
      cpu_.execute_instruction();
    }
    board_->set_host_stopped(cpu_.stopped());
    if (first)
      board_->run_rest();
    advance_clock(static_cast<int>(end - clock_));
  }

  void set_level() {
    if (const int level = board_->tom().calls_host() ? kInterruptLevel : 0; level != level_) {
      level_ = level;
      cpu_.setIPL(static_cast<std::uint8_t>(level));
    }
  }

  void play(std::int64_t begun, int ticks) {
    constexpr int kFull = 100;
    constexpr int kHalf = 2; // room for both processors' loudest
    auto& samples = board_->samples();
    for (const Board::Sample& sample : samples) {
      const std::array<std::int32_t, 2> levels{sample.left * volume_ / (kHalf * kFull),
                                               sample.right * volume_ / (kHalf * kFull)};
      const std::int64_t time = std::clamp<std::int64_t>(sample.time - begun, 0, ticks - 1);
      synth_.add_delta(static_cast<std::uint32_t>(time), levels[0] - output_[0], levels[1] - output_[1]);
      output_ = levels;
    }
    samples.clear();
  }

  // ---- what is put in ----
  void load_roms(const CoreCreateParams& params) {
    const auto boot = params.firmware ? params.firmware(kBootRom) : std::nullopt;
    if (!boot || boot->size() != Memory::kBootSize)
      throw std::runtime_error("The Jaguar needs its boot ROM, jagboot.rom of 128K: see the firmware manager.");
    std::ranges::copy(*boot, board_->memory().boot().begin());
    const auto wave = params.firmware(kWaveRom);
    if (wave && wave->size() == kWaveSize) {
      auto& words = board_->wave_rom();
      for (std::size_t index = 0; index < words.size(); ++index)
        for (std::size_t byte = 0; byte < 4; ++byte)
          words[index] = words[index] << 8 | (*wave)[4 * index + byte];
    } else if (params.message) {
      params.message("Jerry's ROM of waves, jagwave.rom, isn't there: a few sounds will be missing.");
    }
  }

  void insert(std::span<const std::uint8_t> image, bool restored) {
    batteries_.remove();
    board_->memory().insert_cartridge(image);
    eeprom_.fill(0);
    if (!image.empty())
      batteries_.insert(sha1_hex(std::as_bytes(image)), eeprom_);
    if (!restored)
      power_on();
  }

  // The battery's file leaves out noughts, and a blank memory is all ones: it is kept turned over.
  void put_eeprom() {
    std::array<std::uint16_t, devices::Nmc93c46::kWords> words{};
    for (std::size_t index = 0; index < words.size(); ++index)
      words[index] = static_cast<std::uint16_t>((eeprom_[2 * index] << 8 | eeprom_[2 * index + 1]) ^ 0xFFFF);
    board_->jerry().eeprom().set_words(words);
  }
  void take_eeprom() {
    const auto& words = board_->jerry().eeprom().words();
    for (std::size_t index = 0; index < words.size(); ++index) {
      const unsigned word = words[index] ^ 0xFFFFU;
      eeprom_[2 * index] = static_cast<std::uint8_t>(word >> 8);
      eeprom_[2 * index + 1] = static_cast<std::uint8_t>(word & 0xFF);
    }
  }

  // ---- power and reset ----
  void power_on() override {
    board_->power_on();
    start();
  }
  void reset_line() override {
    board_->reset();
    start();
  }
  void start() {
    host_time_ = clock_ * kPart;
    level_ = 0;
    cpu_.setIPL(0);
    cpu_.reset();
  }

  void read_pads(const InputFrame& input) {
    for (std::size_t player = 0; player < buttons_.size(); ++player) {
      std::uint32_t held = 0;
      for (std::size_t index = 0; index < kButtons.size(); ++index)
        held |= input.pressed(buttons_[player][index]) ? kButtons[index].bit : 0U;
      board_->jerry().set_pad(static_cast<int>(player), held);
    }
  }

  class SystemBus final : public MemoryDomain {
  public:
    explicit SystemBus(Machine& machine) : machine_(machine) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return kAddressMask + 1ULL; }
    [[nodiscard]] Endian endian() const override { return Endian::Big; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return machine_.peek(static_cast<std::uint32_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_.poke(static_cast<std::uint32_t>(address), value);
    }

  private:
    Machine& machine_;
  };

  const bool pal_;
  std::unique_ptr<Board> board_;
  Processor cpu_{*this};
  std::array<std::array<std::size_t, kButtons.size()>, Jerry::kPads> buttons_{};
  std::array<std::uint8_t, 2 * devices::Nmc93c46::kWords> eeprom_{};
  std::array<std::int32_t, 2> output_{};
  std::int64_t host_time_ = 0;
  int level_ = 0;
  int volume_ = 0;
  CartridgeBatteries batteries_{"Jaguar-cartridges"};
  ImageSlot cartridge_slot_;
  SlotBay bay_;
  M68000Debug<Processor> debug_{cpu_, clock_};
  SystemBus bus_{*this};
  ByteSpanDomain ram_domain_{"RAM", board_->memory().ram()};
};

Machine& board(const Moira& cpu) { return static_cast<const Processor&>(cpu).machine_; }

void Moira::sync(int cycles) {
  clock += cycles;
  board(*this).advance(cycles);
}

std::uint8_t Moira::read8(std::uint32_t address) const {
  const std::uint16_t word = board(*this).bus_read(address);
  return static_cast<std::uint8_t>((address & 1) != 0 ? word & 0xFF : word >> 8);
}
std::uint16_t Moira::read16(std::uint32_t address) const { return board(*this).bus_read(address); }
std::uint32_t Moira::read32(std::uint32_t address) const {
  const std::uint32_t high = read16(address);
  return (high << 16) | read16(address + 2);
}
void Moira::write8(std::uint32_t address, std::uint8_t value) const { board(*this).bus_write_byte(address, value); }
void Moira::write16(std::uint32_t address, std::uint16_t value) const { board(*this).bus_write(address, value); }
void Moira::write32(std::uint32_t address, std::uint32_t value) const {
  write16(address, static_cast<std::uint16_t>(value >> 16));
  write16(address + 2, static_cast<std::uint16_t>(value & 0xFFFF));
}
std::uint16_t Moira::read16Dasm(std::uint32_t address) const {
  return static_cast<std::uint16_t>((board(*this).peek(address) << 8) | board(*this).peek(address + 1));
}
// Tom gives the vector itself, and has only the one.
IrqMode Moira::readIrqVector(std::uint8_t /*level*/, std::uint8_t* vector) const {
  constexpr std::uint8_t kVector = 64;
  *vector = kVector;
  return IrqMode::USER;
}

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_READ16_DASM
#define VITRINE_MOIRA_HOST_READ_IRQ_VECTOR
#include "moira_hooks.h"

class JaguarFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"jaguar",
                                "",
                                "Jaguar",
                                "Atari Jaguar",
                                "Aaron Giles, David Raingeard, James Hammons, Ville Linde, Olivier Galibert, "
                                "Vitrine contributors",
                                "Atari's last console, of 1993, with five processors on two chips.",
                                "Atari",
                                1993};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static const std::vector<ModelParts> kParts = [] {
      std::vector<ModelParts> parts;
      for (const Model& model : kModels)
        parts.push_back({model.value, "Motorola 68000, 13.3 MHz; Tom's GPU and Jerry's DSP, 26.6 MHz",
                         "Atari Tom: an object processor and a blitter, up to 24 bits of colour",
                         "Atari Jerry, 16-bit stereo", "2M", "cartridge"});
      return parts;
    }();
    return kParts;
  }

  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const Model& model : kModels)
        models.push_back({model.value, model.name});
      schema.add_enum("model", "Model",
                      "The same cartridges run in both: the European one draws 50 pictures a second and not 60.",
                      "ntsc", std::move(models));
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Volume", "", 100, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {kBootRom,
         "Jaguar: the boot ROM",
         true,
         {{"f8991b0c385f4e5002fa2a7e2f5e61e8c5213356", Memory::kBootSize, "jagboot.rom"}}},
        {kWaveRom,
         "Jaguar: the waves in Jerry's ROM",
         false,
         {{"58117e11fd6478c521fbd3fdbe157f39567552f0", kWaveSize, "jagwave.rom"}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> keys;
    constexpr std::size_t kCross = 4;
    for (std::size_t player = 0; player < Jerry::kPads; ++player) {
      const std::string number = std::to_string(player + 1);
      const std::string pad = "Pad" + number + " ";
      for (std::size_t index = 0; index < kButtons.size(); ++index) {
        const ButtonName& button = kButtons[index];
        std::string binding = player == 0 ? button.keys : "";
        const auto add = [&binding](const std::string& more) { binding += (binding.empty() ? "" : ", ") + more; };
        if (*button.pad != '\0')
          add(pad + button.pad);
        if (index < kCross)
          add(pad + "LStick" + button.pad);
        if (!binding.empty())
          keys["P" + number + " " + button.name] = binding;
      }
    }
    return keys;
  }

  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(find_model(params.sync_settings.get_string("model")), params);
  }
};

} // namespace atarijaguar

const emu::CoreFactory& jaguar_factory() {
  static const atarijaguar::JaguarFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
