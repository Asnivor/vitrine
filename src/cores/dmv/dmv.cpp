// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/ncr/dmv.cpp, src/devices/bus/dmv/k230.cpp, ram.cpp (BSD-3-Clause, copyright-holders
//               Sandro Ronco): the ports, the status port's bits and how the banks of memory are chosen

// The NCR Decision Mate V of 1983: a desktop computer with a Z80A and 64K on the main board, a uPD7220 with its own
// memory for a picture of 640 by 400, two 5.25-inch drives behind a uPD765 and an 8237, and a keyboard with a processor
// of its own. Modules in the slots at the back add memory, up to 512K, and a second processor: the K230's 8088 runs
// CP/M-86 and MS-DOS, the Z80 handing the whole machine over. docs/dmv.md has the details.
//
// Nothing interrupts the Z80 on the main board: its programs ask the status port.

#include "cores/dmv/dmv.h"

#include "cores/cpm/cpm_machine.h"
#include "cores/dmv/card8088.h"
#include "cores/dmv/keyboard.h"
#include "cores/dmv/video.h"
#include "cores/shared/matrix_keyboard.h"
#include "devices/io/i8237/i8237.h"
#include "devices/io/i8253/i8253.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/pc/pc_formats.h"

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

constexpr std::int64_t kCpuHz = 4'000'000;                           // 24 MHz / 6
constexpr std::int64_t kLongestFrame = 2 * dmv::Video::kFrameCycles; // the most a frame's sound has room for
constexpr std::int64_t kTimerCycles = 8;                             // of the CPU, in one of timer 2's clock: 500 kHz

constexpr std::size_t kBankSize = 0x10000;
constexpr std::size_t kRomSize = 0x2000;
constexpr int kBanks = 8;

constexpr int kBorderX = 16;
constexpr int kBorderY = 12;
constexpr int kViewWidth = dmv::Video::kWidth + 2 * kBorderX;
constexpr int kViewHeight = dmv::Video::kHeight + 2 * kBorderY;
constexpr std::uint32_t kOpaque = 0xFF000000;

// The drives hold 40 tracks on each of two sides.
constexpr devices::FloppyDriveProfile kDrive{40, 2, 300, 400, 6, 15};

// The 8237's channel for the floppy controller. Channel 2 is the uPD7220's, whose requests aren't modelled.
constexpr int kFloppyChannel = 3;
// The 8253's counters.
constexpr int kMotorTimer = 0;  // clocked 50 times a second: how long the drives turn after their last use
constexpr int kModuleTimer = 2; // clocked at 500 kHz: an interrupt for a 16-bit module

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The machine.", "dmv", {{"dmv", "NCR Decision Mate V"}});
    s.add_enum("video", "Video board",
               "The board and its monitor. The colour board has eight colours; the monochrome board's ROM is another.",
               "colour", {{"colour", "Colour"}, {"mono", "Monochrome"}});
    s.add_enum("rom", "ROM", "The version of the ROM that starts the machine.", "07",
               {{"07", "Version 07.00"}, {"06", "Version 06.00"}});
    s.add_enum("memory", "Memory",
               "The memory: 64K on the main board, and a module in slot 1 with the rest (K200, K202 or K208).", "256",
               {{"64", "64K"}, {"128", "128K"}, {"256", "256K"}, {"512", "512K"}});
    s.add_enum("processor", "16-bit processor",
               "The module in slot 7 with a second processor, for CP/M-86 and MS-DOS. It needs its own ROM.", "none",
               {{"none", "None"}, {"k230", "8088 (K230)"}});
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("phosphor", "Screen", "The colour of the monochrome monitor's phosphor.", "Green",
               {{"Green", "Green"}, {"White", "White"}, {"Amber", "Amber"}});
    s.add_int("speaker_volume", "Speaker", "The volume of the loudspeaker.", 50, 0, 100);
    return s;
  }();
  return schema;
}

