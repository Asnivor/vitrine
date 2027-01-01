// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Nuova Elettronica's Z80NE (Italy, 1979): a Z80 kit computer in cards on a proprietary bus, published in the
// magazine Nuova Elettronica from issue 68. See docs/z80ne.md.
//
//   LX382  CPU card: Z80 at 1.92 MHz, 1K of RAM at 0000-03FF, the EPROM at 8000-83FF
//   LX383  hex keyboard and display interface (ports F0-FF), with LX384 keyboard and eight digits
//   LX385  cassette interface: an AY-3-1015 / CDP1854 UART at ports EE and EF
//   LX388  video card: MC6847, 512 bytes of video RAM at EC00-EDFF (32 x 16 characters), keyboard at EA, retrace at EB
//   LX387  alphanumeric keyboard: KR2376 encoder
//   LX548  16K BASIC EPROM at 0000-3FFF (EP548)
//   LX390  floppy interface: FD1771 at D0-D7 and its EPROM (EP390, EP1390, EP2390) at F000-F3FF
//   LX529  graphics video card: SY6545, three PIOs, attribute RAM, beeper (ports 80-8F), with EP529/EP530 fonts
//
// The memory map of each model is in the functions below. The boot ROM's first 1024 bytes show at 0000-03FF until
// the CPU reads the memory map's ROM area or the floppy port D6, as on the board, where the ENH line rises and lets
// the RAM expansion answer there.

#include "cores/z80ne/z80ne.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/flux_station.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/z80ne/cassette.h"
#include "cores/z80ne/floppy.h"
#include "cores/z80ne/keyboard.h"
#include "cores/z80ne/panel.h"
#include "cores/z80ne/video.h"
#include "devices/cpu/z80/z80.h"
#include "devices/storage/floppy/formats/disk_formats.h"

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
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

constexpr int kCpuHz = 1'920'000;
// The MC6847's crystal: its clock is 14.31818 MHz, seven and a bit ticks to a processor cycle. A field is 262 lines
// of 912 ticks; the frame is 32041 cycles of the Z80.
constexpr std::int64_t kVdgTickHz = 14'318'180;
constexpr int kLx388FrameCycles = 32'041;
constexpr int kPanelFrameCycles = 38'400; // 50 Hz on a machine with no picture of its own
// The LX529's frame: 112 characters by 27 rows of 12 lines at 1.75 MHz, 20.736 ms.
constexpr int kGraphicsFrameCycles = 39'813;

constexpr int kScanPeriod = 1'920; // the LX383's 1 kHz NE555

enum class Model { Z80ne, Z80net, Z80netb, Z80netf, Z80neg };

Model model_of(std::string_view value) {
  if (value == "z80ne") {
    return Model::Z80ne;
  }
  if (value == "z80net") {
    return Model::Z80net;
  }
  if (value == "z80netb") {
    return Model::Z80netb;
  }
  if (value == "z80neg") {
    return Model::Z80neg;
  }
  return Model::Z80netf;
}

int frame_cycles_for(Model model) {
  switch (model) {
  case Model::Z80ne:
    return kPanelFrameCycles;
  case Model::Z80neg:
    return kGraphicsFrameCycles;
  default:
    return kLx388FrameCycles;
  }
}

enum class BootRom { Ep382, Ep548, Ep390, Ep1390, Ep2390, Ep683 };

BootRom boot_rom_of(std::string_view value) {
  if (value == "EP382") {
    return BootRom::Ep382;
  }
  if (value == "EP548") {
    return BootRom::Ep548;
  }
  if (value == "EP390") {
    return BootRom::Ep390;
  }
  if (value == "EP2390") {
    return BootRom::Ep2390;
  }
  if (value == "EP683") {
    return BootRom::Ep683;
  }
  return BootRom::Ep1390;
}

struct RomFile {
  const char* id;
  const char* label;
  std::size_t size;
  const char* sha1;
};

constexpr RomFile kEp382{"z80ne.ep382", "EP382 hex monitor (LX382 CPU card, 1K)", 0x400,
                         "adcac04b83c09265517b7bafbc2f5f665d751bec"};
