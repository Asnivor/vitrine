// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The North Star Advantage (1981): a Z80 at 4 MHz with 64K, a green picture of 640 by 240 dots that the program draws
// itself, a keyboard with fifteen function keys and two 5.25-inch drives in one case. Its systems are North Star's
// DOS, CP/M and the Graphics Operating System.
//
// Memory is 16 pages of 16K, of which four registers choose what the processor sees:
//   0 to 3   RAM
//   8, 9     the picture's 20K: a column of 256 lines in each 256 bytes
//   12 to 15 the boot PROM
//
//   60 parity, 70 to 75 the slots' boards, 80 to 83 the disks, 90 the picture's first line, A0 to A3 the pages,
//   B0 puts the display flag out, C0 the non-maskable interrupt, D0 and E0 the status, F0 the control register
//
// From the Technical Manual (00464B). See docs/advantage.md.

#include "cores/advantage/advantage.h"

#include "cores/advantage/aux_processor.h"
#include "cores/advantage/disk_controller.h"
#include "cores/advantage/keyboard.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/sector_disk_slot.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "devices/cpu/z80/z80.h"
#include "devices/storage/floppy/controllers/northstar_mdsad/mdsad.h"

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
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;
using advantage::AuxProcessor;
using advantage::DiskController;

constexpr int kClockHz = 4'000'000;
constexpr int kLineCycles = 256;
constexpr int kWidth = 640;
constexpr int kHeight = 240;
constexpr int kColumns = kWidth / 8;
constexpr std::uint32_t kBlack = 0xFF000000;

constexpr std::size_t kPageSize = 0x4000;
constexpr std::size_t kRamSize = 0x10000;
constexpr std::size_t kVideoSize = 0x5000;
constexpr std::size_t kRomSize = 0x1000;
constexpr std::size_t kSecondVideoSize = 0x1000;

// The control register.
constexpr std::uint8_t kCommand = 0x07, kNotReset = 0x10, kBlank = 0x20, kSpeaker = 0x40, kDisplayInterrupt = 0x80;

constexpr std::uint8_t kCheckParity = 0x01; // of the parity register

constexpr int kBeepEdgesHz = 2 * 1920;
constexpr int kBeepEdges = kBeepEdgesHz / 2; // half a second
constexpr int kBeepLevel = 5000;
constexpr int kSpeakerLevel = 7000;

class Advantage;

