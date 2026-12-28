// SPDX-License-Identifier: MIT AND BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// copyright-holders:Nathan Woods, Frank Palazzolo, Fabio Priuli
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Cores/Consoles/Intellivision/Intellivision.MemoryMap.cs,
//               Intellivision.IEmulator.cs (what answers where, and the order of a frame)
// Derived from: MAME @ db241df3f0 src/mame/mattel/intv.cpp, intv_m.cpp, src/devices/bus/intv/{voice,ecs}.cpp (the bus
// requests, the
//               Intellivoice and the Entertainment Computer System)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later. Vitrine's own machine.

// Mattel's Intellivision of 1979: a CP1610, the AY-3-8900-1 STIC for the picture and an AY-3-8914 for the sound and the
// hand controllers. Addresses are of words:
//
//   0000h  the STIC's 64 registers, again to be read at 0040h, and to be written at 4000h, 8000h and C000h
//   0080h  Intellivoice: an SP0256 and its buffer
//   00F0h  Entertainment Computer System: another AY-3-8914, with the keyboard
//   0100h  RAM, 240 bytes
//   01F0h  AY-3-8914
//   0200h  RAM, 352 words, of which the first 240 are the cards on the screen
//   0400h  the rest of the Intellivision II's program
//   1000h  the console's program (EXEC), 4K words of ten bits
//   3000h  graphics ROM, 2K; 3800h  graphics RAM, 512 bytes, again up to 3FFFh and to be written at 7800h, B800h, F800h
//   2000h, 7000h, E000h  the computer's ROMs, by its pages; 4000h  its RAM, 2K
//   and cartridges from 0400h, 2000h and 4000h up
//
// See docs/intellivision.md.

#include "cores/intellivision/intellivision.h"

#include "cores/intellivision/cartridge.h"
#include "cores/intellivision/controls.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cp1610_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/cp1610/cp1610.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/sp0256/sp0256_clocked.h"
#include "devices/video/ay38900/ay38900.h"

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
using devices::Ay38900;
using devices::Ay3891x;
using intellivision::Cartridge;
using intellivision::Extra;
using intellivision::HandControllers;

constexpr int kClockHz = 3'579'545;
constexpr int kCpuTicks = 4; // to a cycle
constexpr int kVoiceHz = 3'120'000;

constexpr std::uint16_t kStart = 0x1000;
constexpr std::uint16_t kInterrupt = 0x1004;
constexpr std::uint16_t kUnmapped = 0xFFFF;

constexpr std::size_t kExecWords = 0x1000;
constexpr std::size_t kExtraWords = 0x100; // of the Intellivision II
constexpr std::size_t kComputerWords = 0x1000;
constexpr std::size_t kVoiceSize = 0x800;
constexpr int kVoiceAt = 0x1000;

// The width of 189 dots of 3.58 MHz on a set, in lines.
constexpr int kVirtualWidth = 325;

// ---- the models ----
struct Model {
  const char* id;
  const char* name;
  const char* exec; // its firmware
  bool computer;
};
constexpr std::array<Model, 4> kModels = {
    {{"intv", "Intellivision", "intv.exec", false},
     {"sears", "Sears Super Video Arcade", "intv.exec_sears", false},
     {"intv2", "Intellivision II", "intv.exec2", false},
     {"ecs", "Intellivision with the Entertainment Computer System", "intv.exec", true}}};

const Model& model_of(const SettingsValues& sync) {
  const auto found = std::ranges::find(kModels, sync.get_string("model"), &Model::id);
  return found != kModels.end() ? *found : kModels.front();
}

