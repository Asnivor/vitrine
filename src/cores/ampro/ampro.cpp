// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Robbbert
// Derived from: MAME @ db241df3f0 src/mame/ampro/ampro.cpp (the port map and the chips' wiring)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// Ampro's Little Board of 1984 and its Plus, with a SCSI port: a CP/M computer that is screwed to a disk drive.
// docs/ampro.md has the details.
//
// A Z80A, 64K, a DART, a CTC, a WD1772 and, on the Plus, an NCR 5380. It has no screen or keyboard: a terminal of our
// own is on the first serial port.

#include "cores/ampro/ampro.h"

#include "common/least.h"
#include "cores/cpm/daisy_chain.h"
#include "cores/cpm/hard_disk_machine.h"
#include "cores/cpm/mono_screen.h"
#include "cores/shared/terminal_keyboard.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/storage/ata/ata_device.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"
#include "devices/storage/scsi/bus_disk/scsi_bus_disk.h"
#include "devices/storage/scsi/ncr5380/ncr5380.h"
#include "devices/terminal/ascii_terminal/ascii_terminal.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using devices::AsciiTerminal;

constexpr std::int64_t kCpuHz = 4'000'000;
constexpr std::int64_t kFrameCycles = 66'667; // the terminal's: 60 a second
constexpr std::size_t kRamSize = 0x10000;
constexpr std::size_t kRomSize = 0x1000;

constexpr devices::FloppyDriveProfile kDrive40{40, 2, 300, 400, 6, 15};
constexpr devices::FloppyDriveProfile kDrive80{80, 2, 300, 400, 3, 15};

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The board.", "plus",
               {{"plus", "Little Board/Plus (with a SCSI port)"}, {"little", "Little Board"}});
    s.add_enum("rom", "ROM", "The program in the board's ROM.", "auto",
               {{"auto", "The board's own"},
                {"boot", "Boot ROM 2.0 (floppy)"},
                {"scsi", "SCSI Boot ROM 1.2 (hard disk, then floppy)"},
                {"monitor", "Monitor 2.1"}});
    s.add_enum("drives", "Disk drives", "What the drives write.", "40",
               {{"40", "40 tracks (400K)"}, {"80", "80 tracks (800K)"}});
    s.add_enum("terminal", "Terminal", "Whose codes the terminal takes.", "televideo",
               {{"televideo", "TeleVideo 920"}, {"adm3a", "Lear Siegler ADM-3A"}, {"vt52", "DEC VT52"}});
    s.add_enum("printer", "Printer", "Where a printer is. What it prints is kept in a file.", "parallel",
               {{"none", "None"}, {"parallel", "Parallel port"}, {"serial", "Second serial port"}});
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    cpm::add_phosphor_setting(s, "Green");
    s.add_int("bell_volume", "Terminal's bell", "The volume of the terminal's bell.", 50, 0, 100);
    return s;
  }();
  return schema;
}

std::string rom_id(const SettingsValues& sync) {
  const auto& rom = sync.get_string("rom");
  if (rom == "auto") {
    return sync.get_string("model") == "plus" ? "ampro.scsi" : "ampro.boot";
  }
  return "ampro." + rom;
}

std::vector<std::uint8_t> required_rom(const CoreCreateParams& params, const std::string& id) {
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (!rom || rom->size() != kRomSize) {
    throw std::runtime_error("The Ampro needs its ROM \"" + id + "\": see the firmware manager");
  }
  return std::vector<std::uint8_t>(rom->begin(), rom->end());
}

AsciiTerminal::Type terminal_type(const std::string& name) {
  return name == "adm3a"  ? AsciiTerminal::Type::kAdm3a
         : name == "vt52" ? AsciiTerminal::Type::kVt52
                          : AsciiTerminal::Type::kTelevideo;
}

