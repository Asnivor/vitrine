// SPDX-License-Identifier: GPL-3.0-or-later AND BSD-3-Clause
// Copyright (c) R. Belmont
// Copyright (C) 2018-26 The DingusPPC Development Team
// Derived from: MAME @ 0e74339f6b src/mame/apple/pippin.cpp, bandit.cpp and athensprime.cpp (the map, the wiring, the
//               pixel clock)
//               DingusPPC @ 82aa59be4a devices/memctrl/aspen.cpp and devices/ioctrl/grandcentral.cpp (where memory
//               shows again, the input and output chip's map), GPL-3.0-or-later
// Modifications: Copyright (C) 2026 Vitrine contributors

// Apple's Pippin, sold by Bandai in 1996 as the Atmark and the @World: a small Power Macintosh without a disk, which
// starts each game's own Mac OS from its CD. A PowerPC 603 at 66 MHz, the memory controller and PCI host Aspen, the
// video chip Taos, the input and output chip Grand Central, a CD-ROM drive on SCSI and the pads on the Desktop Bus.
//
//   00000000h  RAM: 4M, 1M at 01000000h, and what is in the dock at 02000000h and 03000000h
//   40000000h  128K of flash for saved games, a byte in every fourth
//   F0000000h  Taos: 1M of video memory, F0800000h its registers, F1000000h the colours
//   F2000000h  PCI: its ports, F2800000h an address in a card's settings, F2C00000h the data there
//   F3000000h  Grand Central, once it has been set to this address
//   F8000000h  Aspen
//   FFC00000h  the ROM, 4M
//
// See docs/pippin.md.

#include "cores/pippin/pippin.h"

#include "common/least.h"
#include "cores/shared/disc_slot.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/ppc_debug.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/ppc603/ppc603.h"
#include "devices/cpu/ppc603/ppc603.inl"
#include "devices/io/adb_gs/adb_gs_device.h"
#include "devices/io/cuda/cuda.h"
#include "devices/io/dbdma/dbdma.h"
#include "devices/io/grand_central/grand_central.h"
#include "devices/io/i2c_registers/i2c_registers.h"
#include "devices/io/via6522/via6522.h"
#include "devices/io/z8530/z8530.h"
#include "devices/nvram/am29f040/am29f040.h"
#include "devices/rtc/macrtc/macrtc.h"
#include "devices/sound/awacs/awacs.h"
#include "devices/storage/scsi/apple_cd/apple_cd.h"
#include "devices/storage/scsi/controllers/mesh/mesh.h"
#include "devices/storage/scsi/controllers/ncr53c96/ncr53c96.h"
#include "devices/video/taos/taos.h"

#include <algorithm>
#include <array>
#include <bit>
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
using devices::AdbPippinPad;
using devices::AppleCd;
using devices::Awacs;
using devices::Taos;
using Lines = devices::GrandCentralInterrupts;

constexpr int kClockHz = 66'000'000;
constexpr std::uint32_t kMegabyte = 0x100000;
constexpr std::size_t kRomBytes = 4 * kMegabyte;
constexpr std::size_t kNvramBytes = 0x2000;
constexpr std::size_t kFlashBytes = 0x20000;
constexpr std::uint32_t kPage = 0x1000;
constexpr int kDiscId = 3;

// ---- the ROMs ----
constexpr const char* kCudaRom = "pippin.cuda";
struct RomVersion {
  const char* value;
  const char* name;
  const char* id;
  const char* file;
  const char* sha1;
};
constexpr std::array<RomVersion, 3> kWholeRoms{{
    {"1.3", "1.3 (September 1996)", "pippin.rom13", "kinka13.rom", "8e512af6e34dd823f3defec77d43ecbff1ecad54"},
    {"1.2", "1.2 (June 1996)", "pippin.rom12", "kinka12.rom", "3fa02e9b0fa702ac6e02edc08911eac8b50e2d1f"},
    {"gm", "Before release (January 1996)", "pippin.romgm", "kinka-pre.rom",
     "eb8739cab1807c6c7c51acc7f4a3afc1f9c6ddbb"},
}};
// Version 1.0 is on four chips side by side, 16 bits each: the first here holds the highest.
struct RomChip {
  const char* id;
  const char* file;
  const char* sha1;
};
constexpr std::array<RomChip, 4> kFirstRom{{
    {"pippin.rom10.u4", "341s0254.u4", "7cbf5d6999e890f5e9ab2bc4b10ca897c4dc2016"},
    {"pippin.rom10.u3", "341s0253.u3", "d46ce4d87ca1120dfe2cf2ba01451f035992b6f6"},
    {"pippin.rom10.u2", "341s0252.u2", "e29c764816755662693b25f1fb3c24faef4e9470"},
    {"pippin.rom10.u1", "341s0251.u1", "2f63e215260a42fb7c5f2364682d5e8c0604646f"},
}};
constexpr const char* kFirstVersion = "1.0";

std::vector<FirmwareRequirement> firmware_list() {
  std::vector<FirmwareRequirement> list;
  for (const RomVersion& rom : kWholeRoms) {
    list.push_back({.id = rom.id,
                    .description = std::string("Pippin ROM ") + rom.name,
                    .required = std::string_view(rom.value) == "1.3",
                    .known_dumps = {{rom.sha1, kRomBytes, rom.file}}});
  }
  for (const RomChip& chip : kFirstRom) {
    list.push_back({.id = chip.id,
                    .description = std::string("Pippin ROM 1.0, chip ") + chip.file,
                    .required = false,
                    .known_dumps = {{chip.sha1, kRomBytes / 4, chip.file}}});
  }
  list.push_back(
      {.id = kCudaRom,
       .description = "Cuda's program, version 2.40",
       .required = true,
       .known_dumps = {{"972b3778146d9787b18c3a9874d505cf606b3e15", devices::Cuda::kRomSize, "341s0060.bin"}}});
  return list;
}