constexpr RomFile kEp390{"z80ne.ep390", "EP390 5.5K floppy BASIC boot EPROM (LX390, 1K)", 0x400,
                         "523caa97112a9e67cc078c1a70ceee94ec232093"};
constexpr RomFile kEp1390{"z80ne.ep1390", "EP1390 NE-DOS 1.5 boot EPROM (LX390, 1K)", 0x400,
                          "e23418b8f8261a17892f3a73ec09c72bb02e1d0b"};
constexpr RomFile kEp2390{"z80ne.ep2390", "EP2390 NE-DOS G.1 boot EPROM (LX390, 1K)", 0x400,
                          "b80f75c1ac4905ae369ecbc9b9ce120cc85502ed"};
constexpr RomFile kEp683{"z80ne.ep683", "EP683 SONE boot EPROM (LX390, 2K)", 0x800,
                         "efd6412ecde67a2e8cd1141ff6d4cf7b8e9eca8c"};
constexpr std::array<RomFile, 8> kEp548{{
    {"z80ne.ep548_1", "EP548 16K BASIC, chip 1 (548-1.ic1, 2K)", 0x800, "0ea8af010786a080f823a879a4211f5712d260da"},
    {"z80ne.ep548_2", "EP548 16K BASIC, chip 2 (548-2.ic2, 2K)", 0x800, "ccf31d3f9d02c3b68a0ee3be4984424df0e83ab0"},
    {"z80ne.ep548_3", "EP548 16K BASIC, chip 3 (548-3.ic3, 2K)", 0x800, "ff5b6e49a137c2ff9cb760c39bfd85ce4b52bb7d"},
    {"z80ne.ep548_4", "EP548 16K BASIC, chip 4 (548-4.ic4, 2K)", 0x800, "0beaa8927faaf61f6c3fc0ea1d3d5670f901aae3"},
    {"z80ne.ep548_5", "EP548 16K BASIC, chip 5 (548-5.ic5, 2K)", 0x800, "e736a3124819ffb43e96a8114cd188f18d538053"},
    {"z80ne.ep548_6", "EP548 16K BASIC, chip 6 (548-6.ic6, 2K)", 0x800, "57588be4e360658dbb313946d7a608e36c1fdd68"},
    {"z80ne.ep548_7", "EP548 16K BASIC, chip 7 (548-7.ic7, 2K)", 0x800, "d52f1519c798e91f25648e996b1db174d90ce0f5"},
    {"z80ne.ep548_8", "EP548 16K BASIC, chip 8 (548-8.ic8, 2K)", 0x800, "2de7a8941ba48d463974c73d62e994d3cbe2868d"},
}};
constexpr RomFile kEp529{"z80ne.ep529", "EP529 character generator, characters 00-7F (LX529, 2K)", 0x800,
                         "06412336458fd5687675a2d5a470ce4b14acbf0c"};
