// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Wilbert Pol, Curt Coder
// Derived from: MAME @ db241df3f0 src/mame/vtech/crvision.cpp (memory map, PIA wiring and input tables)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/crvision/crvision.h"

#include "common/hash.h"
#include "common/sha1.h"
#include "cores/crvision/cartridge.h"
#include "cores/crvision/keyboard.h"
#include "cores/shared/parallel_printer.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/cpu/m6502/m6502_disassembler.h"
#include "devices/io/mc6821/mc6821.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/storage/floppy/controllers/disk2/disk2.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "devices/video/tms9918/tms9918.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <stdexcept>
#include <utility>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using devices::Tms9918;

constexpr int kCrystal = 10'738'635; // MAME creativision and lasr2001, the VDP runs at half the crystal
constexpr int kConsoleHz = 2'000'000;
constexpr int kLaserHz = 17'734'470 / 9;
// Laser DOS 1.0 checks the write-protect line at $1234 and reads disk nibbles at
// $12FC. Its cartridge leaves a hole at $2000 for the VDP and ends with a vector at $2FFE.
// $1375 reads $112C,X with the DOS slot offset X=$60. $19E9 also turns the motor
// off through the unindexed alias at $1128.
constexpr int kDiskSwitch = 0x1120;
constexpr int kDiskIndexed = kDiskSwitch + 0x60;
bool disk_port(std::uint16_t address) {
  return (address & 0xFFF0) == kDiskSwitch || (address & 0xFFF0) == kDiskIndexed;
}
constexpr int kDiskProtect = 0x1140;
constexpr int kDiskRom = 0x1200;
constexpr int kDiskResume = 0x2100;
constexpr int kPia = 0x1000;
constexpr int kVdpRead = 0x2000;
constexpr int kVdpWrite = 0x3000;
constexpr int kCartridge = 0x4000;
constexpr int kLaserRom = 0xC000;
constexpr int kConsoleRom = 0xF800;
constexpr int kPrinterData = 0xE800;
constexpr int kPrinterStatus = 0xE801;
constexpr int kRamSize = 1024;
constexpr int kWindow = kLaserRom - kCartridge;
constexpr int kSyncLines = 3;
constexpr int kBlankDots = Tms9918::kLineDots - Tms9918::kVisibleWidth;

// As on the Sharp MZ, the tube starts counting rows at the trailing edge of vertical sync.
// Retain all the TMS border pixels. The picture starts kPictureStart dots into the line and ends before the
// sync pulse (centred on dot kLineDots - 26), so the whole right border shows; the tube's window is trimmed
// to the same dots (a white backdrop fills it edge to edge).
constexpr int kPictureStart = kBlankDots / 2 - 10;

devices::CrtMonitor::Profile profile(const Tms9918& vdp) {
  devices::CrtMonitor::Profile tube;
  tube.buffer_width = tube.line_pixels = Tms9918::kLineDots;
  tube.pixel_hz = kCrystal / 2;
  tube.field_lines = vdp.lines();
  tube.buffer_lines = 2 * vdp.lines();
  // the tube's sample for a dot lands one place later than the dot's index
  tube.trim_left = kPictureStart - 1;
  tube.trim_right = kBlankDots - kPictureStart + 1;
  tube.trim_top = vdp.lines() - vdp.visible_lines() - 2 * kSyncLines;
  tube.trim_bottom = vdp.lines() - vdp.visible_lines() + 2 * kSyncLines;
  return tube;
}

