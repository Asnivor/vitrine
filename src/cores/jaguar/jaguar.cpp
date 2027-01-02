// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Atari's Jaguar of 1993: Tom and Jerry, each with a RISC processor of its own, and a 68000 that Atari called the
// manager. Everything but the 68000 is in board.h.
//
//   000000h  2M of DRAM; until the memory has been set up, the boot ROM
//   800000h  the cartridge, up to 6M; with the CD unit, that one's ROM until it takes it away
//   DFFF00h  the CD unit's registers (cd_unit.h)
//   E00000h  the boot ROM, 128K
//   F00000h  Tom: the registers, the colours, the line buffers, the GPU with 4K of memory, the blitter
//   F10000h  Jerry: the timers, the controllers, the DSP with 8K of memory, the serial port, 1K of waves
//
// Time is in ticks of 26.59 MHz, two to a cycle of the 68000. See docs/jaguar.md.

#include "cores/jaguar/jaguar.h"

#include "Moira.h"
#include "common/sha1.h"
#include "cores/jaguar/board.h"
#include "cores/jaguar/program_file.h"
#include "cores/shared/cartridge_batteries.h"
#include "cores/shared/disc_slot.h"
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
using jaguar::ProgramFile;
using jaguar::read_program_file;
using jaguar::Tom;

struct Model {
  const char* value;
  const char* name;
  int clock_hz;
  bool ntsc;
  bool cd;
};
constexpr std::array<Model, 4> kModels = {
    {{"ntsc", "Atari Jaguar (America, NTSC)", 26'590'906, true, false},
     {"pal", "Atari Jaguar (Europe, PAL)", 26'593'900, false, false},
     {"cd-ntsc", "Atari Jaguar with the Jaguar CD (America, NTSC)", 26'590'906, true, true},
     {"cd-pal", "Atari Jaguar with the Jaguar CD (Europe, PAL)", 26'593'900, false, true}}};
constexpr const char* kBootRom = "jaguar.boot";
constexpr const char* kWaveRom = "jaguar.wave";
constexpr const char* kCdRom = "jaguar.cd";
constexpr std::size_t kCdRomSize = 0x40000;
constexpr const char* kCdSettings = "Jaguar CD"; // as the batteries call the unit's own memory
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

constexpr std::size_t kMostPlayers = Jerry::kPorts * Jerry::kSockets;
constexpr std::size_t kCross = 4; // the first of kButtons
constexpr std::size_t kLeftButton = 2, kRightButton = 3;
// A rotary controller's knob: the movement of a mouse that is one of its steps, a held key's steps in a frame, and the
// most in a frame (Tempest 2000 looks six to eight times).
constexpr int kMouseStep = 4;
constexpr int kHeldSteps = 1;
constexpr int kMostSteps = 5;

void check_cartridge(std::span<const std::uint8_t> image, const std::string& name) {
  static_cast<void>(read_program_file(image, name));
}

// What the boot ROM has written by the time it starts a cartridge, for a program that it can't check. Tom's registers:
struct TomValue {
  std::uint32_t offset;
  std::uint16_t ntsc;
  std::uint16_t pal;
};
constexpr std::array<TomValue, 20> kTomBooted = {
    {{0x00, 0x1865, 0x1865}, {0x02, 0x35CC, 0x35CC}, {0x20, 0x1000, 0x1000}, {0x22, 0x0000, 0x0000},
     {0x2E, 0x034C, 0x0352}, {0x30, 0x06B1, 0x06AF}, {0x32, 0x007D, 0x009E}, {0x34, 0x06CD, 0x06D5},
     {0x36, 0x028B, 0x0259}, {0x38, 0x00CB, 0x00CB}, {0x3A, 0x00CB, 0x00CB}, {0x3C, 0x0681, 0x0681},
     {0x3E, 0x020B, 0x026F}, {0x40, 0x01F4, 0x0258}, {0x42, 0x0018, 0x0022}, {0x44, 0x0205, 0x026A},
     {0x46, 0x0026, 0x0026}, {0x48, 0x0206, 0x0206}, {0x54, 0x030E, 0x030E}, {0x28, 0x06C1, 0x06C1}}};