std::vector<std::uint8_t> required_rom(const CoreCreateParams& params, const std::string& id, std::size_t size) {
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (!rom || rom->size() != size) {
    throw std::runtime_error("The machine needs its ROM \"" + id + "\": see the firmware manager");
  }
  return std::vector<std::uint8_t>(rom->begin(), rom->end());
}

[[nodiscard]] bool is_colour(const SettingsValues& settings) { return settings.get_string("video") == "colour"; }

// Each board has its own ROMs: "C" and "M" before the version on the screen.
[[nodiscard]] std::string rom_id(const SettingsValues& settings) {
  return std::string("dmv.rom-") + (is_colour(settings) ? "c" : "m") + settings.get_string("rom");
}

[[nodiscard]] int banks_fitted(const SettingsValues& settings) {
  const auto& memory = settings.get_string("memory");
  return memory == "512" ? 8 : memory == "256" ? 4 : memory == "128" ? 2 : 1;
}

// MS-DOS's and CP/M's disks alike have 512 bytes in a sector, eight or nine sectors on a track.
constexpr std::size_t kSectorSize = 512;
constexpr devices::DiskGeometry disk_geometry(int sectors) { return {40, 2, sectors, 512, 1, 80}; }
[[nodiscard]] int plain_sectors(std::size_t size) {
  for (const int sectors : {8, 9}) {
    if (size == static_cast<std::size_t>(40 * 2 * sectors) * kSectorSize) {
      return sectors;
    }
  }
  return 0;
}