struct Link {
  Advantage* machine_;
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

int lines_of(const SettingsValues& sync) { return sync.get_string("mains") == "50" ? 312 : 260; }

class Advantage final : public MachineBase,
                        private OnScreenKeyboard,
                        private DriveActivity,
                        private DiskInfo,
                        private DriveLight {
  friend struct Link;

public:
  explicit Advantage(const CoreCreateParams& params)
      : MachineBase("Advantage", kClockHz, lines_of(params.sync_settings) * kLineCycles), cpu_(Link{this}),
        keyboard_(controller_, advantage::keyboard_rows()),
        slots_{SectorDiskSlot({"disk1", "Disk drive 1", {"nsi"}}, disks_.drive(0).disk, devices::read_nsi,
                              devices::write_nsi),
               SectorDiskSlot({"disk2", "Disk drive 2", {"nsi"}}, disks_.drive(1).disk, devices::read_nsi,
                              devices::write_nsi)},
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    const std::string id = "advantage.rom_" + params.sync_settings.get_string("rom");
    const auto rom = params.firmware ? params.firmware(id) : std::nullopt;
    if (!rom || rom->size() != kRomSize) {
      throw std::runtime_error("The North Star Advantage needs its boot PROM (" + id + "): see the firmware manager.");
    }
    std::ranges::copy(*rom, rom_.begin());
    picture_.assign(static_cast<std::size_t>(kWidth) * kHeight, kBlack);
    for (SectorDiskSlot& slot : slots_) {
      bay_.attach(slot);
    }
    add_power_buttons();
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(video_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<DriveActivity>(*this);
    offer<DiskInfo>(*this);
    offer<DriveLight>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    sample(input);
    polled_ = true; // its keyboard has a processor of its own, which looks whether the program asks or not
    while (frame_cycle_ < frame_cycles_) {
      if (frame_cycle_ % kLineCycles == 0) {
        start_line(frame_cycle_ / kLineCycles);
      }
      if (clock_ >= held_until_) {
        cpu_.FlagI = aux_.interrupts() || (display_flag_ && (control_ & kDisplayInterrupt) != 0);
        cpu_.ExecuteOne();
      }
      advance_clock(1);
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {picture_.data(), kWidth, kHeight, kWidth, kWidth, kHeight * 2};
  }

  void put_settings(const SettingsValues& settings) override {
    ink_ = settings.get_string("screen") == "white" ? 0xFFE8ECE8 : 0xFF40FF60;
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("advantage", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("video", std::span(video_ram_));
      archive.sync_array("pages", std::span(pages_));
      archive.sync("control", control_);
      archive.sync("first_line", first_line_);
      archive.sync("scan_line", scan_line_);
      archive.sync("display_flag", display_flag_);
      archive.sync("nmi", nmi_);
      archive.sync("parity_checked", parity_checked_);
      archive.sync("held_until", held_until_);
      archive.sync("beep_start", beep_start_);
      archive.sync("beep_edge", beep_edge_);
      archive.sync("speaker", speaker_);
      archive.sync_array("picture", std::span(picture_));
      cpu_.sync_state(archive);
      aux_.sync_state(archive);
      for (SectorDiskSlot& slot : slots_) {
        slot.sync_state(archive);
      }
      disks_.sync_state(archive);
    });
  }

private:
  // ---- power and reset ----
  void power_on() override {
    ram_.fill(0);
    video_ram_.fill(0);
    pages_.fill(0);
    control_ = 0;
    first_line_ = scan_line_ = 0;
    display_flag_ = false;
    parity_checked_ = false;
    held_until_ = 0;
    beep_edge_ = kBeepEdges;
    aux_.power_on();
    disks_.reset();
    cpu_.Reset();
    cpu_.ResetLine();
    nmi_ = true;
  }
  // The button only interrupts, and the PROM is what the processor finds at the interrupt's address.
  void reset_line() override {
    nmi_ = true;
    cpu_.SetNonMaskableInterrupt(true);
  }
  void end_nmi() {
    nmi_ = false;
    cpu_.SetNonMaskableInterrupt(false);
  }

  // ---- time ----
  void sample(const InputFrame& input) {
    keyboard_.sample(input);
    AuxProcessor::Keys keys;
    for (std::size_t key = 0; key < keys.size(); ++key) {
      keys[key] = ((keyboard_.line(key / 8) >> (key % 8)) & 1) != 0;
    }
    aux_.set_keys(keys, clock_);
    if (aux_.take_reset()) {
      reset_line();
    }
  }

  void start_line(int line) {
    aux_.run_to(clock_);
    disks_.set_motors(aux_.motors());
    run_beep();
    if (line == 0) {
      scan_line_ = first_line_;
    }
    if (line < kHeight) {
      draw_line(line);
    } else if (line == kHeight) {
      display_flag_ = true;
    }
  }
  void draw_line(int line) {
    auto* at = picture_.data() + static_cast<std::ptrdiff_t>(line) * kWidth;
    if ((control_ & kBlank) != 0) {
      std::fill_n(at, kWidth, kBlack);
      return;
    }
    const auto row = static_cast<std::uint8_t>(scan_line_ + line);
    for (std::size_t column = 0; column < kColumns; ++column) {
      const int dots = video_ram_[column << 8 | row];
      for (int bit = 7; bit >= 0; --bit) {
        *at++ = ((dots >> bit) & 1) != 0 ? ink_ : kBlack;
      }
    }
  }

  // ---- sound ----
  void run_beep() {
    while (beep_edge_ < kBeepEdges && clock_ >= beep_start_ + beep_edge_ * std::int64_t{kClockHz} / kBeepEdgesHz) {
      const int level = (beep_edge_ & 1) == 0 ? kBeepLevel : -kBeepLevel;
      synth_.add_delta(sound_time(), level, level);
      ++beep_edge_;
    }
  }
  void set_speaker(bool on) {
    if (on != speaker_) {
      speaker_ = on;
      const int level = on ? kSpeakerLevel : -kSpeakerLevel;
      synth_.add_delta(sound_time(), level, level);
    }
  }

  // ---- memory ----
  // The register's bits 7, 2, 1 and 0 are the page's number.
  [[nodiscard]] static int page_of(std::uint8_t value) { return (value >> 4 & 8) | (value & 7); }
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    const int page = page_of(pages_[address / kPageSize]);
    const std::size_t at = address % kPageSize;
    if (nmi_ || page >= 12) { // while the interrupt stands, everything reads as the PROM
      return rom_[at % kRomSize];
    }
    if (page < 4) {
      return ram_[static_cast<std::size_t>(page) * kPageSize + at];
    }
    return page == 8 || page == 9 ? video_ram_[video_address(page, at)] : std::uint8_t{0xFF};
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    const int page = page_of(pages_[address / kPageSize]);
    const std::size_t at = address % kPageSize;
    if (page < 4) {
      ram_[static_cast<std::size_t>(page) * kPageSize + at] = value;
    } else if (page == 8 || page == 9) {
      video_ram_[video_address(page, at)] = value;
    }
  }
  [[nodiscard]] static std::size_t video_address(int page, std::size_t at) {
    return page == 8 ? at : kPageSize + at % kSecondVideoSize;
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t wait_for(const DiskController::Transfer& transfer) {
    held_until_ = std::max(held_until_, transfer.until);
    return transfer.value;
  }
  std::uint8_t read_port(std::uint8_t port) {
    switch (port >> 4) {
    case 0x6:
      // Bit 0: the parity's check is on, and has found no error. There never is one.
      return parity_checked_ ? 0xFF : 0xFE;
    case 0x8:
      switch (port & 3) {
      case 0:
        return wait_for(disks_.read(clock_));
      case 1:
        return wait_for(disks_.read_sync(clock_));
      case 2:
        disks_.end_read();
        return 0xFF;
      default:
        if (beep_edge_ >= kBeepEdges) {
          beep_start_ = clock_;
          beep_edge_ = 0;
        }
        return 0xFF;
      }
    case 0xB:
      display_flag_ = false;
      return 0xFF;
    case 0xC:
      end_nmi();
      return 0xFF;
    case 0xD:
      aux_.run_to(clock_);
      disks_.set_motors(aux_.motors());
      return aux_.status(disks_.sector(clock_));
    case 0xE: {
      // The manual has the NMI's bit the other way up. The PROM and CP/M wait for it to be 0, before the PROM clears
      // the interrupt: it is the button as it is held.
      constexpr std::uint8_t kKeyboard = 0x01, kNoBoard = 0x02, kDisplay = 0x04, kNmi = 0x08;
      return static_cast<std::uint8_t>((aux_.interrupts() ? kKeyboard : 0) | kNoBoard | (display_flag_ ? kDisplay : 0) |
                                       (reset_held_ ? kNmi : 0) | disks_.status(clock_));
    }
    default:
      return 0xFF; // the slots, which are empty
    }
  }

  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    switch (port >> 4) {
    case 0x6:
      parity_checked_ = (value & kCheckParity) != 0;
      break;
    case 0x8:
      switch (port & 3) {
      case 0:
        held_until_ = std::max(held_until_, disks_.write(value, clock_));
        break;
      case 1:
        disks_.write_control(value);
        break;
      case 2:
        disks_.begin_read(clock_);
        break;
      default:
        disks_.begin_write(clock_);
        break;
      }
      break;
    case 0x9:
      first_line_ = value;
      break;
    case 0xA:
      pages_[port & 3] = value;
      break;
    case 0xB:
      display_flag_ = false;
      break;
    case 0xC:
      end_nmi();
      break;
    case 0xF:
      write_control(value);
      break;
    default:
      break;
    }
  }
  void write_control(std::uint8_t value) {
    control_ = value;
    aux_.hold((value & kNotReset) == 0);
    if ((value & kNotReset) == 0) {
      disks_.reset();
    }
    aux_.command(value & kCommand, clock_);
    set_speaker((value & kSpeaker) != 0);
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"advantage"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    std::vector<std::string> lit;
    if (aux_.all_caps()) {
      lit.emplace_back("Key All Caps");
    }
    if (aux_.cursor_lock()) {
      lit.emplace_back("Key Cursor Lock");
    }
    return lit;
  }

