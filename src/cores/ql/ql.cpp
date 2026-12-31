// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ql/ql.h"

#include "Moira.h"
#include "cores/ibmpc/keyboard.h"
#include "cores/ql/ipc.h"
#include "cores/ql/keyboard.h"
#include "cores/ql/media.h"
#include "cores/ql/thor.h"
#include "cores/ql/trump_card.h"
#include "cores/ql/zx8301.h"
#include "cores/ql/zx8302.h"
#include "devices/printer/serial_printer/serial_printer.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/synth/band_limited_synth.h"

#include <algorithm>
#include <format>
#include <stdexcept>

namespace vitrine::cores {
namespace ql {
using namespace emu;

constexpr int kClock = Zx8302::kClock;

// The 68008's megabyte. The board itself decodes only the first 256K (docs/ql.md §2).
constexpr std::uint32_t kAddressMask = 0xfffff;
constexpr std::uint32_t kBoardMask = 0x3ffff;
constexpr std::uint32_t kRomSize = 0xc000;
constexpr std::uint32_t kCartridge = 0xc000;
constexpr std::uint32_t kCartridgeEnd = 0x10000;
constexpr std::uint32_t kRegisters = 0x18000;
constexpr std::uint32_t kRegistersEnd = 0x1c000;
constexpr std::uint32_t kVideoSelect = 0x40; // A6 picks the ZX8301 rather than the ZX8302
constexpr std::uint32_t kRam = 0x20000;
constexpr std::uint32_t kRamSize = 0x20000;
constexpr std::uint32_t kExpansionRam = 0x40000;

// The processor samples its interrupt lines for two clocks and acts on them at an instruction's last fetch: a request
// has to be there nine cycles before that begins, two before Moira looks (docs/ql.md §4).
constexpr int kInterruptDelay = 11;
constexpr int kEClock = 10;        // the 68008's E, a tenth of its clock
constexpr int kEPhase = 8;         // where E is when the frame interrupt comes
constexpr int kAcknowledgeEnd = 2; // where in E a VPA cycle ends
constexpr int kShortestAcknowledge = 9;
constexpr int kByteAccess = 2; // where in a byte's cycle Moira asks for its wait states

constexpr std::uint32_t kPrinterBaud = 9600; // SER1's rate when the QL starts

struct RomPart {
  const char* file;
  const char* sha1;
  std::uint32_t size;
};

constexpr std::string_view kThor = "thor8";

struct RomSet {
  std::string_view setting; // the value of the model's ROM setting
  std::string_view name;
  std::string_view model;
  std::array<RomPart, 3> parts;
};

// Local dumps, checked against MAME sinclair/ql.cpp.
constexpr RomPart kNoPart{nullptr, nullptr, 0};
constexpr RomSet kRomSets[] = {
    {"js",
     "JS",
     "ql",
     {{{"ql.js 0000.ic33", "59fd4372771a630967ee102760f4652904d7d5fa", 0x8000},
       {"ql.js 8000.ic34", "b8c9203026a7de6a44bd0942ec9343e8b222cb41", 0x4000},
       kNoPart}}},
    {"jm",
     "JM",
     "ql",
     {{{"ql.jm 0000.ic33", "7929e716dfe88318bbe99e34f47d039957fe3cc0", 0x8000},
       {"ql.jm 8000.ic34", "1e7c47a59fc40bd96dfefc2f4d86827c15f0199e", 0x4000},
       kNoPart}}},
    {"ah",
     "AH",
     "ql",
     {{{"ah.ic33.1", "142d6f01a9621aff5e0ad678bd3cbf5cde0db801", 0x4000},
       {"ah.ic33.2", "ff6f597b30ea03ce480a3d6728fd1d858da34d6a", 0x4000},
       {"ah.ic34", "bdd10d111e7ba488551a27c8d3b2743917ff1307", 0x4000}}}},
    {"tb",
     "TB",
     "ql",
     {{{"tb.ic33", "7df8028e6671afc4ebd5f65bf6c2d6019181f239", 0x8000},
       {"tb.ic34", "9d6bc0b794541a4cec2203256ae92c7e68d1011d", 0x4000},
       kNoPart}}},
    {"minerva",
     "Minerva 1.89",
     "",
     {{{"minerva.rom", "84a99c4df13b97f90baf1ec8cb6c2e52e3e1bb4d", 0xc000}, kNoPart, kNoPart}}},
    {"jsu",
     "US (JSU)",
     "ql_us",
     {{{"jsu.ic33", "c06f92eabaf3e6dd298c51cb7f7535d8ef0ef9c5", 0x8000},
       {"jsu.ic34", "9fbc3e42ec463fa42f9c535d63780ff53a9313ec", 0x4000},
       kNoPart}}},
    {"mf",
     "German (MF)",
     "ql_de",
     {{{"mf.ic33", "d3bcd0614cf9b52e9d7fc2832e11463e5030476b", 0x8000},
       {"mf.ic34", "c3603768c08535c25f077eed02fb80128aff13d9", 0x4000},
       kNoPart}}},
    {"mgg",
     "German (MGG)",
     "ql_de",
     {{{"mgg.ic33", "cd02a3cd79af90d48b65077d0571efc2f12f146e", 0x8000},
       {"mgg.ic34", "ffc0be9649f26019d7be82925c18dc699259877f", 0x4000},
       kNoPart}}},
    {"mge",
     "Spanish (MGE)",
     "ql_es",
     {{{"mge.ic33", "bf5af7e53a472d4e9871f182210787d601db0634", 0x8000},
       {"mge.ic34", "bd2868656008de85d7c191598588017ae8aa3339", 0x4000},
       kNoPart}}},
    // The Italian set's first ROM is the Spanish one's.
    {"mgi",
     "Italian (MGI)",
     "ql_it",
     {{{"mge.ic33", "bf5af7e53a472d4e9871f182210787d601db0634", 0x8000},
       {"mgi.ic34", "162b1052737500f3c13497cdf0f813ba006bdae9", 0x4000},
       kNoPart}}},
    {"efp",
     "Greek (EFP)",
     "ql_gr",
     {{{"efp.ic33", "43c1e0215cf540cbbda240b1048910ff55681059", 0x8000},
       {"efp.ic34", "f9dc571d2d4f68520b306ecc7516acaeea69ec0d", 0x4000},
       kNoPart}}},
    // Whole images of both ROMs, from Dilwyn Jones's QL pages.
    {"mgf",
     "French (MGF)",
     "ql_fr",
     {{{"MGF_rom", "a87123c84377af1dd7361ad97dd4fba127892e98", 0xc000}, kNoPart, kNoPart}}},
    {"mgs200",
     "Swedish (MGS 2.00)",
     "ql_se",
     {{{"MGS200_ROM", "4c3dba54b85e86ee2da1666c92d2e8d34ddadfdc", 0xc000}, kNoPart, kNoPart}}},
    {"mgs115",
     "Swedish (MGS 1.15)",
     "ql_se",
     {{{"MGS115_ROM", "3e32a6b53c4b5459914749658cd9e10fb717ccfa", 0xc000}, kNoPart, kNoPart}}},
    {"mgs113",
     "Swedish (MGS 1.13)",
     "ql_se",
     {{{"MGS113_ROM", "633feb30c81c1ee9446c0bf8a3c7b1c6ed8129d4", 0xc000}, kNoPart, kNoPart}}},
    {"mgy",
     "Finnish (MGY)",
     "ql_fi",
     {{{"MGY.ROM", "78720ccd365a258698f287075d7038e66c1f6c53", 0xc000}, kNoPart, kNoPart}}},
};

constexpr RomPart kIpcRom{"ipc8049.ic24", "fcb1c97ee7c66e5b6d8fbb57c06fd2f6509f2e1b", Ipc::kRomSize};

struct ThorRom {
  std::string_view setting;
  const char* file;
  const char* sha1;
};

// CST's own ROM of the Thor 8, from Dilwyn Jones's QL pages.
constexpr ThorRom kThorRoms[] = {
    {"422", "thor_4_22.bin", "3d7b047d45b572cf9784546d2e763919607a4a2d"},
    {"421", "SYS_ARGOS4ROMS_ROM_421", "c486dc980c9f95d834b765afb11363cd42833d0e"},
    {"410", "SYS_ARGOS4ROMS_ROM_410", "ceac6e3de5e83236b7f218ffabbb8ca1cdebc87a"},
};

struct TrumpRom {
  std::string_view setting;
  const char* file;
  const char* sha1;
};
constexpr TrumpRom kTrumpRoms[] = {
    {"131", "trumpcard131.rom", "de0f67408021a3b33b3916514a5f81d9c8edad93"},
    {"128", "trumpcard128.rom", "3ad584ee74b6a7e46685e6b7bece1abe4d6f6937"},
    {"127", "trumpcard127.rom", "69fa132cb73b9391a70e8fd3e5656890dbc0203f"},
    {"125", "trumpcard125.rom", "9b3458cf3a279ed86ba395dc45c8f26939d6c44d"},
};

std::string firmware_id(std::string_view file) {
  std::string id = "ql.";
  for (const char c : file) {
    id += c == ' ' ? '-' : c;
  }
  return id;
}

// Each model's own ROM setting; the models with one ROM have none.
std::string_view rom_choice(const SettingsValues& sync) {
  const std::string_view model = sync.get_string("model");
  if (model == "ql") {
    return sync.get_string("rom");
  }
  if (model == "ql_de") {
    return sync.get_string("rom_de");
  }
  if (model == "ql_se") {
    return sync.get_string("rom_se");
  }
  if (model == kThor) {
    return "js"; // CST put this one on the QL boards that it built on
  }
  for (const auto& set : kRomSets) {
    if (set.model == model) {
      return set.setting;
    }
  }
  return {};
}

KeyLegends legends(std::string_view model) {
  return model == "ql_de"   ? KeyLegends::German
         : model == "ql_es" ? KeyLegends::Spanish
         : model == "ql_it" ? KeyLegends::Italian
         : model == "ql_fr" ? KeyLegends::French
         : model == "ql_se" ? KeyLegends::Swedish
         : model == "ql_fi" ? KeyLegends::Finnish
                            : KeyLegends::English;
}

std::vector<std::uint8_t> load(const CoreCreateParams& params, const char* file, std::size_t size) {
  auto bytes = params.firmware ? params.firmware(firmware_id(file)) : std::nullopt;
  if (!bytes || bytes->size() != size) {
    throw std::runtime_error(std::format("The Sinclair QL needs its ROM \"{}\".", file));
  }
  return std::move(*bytes);
}

std::vector<std::uint8_t> load_system_rom(const CoreCreateParams& params) {
  const auto choice = rom_choice(params.sync_settings);
  std::vector<std::uint8_t> rom;
  for (const auto& set : kRomSets) {
    if (set.setting != choice) {
      continue;
    }
    for (const auto& part : set.parts) {
      if (part.file != nullptr) {
        const auto bytes = load(params, part.file, part.size);
        rom.insert(rom.end(), bytes.begin(), bytes.end());
      }
    }
  }
  return rom;
}

bool is_thor(const SettingsValues& sync) { return sync.get_string("model") == kThor; }

// What is in the expansion port. A Thor's own board is there.
std::string_view expansion_of(const SettingsValues& sync) {
  return is_thor(sync) ? std::string_view("none") : std::string_view(sync.get_string("expansion"));
}

std::unique_ptr<TrumpCard> fit_trump_card(const CoreCreateParams& params) {
  const std::string_view expansion = expansion_of(params.sync_settings);
  if (!expansion.starts_with("trump")) {
    return nullptr;
  }
  const auto size = static_cast<std::size_t>(std::stoi(std::string(expansion.substr(5)))) * 1024;
  for (const auto& rom : kTrumpRoms) {
    if (rom.setting == params.sync_settings.get_string("trump_rom")) {
      return std::make_unique<TrumpCard>(load(params, rom.file, TrumpCard::kRomSize), size, kClock);
    }
  }
  return nullptr;
}

bool has_hard_disk(const SettingsValues& sync) { return is_thor(sync) && sync.get_string("hard_disk") == "scsi"; }

std::unique_ptr<ThorBoard> fit_thor(const CoreCreateParams& params, ControllerDefinition& controller) {
  if (!is_thor(params.sync_settings)) {
    return nullptr;
  }
  const std::string_view version = params.sync_settings.get_string("thor_rom");
  const auto* rom = std::ranges::find(kThorRoms, version, &ThorRom::setting);
  return std::make_unique<ThorBoard>(controller, load(params, rom->file, ThorBoard::kRomSize),
                                     has_hard_disk(params.sync_settings), kClock);
}

std::size_t expansion_ram(const SettingsValues& sync) {
  const std::string_view expansion = expansion_of(sync);
  return expansion.starts_with("ram") ? static_cast<std::size_t>(std::stoi(std::string(expansion.substr(3)))) * 1024
                                      : 0;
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
      // A second fault while Moira stacks the first: the processor halts.
      flags |= State::HALTED;
      setPC(getPC0());
    }
  }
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

// The Sinclair QL's board. Time is the 68008's clock: Moira reports every step of a bus cycle, and the ZX8301's beam,
// the ZX8302, the 8049 and an expansion card move with it. The class is in this file because Moira is built in a
// private namespace for this core.
class Machine final : public emu::Core,
                      public MemoryDomains,
                      public Debuggable,
                      public Disassembler,
                      public Tracer,
                      public ExecHooks,
                      public Printer,
                      public SaveRam {
public:
  explicit Machine(const CoreCreateParams& params)
      : rom_(load_system_rom(params)), ram_(kRamSize), expansion_(expansion_ram(params.sync_settings)),
        controller_(is_thor(params.sync_settings) ? "CST Thor" : "Sinclair QL"),
        keyboard_(controller_, legends(params.sync_settings.get_string("model")), !is_thor(params.sync_settings)),
        ipc_(load(params, kIpcRom.file, kIpcRom.size), peripheral_, keyboard_), card_(fit_trump_card(params)),
        thor_(fit_thor(params, controller_)),
        media_(peripheral_.drives, card_.get(), thor_.get(), has_hard_disk(params.sync_settings)), has_printer_(params.sync_settings.get_string("ser1") == "printer"),
        joined_(params.sync_settings.get_string("ser1") == "ser2") {
    synth_.set_rates(kClock, kAudioSampleRate);
    beeper_.set_volume(100);
    peripheral_.set_handshake(has_printer_, false);
    domains_ = {&bus_, &ram_domain_, &rom_domain_};
    auto& extra = card_ ? card_->ram() : thor_ ? thor_->ram() : expansion_;
    if (!extra.empty()) {
      expansion_domain_.rebind(extra);
      domains_.push_back(&expansion_domain_);
    }
    if (thor_) {
      thor_->load_save_ram({});
    }
    restart();
  }

  void restart() {
    video_.reset();
    peripheral_.reset();
    ipc_.reset();
    if (card_) {
      card_->reset();
    }
    if (thor_) {
      thor_->reset();
    }
    line_level_ = 0;
    line_delay_ = 0;
    cpu_.reset();
    look_at_interrupts();
  }

  // ---- the bus ----

  // The board repeats every 256K. A memory expansion turns it off (DSMCL) for everything above, not only for its own
  // RAM: with 128K fitted, the ROM's sizing would otherwise take the repeat of the first 128K for more of it.
  [[nodiscard]] bool off_board(std::uint32_t address) const {
    return address >= kExpansionRam && (card_ || thor_ || !expansion_.empty());
  }

  // Whether the ZX8301 arbitrates an access: its RAM and the on-board registers, unless a card has taken the address.
  [[nodiscard]] bool arbitrated(std::uint32_t address) const {
    if (off_board(address)) {
      return false;
    }
    address &= kBoardMask;
    return address >= kRam || (address >= kRegisters && address < kRegistersEnd);
  }

  // Moira calls two clocks into a byte cycle: the time the access has to wait before it can go on.
  [[nodiscard]] int wait_states(std::uint32_t address, bool write) const {
    if (thor_ && ThorBoard::waits_for_e(address)) {
      return end_of_e(kByteAccess);
    }
    if (!arbitrated(address)) {
      return 0;
    }
    return video_.wait(-2) + (write ? 1 : 0);
  }

  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    address &= kAddressMask;
    if (card_ && card_->claims(address)) {
      return card_->peek(address);
    }
    if (thor_ && ThorBoard::claims(address)) {
      return thor_->peek(address);
    }
    if (off_board(address)) {
      return address - kExpansionRam < expansion_.size() ? expansion_[address - kExpansionRam] : 0;
    }
    address &= kBoardMask;
    if (address < kRomSize) {
      return rom_[address];
    }
    if (address < kCartridgeEnd) {
      const auto cartridge = media_.cartridge();
      return address - kCartridge < cartridge.size() ? cartridge[address - kCartridge] : 0;
    }
    if (address >= kRam) {
      return ram_[address - kRam];
    }
    if (address >= kRegisters && address < kRegistersEnd && (address & kVideoSelect) == 0) {
      return peripheral_.peek(address);
    }
    return 0;
  }