constexpr RomFile kEp530{"z80ne.ep530", "EP530 character generator, characters 80-FF (LX529, 2K)", 0x800,
                         "b52d5574852042b88af775fddc070977ec6fb6e2"};

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, const RomFile& rom) {
  const auto data = params.firmware ? params.firmware(rom.id) : std::nullopt;
  if (!data || data->size() != rom.size) {
    throw std::runtime_error(std::string("The Z80NE needs ") + rom.label + " (" + rom.id +
                             "): see the firmware manager.");
  }
  return *data;
}

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The machine: the hex-keypad Z80NE, the same with the LX388 video card and LX387 keyboard (Z80NET), "
               "with the 16K BASIC EPROM (Z80NETB), the default with the LX390 floppy controller and 56K (Z80NETF), "
               "or the later machine with the LX529 graphics card (Z80NEG).",
               "z80netf",
               {{"z80ne", "Z80NE (hex keypad, cassette)"},
                {"z80net", "Z80NET (LX388 video, LX387 keyboard)"},
                {"z80netb", "Z80NETB (LX388, LX387, 16K BASIC)"},
                {"z80netf", "Z80NETF (LX388, LX387, LX390 floppy, 56K)"},
                {"z80neg", "Z80NEG (LX529 graphics video, LX390 floppy)"}});
    s.add_enum("boot_rom", "Boot EPROM (Z80NETF)",
               "The EPROM in the LX390 socket (or the CPU card's) that starts Z80NETF: the hex monitor EP382, the "
               "16K BASIC EP548, the 5.5K floppy BASIC loader EP390, the NE-DOS 1.5 loader EP1390, or the NE-DOS "
               "G.1 loader EP2390.",
               "EP1390",
               {{"EP382", "EP382 hex monitor"},
                {"EP548", "EP548 16K BASIC"},
                {"EP390", "EP390 5.5K floppy BASIC"},
                {"EP1390", "EP1390 NE-DOS 1.5"},
                {"EP2390", "EP2390 NE-DOS G.1"}});
    s.for_models({"z80netf"});
    s.add_enum("graphics_boot_rom", "Boot EPROM (Z80NEG)",
               "The EPROM in the LX390's socket that starts Z80NEG: EP2390 for the graphics NE-DOS, or EP683 for SONE, "
               "the magazine's CP/M.",
               "EP2390", {{"EP2390", "EP2390 NE-DOS G.1"}, {"EP683", "EP683 SONE"}});
    s.for_models({"z80neg"});
    s.add_enum("baud", "Cassette speed (LX385)",
               "The LX385's data-rate jumper: 300, 600 or 1200 baud. The tape images are recorded at each: match it.",
               "1200", {{"300", "300 baud"}, {"600", "600 baud"}, {"1200", "1200 baud"}});
    s.add_bool("parity_check", "Cassette parity check (P4)",
               "The LX385's P4 jumper: with it the UART sends and checks an even parity bit, which the tapes have; "
               "without it the frame has no parity bit.",
               true);
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "The waits for a tape's next byte are cut short; every bit is still read from the signal and the memory "
               "loaded is identical. Off, tapes load in real time.",
               true);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = SettingsSchema{};
  return schema;
}

class Z80ne;

struct Link {
  Z80ne* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t /*address*/) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

class Z80ne final : public MachineBase, private OnScreenKeyboard, private TapeDeckStatus, private DriveLight {
  friend struct Link;

public:
  explicit Z80ne(const CoreCreateParams& params)
      : MachineBase("Z80NE", kCpuHz, frame_cycles_for(model_of(params.sync_settings.get_string("model")))),
        model_(model_of(params.sync_settings.get_string("model"))),
        boot_rom_(
            boot_rom_of(params.sync_settings.get_string(model_ == Model::Z80neg ? "graphics_boot_rom" : "boot_rom"))),
        baud_(std::stoi(params.sync_settings.get_string("baud"))),
        parity_check_(params.sync_settings.get_bool("parity_check")), cpu_(Link{this}),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    has_lx388_ = model_ == Model::Z80net || model_ == Model::Z80netb || model_ == Model::Z80netf;
    has_lx387_ = model_ != Model::Z80ne;
    has_floppy_ = model_ == Model::Z80netf || model_ == Model::Z80neg;
    has_lx529_ = model_ == Model::Z80neg;
    ram_.resize(has_floppy_ ? kRam56k : kRam64k);
    load_firmware(params);

