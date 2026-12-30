// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Robotron Z 9001 (1984, VEB Robotron-Meßelektronik Dresden), sold from 1985 as the KC 85/1 and from 1987, with
// BASIC in ROM, as the KC 87. A Z80 (U880) at 2.4576 MHz, a CTC, two PIOs and 40x24 characters from discrete logic.
//
//   &0000-   RAM, 16K inside and more in modules
//   &C000    BASIC, or a ROM module over it, or the 64K module's RAM
//   &E800    the colour card's memory, 1K
//   &EC00    the screen, 1K
//   &F000    the operating system; at &0000 too from a reset to the first address above &7FFF
//   port 80  the CTC: 0 the tape's half waves and the beep, 1 the user's, 2 and 3 the clock's seconds
//   port 88  PIO 1: A the border, rows, LED and beep, its strobe the tape's edges; B the user port
//   port 90  PIO 2: the keyboard between its two ports
//
// Written from the machine's schematics (as redrawn by U. Zander) and the commented listing of its operating system
// (V. Pohlers). See docs/kc87.md.

#include "cores/kc87/kc87.h"

#include "cores/kc87/floppy.h"
#include "cores/kc87/keyboard.h"
#include "cores/kc87/plotter.h"
#include "cores/kc87/video.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/kc_cas/kc_cas_format.h"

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

constexpr int kClockHz = 2'457'600; // 9.8304 MHz / 4

constexpr std::uint16_t kModuleBase = 0xC000;
constexpr std::uint16_t kVideoBase = 0xE800;
constexpr std::uint16_t kRomBase = 0xF000;
constexpr std::size_t kRomSize = 4096;
constexpr std::size_t kFontSize = 2048;
constexpr std::size_t kModuleSize = kVideoBase - kModuleBase; // 10K
constexpr std::size_t kBankSize = 0x4000;
constexpr std::uint16_t kBankBase = 0x4000;

// The mega-ROM, a module with every program of the machine's collectors: port FF chooses one of 256 segments of
// five 2K pieces, each piece from its own 512K of the chip.
constexpr std::size_t kMegaPiece = 2048;
constexpr std::size_t kMegaSegments = 256;
constexpr std::size_t kMegaRomSize = kModuleSize * kMegaSegments;

// PIO 1's port A.
constexpr std::uint8_t kGraphicLamp = 0x40;
constexpr std::uint8_t kBeepOn = 0x80;

constexpr int kTapeChannel = 0;
constexpr int kSecondsPrescaler = 2;
constexpr int kSeconds = 3;

// The operating system waits for the tape's next half wave in a cell its interrupt routine fills (&FF8D and &FF97 in
// OS 1.2): LD A,(cell); OR A; JR Z.
constexpr int kTapeWaitCycles = 13 + 4 + 12;
constexpr int kTapeWaitFetches = 3;

struct ModelInfo {
  const char* id;
  const char* os;
  const char* basic;
  bool colour;
};
constexpr ModelInfo kModels[] = {
    {"Z9001", "1.1", "none", false},
    {"KC85-1", "1.2", "none", true},
    {"KC87.1", "1.2", "85", true},
    {"KC87.2", "1.3", "86", true},
};

struct RomInfo {
  const char* id; // the setting's value
  const char* firmware;
  const char* label;
  KnownDump dump;
};
const std::vector<RomInfo>& systems() {
  static const std::vector<RomInfo> kSystems = {
      {"1.1", "kc87.os11", "OS 1.1 (1984)", {"181403b4b374828e6a087dc88b68f08d4552fb61", kRomSize, "OS 1.1"}},
      {"1.2", "kc87.os12", "OS 1.2 (1985)", {"553609631f5eaa7d6758a73f56c613e280a5b310", kRomSize, "OS 1.2"}},
      {"1.3", "kc87.os13", "OS 1.3 (1988)", {"b1df6b499517c8366a0795030ee800e8a258e938", kRomSize, "OS 1.3"}},
  };
  return kSystems;
}
const std::vector<RomInfo>& basics() {
  static const std::vector<RomInfo> kBasics = {
      {"85",
       "kc87.basic85",
       "BASIC of the KC 87.10",
       {"ea85b53e21429c4cb85cdb81b92f278a8f4eb574", kModuleSize, "BASIC (KC 87.10)"}},
      {"86",
       "kc87.basic86",
       "BASIC of the KC 87.20, with the plotter's commands",
       {"8ffecc64ba35c953c93738f8568c83dc6af1ae72", kModuleSize, "Plotter-BASIC (KC 87.20)"}},
  };
  return kBasics;
}