  std::uint8_t read(std::uint32_t address) {
    address &= kAddressMask;
    if (ram_hook_ && address >= kRam && (cpu_.getFC() & 3) == 1) {
      ram_hook_(address, false);
    }
    if (card_) {
      if (card_->claims(address)) {
        return card_->read(address);
      }
      if (address >= kCartridge && address < kCartridgeEnd) {
        card_->cartridge_read();
      }
    }
    if (thor_ && ThorBoard::claims(address)) {
      return thor_->read(address);
    }
    const auto value = peek(address);
    if (on_registers(address)) {
      peripheral_.read(address);
    }
    return value;
  }

  void write(std::uint32_t address, std::uint8_t value) {
    address &= kAddressMask;
    if (ram_hook_ && address >= kRam) {
      ram_hook_(address, true);
    }
    if (card_ && card_->claims(address)) {
      card_->write(address, value);
      return;
    }
    if (thor_ && ThorBoard::claims(address)) {
      thor_->write(address, value);
      return;
    }
    if (off_board(address)) {
      if (address - kExpansionRam < expansion_.size()) {
        expansion_[address - kExpansionRam] = value;
      }
      return;
    }
    address &= kBoardMask;
    if (address >= kRam) {
      ram_[address - kRam] = value;
    } else if (address >= kRegisters && address < kRegistersEnd) {
      if ((address & kVideoSelect) != 0) {
        video_.write_control(value);
      } else {
        peripheral_.write(address, value);
        look_at_interrupts();
      }
    }
  }