class Ampro final : public cpm::HardDiskMachine<Ampro, devices::AtaImage> {
  using Base = cpm::HardDiskMachine<Ampro, devices::AtaImage>;

public:
  explicit Ampro(const CoreCreateParams& params)
      : Base("Ampro Controller", static_cast<double>(kCpuHz),
             params.sync_settings.get_string("drives") == "80" ? kDrive80 : kDrive40),
        scsi_fitted_(params.sync_settings.get_string("model") == "plus"),
        rom_(required_rom(params, rom_id(params.sync_settings))), keyboard_(controller_def_),
        terminal_(terminal_type(params.sync_settings.get_string("terminal"))) {
    add_power_buttons();
    add_floppy_slots(2, {"imd", "td0", "dsk", "img", "hfe", "scp", "mfi", "com"});
    if (scsi_fitted_) {
      add_hard_disk_slot({"hdd", "hdf", "img"});
      scsi_.connect(0, &hard_disk_);
    }
    const auto& printer = params.sync_settings.get_string("printer");
    parallel_printer_ = printer == "parallel";
    serial_printer_ = printer == "serial";
    has_printer_ = parallel_printer_ || serial_printer_;
    fdc_.drives = {&drives_[0], &drives_[1]};
    fdc_.set_type1_commit_us(kShortestCommandUs);
    fdc_.configure_timing(kCpuHz);
    timers_.set_zero_count_listener(&Ampro::timer_ended, this);
    serial_.set_transmit_listener(&Ampro::character_sent, this);
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----
  [[nodiscard]] VideoView video() const override { return screen_.view(); }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(kCpuHz), static_cast<std::uint64_t>(kFrameCycles)};
  }
  void put_settings(const SettingsValues& settings) override {
    screen_.set_phosphor(settings.get_string("phosphor"));
    bell_.set_volume(static_cast<int>(settings.get_int("bell_volume")));
  }
  void sync_state(StateArchive& ar) override {
    ar.section("ampro", 1, [&] {
      sync_common(ar);
      ar.section("machine", 1, [&] {
        ar.sync("control", control_);
        ar.sync("printer_data", printer_data_);
        ar.sync("strobe", strobe_);
        ar.sync("reti_watch", reti_.last());
        ar.sync("frame_at", frame_at_);
        ar.sync("floppy_time", floppy_time_);
        ar.sync("receive_at", receive_at_);
        ar.sync("frames", frames_);
        ar.sync_array("ram", std::span(ram_));
      });
      keyboard_.sync_state(ar);
      terminal_.sync_state(ar);
      bell_.sync_state(ar);
      timers_.sync_state(ar);
      serial_.sync_state(ar);
      fdc_.sync_state(ar);
      sync_disks(ar);
      ar.section("scsi", 1, [&] {
        sync_hard_disks(ar);
        scsi_.sync_state(ar);
        hard_disk_.sync_state(ar);
      });
    });
  }

  // ---- the bus ----
  std::uint8_t fetch(std::uint16_t address) {
    const auto opcode = peek_bus(address);
    if (reti_.fetched(opcode)) {
      cpm::daisy_reti(timers_, serial_);
      next_sync_ = now();
    }
    return opcode;
  }
  std::uint8_t read(std::uint16_t address) { return peek_bus(address); }
  void write(std::uint16_t address, std::uint8_t value) { ram_[address] = value; }
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const {
    return address < kRomSize && (control_ & kRomOut) == 0 ? rom_[address] : ram_[address];
  }
  void poke_bus(std::uint16_t address, std::uint8_t value) { write(address, value); }

  std::uint8_t in(std::uint16_t port) {
    const auto time = now();
    next_sync_ = time;
    switch ((port & 0xFF) >> 4) {
    case 0x2:
      return read_scsi(port & 15, time);
    case 0x4:
    case 0x5:
    case 0x6:
    case 0x7:
      return timers_.read(port >> 4 & 3, time);
    case 0x8:
      catch_up(time);
      polled_ = polled_ || (port & 8) == 0; // the terminal's channel
      return serial_.read(port >> 3 & 1, (port & 4) != 0);
    case 0xC:
      catch_up(time);
      return (port & 4) != 0 ? fdc_.read(port & 3) : 0xFF;
    default:
      return 0xFF;
    }
  }
  void out(std::uint16_t port, std::uint8_t value) {
    const auto time = now();
    next_sync_ = time;
    switch ((port & 0xFF) >> 4) {
    case 0x0:
      write_board(port & 15, value);
      break;
    case 0x2:
      if (scsi_fitted_ && (port & 15) < 8) {
        scsi_.write(port & 7, value, static_cast<std::uint64_t>(time));
      } else if (scsi_fitted_ && (port & 15) == 8) {
        scsi_.dma_write(value, static_cast<std::uint64_t>(time));
      }
      break;
    case 0x4:
    case 0x5:
    case 0x6:
    case 0x7:
      timers_.write(port >> 4 & 3, value, time);
      break;
    case 0x8:
      catch_up(time);
      serial_.write(port >> 3 & 1, (port & 4) != 0, value);
      break;
    case 0xC:
      catch_up(time);
      if ((port & 4) == 0) {
        fdc_.write(port & 3, value);
      }
      break;
    default:
      break;
    }
  }
  std::uint8_t acknowledge() {
    next_sync_ = now();
    return cpm::daisy_acknowledge(timers_, serial_).value_or(0xFF);
  }

  void catch_up_disks() { catch_up(now()); }

  // Everything beside the CPU up to now.
  void sync() {
    const auto time = now();
    catch_up(time);
    if (scsi_fitted_) {
      scsi_.advance(static_cast<std::uint64_t>(time));
    }
    // The terminal sends at the speed the line is set to: a character every ten bits.
    if (terminal_.has_output() && time >= receive_at_) {
      serial_.receive(kTerminal, *terminal_.take());
      receive_at_ = time + kCpuHz * 10 / kTerminalBaud;
    }
    if (time >= frame_at_ + kFrameCycles) {
      frame_at_ += kFrameCycles;
      frame_done_ = true;
      ++frames_;
      constexpr std::uint32_t kBlink = 16; // half of the cursor's
      terminal_.draw(screen_.line(0), screen_.line(1) - screen_.line(0),
                     {screen_.ink(cpm::MonoScreen::kDark), screen_.ink(cpm::MonoScreen::kDim),
                      screen_.ink(cpm::MonoScreen::kBright)},
                     (frames_ & kBlink) == 0);
    }
    cpu_.FlagI = cpm::daisy_request(timers_, serial_);
    constexpr std::int64_t kSliceCycles = 32;
    next_sync_ = std::max(least(time + kSliceCycles, timers_.next_event(), frame_at_ + kFrameCycles), time + 1);
  }