template <class Table>
const auto& find_by_id(const Table& table, const std::string& id) {
  const auto it = std::find_if(std::begin(table), std::end(table), [&](const auto& entry) { return entry.id == id; });
  if (it == std::end(table)) {
    throw std::runtime_error("KC 87: no such option: " + id);
  }
  return *it;
}

class Kc87;

struct Link {
  Kc87* machine_;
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

class Kc87 final : public MachineBase, private OnScreenKeyboard, private DriveLight {
  friend struct Link;

public:
  explicit Kc87(const CoreCreateParams& params)
      : MachineBase("Robotron KC 87", kClockHz, kc87::kFrameCycles), cpu_(Link{this}), keyboard_(controller_),
        cassette_(
            {"tap", "kcc", "kcb", "sss", "com", "tp2", "kcm", "853"},
            [](std::span<const std::uint8_t> image, std::string_view name) {
              constexpr std::string_view kType = "COM"; // in a program's header record
              if (name.ends_with("com") && !devices::is_kc_cas(image, name) &&
                  (image.size() < 128 || !std::equal(kType.begin(), kType.end(), image.begin() + 8))) {
                throw std::runtime_error("This file has no header for the tape: a program for &C000 goes in the ROM "
                                         "module's slot");
              }
              return devices::read_kc_cas(image, name, devices::KcCasFlavour::z9001());
            },
            clock_, kClockHz),
        module_slot_(
            {"rom", "ROM module", {"rom", "bin", "com"}, true},
            [](std::span<const std::uint8_t> image, const std::string&) {
              if (image.empty() || (image.size() > kModuleSize && image.size() != kMegaRomSize)) {
                throw std::runtime_error("A ROM module holds up to 10K at &C000, the mega-ROM 2560K");
              }
            },
            [this](std::span<const std::uint8_t> image, const std::string&, bool restored) {
              module_.assign(image.begin(), image.end());
              if (!restored) {
                module_on_ = true;
              }
            }),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const auto& sync = params.sync_settings;
    const auto load = [&](const char* id, std::size_t size) {
      auto data = params.firmware ? params.firmware(id) : std::nullopt;
      if (!data || data->size() != size) {
        throw std::runtime_error(std::string("The KC 87 needs its firmware (") + id + "): see the firmware manager.");
      }
      return *data;
    };
    rom_ = load(find_by_id(systems(), sync.get_string("os")).firmware, kRomSize);
    if (sync.get_string("basic") != "none") {
      basic_ = load(find_by_id(basics(), sync.get_string("basic")).firmware, kModuleSize);
    }
    const int kilobytes = std::stoi(sync.get_string("ram"));
    banked_ = kilobytes == 64;
    ram_.assign(banked_ ? kVideoBase : static_cast<std::size_t>(kilobytes) * 1024, 0);
    second_bank_.assign(banked_ ? kBankSize : 0, 0);
    if (sync.get_bool("floppy")) {
      boot_ = load("kc87.boot", kBootSize);
      boot_.resize(kModuleSize, 0xFF);
      floppy_ = std::make_unique<kc87::FloppyModule>(kClockHz);
    }
    if (sync.get_bool("plotter")) {
      plotter_ = std::make_unique<kc87::Plotter>();
    }
    accelerate_ = sync.get_bool("accelerate");

