// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/board.h"

#include <algorithm>

#include "common/least.h"

namespace vitrine::cores::ibmpc {
namespace {

constexpr std::uint32_t kRomStart = 0xC0000;
constexpr std::uint32_t kMonochromeMemory = 0xB0000;
constexpr std::uint32_t kColorMemory = 0xB8000;
constexpr std::uint32_t kVideoEnd = 0xC0000;
constexpr std::uint32_t kPageBytes = 1U << Board::kPageBits;
constexpr std::uint8_t kOpenBus = 0xFF;

// The BIOS's key buffer pointers (0040:001A), which everything that asks it for a key reads.
constexpr std::uint32_t kKeyBufferPointers = 0x41A;

constexpr std::int64_t kColorLine = 912 * kDotTicks;
constexpr std::int64_t kMonochromeLine = 882 * kMonochromeDotTicks;

// The serial port's crystal, 1.8432 MHz, in lowest terms against the master clock.
constexpr std::int64_t kSerialNumerator = 8;
constexpr std::int64_t kSerialDenominator = 109'375;
static_assert(kTicksPerSecond / kSerialDenominator * kSerialNumerator == 1'843'200);

// The sound is made in thirds of the timer's period, which are the PCjr's sound chip's own clock. That chip takes a
// step every sixteen of them.
constexpr int kSoundHz = 3'579'545;
constexpr std::int64_t kSoundPerTimer = 3;
constexpr std::int64_t kSoundTicks = SoundCards::kSoundTicks;
static_assert(kSoundTicks == kTimerTicks / kSoundPerTimer);
constexpr std::int64_t kToneStep = 16 * kSoundTicks;
constexpr int kSpeakerLevel = 9000;
constexpr int kToneVolume = 75;
// The chip holds the processor for 32 of its clocks while it takes a byte (SN76496 data sheet, READY).
constexpr std::int64_t kToneWait = 32 * kSoundTicks;

// Interrupt requests.
enum Request {
  kTimer = 0,
  kKeyboard = 1,
  kClock = 2, // the Amstrads'
  kJrSerial = 3,
  kSerial = 4,
  kFixedDisk = 5,
  kVertical = 5, // the PCjr's and the Tandy's video
  kDiskette = 6,
  kPrinter = 7
};
// DMA channels.
enum Channel { kRefresh = 0, kBlasterChannel = 1, kDisketteChannel = 2, kFixedDiskChannel = 3 };

// The 8255's port B.
constexpr int kSpeakerGate = 0x01;
constexpr int kSpeakerData = 0x02;
constexpr int kMemorySwitches = 0x04; // the PC's port C: the low four of the second block of switches
constexpr int kCassetteMotorOff = 0x08;
constexpr int kHighSwitches = 0x08; // the XT's port C: the high four switches
constexpr int kKeyboardClock = 0x40;
constexpr int kKeyboardClear = 0x80; // on the PC, also puts the first switches on port A

// The PCjr's port B: what its sound output takes, of the timer, the cassette, the expansion slot and the sound chip.
constexpr int kJrSoundShift = 5;
constexpr int kJrTimerSound = 0;
constexpr int kJrToneSound = 3;
// Its A0h: counter 1 counts counter 0's periods instead of the clock.
constexpr int kJrChainCounters = 0x20;
// Its diskette register.
constexpr int kJrWatchdogEnable = 0x20;
constexpr int kJrWatchdogTrigger = 0x40;
constexpr std::int64_t kWatchdogTime = 3 * kTicksPerSecond;

// How much of a PCjr's or Tandy's memory its video can show.
constexpr std::uint32_t kSharedBytes = 0x20000;
constexpr std::uint32_t kConventionalEnd = 0xA0000;
constexpr std::uint32_t kAmstradRom = 0xFC000;
constexpr std::uint32_t kAmstradMirror = 0xF0000; // the PC1640's answers from here on
constexpr std::uint32_t kM24Rom = 0xF8000;
constexpr std::uint32_t kSovietRom = 0xF0000;
// The ES-1840's characters, at both halves of this.
constexpr std::uint32_t kCharacterMemory = 0xDC000;
constexpr std::uint32_t kCharacterMemoryEnd = 0xE0000;
// The register on the ES-1841's memory board: which of its four banks the last one changes places with, the way the
// BIOS puts a faulty one out of the way, and whether the board is read and written at all.
constexpr std::uint16_t kMemoryBoard = 0x2B0;
constexpr int kMemoryBanks = 0x03;
constexpr int kMemoryReads = 0x04;
constexpr int kMemoryWrites = 0x08;
constexpr std::uint32_t kMemoryBoardBytes = 0x80000;
constexpr int kMemoryBankShift = 17;
constexpr std::ptrdiff_t kAmstradRomBytes = 0x4000;
// What the PC1512's 8-bit bus adds to a cycle of the processor's, for memory and for ports, and to one for a word,
// which goes over it in two (the PC1512 Technical Reference Manual, 1.1).
constexpr int kNarrowMemoryWaits = 4;
constexpr int kNarrowMemoryWordWaits = 12;
constexpr int kNarrowPortWaits = 6;
constexpr int kNarrowPortWordWaits = 16;
// The M24's display has the whole of the bus. This is what brings TOPBENCH's figure for a display's memory to the one
// that its author measured on an AT&T 6300.
constexpr int kM24VideoWaits = 8;
constexpr std::uint32_t kM24VideoBytes = 0x8000;

// A DMA cycle, which is nearly always a refresh, holds READY low for six clocks of the controller from its S2: its S3
// and S4, and the adapters' own timing. The controller has the processor's clock at 4.77 MHz, which it keeps in a Tandy
// that runs at 7.16 (the 1000 SX's manual, "Timing generator"), and half of an 8086's at 8 MHz (the PC1512's manual).
constexpr int kDmaHold = 6;
constexpr int kSlowDmaHold = 2 * kDmaHold;
// The M24's is fitted to TOPBENCH's figures of an AT&T 6300 (docs/ibmpc.md, section 10), and unexplained.
constexpr int kM24DmaHold = 18;
constexpr int kCycleClocks = 4;
constexpr std::size_t kNowhere = ~std::size_t{0};

// The Tandy's 62h: the fast clock.
constexpr int kTandyFast = 0x08;

// The later Tandys, from the 1000 SL's and TL's Technical Reference Manuals. Which of the board's own parts answer
// (65h):
constexpr int kPlanarVideo = 0x04;
constexpr int kPlanarDiskette = 0x08;
constexpr int kPlanarSerial = 0x10;
constexpr int kPlanarPrinter = 0x02;
// The system control ports.
constexpr int kControlPorts = 0xFFE8;
enum ControlPort { kVideoMemory = 0, kWaitStates = 1, kRomPage = 2, kSoundEnable = 3 };
constexpr int kVideoBank = 0x1E;
constexpr int kNotInverted = 0x10; // the TL reads this back as it was written, the SL inverted
constexpr int kKeyboardWaiting = 0x20;
constexpr int kEnhancedKeyboard = 0x80;
constexpr int kSoundChipOn = 0x04;
constexpr std::uint32_t kPagedRom = 0xE0000;
constexpr std::uint32_t kPagedRomEnd = 0xF0000;
constexpr std::uint32_t kWideWindow = 0xA0000; // of the video's mode of 64 KB
constexpr int kConverterChannel = 1;
// Of the second word in the EEPROM.
constexpr std::uint16_t kStartFromRom = 0x10;

// The printer port.
constexpr std::uint8_t kPrinterReady = 0xDF;
constexpr int kStrobe = 0x01;
constexpr int kPrinterInterrupt = 0x10;
constexpr std::int64_t kAcknowledgeTime = 10 * kMicrosecond;
constexpr std::size_t kMostPrinted = 8192;

// The drives each hard disk adapter's ROM knows, in the order its switches number them: the Western Digital's table is
// at 38h, IBM's at 3E7h (1982) and 3FFh (1985). IBM's ROMs take the first drive's from bits 2 and 3 of the switches,
// the Western Digital's from bits 0 and 1.
struct DriveShape {
  int cylinders;
  int heads;
};
using KnownDrives = std::array<DriveShape, 4>;
constexpr KnownDrives kWesternDigitalDrives{{{612, 4}, {615, 6}, {977, 5}, {615, 4}}};
constexpr KnownDrives kIbm1982Drives{{{306, 2}, {375, 8}, {306, 6}, {306, 4}}};
constexpr KnownDrives kIbm1985Drives{{{306, 4}, {612, 4}, {615, 4}, {306, 8}}};

constexpr KnownDrives kEsDrives{{{205, 6}, {615, 4}, {612, 4}, {306, 4}}};
constexpr KnownDrives kIskra1030Drives{{{306, 4}, {820, 6}, {615, 6}, {615, 4}}};
constexpr KnownDrives kIskra1031Drives{{{306, 4}, {820, 6}, {615, 4}, {615, 4}}};

const KnownDrives& known_drives(FixedDiskAdapter adapter, Model model) {
  switch (adapter) {
  case FixedDiskAdapter::kIbm1982:
    return kIbm1982Drives;
  case FixedDiskAdapter::kIbm1985:
    return kIbm1985Drives;
  case FixedDiskAdapter::kInBios:
    return is_es(model) ? kEsDrives : model == Model::kIskra1030 ? kIskra1030Drives : kIskra1031Drives;
  default:
    return kWesternDigitalDrives;
  }
}

// The switches for a disk: its own type, or the largest that fits on it with its number of heads (the last if none).
std::uint8_t drive_switches(FixedDiskAdapter adapter, Model model, devices::DiskShape shape) {
  const KnownDrives& drives = known_drives(adapter, model);
  std::size_t best = drives.size() - 1;
  int most = 0;
  for (std::size_t i = 0; i < drives.size(); ++i) {
    const DriveShape& known = drives[i];
    if (known.heads == shape.heads && known.cylinders <= shape.cylinders && known.cylinders > most) {
      best = i;
      most = known.cylinders;
    }
  }
  const std::size_t others = adapter == FixedDiskAdapter::kWesternDigital ? 0xFC : 0xF3; // left open
  return static_cast<std::uint8_t>(others | best << (adapter == FixedDiskAdapter::kWesternDigital ? 0 : 2));
}

} // namespace

namespace {

KeyboardKind keyboard_kind(Model model) {
  return model == Model::kPcjr   ? KeyboardKind::kJr62
         : is_later_tandy(model) ? KeyboardKind::kEnhanced101
         : is_tandy(model)       ? KeyboardKind::kTandy90
         : is_amstrad(model)     ? KeyboardKind::kAmstrad85
         : model == Model::kM24  ? KeyboardKind::kM24
         : is_es(model)          ? KeyboardKind::kEs92
         : is_soviet(model)      ? KeyboardKind::kIskra
                                 : KeyboardKind::kPc83;
}

Disks::Config disks_config(const BoardConfig& config, emu::ControllerDefinition& controller) {
  Disks::Config result;
  result.drives = config.drives;
  result.hard_disks = config.fixed_disk != FixedDiskAdapter::kNone ? 1 : 0;
  result.pcjr = config.model == Model::kPcjr;
  result.change_line = config.model == Model::kTandy1000Tl || config.model == Model::kTandy1000Sl2;
  result.cassette = config.model == Model::kPc5150 || result.pcjr ? &controller : nullptr;
  return result;
}

} // namespace

Board::Board(const BoardConfig& config, RomSet roms, emu::ControllerDefinition& controller)
    : config_(config), ram_(config.ram_bytes), rom_(kAddressSpace - kRomStart, kOpenBus),
      keyboard_(controller, keyboard_kind(config.model), config.digital_joystick),
      game_port_(controller, config.joysticks), disks_(disks_config(config, controller)), cards_(config.sound, synth_) {
  if (config.mouse) {
    mouse_.emplace(controller);
  }
  if (config.fixed_disk != FixedDiskAdapter::kNone) {
    fixed_disk_.emplace();
  }
  if (config.coprocessor) {
    x87_.emplace(is_tandy_286(config.model) ? devices::X87Model::k80287 : devices::X87Model::k8087);
  }
  if (pcjr() || tandy()) {
    const std::size_t shown = std::min<std::size_t>(kSharedBytes, ram_.size());
    video_base_ = pcjr() ? 0 : ram_.size() - shown;
    jr_.emplace(pcjr()                                ? JrVideo::Kind::kPcjr
                : later_tandy()                       ? JrVideo::Kind::kTandyE
                : config.model == Model::kTandy1000Tx ? JrVideo::Kind::kTandyX
                                                      : JrVideo::Kind::kTandy,
                config.cga_output, roms.characters, std::span<const std::uint8_t>(ram_).subspan(video_base_, shown));
    tone_.emplace();
    if (tandy()) {
      tone_->set_variant(0x22, 16, true); // NCR's 8496
    }
    if (later_tandy()) {
      converter_.emplace();
      system_roms_ = std::move(roms.paged);
    }
  } else if (is_amstrad(config.model)) {
    if (config.model == Model::kPc1640) {
      iga_.emplace(config.iga_monitor, config.iga_emulating, roms.characters);
    } else {
      amstrad_video_.emplace(roms.characters);
    }
    amstrad_system_.emplace(controller, config.clock_year);
  } else if (config.model == Model::kM24) {
    timer_period_ = kM24TimerTicks;
    m24_video_.emplace(roms.characters);
    M24System::Config system;
    system.ram_bytes = config.ram_bytes;
    system.coprocessor = config.coprocessor;
    system.large_drives = config.drives[0] == Disks::DriveType::k720K;
    system.drives = config.drives[1] == Disks::DriveType::kNone ? 1 : 2;
    system.year = config.clock_year;
    m24_.emplace(controller, system, roms.controllers);
  } else if (config.monochrome) {
    monochrome_.emplace(config.hercules, roms.characters, is_es(config.model) && !config.hercules);
  } else {
    Cga::Variant variant;
    variant.character_memory = is_es(config.model);
    color_.emplace(config.cga_output, roms.characters, variant);
  }
  if (config.model == Model::kTandy1000Hx || later_tandy()) {
    eeprom_.emplace();
    eeprom_->set_words(factory_settings());
  }
  printed_.reserve(kMostPrinted);
  synth_.set_rates(kSoundHz, emu::kAudioSampleRate);
  for (const RomImage& image : roms.images) {
    std::copy(image.bytes.begin(), image.bytes.end(),
              rom_.begin() + static_cast<std::ptrdiff_t>(image.address - kRomStart));
  }
  if (iga_) {
    // The BIOS answers four times in the last 64 KB.
    const auto last = rom_.end() - kAmstradRomBytes;
    for (int copy = 2; copy <= 4; ++copy) {
      std::copy(last, rom_.end(), rom_.end() - copy * kAmstradRomBytes);
    }
  }
  if (pcjr()) {
    system_roms_ = rom_;
  }
  map_memory();
  reset(0);
}

const std::uint8_t* Board::paged_rom(std::uint32_t address) const {
  constexpr std::size_t kPageMask = 7;
  const std::size_t page = system_controls_[kRomPage] & kPageMask;
  return &system_roms_[page << 16 | (address & 0xFFFF)];
}

void Board::map_memory() {
  map_changed_ = true;
  read_pages_.fill(nullptr);
  write_pages_.fill(nullptr);
  for (std::size_t page = 0; page < kPages; ++page) {
    const auto address = static_cast<std::uint32_t>(page) << kPageBits;
    // The slots of a 16-bit machine are 8 bits wide.
    const std::uint32_t own_rom = iga_                       ? kAmstradMirror
                                  : m24_                     ? kM24Rom
                                  : is_soviet(config_.model) ? kSovietRom
                                                             : kAmstradRom;
    const bool in_slots = has_narrow_slots(config_.model) && address >= kConventionalEnd && address < own_rom;
    // What an SL's slots add is programmed.
    const bool programmed = config_.model == Model::kTandy1000Sl2;
    if (address >= kRomStart) {
      if (has_characters_at(address)) {
        shared_pages_[page] = true;
        continue;
      }
      const bool paged = later_tandy() && address >= kPagedRom && address < kPagedRomEnd;
      read_pages_[page] = paged ? paged_rom(address) : &rom_[address - kRomStart];
      shared_pages_[page] = in_slots || (programmed && address < kPagedRom);
      continue;
    }
    shared_pages_[page] = address >= kMonochromeMemory || in_slots || (later_tandy() && address >= kWideWindow);
    const bool ram = address < (later_tandy() ? kWideWindow : kMonochromeMemory);
    const std::size_t place = ram ? ram_place(address) : kNowhere;
    if (place == kNowhere) {
      continue;
    }
    // The first page holds the BIOS's data, whose reads are watched, and the display has to have caught up before what
    // it shows is written.
    read_pages_[page] = page == 0 ? nullptr : &ram_[place];
    const bool shown = jr_ && place >= video_base_ && place < video_base_ + kSharedBytes;
    write_pages_[page] = shown ? nullptr : &ram_[place];
    shared_pages_[page] = shown;
    if (has_memory_register()) {
      read_pages_[page] =
          (memory_board_ & kMemoryReads) != 0 || address >= kMemoryBoardBytes ? read_pages_[page] : nullptr;
      write_pages_[page] =
          (memory_board_ & kMemoryWrites) != 0 || address >= kMemoryBoardBytes ? &ram_[place] : nullptr;
    }
  }
}

void Board::map_cartridges() {
  if (!pcjr()) {
    return;
  }
  rom_ = system_roms_;
  for (std::size_t slot = 0; slot < Disks::kCartridges; ++slot) {
    if (const devices::JrCartridge* cartridge = disks_.cartridge(slot); cartridge != nullptr) {
      std::copy(cartridge->bytes.begin(), cartridge->bytes.end(),
                rom_.begin() + static_cast<std::ptrdiff_t>(cartridge->address - kRomStart));
    }
  }
}

std::size_t Board::ram_place(std::uint32_t address) const {
  if (pcjr() && ram_.size() < kSharedBytes && address < kSharedBytes) {
    return address & (ram_.size() - 1); // 64 KB answer twice
  }
  if (tandy()) {
    // A0h says at which 128 KB the video's memory is. The HX's system board has 128 KB more that stay just beneath it.
    // What is fitted besides is always at the bottom, which is how the BIOS finds out how much there is.
    const std::size_t bank = static_cast<std::size_t>(tandy_control_ >> 1 & 7) * kSharedBytes;
    const std::size_t beneath = config_.model == Model::kTandy1000Hx ? kSharedBytes : 0;
    if (address + beneath >= bank && address < bank + kSharedBytes) {
      return video_base_ + address - bank;
    }
    return address < video_base_ - beneath ? address : kNowhere;
  }
  if (is_es(config_.model) && address < kMemoryBoardBytes) {
    const std::uint32_t place = address ^ static_cast<std::uint32_t>(memory_board_ & kMemoryBanks) << kMemoryBankShift;
    return place < ram_.size() ? place : kNowhere;
  }
  return address < ram_.size() ? address : kNowhere;
}

bool Board::has_characters_at(std::uint32_t address) const {
  return monochrome_ && monochrome_->has_character_memory() && address >= kCharacterMemory &&
         address < kCharacterMemoryEnd;
}

// On the PCjr and the Tandy, whose display is in their memory: there itself, or through the window at B8000h, which
// A0h's lowest bit takes off the Tandy's bus for a video card.
std::size_t Board::shared_place(std::uint32_t address) const {
  if (later_tandy() && address >= kWideWindow && address < kMonochromeMemory) {
    const bool open = jr_->wide_window() && (tandy_control_ & 1) == 0;
    return open ? video_base_ + jr_->wide_window_address(address) : kNowhere;
  }
  if (address < kMonochromeMemory) {
    return ram_place(address);
  }
  const bool window = address >= kColorMemory && address < kVideoEnd && !(tandy() && (tandy_control_ & 1) != 0);
  return window ? video_base_ + jr_->window_address(address) : kNowhere;
}

void Board::set_display(Mda::Phosphor phosphor, bool text_color) {
  if (color_) {
    color_->set_text_burst(text_color);
  } else if (monochrome_) {
    monochrome_->set_phosphor(phosphor);
  } else if (iga_) {
    iga_->set_phosphor(phosphor);
  }
}

void Board::clear_memory() {
  std::ranges::fill(ram_, std::uint8_t{0});
  if (iga_) {
    iga_->clear_memory();
  } else if (!jr_) {
    std::ranges::fill(video_memory(), std::uint8_t{0});
  }
}

void Board::reset(std::int64_t time) {
  now_ = time;
  timer_event_ = time;
  timer_output_event_ = kNever;
  refresh_clock_ = false;
  video_event_ = time;
  coprocessor_event_ = kNever;
  printer_event_ = kNever;
  keyboard_ready_event_ = kNever;
  watchdog_event_ = kNever;
  watchdog_expired_ = false;
  keyboard_latch_ = false;
  jr_diskette_ = 0;
  jr_keyboard_.reset();
  tandy_control_ = static_cast<std::uint8_t>(video_base_ / kSharedBytes << 1);
  planar_control_ = 0xFF;
  system_controls_ = {tandy_control_, 0x80, 0, 0x06};
  processor_control_ = {};
  coprocessor_failed_ = false;
  if (is_es(config_.model)) {
    memory_board_ = kMemoryReads | kMemoryWrites;
    map_memory();
  }
  processor_ticks_ = is_fast_8086(config_.model) ? kProcessor8 : kProcessor477;
  update_waits();
  if (tandy()) {
    const bool fast = config_.model != Model::kTandy1000Sl2;
    tandy_port_c_ = fast ? kTandyFast : 0;
    set_tandy_speed(fast);
  }
  reset_requested_ = false;
  sound_start_ = time - timer_period_; // the timer's first period from here ends at once
  tone_event_ = std::max(tone_event_, time);
  if (tone_) {
    tone_->reset(false);
  }
  if (converter_) {
    run_converter();
    converter_->reset();
  }
  coprocessor_busy_ = false;
  pages_.fill(0);
  nmi_mask_ = 0;
  port_b_ = 0;
  scan_code_ = 0;
  keyboard_taken_ = true;
  printer_data_ = 0;
  printer_control_ = 0;
  printer_request_ = false;
  cards_.reset();
  cards_.begin_frame(sound_start_);
  dma_.reset();
  for (int channel = 0; channel < 4; ++channel) {
    dma_.set_dreq(channel, false);
  }
  dma_.set_hlda(false);
  timer_.reset();
  timer_.gate(0, true);
  timer_.gate(1, true);
  timer_.gate(2, false);
  pic_.reset();
  for (int line = 0; line < 8; ++line) {
    pic_.set_request(line, false);
  }
  ppi_.reset();
  serial_.reset();
  serial_clocks_ = time * kSerialNumerator / kSerialDenominator;
  if (mouse_) {
    mouse_->set_power(false, time);
  }
  if (x87_) {
    x87_->initialize();
  }
  if (jr_) {
    jr_->reset();
    map_cartridges();
    map_memory();
  } else if (amstrad_video_) {
    amstrad_video_->reset();
    amstrad_system_->reset();
  } else if (iga_) {
    iga_->reset(time);
    amstrad_system_->reset();
    option_ = true;
  } else if (m24_) {
    m24_video_->reset();
    m24_->reset(time);
  } else if (color_) {
    color_->reset();
  } else {
    monochrome_->reset();
  }
  keyboard_.reset(time);
  keyboard_.set_ready(true, time);
  disks_.reset(time);
  if (fixed_disk_) {
    fixed_disk_->reset();
  }
  attach_fixed_disks();
  update_speaker();
  update_serial_lines();
  schedule();
}

void Board::update_input(const emu::InputFrame& input) {
  keyboard_.update(input);
  game_port_.update(input);
  if (Cassette* cassette = disks_.cassette(); cassette != nullptr) {
    cassette->update(input);
  }
  if (mouse_) {
    mouse_->update(input);
  }
  if (amstrad_system_) {
    amstrad_system_->update(input);
  }
  if (m24_) {
    m24_->update(input, keyboard_.held());
  }
  schedule();
}

// ---- time ----

void Board::schedule() {
  next_event_ = least(timer_event_, timer_output_event_, video_event_, disks_.next_event(), keyboard_.next_event(),
                      serial_event_, coprocessor_event_, printer_event_, keyboard_ready_event_, watchdog_event_);
  if (fixed_disk_ && fixed_disk_->next_event() != devices::XtFixedDisk::kNever) {
    next_event_ = std::min(next_event_, fixed_disk_->next_event() * kMicrosecond);
  }
  if (mouse_) {
    next_event_ = std::min(next_event_, mouse_->next_event());
  }
  if (amstrad_system_) {
    next_event_ = std::min(next_event_, amstrad_system_->next_event());
  }
  if (m24_) {
    next_event_ = std::min(next_event_, m24_->next_event());
  }
  if (converter_ && converter_->next_event() != devices::PssjDac::kNever) {
    next_event_ = std::min(next_event_, converter_->next_event() * kSoundTicks);
  }
  next_event_ = std::min(next_event_, cards_.next_event());
}

void Board::run_events(std::int64_t time) {
  now_ = time;
  // Nearly every event is the timer's alone.
  if (timer_event_ <= time) {
    run_timer();
  }
  if (timer_output_event_ <= time) {
    pass_timer_outputs();
  }
  if (video_event_ <= time) {
    run_video();
  }
  if (disks_.next_event() <= time) {
    run_disks();
  }
  if (keyboard_.next_event() <= time) {
    run_keyboard();
  }
  if (keyboard_ready_event_ <= time) {
    keyboard_ready_event_ = kNever;
    keyboard_.set_ready(true, now_);
  }
  if (watchdog_event_ <= time) {
    watchdog_event_ = kNever;
    watchdog_expired_ = true;
    pic_.set_request(kDiskette, true);
  }
  if (serial_event_ <= time || (mouse_ && mouse_->next_event() <= time)) {
    run_serial();
  }
  if (coprocessor_event_ <= time) {
    coprocessor_event_ = kNever;
    coprocessor_busy_ = false;
  }
  if (printer_event_ <= time) {
    printer_event_ = kNever;
    printer_request_ = false;
    update_shared_requests();
  }
  if (cards_.next_event() <= time) {
    run_sound_cards();
  }
  if (converter_ && converter_->next_event() <= time / kSoundTicks) {
    run_converter();
  }
  if (fixed_disk_) {
    run_fixed_disk();
  }
  if (amstrad_system_) {
    run_amstrad_clock();
  }
  if (m24_ && m24_->next_event() <= time) {
    run_m24();
  }
  schedule();
}

void Board::run_timer() {
  while (timer_event_ <= now_) {
    timer_event_ += timer_period_;
    const bool interrupts = timer_.output(0);
    const bool refreshes = timer_.output(1);
    (void)timer_.clock(0);
    if ((nmi_mask_ & kJrChainCounters) == 0 || !pcjr() || (interrupts && !timer_.output(0))) {
      (void)timer_.clock(1);
    }
    (void)timer_.clock(2);
    if (timer_.output(0) != interrupts || timer_.output(1) != refreshes) {
      timer_output_event_ = now_ + kTimerOutputDelay;
    }
    update_speaker();
    if (Cassette* cassette = disks_.cassette(); cassette != nullptr && cassette->motor()) {
      cassette->output(timer_.output(2), now_);
    }
  }
}

// Counter 0 asks for the timer interrupt; counter 1 clocks the flip-flop that asks for a refresh.
void Board::pass_timer_outputs() {
  timer_output_event_ = kNever;
  pic_.set_request(kTimer, timer_.output(0));
  if (timer_.output(1) && !refresh_clock_ && !pcjr()) {
    dma_.set_dreq(kRefresh, true);
  }
  refresh_clock_ = timer_.output(1);
}

void Board::update_speaker() {
  const bool heard = !pcjr() || (port_b_ >> kJrSoundShift & 3) == kJrTimerSound;
  const bool level = heard && timer_.output(2) && (port_b_ & kSpeakerData) != 0;
  if (level != speaker_) {
    speaker_ = level;
    const int step = level ? kSpeakerLevel : -kSpeakerLevel;
    // It changes when the timer does.
    const std::int64_t at = (timer_event_ - timer_period_ - sound_start_) / kSoundTicks;
    synth_.add_delta(static_cast<std::uint32_t>(std::max<std::int64_t>(at, 0)), step, step);
  }
}

void Board::run_tone(std::int64_t time) {
  while (tone_event_ + kToneStep <= time) {
    tone_event_ += kToneStep;
    const std::int64_t at = std::max<std::int64_t>(0, (tone_event_ - sound_start_) / kSoundTicks);
    tone_->tick(false, 0, synth_, static_cast<std::uint32_t>(at));
  }
}

void Board::run_video() {
  if (jr_) {
    jr_->run_to(now_);
    pic_.set_request(kVertical, jr_->vsync());
    video_event_ = std::max(jr_->next_line(), now_ + 1);
  } else if (amstrad_video_) {
    amstrad_video_->run_to(now_);
    video_event_ = now_ + kColorLine;
  } else if (iga_) {
    iga_->run_to(now_);
    video_event_ = iga_->next_event();
    update_shared_requests();
  } else if (m24_video_) {
    m24_video_->run_to(now_);
    video_event_ = now_ + M24Video::line_ticks();
  } else if (color_) {
    color_->run_to(now_);
    video_event_ = now_ + kColorLine;
  } else {
    monochrome_->run_to(now_);
    video_event_ = now_ + kMonochromeLine;
  }
}

void Board::run_disks() {
  disks_.run_to(now_);
  dma_.set_dreq(kDisketteChannel, disks_.data_request());
  pic_.set_request(kDiskette, pcjr() ? watchdog_expired_ : disks_.interrupt());
  if (disks_.take_hard_disk_change()) {
    attach_fixed_disks();
  }
}

void Board::attach_fixed_disks() {
  if (fixed_disk_) {
    devices::DiskImage* disk = disks_.hard_disk(0);
    fixed_disk_->attach(0, disk);
    if (disk != nullptr) {
      fixed_disk_->set_switches(drive_switches(config_.fixed_disk, config_.model, disk->shape()));
    }
    fixed_disk_->attach(1, nullptr);
  }
}

void Board::run_fixed_disk() {
  fixed_disk_->run_to(now_ / kMicrosecond);
  update_fixed_disk_lines();
}

void Board::update_fixed_disk_lines() {
  dma_.set_dreq(kFixedDiskChannel, fixed_disk_->data_request());
  update_shared_requests();
  disks_.set_hard_disk_activity(fixed_disk_->busy(), fixed_disk_->steps_taken());
}

// The Sound Blaster can be on a line that the printer port or the hard disk has too.
void Board::update_shared_requests() {
  const int line = cards_.interrupt() ? cards_.interrupt_line() : -1;
  pic_.set_request(kPrinter, printer_request_ || line == kPrinter || (converter_ && converter_->interrupt()));
  if (!jr_) {
    pic_.set_request(kFixedDisk, (fixed_disk_ && fixed_disk_->interrupt()) || line == kFixedDisk);
  }
  if (cards_.has_midi() || amstrad_system_) {
    pic_.set_request(kClock, cards_.midi_interrupt() || (amstrad_system_ && amstrad_system_->clock_interrupt()) ||
                                 (iga_ && iga_->interrupt()));
  }
}

void Board::run_sound_cards() {
  cards_.run_to(now_);
  if (const devices::SoundBlaster* blaster = cards_.blaster(); blaster != nullptr) {
    dma_.set_dreq(kBlasterChannel, blaster->byte_request() || (converter_ && converter_->data_request()));
  }
  update_shared_requests();
}

// The later Tandys' own, which has the DMA channel that a Sound Blaster would.
void Board::run_converter() {
  converter_->run_to(now_ / kSoundTicks, synth_, sound_start_ / kSoundTicks);
  const devices::SoundBlaster* blaster = cards_.blaster();
  dma_.set_dreq(kConverterChannel, converter_->data_request() || (blaster != nullptr && blaster->byte_request()));
  update_shared_requests();
}

void Board::run_keyboard() {
  if (const int code = keyboard_.receive(now_); code >= 0) {
    if (pcjr()) {
      jr_keyboard_.send(static_cast<std::uint8_t>(code), now_);
      keyboard_latch_ = true;
      keyboard_ready_event_ = now_ + JrKeyboardLine::kCodeTime;
      return;
    }
    scan_code_ = static_cast<std::uint8_t>(code);
    keyboard_taken_ = false;
    pic_.set_request(kKeyboard, true);
  }
}

void Board::run_serial() {
  const std::int64_t clocks = now_ * kSerialNumerator / kSerialDenominator;
  if (clocks > serial_clocks_) {
    serial_.clock(clocks - serial_clocks_);
    serial_clocks_ = clocks;
  }
  std::uint8_t sent = 0;
  while (serial_.take_sent(sent)) {
    // Nothing listens: the mouse has no receiver.
  }
  if (mouse_ && mouse_->next_event() <= now_) {
    if (const int value = mouse_->send(now_); value >= 0) {
      const bool matched = serial_.divisor() == SerialMouse::kDivisor;
      serial_.receive(static_cast<std::uint8_t>(value), matched ? std::uint8_t{0} : devices::Ins8250::kFramingError);
    }
  }
  update_serial_lines();
}

void Board::update_serial_lines() {
  // The PCjr's port has its interrupt always connected.
  pic_.set_request(pcjr() ? kJrSerial : kSerial, serial_.interrupt() && (pcjr() || serial_.out2()));
  if (mouse_) {
    mouse_->set_power(serial_.request_to_send() && serial_.data_terminal_ready(), now_);
  }
  const std::int64_t clocks = serial_.next_event();
  constexpr std::int64_t kFar = kNever / kSerialDenominator / 2;
  serial_event_ = clocks >= kFar ? kNever : (serial_clocks_ + clocks) * kSerialDenominator / kSerialNumerator + 1;
}

// ---- the coprocessor ----

void Board::escape(std::uint8_t opcode, std::uint8_t modrm, std::uint32_t address, std::uint32_t instruction,
                   std::int64_t time) {
  if (!x87_) {
    return;
  }
  x87_->execute_on_bus(
      opcode, modrm, address, instruction, [&](std::uint32_t at) { return peek(at); },
      [&](std::uint32_t at, std::uint8_t value) { write_memory(at, value, time); });
  coprocessor_busy_ = true;
  coprocessor_event_ = time + x87_->clocks() * processor_ticks_;
  schedule();
}

// ---- memory ----

std::uint8_t Board::read_memory(std::uint32_t address, std::int64_t time) {
  if (address - kKeyBufferPointers < 4) {
    polled_ = true;
  }
  if (address < kMemoryBoardBytes && (memory_board_ & kMemoryReads) == 0) {
    return kOpenBus;
  }
  if (color_ && address >= kColorMemory && address < kVideoEnd) {
    return color_->read_memory(address, time);
  }
  if (iga_ && address >= kConventionalEnd && address < kVideoEnd) {
    return iga_->read_memory(address, time);
  }
  return peek(address);
}

void Board::write_memory(std::uint32_t address, std::uint8_t value, std::int64_t time) {
  if (jr_) {
    const std::size_t place = shared_place(address);
    if (place != kNowhere) {
      jr_->run_to(time);
      ram_[place] = value;
    }
  } else if (address < ram_.size()) {
    const std::size_t place = ram_place(address);
    if (place != kNowhere && (address >= kMemoryBoardBytes || (memory_board_ & kMemoryWrites) != 0)) {
      ram_[place] = value;
    }
  } else if (has_characters_at(address)) {
    monochrome_->write_character(address, value, time);
  } else if (amstrad_video_) {
    if (address >= kColorMemory && address < kColorMemory + AmstradVideo::kWindowBytes) {
      amstrad_video_->run_to(time);
      amstrad_video_->write_memory(address, value);
    }
  } else if (iga_) {
    if (address >= kConventionalEnd && address < kVideoEnd) {
      iga_->write_memory(address, value, time);
    }
  } else if (m24_video_) {
    if (address >= kColorMemory && address < kVideoEnd) {
      m24_video_->run_to(time);
      m24_video_->write_memory(address, value);
    }
  } else if (address >= kColorMemory && address < kVideoEnd && color_) {
    color_->write_memory(address, value, time);
  } else if (address >= kMonochromeMemory && address < kVideoEnd && monochrome_ && monochrome_->answers(address)) {
    monochrome_->write_memory(address, value, time);
  }
}

std::uint8_t Board::peek(std::uint32_t address) const {
  address &= kAddressSpace - 1;
  if (address >= kRomStart) {
    if (has_characters_at(address)) {
      return monochrome_->read_character(address);
    }
    if (later_tandy() && address >= kPagedRom && address < kPagedRomEnd) {
      return *paged_rom(address);
    }
    return rom_[address - kRomStart];
  }
  if (jr_) {
    const std::size_t place = shared_place(address);
    return place != kNowhere ? ram_[place] : kOpenBus;
  }
  if (address < ram_.size()) {
    const std::size_t place = ram_place(address);
    return place != kNowhere ? ram_[place] : kOpenBus;
  }
  if (amstrad_video_) {
    const bool window = address >= kColorMemory && address < kColorMemory + AmstradVideo::kWindowBytes;
    return window ? amstrad_video_->read_memory(address) : kOpenBus;
  }
  if (iga_) {
    return address >= kConventionalEnd ? iga_->peek_memory(address) : kOpenBus;
  }
  if (m24_video_) {
    return address >= kColorMemory ? m24_video_->read_memory(address) : kOpenBus;
  }
  if (color_) {
    return address >= kColorMemory ? color_->peek_memory(address) : kOpenBus;
  }
  return address >= kMonochromeMemory && monochrome_->answers(address) ? monochrome_->read_memory(address) : kOpenBus;
}

void Board::poke(std::uint32_t address, std::uint8_t value) {
  write_memory(address & (kAddressSpace - 1), value, now_);
}

// What the display adds to a cycle for one byte.
std::int64_t Board::display_wait(std::uint32_t address, std::int64_t cycle_start) const {
  if (color_) {
    return address < kColorMemory || address >= kVideoEnd ? 0 : Cga::wait_dots(cycle_start) * kDotTicks;
  }
  const bool answers = address < kVideoEnd ? monochrome_->answers(address) : has_characters_at(address);
  return answers ? Mda::wait_ticks(cycle_start) : 0;
}

int Board::shared_wait(std::uint32_t address, std::int64_t cycle_start, bool word) const {
  if (is_soviet(config_.model)) {
    // A word goes over the slots' bus in two cycles.
    const auto clocks = [&](std::int64_t start) {
      return static_cast<int>((display_wait(address, start) + processor_ticks_ - 1) / processor_ticks_);
    };
    const int first = clocks(cycle_start);
    if (!word) {
      return first;
    }
    const std::int64_t second_start = cycle_start + (first + kCycleClocks) * processor_ticks_;
    return first + kCycleClocks + clocks(second_start);
  }
  if (is_fast_8086(config_.model)) {
    if (m24_video_ && address >= kColorMemory && address < kColorMemory + kM24VideoBytes) {
      return kM24VideoWaits;
    }
    if (!amstrad_video_ || address < kColorMemory || address >= kColorMemory + AmstradVideo::kWindowBytes) {
      return word ? kNarrowMemoryWordWaits : kNarrowMemoryWaits;
    }
    const int first = amstrad_video_->wait(cycle_start, processor_ticks_);
    if (!word) {
      return first;
    }
    const std::int64_t second_start = cycle_start + (first + kCycleClocks) * processor_ticks_;
    return first + kCycleClocks + amstrad_video_->wait(second_start, processor_ticks_);
  }
  if (config_.model == Model::kTandy1000Sl2 && address >= kRomStart) {
    const int programmed = system_controls_[kWaitStates] >> 1 & 3;
    return word ? 2 * programmed + kCycleClocks : programmed;
  }
  std::int64_t ticks = 0;
  if (config_.model == Model::kTandy1000Sx || config_.model == Model::kTandy1000Hx) {
    // One turn in 8 dots, which the HX's manual bears out: its video chip's VIDWAIT is low for 35 to 600 ns. It comes
    // up to 150 ns after the memory command, which is given a clock into the cycle, and has to be over by the end of
    // the second.
    constexpr int kTurnDots = 8;
    constexpr std::int64_t kRequested = 2 * kDotTicks;
    constexpr std::int64_t kReleased = kDotTicks / 2; // after the turn, and as long before the processor looks
    const std::int64_t seen = cycle_start + processor_ticks_ + kRequested;
    const std::int64_t turn = (seen + kTurnDots * kDotTicks - 1) / (kTurnDots * kDotTicks) * (kTurnDots * kDotTicks);
    ticks = std::max<std::int64_t>(0, turn + 2 * kReleased - (cycle_start + 2 * processor_ticks_));
  } else if (jr_) {
    // The display takes most of the memory's time: the processor has one access in 16 dots on the PCjr, whose memory is
    // half as wide, and one in 8 on the SL/2. The request is seen 6 dots into the cycle, and the byte is there 5 after
    // its turn begins, by when an undisturbed cycle has 6 to go.
    // A TX or TL has as few turns as a PCjr, going by TOPBENCH's figures of real ones.
    const std::int64_t period = pcjr() || is_tandy_286(config_.model) ? 16 : 8;
    const std::int64_t seen = cycle_start / kDotTicks + 6;
    const std::int64_t turn = (period - seen % period) % period;
    ticks = std::max<std::int64_t>(0, turn + 5 - 6) * kDotTicks;
  } else if (color_) {
    ticks = display_wait(address, cycle_start);
  } else {
    ticks = display_wait(address, cycle_start);
  }
  return static_cast<int>((ticks + processor_ticks_ - 1) / processor_ticks_);
}

int Board::port_wait(std::uint32_t port, bool write, bool word) const {
  if (is_fast_8086(config_.model)) {
    return word ? kNarrowPortWordWaits : kNarrowPortWaits;
  }
  if (is_soviet(config_.model)) {
    return word ? kCycleClocks + 2 : 1;
  }
  // The system board adds one, and the Tandy another at its higher speed to keep the slots' timing.
  int own = processor_ticks_ < kProcessor477 ? 2 : 1;
  if (config_.model == Model::kTandy1000Sl2) {
    const int programmed = system_controls_[kWaitStates] >> 3 & 3;
    own = word ? 2 * programmed + kCycleClocks : programmed;
  }
  if (tone_ && write && (port & (later_tandy() ? 0x3FC : 0x3F8)) == 0xC0) {
    return own + static_cast<int>(kToneWait / processor_ticks_);
  }
  return own;
}

// ---- DMA ----

void Board::after_dma_clock() {
  if (dma_.dack() == kRefresh) {
    dma_.set_dreq(kRefresh, false);
  }
}

std::uint8_t Board::dma_memory_read(int channel, std::uint16_t address) {
  return channel == kRefresh ? kOpenBus : peek(dma_address(channel, address));
}

void Board::dma_memory_write(int channel, std::uint16_t address, std::uint8_t value) {
  write_memory(dma_address(channel, address), value, now_);
}

std::uint8_t Board::dma_device_read(int channel) {
  std::uint8_t value = kOpenBus;
  if (channel == kDisketteChannel) {
    value = disks_.dma_read();
    dma_.set_dreq(kDisketteChannel, disks_.data_request());
  } else if (channel == kConverterChannel && converter_ && converter_->data_request()) {
    value = converter_->dma_read();
    run_converter();
  } else if (channel == kBlasterChannel && cards_.blaster() != nullptr) {
    value = cards_.blaster()->dma_read();
    dma_.set_dreq(channel, cards_.blaster()->byte_request());
  } else if (channel == kFixedDiskChannel && fixed_disk_) {
    value = fixed_disk_->dma_read(now_ / kMicrosecond);
    update_fixed_disk_lines();
    schedule();
  }
  return value;
}

void Board::dma_device_write(int channel, std::uint8_t value) {
  if (channel == kDisketteChannel) {
    disks_.dma_write(value);
    dma_.set_dreq(kDisketteChannel, disks_.data_request());
  } else if (channel == kConverterChannel && converter_ && converter_->data_request()) {
    converter_->dma_write(value);
    run_converter();
  } else if (channel == kBlasterChannel && cards_.blaster() != nullptr) {
    cards_.blaster()->dma_write(value);
    dma_.set_dreq(channel, cards_.blaster()->byte_request());
  } else if (channel == kFixedDiskChannel && fixed_disk_) {
    fixed_disk_->dma_write(value, now_ / kMicrosecond);
    update_fixed_disk_lines();
    schedule();
  }
}

// The diskette controller drops its request at DACK, whether or not the byte is taken from it.
void Board::dma_device_verify(int channel) {
  if (channel == kDisketteChannel || channel == kFixedDiskChannel) {
    static_cast<void>(dma_device_read(channel));
  }
}

void Board::dma_end(int channel) {
  if (channel == kDisketteChannel) {
    disks_.terminal_count();
  } else if (channel == kConverterChannel && converter_) {
    converter_->terminal_count();
    update_shared_requests();
  }
}

// ---- the 8255 ----

// The first block of switches, on as 0: diskettes, the coprocessor, all the system board's memory, the display and how
// many diskette drives.
int Board::switches() const {
  constexpr int kAlwaysBoot = 0x01;
  constexpr int kCoprocessor = 0x02;
  constexpr int kBoardMemory = 0x0C;
  constexpr int kColor80 = 0x20;
  constexpr int kMonochrome = 0x30;
  constexpr int kHardDisk = 0x08; // the ES-1841's BIOS only looks for the disk if this one says so
  const bool says_no_disk = config_.model == Model::kEs1841 && !fixed_disk_;
  return kAlwaysBoot | (config_.coprocessor ? kCoprocessor : 0) |
         (says_no_disk ? kBoardMemory & ~kHardDisk : kBoardMemory) | (config_.monochrome ? kMonochrome : kColor80) |
         (disks_.floppy_drives() - 1) << 6;
}

int Board::ppi_port_a_input() {
  if (pcjr()) {
    return kOpenBus; // an output
  }
  if ((config_.model == Model::kPc5150 || is_es(config_.model)) && (port_b_ & kKeyboardClear) != 0) {
    return switches();
  }
  polled_ = true;
  return scan_code_;
}

void Board::ppi_port_b_output(int value) {
  if (pcjr()) {
    write_jr_port_b(static_cast<std::uint8_t>(value));
    return;
  }
  port_b_ = static_cast<std::uint8_t>(value);
  timer_.gate(2, (value & kSpeakerGate) != 0);
  update_speaker();
  if (Cassette* cassette = disks_.cassette(); cassette != nullptr) {
    cassette->set_motor((value & kCassetteMotorOff) == 0, now_);
  }
  if (!tandy() || later_tandy()) {
    keyboard_.set_clock((value & kKeyboardClock) != 0, now_);
  }
  if ((value & kKeyboardClear) != 0) {
    scan_code_ = 0;
    pic_.set_request(kKeyboard, false);
    keyboard_.set_ready(false, now_);
  } else if (scan_code_ == 0) {
    keyboard_.set_ready(true, now_);
  }
}

int Board::ppi_port_c_pins() {
  if (pcjr()) {
    return jr_port_c();
  }
  const bool timer = timer_.output(2);
  int value = timer ? 0x20 : 0;
  if (config_.model == Model::kPc5150) {
    // With its motor off the cassette's output comes back in.
    Cassette& cassette = *disks_.cassette();
    value |= (cassette.motor() ? cassette.input(now_) : timer) ? 0x10 : 0;
    // The second block of switches: memory on cards, in 32 KB pieces above the system board's 64 KB.
    const int pieces = static_cast<int>(ram_.size() >> 15) - 2;
    value |= (port_b_ & kMemorySwitches) != 0 ? pieces & 15 : pieces >> 4 & 1;
  } else if (is_es(config_.model)) {
    // The second block: on the ES-1840 how much memory there is, in 128 KB pieces, and on the later ones that no speech
    // board is fitted.
    constexpr int kNoSpeech = 0x04;
    const int memory = static_cast<int>(ram_.size() >> kMemoryBankShift) - 1;
    const int second = config_.model == Model::kEs1840 ? memory : kNoSpeech;
    value |= (port_b_ & kMemorySwitches) != 0 ? second : switches() >> 4;
  } else {
    value |= (port_b_ & kHighSwitches) != 0 ? switches() >> 4 : switches() & 15;
  }
  return value;
}

// ---- the PCjr ----

void Board::write_jr_port_b(std::uint8_t value) {
  port_b_ = value;
  timer_.gate(2, (value & kSpeakerGate) != 0);
  update_speaker();
  run_tone(now_);
  tone_->set_volume((value >> kJrSoundShift & 3) == kJrToneSound ? kToneVolume : 0);
  disks_.cassette()->set_motor((value & kCassetteMotorOff) == 0, now_);
}

// The keyboard's latch and line, what is fitted (low), the cassette and the timer.
int Board::jr_port_c() {
  constexpr int kNoModem = 0x02;
  constexpr int kNoMemory = 0x08;
  const bool timer = timer_.output(2);
  Cassette& cassette = *disks_.cassette();
  return (keyboard_latch_ ? 0x01 : 0) | kNoModem | (ram_.size() > 0x10000 ? 0 : kNoMemory) |
         ((cassette.motor() ? cassette.input(now_) : timer) ? 0x10 : 0) | (timer ? 0x20 : 0) |
         (jr_keyboard_.level(now_) ? 0x40 : 0);
}

// The processor moves the diskette's bytes itself with interrupts off, so a timer tells it if they stop coming.
void Board::write_jr_diskette(std::uint8_t value) {
  if ((value & kJrWatchdogEnable) == 0) {
    watchdog_event_ = kNever;
    watchdog_expired_ = false;
  } else if ((jr_diskette_ & kJrWatchdogTrigger) != 0 && (value & kJrWatchdogTrigger) == 0) {
    watchdog_event_ = now_ + kWatchdogTime;
  }
  jr_diskette_ = value;
  disks_.write_port(2, value, now_);
  run_disks();
}

// ---- the Tandy's chip in place of the 8255 ----

// What the HX keeps, as its SETUPHX program would leave it, from what the BIOS does with each bit: in the second word,
// 02h asks for 40 columns, 08h for 4.77 MHz, and 10h starts the DOS in the ROM and not a diskette. The later ones' are
// as an SL/2 had them, but for the drives: how many, and what kinds they are, as an AT's settings number them.
std::array<std::uint16_t, devices::Nmc93c46::kWords> Board::factory_settings() const {
  std::array<std::uint16_t, devices::Nmc93c46::kWords> words{};
  words[1] = kStartFromRom;
  if (later_tandy()) {
    constexpr int kSmallDrive = 3; // 3.5 inches
    constexpr int kLargeDrive = 1;
    words.fill(0xFFFF);
    const int second = config_.drives[1] == Disks::DriveType::k720K ? kSmallDrive : kLargeDrive;
    words[0] = 0xFFFC;
    words[1] = config_.start_from_rom ? kStartFromRom : 0;
    words[2] = static_cast<std::uint16_t>(second << 8 | kSmallDrive << 4 | disks_.floppy_drives());
    words[3] = 0x0128;
    words[4] = 0x8262;
    words[5] = 0x0800;
    words[13] = 0xFFFE;
  }
  return words;
}

std::uint8_t Board::read_tandy_port(int port) {
  switch (port) {
  case 0:
    polled_ = true;
    return scan_code_;
  case 1:
    return port_b_;
  case 2:
    // The low four read back. Bit 4 is the EEPROM's output, and bit 6 is off for a colour monitor.
    return static_cast<std::uint8_t>((tandy_port_c_ & 15) | (eeprom_ && eeprom_->output() ? 0x10 : 0) |
                                     (timer_.output(2) ? 0x20 : 0));
  case 5:
    return later_tandy() ? planar_control_ : kOpenBus;
  case 8:
  case 9:
    return is_tandy_286(config_.model) ? processor_control_[static_cast<std::size_t>(port - 8)] : kOpenBus;
  default:
    return kOpenBus;
  }
}

void Board::write_tandy_port(int port, std::uint8_t value) {
  if (port == 1) {
    ppi_port_b_output(value);
  } else if (port == 2) {
    tandy_port_c_ = value;
    set_tandy_speed((value & kTandyFast) != 0);
  } else if (port == 5 && later_tandy()) {
    planar_control_ = value;
    tandy_control_ = static_cast<std::uint8_t>((tandy_control_ & kVideoBank) | ((value & kPlanarVideo) != 0 ? 0 : 1));
  } else if (is_tandy_286(config_.model) && (port == 8 || port == 9)) {
    // The processor's reset, as after leaving the protected mode that this machine has no use for.
    constexpr int kResetProcessor = 0x04;
    processor_control_[static_cast<std::size_t>(port - 8)] = value;
    reset_requested_ = reset_requested_ || (port == 8 && (value & kResetProcessor) != 0);
  }
}

void Board::set_tandy_speed(bool fast) {
  if (config_.model >= Model::kTandy1000Tx) {
    processor_ticks_ = fast ? kProcessor8 : kProcessor4;
  } else {
    processor_ticks_ = fast ? kProcessor716 : kProcessor477;
  }
  update_waits();
}

void Board::update_waits() {
  const bool slow_controller = is_fast_8086(config_.model) || config_.model == Model::kTandy1000Sl2;
  dma_waits_ = config_.model == Model::kM24 ? kM24DmaHold
               : slow_controller            ? kSlowDmaHold
                                            : static_cast<int>(kDmaHold * kProcessor477 / processor_ticks_);
  // At 7.16 MHz the memory of a Tandy's board can't keep up. "Typically one or two wait cycles", the EX's and HX's
  // manuals say; one is what TOPBENCH's figures of a 1000 SX come to.
  memory_waits_ = processor_ticks_ == kProcessor716 ? 1 : 0;
}

std::uint8_t Board::read_control_port(int port) const {
  const std::uint8_t kept = system_controls_[static_cast<std::size_t>(port)];
  switch (port) {
  case kRomPage:
    return config_.model == Model::kTandy1000Tl ? kept : static_cast<std::uint8_t>(kept ^ kNotInverted);
  case kSoundEnable:
    return static_cast<std::uint8_t>((kept & 7) | (scan_code_ != 0 ? kKeyboardWaiting : 0) | kEnhancedKeyboard);
  default:
    return kept;
  }
}

void Board::write_control_port(int port, std::uint8_t value) {
  system_controls_[static_cast<std::size_t>(port)] = value;
  if (port == kVideoMemory) {
    tandy_control_ = static_cast<std::uint8_t>((value & kVideoBank) | (tandy_control_ & 1));
  }
  if (port == kVideoMemory || port == kRomPage) {
    map_memory();
  }
}

// ---- the Amstrads' system ports ----

void Board::run_amstrad_clock() {
  amstrad_system_->run_to(now_);
  update_shared_requests();
}

std::uint8_t Board::read_amstrad_port(int port) {
  if (port >= 0x10) {
    run_amstrad_clock();
    const std::uint8_t value = amstrad_system_->read_port(port & 15);
    run_amstrad_clock();
    return value;
  }
  switch (port) {
  case 0:
    if ((port_b_ & kKeyboardClear) != 0) {
      return amstrad_system_->fitted();
    }
    // The code is taken by reading it.
    polled_ = true;
    pic_.set_request(kKeyboard, false);
    keyboard_taken_ = true;
    keyboard_.set_ready(true, now_);
    return scan_code_;
  case 1:
    return port_b_;
  case 2:
    return static_cast<std::uint8_t>(amstrad_system_->memory((port_b_ & kMemorySwitches) != 0) |
                                     (timer_.output(2) ? 0x20 : 0));
  default:
    return 0;
  }
}

void Board::write_amstrad_port(int port, std::uint8_t value) {
  if (port >= 0x10) {
    run_amstrad_clock();
    amstrad_system_->write_port(port & 15, value);
    run_amstrad_clock();
    return;
  }
  switch (port) {
  case 1:
    port_b_ = value;
    timer_.gate(2, (value & kSpeakerGate) != 0);
    update_speaker();
    keyboard_.set_clock((value & kKeyboardClock) != 0, now_);
    if ((value & kKeyboardClear) != 0) {
      pic_.set_request(kKeyboard, false);
      keyboard_taken_ = true;
    }
    keyboard_.set_ready(keyboard_taken_ && (value & kKeyboardClear) == 0, now_);
    break;
  case 4:
    amstrad_system_->set_fitted(value);
    break;
  case 5:
    amstrad_system_->set_memory(value);
    break;
  case 6:
    reset_requested_ = true;
    break;
  default:
    break;
  }
}

// ---- the M24's system ports ----

void Board::run_m24() {
  m24_->run_to(now_);
  pic_.set_request(kKeyboard, m24_->keyboard_interrupt());
}

std::uint8_t Board::read_m24_port(int port) {
  if (port == 1) {
    return port_b_;
  }
  if (port == 2) {
    const bool timer = timer_.output(2);
    const bool sounding = timer && (port_b_ & kSpeakerData) != 0;
    return static_cast<std::uint8_t>((m24_->coprocessor() ? 0x02 : 0) | (sounding ? 0 : 0x10) | (timer ? 0x20 : 0));
  }
  run_m24();
  const std::uint8_t value = m24_->read_port(port);
  if (port == 0) {
    polled_ = true;
    pic_.set_request(kKeyboard, false);
  }
  return value;
}

void Board::write_m24_port(int port, std::uint8_t value) {
  run_m24();
  if (port != 1) {
    m24_->write_port(port, value);
    return;
  }
  port_b_ = value;
  timer_.gate(2, (value & kSpeakerGate) != 0);
  update_speaker();
  m24_->set_keyboard_clock((value & kKeyboardClock) != 0);
}

std::vector<std::uint8_t> Board::save_ram() const {
  if (amstrad_system_) {
    const auto kept = amstrad_system_->clock().ram();
    return {kept.begin(), kept.end()};
  }
  std::vector<std::uint8_t> bytes;
  for (const std::uint16_t word : eeprom_->words()) {
    bytes.push_back(static_cast<std::uint8_t>(word));
    bytes.push_back(static_cast<std::uint8_t>(word >> 8));
  }
  return bytes;
}

void Board::load_save_ram(std::span<const std::uint8_t> data) {
  if (amstrad_system_) {
    amstrad_system_->clock().set_ram(data);
    return;
  }
  std::array<std::uint16_t, devices::Nmc93c46::kWords> words = factory_settings();
  if (data.size() == words.size() * 2) {
    for (std::size_t i = 0; i < words.size(); ++i) {
      words[i] = static_cast<std::uint16_t>(data[2 * i] | data[2 * i + 1] << 8);
    }
    if (later_tandy()) {
      // The machine as it is put together; the rest is the user's.
      const auto fitted = factory_settings();
      words[1] = static_cast<std::uint16_t>((words[1] & ~kStartFromRom) | fitted[1]);
      words[2] = fitted[2];
    }
  }
  eeprom_->set_words(words);
}

// ---- ports ----

std::uint8_t Board::read_parallel(int port) {
  if (cards_.has_dac() && port == 1) {
    return cards_.dac_status(now_);
  }
  switch (port) {
  case 0:
    return printer_data_;
  case 1:
    return kPrinterReady;
  case 2:
    // The PC1512 has nothing to say in the top two bits. On the PC1640 they are switches 6 and 7, for characters of
    // other languages.
    if (iga_) {
      return static_cast<std::uint8_t>(printer_control_ | (option_ ? 0x20 : 0));
    }
    return static_cast<std::uint8_t>(printer_control_ | (amstrad_system_ ? 0x20 : 0xE0));
  default:
    return kOpenBus;
  }
}

void Board::write_parallel(int port, std::uint8_t value) {
  if (cards_.has_dac()) {
    cards_.write_dac(port, value, now_);
  }
  if (port == 0) {
    printer_data_ = value;
    return;
  }
  if (port != 2) {
    return;
  }
  const bool strobed = (value & kStrobe) != 0 && (printer_control_ & kStrobe) == 0;
  printer_control_ = value & 0x1F;
  if (strobed) {
    if (printed_.size() < kMostPrinted && !cards_.has_dac()) {
      printed_.push_back(printer_data_);
    }
    if ((value & kPrinterInterrupt) != 0) {
      printer_request_ = true;
      update_shared_requests();
      printer_event_ = now_ + kAcknowledgeTime;
    }
  }
}

// Whether one of the later Tandys' own chips is there, which programs turn off for a card in a slot.
bool Board::planar_answers(int port) const {
  const int part = port >= 0x3D0 && port < 0x3E0   ? kPlanarVideo
                   : port >= 0x3F0 && port < 0x3F8 ? kPlanarDiskette
                   : port >= 0x3F8                 ? kPlanarSerial
                   : port >= 0x378 && port < 0x37C ? kPlanarPrinter
                                                   : 0;
  return part == 0 || (planar_control_ & part) != 0;
}

// The PC1640's Technical Reference Manual, by MAME: the option bit of the printer's control port says 0 after a read of
// one of the board's own ports with address line 7 high. After one of a port that it hasn't got, with line 7 low, it is
// switch 9, other languages' characters, which is off, or with line 14 high switch 10, the internal display adapter.
void Board::note_read(int port) {
  constexpr int kLine7 = 0x80;
  constexpr int kLine14 = 0x4000;
  const int place = port & 0x3FF;
  const bool own = place < 0x10 || (place & ~1) == 0x20 || (place & ~3) == 0x40 || (place & ~15) == 0x60 ||
                   place == 0x71 || place == 0x73 || (place & ~7) == 0x78 || (place & ~3) == 0x378 ||
                   (place >= 0x3B0 && place < 0x3E0) || (place & ~1) == 0x3F4 || place >= 0x3F8;
  if (own == ((port & kLine7) != 0)) {
    option_ = !own && (port & kLine14) != 0;
  }
}

// The cards and the system board look at ten lines of the address.
std::uint8_t Board::read_port(std::uint16_t port, std::int64_t time) {
  now_ = time;
  if (later_tandy() && (port & ~3) == kControlPorts) {
    return read_control_port(port & 3);
  }
  if (iga_) {
    note_read(port);
  }
  port &= 0x3FF;
  if (later_tandy() && !planar_answers(port)) {
    return kOpenBus;
  }
  if (port == kMemoryBoard && has_memory_register()) {
    return memory_board_;
  }
  std::uint8_t value = kOpenBus;
  const int serial = pcjr() ? 0x2F8 : 0x3F8;
  if (port < 0x20 && !pcjr()) {
    value = dma_.read(port & 15);
  } else if (port >= 0x20 && port < 0x40) {
    value = pic_.read(port & 1);
  } else if (port >= 0x40 && port < 0x60) {
    value = timer_.read(port & 3);
  } else if (port >= 0x60 && port < 0x80 && amstrad_system_) {
    value = read_amstrad_port(port & 0x1F);
  } else if (port >= 0x60 && port < 0x80 && m24_) {
    value = read_m24_port(port & 0x1F);
  } else if (port >= 0x60 && port < 0x80 && tandy()) {
    value = read_tandy_port(port & 0x1F);
  } else if (port >= 0xA0 && port < 0xA8 && pcjr()) {
    keyboard_latch_ = false;
    value = nmi_mask_;
  } else if (port >= 0xF0 && port < 0xF8 && pcjr()) {
    value = disks_.read_port(port & 7, time);
    run_disks();
  } else if (port >= 0x60 && port < 0x80) {
    value = static_cast<std::uint8_t>(ppi_.read(port & 3));
  } else if (converter_ && port >= 0xC4 && port < 0xC8) {
    run_converter();
    value = converter_->read(port & 3);
  } else if (port >= 0x200 && port < 0x210) {
    polled_ = true;
    value = game_port_.read(time);
  } else if (fixed_disk_ && port >= 0x320 && port < 0x324) {
    run_fixed_disk();
    value = fixed_disk_->read(port & 3, time / kMicrosecond);
    update_fixed_disk_lines();
  } else if (is_soviet(config_.model) && !is_es(config_.model) && port >= 0x320 && port < 0x324) {
    value = 0; // the Iskras' BIOSes select the adapter and take one that isn't busy then for none
  } else if (port >= 0x378 && port < 0x37C && !monochrome_) {
    value = read_parallel(port & 3);
  } else if (port >= 0x3B0 && port < 0x3C0 && monochrome_) {
    if (port >= 0x3BC) {
      value = read_parallel(port & 3);
    } else {
      monochrome_->run_to(time);
      value = monochrome_->read_port(port & 15);
    }
  } else if (port >= 0x3D0 && port < 0x3E0 && amstrad_video_) {
    amstrad_video_->run_to(time);
    value = amstrad_video_->read_port(port & 15);
  } else if (port >= 0x3B0 && port < 0x3E0 && iga_) {
    iga_->run_to(time);
    value = iga_->read_port(port);
    update_shared_requests();
  } else if (port >= 0x3D0 && port < 0x3E0 && m24_video_) {
    m24_video_->run_to(time);
    value = m24_video_->read_port(port & 15);
  } else if (port >= 0x3D0 && port < 0x3E0 && color_) {
    color_->run_to(time);
    value = color_->read_port(port & 15);
  } else if (port >= 0x3D0 && port < 0x3E0 && jr_) {
    jr_->run_to(time);
    value = jr_->read_port(port & 15);
  } else if (port >= 0x3F0 && port < 0x3F8 && !pcjr()) {
    value = disks_.read_port(port & 7, time);
    run_disks();
  } else if (port >= serial && port < serial + 8) {
    run_serial();
    value = serial_.read(port & 7);
    update_serial_lines();
  } else if (cards_.answers(port)) {
    value = cards_.read(port, time);
    run_sound_cards();
  } else {
    return value;
  }
  schedule();
  return value;
}

void Board::write_port(std::uint16_t port, std::uint8_t value, std::int64_t time) {
  now_ = time;
  if (later_tandy() && (port & ~3) == kControlPorts) {
    write_control_port(port & 3, value);
    return;
  }
  port &= 0x3FF;
  if (later_tandy() && !planar_answers(port)) {
    return;
  }
  if (port == kMemoryBoard && has_memory_register()) {
    memory_board_ = value;
    map_memory();
    return;
  }
  const int serial = pcjr() ? 0x2F8 : 0x3F8;
  if (port < 0x20 && !pcjr()) {
    dma_.write(port & 15, value);
  } else if (port >= 0x20 && port < 0x40) {
    pic_.write(port & 1, value);
  } else if (port >= 0x40 && port < 0x60) {
    // The write ends too close to the timer's clock for its next edge to load the count; on a real machine it always
    // comes one edge late (MartyPC's finding, and Area 5150's last part needs it).
    timer_.write(port & 3, value, true);
    timer_output_event_ = std::min(timer_output_event_, now_ + kTimerOutputDelay);
    update_speaker();
  } else if (port >= 0x60 && port < 0x80 && amstrad_system_) {
    write_amstrad_port(port & 0x1F, value);
  } else if (port >= 0x60 && port < 0x80 && m24_) {
    write_m24_port(port & 0x1F, value);
  } else if (port >= 0x60 && port < 0x80 && tandy()) {
    write_tandy_port(port & 0x1F, value);
  } else if (port >= 0x60 && port < 0x80) {
    ppi_.write(port & 3, value);
  } else if (port >= 0x80 && port < 0xA0) {
    // 81h is channel 2's, 82h channel 3's, and 83h serves channels 0 and 1.
    constexpr std::array<std::size_t, 4> kChannels{0, 2, 3, 1};
    const std::size_t channel = kChannels[port & 3];
    pages_[channel] = value & 15;
  } else if (port >= 0xA0 && port < 0xC0) {
    nmi_mask_ = value;
    if (tandy() && !later_tandy()) {
      tandy_control_ = value;
      map_memory();
    }
  } else if (converter_ && port >= 0xC4 && port < 0xC8) {
    run_converter();
    converter_->write(port & 3, value);
    run_converter();
  } else if (port >= 0xC0 && port < 0xC8 && tone_) {
    if (later_tandy() && (system_controls_[kSoundEnable] & kSoundChipOn) == 0) {
      return;
    }
    run_tone(time);
    tone_->write_byte(value);
  } else if ((port == 0xF0 || port == 0xF1) && is_tandy_286(config_.model)) {
    coprocessor_failed_ = false;
  } else if (port == 0xF2 && pcjr()) {
    write_jr_diskette(value);
  } else if (port >= 0xF4 && port < 0xF8 && pcjr()) {
    disks_.write_port(port & 7, value, time);
    run_disks();
  } else if (port == 0x37C && eeprom_) {
    eeprom_->set_lines((value & 2) != 0, (value & 4) != 0, (value & 1) != 0);
  } else if (port >= 0x200 && port < 0x210) {
    game_port_.trigger(time);
  } else if (fixed_disk_ && port >= 0x320 && port < 0x324) {
    run_fixed_disk();
    fixed_disk_->write(port & 3, value, time / kMicrosecond);
    update_fixed_disk_lines();
  } else if (port >= 0x378 && port < 0x37C && !monochrome_) {
    write_parallel(port & 3, value);
  } else if (port >= 0x3B0 && port < 0x3C0 && monochrome_) {
    if (port >= 0x3BC && port < 0x3BF) {
      write_parallel(port & 3, value);
    } else {
      monochrome_->run_to(time);
      monochrome_->write_port(port & 15, value);
    }
  } else if (port >= 0x3D0 && port < 0x3E0 && amstrad_video_) {
    amstrad_video_->run_to(time);
    amstrad_video_->write_port(port & 15, value);
  } else if (port >= 0x3B0 && port < 0x3E0 && iga_) {
    iga_->run_to(time);
    iga_->write_port(port, value);
    video_event_ = iga_->next_event();
    update_shared_requests();
  } else if (port >= 0x3D0 && port < 0x3E0 && m24_video_) {
    m24_video_->run_to(time);
    m24_video_->write_port(port & 15, value);
  } else if (port >= 0x3D0 && port < 0x3E0 && color_) {
    color_->run_to(time);
    color_->write_port(port & 15, value);
  } else if (port >= 0x3D0 && port < 0x3E0 && jr_) {
    jr_->run_to(time);
    jr_->write_port(port & 15, value);
    video_event_ = std::max(jr_->next_line(), now_ + 1);
  } else if (port >= 0x3F0 && port < 0x3F8 && !pcjr()) {
    disks_.write_port(port & 7, value, time);
    run_disks();
  } else if (port >= serial && port < serial + 8) {
    run_serial();
    serial_.write(port & 7, value);
    update_serial_lines();
  } else if (cards_.answers(port)) {
    cards_.write(port, value, time);
    run_sound_cards();
  } else {
    return;
  }
  schedule();
}

// ---- the frame ----

void Board::begin_frame() {
  cards_.clear_midi();
  polled_ = false;
  printed_.clear();
}

void Board::end_frame(std::int64_t time) {
  now_ = time;
  // As far as the timer has come, in whole steps of the sound's.
  const std::int64_t steps = std::max<std::int64_t>((timer_event_ - timer_period_ - sound_start_) / kSoundTicks, 0);
  const std::int64_t end = sound_start_ + steps * kSoundTicks;
  if (tone_) {
    run_tone(end);
  }
  if (converter_) {
    run_converter();
  }
  run_sound_cards();
  schedule();
  cards_.end_frame(end);
  samples_ = synth_.end_frame(static_cast<std::uint32_t>(steps));
  sound_start_ = end;
  cards_.begin_frame(end);
}

Rational Board::refresh_rate() const {
  if (monochrome_) {
    return {16'257'000, 882 * 370};
  }
  if (iga_) {
    return iga_->refresh_rate();
  }
  if (m24_video_) {
    return {24'000'000, 928 * 432};
  }
  return {157'500'000, 11 * 912 * 262};
}

void Board::sync_state(emu::StateArchive& archive) {
  archive.section("board", 1, [&] {
    archive.sync_array("ram", std::span(ram_));
    archive.sync("now", now_);
    archive.sync("timer_event", timer_event_);
    archive.sync("timer_output_event", timer_output_event_);
    archive.sync("refresh_clock", refresh_clock_);
    archive.sync("video_event", video_event_);
    archive.sync("serial_event", serial_event_);
    archive.sync("serial_clocks", serial_clocks_);
    archive.sync("coprocessor_event", coprocessor_event_);
    archive.sync("printer_event", printer_event_);
    archive.sync("coprocessor_busy", coprocessor_busy_);
    archive.sync_array("pages", std::span(pages_));
    archive.sync("keyboard_ready_event", keyboard_ready_event_);
    archive.sync("watchdog_event", watchdog_event_);
    archive.sync("processor_ticks", processor_ticks_);
    archive.sync("keyboard_latch", keyboard_latch_);
    archive.sync("watchdog_expired", watchdog_expired_);
    archive.sync("jr_diskette", jr_diskette_);
    archive.sync("tandy_port_c", tandy_port_c_);
    archive.sync("tandy_control", tandy_control_);
    archive.sync("sound_start", sound_start_);
    archive.sync("tone_event", tone_event_);
    archive.sync("nmi_mask", nmi_mask_);
    archive.sync("port_b", port_b_);
    archive.sync("scan_code", scan_code_);
    archive.sync("keyboard_taken", keyboard_taken_);
    archive.sync("printer_data", printer_data_);
    archive.sync("printer_control", printer_control_);
    archive.sync("printer_request", printer_request_);
    archive.sync("speaker", speaker_);
    archive.sync("reset_requested", reset_requested_);
    dma_.sync_state(archive);
    timer_.sync_state(archive);
    pic_.sync_state(archive);
    ppi_.sync_state(archive);
    serial_.sync_state(archive);
    if (x87_) {
      x87_->sync_state(archive);
    }
    keyboard_.sync_state(archive);
    game_port_.sync_state(archive);
    if (mouse_) {
      mouse_->sync_state(archive);
    }
    disks_.sync_state(archive);
    if (fixed_disk_) {
      fixed_disk_->sync_state(archive);
    }
    jr_keyboard_.sync_state(archive);
    if (eeprom_) {
      eeprom_->sync_state(archive);
    }
    if (tone_) {
      tone_->sync_state(archive);
    }
    if (later_tandy()) {
      archive.sync("planar_control", planar_control_);
      archive.sync_array("system_controls", std::span(system_controls_));
      converter_->sync_state(archive);
    }
    if (is_es(config_.model)) {
      archive.sync("memory_board", memory_board_);
    }
    if (is_tandy_286(config_.model)) {
      archive.sync_array("processor_control", std::span(processor_control_));
      archive.sync("coprocessor_failed", coprocessor_failed_);
    }
    if (jr_) {
      jr_->sync_state(archive);
    } else if (amstrad_video_) {
      amstrad_video_->sync_state(archive);
      amstrad_system_->sync_state(archive);
    } else if (iga_) {
      iga_->sync_state(archive);
      archive.sync("option", option_);
      amstrad_system_->sync_state(archive);
    } else if (m24_) {
      m24_video_->sync_state(archive);
      m24_->sync_state(archive);
    } else if (color_) {
      color_->sync_state(archive);
    } else {
      monochrome_->sync_state(archive);
    }
    synth_.sync_state(archive);
    cards_.sync_state(archive);
  });
  if (archive.is_reading()) {
    update_waits();
    (void)disks_.take_hard_disk_change();
    attach_fixed_disks();
    if (jr_) {
      map_cartridges();
      map_memory();
    }
    if (pcjr()) {
      tone_->set_volume((port_b_ >> kJrSoundShift & 3) == kJrToneSound ? kToneVolume : 0);
    }
    schedule();
  }
}

} // namespace vitrine::cores::ibmpc