std::vector<std::uint8_t> load_file(const CoreCreateParams& params, const char* id, const char* file,
                                    std::size_t bytes) {
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (!rom || rom->size() != bytes) {
    throw std::runtime_error(std::string("The Pippin needs ") + file + ": see the firmware manager.");
  }
  return std::move(*rom);
}

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params) {
  const std::string version = params.sync_settings.get_string("rom");
  for (const RomVersion& rom : kWholeRoms) {
    if (version == rom.value) {
      return load_file(params, rom.id, rom.file, kRomBytes);
    }
  }
  std::vector<std::uint8_t> whole(kRomBytes);
  for (std::size_t chip = 0; chip < kFirstRom.size(); ++chip) {
    const auto part = load_file(params, kFirstRom[chip].id, kFirstRom[chip].file, kRomBytes / 4);
    for (std::size_t i = 0; i < part.size(); i += 2) {
      whole[i * 4 + chip * 2] = part[i + 1];
      whole[i * 4 + chip * 2 + 1] = part[i];
    }
  }
  return whole;
}

// ---- the pad ----
struct PadButton {
  const char* name;
  std::uint16_t bit;
  const char* key;
  const char* pad;
};
constexpr std::array<PadButton, 13> kPadButtons{{
    {"Up", AdbPippinPad::kUp, "Up", "Up"},
    {"Down", AdbPippinPad::kDown, "Down", "Down"},
    {"Left", AdbPippinPad::kLeft, "Left", "Left"},
    {"Right", AdbPippinPad::kRight, "Right", "Right"},
    {"Green", AdbPippinPad::kGreen, "Z", "A"},
    {"Red", AdbPippinPad::kRed, "X", "B"},
    {"Blue", AdbPippinPad::kBlue, "A", "X"},
    {"Yellow", AdbPippinPad::kYellow, "S", "Y"},
    {"Left Shoulder", AdbPippinPad::kLeftShoulder, "Q", "LB"},
    {"Right Shoulder", AdbPippinPad::kRightShoulder, "W", "RB"},
    {"Circle", AdbPippinPad::kCircle, "C", "Back"},
    {"Diamond", AdbPippinPad::kDiamond, "V", "Start"},
    {"Square", AdbPippinPad::kSquare, "B", "LStick"},
}};
constexpr std::size_t kPlayers = 2;

class Console final : public MachineBase, public SaveRam, private devices::Cuda::I2cBus {
public:
  explicit Console(const CoreCreateParams& params)
      : MachineBase("Pippin", kClockHz, kUsualField), rom_(load_rom(params)), ram_(ram_bytes(params.sync_settings)),
        mesh_(kClockHz, kMeshVersion), curio_(kClockHz, kCurioClock),
        serial_({.machine = kClockHz, .pclk = kSerialClock, .rtxc = kSerialClock}),
        disc_drive_(kDiscId, kClockHz, AppleCd::kQuadruple),
        cuda_(kClockHz, load_file(params, kCudaRom, "341s0060.bin", devices::Cuda::kRomSize),
              pads_on_bus(params.sync_settings.get_bool("second_pad"))),
        flash_(kClockHz, devices::Am29f040::Chip::Am29F010B),
        disc_slot_("cdrom", "CD-ROM",
                   [this](const devices::optical::CdImage* disc, bool restored) {
                     static_cast<void>(restored);
                     disc_drive_.set_disc(disc);
                   }),
        cpu_(*this) {
    const std::string output = params.sync_settings.get_string("video");
    video_.set_output(output == "vga"   ? Taos::Output::kVga
                      : output == "pal" ? Taos::Output::kPal
                                        : Taos::Output::kNtsc);
    if (output != "vga") {
      television_hz_ = output == "pal" ? Rational{50, 1} : Rational{60000, 1001};
    }
    devices::MacRtc start(devices::MacRtc::Model::k3430042);
    if (!start.start(params.sync_settings.get_string("rtc_start"))) {
      throw std::runtime_error("The clock's start must be a date and time from 1904 on, such as 1996-10-15 10:00:00.");
    }
    cuda_.set_seconds(start.seconds());
    cuda_.set_i2c_bus(this);
    mesh_.connect(kDiscId, &disc_drive_);
    via_.set_shift_register(true);
    via_.set_external_shift_clock(true);

    for (std::size_t player = 0; player < pad_count_; ++player) {
      const std::string name = "P" + std::to_string(player + 1);
      for (std::size_t index = 0; index < kPadButtons.size(); ++index) {
        buttons_[player][index] = controller_.add_button(name + " " + kPadButtons[index].name, name);
      }
      constexpr int kFarthest = 127;
      balls_[player] = {controller_.add_axis(name + " Ball X", {-kFarthest, kFarthest, 0}, name),
                        controller_.add_axis(name + " Ball Y", {-kFarthest, kFarthest, 0}, name)};
    }
    add_power_buttons();
    bay_.attach(disc_slot_);
    add_domain(ram_domain_);
    add_domain(video_domain_);
    add_domain(rom_domain_);
    add_domain(nvram_domain_);
    offer<MediaBay>(bay_);
    offer<SaveRam>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    read_input(input);
    frame_over_ = false;
    const std::uint64_t from = now_;
    while (!frame_over_) {
      const std::uint64_t next = next_event();
      if (cuda_.holds_reset()) {
        cpu_.set_clocks(next);
        held_ = true;
      } else {
        if (std::exchange(held_, false)) {
          release();
        }
        debug_.run(next);
      }
      now_ = std::max(cpu_.clocks(), next);
      catch_up();
    }
    const auto cycles = static_cast<int>(now_ - from);
    advance_clock(cycles);
    frame_start_ = now_;
    if (flags.render_video) {
      show();
    }
    return end_frame(flags, cycles);
  }