    kc87::Video::Setup setup;
    setup.colour = sync.get_bool("colour");
    const std::string characters = sync.get_string("characters");
    setup.soft_characters = characters == "ram";
    const std::string graphics = sync.get_string("graphics");
    setup.graphics = graphics == "robotron" ? kc87::Graphics::Robotron
                     : graphics == "krt"    ? kc87::Graphics::Krt
                                            : kc87::Graphics::None;
    const bool later_font = std::string_view(sync.get_string("model")).starts_with("KC87");
    auto font = characters == "umlaut" ? load("kc87.font_umlaut", 2 * kFontSize)
                                       : load(later_font ? "kc87.font87" : "kc87.font", kFontSize);
    video_ = std::make_unique<kc87::Video>(std::move(font), setup);

    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    bay_.attach(module_slot_);
    if (floppy_) {
      floppy_->attach(bay_);
    }

    wire_ports();
    offer_services();
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    keys_changed();
    cassette_.sample(input);
    if (plotter_) {
      plotter_->begin_frame();
    }
    video_->begin_frame();
    while (frame_cycle_ < kc87::kFrameCycles) {
      step();
    }
    video_->draw_until(kc87::kFrameCycles);
    if (floppy_) {
      floppy_->catch_up(clock_);
    }
    if (plotter_) {
      plotter_->end_frame();
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    // 7.3728 MHz dots are square on a PAL television, whose square pixels come at 7.375 MHz
    return {video_->pixels(),    kc87::kVisibleWidth,  kc87::kVisibleHeight, kc87::kVisibleWidth,
            kc87::kVisibleWidth, kc87::kVisibleHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    beeper_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("kc87", 1, [&] {
      archive.sync_vector("ram", ram_);
      archive.sync_vector("second_bank", second_bank_);
      archive.sync("starting", starting_);
      archive.sync("module_on", module_on_);
      archive.sync("second_bank_on", second_bank_on_);
      archive.sync("high_ram_on", high_ram_on_);
      archive.sync("segment", segment_);
      archive.sync("port_a", port_a_);
      archive.sync("user_port", user_port_);
      archive.sync("tape_out", tape_out_);
      archive.sync("tape_in", tape_in_);
      archive.sync("wait", wait_);
      archive.sync("ctc_ahead", ctc_ahead_);
      archive.sync("last_fetch", last_fetch_);
      archive.sync("previous_pc", previous_pc_);
      archive.sync("interrupt_vector", interrupt_vector_);
      cpu_.sync_state(archive);
      ctc_.sync_state(archive);
      pio1_.sync_state(archive);
      pio2_.sync_state(archive);
      video_->sync_state(archive);
      beeper_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
      module_slot_.sync_state(archive);
      if (floppy_) {
        floppy_->sync_state(archive);
      }
      if (plotter_) {
        plotter_->sync_state(archive);
      }
    });
  }

private:
  static constexpr std::size_t kBootSize = 1280;

  void wire_ports() {
    ctc_.set_zero_count_listener(
        [](void* machine, int channel, std::int64_t cycle) {
          static_cast<Kc87*>(machine)->zero_count(channel, cycle);
        },
        this);
    pio1_.strobes_without_ready = true;
    pio1_.out_pa = [this](std::uint8_t value) { write_port_a(value); };
    pio1_.out_pb = [this](std::uint8_t value) {
      user_port_ = value;
      if (plotter_) {
        plotter_->write(value);
      }
    };
    pio1_.in_pb = [this] {
      return static_cast<std::uint8_t>(user_port_ & (plotter_ ? kc87::Plotter::lines() : 0xFF));
    };
    pio2_.out_pa = [this](std::uint8_t) { keys_changed(); };
    pio2_.out_pb = [this](std::uint8_t) { keys_changed(); };
    pio2_.in_pa = [this] {
      polled_ = true;
      return keyboard_.columns(driven_columns(), driven_rows());
    };
    pio2_.in_pb = [this] {
      polled_ = true;
      return keyboard_.rows(driven_columns(), driven_rows());
    };
  }

  void offer_services() {
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(*this);
    if (floppy_) {
      offer<DriveActivity>(*floppy_);
      offer<DiskInfo>(*floppy_);
    }
    if (plotter_) {
      offer<Printer>(*plotter_);
    }
    offer_debugger(debug_);
    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    screen_domain_.rebind(video_->screen());
    colour_domain_.rebind(video_->colours());
    font_domain_.rebind(video_->font());
    dots_domain_.rebind(video_->dots());
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(screen_domain_);
    add_domain(colour_domain_);
    add_domain(rom_domain_);
    add_domain(font_domain_);
    if (!video_->dots().empty()) {
      add_domain(dots_domain_);
    }
  }

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    std::fill(second_bank_.begin(), second_bank_.end(), std::uint8_t{0});
    video_->power_on();
    reset_line();
  }