    panel_.add_buttons(controller_);
    add_power_buttons();
    reset_button_ = controller_.find_button("Reset").value_or(0);
    if (has_lx387_) {
      keyboard_ = std::make_unique<Keyboard>(controller_);
    }
    cassette_ = std::make_unique<Lx385>(controller_, clock_, baud_, !parity_check_,
                                        params.sync_settings.get_bool("accelerate_loaders"));
    cassette_->attach(bay_);
    if (has_floppy_) {
      floppy_ = std::make_unique<Lx390>(bay_, kCpuHz);
    }
    if (has_lx388_) {
      video_ = std::make_unique<Lx388>();
    }
    if (has_lx529_) {
      graphics_ = std::make_unique<Lx529>();
      graphics_->set_font(font_);
      graphics_->keyboard_read = [this] {
        if (!has_lx387_) {
          return std::uint8_t{0xFF};
        }
        polled_ = true;
        return keyboard_->read_pio(now());
      };
    }
    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    add_domain(ram_domain_);
    add_domain(bus_);
    if (has_lx388_) {
      video_domain_ = std::make_unique<ByteSpanDomain>("Video RAM", video_->span());
      add_domain(*video_domain_);
    }
    if (has_lx529_) {
      graphics_domain_ = std::make_unique<ByteSpanDomain>("Video RAM", graphics_->screen_ram());
      add_domain(*graphics_domain_);
      offer<Printer>(graphics_->printer);
    }
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(*this);
    offer<DriveLight>(*this);
    if (has_floppy_) {
      offer<DiskInfo>(*floppy_);
      offer<DriveActivity>(*floppy_);
    }
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    if (has_lx529_) {
      graphics_->printer.begin_frame();
    }
    panel_.sample(input, reset_button_);
    if (has_lx387_) {
      keyboard_->sample(input);
    }
    cassette_->sample(input);
    if (has_lx387_ && keyboard_->break_pressed()) {
      pulse_nmi();
    }
    while (frame_cycle_ < frame_cycles_) {
      // The video card's clock runs on from the processor's: 14.31818 MHz against 1.92 MHz.
      vdg_accum_ += kVdgTickHz;
      vdg_time_ += vdg_accum_ / kCpuHz;
      vdg_accum_ %= kCpuHz;
      if (has_lx388_) {
        video_->run_to(vdg_time_);
      }
      if (has_lx529_) {
        graphics_->run_to(clock_, synth_, clock_ - frame_cycle_, frame_cycles_);
      }
      if (!reset_held_) {
        cpu_.ExecuteOne();
      }
      advance_clock(1);
      run_timers();
    }
    panel_.end_frame(clock_, frame_cycles_);
    if (model_ == Model::Z80ne) {
      panel_view_ = panel_.draw();
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    if (has_lx388_) {
      return video_->video();
    }
    if (has_lx529_) {
      return graphics_->video();
    }
    return panel_view_;
  }