struct Firmware {
  const char* id;
  const char* name;
  std::size_t size;
  const char* sha1;
  const char* dump;
  bool required;
};
constexpr std::array<Firmware, 8> kFirmware = {
    {{"intv.exec", "Intellivision EXEC", 0x2000, "5a65b922b562cb1f57dab51b73151283f0e20c7a",
      "RO-3-9502-011 and RO-3-9504-021", true},
     {"intv.grom", "Intellivision graphics ROM", Ay38900::kGromSize, "f9608bb4ad1cfe3640d02844c7ad8e0bcd974917",
      "RO-3-9503-003", true},
     {"intv.exec_sears", "Sears Super Video Arcade EXEC", 0x2000, "834339de056d42a35571cae7fd5b04d1344001e9",
      "Sears EXEC", false},
     {"intv.exec2", "Intellivision II EXEC", 0x2200, "fb821a643b7714ed4c812553cd3f668766fd44ab", "RO-3-9506-010",
      false},
     {"intv.voice", "Intellivoice (SP0256-012)", kVoiceSize, "618563e512ff5665183664f52270fa9606c9d289", "SP0256-012",
      false},
     {"intv.ecs20", "Entertainment Computer System, 2000h", 2 * kComputerWords,
      "083a3e7405b8f8b4b8a5003ca9c31b8d824b535c", "ecs_rom.20", false},
     {"intv.ecs70", "Entertainment Computer System, 7000h", 2 * kComputerWords,
      "eda44a8476fdada1ae90fba0d0287611e2efa074", "ecs_rom.70", false},
     {"intv.ecse0", "Entertainment Computer System, E000h", 2 * kComputerWords,
      "b3c14955f56c57e6f0d8fbb695771946cfcf6582", "ecs_rom.e0", false}}};

std::vector<std::uint8_t> load_firmware(const CoreCreateParams& params, std::string_view id) {
  const auto facts = std::ranges::find(kFirmware, id, &Firmware::id);
  auto data = params.firmware ? params.firmware(std::string(id)) : std::nullopt;
  if (!data || facts == kFirmware.end() || data->size() != facts->size) {
    throw std::runtime_error("The Intellivision needs its firmware (" + std::string(id) +
                             "): see the firmware manager.");
  }
  return std::move(*data);
}

// Words from bytes, the upper one first.
void load_words(std::span<const std::uint8_t> bytes, std::span<std::uint16_t> words) {
  for (std::size_t word = 0; word < words.size() && 2 * word + 1 < bytes.size(); ++word) {
    words[word] = static_cast<std::uint16_t>((bytes[2 * word] << 8) | bytes[2 * word + 1]);
  }
}

std::array<std::uint8_t, Ay38900::kGromSize> load_grom(const CoreCreateParams& params) {
  const auto bytes = load_firmware(params, "intv.grom");
  std::array<std::uint8_t, Ay38900::kGromSize> grom{};
  std::ranges::copy(bytes, grom.begin());
  return grom;
}

// ---- what is fitted ----

// The Entertainment Computer System: ROMs with the start screen and BASIC, RAM, and an AY-3-8914 whose ports have the
// keyboard, the synthesizer or two more hand controllers.
struct Computer {
  static constexpr std::array<const char*, 3> kRoms = {"intv.ecs20", "intv.ecs70", "intv.ecse0"};
  static constexpr std::array<int, 3> kSegments = {0x2, 0x7, 0xE};
  static constexpr std::array<int, 3> kPages = {1, 0, 1};
  static constexpr std::size_t kRamSize = 0x800;

  std::array<std::array<std::uint16_t, kComputerWords>, 3> roms{};
  std::array<std::uint8_t, kRamSize> ram{};
  Ay3891x sound;

  explicit Computer(const CoreCreateParams& params) {
    for (std::size_t rom = 0; rom < kRoms.size(); ++rom) {
      load_words(load_firmware(params, kRoms[rom]), roms[rom]);
    }
  }
  // The ROM that answers at an address, if its page is chosen.
  [[nodiscard]] const std::uint16_t* rom_at(std::uint16_t address, const intellivision::Pages& pages) const {
    for (std::size_t rom = 0; rom < roms.size(); ++rom) {
      if (address >> 12 == kSegments[rom] && pages.of(address) == kPages[rom]) {
        return &roms[rom][address & (kComputerWords - 1)];
      }
    }
    return nullptr;
  }
};