  void reset_line() override {
    starting_ = true;
    module_on_ = true;
    second_bank_on_ = false;
    high_ram_on_ = false;
    segment_ = 0;
    user_port_ = 0xFF;
    wait_ = 0;
    ctc_.reset();
    pio1_.reset();
    pio2_.reset();
    video_->reset();
    write_port_a(0);
    if (floppy_) {
      floppy_->reset(clock_);
    }
    if (plotter_) {
      plotter_->reset();
    }
    cpu_.ResetLine();
    update_interrupt();
  }

  // ---- the clock ----
  void step() {
    if (ctc_.next_event() <= clock_ + ctc_ahead_) {
      ctc_.run_to(clock_ + ctc_ahead_);
      update_interrupt();
    }
    if (cassette_.playing()) {
      tape_moved();
    }
    if (wait_ > 0) {
      --wait_;
    } else if (!reset_held_) {
      cpu_.ExecuteOne();
    }
    advance_clock(1);
  }

  // The tape's signal goes through an edge detector to PIO 1's strobe, so both its edges interrupt.
  void tape_moved() {
    const bool level = cassette_.ear();
    if (level == tape_in_) {
      return;
    }
    tape_in_ = level;
    tape_sound_.set_level(synth_, sound_time(), level);
    pio1_.strobe_a(false);
    pio1_.strobe_a(true);
    update_interrupt();
  }

  void zero_count(int channel, std::int64_t cycle) {
    if (channel == kTapeChannel) {
      tape_out_ = !tape_out_;
      cassette_.output(tape_out_);
      update_beep();
    } else if (channel == kSecondsPrescaler) {
      ctc_.pulse_trigger(kSeconds, cycle);
    }
  }

  // ---- interrupts: PIO 2, PIO 1, then the CTC ----
  void update_interrupt() {
    const bool second = pio2_.ieo(true);
    const bool third = pio1_.ieo(second);
    cpu_.FlagI = pio2_.interrupt_request() || (second && pio1_.interrupt_request()) ||
                 (third && ctc_.interrupt_request());
  }
  void acknowledge_interrupt() {
    if (pio2_.interrupt_request()) {
      interrupt_vector_ = pio2_.acknowledge();
    } else if (pio2_.ieo(true) && pio1_.interrupt_request()) {
      interrupt_vector_ = pio1_.acknowledge();
    } else if (pio1_.ieo(pio2_.ieo(true)) && ctc_.interrupt_request()) {
      interrupt_vector_ = ctc_.acknowledge();
    } else {
      interrupt_vector_ = 0xFF;
    }
    update_interrupt();
  }
  // RETI ends the routine of the first device in the chain that is in service.
  void return_from_interrupt() {
    if (!pio2_.ieo(true)) {
      pio2_.reti();
    } else if (!pio1_.ieo(true)) {
      pio1_.reti();
    } else {
      ctc_.reti();
    }
    update_interrupt();
  }

  // ---- memory ----
  [[nodiscard]] bool ram_at(std::uint16_t address) const {
    if (address >= ram_.size() || (starting_ && address < kRomSize)) {
      return false;
    }
    return address < kModuleBase || high_ram_on_;
  }
  [[nodiscard]] bool in_second_bank(std::uint16_t address) const {
    return second_bank_on_ && address >= kBankBase && address < kBankBase + kBankSize;
  }