  [[nodiscard]] Rational refresh_rate() const override { return {kClockHz, field_}; }

  [[nodiscard]] VideoView video() const override {
    constexpr int kAcross = 4, kDown = 3;
    return {pixels_.data(), width_, height_, Taos::kMaxWidth, kAcross, kDown};
  }

  void put_settings(const SettingsValues& settings) override { cpu_.use_recompiler(settings.get_bool("recompiler")); }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("pippin", 1, [&] {
      disc_slot_.sync_state(archive);
      cpu_.sync_state(archive);
      cuda_.sync_state(archive);
      for (AdbPippinPad& pad : pads_) {
        pad.sync_state(archive);
      }
      via_.sync_state(archive);
      interrupts_.sync_state(archive);
      for (auto& channel : dma_) {
        channel.sync_state(archive);
      }
      mesh_.sync_state(archive);
      curio_.sync_state(archive);
      serial_.sync_state(archive);
      disc_drive_.sync_state(archive);
      sound_.sync_state(archive);
      video_.sync_state(archive);
      clock_chip_.sync_state(archive);
      encoder_.sync_state(archive);
      flash_.sync_state(archive, "flash");
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("nvram", std::span(nvram_));
      archive.sync("nvram_high", nvram_high_);
      archive.sync("aspen_pins", aspen_pins_);
      archive.sync("config_address", config_address_);
      archive.sync("io_base", io_base_);
      archive.sync("io_command", io_command_);
      archive.sync("now", now_);
      archive.sync("frame_start", frame_start_);
      archive.sync("via_edges", via_edges_);
      archive.sync("via_time", via_time_);
      archive.sync("sound_time", sound_time_);
      archive.sync("sound_rest", sound_rest_);
      archive.sync("disc_time", disc_time_);
      archive.sync("disc_rest", disc_rest_);
      archive.sync_array("levels", std::span(levels_));
      archive.sync("scan_time", scan_time_);
      archive.sync("field", field_);
      archive.sync("clock_writes", clock_writes_);
      archive.sync("pixel_clock", pixel_clock_);
      archive.sync("flash_time", flash_time_);
      archive.sync("held", held_);
    });
    if (archive.is_reading()) {
      cpu_.flush_map();
      show();
    }
  }

  // ---- SaveRam: the parameter RAM, the NVRAM and the flash ----
  [[nodiscard]] std::string save_ram_name() const override { return "Pippin-memory"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override {
    std::vector<std::uint8_t> all(nvram_.begin(), nvram_.end());
    const auto parameters = cuda_.parameter_ram();
    all.insert(all.end(), parameters.begin(), parameters.end());
    all.insert(all.end(), flash_.data(), flash_.data() + kFlashBytes);
    return all;
  }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    constexpr std::size_t kParameters = devices::Cuda::kParameterBytes;
    if (data.size() != kNvramBytes + kParameters + kFlashBytes) {
      return;
    }
    std::ranges::copy(data.first(kNvramBytes), nvram_.begin());
    cuda_.set_parameter_ram(data.subspan(kNvramBytes, kParameters));
    flash_.load(data.subspan(kNvramBytes + kParameters));
  }

  // ---- the processor's bus ----
  [[nodiscard]] const std::uint8_t* read_page(std::uint32_t address) {
    if (address >= kRomStart) {
      return &rom_[address - kRomStart];
    }
    return write_page(address);
  }
  [[nodiscard]] std::uint8_t* write_page(std::uint32_t address) {
    if (address < kRamEnd) {
      return ram_page(address);
    }
    if (address - kVideoMemory < Taos::kMemory) {
      return &video_.memory()[address - kVideoMemory];
    }
    return nullptr;
  }
  std::uint64_t io_read(std::uint32_t address, int size) {
    if (size == 8) {
      return io_read(address, 4) << 32 | io_read(address + 4, 4);
    }
    now_ = cpu_.clocks();
    switch (address >> 24) {
    case 0x40:
      return read_flash(address, size);
    case 0xf0:
      return (address & 0x800000) != 0 ? part(video_.read((address & 0x3ff) >> 2), address, size) : 0;
    case 0xf1:
      return part(video_.read_colour((address & 0x3ff) >> 2), address, size);
    case 0xf2:
      if ((address & 0xc00000) == 0x800000) {
        return part(config_address_, address, size);
      }
      if ((address & 0xc00000) == 0xc00000) {
        return part(byteswap(read_config()), address, size);
      }
      return part(~std::uint32_t{0}, address, size);
    case 0xf8:
      return part(read_aspen((address >> 2) & 0x1f), address, size);
    default:
      break;
    }
    if (io_base_ != 0 && address - io_base_ < kIoBytes) {
      return read_io(address - io_base_, size);
    }
    return 0;
  }
  void io_write(std::uint32_t address, int size, std::uint64_t value) {
    if (size == 8) {
      io_write(address, 4, value >> 32);
      io_write(address + 4, 4, value & 0xffffffff);
      return;
    }
    now_ = cpu_.clocks();
    const auto word = static_cast<std::uint32_t>(value);
    const std::uint32_t placed = word << (8 * (4 - size - static_cast<int>(address & 3)));
    switch (address >> 24) {
    case 0x40:
      write_flash(address, size, word);
      return;
    case 0xf0:
      if ((address & 0x800000) != 0) {
        video_.write((address & 0x3ff) >> 2, placed);
        update_interrupts();
      }
      return;
    case 0xf1:
      video_.write_colour((address & 0x3ff) >> 2, placed);
      return;
    case 0xf8:
      if (((address >> 2) & 0x1f) == kPinsEnabled) {
        aspen_pins_ = placed & 0xff00'0000;
      }
      return;
    case 0xf2:
      if ((address & 0xc00000) == 0x800000) {
        config_address_ = placed;
      } else if ((address & 0xc00000) == 0xc00000) {
        write_config(byteswap(placed), size);
      }
      return;
    default:
      break;
    }
    if (io_base_ != 0 && address - io_base_ < kIoBytes) {
      write_io(address - io_base_, size, word);
    }
  }

  // ---- the DMA channels' side ----
  [[nodiscard]] std::uint32_t dma_load(std::uint32_t address, int bytes) {
    std::uint32_t value = 0;
    for (int i = 0; i < bytes; ++i) {
      const std::uint32_t at = address + static_cast<std::uint32_t>(i);
      const std::uint8_t* const page = read_page(at & ~(kPage - 1));
      const auto byte = page != nullptr ? page[at & (kPage - 1)] : static_cast<std::uint8_t>(io_read(at, 1));
      value |= static_cast<std::uint32_t>(byte) << (8 * i);
    }
    return value;
  }
  void dma_store(std::uint32_t address, int bytes, std::uint32_t value) {
    for (int i = 0; i < bytes; ++i) {
      const std::uint32_t at = address + static_cast<std::uint32_t>(i);
      const auto byte = static_cast<std::uint8_t>(value >> (8 * i));
      if (std::uint8_t* const page = write_page(at & ~(kPage - 1))) {
        page[at & (kPage - 1)] = byte;
        cpu_.memory_written(page, at & (kPage - 1), 1);
      } else if (at < kRomStart) {
        io_write(at, 1, byte);
      }
    }
  }
  [[nodiscard]] bool dma_request(int channel, bool input) const {
    if (channel == Lines::kMeshDma) {
      return mesh_.data_request();
    }
    static_cast<void>(input);
    return false; // the sound takes its own; nothing is on the others
  }
  std::uint8_t dma_from_device(int /*channel*/) { return mesh_.dma_read(now_); }
  void dma_to_device(int /*channel*/, std::uint8_t value) { mesh_.dma_write(value, now_); }
  void dma_interrupt(int channel) { interrupts_.raise(channel); }