class Intellivision;
struct Link {
  Intellivision* machine_;
  void instruction_start(std::uint16_t pc, bool interrupt);
  std::uint16_t fetch(std::uint16_t address);
  std::uint16_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint16_t value);
  bool external_branch(int /*lines*/) { return false; } // the four lines aren't connected
  [[nodiscard]] std::uint16_t start_address() const { return kStart; }
  [[nodiscard]] bool interrupt_request() const;
  std::uint16_t interrupt_address();
  void terminate_interrupt() {}
};
using Cpu = devices::Cp1610<Link>;

Extra extra_of(const CoreCreateParams& params) {
  if (!model_of(params.sync_settings).computer) {
    return Extra::None;
  }
  const std::string socket(params.sync_settings.get_string("ecs_socket"));
  return socket == "controllers" ? Extra::Controllers : socket == "synthesizer" ? Extra::Synthesizer : Extra::Keyboard;
}

class Intellivision final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  Intellivision(const CoreCreateParams& params, const Model& model)
      : MachineBase(model.name, kClockHz, Ay38900::kFrameCycles * kCpuTicks), extra_(extra_of(params)),
        grom_(load_grom(params)), keys_(controller_, intellivision::key_rows(extra_)),
        hands_(controller_, extra_ == Extra::Controllers ? HandControllers::kMost : 2), link_{this}, cpu_(link_),
        stic_(grom_),
        cartridge_slot_(
            {"cartridge", "Cartridge", {"int", "itv", "bin", "rom"}, false},
            [this](std::span<const std::uint8_t> image, const std::string&) { check_cartridge(image); },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) { insert(image, restored); },
            Cartridge::merge),
        debug_(cpu_, cpu_cycles_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint16_t value) { poke(address, value); }) {
    load_exec(load_firmware(params, model.exec));
    if (model.computer) {
      computer_ = std::make_unique<Computer>(params);
      connect(computer_->sound);
      computer_->sound.port_a_input = [this] { return read_extra(0); };
      computer_->sound.port_b_input = [this] { return read_extra(1); };
    }
    connect(sound_);
    // The master component's right controller is on port A
    sound_.port_a_input = [this] { return read_hand(1); };
    sound_.port_b_input = [this] { return read_hand(0); };
    if (params.sync_settings.get_bool("intellivoice")) {
      voice_.emplace(load_firmware(params, "intv.voice"), devices::Sp0256::Wiring{kVoiceAt, 0xFF, true}, kVoiceHz,
                     kClockHz);
    }
    add_power_buttons();

    bay_.attach(cartridge_slot_);
    add_domain(ram_domain_);
    add_domain(small_ram_domain_);
    add_domain(gram_domain_);
    if (computer_) {
      computer_domain_.rebind(computer_->ram);
      add_domain(computer_domain_);
    }
    add_domain(bus_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  // A frame begins with the interrupt, and ends with the picture's last line.
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keys_.sample(input);
    hands_.sample(input, keys_);
    stic_.begin_blanking();
    next_event_ = 0;
    while (frame_cycle_ < frame_cycles_) {
      while (next_event_ < kEvents && frame_cycle_ >= event_time() * kCpuTicks && take_event()) {
        ++next_event_;
      }
      run_clock(reset_held_ ? 1 : cpu_.step());
    }
    stic_.end_display();
    sound_.end_frame(synth_, frame_cycles_);
    if (computer_) {
      computer_->sound.end_frame(synth_, frame_cycles_);
    }
    if (voice_) {
      voice_->end_frame(frame_cycles_, synth_);
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {stic_.pixels(), Ay38900::kWidth, Ay38900::kHeight, Ay38900::kWidth, kVirtualWidth, Ay38900::kHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    const int volume = static_cast<int>(settings.get_int("volume"));
    sound_.set_volume(volume);
    if (computer_) {
      computer_->sound.set_volume(volume);
    }
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("intellivision", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("small_ram", std::span(small_ram_));
      archive.sync("cpu_cycles", cpu_cycles_);
      archive.sync("next_event", next_event_);
      cpu_.sync_state(archive);
      stic_.sync_state(archive);
      sound_.sync_state(archive);
      pages_.sync_state(archive);
      if (computer_) {
        archive.sync_array("computer_ram", std::span(computer_->ram));
        computer_->sound.sync_state(archive);
      }
      if (voice_) {
        voice_->sync_fields(archive);
      }
      cartridge_slot_.sync_state(archive);
      cartridge_.sync_state(archive);
    });
  }

private:
  // ---- the firmware ----
  // The Intellivision II's is one ROM, lower bytes first, whose first 256 words are at 0400h.
  void load_exec(std::vector<std::uint8_t> bytes) {
    if (bytes.size() == 2 * kExecWords) {
      load_words(bytes, exec_);
      return;
    }
    for (std::size_t at = 0; at + 1 < bytes.size(); at += 2) {
      std::swap(bytes[at], bytes[at + 1]);
    }
    has_extra_ = true;
    load_words(std::span(bytes).first(2 * kExtraWords), extra_exec_);
    load_words(std::span(bytes).subspan(2 * kExtraWords), exec_);
  }

  static void connect(Ay3891x& chip) {
    chip.set_variant(Ay3891x::Variant::AY_3_8914);
    chip.set_pan(Ay3891x::Pan::Mono);
    chip.init_variable(kClockHz, 2 * kClockHz); // half the clock
  }

  // ---- the cartridge ----
  void check_cartridge(std::span<const std::uint8_t> image) const {
    Cartridge::check(image);
    if (!computer_ && Cartridge::needs_computer(image)) {
      throw MediaNeedsConfig("This cartridge is for the Entertainment Computer System.", "ecs");
    }
  }
  void insert(std::span<const std::uint8_t> image, bool restored) {
    if (image.empty()) {
      cartridge_.remove();
    } else {
      cartridge_.insert(image);
    }
    if (!restored) {
      power_on();
    }
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    small_ram_.fill(0);
    cartridge_.clear_ram();
    if (computer_) {
      computer_->ram.fill(0);
    }
    stic_.power_on();
    reset_chips();
    cpu_.power_on();
  }
  void reset_line() override {
    stic_.reset();
    reset_chips();
    cpu_.reset();
  }
  void reset_chips() {
    pages_.reset();
    sound_.reset();
    if (computer_) {
      computer_->sound.reset();
    }
    if (voice_) {
      voice_->reset();
    }
  }

  void run_clock(int cycles) {
    cpu_cycles_ += cycles;
    advance_clock(cycles * kCpuTicks);
  }

  // ---- the frame's events ----
  // The registers close, the shapes close, and thirteen rows of cards are asked for. The last of those is never seen,
  // and with a vertical delay it comes too late for the frame.
  static constexpr int kCloseRegisters = 0;
  static constexpr int kCloseShapes = 1;
  static constexpr int kFirstFetch = 2;
  static constexpr int kEvents = kFirstFetch + static_cast<int>(Ay38900::kRows) + 1;

  // In cycles.
  [[nodiscard]] int event_time() const {
    if (next_event_ == kCloseRegisters) {
      return Ay38900::kRegistersOpen;
    }
    if (next_event_ == kCloseShapes) {
      return Ay38900::kShapesOpen;
    }
    return Ay38900::kFirstRow + stic_.row_delay() * Ay38900::kDelayCycles +
           (next_event_ - kFirstFetch) * Ay38900::kRowCycles;
  }
  // False while the CPU doesn't let go of the bus.
  [[nodiscard]] bool take_event() {
    if (next_event_ == kCloseRegisters) {
      stic_.close_registers();
      return true;
    }
    if (!cpu_.interruptible() && !cpu_.Halted && !reset_held_) {
      return false;
    }
    if (next_event_ == kCloseShapes) {
      if (stic_.begin_display()) {
        run_clock(Ay38900::kStartRequest);
      } else {
        next_event_ = kEvents - 1; // no picture, no cards
      }
      return true;
    }
    const auto row = static_cast<std::size_t>(next_event_ - kFirstFetch);
    if (row < Ay38900::kRows) {
      stic_.fetch_row(row,
                      std::span<const std::uint16_t>(ram_).subspan(row * Ay38900::kColumns).first<Ay38900::kColumns>());
    }
    run_clock(Ay38900::kRowRequest);
    return true;
  }

  // ---- memory ----
  static constexpr std::uint16_t kSticEnd = 0x0040;
  static constexpr std::uint16_t kVoice = 0x0080;
  static constexpr std::uint16_t kComputerSound = 0x00F0;
  static constexpr std::uint16_t kSmallRam = 0x0100;
  static constexpr std::uint16_t kSound = 0x01F0;
  static constexpr std::uint16_t kRam = 0x0200;
  static constexpr std::uint16_t kExtraExec = 0x0400;
  static constexpr std::uint16_t kGraphicsRam = 0x3800;
  static constexpr std::uint16_t kComputerRam = 0x4000;
  static constexpr std::size_t kRamWords = 352;
  static constexpr std::size_t kSmallRamSize = 240;

  // What answers without being changed by it: everything but the chips.
  [[nodiscard]] std::uint16_t read_memory(std::uint16_t address) const {
    if (cartridge_.reads(address, pages_)) {
      return cartridge_.read(address, pages_);
    }
    if (address >= kSmallRam && address < kSmallRam + kSmallRamSize) {
      return small_ram_[address - kSmallRam];
    }
    if (address >= kRam && address < kRam + kRamWords) {
      return ram_[address - kRam];
    }
    if (has_extra_ && address >= kExtraExec && address < kExtraExec + kExtraWords) {
      return extra_exec_[address - kExtraExec];
    }
    if (address >> 12 == kStart >> 12) {
      return exec_[address - kStart];
    }
    if (address >> 12 == 3) {
      return address < kGraphicsRam ? stic_.read_grom(address) : stic_.read_gram(address);
    }
    if (computer_) {
      if (const std::uint16_t* word = computer_->rom_at(address, pages_); word != nullptr) {
        return *word;
      }
      if (address >= kComputerRam && address < kComputerRam + Computer::kRamSize) {
        return computer_->ram[address - kComputerRam];
      }
    }
    return kUnmapped;
  }
  [[nodiscard]] std::uint16_t peek(std::uint16_t address) const {
    if (address < 2 * kSticEnd) {
      return stic_.peek(address % kSticEnd);
    }
    if (address >= kSound && address < kRam) {
      return static_cast<std::uint16_t>(
          sound_.registers()[static_cast<std::size_t>(Ay3891x::ay8914_register(address))]);
    }
    return read_memory(address);
  }
  std::uint16_t read(std::uint16_t address) {
    if (address < kSmallRam) {
      return read_low(address);
    }
    if (address >= kSound && address < kRam) {
      return read_sound(sound_, address);
    }
    return read_memory(address);
  }
  std::uint16_t read_low(std::uint16_t address) {
    if (address < kSticEnd) {
      return stic_.read(address);
    }
    if (address < 2 * kSticEnd) {
      return stic_.peek(address % kSticEnd);
    }
    if (voice_ && address >> 1 == kVoice >> 1) {
      const devices::Sp0256& chip = voice_->at(static_cast<int>(sound_time()), synth_);
      constexpr std::uint16_t kYes = 0x8000;
      const bool answer = (address & 1) == 0 ? chip.load_request() : chip.buffer_full();
      return answer ? kYes : std::uint16_t{0};
    }
    if (computer_ && address >= kComputerSound) {
      return read_sound(computer_->sound, address);
    }
    return kUnmapped;
  }

  void write(std::uint16_t address, std::uint16_t value) {
    pages_.write(address, value);
    cartridge_.write(address, value);
    constexpr std::uint16_t kMirror = 0x3FFF; // the STIC sees fourteen address lines when it is written to
    if ((address & kMirror) < kSticEnd) {
      stic_.write(address & kMirror, value);
    }
    if ((address & kGraphicsRam) == kGraphicsRam) {
      stic_.write_gram(address, value);
    }
    if (address >= kRam && address < kRam + kRamWords) {
      ram_[address - kRam] = value;
    } else if (address >= kSmallRam && address < kSound) {
      small_ram_[address - kSmallRam] = static_cast<std::uint8_t>(value & 0xFF);
    } else if (address >= kSound && address < kRam) {
      write_sound(sound_, address, value);
    } else if (voice_ && address >> 1 == kVoice >> 1) {
      write_voice(address, value);
    } else if (computer_ && address >= kComputerSound && address < kSmallRam) {
      write_sound(computer_->sound, address, value);
    } else if (computer_ && address >= kComputerRam && address < kComputerRam + Computer::kRamSize) {
      computer_->ram[address - kComputerRam] = static_cast<std::uint8_t>(value & 0xFF);
    }
  }
  // The debugger's: the memories only.
  void poke(std::uint16_t address, std::uint16_t value) {
    if (address < kSticEnd) {
      stic_.poke(address, value);
    } else if ((address >= kSmallRam && address < kSound) || address >= kRam) {
      write(address, value);
    }
  }

  // ---- the chips ----
  std::uint16_t read_sound(Ay3891x& chip, std::uint16_t address) {
    chip.select_register(Ay3891x::ay8914_register(address));
    return static_cast<std::uint16_t>(chip.read() & 0xFF);
  }
  void write_sound(Ay3891x& chip, std::uint16_t address, std::uint16_t value) {
    chip.update(synth_, static_cast<int>(sound_time()));
    chip.select_register(Ay3891x::ay8914_register(address));
    chip.write(value & 0xFF);
  }
  void write_voice(std::uint16_t address, std::uint16_t value) {
    constexpr std::uint16_t kResetVoice = 0x400;
    const int now = static_cast<int>(sound_time());
    if ((address & 1) == 0) {
      voice_->write(static_cast<std::uint8_t>(value & 0xFF), now, synth_);
    } else if ((value & kResetVoice) != 0) {
      static_cast<void>(voice_->at(now, synth_));
      voice_->reset();
    } else {
      voice_->write_buffer(value, now, synth_);
    }
  }

  // ---- the controllers ----
  std::uint8_t read_hand(std::size_t player) {
    polled_ = true;
    return hands_.lines(player);
  }
  std::uint8_t read_extra(std::size_t port) {
    polled_ = true;
    if (extra_ == Extra::Controllers) {
      return hands_.lines(port == 0 ? 3 : 2);
    }
    if (port == 0) {
      return 0xFF;
    }
    // Its port A drives the lines where it is an output
    constexpr int kPortA = 14;
    constexpr int kEnable = 7;
    constexpr int kDrives = 0x40;
    const auto& registers = computer_->sound.registers();
    const bool drives = (registers[kEnable] & kDrives) != 0;
    const int selected = drives ? registers[kPortA] : 0xFF;
    return intellivision::keyboard_lines(keys_, static_cast<std::uint8_t>(selected & 0xFF));
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keys_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"intellivision"}; }

  const Extra extra_;
  std::array<std::uint8_t, Ay38900::kGromSize> grom_;
  std::array<std::uint16_t, kExecWords> exec_{};
  std::array<std::uint16_t, kExtraWords> extra_exec_{};
  bool has_extra_ = false;
  std::array<std::uint16_t, kRamWords> ram_{};
  std::array<std::uint8_t, kSmallRamSize> small_ram_{};
  std::int64_t cpu_cycles_ = 0;
  int next_event_ = 0;

  MatrixKeyboard keys_;
  HandControllers hands_;
  Link link_;
  Cpu cpu_;
  Ay38900 stic_;
  Ay3891x sound_;
  intellivision::Pages pages_;
  std::unique_ptr<Computer> computer_;
  std::optional<devices::Sp0256Clocked> voice_;
  Cartridge cartridge_;

  SlotBay bay_;
  ImageSlot cartridge_slot_;
  Cp1610Debug<Cpu> debug_;
  WordBusDomain bus_;
  WordSpanDomain ram_domain_{"RAM", std::span<std::uint16_t>(ram_)};
  ByteSpanDomain small_ram_domain_{"8-bit RAM", std::span<std::uint8_t>(small_ram_)};
  ByteSpanDomain gram_domain_{"Graphics RAM", stic_.gram()};
  ByteSpanDomain computer_domain_{"ECS RAM", {}};
};