  // The 10K at &C000: a module there takes the place of the BASIC inside.
  [[nodiscard]] std::uint8_t module_byte(std::uint16_t address) const {
    const std::size_t offset = address - kModuleBase;
    if (module_.size() == kMegaRomSize) {
      if (module_on_) {
        const std::size_t piece = offset / kMegaPiece;
        return module_[(piece * kMegaSegments + segment_) * kMegaPiece + offset % kMegaPiece];
      }
    } else if (offset < module_.size()) {
      return module_[offset];
    } else if (floppy_ && module_on_ && module_.empty()) {
      return boot_[offset];
    }
    return basic_.empty() ? 0xFF : basic_[offset];
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address >= kRomBase) {
      return rom_[address - kRomBase];
    }
    if (address >= kVideoBase) {
      return video_->peek(address);
    }
    if (starting_ && address < kRomSize) {
      return rom_[address];
    }
    if (ram_at(address)) {
      return in_second_bank(address) ? second_bank_[address - kBankBase] : ram_[address];
    }
    return address >= kModuleBase ? module_byte(address) : 0xFF;
  }

  void poke(std::uint16_t address, std::uint8_t value) {
    if (address >= kRomBase) {
      return;
    }
    if (address >= kVideoBase) {
      video_->poke(address, value);
    } else if (ram_at(address)) {
      (in_second_bank(address) ? second_bank_[address - kBankBase] : ram_[address]) = value;
    }
  }