  void put_settings(const SettingsValues& /*settings*/) override {}

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("z80ne", 1, [&] {
      archive.sync("vdg_time", vdg_time_);
      archive.sync("vdg_accum", vdg_accum_);
      archive.sync("boot_shadow", boot_shadow_);
      archive.sync("nmi_at", nmi_at_);
      archive.sync("nmi_end", nmi_end_);
      archive.sync("next_scan", next_scan_);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("boot_copy", std::span(boot_copy_));
      cpu_.sync_state(archive);
      panel_.sync_state(archive);
      cassette_->sync_state(archive);
      if (has_lx387_) {
        keyboard_->sync_state(archive);
      }
      if (has_floppy_) {
        floppy_->sync_state(archive);
      }
      if (has_lx388_) {
        video_->sync_state(archive, vdg_time_);
      }
      if (has_lx529_) {
        graphics_->sync_state(archive);
      }
    });
  }

  // ---- OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    return has_lx387_ ? keyboard_->layout() : std::vector<KeyboardRow>{};
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override {
    return has_lx387_ ? KeyboardStyle{"z80ne"} : KeyboardStyle{};
  }
  [[nodiscard]] std::vector<PictureKey> picture_keys() const override {
    return model_ == Model::Z80ne ? panel_.picture_keys() : std::vector<PictureKey>{};
  }

  // ---- TapeDeckStatus (the LX385's first recorder) ----
  [[nodiscard]] std::size_t media_slot() const override { return cassette_->tape_a().media_slot(); }
  [[nodiscard]] bool loaded() const override { return cassette_->tape_a().loaded(); }
  [[nodiscard]] bool playing() const override { return cassette_->tape_a().playing(); }
  [[nodiscard]] bool tape_recording() const override { return cassette_->tape_a().tape_recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override { return cassette_->tape_a().blank_tape(); }
  [[nodiscard]] int current_block() const override { return cassette_->tape_a().current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override { return cassette_->tape_a().blocks(); }
  [[nodiscard]] double position_seconds() const override { return cassette_->tape_a().position_seconds(); }
  [[nodiscard]] double length_seconds() const override { return cassette_->tape_a().length_seconds(); }
  [[nodiscard]] Controls controls() const override { return cassette_->tape_a().controls(); }
  [[nodiscard]] std::vector<Block> block_details() const override { return cassette_->tape_a().block_details(); }

  // ---- DriveLight ----
  [[nodiscard]] bool light_on() const override {
    return (has_floppy_ && floppy_->light_on()) || cassette_->tape_a().light_on();
  }
  [[nodiscard]] std::string light_label() const override {
    return has_floppy_ && floppy_->light_on() ? "Disk" : "Tape";
  }

private:
  static constexpr std::size_t kRam56k = 0xE000;
  static constexpr std::size_t kRam64k = 0x10000;
  static constexpr std::size_t kBasicSize = 0x4000;
  static constexpr std::size_t kRomSize = 0x400;

  // ---- firmware ----
  void load_firmware(const CoreCreateParams& params) {
    if (model_ == Model::Z80ne || model_ == Model::Z80net) {
      const auto ep382 = load_rom(params, kEp382);
      std::copy(ep382.begin(), ep382.end(), ep382_.begin());
      boot_copy_ = ep382_;
    } else if (model_ == Model::Z80netb) {
      load_basic(params);
    } else if (model_ == Model::Z80netf) {
      switch (boot_rom_) {
      case BootRom::Ep382: {
        const auto rom = load_rom(params, kEp382);
        std::copy(rom.begin(), rom.end(), ep382_.begin());
        boot_copy_ = ep382_;
        break;
      }
      case BootRom::Ep548:
        load_basic(params);
        break;
      case BootRom::Ep390:
        boot_rom_bytes_ = load_rom(params, kEp390);
        copy_boot();
        break;
      case BootRom::Ep1390:
        boot_rom_bytes_ = load_rom(params, kEp1390);
        copy_boot();
        break;
      case BootRom::Ep2390:
        boot_rom_bytes_ = load_rom(params, kEp2390);
        copy_boot();
        break;
      case BootRom::Ep683:
        break; // Z80NEG's alone
      }
    } else if (model_ == Model::Z80neg) {
      boot_rom_bytes_ = load_rom(params, boot_rom_ == BootRom::Ep683 ? kEp683 : kEp2390);
      copy_boot();
      const auto ep529 = load_rom(params, kEp529);
      const auto ep530 = load_rom(params, kEp530);
      std::copy(ep529.begin(), ep529.end(), font_.begin());
      std::copy(ep530.begin(), ep530.end(), font_.begin() + 0x800);
    }
  }

  void load_basic(const CoreCreateParams& params) {
    for (std::size_t chip = 0; chip < kEp548.size(); ++chip) {
      const auto data = load_rom(params, kEp548[chip]);
      std::copy(data.begin(), data.end(), basic_.begin() + static_cast<std::ptrdiff_t>(chip * 0x800));
    }
    boot_copy_ = {};
    if (basic_.size() >= kRomSize) {
      std::copy_n(basic_.begin(), kRomSize, boot_copy_.begin());
    }
  }

  void copy_boot() { std::copy_n(boot_rom_bytes_.begin(), kRomSize, boot_copy_.begin()); }

  // ---- the frame's events ----
  void run_timers() {
    while (next_scan_ <= clock_) {
      panel_.tick(next_scan_);
      next_scan_ += kScanPeriod;
    }
    cassette_->run_to(clock_);
    if (has_floppy_) {
      floppy_->catch_up(clock_);
    }
    if (nmi_at_ >= 0 && clock_ >= nmi_at_) {
      nmi_at_ = -1;
      cpu_.SetNonMaskableInterrupt(true);
      nmi_end_ = clock_ + 4;
    }
    if (nmi_end_ >= 0 && clock_ >= nmi_end_) {
      nmi_end_ = -1;
      cpu_.SetNonMaskableInterrupt(false);
    }
  }

  void pulse_nmi() {
    cpu_.SetNonMaskableInterrupt(true);
    nmi_end_ = clock_ + 4;
  }

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0x00});
    vdg_time_ = 0;
    vdg_accum_ = 0;
    if (has_lx388_) {
      video_->power_on(0);
    }
    if (has_lx529_) {
      graphics_->power_on();
    }
    if (model_ == Model::Z80ne) {
      panel_view_ = panel_.draw();
    }
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    reset_line();
  }

  void reset_line() override {
    cpu_.ResetLine();
    panel_.power_on();
    cassette_->write_control(0);
    if (has_lx387_) {
      keyboard_->reset();
    }
    if (has_floppy_) {
      floppy_->reset(clock_);
    }
    if (has_lx529_) {
      graphics_->reset();
    }
    // EP548 is a ROM at 0000-3FFF, with no shadow copy of the first kilobyte; the others start from a copy there.
    boot_shadow_ = model_ != Model::Z80netb && !(model_ == Model::Z80netf && boot_rom_ == BootRom::Ep548);
    nmi_at_ = -1;
    nmi_end_ = -1;
    cpu_.SetNonMaskableInterrupt(false);
    next_scan_ = clock_;
  }

  void release_boot_shadow() { boot_shadow_ = false; }

  // ---- memory ----
  [[nodiscard]] std::int64_t now() const { return clock_; }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const { return read_memory(address); }

  void poke(std::uint16_t address, std::uint8_t value) { write_memory(address, value); }

  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) const {
    switch (model_) {
    case Model::Z80netb:
      if (address < kBasicSize) {
        return basic_[address];
      }
      if (address >= 0xEC00 && address < 0xEE00) {
        return video_->read(address - 0xEC00);
      }
      return ram_[address];
    case Model::Z80netf:
      return read_memory_expanded(address);
    case Model::Z80neg:
      return read_memory_expanded(address);
    case Model::Z80ne:
    case Model::Z80net:
    default:
      if (address < kRomSize && boot_shadow_) {
        return boot_copy_[address];
      }
      if (address >= 0x8000 && address < 0x8400) {
        return ep382_[address - 0x8000];
      }
      if (has_lx388_ && address >= 0xEC00 && address < 0xEE00) {
        return video_->read(address - 0xEC00);
      }
      return ram_[address];
    }
  }

  [[nodiscard]] std::uint8_t read_memory_expanded(std::uint16_t address) const {
    if (address < kRomSize && boot_shadow_) {
      return boot_copy_[address];
    }
    if (model_ == Model::Z80netf && boot_rom_ == BootRom::Ep548 && address < kBasicSize) {
      return basic_[address];
    }
    if (model_ == Model::Z80netf && boot_rom_ == BootRom::Ep382 && address >= 0x8000 && address < 0x8400) {
      return ep382_[address - 0x8000];
    }
    if (address >= 0xF000 && address - 0xF000u < boot_rom_bytes_.size()) {
      return boot_rom_bytes_[address - 0xF000];
    }
    if (has_lx388_ && address >= 0xEC00 && address < 0xEE00) {
      return video_->read(address - 0xEC00);
    }
    if (address < ram_.size()) {
      return ram_[address];
    }
    return 0xFF;
  }

  void write_memory(std::uint16_t address, std::uint8_t value) {
    switch (model_) {
    case Model::Z80netb:
      if (address < kBasicSize) {
        return;
      }
      if (address >= 0xEC00 && address < 0xEE00) {
        video_->touch(vdg_time_);
        video_->write(address - 0xEC00, value);
        return;
      }
      ram_[address] = value;
      return;
    case Model::Z80netf:
    case Model::Z80neg:
      if (address < kRomSize && boot_shadow_) {
        return;
      }
      if (model_ == Model::Z80netf && boot_rom_ == BootRom::Ep548 && address < kBasicSize) {
        return;
      }
      if (model_ == Model::Z80netf && boot_rom_ == BootRom::Ep382 && address >= 0x8000 && address < 0x8400) {
        return;
      }
      if (address >= 0xF000 && address - 0xF000u < boot_rom_bytes_.size()) {
        return;
      }
      if (has_lx388_ && address >= 0xEC00 && address < 0xEE00) {
        video_->touch(vdg_time_);
        video_->write(address - 0xEC00, value);
        return;
      }
      if (address < ram_.size()) {
        ram_[address] = value;
      }
      return;
    case Model::Z80ne:
    case Model::Z80net:
    default:
      if (address >= 0x8000 && address < 0x8400) {
        return;
      }
      if (has_lx388_ && address >= 0xEC00 && address < 0xEE00) {
        video_->touch(vdg_time_);
        video_->write(address - 0xEC00, value);
        return;
      }
      ram_[address] = value;
      return;
    }
  }

  // The reads that let an expansion board answer over the CPU card's own memory (the ENH line).
  void accessed(std::uint16_t address) {
    if (!boot_shadow_) {
      return;
    }
    if (model_ == Model::Z80ne || model_ == Model::Z80net) {
      if (address >= 0x8000 && address < 0x8400) {
        boot_shadow_ = false;
      }
    } else if (model_ == Model::Z80netf || model_ == Model::Z80neg) {
      if (address >= 0x8000 && address < 0xF800) {
        boot_shadow_ = false;
      }
    }
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) {
    const auto p = static_cast<std::uint8_t>(port & 0xFF);
    if (p >= 0xF0) {
      polled_ = true;
      return panel_.read_keys();
    }
    if (p == 0xEE) {
      return cassette_->read_data();
    }
    if (p == 0xEF) {
      return cassette_->read_status();
    }
    if (has_lx388_) {
      if (p == 0xEA) {
        if (has_lx387_) {
          polled_ = true;
          return keyboard_->read(now());
        }
        return 0xFF;
      }
      if (p == 0xEB) {
        return video_->field_sync();
      }
    }
    if (has_floppy_ && p >= 0xD0 && p <= 0xD7) {
      if (p == 0xD6) {
        release_boot_shadow();
      }
      return floppy_->read(now(), p - 0xD0);
    }
    if (has_lx529_ && p >= 0x80 && p <= 0x8F) {
      polled_ = polled_ || p == 0x85;
      return graphics_->read(p);
    }
    return 0xFF;
  }

  void write_port(std::uint16_t port, std::uint8_t value) {
    const auto p = static_cast<std::uint8_t>(port & 0xFF);
    debug_.port_write(p, value);
    if (p >= 0xF0) {
      if (p < 0xF8) {
        panel_.write_display(p - 0xF0, value);
      } else {
        // A write from F8 on starts the single-step one-shot: an NMI at the next instruction fetch.
        nmi_at_ = now() + 1;
      }
      return;
    }
    if (p == 0xEE) {
      cassette_->write_data(value);
      return;
    }
    if (p == 0xEF) {
      cassette_->write_control(value);
      return;
    }
    if (has_floppy_ && p >= 0xD0 && p <= 0xD7) {
      floppy_->write(now(), p - 0xD0, value);
      return;
    }
    if (has_lx529_ && p >= 0x80 && p <= 0x8F) {
      graphics_->write(p, value);
      return;
    }
  }

  // ---- parts of the machine ----
  Model model_ = Model::Z80netf;
  BootRom boot_rom_ = BootRom::Ep1390;
  int baud_ = 1200;
  bool parity_check_ = true;
  bool has_lx388_ = false;
  bool has_lx387_ = false;
  bool has_floppy_ = false;
  bool has_lx529_ = false;

  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kBasicSize> basic_{};
  std::array<std::uint8_t, kRomSize> ep382_{};
  std::vector<std::uint8_t> boot_rom_bytes_;
  std::array<std::uint8_t, kRomSize> boot_copy_{};
  std::array<std::uint8_t, 0x1000> font_{};
  bool boot_shadow_ = false;

  Cpu cpu_;
  Panel panel_;
  std::unique_ptr<Keyboard> keyboard_;
  std::unique_ptr<Lx385> cassette_;
  std::unique_ptr<Lx390> floppy_;
  std::unique_ptr<Lx388> video_;
  std::unique_ptr<Lx529> graphics_;
  SlotBay bay_;
  std::unique_ptr<ByteSpanDomain> video_domain_;
  std::unique_ptr<ByteSpanDomain> graphics_domain_;

  std::int64_t vdg_time_ = 0;
  std::int64_t vdg_accum_ = 0;
  std::int64_t next_scan_ = 0;
  std::int64_t nmi_at_ = -1;
  std::int64_t nmi_end_ = -1;
  std::size_t reset_button_ = 0;

  VideoView panel_view_{};
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) {
  machine_->accessed(address);
  return machine_->read_memory(address);
}