void Link::instruction_start(std::uint16_t pc, bool interrupt) { machine_->debug_.instruction(pc, interrupt); }
std::uint16_t Link::fetch(std::uint16_t address) { return machine_->read_memory(address); }
std::uint16_t Link::read(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->read(address);
}
void Link::write(std::uint16_t address, std::uint16_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write(address, value);
}
bool Link::interrupt_request() const { return machine_->stic_.interrupt(); }
std::uint16_t Link::interrupt_address() {
  machine_->stic_.acknowledge();
  return kInterrupt;
}

class IntellivisionFactory final : public CoreFactory {
public:
  std::vector<MachinePreset> presets() const override {
    auto presets = model_presets(sync_schema(), "model", "");
    presets.push_back({"intv-voice",
                       "Intellivision with the Intellivoice",
                       "For the games that speak, such as B-17 Bomber and Bomb Squad.",
                       {{"model", std::string("intv")}, {"intellivoice", true}}});
    presets.push_back({"ecs-voice",
                       "Intellivision with the Entertainment Computer System and the Intellivoice",
                       "For World Series Major League Baseball.",
                       {{"model", std::string("ecs")}, {"intellivoice", true}}});
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"intellivision",
                                "",
                                "Intellivision",
                                "Mattel Intellivision",
                                "Vitrine contributors",
                                "Mattel's console with a 16-bit processor, whose controllers have twelve keys and a "
                                "disc of sixteen directions, with its speech module and its computer.",
                                "Mattel",
                                1979};
    return kInfo;
  }

  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "CP1610, 895 kHz", "AY-3-8900-1 (STIC)", "AY-3-8914", "352 words, 240 bytes, 512 bytes graphics",
         "cartridge"},
        {"ecs", "", "", "two AY-3-8914", "352 words, 2288 bytes, 512 bytes graphics", ""}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> models;
      for (const Model& model : kModels) {
        models.push_back({model.id, model.name});
      }
      schema.add_enum("model", "Model",
                      "The Intellivision II refuses some cartridges of other makers. The Entertainment Computer "
                      "System is an addition with a keyboard and BASIC, and has cartridges of its own.",
                      "intv", models);
      schema.add_bool("intellivoice", "Intellivoice",
                      "The speech module. B-17 Bomber, Bomb Squad, Space Spartans, TRON Solar Sailer and World Series "
                      "Major League Baseball speak through it.",
                      false);
      schema.add_enum("ecs_socket", "Computer's sockets",
                      "What is plugged into the Entertainment Computer System. Melody Blaster is for the synthesizer.",
                      "keyboard",
                      {{"keyboard", "Keyboard"},
                       {"synthesizer", "Music Synthesizer"},
                       {"controllers", "Two more hand controllers"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The AY-3-8914's. The Intellivoice has its own knob.", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kWanted = [] {
      std::vector<FirmwareRequirement> list;
      for (const Firmware& one : kFirmware) {
        FirmwareRequirement wanted{one.id, one.name, one.required, {}};
        wanted.known_dumps.push_back({one.sha1, one.size, one.dump});
        list.push_back(std::move(wanted));
      }
      return list;
    }();
    return kWanted;
  }

  std::map<std::string, std::string> default_bindings() const override { return intellivision::default_controls(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Intellivision>(params, model_of(params.sync_settings));
  }
};

} // namespace

const emu::CoreFactory& intellivision_factory() {
  static const IntellivisionFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