class Dmv final : public cpm::CpmMachine<Dmv> {
  using Base = cpm::CpmMachine<Dmv>;

public:
  explicit Dmv(const CoreCreateParams& params)
      : Base("Decision Mate V Controller", static_cast<double>(kCpuHz), kDrive),
        rom_(required_rom(params, rom_id(params.sync_settings), kRomSize)),
        video_(is_colour(params.sync_settings), required_rom(params, "dmv.font", dmv::Video::kFontSize)),
        keyboard_(required_rom(params, "dmv.controller", dmv::Keyboard::kRomSize),
                  required_rom(params, "dmv.keyboard", dmv::Keyboard::kRomSize)),
        keys_(controller_def_, dmv::keyboard_rows()) {
    ram_.resize(static_cast<std::size_t>(banks_fitted(params.sync_settings)) * kBankSize);
    if (params.sync_settings.get_string("processor") == "k230") {
      card_ = std::make_unique<Card>(*this, required_rom(params, "dmv.k230", Card::kRomSize));
    }
    pixels_.assign(static_cast<std::size_t>(kViewWidth) * kViewHeight, kOpaque);
    add_power_buttons();
    add_floppy_slots(2, {"td0", "imd", "cqm", "cqi", "dsk", "img", "ima", "hfe", "scp", "mfi", "d88"});

    fdc_.configure_timing(kCpuHz);
    fdc_.drives = {&drives_[0], &drives_[1], nullptr, nullptr};
    keyboard_.set_speaker_listener(&Dmv::speaker_changed, this);
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----
  [[nodiscard]] VideoView video() const override {
    // the picture fills a 4:3 screen of 640 by 480
    constexpr int kShownHeight = kViewHeight * 480 / dmv::Video::kHeight;
    return VideoView{pixels_.data(), kViewWidth, kViewHeight, kViewWidth, kViewWidth, kShownHeight};
  }
  [[nodiscard]] Rational refresh_rate() const override { return dmv::Video::refresh_rate(); }
  void put_settings(const SettingsValues& settings) override {
    constexpr std::uint32_t kGreen = 0xFF40FF60;
    constexpr std::uint32_t kWhite = 0xFFE8F0FF;
    constexpr std::uint32_t kAmber = 0xFFFFB000;
    const auto& phosphor = settings.get_string("phosphor");
    video_.set_phosphor(phosphor == "White" ? kWhite : phosphor == "Amber" ? kAmber : kGreen);
    speaker_.set_volume(static_cast<int>(settings.get_int("speaker_volume")));
  }
  void sync_state(StateArchive& ar) override {
    ar.section("dmv", 1, [&] {
      sync_common(ar);
      ar.section("machine", 1, [&] {
        ar.sync("rom_in", rom_in_);
        ar.sync("bank", bank_);
        ar.sync("to_16_bit", to_16_bit_);
        ar.sync("lamps", lamps_);
        ar.sync("motors_off", motors_off_);
        ar.sync("ticks", ticks_);
        ar.sync("floppy_time", floppy_time_);
        ar.sync("dma_time", dma_time_);
        ar.sync("bus_held", bus_held_);
        ar.sync_array("ram", std::span(ram_));
      });
      video_.sync_state(ar);
      keyboard_.sync_state(ar);
      speaker_.sync_state(ar);
      timer_.sync_state(ar);
      dma_.sync_state(ar);
      fdc_.sync_state(ar);
      if (card_) {
        card_->sync_state(ar);
      }
      sync_disks(ar);
    });
  }

  // ---- the bus ----
  std::uint8_t fetch(std::uint16_t address) { return peek_bus(address); }
  std::uint8_t read(std::uint16_t address) { return peek_bus(address); }
  void write(std::uint16_t address, std::uint8_t value) { bank_write(bank_, address, value); }
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const { return bank_read(bank_, address); }
  void poke_bus(std::uint16_t address, std::uint8_t value) { write(address, value); }

  std::uint8_t in(std::uint16_t port) {
    const auto time = now();
    catch_up(time);
    const auto value = read_port(port & 0xFF, time);
    next_sync_ = time;
    return value;
  }
  void out(std::uint16_t port, std::uint8_t value) {
    const auto time = now();
    catch_up(time);
    write_port(port & 0xFF, value, time);
    next_sync_ = time;
  }
  std::uint8_t acknowledge() { return 0xFF; }

  // Whether the Z80 stands still for this cycle. While the 8088 has the machine, its next instruction runs here.
  [[nodiscard]] bool bus_taken() {
    if (card_ && card_->running()) {
      const auto least = now() + 1; // before the step, which moves now()
      const auto end = std::max(card_->step(), least);
      cpu_.TotalExecutedCycles += end - now() - 1; // the caller counts one
      if (frame_done_) {
        next_sync_ = now();
      }
      return true;
    }
    return to_16_bit_ || bus_held_;
  }
  void catch_up_disks() { run_floppy(now()); }

  // Everything beside the CPU up to now.
  void sync() {
    const auto time = now();
    catch_up(time);
    next_sync_ = next_event(time);
  }

  // ---- the 8088 module (cores/dmv/card8088.h): each 64K of its addresses is a bank ----
  // The ROM is over its first 8K only, not over each bank's as for the Z80.
  [[nodiscard]] std::uint8_t card_memory_read(std::uint32_t address) const {
    if (rom_in_ && address < kRomSize) {
      return rom_[address];
    }
    return address < ram_.size() ? ram_[address] : std::uint8_t{0xFF};
  }
  void card_memory_write(std::uint32_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    }
  }
  std::uint8_t card_in(std::uint16_t port) { return in(port); }
  void card_out(std::uint16_t port, std::uint8_t value) { out(port, value); }
  [[nodiscard]] bool bus_held() const { return bus_held_; }
  void run_devices(std::int64_t time) {
    cpu_.TotalExecutedCycles += std::max<std::int64_t>(time - now(), 0);
    sync();
  }
  [[nodiscard]] std::int64_t next_device_event() const { return next_sync_; }