  // The cycles an interrupt acknowledge takes beyond the four Moira has counted: the cycle ends with E.
  [[nodiscard]] int acknowledge_wait() const { return end_of_e(4); }

  // How much longer a cycle that ends with E takes, `counted` clocks after it began.
  [[nodiscard]] int end_of_e(int counted) const {
    const int phase = (video_.cycle() + video_.frame_cycles() - counted + kEPhase) % kEClock;
    int length = kShortestAcknowledge;
    while ((phase + length) % kEClock != kAcknowledgeEnd) {
      ++length;
    }
    return length - counted;
  }

  void advance(int cycles) {
    if (video_.advance(cycles, ram_)) {
      peripheral_.raise(Zx8302::kFrameInterrupt);
      frame_done_ = true;
    }
    peripheral_.advance(cycles);
    if (ipc_.advance(cycles)) {
      beeper_.set_level(synth_, static_cast<std::uint32_t>(cpu_.getClock() - start_), ipc_.speaker());
    }
    if (card_) {
      card_->advance(cycles);
    }
    if (thor_) {
      thor_->advance(cycles);
      if (thor_->interrupt()) {
        peripheral_.raise(Zx8302::kExternalInterrupt);
      }
    }
    if (joined_) {
      ipc_.set_receive_lines(peripheral_.transmit_line(1), peripheral_.transmit_line(0));
      peripheral_.set_handshake(ipc_.ready_to_receive(1), ipc_.ready_to_receive(0));
    }
    if (has_printer_ && peripheral_.transmit_line(0) != printer_line_) {
      printer_line_ = !printer_line_;
      printer_.line(cpu_.getClock(), printer_line_);
    }
    if (line_delay_ > 0) {
      line_delay_ -= cycles;
      if (line_delay_ <= 0) {
        cpu_.setIPL(static_cast<std::uint8_t>(line_level_));
      }
    }
    look_at_interrupts();
  }