private:
  static constexpr int kUsualField = 1'101'101;
  static constexpr std::uint32_t kMeshVersion = 0xe2;
  static constexpr std::uint32_t kCurioClock = 25'000'000;
  static constexpr std::uint32_t kSerialClock = 3'686'400;
  static constexpr std::uint64_t kViaRate = 783'360;
  // The VIA and Cuda run up to 5 microseconds behind the processor, which only an interrupt can show: an access to the
  // VIA brings them up to date first.
  static constexpr std::uint64_t kViaWait = kClockHz / 200'000;
  static constexpr std::uint32_t kRamEnd = 0x0400'0000;
  static constexpr std::uint32_t kBankSpace = 0x0100'0000;
  static constexpr std::uint32_t kVideoMemory = 0xf000'0000;
  static constexpr std::uint32_t kRomStart = 0xffc0'0000;
  static constexpr std::uint32_t kIoBytes = 0x20000;
  static constexpr std::uint32_t kVideoCrystal = 31'334'400;
  static constexpr std::uint32_t kClockCrystal = 20'000'000;
  static constexpr int kVideoLine = Lines::kExternal0 + 9;
  // The VIA's port B: Cuda's handshake.
  static constexpr int kTransferRequest = 0x08;
  static constexpr int kByteAcknowledge = 0x10;
  static constexpr int kInProgress = 0x20;

  using Cpu = devices::Ppc603<Console>;
  using Dma = devices::DbdmaChannel<Console>;

  // The memory for the debugger and for scripts: the processor must know what they write.
  class RamDomain final : public MemoryDomain {
  public:
    explicit RamDomain(Console& console) : console_(console) {}
    [[nodiscard]] std::string_view name() const override { return "RAM"; }
    [[nodiscard]] std::uint64_t size() const override { return console_.ram_.size(); }
    [[nodiscard]] bool writable() const override { return true; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override { return console_.ram_[address % size()]; }
    void poke(std::uint64_t address, std::uint8_t value) override {
      const std::size_t place = address % size();
      console_.ram_[place] = value;
      console_.cpu_.memory_written(&console_.ram_[place - place % kPage], place % kPage, 1);
    }

  private:
    Console& console_;
  };

  static std::size_t ram_bytes(const SettingsValues& sync) {
    return (5 + static_cast<std::size_t>(std::stoi(sync.get_string("ram")))) * kMegabyte;
  }
  std::vector<devices::AdbGsDevice*> pads_on_bus(bool second) {
    pad_count_ = second ? kPlayers : 1;
    std::vector<devices::AdbGsDevice*> list;
    for (std::size_t i = 0; i < pad_count_; ++i) {
      list.push_back(&pads_[i]);
    }
    return list;
  }

  // ---- memory ----
  // The bytes of a big-endian register that an access of one or two bytes sees.
  [[nodiscard]] static std::uint64_t part(std::uint32_t value, std::uint32_t address, int size) {
    if (size == 4) {
      return value;
    }
    return (value >> (8 * (4 - size - static_cast<int>(address & 3)))) & ((std::uint32_t{1} << (8 * size)) - 1);
  }
  [[nodiscard]] static std::uint32_t byteswap(std::uint32_t value) {
    return value << 24 | (value & 0xff00) << 8 | (value >> 8 & 0xff00) | value >> 24;
  }
  // The four banks, 16M apart. Of a smaller bank's memory a few pages show again higher up, which is how the ROM finds
  // out how large it is: it sees which of a chip's address lines are there.
  [[nodiscard]] std::uint8_t* ram_page(std::uint32_t address) {
    constexpr std::uint32_t kTest = 0xc01000;
    constexpr std::uint32_t kTestLow = 0xc00000;
    constexpr std::uint32_t kTestSmall = 0x400000;
    const auto dock = static_cast<std::uint32_t>(ram_.size()) - 5 * kMegabyte;
    const std::uint32_t third = std::min(dock, 8 * kMegabyte);
    const std::array<std::uint32_t, 4> sizes{4 * kMegabyte, kMegabyte, third, dock - third};
    std::uint32_t start = 0;
    const std::uint32_t bank = address / kBankSpace;
    for (std::uint32_t i = 0; i < bank; ++i) {
      start += sizes[i];
    }
    const std::uint32_t size = sizes[bank];
    const std::uint32_t place = address % kBankSpace;
    if (place < size) {
      return &ram_[start + place];
    }
    if (size == 0 || (place != kTest && place != kTestLow && (place != kTestSmall || size >= 8 * kMegabyte))) {
      return nullptr;
    }
    const std::uint32_t rows = size == kMegabyte ? 0x1ff : size == 4 * kMegabyte ? 0x3ff : 0x7ff;
    const std::uint32_t columns = size == kMegabyte ? 0x1ff : 0x3ff;
    return &ram_[start + (((kTest >> 13) & rows) | ((kTest >> 2) & columns))];
  }

  // The flash is wired to the high byte of a word, its bits the other way round.
  [[nodiscard]] static std::uint8_t reversed(std::uint8_t value) {
    std::uint8_t out = 0;
    for (int bit = 0; bit < 8; ++bit) {
      out = static_cast<std::uint8_t>(out | ((value >> bit) & 1) << (7 - bit));
    }
    return out;
  }
  std::uint64_t read_flash(std::uint32_t address, int size) {
    if ((address & 0xffffff) >= kFlashBytes * 4) {
      return 0;
    }
    run_flash();
    if (size != 4 && (address & 3) != 0) {
      return part(0, address, size);
    }
    const std::uint32_t byte = reversed(flash_.read((address & 0x7ffff) >> 2));
    return byte << (8 * (size - 1));
  }
  void write_flash(std::uint32_t address, int size, std::uint32_t value) {
    if ((address & 0xffffff) < kFlashBytes * 4 && (address & 3) == 0) {
      run_flash();
      flash_.write((address & 0x7ffff) >> 2, reversed(static_cast<std::uint8_t>(value >> (8 * (size - 1)))));
    }
  }
  void run_flash() {
    flash_.advance(now_ - flash_time_);
    flash_time_ = now_;
  }

  // ---- Aspen, and the settings of what is on PCI ----
  enum AspenRegister : std::uint32_t { kSystemId = 4, kChipVersion = 5, kPinsEnabled = 13 };
  [[nodiscard]] std::uint32_t read_aspen(std::uint32_t reg) const {
    constexpr std::uint32_t kSystem = 0x4001'0000;
    constexpr std::uint32_t kChip = 0x0100'0000;
    switch (reg) {
    case kSystemId:
      return kSystem;
    case kChipVersion:
      return kChip;
    case kPinsEnabled:
      return aspen_pins_;
    default:
      return 0;
    }
  }
  enum class PciDevice : std::uint8_t { kNone, kHost, kIo };
  [[nodiscard]] PciDevice config_device() const {
    constexpr std::uint32_t kFirst = 11;
    if ((config_address_ & 3) == 1) {
      return PciDevice::kNone; // no bus beyond this one
    }
    switch (((config_address_ >> 11) + kFirst) & 0x1f) {
    case kFirst:
      return PciDevice::kHost;
    case 16:
      return PciDevice::kIo;
    default:
      return PciDevice::kNone;
    }
  }
  [[nodiscard]] std::uint32_t read_config() const {
    const std::uint32_t reg = config_address_ & 0xfc;
    switch (config_device()) {
    case PciDevice::kHost:
      switch (reg) {
      case 0x00:
        return 0x0001'106b;
      case 0x04:
        return 0x0080'0006;
      case 0x08:
        return 0x0600'0000;
      default:
        return 0;
      }
    case PciDevice::kIo:
      switch (reg) {
      case 0x00:
        return 0x0002'106b;
      case 0x04:
        return io_command_;
      case 0x08:
        return 0xff00'0002;
      case 0x0c:
        return 0x0000'0800;
      case 0x10:
        return io_base_;
      default:
        return 0;
      }
    default:
      return ~std::uint32_t{0};
    }
  }
  void write_config(std::uint32_t value, int size) {
    if (config_device() != PciDevice::kIo || size != 4) {
      return;
    }
    const std::uint32_t reg = config_address_ & 0xfc;
    if (reg == 0x04) {
      io_command_ = value & 0xffff;
    } else if (reg == 0x10) {
      io_base_ = value & ~(kIoBytes - 1);
    }
  }

  // ---- Grand Central ----
  static constexpr std::array<int, 6> kOldSerialPlaces{0, 2, 1, 3, 4, 5};
  [[nodiscard]] std::uint64_t read_io(std::uint32_t offset, int size) {
    if (offset < 0x8000) {
      return part(byteswap(interrupts_.read(offset & ~3U)), offset, size);
    }
    if (offset < 0x10000) {
      const std::size_t channel = (offset >> 8) & 0x7f;
      if (channel >= dma_.size()) {
        return 0;
      }
      return part(byteswap(dma_[channel].read(offset & 0xfc)), offset, size);
    }
    const int reg = static_cast<int>((offset >> 4) & 0xf);
    std::uint8_t value = 0;
    switch ((offset >> 12) & 0xf) {
    case 0x0:
      value = curio_.read(reg, now_);
      break;
    case 0x2:
      value = read_serial(kOldSerialPlaces[std::min<std::size_t>((offset >> 1) & 7, 5)]);
      break;
    case 0x3:
      value = read_serial(reg);
      break;
    case 0x4:
      return part(byteswap(sound_.read(offset & 0xfc)), offset, size);
    case 0x6:
    case 0x7:
      value = read_via(static_cast<int>((offset >> 9) & 0xf));
      break;
    case 0x8:
      value = mesh_.read(reg, now_);
      break;
    case 0xf:
      value = nvram_[(static_cast<std::size_t>(nvram_high_) << 5 | ((offset >> 4) & 0x1f)) % kNvramBytes];
      break;
    default:
      break;
    }
    update_interrupts();
    return static_cast<std::uint64_t>(value) << (8 * (size - 1));
  }
  void write_io(std::uint32_t offset, int size, std::uint32_t value) {
    if (offset < 0x8000) {
      if (size == 4) {
        interrupts_.write(offset & ~3U, byteswap(value));
        update_interrupts();
      }
      return;
    }
    if (offset < 0x10000) {
      const std::size_t channel = (offset >> 8) & 0x7f;
      if (channel < dma_.size() && size == 4) {
        update_mesh();
        dma_[channel].write(offset & 0xfc, byteswap(value));
        update_interrupts();
      }
      return;
    }
    const int reg = static_cast<int>((offset >> 4) & 0xf);
    const auto byte = static_cast<std::uint8_t>(value >> (8 * (size - 1)));
    switch ((offset >> 12) & 0xf) {
    case 0x0:
      curio_.write(reg, byte, now_);
      break;
    case 0x2:
      write_serial(kOldSerialPlaces[std::min<std::size_t>((offset >> 1) & 7, 5)], byte);
      break;
    case 0x3:
      write_serial(reg, byte);
      break;
    case 0x4:
      if (size == 4) {
        run_sound();
        sound_.write(offset & 0xfc, byteswap(value));
      }
      break;
    case 0x6:
    case 0x7:
      write_via(static_cast<int>((offset >> 9) & 0xf), byte);
      break;
    case 0x8:
      mesh_.write(reg, byte, now_);
      break;
    case 0xd:
      nvram_high_ = byte;
      break;
    case 0xf:
      nvram_[(static_cast<std::size_t>(nvram_high_) << 5 | ((offset >> 4) & 0x1f)) % kNvramBytes] = byte;
      break;
    default:
      break;
    }
    update_mesh();
    update_interrupts();
  }
  // Command and data of channel B, then of channel A.
  std::uint8_t read_serial(int reg) {
    const int channel = (reg & 2) != 0 ? devices::Z8530::kChannelA : devices::Z8530::kChannelB;
    return reg > 3          ? std::uint8_t{0}
           : (reg & 1) != 0 ? serial_.read_data(channel, now_)
                            : serial_.read_control(channel, now_);
  }
  void write_serial(int reg, std::uint8_t value) {
    const int channel = (reg & 2) != 0 ? devices::Z8530::kChannelA : devices::Z8530::kChannelB;
    if (reg > 3) {
      return;
    }
    if ((reg & 1) != 0) {
      serial_.write_data(channel, value, now_);
    } else {
      serial_.write_control(channel, value, now_);
    }
  }

  // ---- the VIA and Cuda ----
  static int driven(const devices::Via6522::Port& port) {
    return static_cast<std::uint8_t>(~port.ddr | (port.or_ & port.ddr));
  }
  static void set_pins(devices::Via6522::Port& port, int inputs) {
    port.p = static_cast<std::uint8_t>(driven(port) & (inputs | port.ddr));
  }
  void refresh_via() {
    set_pins(via_.a, 0xff);
    set_pins(via_.b, 0xff & ~(cuda_.transfer_request() ? 0 : kTransferRequest));
    via_.a.c1 = via_.a.c2 = 1;
    via_.b.c1 = cuda_.via_clock() ? 1 : 0;
    if (!cuda_.via_data()) {
      via_.b.c2 = 0;
    }
  }
  void via_edge() {
    if ((via_edges_ & 1) == 0) {
      via_.phi2_leading();
      refresh_via();
    } else {
      refresh_via();
      via_.phi2_trailing();
      const int b = driven(via_.b);
      cuda_.set_via_lines((b & kByteAcknowledge) != 0, (b & kInProgress) != 0, via_.b.c2 != 0);
      cuda_.run_to(via_time_);
    }
    ++via_edges_;
    via_time_ = via_edges_ * kClockHz / (2 * kViaRate);
  }
  void run_via() {
    while (via_time_ <= now_) {
      via_edge();
    }
  }
  std::uint8_t read_via(int reg) {
    run_via();
    refresh_via();
    const std::uint8_t value = via_.read(reg);
    refresh_via();
    return value;
  }
  void write_via(int reg, std::uint8_t value) {
    run_via();
    via_.write(reg, value);
    refresh_via();
  }

  // The I2C bus: the clock generator and the television's encoder.
  bool i2c_changed(bool clock, bool data) override {
    clock_chip_.set_lines(clock, data && !encoder_.drives_low());
    encoder_.set_lines(clock, data && !clock_chip_.drives_low());
    if (clock_chip_.writes() != clock_writes_) {
      clock_writes_ = clock_chip_.writes();
      find_pixel_clock();
    }
    return data && !clock_chip_.drives_low() && !encoder_.drives_low();
  }
  // Apple's Athens Prime makes the pixel clock from a 20 MHz crystal, or passes on the 31.3344 MHz one.
  void find_pixel_clock() {
    enum Place : std::size_t { kSystemD = 1, kSystemN, kSystemP, kDotD, kDotN, kDotP };
    constexpr std::array<std::uint32_t, 4> kDividers{8, 4, 2, 1};
    const auto loop = [&](Place n, Place d) -> std::uint32_t {
      const std::uint32_t below = clock_chip_.get(d) & 0x3f;
      return below == 0 ? 0 : kClockCrystal / below * (clock_chip_.get(n) & 0x3f);
    };
    const std::uint32_t divider = kDividers[clock_chip_.get(kDotP) & 3];
    std::uint32_t clock = 0;
    switch ((clock_chip_.get(kDotP) >> 4) & 3) {
    case 0:
      clock = loop(kDotN, kDotD) / divider;
      break;
    case 1:
      clock = loop(kSystemN, kSystemD) / kDividers[clock_chip_.get(kSystemP) & 3] / divider;
      break;
    case 2:
      clock = kVideoCrystal / divider;
      break;
    default:
      break;
    }
    if (clock != 0) {
      pixel_clock_ = clock;
    }
  }

  // ---- interrupts ----
  void update_mesh() {
    // The channel's commands can wait for the chip: its three outputs are low when they say yes.
    const auto status = mesh_.status();
    dma_[Lines::kMeshDma].set_device_bits(0xe0, static_cast<std::uint8_t>((status.done ? 0 : 0x20) |
                                                                          (status.exception ? 0 : 0x40) |
                                                                          (status.error ? 0 : 0x80)));
    dma_[Lines::kMeshDma].run();
  }
  void update_interrupts() {
    interrupts_.set_line(Lines::kVia, via_.irq());
    interrupts_.set_line(Lines::kMesh, mesh_.interrupt());
    interrupts_.set_line(Lines::kScsi, curio_.interrupt());
    interrupts_.set_line(Lines::kSerialA, serial_.irq());
    interrupts_.set_line(kVideoLine, video_.interrupt());
    cpu_.set_interrupt(interrupts_.interrupt());
  }

  // ---- time ----
  [[nodiscard]] std::uint64_t next_event() const {
    return least(via_time_ + kViaWait, sound_time_, disc_time_, scan_time_);
  }
  void catch_up() {
    run_via();
    run_sound();
    run_disc();
    mesh_.advance(now_);
    update_mesh();
    serial_.advance(now_);
    if (now_ >= scan_time_) {
      scan();
    }
    update_interrupts();
  }
  [[nodiscard]] std::uint32_t at(std::uint64_t time) const {
    return static_cast<std::uint32_t>(time > frame_start_ ? time - frame_start_ : 0);
  }
  void play(std::size_t source, std::uint64_t time, int left, int right) {
    synth_.add_delta(at(time), left - levels_[source], right - levels_[source + 1]);
    levels_[source] = left;
    levels_[source + 1] = right;
  }
  void run_sound() {
    while (sound_time_ <= now_) {
      std::uint32_t bytes = 0;
      dma_[Lines::kSoundOutDma].pull(4, bytes);
      const auto pair = sound_.play(bytes);
      play(0, sound_time_, pair[0], pair[1]);
      sound_rest_ += static_cast<std::uint64_t>(sound_.divider()) * kClockHz;
      sound_time_ += sound_rest_ / Awacs::kClock;
      sound_rest_ %= Awacs::kClock;
    }
  }
  void run_disc() {
    while (disc_time_ <= now_) {
      const auto pair = disc_drive_.next_sample();
      play(2, disc_time_, pair[0], pair[1]);
      disc_rest_ += kClockHz;
      disc_time_ += disc_rest_ / AppleCd::kSampleRate;
      disc_rest_ %= AppleCd::kSampleRate;
    }
    if (disc_drive_.take_ejected()) {
      disc_slot_.select(std::nullopt);
    }
  }
  // The picture's end, which is a frame's, or its beginning.
  void scan() {
    const Taos::Timing& timing = video_.timing();
    if (television_hz_.num != 0) {
      // The television's encoder makes the clock, and it keeps to the broadcasters' fields.
      pixel_clock_ = static_cast<std::uint32_t>(timing.field_pixels() * television_hz_.num / television_hz_.den);
    }
    const auto clocks = [this](std::uint64_t pixels) { return pixels * kClockHz / pixel_clock_; };
    constexpr std::uint64_t kShortest = kClockHz / 100, kLongest = kClockHz / 24;
    if (video_.blank()) {
      video_.set_blank(false);
      scan_time_ += std::clamp(clocks(timing.active_pixels()), kShortest / 2, kLongest);
      return;
    }
    video_.set_blank(true);
    const std::uint64_t field = std::clamp(clocks(timing.field_pixels()), kShortest, kLongest);
    const std::uint64_t active = std::clamp(clocks(timing.active_pixels()), kShortest / 2, kLongest);
    scan_time_ += std::max<std::uint64_t>(field > active ? field - active : 0, 1000);
    field_ = field;
    frame_over_ = true;
  }
  void show() {
    const Taos::Timing& timing = video_.timing();
    width_ = timing.width;
    height_ = timing.height;
    video_.draw(pixels_, Taos::kMaxWidth);
  }

  // ---- power ----
  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    cpu_.memory_replaced();
    std::ranges::fill(video_.memory(), std::uint8_t{0});
    flash_.power_on();
    reset_line();
  }
  void reset_line() override {
    cuda_.power_on(now_);
    clock_chip_.power_on();
    clock_chip_.set_fixed(0, 0x41);
    encoder_.power_on();
    for (std::size_t i = 0; i < devices::I2cRegisters::kMost; ++i) {
      encoder_.set_fixed(i, 0x60);
    }
    reset_chips();
    held_ = true;
  }
  void reset_chips() {
    via_.reset();
    interrupts_.reset();
    mesh_.reset(now_);
    curio_.reset(now_);
    serial_.reset(now_);
    disc_drive_.reset();
    sound_.reset();
    for (Dma& channel : dma_) {
      channel.reset();
    }
    video_.reset(now_);
    aspen_pins_ = config_address_ = io_base_ = io_command_ = 0;
    refresh_via();
    update_mesh();
  }
  void release() {
    reset_chips();
    cpu_.reset();
    cpu_.set_clocks(now_);
    cpu_.flush_map();
    update_interrupts();
  }

  void read_input(const InputFrame& input) {
    for (std::size_t player = 0; player < pad_count_; ++player) {
      std::uint16_t down = 0;
      for (std::size_t index = 0; index < kPadButtons.size(); ++index) {
        if (input.pressed(buttons_[player][index])) {
          down |= kPadButtons[index].bit;
        }
      }
      pads_[player].set_buttons(down);
      pads_[player].move(input.axis(balls_[player][0]), input.axis(balls_[player][1]));
    }
    polled_ = true;
  }

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> nvram_ = std::vector<std::uint8_t>(kNvramBytes);
  std::uint8_t nvram_high_ = 0;
  std::uint32_t aspen_pins_ = 0;
  std::uint32_t config_address_ = 0;
  std::uint32_t io_base_ = 0; // where Grand Central is, once it has been told
  std::uint32_t io_command_ = 0;

  Taos video_;
  devices::MeshScsi mesh_;
  devices::Ncr53c96 curio_;
  devices::Z8530 serial_;
  AppleCd disc_drive_;
  std::array<AdbPippinPad, kPlayers> pads_;
  std::size_t pad_count_ = 1;
  devices::Cuda cuda_;
  devices::Via6522 via_;
  Lines interrupts_;
  std::array<Dma, 11> dma_{Dma(*this, 0), Dma(*this, 1), Dma(*this, 2), Dma(*this, 3), Dma(*this, 4), Dma(*this, 5),
                           Dma(*this, 6), Dma(*this, 7), Dma(*this, 8), Dma(*this, 9), Dma(*this, 10)};
  Awacs sound_;
  devices::I2cRegisters clock_chip_{0x29};
  devices::I2cRegisters encoder_{0x44};
  devices::Am29f040 flash_;

  std::uint64_t now_ = 0;
  std::uint64_t frame_start_ = 0;
  std::uint64_t via_edges_ = 0;
  std::uint64_t via_time_ = 0;
  std::uint64_t sound_time_ = 0;
  std::uint64_t sound_rest_ = 0;
  std::uint64_t disc_time_ = 0;
  std::uint64_t disc_rest_ = 0;
  std::uint64_t scan_time_ = std::uint64_t{kUsualField};
  std::uint64_t field_ = std::uint64_t{kUsualField};
  std::uint64_t flash_time_ = 0;
  std::array<std::int32_t, 4> levels_{};
  std::uint32_t clock_writes_ = 0;
  std::uint32_t pixel_clock_ = 25'175'000;
  Rational television_hz_{0, 1}; // fields, when a television is connected
  bool held_ = true;
  bool frame_over_ = false;

  std::vector<std::uint32_t> pixels_ =
      std::vector<std::uint32_t>(std::size_t{Taos::kMaxWidth} * Taos::kMaxHeight, 0xff000000);
  int width_ = 640;
  int height_ = 480;

  std::array<std::array<std::size_t, kPadButtons.size()>, kPlayers> buttons_{};
  std::array<std::array<std::size_t, 2>, kPlayers> balls_{};

  DiscSlot disc_slot_;
  SlotBay bay_;
  Cpu cpu_;
  PpcDebug<Cpu> debug_{cpu_, "PowerPC 603"};
  RamDomain ram_domain_{*this};
  ByteSpanDomain video_domain_{"VRAM", video_.memory()};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};
  ByteSpanDomain nvram_domain_{"NVRAM", std::span(nvram_)};
};

class PippinFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "pippin",
        "",
        "Pippin",
        "Bandai Pippin",
        "Vitrine contributors",
        "Apple's games console of 1996, which Bandai sold as the Atmark and the @World: a small "
        "Power Macintosh that starts each game from its CD.",
        "Bandai",
        1996};
    return kInfo;
  }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kList = firmware_list();
    return kList;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {{"", "PowerPC 603, 66 MHz", "Taos, 640 x 480 in up to 32,768 colours",
                                             "AWACS, 16-bit stereo, CD audio",
                                             "5M to 21M, 1M for the picture, 128K flash for saved games", "CD-ROM"}};
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      std::vector<SettingOption> roms;
      for (const RomVersion& rom : kWholeRoms) {
        roms.push_back({rom.value, rom.name});
      }
      roms.insert(roms.begin() + 2, {kFirstVersion, "1.0 (early 1996)"});
      schema.add_enum("rom", "ROM", "The version of the console's own software.", "1.3", roms);
      schema.add_enum("ram", "Memory in the dock", "More memory, on a card between the console and its dock.", "0",
                      {{"0", "None (5M in all)"}, {"8", "8M"}, {"16", "16M"}});
      schema.add_enum("video", "Picture for", "The switch at the back: a monitor or a television.", "vga",
                      {{"vga", "A monitor (VGA)"}, {"ntsc", "A television, NTSC"}, {"pal", "A television, PAL"}});
      schema.add_bool("second_pad", "Second pad", "A pad for a second player.", false);
      schema.add_string("rtc_start", "Clock", "The date and time when the console is switched on.",
                        "1996-10-15 10:00:00");
      return schema;
    }();
    return kSync;
  }
  [[nodiscard]] const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_bool(
          "recompiler", "Recompiler",
          "Translates the console's programs into this computer's own instructions, which is faster. What the "
          "console does stays the same.",
          true);
      return schema;
    }();
    return kSettings;
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> keys;
    for (const PadButton& button : kPadButtons) {
      const std::string name = button.name;
      keys["P1 " + name] = std::string(button.key) + ", Pad1 " + button.pad;
      keys["P2 " + name] = std::string("Pad2 ") + button.pad;
    }
    keys["P1 Right Shoulder"] += ", Mouse Left";
    return keys;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Console>(params);
  }
};

} // namespace

const emu::CoreFactory& pippin_factory() {
  static const PippinFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