  // ---- emu::DriveActivity, emu::DiskInfo and emu::DriveLight ----
  [[nodiscard]] std::vector<Drive> drives() const override {
    constexpr int kStepMilliseconds = 5;
    std::vector<Drive> list;
    for (std::size_t index = 0; index < DiskController::kDrives; ++index) {
      Drive shown;
      shown.kind = "5.25inch";
      shown.disk = slots_[index].disk() != nullptr;
      shown.motor = shown.disk && disks_.motors();
      shown.steps = disks_.drive(index).steps;
      shown.step_ms = kStepMilliseconds;
      list.push_back(shown);
    }
    return list;
  }
  [[nodiscard]] int disk_drives() const override { return static_cast<int>(DiskController::kDrives); }
  [[nodiscard]] Live disk_live(int drive) const override {
    const auto index = static_cast<std::size_t>(drive);
    return {disks_.drive(index).cylinder, slots_[index].disk() != nullptr && disks_.motors()};
  }
  [[nodiscard]] std::optional<Report> disk_report(int drive) const override {
    const SectorDiskSlot& slot = slots_[static_cast<std::size_t>(drive)];
    const int bytes = slot.disk() != nullptr ? slot.disk()->layout().sector_bytes : 0;
    return slot.report("10 hard sectors of " + std::to_string(bytes) + " bytes", 0, bytes);
  }
  [[nodiscard]] std::string drive_slot_id(int drive) const override {
    return slots_[static_cast<std::size_t>(drive)].slot().id;
  }
  [[nodiscard]] bool light_on() const override { return disks_.motors() && disks_.selected() >= 0; }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