  // ---- a frame ----

  FrameResult run_frame(const InputFrame& input, RunFlags) override {
    const bool power = media_.take_power_cycle() || input.pressed(power_);
    if (power) {
      std::ranges::fill(ram_, std::uint8_t{0});
      std::ranges::fill(expansion_, std::uint8_t{0});
      if (card_) {
        std::ranges::fill(card_->ram(), std::uint8_t{0});
      }
      if (thor_) {
        thor_->power_on();
      }
    }
    start_ = cpu_.getClock();
    keyboard_.update(input);
    if (thor_) {
      thor_->update(input);
      thor_->printer.begin_frame();
    }
    if (power || input.pressed(reset_)) {
      restart();
    }
    printer_.clear_printed();
    frame_done_ = false;
    ipc_.take_polled();
    while (!frame_done_) {
      if (exec_) {
        exec_(cpu_.getPC());
      }
      if (step_) {
        step_({cpu_.getPC(), cpu_.getA(7), false});
      }
      if (trace_) {
        trace_({std::format("{:05X}  {}", cpu_.getPC(), disassemble(cpu_.getPC()).text), trace_registers()});
      }
      cpu_.execute_instruction();
    }
    const auto cycles = static_cast<std::uint32_t>(cpu_.getClock() - start_);
    printer_.advance(cpu_.getClock());
    audio_.samples = synth_.end_frame(cycles);
    ++counters_.frame;
    const bool board_polled = thor_ && thor_->take_polled();
    counters_.is_lag = !ipc_.take_polled() && !board_polled;
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    return {!counters_.is_lag, cycles};
  }