  // The screen's and the colour card's memory belong to the beam while it draws the text.
  void video_accessed() {
    wait_ += video_->wait(frame_cycle_);
    video_->draw_until(frame_cycle_);
  }

  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) {
    if ((address & 0x8000) != 0) {
      starting_ = false;
      if (address >= kVideoBase && address < kRomBase) {
        video_accessed();
      }
    }
    return peek(address);
  }

  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (address >= kVideoBase) {
      if (address < kRomBase) {
        video_accessed();
        video_->write(address, value);
      } else if (address >= 0xF800) {
        module_on_ = (address & 0x0400) != 0; // the switchable ROM modules watch for these writes
      }
      return;
    }
    poke(address, value);
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) {
    const auto low = static_cast<std::uint8_t>(port);
    std::uint8_t value = 0xFF;
    switch (low & 0xF8) {
    case 0x80:
      value = ctc_.read(low & 3, clock_ + ctc_ahead_);
      break;
    case 0x88:
      value = pio1_.read(low & 3);
      break;
    case 0x90:
      value = pio2_.read(low & 3);
      break;
    default:
      if (video_->takes_port(low)) {
        value = video_->read_port(port);
      } else if (floppy_ && kc87::FloppyModule::takes_port(low)) {
        value = floppy_->read_port(low, clock_);
      } else {
        switch_banks(low);
      }
      break;
    }
    return value;
  }

  void write_port(std::uint16_t port, std::uint8_t value) {
    const auto low = static_cast<std::uint8_t>(port);
    switch (low & 0xF8) {
    case 0x80:
      ctc_.write(low & 3, value, clock_ + ctc_ahead_);
      break;
    case 0x88:
      pio1_.write(low & 3, value);
      break;
    case 0x90:
      pio2_.write(low & 3, value);
      break;
    default:
      if (video_->takes_port(low)) {
        video_->draw_until(frame_cycle_);
        video_->write_port(port, value);
      } else if (floppy_ && kc87::FloppyModule::takes_port(low)) {
        floppy_->write_port(low, value, clock_);
      } else if (low == 0xFF) {
        segment_ = value;
      } else {
        switch_banks(low);
      }
      break;
    }
    update_interrupt();
  }

  // The 64K module: any access to ports 4 to 7 switches it, whatever the value.
  void switch_banks(std::uint8_t port) {
    if (!banked_) {
      return;
    }
    switch (port) {
    case 4:
    case 5:
      second_bank_on_ = port == 5;
      break;
    case 6:
    case 7:
      high_ram_on_ = port == 7;
      break;
    default:
      break;
    }
  }

  void write_port_a(std::uint8_t value) {
    video_->draw_until(frame_cycle_);
    video_->write_port_a(value);
    port_a_ = value;
    update_beep();
  }

  void update_beep() { beeper_.set_level(synth_, sound_time(), tape_out_ && (port_a_ & kBeepOn) != 0); }

  // The keyboard's lines as PIO 2 drives them now: a pin made an input is pulled high at once, without a data write.
  [[nodiscard]] std::uint8_t driven_columns() const { return driven(pio2_.mode_a(), pio2_.output_a(), pio2_.port_a()); }
  [[nodiscard]] std::uint8_t driven_rows() const { return driven(pio2_.mode_b(), pio2_.output_b(), pio2_.port_b()); }
  static std::uint8_t driven(int mode, std::uint8_t output, std::uint8_t inputs) {
    constexpr int kOutputMode = 0, kBitControlMode = 3;
    return mode == kOutputMode      ? output
           : mode == kBitControlMode ? static_cast<std::uint8_t>(output | inputs)
                                     : std::uint8_t{0xFF};
  }

  // The rows of the keyboard interrupt when a key joins one to a column held low.
  void keys_changed() {
    pio2_.port_b_write(keyboard_.rows(driven_columns(), driven_rows()));
    update_interrupt();
  }

  // ---- loading faster ----
  // Whole passes of the operating system's wait for the tape's next half wave are taken out of the tape, and out of
  // the CTC that measures it, so the length it reads is the same. They stop short of anything else that is due.
  void skip_tape_wait(std::uint16_t pc) {
    const std::uint16_t previous = previous_pc_;
    previous_pc_ = pc;
    if (peek(pc) != 0x3A || previous != static_cast<std::uint16_t>(pc + 4) || cpu_.FlagI || !cpu_.IFF1()) {
      return;
    }
    const auto at = [&](int offset) { return peek(static_cast<std::uint16_t>(pc + offset)); };
    if (at(3) != 0xB7 || at(4) != 0x28 || at(5) != 0xFA ||
        peek(static_cast<std::uint16_t>(at(1) | (at(2) << 8))) != 0) {
      return;
    }
    const std::int64_t edge = cassette_.deck().cycles_to_next_edge(clock_);
    const std::int64_t event = ctc_.next_event();
    std::int64_t room = edge - 1;
    if (event != devices::Z80Ctc::kNever) {
      room = std::min(room, event - (clock_ + ctc_ahead_) - 1);
    }
    const std::int64_t passes = room / kTapeWaitCycles;
    if (passes <= 0) {
      return;
    }
    cassette_.deck().advance(clock_, passes * kTapeWaitCycles);
    ctc_ahead_ += passes * kTapeWaitCycles;
    auto& refresh = cpu_.Regs[Cpu::R];
    refresh = static_cast<std::uint8_t>((refresh & 0x80) | ((refresh + passes * kTapeWaitFetches) & 0x7F));
  }

  // ---- services ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"kc87"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    return (port_a_ & kGraphicLamp) != 0 ? std::vector<std::string>{"Key Graphic"} : std::vector<std::string>{};
  }
  [[nodiscard]] bool disks_busy() const { return floppy_ && floppy_->busy(); }
  [[nodiscard]] bool light_on() const override { return disks_busy() || cassette_.light_on(); }
  [[nodiscard]] std::string light_label() const override { return disks_busy() ? "Disk" : cassette_.light_label(); }

  Cpu cpu_;
  devices::Z80Ctc ctc_;
  devices::Z80Pio pio1_;
  devices::Z80Pio pio2_;
  kc87::Keyboard keyboard_;
  std::unique_ptr<kc87::Video> video_;
  std::unique_ptr<kc87::FloppyModule> floppy_;
  std::unique_ptr<kc87::Plotter> plotter_;
  Cassette cassette_;
  ImageSlot module_slot_;
  SlotBay bay_;
  devices::OneBitBeeper beeper_{"beep"};
  devices::OneBitBeeper tape_sound_{"tape_in"};

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> second_bank_; // the 64K module's other 16K at &4000
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> basic_;
  std::vector<std::uint8_t> boot_;
  std::vector<std::uint8_t> module_;

  bool banked_ = false; // the 64K module is fitted
  bool accelerate_ = true;
  bool starting_ = true; // the ROM answers at &0000 too
  bool module_on_ = true;
  bool second_bank_on_ = false;
  bool high_ram_on_ = false;
  std::uint8_t segment_ = 0;
  std::uint8_t port_a_ = 0;
  std::uint8_t user_port_ = 0xFF;
  bool tape_out_ = false; // the flip-flop behind the CTC's channel 0
  bool tape_in_ = false;
  int wait_ = 0;               // cycles the CPU still waits for the video memory
  std::int64_t ctc_ahead_ = 0; // the CTC's time ahead of the machine's: what loading has skipped
  std::uint8_t last_fetch_ = 0;
  std::uint16_t previous_pc_ = 0;
  std::uint8_t interrupt_vector_ = 0xFF;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain screen_domain_{"Screen", std::span<std::uint8_t>{}};
  ByteSpanDomain colour_domain_{"Colour RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain dots_domain_{"Graphics RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"OS ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain font_domain_{"Character ROM", std::span<std::uint8_t>{}, false};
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
std::uint8_t Link::ReadHardware(std::uint16_t port) {
  const std::uint8_t value = machine_->read_port(port);
  machine_->update_interrupt();
  return value;
}
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->debug_.port_write(port, value);
  machine_->write_port(port, value);
}
std::uint8_t Link::FetchDB() { return machine_->interrupt_vector_; }
void Link::OnExecFetch(std::uint16_t address) {
  if (machine_->accelerate_ && machine_->cassette_.playing()) {
    machine_->skip_tape_wait(address);
  }
}
void Link::IRQACKCallback() { machine_->acknowledge_interrupt(); }