std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  machine_->accessed(address);
  return machine_->read_memory(address);
}

void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->write_memory(address, value);
}

std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }

class Z80neFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    auto presets = model_presets(sync_schema(), "model", "");
    const auto value = [](const char* text) { return SettingValue(std::string(text)); };
    presets.push_back({"z80netf-basic",
                       "Z80NETF with the 5.5K floppy BASIC",
                       "The floppy machine started from EP390, for the disks of its first BASIC.",
                       {{"model", value("z80netf")}, {"boot_rom", value("EP390")}}});
    presets.push_back({"z80neg-sone",
                       "Z80NEG with SONE",
                       "The graphics machine started from EP683, for SONE, which runs CP/M programs.",
                       {{"model", value("z80neg")}, {"graphics_boot_rom", value("EP683")}}});
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"z80ne",
                                "",
                                "Z80NE",
                                "Nuova Elettronica Z80NE",
                                "Vitrine contributors",
                                "Nuova Elettronica's Z80NE (Italy, 1979), the computer readers built from kits card by "
                                "card: a hex keypad and eight digits, cassette tapes, the LX388 video card and LX387 "
                                "keyboard, 16K BASIC, the LX390 floppy controller with NE-DOS and SONE, and the LX529 "
                                "graphics video card.",
                                "Nuova Elettronica",
                                1979};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"z80ne", "Zilog Z80, 1.92 MHz", "LED panel (8 seven-segment digits, hex keypad), no tube", "",
         "1K (32K modelled)", "cassette"},
        {"z80net", "Zilog Z80, 1.92 MHz", "Motorola MC6847, 32x16 text", "", "32K", "cassette"},
        {"z80netb", "Zilog Z80, 1.92 MHz", "Motorola MC6847, 32x16 text", "", "48K", "cassette"},
        {"z80netf", "Zilog Z80, 1.92 MHz", "Motorola MC6847, 32x16 text", "", "56K",
         "cassette, four 5.25\" floppy disks"},
        {"z80neg", "Zilog Z80, 1.92 MHz", "Synertek SY6545, 80 or 40 columns, 320x144 graphics", "beeper", "56K",
         "cassette, four 5.25\" floppy disks"},
    };
    return kParts;
  }

  [[nodiscard]] bool flat_screen(std::string_view model) const override { return model == "z80ne"; }

  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }

  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      const auto add = [&list](const RomFile& rom, bool required) {
        list.push_back({rom.id, rom.label, required, {{rom.sha1, rom.size, rom.label, S::Ideal}}});
      };
      add(kEp1390, true);
      add(kEp382, false);
      add(kEp390, false);
      add(kEp2390, false);
      add(kEp683, false);
      for (const RomFile& rom : kEp548) {
        add(rom, false);
      }
      add(kEp529, false);
      add(kEp530, false);
      // The patched version 2 of the character generators (the underscore and caret corrected).
      list[list.size() - 2].known_dumps.push_back(
          {"3ab3b899b4d434db3afff851da1da91d5b7f724b", 0x800, "EP529 version 2 (patched, LX529, 2K)", S::Acceptable});
      list[list.size() - 1].known_dumps.push_back(
          {"88ea422c356964c315d429e3901df813c1593d2a", 0x800, "EP530 version 2 (patched, LX529, 2K)", S::Acceptable});
      return list;
    }();
    return kFirmware;
  }

  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    auto bindings = Keyboard::bindings();
    constexpr std::array<const char*, 16> kDigits{"0", "1", "2", "3", "4", "5", "6", "7",
                                                  "8", "9", "A", "B", "C", "D", "E", "F"};
    constexpr std::array<const char*, 16> kKeypad{
        "Keypad 0", "Keypad 1", "Keypad 2", "Keypad 3", "Keypad 4", "Keypad 5",    "Keypad 6",     "Keypad 7",
        "Keypad 8", "Keypad 9", "Keypad /", "Keypad *", "Keypad -", "Keypad Plus", "Keypad Enter", "Keypad ."};
    for (std::size_t hex = 0; hex < kDigits.size(); ++hex) {
      bindings[std::string("Hex ") + kDigits[hex]] = kKeypad[hex];
    }
    bindings["Hex CTRL"] = "Right Alt";
    return bindings;
  }

  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Z80ne>(params);
  }
};

} // namespace

const emu::CoreFactory& z80ne_factory() {
  static const Z80neFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