  const ControllerDefinition& controller() const override { return controller_; }
  VideoView video() const override { return video_.video(); }
  AudioView audio() const override { return audio_; }
  Rational refresh_rate() const override {
    return {static_cast<unsigned>(kClock), static_cast<unsigned>(video_.frame_cycles())};
  }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  void put_settings(const SettingsValues&) override {}

  void sync_state(StateArchive& archive) override {
    archive.section("SinclairQL", 1, [&] {
      CpuArchive adapter{archive};
      cpu_.serialize(adapter);
      archive.sync("Frame", counters_.frame);
      archive.sync("Lag", counters_.lag_count);
      archive.sync("IsLag", counters_.is_lag);
      archive.sync("LineLevel", line_level_);
      archive.sync("LineDelay", line_delay_);
      archive.sync("PrinterLine", printer_line_);
      archive.sync_array("RAM", std::span(ram_));
      archive.sync_array("ExpansionRAM", std::span(expansion_));
      media_.sync_state(archive);
      video_.sync_state(archive);
      peripheral_.sync_state(archive);
      ipc_.sync_state(archive);
      if (card_) {
        card_->sync_state(archive);
      }
      if (thor_) {
        thor_->sync_state(archive);
      }
      printer_.sync_state(archive);
      beeper_.sync_state(archive);
      synth_.sync_state(archive);
    });
  }

  // ---- services ----