  // ---- the DMA controller's bus (devices/io/i8237/i8237.h): the memory is the bank that is in ----
  std::uint8_t dma_memory_read(int /*channel*/, std::uint16_t address) { return peek_bus(address); }
  void dma_memory_write(int /*channel*/, std::uint16_t address, std::uint8_t value) { write(address, value); }
  std::uint8_t dma_device_read(int channel) {
    if (channel != kFloppyChannel) {
      return 0xFF;
    }
    const auto value = fdc_.dma_read();
    request_dma();
    return value;
  }
  void dma_device_verify(int channel) { static_cast<void>(dma_device_read(channel)); }
  void dma_device_write(int channel, std::uint8_t value) {
    if (channel == kFloppyChannel) {
      fdc_.dma_write(value);
      request_dma();
    }
  }
  // The end of the count is the floppy controller's TC, while its channel is the one served.
  void dma_end(int channel) {
    if (channel == kFloppyChannel) {
      fdc_.terminal_count();
    }
  }

private:
  using Card = dmv::Card8088<Dmv>;

  // ---- memory ----
  // The first 8K of every bank is the ROM while it is in; a write goes to the memory under it. Bank 0 is the main
  // board's 64K, and the others the module's in slot 1.
  [[nodiscard]] std::uint8_t bank_read(int bank, std::uint16_t address) const {
    if (rom_in_ && address < kRomSize) {
      return rom_[address];
    }
    const std::size_t at = static_cast<std::size_t>(bank) * kBankSize + address;
    return at < ram_.size() ? ram_[at] : std::uint8_t{0xFF};
  }
  void bank_write(int bank, std::uint16_t address, std::uint8_t value) {
    const std::size_t at = static_cast<std::size_t>(bank) * kBankSize + address;
    if (at < ram_.size()) {
      ram_[at] = value;
    }
  }

  // ---- ports ----
  std::uint8_t read_port(int port, std::int64_t time) {
    switch (port >> 4) {
    case 0x1:
      switch (port) {
      case 0x10:
        rom_in_ = false;
        return 0;
      case 0x11:
        rom_in_ = true;
        return 0;
      case 0x13:
        return status();
      default:
        return 0xFF;
      }
    case 0x2:
      return dma_.read(port & 15);
    case 0x4:
      polled_ = true;
      return port < 0x42 ? keyboard_.read((port & 1) != 0) : std::uint8_t{0xFF};
    case 0x5:
      if (port == 0x50) {
        return fdc_.read_status();
      }
      return port == 0x51 ? fdc_.read_data() : std::uint8_t{0xFF};
    case 0x8:
      return port < 0x84 ? timer_.read(port & 3) : std::uint8_t{0xFF};
    case 0xA:
      return port < 0xA2 ? video_.read(port, time) : std::uint8_t{0xFF};
    default: // the slots' ports among them: 30 to 3F, 60 to 7F, B0 to CF
      return 0xFF;
    }
  }

  void write_port(int port, std::uint8_t value, std::int64_t time) {
    switch (port >> 4) {
    case 0x0:
      if (port == 0x00) {
        lamps_ = value; // the eight lamps at the back, which show where the self-test stopped; a 0 lights one
      }
      break;
    case 0x1:
      switch (port) {
      case 0x10:
        rom_in_ = false;
        break;
      case 0x11:
        rom_in_ = true;
        break;
      case 0x12:
        fdc_.terminal_count();
        break;
      case 0x14: // the motors start, and the time they have left starts again
        timer_.gate(kMotorTimer, true);
        timer_.gate(kMotorTimer, false);
        set_motors(true);
        break;
      default:
        break;
      }
      break;
    case 0x2:
      dma_.write(port & 15, value);
      break;
    case 0x4:
      if (port < 0x42) {
        keyboard_.write((port & 1) != 0, value);
      }
      break;
    case 0x5:
      if (port == 0x51) {
        fdc_.write_data(value);
      }
      break;
    case 0x8:
      if (port < 0x84) {
        timer_.write(port & 3, value);
      }
      break;
    case 0xA:
      if (port < 0xA2) {
        video_.write(port, value, time);
      }
      break;
    case 0xD:
      // Any write to D0-D7 passes the machine from one processor to the other.
      if (port < 0xD8) {
        to_16_bit_ = !to_16_bit_;
        if (card_) {
          card_->set_running(to_16_bit_, time);
        }
      }
      break;
    case 0xE:
      if (port < 0xE8) {
        bank_ = port & 7; // the port's number is the bank
      }
      break;
    default:
      break;
    }
  }