// A CPU cycle clocks the 6821 and PSG. Accumulate fractional VDP dots between accesses so
// neither independent crystal drifts at a frame boundary. Only the Japanese console is NTSC.
class CreatiVision final : public Core,
                           private MemoryDomains,
                           private MediaBay,
                           private DriveActivity,
                           private OnScreenKeyboard,
                           private TapeDeckStatus,
                           private Debuggable,
                           private Disassembler,
                           private Tracer,
                           private ExecHooks {
public:
  explicit CreatiVision(const CoreCreateParams& params)
      : model_(params.sync_settings.get_string("model")), laser_(model_ == "laser2001" || model_ == "manager"),
        clock_(laser_ ? kLaserHz : kConsoleHz), cpu_(*this, devices::M6502Variant::Nmos6502),
        vdp_(model_ == "japan" ? Tms9918::Model::Tms9918A : Tms9918::Model::Tms9929A),
        monitor_(profile(vdp_)), keyboard_(controller_def_, laser_, model_ == "manager"), deck_(transport_, clock_ / 3'500'000.0) {
    const auto install = [&](const std::string& id, int start, int size) {
      const auto bytes = params.firmware ? params.firmware(id) : std::nullopt;
      if (!bytes || bytes->size() != static_cast<std::size_t>(size)) {
        throw std::runtime_error("Select the " + id + " ROM in the firmware manager.");
      }
      std::copy(bytes->begin(), bytes->end(), rom_.begin() + (start - kLaserRom));
    };
    if (laser_) {
      media_slots_.push_back({"disk", "Laser 2001 disk drive", {"img", "dsk"}});
    }
    if (model_ == "manager") {
      install("crvision.manager01", kLaserRom, 8192);
      install("crvision.manager23", kLaserRom + 8192, 8192);
    } else if (laser_) {
      install("crvision.laser2001", kLaserRom, 16384);
    } else {
      const bool fun = model_ == "funvision" || model_ == "rameses" || model_ == "vz2000";
      install(fun ? "crvision.funvision" : "crvision.bios", kConsoleRom, 2048);
    }
    for (const char* name : {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_def_.add_button(name, "Tape"));
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");
    accelerate_ = params.sync_settings.get_bool("accelerate_loaders");
    const auto speed = params.sync_settings.get_int("tape_speed");
    playback_speed_ = speed == 0 ? (laser_ ? 107 : 100) : static_cast<int>(speed);
    bus_domain_.machine_ = this;
    vdp_regs_domain_.machine_ = this;
    synth_.set_rates(clock_, kAudioSampleRate);
    power_on();
  }

  void power_on() {
    ram_.fill(0);
    expansion_.fill(0);
    pia_.reset();
    disk_.reset();
    cpu_.power_on();
    vdp_.power_on();
    sn_.reset(false);
    sn_.set_variant(0x0009, 16, false); // SN76489A noise taps as on the SC-3000
    synth_.clear();
    busy_ = 0;
    interrupt_ = false;
    dot_ = 0;
    fraction_ = 0;
    frame_end_ = vdp_.frame_dots();
  }

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }
  void put_settings(const SettingsValues&) override {}

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printer_.begin_frame();
    const bool power = input.pressed(btn_power_);
    if (power && !power_held_) {
      power_on();
    }
    power_held_ = power;
    cpu_.set_nmi(input.pressed(btn_reset_)); // MAME trigger_nmi: the front switch is wired to NMI
    keyboard_.poll(input);
    for (std::size_t b = 0; b < tape_buttons_.size(); ++b) {
      const bool down = input.pressed(tape_buttons_[b]);
      if (down && !tape_held_[b]) {
        tape_button(static_cast<int>(b));
      }
      tape_held_[b] = down;
    }

    polled_ = false;
    std::uint32_t elapsed = 0;
    while (dot_ < frame_end_) {
      if (dot_ >= vdp_.next_event()) {
        vdp_.run_to(dot_);
      }
      cpu_.set_irq(vdp_.interrupt());
      if (busy_ > 0 && --busy_ == 0) {
        pia_.set_cb1(true); // READY releases the PIA handshake
      }
      if (laser_ && deck_.playing()) {
        // MAME laser2001_state::pia_ca1_r inverts the cassette comparator. $F108 times
        // successive CA1 edges, so an edge must latch even between reads of the PIA.
        pia_.set_ca1(!deck_.ear_bit(transport_.cycles_));
      }
      const bool fetch = cpu_.sync();
      const auto address = cpu_.address();
      if (fetch && accelerate_ && deck_.playing()) {
        accelerate_loader(address);
      }
      cpu_.decode();
      if (fetch && instruction_) {
        if (cpu_.interrupting()) {
          interrupt_ = true;
        } else {
          instruction_(address, interrupt_);
          interrupt_ = false;
        }
      }
      cpu_.access();
      if (laser_ || (pia_.a_output() & 0x40) == 0) { // PA6 low runs the console's motor
        advance_transport(1);
      }
      ++cycles_;
      ++elapsed;
      if (dos_ && (cycles_ & 1) == 0) {
        // The delay at $18C4 stretches the Apple write loop to 64 Laser cycles per byte.
        disk_.tick(14);
      }
      if ((cycles_ & 15) == 0) { // SN76489A input divider
        sn_.tick(false, 0, synth_, elapsed);
      }
      fraction_ += kCrystal;
      dot_ += fraction_ / (2 * clock_);
      fraction_ %= 2 * clock_;
    }
    vdp_.run_to(frame_end_);
    frame_end_ += vdp_.frame_dots();
    render(flags.render_video);
    audio_ = synth_.end_frame(elapsed);
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {!polled_, elapsed};
  }

  // The Laser $F07E calibration compares two pulse lengths just after printing LOADING.
  // At nominal speed the first is often truncated (also noted by MAME for Manager).
  // Keep speed correction on the transport so recording and exported pulses stay at nominal speed.
  void advance_transport(int cycles) {
    const int ticks = phase_ + cycles * (deck_.playing() ? playback_speed_ : 100);
    transport_.cycles_ += ticks / 100;
    phase_ = ticks % 100;
  }

  void accelerate_loader(std::uint16_t pc) {
    // Laser BASIC $F10A and CreatiVision BASIC 1983 $7B3F poll the PIA with LDA abs / BPL
    // or BMI. The timed half of the pulse adds INY. Leave the final pass to the processor:
    // it sets the flags and sees the actual edge, including its phase within the instruction.
    constexpr int kWait = 7;
    constexpr int kCount = 9;
    int pass = kWait;
    if (laser_) {
      if (pc == 0xF112) {
        pass = kCount;
      } else if (pc != 0xF10A) {
        return;
      }
      if ((pia_.cra() & 0x80) != 0 || peek_bus(0xF10A) != 0xAD || peek_bus(0xF112) != 0xC8) {
        return;
      }
    } else {
      if (pc == 0x7B59) {
        pass = kCount;
      } else if (pc != 0x7B3F && pc != 0x7B4C) {
        return;
      }
      if (peek_bus(0x7B3F) != 0xAD || peek_bus(0x7B59) != 0xC8 || (pia_.a_output() & 0x40) != 0 ||
          deck_.ear_bit(transport_.cycles_) != (pc != 0x7B4C)) {
        return;
      }
    }
    const auto remaining = deck_.cycles_to_next_edge(transport_.cycles_);
    if (remaining <= 0) {
      return;
    }
    const auto cycles = (remaining * 100 - phase_ - 1) / playback_speed_;
    const int passes = static_cast<int>(std::min<std::int64_t>(cycles / pass, 255));
    if (passes > 1) {
      advance_transport((passes - 1) * pass);
      if (pass == kCount) {
        cpu_.Y = static_cast<std::uint8_t>(cpu_.Y + passes - 1);
      }
    }
  }

  void render(bool draw) {
    const auto* pixels = vdp_.pixels();
    const int first = (vdp_.lines() - vdp_.visible_lines()) / 2;
    for (int line = 0; line < vdp_.lines(); ++line) {
      const int y = line - first;
      std::array<std::uint32_t, Tms9918::kLineDots> dots;
      dots.fill(0xFF000000u);
      if (y >= 0 && y < vdp_.visible_lines()) {
        std::copy_n(pixels + y * Tms9918::kVisibleWidth, Tms9918::kVisibleWidth, dots.data() + kPictureStart);
      }
      // Centre a 4.7 us sync pulse on the tube profile's phase reference.
      constexpr int kSyncCentre = Tms9918::kLineDots - 26;
      monitor_.video_line(dots.data(), Tms9918::kLineDots, kSyncCentre - 12, kSyncCentre + 13, line < kSyncLines, draw);
    }
    monitor_.end_frame();
  }

  [[nodiscard]] VideoView video() const override {
    const int width = monitor_.width();
    return {monitor_.picture().data(), width, monitor_.height(), width, width, monitor_.virtual_height(), 2};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return {kCrystal, 2 * static_cast<std::uint64_t>(vdp_.frame_dots())};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  // MAME crvision_map and lasr2001_map. The first kilobyte is selected regardless of A10 and A11.
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const {
    if (address < kPia) {
      return ram_[address % kRamSize];
    }
    if (dos_ && disk_port(address)) {
      return disk_.peek(address & 15, 0);
    }
    if (dos_ && address == kDiskProtect) {
      return disks_.current() && !disks_.current_entry()->value->write_protected() ? 0 : 0x80;
    }
    if (dos_ && address >= kDiskRom && address < kVdpWrite &&
        (address < kVdpRead || address >= kDiskResume)) {
      return carts_.current_entry()->value.bytes[address - kDiskRom];
    }
    if (address < kVdpRead) {
      return pia_.read(address & 3);
    }
    if (address < kCartridge) {
      return address < kVdpWrite && (address & 1) != 0 ? vdp_.status() : 0xFF;
    }
    if (address < kLaserRom) {
      if (const auto* entry = carts_.current_entry(); entry != nullptr && !dos_) {
        return entry->value.bytes[address - kCartridge];
      }
      return laser_ ? expansion_[address - kCartridge] : 0xFF;
    }
    if (!laser_ && address < kConsoleRom) {
      return address == kPrinterStatus ? 0 : 0xFF; // BUSY low
    }
    return rom_[address - kLaserRom];
  }

  std::uint8_t read(std::uint16_t address) {
    if (dos_ && disk_port(address)) {
      return disk_.access(address & 15, 0);
    }
    if (dos_ && address >= kDiskProtect && address < kVdpWrite &&
        (address < kVdpRead || address >= kDiskResume)) {
      return peek_bus(address);
    }
    if (address >= kPia && address < kVdpRead) {
      const int reg = address & 3;
      if (laser_) {
        pia_.input_a = keyboard_.read(pia_.b_output(), true);
      } else {
        const bool high = !deck_.playing() || deck_.ear_bit(transport_.cycles_);
        pia_.input_a = high ? 0xFF : 0x7F; // PA7 cassette
      }
      pia_.input_b = keyboard_.read(pia_.a_output(), false);
      if ((reg == 2 && (pia_.crb() & 4) != 0) || (laser_ && reg == 0 && (pia_.cra() & 4) != 0)) {
        polled_ = true;
      }
      return pia_.read_access(reg);
    }
    if (address >= kVdpRead && address < kVdpWrite) {
      return (address & 1) != 0 ? vdp_.read_status(dot_) : vdp_.read_data(dot_);
    }
    if (ram_hook_ && !cpu_.sync() && (address < kPia || (expansion(address) && (dos_ || !carts_.current())))) {
      ram_hook_(address, false);
    }
    return peek_bus(address);
  }

  [[nodiscard]] bool expansion(std::uint16_t address) const {
    return laser_ && address >= kCartridge && address < kLaserRom;
  }

  void poke_bus(std::uint16_t address, std::uint8_t value) {
    if (address < kPia) {
      ram_[address % kRamSize] = value;
    } else if (expansion(address)) {
      expansion_[address - kCartridge] = value;
    }
  }

  void write(std::uint16_t address, std::uint8_t value) {
    if (address < kPia || expansion(address)) {
      poke_bus(address, value);
      if (ram_hook_) {
        ram_hook_(address, true);
      }
      return;
    }
    if (!laser_ && address == kPrinterData) {
      printer_.data(value);
      return;
    }
    if (!laser_ && address == kPrinterStatus) {
      printer_.strobe((value & 0x10) == 0); // MAME's control latch bit 4 drives Centronics STROBE low
      return;
    }
    if (port_hook_ && address < kCartridge) {
      port_hook_(address, value);
    }
    if (dos_ && disk_port(address)) {
      disk_.access(address & 15, 0, true, value);
    } else if (address < kVdpRead && (!dos_ || address < kDiskProtect)) {
      pia_.write(address & 3, value);
      // Laser pia_cb2_w multiplexes the strobe with the printer when CA2 is an output.
      const bool strobed = pia_.cb2_fell();
      if (strobed && laser_ && (pia_.cra() & 0x20) != 0) { // with CA2 an output, CB2 is the printer's strobe
        printer_.data(pia_.b_output());
        printer_.strobe(true);
        printer_.strobe(false);
      } else if (strobed) {
        sn_.write_byte(pia_.b_output());
        pia_.set_cb1(false);
        busy_ = 32; // READY low for two divided PSG clocks
      }
      if (deck_.recording()) {
        deck_.record_level(laser_ ? pia_.ca2() : (pia_.a_output() & 0x80) != 0, transport_.cycles_);
      }
    } else if (address >= kVdpWrite && address < kCartridge) {
      if ((address & 1) != 0) {
        vdp_.write_control(value, dot_);
      } else {
        vdp_.write_data(value, dot_);
      }
    }
  }

  void sync_state(StateArchive& ar) override {
    ar.section("crvision", 2, [&] {
      ar.sync("frame", counters_.frame);
      ar.sync("lag_count", counters_.lag_count);
      ar.sync("is_lag", counters_.is_lag);
      ar.sync("power_held", power_held_);
      ar.sync_array("tape_held", std::span(tape_held_));
      ar.sync_array("ram", std::span(ram_));
      if (laser_) {
        ar.sync_array("expansion", std::span(expansion_));
      }
      ar.sync("cycles", cycles_);
      ar.sync("dot", dot_);
      ar.sync("fraction", fraction_);
      ar.sync("frame_end", frame_end_);
      ar.sync("busy", busy_);
      ar.sync("transport", transport_.cycles_);
      ar.sync("phase", phase_);
      ar.section("cartridge", 1, [&] { carts_.sync_state(ar, "crvision/cartridge"); });
      dos_ = carts_.current() && carts_.current_entry()->value.dos;
      if (laser_) {
        disks_.sync_state(ar, "Laser disk");
        for (auto& entry : disks_.entries()) {
          entry.value->sync_state(ar);
        }
        if (ar.is_reading()) {
          mount();
        }
        disk_.sync_state(ar);
      }
      ar.section("cassette", 1, [&] {
        tapes_.sync_state(ar, "crvision/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        deck_.sync_state(ar);
      });
      cpu_.sync_state(ar);
      pia_.sync_state(ar);
      vdp_.sync_state(ar);
      monitor_.sync_state(ar);
      sn_.sync_state(ar);
      synth_.sync_state(ar);
      if (ar.section_version() >= 2) {
        printer_.sync_state(ar);
      }
    });
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {laser_ ? "laser2001" : "crvision"}; }

  static constexpr std::size_t kCartSlot = 0, kTapeSlot = 1, kDiskSlot = 2;

  void mount() {
    disk_.mount(0, disks_.current() ? disks_.current_entry()->value.get() : nullptr);
  }

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    const auto& drive = disk_.drive(0);
    return {{"5.25inch", disk_.motor(0), drive.image != nullptr, drive.steps, 6, drive.bumps}};
  }

  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    if (slot == kDiskSlot && disks_.current()) {
      return disks_.current_entry()->value->write_protected();
    }
    return std::nullopt;
  }

  bool set_write_protected(std::size_t slot, bool protect) override {
    if (slot != kDiskSlot || !disks_.current()) {
      return false;
    }
    disks_.current_entry()->value->set_write_protected(protect);
    return true;
  }

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }


  // MAME software list archives may also contain alternate revisions in subdirectories.
  // The parent chips (basic83_01.bin, basic83_02.bin, etc.) are in socket order.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(
      std::size_t slot, std::span<const NamedFile> files) const override {
    if (slot != kCartSlot || files.size() < 2) {
      return std::nullopt;
    }
    std::vector<std::uint8_t> image;
    std::string prefix;
    int socket = 1;
    for (const auto& file : files) {
      if (file.name.find_first_of("/\\") != std::string::npos) {
        continue;
      }
      if (!file.name.ends_with(".bin")) {
        return std::nullopt;
      }
      if (socket == 1 && file.name.ends_with("_01.bin")) {
        prefix = file.name.substr(0, file.name.size() - 7);
      }
      if ((!prefix.empty() && file.name != prefix + "_0" + std::to_string(socket) + ".bin") ||
          (prefix.empty() && socket > 1) || file.data.size() > kWindow - image.size()) {
        return std::nullopt;
      }
      image.insert(image.end(), file.data.begin(), file.data.end());
      ++socket;
    }
    if (image.empty() || (!prefix.empty() && socket == 2)) {
      return std::nullopt;
    }
    return image;
  }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    std::size_t index = 0;
    if (slot == kCartSlot) {
      Cartridge cartridge;
      // The two TOSEC Chopper Rescue dumps have the same chips as MAME chopper.zip,
      // respectively in socket order 2,1,3 and 1,3,2. Restore 1,2,3 before decoding.
      if (image.size() == 18432) {
        const auto digest = sha1_hex(std::as_bytes(std::span(image)));
        if (digest == "fde339c8dbd44b3332e888cd24d3d492cf066b94") {
          std::rotate(image.begin(), image.begin() + 8192, image.begin() + 16384);
        } else if (digest == "037088f15830fdd43081edddc5d683318d67ee01") {
          std::rotate(image.begin() + 8192, image.begin() + 10240, image.end());
        }
      }
      if (laser_ && image.size() == kVdpWrite - kDiskRom && image.front() == 0xA2) {
        std::copy(image.begin(), image.end(), cartridge.bytes.begin());
        cartridge.dos = true;
      } else {
        crvision::map_cartridge(image, cartridge.bytes);
      }
      index = carts_.add(std::move(name), hash, std::move(cartridge));
    } else if (laser_ && slot == kDiskSlot) {
      constexpr int kDiskBytes = 40 * 14 * 256; // Laser DOS FORMAT, $17CD and $17F8
      if (image.size() != kDiskBytes) {
        throw std::runtime_error("Expected a 140 KB Laser 2001 disk image.");
      }
      auto disk = std::make_unique<devices::apple_disk::Image>(devices::apple_disk::Image::load(image, "laser2001"));
      index = disks_.add(std::move(name), hash, std::move(disk));
    } else if (slot == kTapeSlot) {
      index = tapes_.add(std::move(name), hash, devices::read_tape(image));
    } else {
      throw std::runtime_error("Unknown CreatiVision media slot.");
    }
    if (!current(slot)) {
      select(slot, index);
    }
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == kCartSlot) {
      carts_.set_current(index);
      dos_ = carts_.current() && carts_.current_entry()->value.dos;
      power_on();
    } else if (slot == kTapeSlot) {
      tapes_.set_current(index);
      load_tape();
    } else if (slot == kDiskSlot) {
      disks_.set_current(index);
      mount();
    }
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (current(slot) == index) {
      select(slot, std::nullopt);
    }
    if (slot == kCartSlot) {
      carts_.remove(index);
    } else if (slot == kDiskSlot) {
      disks_.remove(index);
    } else if (slot == kTapeSlot) {
      tapes_.remove(index);
      in_deck_ = tapes_.current();
    }
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (slot == kDiskSlot) {
      return disks_.names();
    }
    return slot == kCartSlot ? carts_.names() : tapes_.names();
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (slot == kDiskSlot) {
      return disks_.current();
    }
    return slot == kCartSlot ? carts_.current() : tapes_.current();
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != kTapeSlot || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == kTapeSlot && deck_.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
               : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == kDiskSlot && index < disks_.size()) {
      if (auto data = disks_.entries()[index].value->export_image()) {
        return Written{std::move(*data), "img"};
      }
    }
    if (slot != kTapeSlot || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }
  void tape_button(int b) {
    switch (b) {
    case 0:
      if (deck_.loaded() && deck_.position() == 0 && deck_.current_block() >= 0) {
        deck_.set_ear_level(deck_.blocks()[static_cast<std::size_t>(deck_.current_block())].initial_level);
      }
      deck_.play();
      break;
    case 1:
      deck_.stop();
      break;
    case 2:
      deck_.rewind();
      break;
    case 3:
      deck_.skip_block(true);
      break;
    case 4:
      deck_.skip_block(false);
      break;
    case 5:
      deck_.record_level(laser_ ? pia_.ca2() : (pia_.a_output() & 0x80) != 0, transport_.cycles_);
      deck_.record();
      break;
    default:
      break;
    }
  }

  void load_tape() {
    in_deck_ = tapes_.current();
    const auto* e = tapes_.current_entry();
    deck_.eject();
    if (e != nullptr) {
      deck_.load(e->value);
    }
  }
  // ---- TapeDeckStatus ----

  [[nodiscard]] std::size_t media_slot() const override { return kTapeSlot; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& b : deck_.blocks()) {
      std::string title;
      for (const auto& [k, v] : b.info) {
        if (k == devices::TapeInfo::Title) {
          title = v;
        }
      }
      out.push_back(title.empty() ? devices::tape_block_type_name(b.type) : title);
    }
    return out;
  }
  [[nodiscard]] double position_seconds() const override {
    return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] double length_seconds() const override {
    return static_cast<double>(deck_.length_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] bool tape_recording() const override { return deck_.recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  struct SystemBusDomain final : MemoryDomain {
    CreatiVision* machine_ = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return machine_->peek_bus(static_cast<std::uint16_t>(a));
    }
    void poke(std::uint64_t a, std::uint8_t v) override { machine_->poke_bus(static_cast<std::uint16_t>(a), v); }
  };
  struct VdpRegsDomain final : MemoryDomain {
    const CreatiVision* machine_ = nullptr;
    [[nodiscard]] std::string_view name() const override { return "VDP Registers"; }
    [[nodiscard]] std::uint64_t size() const override { return 9; }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return a < 8 ? machine_->vdp_.reg(static_cast<int>(a)) : machine_->vdp_.status();
    }
    void poke(std::uint64_t, std::uint8_t) override {}
  };

  [[nodiscard]] std::span<MemoryDomain* const> domains() override { return domains_; }
  [[nodiscard]] MemoryDomain* main_memory() override { return &ram_domain_; }

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = cpu_;
    return {{"A", c.A, 8}, {"X", c.X, 8}, {"Y", c.Y, 8}, {"S", c.S, 8}, {"P", c.P, 8}, {"PC", c.PC, 16}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& c = cpu_;
    const auto v8 = static_cast<std::uint8_t>(value);
    if (name == "A") {
      c.A = v8;
      return true;
    }
    if (name == "X") {
      c.X = v8;
      return true;
    }
    if (name == "Y") {
      c.Y = v8;
      return true;
    }
    if (name == "S") {
      c.S = v8;
      return true;
    }
    if (name == "P") {
      c.P = v8;
      return true;
    }
    if (name == "PC") {
      c.PC = static_cast<std::uint16_t>(value);
      return true;
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return cycles_; }
  [[nodiscard]] std::string cpu_name() const override { return "6502"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto d = devices::disassemble_m6502(static_cast<std::uint16_t>(address), peek_fn(), devices::M6502Variant::Nmos6502);
    return {std::move(d.text), d.length};
  }
  [[nodiscard]] std::string trace_header() const override {
    return "6502: PC, opcode, registers (A, X, Y, S, P), cycles, the VDP's line.dot";
  }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    trace_sink_ = std::move(sink);
    hook_cpu();
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_hook_ = std::move(hook);
    hook_cpu();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    hook_cpu();
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_hook_ = std::move(hook);
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_hook_ = std::move(hook);
    return true;
  }
  void hook_cpu() {
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      instruction_ = nullptr;
      return;
    }
    instruction_ = [this](std::uint16_t pc, bool interrupt) {
      if (trace_sink_) {
        if (interrupt) {
          trace_sink_({"====IRQ====", {}});
        }
        const auto& c = cpu_;
        const auto d = devices::disassemble_m6502(pc, peek_fn(), devices::M6502Variant::Nmos6502);
        std::string flags = "nv-bdizc";
        for (int i = 0; i < 8; ++i) {
          if ((c.P & (0x80 >> i)) != 0) {
            flags[static_cast<std::size_t>(i)] = static_cast<char>(flags[static_cast<std::size_t>(i)] - 32);
          }
        }
        char regs[112];
        std::snprintf(regs, sizeof regs, "A:%02X X:%02X Y:%02X S:%02X P:%s Cy:%llu Ln:%03d.%02d", c.A, c.X, c.Y, c.S,
                      flags.c_str(), static_cast<unsigned long long>(cycles_), vdp_.line(),
                      vdp_.line_dot());
        char at[8];
        std::snprintf(at, sizeof at, "$%04X", pc);
        trace_sink_({std::string(at) + "  " + d.text, regs});
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, 0x100u + cpu_.S, interrupt});
      }
    };
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek_fn() const {
    return [this](std::uint16_t a) { return peek_bus(a); };
  }
protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::DriveActivity:
      return laser_ ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::Printer:
      return static_cast<Printer*>(&printer_);
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(this);
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);
    default:
      return nullptr;
    }
  }

private:

  // Unlike the free-running CPU clock, this one stops while PA6 inhibits the motor.
  struct Transport final : devices::TapeHost {
    std::int64_t cycles_ = 0;
    [[nodiscard]] std::int64_t total_cycles() const override { return cycles_; }
  };

  std::string model_;
  bool laser_;
  int clock_;
  devices::M6502<CreatiVision> cpu_;
  devices::Mc6821 pia_;
  Tms9918 vdp_;
  devices::CrtMonitor monitor_;
  devices::Sn76489 sn_;
  devices::StereoSynth synth_;
  ParallelPrinter printer_;
  std::span<const std::int16_t> audio_;
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kWindow> expansion_{};
  std::array<std::uint8_t, 16384> rom_{};
  std::uint64_t cycles_ = 0;
  std::int64_t dot_ = 0;
  std::int64_t frame_end_ = 0;
  int fraction_ = 0;
  int busy_ = 0;
  FrameCounters counters_{};
  bool polled_ = false;
  ControllerDefinition controller_def_{"CreatiVision Controller"};
  crvision::Keyboard keyboard_;
  std::size_t btn_reset_ = 0;
  std::size_t btn_power_ = 0;
  bool power_held_ = false;
  std::vector<std::size_t> tape_buttons_;
  std::array<bool, 6> tape_held_{};
  bool accelerate_ = false;
  int playback_speed_ = 100;
  int phase_ = 0;
  Transport transport_;
  devices::TapeDeck deck_;
  std::vector<MediaSlot> media_slots_{{"cart", "Cartridge", {"bin", "rom", "cv"}},
                                     {"tape", "Cassette", {"wav", "csw"}}};
  struct Cartridge {
    std::array<std::uint8_t, kWindow> bytes{};
    bool dos = false;
  };
  MediaQueue<Cartridge> carts_;
  bool dos_ = false;
  devices::Disk2 disk_;
  MediaQueue<std::unique_ptr<devices::apple_disk::Image>> disks_;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain vram_domain_{"VRAM", vdp_.vram()};
  VdpRegsDomain vdp_regs_domain_;
  SystemBusDomain bus_domain_;
  std::array<MemoryDomain*, 4> domains_{&ram_domain_, &bus_domain_, &vram_domain_, &vdp_regs_domain_};
  bool interrupt_ = false;
  std::function<void(std::uint16_t, bool)> instruction_;
  std::function<void(std::uint64_t, bool)> ram_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_hook_;
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
};

class CreatiVisionFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "");
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"crvision",
                                "CreatiVision",
                                "VTech CreatiVision",
                                "CreatiVision and Laser 2001",
                                "Vitrine contributors",
                                "The VTech CreatiVision console and its relatives, including the Laser 2001 and Salora "
                                "Manager, with cartridges and BASIC.",
                                "VTech",
                                1982};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Rockwell 6502A, 2 MHz", "Texas Instruments TMS9929A", "Texas Instruments SN76489A", "1K",
         "cartridge, cassette"},
        {"japan", "", "Texas Instruments TMS9918A", "", "", ""},
        {"laser2001|manager", "", "", "", "16K", "cartridge, cassette, disk"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override {
    static const auto kSchema = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "Select the machine and its video standard.", "crvision",
                      {{"crvision", "CreatiVision"}, {"japan", "CreatiVision (Japan)"}, {"funvision", "FunVision"},
                       {"wizzard", "Wizzard"}, {"rameses", "Rameses"}, {"vz2000", "VZ 2000"},
                       {"mk2", "CreatiVision MK-II"}, {"laser2001", "Laser 2001"}, {"manager", "Salora Manager"}});
      schema.add_bool("accelerate_loaders", "Accelerate cassette loading",
                      "Skip complete passes through the BASIC cassette waiting loops.", true);
      schema.add_int("tape_speed", "Cassette playback speed (%)",
                     "Zero selects 100% for CreatiVision and 107% for Laser BASIC. Try a different speed if the "
                     "loader misses the start of a recording.", 0, 0, 150);
      return schema;
    }();
    return kSchema;
  }
  [[nodiscard]] const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSchema;
    return kSchema;
  }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"crvision.bios", "CreatiVision BIOS", false,
         {{"5ac620c529e4965efb5560fe824854a44c983757", 2048, "crvision_crvision.u20", KnownDump::Status::Ideal}}},
        {"crvision.funvision", "FunVision BIOS", false,
         {{"c280b20c8074ba9abb4be4338b538361dfae517f", 2048, "crvision_fnvision_funboot.rom", KnownDump::Status::Ideal}}},
        {"crvision.laser2001", "Laser 2001 BASIC", false,
         {{"c12e098c14ac0724869053df2b63277a3e413802", 16384, "lasr2001_laser2001.rom", KnownDump::Status::Ideal}}},
        {"crvision.manager01", "Salora Manager 01", false,
         {{"cd14ee74e787d24b76c166de484dae24206e219b", 8192, "manager_01", KnownDump::Status::Ideal}}},
        {"crvision.manager23", "Salora Manager 23", false,
         {{"467f5bcd62d0b4117c443e13373df8f3c45df7b2", 8192, "manager_23", KnownDump::Status::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<CreatiVision>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    return crvision::Keyboard::bindings();
  }
};

} // namespace

const emu::CoreFactory& crvision_factory() {
  static const CreatiVisionFactory factory;
  return factory;
}

} // namespace vitrine::cores