  std::span<const std::uint8_t> printed() const override { return printer_.printed(); }

  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }
  std::string cpu_name() const override { return "68008"; }
  std::string pc_register() const override { return "PC"; }
  std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(cpu_.getClock()); }

  std::vector<RegisterValue> registers() const override {
    std::vector<RegisterValue> values;
    for (int i = 0; i < 8; ++i) {
      values.push_back({std::format("D{}", i), cpu_.getD(i), 32});
    }
    for (int i = 0; i < 8; ++i) {
      values.push_back({std::format("A{}", i), cpu_.getA(i), 32});
    }
    values.push_back({"PC", cpu_.getPC(), 32});
    values.push_back({"SR", cpu_.getSR(), 16});
    values.push_back({"IPC PC", ipc_.pc(), 12});
    return values;
  }

  bool set_register(std::string_view name, std::uint64_t value) override {
    const auto word = static_cast<std::uint32_t>(value);
    if (name == "PC") {
      cpu_.jump(word);
      return true;
    }
    if (name == "SR") {
      cpu_.setSR(static_cast<std::uint16_t>(value));
      return true;
    }
    if (name.size() != 2 || name[1] < '0' || name[1] > '7') {
      return false;
    }
    if (name[0] == 'D') {
      cpu_.setD(name[1] - '0', word);
    } else if (name[0] == 'A') {
      cpu_.setA(name[1] - '0', word);
    } else {
      return false;
    }
    return true;
  }

  Disassembly disassemble(std::uint64_t address) const override {
    int length = 0;
    auto text = cpu_.disassemble("%i", static_cast<std::uint32_t>(address), &length);
    return {text, length};
  }

  std::string trace_header() const override { return "PC     Instruction    SR, D0-D7, A0-A7"; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override { trace_ = std::move(sink); }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override { exec_ = std::move(hook); }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_hook_ = std::move(hook);
    return true;
  }

  // ---- emu::SaveRam: the Thor clock chip's battery-backed memory, not the time ----
  [[nodiscard]] std::string save_ram_name() const override { return "Thor8-cmos"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    return thor_ ? thor_->save_ram() : std::vector<std::uint8_t>{};
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    if (thor_) {
      thor_->load_save_ram(data);
    }
  }

private:
  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(Machine& machine) : machine_(machine) {}
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return kAddressMask + 1; }
    Endian endian() const override { return Endian::Big; }
    std::uint8_t peek(std::uint64_t address) const override {
      return machine_.peek(static_cast<std::uint32_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      // Memory only: a write to a register would act on the hardware.
      const auto at = static_cast<std::uint32_t>(address);
      if (at >= kRam) {
        machine_.write(at, value);
      }
    }

  private:
    Machine& machine_;
  };

  void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::OnScreenKeyboard:
      return thor_ ? &thor_->keys() : static_cast<OnScreenKeyboard*>(&keyboard_);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(&media_);
    case ServiceId::DriveActivity:
      return static_cast<DriveActivity*>(&media_);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(&media_);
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
      return thor_ ? static_cast<SaveRam*>(this) : nullptr;
    case ServiceId::Printer:
      if (thor_ && !has_printer_) {
        return static_cast<Printer*>(&thor_->printer);
      }
      return has_printer_ ? static_cast<Printer*>(this) : nullptr;
    default:
      return nullptr;
    }
  }

  [[nodiscard]] bool on_registers(std::uint32_t address) const {
    if (off_board(address)) {
      return false;
    }
    address &= kBoardMask;
    return address >= kRegisters && address < kRegistersEnd && (address & kVideoSelect) == 0;
  }

  // The interrupt lines are wired together: the ZX8302 holds IPL1, the 8049 either.
  void look_at_interrupts() {
    const int level = ipc_.interrupt_lines() | (peripheral_.interrupt() ? 2 : 0);
    if (level != line_level_) {
      line_level_ = level;
      line_delay_ = kInterruptDelay;
    }
  }

  [[nodiscard]] std::string trace_registers() const {
    std::string text = std::format("SR={:04X}", cpu_.getSR());
    for (int i = 0; i < 8; ++i) {
      text += std::format(" D{}={:08X}", i, cpu_.getD(i));
    }
    for (int i = 0; i < 8; ++i) {
      text += std::format(" A{}={:08X}", i, cpu_.getA(i));
    }
    return text;
  }

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> expansion_;
  ControllerDefinition controller_;
  Zx8301 video_;
  Zx8302 peripheral_;
  Keyboard keyboard_;
  Ipc ipc_;
  std::unique_ptr<TrumpCard> card_;
  std::unique_ptr<ThorBoard> thor_;
  Media media_;
  std::size_t reset_ = controller_.add_button("Reset", "Power");
  std::size_t power_ = controller_.add_button("Power", "Power");
  FrameCounters counters_{};
  bool frame_done_ = false;
  std::int32_t line_level_ = 0;
  std::int32_t line_delay_ = 0;
  std::int64_t start_ = 0;
  Processor cpu_{*this};
  bool has_printer_;
  bool joined_; // a lead from SER1 to SER2
  bool printer_line_ = true;
  devices::SerialPrinter printer_{kClock, kPrinterBaud};
  devices::OneBitBeeper beeper_{"QL"};
  devices::StereoSynth synth_;
  AudioView audio_{};
  BusDomain bus_{*this};
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
  ByteSpanDomain expansion_domain_{"Expansion RAM", {}};
  std::vector<MemoryDomain*> domains_;
  std::function<void(std::uint64_t)> exec_;
  std::function<void(const Step&)> step_;
  std::function<void(std::uint64_t, bool)> ram_hook_;
  std::function<void(const TraceLine&)> trace_;
};