private:
  static constexpr int kTerminal = 0; // the DART's channels
  static constexpr int kSecond = 1;
  static constexpr std::int64_t kTerminalBaud = 9600;
  // How long BUSY shows at the least: the boot ROM looks for it only after 37 us.
  static constexpr int kShortestCommandUs = 100;

  // The control port.
  static constexpr std::uint8_t kSecondSide = 0x10;
  static constexpr std::uint8_t kSingleDensity = 0x20;
  static constexpr std::uint8_t kRomOut = 0x40;

  void write_board(int port, std::uint8_t value) {
    switch (port) {
    case 0: {
      catch_up(now());
      control_ = value;
      const int drive = (value & 1) != 0 ? 0 : (value & 2) != 0 ? 1 : -1;
      fdc_.select(drive, (value & kSecondSide) != 0 ? 1 : 0, (value & kSingleDensity) == 0);
      break;
    }
    case 1:
      printer_data_ = value;
      break;
    case 2:
      if (!strobe_ && parallel_printer_) {
        print(printer_data_);
      }
      strobe_ = true;
      break;
    case 3:
      strobe_ = false;
      break;
    default:
      break;
    }
  }
  std::uint8_t read_scsi(int port, std::int64_t time) {
    constexpr int kDmaPort = 8;
    constexpr int kIdPort = 9;
    constexpr std::uint8_t kOwnId = 0xFF; // no jumpers on J9: the board is number 7
    if (port == kIdPort) {
      return kOwnId;
    }
    if (!scsi_fitted_ || port > kDmaPort) {
      return 0xFF;
    }
    return port == kDmaPort ? scsi_.dma_read(static_cast<std::uint64_t>(time))
                            : scsi_.read(port, static_cast<std::uint64_t>(time));
  }

  // ---- time ----
  void catch_up(std::int64_t time) {
    timers_.run_to(time);
    if (floppy_time_ < time) {
      fdc_.clock(static_cast<int>(time - floppy_time_));
      floppy_time_ = time;
    }
  }
  // The first two timers are the serial channels' clocks.
  static void timer_ended(void* context, int channel, std::int64_t /*cycle*/) {
    if (channel < 2) {
      static_cast<Ampro*>(context)->serial_.clock(channel);
    }
  }
  static void character_sent(void* context, int channel, std::uint8_t character) {
    auto& machine = *static_cast<Ampro*>(context);
    if (channel == kSecond) {
      if (machine.serial_printer_) {
        machine.print(character);
      }
      return;
    }
    machine.terminal_.receive(character);
    if (machine.terminal_.take_bell()) {
      machine.bell_.ring(machine.now());
    }
  }

  // ---- CpmMachine's ----
  void power_on() override {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    keyboard_.reset();
    terminal_.reset();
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
    control_ = 0;
    strobe_ = false;
    timers_.reset();
    constexpr int kClockCycles = 2; // 2 MHz on the first two timers' inputs
    timers_.set_trigger_clock(0, kClockCycles, time);
    timers_.set_trigger_clock(1, kClockCycles, time);
    serial_.reset();
    for (const int channel : {kTerminal, kSecond}) {
      serial_.set_cts(channel, true);
      serial_.set_dcd(channel, true);
    }
    serial_.set_ri(kSecond, true); // the parallel printer isn't busy
    fdc_.reset();
    fdc_.select(-1, 0, true);
    scsi_.reset(static_cast<std::uint64_t>(time));
    cpu_.Reset();
    next_sync_ = time;
  }
  void read_controls(const InputFrame& input) override {
    const auto key = keyboard_.sample(input);
    if (!key) {
      return;
    }
    switch (*key) {
    case TerminalKeyboard::kUp:
      terminal_.send_arrow(AsciiTerminal::Arrow::kUp);
      break;
    case TerminalKeyboard::kDown:
      terminal_.send_arrow(AsciiTerminal::Arrow::kDown);
      break;
    case TerminalKeyboard::kRight:
      terminal_.send_arrow(AsciiTerminal::Arrow::kRight);
      break;
    case TerminalKeyboard::kLeft:
      terminal_.send_arrow(AsciiTerminal::Arrow::kLeft);
      break;
    default:
      terminal_.send(*key);
      break;
    }
    next_sync_ = now();
  }
  void before_audio(std::uint32_t /*cycles*/) override { bell_.run_to(now(), frame_base_, synth_); }

  // ---- MediaBay: the floppies and the hard disk ----
  [[nodiscard]] devices::FluxDisk load_floppy(std::span<const std::uint8_t> image,
                                              const std::string& name) const override {
    return devices::load_cpm_disk(image, name, "ampro", "ampro");
  }
  [[nodiscard]] std::optional<Written> write_floppy(const devices::FluxDisk& disk,
                                                    const std::string& name) const override {
    auto file = devices::write_cpm_disk(disk, name, "ampro", "img");
    if (!file) {
      return std::nullopt;
    }
    return Written{std::move(file->image), std::move(file->extension), file->converted, std::move(file->note)};
  }
  [[nodiscard]] std::shared_ptr<devices::AtaImage> open_hard_disk(std::vector<std::uint8_t> bytes) const override {
    std::string error;
    auto image = devices::AtaImage::open(std::move(bytes), &error);
    if (!image) {
      throw std::runtime_error(error);
    }
    return std::make_shared<devices::AtaImage>(std::move(*image));
  }
  void hard_disk_changed(devices::AtaImage* image) override { hard_disk_.attach(image); }
  [[nodiscard]] bool light_on() const override { return Base::light_on() || hard_disk_.busy(); }

  // ---- what the host sees ----
  void more_registers(std::vector<RegisterValue>& out) const override { out.push_back({"Control port", control_, 8}); }
  void list_domains(std::vector<MemoryDomain*>& out) override { out.insert(out.end(), {&ram_domain_, &rom_domain_}); }
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"terminal"}; }

  const bool scsi_fitted_;
  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, kRamSize> ram_{};
  TerminalKeyboard keyboard_;
  AsciiTerminal terminal_;
  devices::TerminalBell bell_{kCpuHz};
  cpm::MonoScreen screen_{AsciiTerminal::kWidth, AsciiTerminal::kHeight, 24, 9};
  devices::Z80Ctc timers_;
  devices::Z80Dart serial_;
  devices::Wd1772 fdc_;
  devices::ScsiBusDisk hard_disk_{0, static_cast<std::uint32_t>(kCpuHz)};
  devices::Ncr5380 scsi_;
  cpm::RetiWatch reti_;

  bool parallel_printer_ = false;
  bool serial_printer_ = false;
  std::uint8_t control_ = 0;
  std::uint8_t printer_data_ = 0;
  bool strobe_ = false;
  std::uint32_t frames_ = 0;
  std::int64_t frame_at_ = 0;
  std::int64_t floppy_time_ = 0;
  std::int64_t receive_at_ = 0;

  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
};

class AmproFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return {{"plus",
             "Little Board/Plus",
             "A CP/M computer the size of a disk drive, with a port for SCSI hard disks.",
             {{"model", SettingValue(std::string("plus"))}}},
            {"little",
             "Little Board",
             "The first of them, for floppy disks only.",
             {{"model", SettingValue(std::string("little"))}}}};
  }
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"ampro",
                                "Ampro Little Board",
                                "Little Board",
                                "Ampro Little Board",
                                "Vitrine contributors",
                                "A CP/M computer on one small board, with a terminal.",
                                "Ampro",
                                1984};
    return kInfo;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr const char* kCpu = "Zilog Z80A, 4 MHz";
    static constexpr const char* kVideo = "A terminal of 80 columns by 24";
    static constexpr const char* kSound = "The terminal's bell";
    static constexpr ModelParts kParts[] = {
        {"plus", kCpu, kVideo, kSound, "64K",
         "Two 5.25-inch disk drives (Western Digital WD1772), SCSI hard disk (NCR 5380)"},
        {"little", kCpu, kVideo, kSound, "64K", "Two 5.25-inch disk drives (Western Digital WD1772)"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"ampro.boot",
         "Little Board Boot ROM 2.0",
         false,
         {{"5466f7d28c1a04cfbf328095cb35ad1525e91f44", kRomSize, "boot", S::Ideal}}},
        {"ampro.scsi",
         "Little Board SCSI Boot ROM 1.2",
         true,
         {{"0ab1ff65cf6d3c1a713a8ac5c1ee4c662ac3da0c", kRomSize, "scsi", S::Ideal}}},
        {"ampro.monitor",
         "Little Board Monitor 2.1",
         false,
         {{"936410f414b1e71445253840eea0045545e4ff0b", kRomSize, "mntr", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Ampro>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    return TerminalKeyboard::bindings();
  }
};

} // namespace

const CoreFactory& ampro_factory() {
  static const AmproFactory factory;
  return factory;
}

} // namespace vitrine::cores