  // Port 13. Bit 0: the motors are off; 1: no 16-bit processor; 2: drive A is ready; 3: the floppy controller's
  // interrupt; 7: the index hole. Bits 4 to 6 are the slots' interrupt lines, and nothing here drives them.
  [[nodiscard]] std::uint8_t status() const {
    int value = 0;
    if (motors_off_) {
      value |= 0x01;
    }
    if (!card_) {
      value |= 0x02;
    }
    if (drives_[0].ready()) {
      value |= 0x04;
    }
    if (fdc_.int_pending()) {
      value |= 0x08;
    }
    if (drives_[0].index() || drives_[1].index()) {
      value |= 0x80;
    }
    return static_cast<std::uint8_t>(value);
  }

  // ---- time ----
  void catch_up(std::int64_t time) {
    if (video_.run_to(time)) {
      finish_picture();
    }
    if (!frame_done_ && time - frame_base_ > kLongestFrame) {
      finish_picture();
    }
    keyboard_.run_to(time);
    run_timer(time);
    run_floppy(time);
  }
  [[nodiscard]] std::int64_t next_event(std::int64_t time) const {
    constexpr std::int64_t kDiskStep = 32; // a byte passes every 128 cycles
    if (dma_.active()) {
      return time + 1;
    }
    auto next = video_.next_line_at();
    if (!motors_off_) {
      next = std::min(next, time + kDiskStep);
    }
    return std::max(next, time + 1);
  }

  // Counter 2 counts at 500 kHz; its output is an interrupt for a module that has a controller for it, and the K230
  // has none.
  void run_timer(std::int64_t time) {
    const std::int64_t end = time / kTimerCycles;
    if (end > ticks_) {
      timer_.clock(kModuleTimer, static_cast<int>(end - ticks_));
      ticks_ = end;
    }
  }

  // ---- the disks ----
  void set_motors(bool on) {
    motors_off_ = !on;
    for (auto& drive : drives_) {
      drive.motor_on = on;
    }
  }
  void request_dma() { dma_.set_dreq(kFloppyChannel, fdc_.data_request()); }
  void run_floppy(std::int64_t time) {
    if (floppy_time_ < time) {
      fdc_.clock(static_cast<int>(time - floppy_time_));
      floppy_time_ = time;
    }
    request_dma();
    while (dma_time_ < time && dma_.active()) {
      dma_.set_hlda(dma_.hrq());
      dma_.clock(*this);
      ++dma_time_;
    }
    dma_time_ = time;
    bus_held_ = dma_.active() && dma_.hrq();
  }

  // ---- the loudspeaker, on a pin of the keyboard's controller ----
  static void speaker_changed(void* context, bool level, std::int64_t time) {
    auto& machine = *static_cast<Dmv*>(context);
    const auto at = std::clamp<std::int64_t>(time - machine.frame_base_, 0, machine.audio_time());
    machine.speaker_.set_level(machine.synth_, static_cast<std::uint32_t>(at), level);
  }

  // ---- the picture ----
  void finish_picture() {
    std::ranges::fill(pixels_, kOpaque);
    const auto picture = video_.pixels();
    for (int y = 0; y < dmv::Video::kHeight; ++y) {
      const auto row = picture.subspan(static_cast<std::size_t>(y) * dmv::Video::kWidth, dmv::Video::kWidth);
      std::ranges::copy(row, pixels_.begin() + static_cast<std::ptrdiff_t>(y + kBorderY) * kViewWidth + kBorderX);
    }
    frame_done_ = true;
    // Counter 0 is clocked once a picture. The ROM sets it to strobe 838 pictures after its gate rose, which a write
    // to port 14 does: the drives stop 16 seconds after they were last used.
    if (timer_.clock(kMotorTimer) != 0) {
      set_motors(false);
    }
  }