Machine& board(const Moira& cpu) { return static_cast<const Processor&>(cpu).machine_; }

void pass(const Moira& cpu, int cycles) {
  if (cycles > 0) {
    static_cast<Processor&>(const_cast<Moira&>(cpu)).sync(cycles);
  }
}

// The two halves of a word are two byte cycles, four clocks apart.
constexpr int kByteCycle = 4;

void Moira::sync(int cycles) {
  clock += cycles;
  board(*this).advance(cycles);
}
std::uint8_t Moira::read8(std::uint32_t address) const {
  pass(*this, board(*this).wait_states(address & kAddressMask, false));
  return board(*this).read(address);
}
std::uint16_t Moira::read16(std::uint32_t address) const {
  const int high = read8(address);
  pass(*this, kByteCycle);
  return static_cast<std::uint16_t>(high << 8 | read8(address + 1));
}
std::uint32_t Moira::read32(std::uint32_t address) const {
  const std::uint32_t high = read16(address);
  return high << 16 | read16(address + 2);
}
void Moira::write8(std::uint32_t address, std::uint8_t value) const {
  pass(*this, board(*this).wait_states(address & kAddressMask, true));
  board(*this).write(address, value);
}
void Moira::write16(std::uint32_t address, std::uint16_t value) const {
  write8(address, static_cast<std::uint8_t>(value >> 8));
  pass(*this, kByteCycle);
  write8(address + 1, static_cast<std::uint8_t>(value));
}
void Moira::write32(std::uint32_t address, std::uint32_t value) const {
  write16(address, static_cast<std::uint16_t>(value >> 16));
  write16(address + 2, static_cast<std::uint16_t>(value));
}
std::uint16_t Moira::read16Dasm(std::uint32_t address) const {
  return static_cast<std::uint16_t>(board(*this).peek(address) << 8 | board(*this).peek(address + 1));
}
IrqMode Moira::readIrqVector(std::uint8_t, std::uint8_t*) const {
  pass(*this, board(*this).acknowledge_wait());
  return IrqMode::AUTO;
}

#define VITRINE_MOIRA_HOST_SYNC
#define VITRINE_MOIRA_HOST_READ16_DASM
#define VITRINE_MOIRA_HOST_READ_IRQ_VECTOR
#include "moira_hooks.h"