class Kc87Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    auto presets = model_presets(sync_schema(), "model", "Robotron ");
    presets.push_back({"kc87-cpm",
                       "KC 87 with 64K and floppy disks (CP/M)",
                       "The KC 87.11 with the 64K RAM module and the floppy module: BOOT starts CP/M from a system disk.",
                       {{"model", std::string("KC87.1")}, {"ram", std::string("64")}, {"floppy", true}}});
    presets.push_back({"kc87-plotter",
                       "KC 87.21 with the graphics board and plotter",
                       "The KC 87 with Plotter-BASIC, 48K, Robotron's pixel graphics and the XY 4131 plotter.",
                       {{"model", std::string("KC87.2")},
                        {"ram", std::string("48")},
                        {"graphics", std::string("robotron")},
                        {"plotter", true}}});
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "kc87",
        "",
        "KC 87",
        "Robotron Z 9001, KC 85/1 and KC 87",
        "Vitrine contributors",
        "Home computers made by Robotron in Dresden: the Z 9001 of 1984, later renamed the KC 85/1, and the KC 87, "
        "which has BASIC in ROM. They are unrelated to the KC 85/2 to 85/4, which were made in Mühlhausen.",
        "Robotron",
        1984};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "U880 (a Zilog Z80), 2.46 MHz", "discrete logic, 40x24 characters, 8 colours", "beeper", "16K",
         "cassette, ROM modules"},
        {"Z9001", "", "discrete logic, 40x24 characters", "", "", ""},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The machine, with its operating system, BASIC and colour card.", "KC87.1",
                      {{"Z9001", "Z 9001 (1984)"},
                       {"KC85-1", "KC 85/1 (1985)"},
                       {"KC87.1", "KC 87.11 (1987)"},
                       {"KC87.2", "KC 87.21 (1988, Plotter-BASIC)"}});
      std::vector<SettingOption> options;
      for (const auto& system : systems()) {
        options.push_back({system.id, system.label});
      }
      schema.add_enum("os", "Operating system", "The 4K ROM at &F000.", "1.2", std::move(options));
      options = {{"none", "None: load it from tape or fit a module"}};
      for (const auto& basic : basics()) {
        options.push_back({basic.id, basic.label});
      }
      schema.add_enum("basic", "BASIC in ROM", "The 10K at &C000. A ROM module takes its place.", "85",
                      std::move(options));
      schema.add_bool("colour", "Colour card",
                      "Eight colours, blinking and a coloured border. The models whose number ends in 0 came without it.",
                      true);
      schema.add_enum("ram", "RAM", "The 16K inside and RAM modules. The 64K module's extra memory is switched in by CP/M.",
                      "48", {{"16", "16K"}, {"32", "32K"}, {"48", "48K"}, {"64", "16K + 64K module"}});
      schema.group("Modules");
      schema.add_enum("graphics", "Pixel graphics",
                      "Robotron's graphics board (256x192, two colours), or the KRT that hobbyists built (320x192 with the "
                      "text's colours).",
                      "none", {{"none", "None"}, {"robotron", "Robotron, 256x192"}, {"krt", "KRT, 320x192"}});
      schema.add_enum("characters", "Characters",
                      "The machine's own character ROM, one with a second set of German letters switched at port BB, or a "
                      "board with RAM for the upper 128 characters.",
                      "standard",
                      {{"standard", "The machine's own"},
                       {"umlaut", "With a second, German set"},
                       {"ram", "Upper half programmable"}});
      schema.add_bool("floppy", "Floppy module",
                      "Robotron's floppy disk module with two drives and the boot module. CP/M needs the 64K module too.",
                      false);
      schema.add_bool("plotter", "Plotter XY 4131",
                      "The small flat plotter on the user port. What it draws is kept as HP-GL in the printer's file.",
                      false);
      schema.group("Cassette");
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The operating system's waits for the tape are cut short; the memory loaded is identical. Off, a "
                      "tape loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The beeper.", 50, 0, 100);
      schema.add_int("tape_volume", "Tape volume", "The cassette's signal while it plays.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      for (const auto* table : {&systems(), &basics()}) {
        for (const auto& rom : *table) {
          list.push_back({rom.firmware, std::string("KC 87: ") + rom.dump.label, false, {rom.dump}});
        }
      }
      list.push_back({"kc87.font",
                      "Z 9001 and KC 85/1 character ROM",
                      false,
                      {{"2e4928ba7161f5cce7173b7d2ded3d6596ae2aa2", kFontSize, "Z 9001 character ROM"}}});
      list.push_back({"kc87.font87",
                      "KC 87 character ROM",
                      false,
                      {{"b378d321a62f43234ed1667a37169035edd64365", kFontSize, "KC 87 character ROM"}}});
      list.push_back({"kc87.font_umlaut",
                      "Z 9001 character ROM with a second, German set",
                      false,
                      {{"6f834e70966580e30ef7e315db1ab30d6dc3bd51", 2 * kFontSize, "Z 9001 character ROM, two sets"}}});
      list.push_back({"kc87.boot",
                      "KC 87 boot module (for the floppy module)",
                      false,
                      {{"19278338b99c45bd0545bf6cb484a1d9b06f2dba", 1280, "KC 87 boot module"}}});
      return list;
    }();
    return kFirmware;
  }

  std::vector<std::string> per_model_sync_keys() const override { return {"os", "basic", "colour"}; }
  std::map<std::string, SettingValue> model_sync_defaults(std::string_view model) const override {
    const auto& info = find_by_id(kModels, std::string(model));
    return {{"os", std::string(info.os)}, {"basic", std::string(info.basic)}, {"colour", info.colour}};
  }

  std::map<std::string, std::string> default_bindings() const override { return kc87::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Kc87>(params);
  }
};

} // namespace

const emu::CoreFactory& kc87_factory() {
  static const Kc87Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