  // ---- CpmMachine's ----
  void power_on() override {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    std::ranges::fill(video_.memory(), std::uint8_t{0});
    timer_.reset();
    reset_machine();
  }
  void reset_button(bool down) override {
    if (down) {
      reset_machine();
    }
  }
  void reset_machine() {
    const auto time = now();
    catch_up(time);
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    rom_in_ = true;
    bank_ = 0;
    to_16_bit_ = false;
    lamps_ = 0;
    if (card_) {
      card_->reset();
    }
    timer_.gate(kMotorTimer, false);
    timer_.gate(1, true);
    timer_.gate(kModuleTimer, true);
    dma_.reset();
    bus_held_ = false;
    video_.reset();
    fdc_.reset();
    keyboard_.reset(time);
    set_motors(false);
    next_sync_ = time;
  }

  void read_controls(const InputFrame& input) override {
    keys_.sample(input);
    for (std::size_t line = 0; line < dmv::Keyboard::kSwitchLine; ++line) {
      keyboard_.set_line(line, static_cast<std::uint8_t>(keys_.line(line) & 0xFF));
    }
    keyboard_.set_line(dmv::Keyboard::kSwitchLine, 0); // the language: US English
  }

  [[nodiscard]] devices::FluxDisk load_floppy(std::span<const std::uint8_t> image,
                                              const std::string& /*name*/) const override {
    if (const int sectors = plain_sectors(image.size()); sectors != 0) {
      return devices::flux_from_pc_sectors(image, disk_geometry(sectors));
    }
    return devices::load_pc_disk(image).disk;
  }
  [[nodiscard]] std::optional<Written> write_floppy(const devices::FluxDisk& disk,
                                                    const std::string& name) const override {
    auto file = devices::write_disk_image(disk, name, "imd");
    if (!file) {
      return std::nullopt;
    }
    return Written{std::move(file->image), std::move(file->extension), file->converted, std::move(file->note)};
  }

  void more_registers(std::vector<RegisterValue>& out) const override {
    out.push_back({"Bank", static_cast<std::uint64_t>(bank_), 8});
    out.push_back({"Lamps", lamps_, 8});
  }
  void list_domains(std::vector<MemoryDomain*>& out) override {
    ram_domain_.rebind(ram_);
    video_domain_.rebind(video_.memory());
    rom_domain_.rebind(rom_);
    out.insert(out.end(), {&ram_domain_, &video_domain_, &rom_domain_});
    if (card_) {
      out.push_back(&card_->unit().bus_domain());
    }
  }

  [[nodiscard]] void* query_service(ServiceId id) override {
    if (card_ && card_->running()) { // the debugger gets the processor that runs as it opens
      switch (id) {
      case ServiceId::Debuggable:
        return static_cast<Debuggable*>(&card_->unit());
      case ServiceId::Disassembler:
        return static_cast<Disassembler*>(&card_->unit());
      case ServiceId::Tracer:
        return static_cast<Tracer*>(&card_->unit());
      case ServiceId::ExecHooks:
        return static_cast<ExecHooks*>(&card_->unit());
      default:
        break;
      }
    }
    return Base::query_service(id);
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keys_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"dmv"}; }

  std::vector<std::uint8_t> rom_;
  dmv::Video video_;
  dmv::Keyboard keyboard_;
  MatrixKeyboard keys_;
  std::unique_ptr<Card> card_; // the 8088 module
  devices::OneBitBeeper speaker_{"speaker"};
  devices::I8253 timer_;
  devices::I8237A<> dma_;
  devices::Upd765 fdc_;

  std::vector<std::uint8_t> ram_;
  bool rom_in_ = true;
  int bank_ = 0;
  bool to_16_bit_ = false; // the 16-bit processor has the machine
  std::uint8_t lamps_ = 0;
  bool motors_off_ = true;

  std::int64_t ticks_ = 0; // of timer 2's clock
  std::int64_t floppy_time_ = 0;
  std::int64_t dma_time_ = 0;
  bool bus_held_ = false;

  std::vector<std::uint32_t> pixels_;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain video_domain_{"Video RAM", {}};
  ByteSpanDomain rom_domain_{"ROM", {}, false};
};

class DmvFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    std::vector<MachinePreset> presets;
    presets.push_back({"dmv",
                       "NCR Decision Mate V",
                       "The Decision Mate V with the colour board and 256K: CP/M-80.",
                       {{"model", SettingValue(std::string("dmv"))}, {"video", SettingValue(std::string("colour"))}}});
    presets.push_back({"dmv-mono",
                       "NCR Decision Mate V (monochrome)",
                       "The Decision Mate V with the monochrome board and its green screen.",
                       {{"model", SettingValue(std::string("dmv"))}, {"video", SettingValue(std::string("mono"))}}});
    presets.push_back({"dmv-16",
                       "NCR Decision Mate V with an 8088",
                       "The Decision Mate V with the K230 module and 512K: CP/M-86 and MS-DOS too.",
                       {{"model", SettingValue(std::string("dmv"))},
                        {"processor", SettingValue(std::string("k230"))},
                        {"memory", SettingValue(std::string("512"))}}});
    return presets;
  }
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"dmv",
                                "NCR Decision Mate V",
                                "DMV",
                                "NCR Decision Mate V",
                                "Vitrine contributors",
                                "NCR's desktop computer of 1983: a Z80 for CP/M, a picture of 640 by 400 in eight "
                                "colours, and an 8088 in a module for CP/M-86 and MS-DOS.",
                                "NCR",
                                1983};
    return kInfo;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"dmv", "Zilog Z80A, 4 MHz; Intel 8088, 5 MHz, in a module", "NEC uPD7220, 640 by 400, eight colours",
         "Speaker", "64K to 512K", "Two 5.25-inch disk drives (uPD765A)"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"dmv.rom-c07",
         "Decision Mate V ROM for the colour board, C.07.00",
         true,
         {{"0c7dd37704db4799e340cc836f887cd543e5c964", 8192, "dmv_mb_rom_33610.bin", S::Ideal}}},
        {"dmv.font",
         "Decision Mate V character ROM",
         true,
         {{"20ff4fc48e55eaf5131f6573fff93e7f97d2f45d", 2048, "76161.bin", S::Ideal}}},
        {"dmv.controller",
         "Decision Mate V keyboard controller (8741 on the main board)",
         true,
         {{"2c8251d6c8df9f507e11bf920869657f4d074db1", 1024, "dmv_mb_8741_32678.bin", S::Ideal}}},
        {"dmv.keyboard",
         "Decision Mate V keyboard (8741)",
         true,
         {{"ed09048ef03c602dba17ad6fcfe125c082c9bb17", 1024, "dmv_kbmcu.bin", S::Ideal}}},
        {"dmv.rom-c06",
         "Decision Mate V ROM for the colour board, C.06.00",
         false,
         {{"e3a05e43aa1b09f0a857b8d54b00bcd321215bf6", 8192, "dmv_mb_rom_32838.bin", S::Ideal}}},
        {"dmv.rom-m07",
         "Decision Mate V ROM for the monochrome board, M.07.00",
         false,
         {{"57bef9cc6379dea5730bc1477e8896508e00a349", 8192, "dmv_mb_rom_33609.bin", S::Ideal}}},
        {"dmv.rom-m06",
         "Decision Mate V ROM for the monochrome board, M.06.00",
         false,
         {{"8d5dd9c1e66c96fcca271b6f673d6a0e784acb33", 8192, "dmv_mb_rom_32676.bin", S::Ideal}}},
        {"dmv.k230",
         "K230 module's ROM for its 8088",
         false,
         {{"4f50ef25008851ae6f0c670f19d63f4e61249581", 4096, "dmv_int_8088_32167.bin", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Dmv>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(dmv::keyboard_rows());
    bindings["Reset"] = "Ctrl+Pause";
    return bindings;
  }
};

} // namespace

const CoreFactory& dmv_factory() {
  static const DmvFactory factory;
  return factory;
}

} // namespace vitrine::cores