class Factory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{.id = "ql",
                                .system_id = "QL",
                                .system = "Sinclair QL",
                                .name = "Sinclair QL",
                                .authors = "Vitrine contributors",
                                .description =
                                    "Sinclair's 68008 business computer with its microdrives, SuperBASIC and "
                                    "QDOS: the UK, US and national machines.",
                                .maker = "Sinclair",
                                .year = 1984};
    return kInfo;
  }

  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Motorola 68008, 7.5 MHz", "Sinclair ZX8301", "Intel 8049 beeper", "128K",
         "Two Microdrives, ROM cartridge"},
        {"thor8", "Motorola 68008, 7.5 MHz", "Sinclair ZX8301", "Intel 8049 beeper", "640K",
         "Two 3.5\" floppy disk drives of 720K (WD1772), a hard disk on SCSI, ROM cartridge"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSchema = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "Choose the country the QL was made for.", "ql",
                      {{"ql", "QL"},
                       {"ql_us", "QL (US)"},
                       {"ql_de", "QL (German)"},
                       {"ql_es", "QL (Spanish)"},
                       {"ql_it", "QL (Italian)"},
                       {"ql_gr", "QL (Greek)"},
                       {"ql_fr", "QL (French)"},
                       {"ql_se", "QL (Swedish)"},
                       {"ql_fi", "QL (Finnish)"},
                       {"thor8", "CST Thor 8"}});
      schema
          .add_enum("rom", "ROM", "Choose the system ROM.", "js",
                    {{"js", "JS (QDOS 1.10)"},
                     {"jm", "JM (QDOS 1.03)"},
                     {"ah", "AH (QDOS 1.02)"},
                     {"tb", "TB (QDOS 1.03)"},
                     {"minerva", "Minerva 1.89"}})
          .for_models({"ql"});
      schema
          .add_enum("rom_de", "ROM", "Choose the system ROM.", "mgg",
                    {{"mgg", "MGG (QDOS 1.13)"}, {"mf", "MF (QDOS 1.14)"}, {"minerva", "Minerva 1.89"}})
          .for_models({"ql_de"});
      schema
          .add_enum("rom_se", "ROM", "Choose the system ROM.", "mgs200",
                    {{"mgs200", "MGS (QDOS 2.00)"}, {"mgs115", "MGS (QDOS 1.15)"}, {"mgs113", "MGS (QDOS 1.13)"}})
          .for_models({"ql_se"});
      schema
          .add_enum("thor_rom", "Thor ROM", "Choose the version of CST's own ROM.", "422",
                    {{"422", "4.22"}, {"421", "4.21"}, {"410", "4.10"}})
          .for_models({"thor8"});
      schema
          .add_enum("hard_disk", "Hard disk", "Choose whether the hard disk's SCSI port is fitted.", "none",
                    {{"none", "None"}, {"scsi", "SCSI hard disk"}})
          .for_models({"thor8"});
      schema.group("Expansion");
      const std::vector<std::string> sinclairs = {"ql",    "ql_us", "ql_de", "ql_es", "ql_it",
                                                  "ql_gr", "ql_fr", "ql_se", "ql_fi"};
      schema.add_enum("expansion", "Expansion", "Choose what is in the expansion port.", "none",
                      {{"none", "None (128 KB)"},
                       {"ram128", "128 KB RAM (256 KB in all)"},
                       {"ram256", "256 KB RAM (384 KB in all)"},
                       {"ram512", "512 KB RAM (640 KB in all)"},
                       {"trump256", "Trump Card, 256 KB (384 KB in all)"},
                       {"trump512", "Trump Card, 512 KB (640 KB in all)"},
                       {"trump768", "Trump Card, 768 KB (896 KB in all)"}})
          .for_models(sinclairs);
      schema.add_enum("trump_rom", "Trump Card ROM", "Choose the Trump Card's own ROM.", "131",
                      {{"131", "1.31"}, {"128", "1.28"}, {"127", "1.27"}, {"125", "1.25"}})
          .for_models(sinclairs);
      schema.add_enum("ser1", "Serial port 1", "Choose what is plugged into SER1.", "none",
                      {{"none", "Nothing"}, {"printer", "Printer (9600 baud, to a file)"}, {"ser2", "A lead to SER2"}});
      return schema;
    }();
    return kSchema;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings;
    return kSettings;
  }

  std::vector<MachinePreset> presets() const override {
    auto presets = model_presets(sync_schema(), "model", "Sinclair ");
    presets.push_back(
        {"ql-trump-card",
         "Sinclair QL with a Trump Card",
         "Two 720 KB disk drives, 896 KB of RAM and Toolkit II.",
         {{"model", SettingValue(std::string("ql"))}, {"expansion", SettingValue(std::string("trump768"))}}});
    return presets;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = Keyboard::bindings();
    bindings.merge(ibmpc::Keyboard::bindings()); // the Thor's
    return bindings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const auto kFiles = [] {
      std::vector<FirmwareRequirement> files;
      const auto add = [&](const char* file, const char* sha1, std::uint64_t size, std::string what, bool required) {
        const auto id = firmware_id(file);
        if (std::ranges::none_of(files, [&](const auto& known) { return known.id == id; })) {
          files.push_back({id, std::move(what), required, {{sha1, size, file}}});
        }
      };
      add(kIpcRom.file, kIpcRom.sha1, kIpcRom.size, "Sinclair QL 8049 ROM", true);
      for (const auto& set : kRomSets) {
        for (const auto& part : set.parts) {
          if (part.file != nullptr) {
            add(part.file, part.sha1, part.size, std::format("Sinclair QL {} ROM, {}", set.name, part.file),
                set.setting == "js");
          }
        }
      }
      for (const auto& rom : kTrumpRoms) {
        add(rom.file, rom.sha1, TrumpCard::kRomSize, std::format("Trump Card ROM, {}", rom.file), false);
      }
      for (const auto& rom : kThorRoms) {
        add(rom.file, rom.sha1, ThorBoard::kRomSize, std::format("CST Thor 8 ROM, {}", rom.file), false);
      }
      return files;
    }();
    return kFiles;
  }

  std::unique_ptr<emu::Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Machine>(params);
  }
};

} // namespace ql

const emu::CoreFactory& ql_factory() {
  static const ql::Factory kFactory;
  return kFactory;
}
} // namespace vitrine::cores