// The class is in this file because Moira is built in a private namespace for this core.
class Machine final : public MachineBase {
public:
  Machine(const Model& model, const CoreCreateParams& params)
      : MachineBase(model.name, model.clock_hz, field_ticks(model)), pal_(!model.ntsc), field_(field_ticks(model)),
        board_(std::make_unique<Board>(model.ntsc, model.cd ? model.clock_hz : 0)),
        cartridge_slot_({"cartridge", "Cartridge", {"j64", "jag", "rom", "cof", "abs"}, false}, check_cartridge,
                        [this](std::span<const std::uint8_t> image, const std::string& name, bool restored) {
                          insert(image, name, restored);
                        }),
        disc_slot_("cdrom", "CD", [this](const devices::optical::CdImage* disc, bool /*restored*/) {
          board_->cd_unit()->insert(disc);
        }) {
    load_roms(params);
    const std::string& eeprom = params.sync_settings.get_string("eeprom");
    if (eeprom == "93c56") {
      board_->jerry().set_eeprom_kind(devices::Nmc93c46::Kind::k93C56);
    } else if (eeprom == "93c66") {
      board_->jerry().set_eeprom_kind(devices::Nmc93c46::Kind::k93C66);
    } else if (eeprom == "93c76") {
      board_->jerry().set_eeprom_kind(devices::Nmc93c46::Kind::k93C76);
    } else if (eeprom == "93c86") {
      board_->jerry().set_eeprom_kind(devices::Nmc93c46::Kind::k93C86);
    }
    for (int port = 0; port < Jerry::kPorts; ++port) {
      const std::string& plugged = params.sync_settings.get_string("port" + std::to_string(port + 1));
      const auto kind = plugged == "teamtap"  ? Jerry::Plugged::TeamTap
                        : plugged == "rotary" ? Jerry::Plugged::Rotary
                                              : Jerry::Plugged::Pad;
      board_->jerry().plug(port, kind);
      for (int socket = 0; socket < (kind == Jerry::Plugged::TeamTap ? Jerry::kSockets : 1); ++socket)
        add_player(port, socket, kind == Jerry::Plugged::Rotary);
    }
    add_power_buttons();
    bay_.attach(cartridge_slot_);
    if (model.cd) {
      bay_.attach(disc_slot_);
      load_cd_rom(params);
      batteries_.add(kCdSettings, std::span(cd_eeprom_).first(2 * board_->cd_unit()->eeprom().words().size()));
    }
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
    read_pads(input, clock_);
    put_eeproms();
    // With its picture turned off the console makes no fields.
    constexpr int kLongest = 1'000'000;
    const std::int64_t begun = clock_;
    while (!board_->tom().take_field() && clock_ - begun < kLongest)
      run_slice();
    const auto ticks = static_cast<int>(clock_ - begun);
    play(begun, ticks);
    take_eeproms();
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
    archive.section("jaguar", 2, [&] {
      if (archive.section_version() >= 2) {
        for (Knob& knob : knobs_) {
          archive.sync("knob", knob.place);
          archive.sync("knob_moved", knob.moved);
        }
      }
      cartridge_slot_.sync_state(archive);
      if (board_->cd_unit() != nullptr)
        disc_slot_.sync_state(archive);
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
      take_eeproms();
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
  static constexpr std::uint16_t kBootedStatus = 0x2000;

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

  void load_cd_rom(const CoreCreateParams& params) {
    auto rom = params.firmware ? params.firmware(kCdRom) : std::nullopt;
    if (!rom || rom->size() != kCdRomSize)
      throw std::runtime_error("The Jaguar CD needs its ROM, jag_cd.bin of 256K: see the firmware manager.");
    board_->memory().set_unit_rom(*rom);
  }

  void insert(std::span<const std::uint8_t> image, const std::string& name, bool restored) {
    batteries_.remove();
    program_ = image.empty() ? ProgramFile{} : read_program_file(image, name);
    board_->memory().insert_cartridge(program_.cartridge);
    eeprom_.fill(0);
    board_->insert_memory_track(is_memory_track(program_.cartridge));
    if (auto* chip = board_->memory_track(); chip != nullptr) {
      batteries_.add(sha1_hex(std::as_bytes(image)), chip->charges());
    } else if (!image.empty()) {
      batteries_.add(sha1_hex(std::as_bytes(image)), cartridge_eeprom());
    }
    if (board_->cd_unit() != nullptr)
      batteries_.add(kCdSettings, std::span(cd_eeprom_).first(2 * board_->cd_unit()->eeprom().words().size()));
    if (!restored)
      power_on();
  }

  // Its header says with a 2 in the long word at 800408h that it goes back to what started it, a CD unit.
  [[nodiscard]] static bool is_memory_track(std::span<const std::uint8_t> cartridge) {
    constexpr std::size_t kSize = 0x20000;
    return cartridge.size() == kSize && cartridge[0x40B] == 2;
  }

  using EepromBytes = std::array<std::uint8_t, 2 * devices::Nmc93c46::kMostWords>;
  [[nodiscard]] std::span<std::uint8_t> cartridge_eeprom() {
    return std::span(eeprom_).first(2 * board_->jerry().eeprom().words().size());
  }

  // The battery's file leaves out noughts, and a blank memory is all ones: it is kept turned over.
  static void put(const EepromBytes& bytes, devices::Nmc93c46& chip) {
    std::array<std::uint16_t, devices::Nmc93c46::kMostWords> words{};
    for (std::size_t index = 0; index < words.size(); ++index)
      words[index] = static_cast<std::uint16_t>((bytes[2 * index] << 8 | bytes[2 * index + 1]) ^ 0xFFFF);
    chip.set_words(words);
  }
  static void take(const devices::Nmc93c46& chip, EepromBytes& bytes) {
    const auto& words = chip.words();
    for (std::size_t index = 0; index < words.size(); ++index) {
      const unsigned word = words[index] ^ 0xFFFFU;
      bytes[2 * index] = static_cast<std::uint8_t>(word >> 8);
      bytes[2 * index + 1] = static_cast<std::uint8_t>(word & 0xFF);
    }
  }
  void put_eeproms() {
    put(eeprom_, board_->jerry().eeprom());
    if (auto* unit = board_->cd_unit(); unit != nullptr)
      put(cd_eeprom_, unit->eeprom());
  }
  void take_eeproms() {
    take(board_->jerry().eeprom(), eeprom_);
    if (auto* unit = board_->cd_unit(); unit != nullptr)
      take(unit->eeprom(), cd_eeprom_);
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
    if (program_.start)
      be_booted();
    cpu_.reset();
    if (program_.start)
      cpu_.setSR(kBootedStatus);
  }

  // The boot ROM's part, without it: the chips are set up, the program is in its place, and the 68000 finds the stack
  // and the start where its reset looks for them.
  void be_booted() {
    constexpr std::uint32_t kBootedStack = 0x4000;
    constexpr std::uint32_t kObjects = 0x1000;
    constexpr std::uint16_t kStopObject = 4;
    const auto write = [this](std::uint32_t address, std::uint16_t value) {
      board_->host_write(address, value, now());
    };
    const auto write_long = [&write](std::uint32_t address, std::uint32_t value) {
      write(address, static_cast<std::uint16_t>(value >> 16));
      write(address + 2, static_cast<std::uint16_t>(value & 0xFFFF));
    };
    write_long(kObjects, 0);
    write_long(kObjects + 4, kStopObject);
    for (const TomValue& value : kTomBooted)
      write(Memory::kChipsStart + value.offset, pal_ ? value.pal : value.ntsc);
    for (const std::uint32_t order : {0xF0210CU, 0xF1A10CU}) // both processors are big-endian
      write_long(order, 0x00070007);
    write(0xF10012, pal_ ? 0xE2 : 0xB5); // the sound's and the colour's clocks
    write(0xF10014, 4);
    write(0xF14000, 0x100); // the sound is on
    if (board_->cd_unit() != nullptr)
      write_long(0xDFFF00, 0); // its ROM goes away, and the cartridge is there
    for (const ProgramFile::Piece& piece : program_.memory)
      std::ranges::copy(piece.bytes, board_->memory().ram().begin() + static_cast<std::ptrdiff_t>(piece.address));
    write_long(0, kBootedStack);
    write_long(4, *program_.start);
  }

  struct Player {
    int port = 0;
    int socket = 0;
    bool rotary = false;
    std::array<std::size_t, kButtons.size()> buttons{};
    std::size_t knob = 0;
  };

  // The sockets of the first port come first, so the players count on through both.
  void add_player(int port, int socket, bool rotary) {
    Player player{port, socket, rotary};
    const std::string name = "P" + std::to_string(players_.size() + 1) + " ";
    for (std::size_t index = 0; index < kButtons.size(); ++index)
      player.buttons[index] = controller_.add_button(name + kButtons[index].name, "Controls");
    if (rotary)
      player.knob = controller_.add_axis(name + "Knob X", {-127, 127, 0}, "Mouse");
    players_.push_back(player);
  }

  void read_pads(const InputFrame& input, std::int64_t time) {
    for (const Player& player : players_) {
      std::uint32_t held = 0;
      for (std::size_t index = 0; index < kButtons.size(); ++index)
        held |= input.pressed(player.buttons[index]) ? kButtons[index].bit : 0U;
      if (player.rotary)
        held &= ~(Jerry::kLeft | Jerry::kRight); // the knob has their lines
      board_->jerry().set_pad(player.port, player.socket, held);
      if (player.rotary)
        turn_knob(player, input, time);
    }
  }

  void turn_knob(const Player& player, const InputFrame& input, std::int64_t time) {
    Knob& knob = knobs_[static_cast<std::size_t>(player.port)];
    knob.moved += input.axis(player.knob);
    const int held =
        (input.pressed(player.buttons[kRightButton]) ? 1 : 0) - (input.pressed(player.buttons[kLeftButton]) ? 1 : 0);
    const int steps = std::clamp(knob.moved / kMouseStep + held * kHeldSteps, -kMostSteps, kMostSteps);
    knob.moved %= kMouseStep;
    board_->jerry().set_turn(player.port, {knob.place, knob.place + steps, time, field_});
    knob.place = (knob.place + steps) & 3;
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
  const int field_; // in ticks
  std::unique_ptr<Board> board_;
  Processor cpu_{*this};
  struct Knob {
    std::int32_t place = 0;
    std::int32_t moved = 0; // of a mouse, less than a step
  };
  std::vector<Player> players_;
  std::array<Knob, Jerry::kPorts> knobs_{};
  EepromBytes eeprom_{};
  EepromBytes cd_eeprom_{};
  std::array<std::int32_t, 2> output_{};
  std::int64_t host_time_ = 0;
  int level_ = 0;
  int volume_ = 0;
  CartridgeBatteries batteries_{"Jaguar-cartridges"};
  ImageSlot cartridge_slot_;
  ProgramFile program_;
  DiscSlot disc_slot_;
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
                         model.cd ? "Atari Jerry, 16-bit stereo; CD audio" : "Atari Jerry, 16-bit stereo", "2M",
                         model.cd ? "cartridge, CD of double speed" : "cartridge"});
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
      schema.add_enum(
          "model", "Model",
          "The same cartridges run in all: the European ones draw 50 pictures a second and not 60. The Jaguar CD "
          "stands on the cartridge port, and takes cartridges as well.",
          "ntsc", std::move(models));
      schema.add_enum("eeprom", "Cartridge EEPROM",
                      "The chip in the cartridge that keeps its saves. Nearly all have the smallest one; a game that "
                      "needs a larger one can't save with it.",
                      "93c46",
                      {{"93c46", "93C46 (128 bytes)"},
                       {"93c56", "93C56 (256 bytes)"},
                       {"93c66", "93C66 (512 bytes)"},
                       {"93c76", "93C76 (1 KB)"},
                       {"93c86", "93C86 (2 KB)"}});
      for (const auto& [port, name] : {std::pair{"port1", "Port 1"}, {"port2", "Port 2"}}) {
        schema.add_enum(port, name,
                        "What is plugged in. A Team Tap has four controllers, for games such as NBA Jam and White Men "
                        "Can't Jump. A rotary controller has a knob, turned with the mouse or Left and Right: for "
                        "Tempest 2000, where Pause on both controllers in the game options lets you choose it.",
                        "pad", {{"pad", "Controller"}, {"rotary", "Rotary controller"}, {"teamtap", "Team Tap"}});
      }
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
         {{"58117e11fd6478c521fbd3fdbe157f39567552f0", kWaveSize, "jagwave.rom"}}},
        {kCdRom,
         "Jaguar CD: the unit's own ROM, for the models with it",
         false,
         {{"73883e7a6e9b132452436f7ab1aeaeb0776428e5", kCdRomSize, "jag_cd.bin"},
          {"d61b7b5912118f114ef00cf44966a5ef62e455a5", kCdRomSize, "jagdevcd.bin"}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> keys;
    for (std::size_t player = 0; player < kMostPlayers; ++player) {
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