  Cpu cpu_;
  MatrixKeyboard keyboard_;
  AuxProcessor aux_;
  DiskController disks_;
  std::array<SectorDiskSlot, DiskController::kDrives> slots_;
  SlotBay bay_;

  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kVideoSize> video_ram_{};
  std::array<std::uint8_t, 4> pages_{};
  std::vector<std::uint32_t> picture_;
  std::uint32_t ink_ = kBlack;

  std::uint8_t control_ = 0;
  std::uint8_t first_line_ = 0;
  std::uint8_t scan_line_ = 0; // the register's value when the picture began
  bool display_flag_ = false;
  bool nmi_ = true;
  bool parity_checked_ = false;
  std::int64_t held_until_ = 0; // the processor waits for the disk
  std::int64_t beep_start_ = 0;
  int beep_edge_ = kBeepEdges;
  bool speaker_ = false;

  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>(ram_)};
  ByteSpanDomain video_domain_{"Video RAM", std::span<std::uint8_t>(video_ram_)};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>(rom_), false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->poke(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(static_cast<std::uint8_t>(port)); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  machine_->write_port(static_cast<std::uint8_t>(port), value);
}

class AdvantageFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"advantage",
                                "",
                                "North Star Advantage",
                                "Advantage",
                                "Vitrine contributors",
                                "A desktop computer of 1981 with its screen, its keyboard and two disk drives in one "
                                "case, whose programs draw everything in dots: CP/M, North Star's DOS and BASIC, and "
                                "its Graphics Operating System.",
                                "North Star Computers",
                                1981};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 4 MHz; Intel 8035 for the keyboard and the drives' motors",
         "discrete logic, 640x240 dots, green", "a beeper and a speaker that the program drives",
         "64K, 20K video, 4K ROM", "two 5.25\" hard-sectored floppy disks"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("rom", "Boot PROM", "The later one looks for a disk by itself after it has tested the machine.",
                      "b", {{"b", "Revision B"}, {"a", "Revision A"}});
      schema.add_enum("mains", "Mains frequency", "The picture keeps step with it.", "60",
                      {{"60", "60 Hz"}, {"50", "50 Hz"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_enum("screen", "Screen", "Its screen was green.", "green", {{"green", "Green"}, {"white", "White"}});
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware{
        {"advantage.rom_b",
         "Advantage boot PROM, revision B",
         true,
         {{"1acabc66709b236fb94951a40d20f55bed9adfdd", kRomSize, "Advantage boot PROM, revision B"}}},
        {"advantage.rom_a",
         "Advantage boot PROM, revision A",
         false,
         {{"4b7134b589d13c4de7081fc7da648a66613e1288", kRomSize, "Advantage boot PROM, revision A"}}}};
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(advantage::keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Advantage>(params);
  }
};

} // namespace

const emu::CoreFactory& advantage_factory() {
  static const AdvantageFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
