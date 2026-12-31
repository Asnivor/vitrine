// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders: Phill Harvey-Smith, Carl
// Derived from: MAME @ db241df3f0
//               src/mame/rm/rmnimbus.cpp and rmnimbus_m.cpp (the ports, the memory's maps and the interrupts)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The RM Nimbus PC-186 (1985), Research Machines' computer for British schools: an 80186 at 8 MHz that runs MS-DOS but
// isn't an IBM PC. Everything is behind I/O ports:
//
//   000  the video gate array          0E0  the AY-3-8910, whose port A feeds the voice chip and the mouse
//   080  where the RAM's banks are     0F0  the Z80 SIO: the keyboard and the serial port
//   092  the interrupts let through    400  the floppy drives and the SCSI bus
//   0A0  joysticks and mouse           480  the 6522: the printer
//   0C0  the 8031: network, settings   FF00 the 80186's own
//
// See docs/nimbus.md.

#include "cores/nimbus/nimbus.h"

#include "common/least.h"
#include "cores/nimbus/keyboard.h"
#include "cores/nimbus/peripheral_controller.h"
#include "cores/nimbus/storage.h"
#include "cores/nimbus/video.h"
#include "cores/shared/i80186_unit.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/io/via6522/via6522.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/msm5205/msm5205.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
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

constexpr int kClockHz = 8'000'000;
constexpr int kAyHz = 2'000'000;
constexpr int kVoiceHz = 384'000;
constexpr int kViaClocks = 8; // the 6522 runs at 1 MHz
constexpr int kKilobyte = 1024;
constexpr std::size_t kRomBytes = 0x10000;
constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

// Port 92h.
constexpr int kDiskEnable = 0x01;
constexpr int kVoiceEnable = 0x04;
constexpr int kMouseEnable = 0x08;
constexpr int kControllerEnable = 0x10;

// The interrupts that come in on INT0, the most urgent first, with their vectors. The SIO, which gives its own, is the
// last.
enum Source : std::uint8_t {
  kVoice,
  kDisk,
  kByteTaken,
  kStatusReady,
  kByteReady,
  kMouseUp,
  kMouseDown,
  kMouseLeft,
  kMouseRight,
  kSources
};
constexpr std::array<std::uint8_t, kSources> kVectors = {0x84, 0x80, 0x8C, 0x8E, 0x8F, 0x88, 0x89, 0x8A, 0x8B};

struct Bios {
  const char* id;
  const char* label;
  const char* even; // the firmware's names
  const char* odd;
  const char* even_sha1;
  const char* odd_sha1;
};
constexpr std::array<Bios, 6> kBioses = {{
    {"1.25a", "1.25a (December 1985)", "nimbus.bios125a.even", "nimbus.bios125a.odd",
     "32cc2485468c6a9944e505162e319a283eef8a84", "12e1a7d22439d512b221c355d641d113f0e6568e"},
    {"1.31a", "1.31a (June 1986)", "nimbus.bios131a.even", "nimbus.bios131a.odd",
     "456bbe37afcd4429cca76ba2d6bd534dfda3fc9c", "1b640163a7efbc24381c7b24976a8609c066959b"},
    {"1.32c", "1.32c (March 1987)", "nimbus.bios132c.even", "nimbus.bios132c.odd",
     "4348b293f5c443453c08663809bfa5c462222137", "1db5e3ff8bb237f006b53d5f91b080f99e95a58e"},
    {"1.32d", "1.32d (January 1989)", "nimbus.bios132d.even", "nimbus.bios132d.odd",
     "29309cb8bfe9256d4684f3e6575e3720b0dcacd4", "b5cb16df23bd30af5556660364e4733790f99164"},
    {"1.32f", "1.32f (November 1989)", "nimbus.bios132f.even", "nimbus.bios132f.odd",
     "af806405ec6fbc20385705f90d5059a47de17b08", "da7f828f7f96087518bea1a3d89fee59b283b4ba"},
    {"1.40d", "1.40d (February 1990)", "nimbus.bios140d.even", "nimbus.bios140d.odd",
     "3baa369a0e7ef138ca29aae0ee8a89ab670a02b9", "82e0dcdc6c7a83339af68d6cb61211fcb14bed88"},
}};
constexpr std::string_view kDefaultBios = "1.32f";
constexpr const char* kControllerRom = "nimbus.controller";
constexpr const char* kControllerRomSha1 = "0f11e0b7386c6368d20e1fc7a6196d670f924825";
constexpr const char* kSettingsRom = "nimbus.settings";
constexpr const char* kSettingsRomSha1 = "0b6607f008dd92d6ab9af62b0b042fc3f5f4461c";

// The three banks of RAM, on the board and on the expansion card, in kilobytes.
struct MemorySize {
  int kilobytes;
  std::array<int, 3> banks;
};
constexpr std::array<MemorySize, 7> kMemorySizes = {{{128, {128, 0, 0}},
                                                     {256, {128, 128, 0}},
                                                     {384, {128, 128, 128}},
                                                     {512, {512, 0, 0}},
                                                     {640, {512, 128, 0}},
                                                     {1024, {512, 512, 0}},
                                                     {1536, {512, 512, 512}}}};

const Bios& find_bios(std::string_view id) {
  const auto found = std::ranges::find_if(kBioses, [&](const Bios& bios) { return id == bios.id; });
  return found != kBioses.end() ? *found : kBioses.front();
}

const MemorySize& find_memory(std::string_view kilobytes) {
  const auto found = std::ranges::find_if(
      kMemorySizes, [&](const MemorySize& size) { return kilobytes == std::to_string(size.kilobytes); });
  return found != kMemorySizes.end() ? *found : kMemorySizes.back();
}

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, const char* id, std::size_t size) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    throw std::runtime_error(std::string("The RM Nimbus needs its firmware (") + id + "): see the firmware manager.");
  }
  return std::move(*data);
}

class Nimbus final : public MachineBase, private OnScreenKeyboard, private Printer, private SaveRam {
public:
  explicit Nimbus(const CoreCreateParams& params)
      : MachineBase("RM Nimbus Controller", kClockHz, nimbus::Video::kFrameClocks),
        memory_(find_memory(params.sync_settings.get_string("memory"))),
        ram_(static_cast<std::size_t>(memory_.kilobytes) * kKilobyte), keyboard_(controller_),
        controller_8031_(load_rom(params, kControllerRom, 4096), kClockHz), storage_(kClockHz), unit_(*this) {
    load_bios(params);
    load_settings_rom(params);
    add_inputs();
    ay_.init(kAyHz, kClockHz, frame_cycles_);
    ay_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
    ay_.set_pan(devices::Ay3891x::Pan::Mono);

    ram_domain_.rebind(ram_);
    rom_domain_.rebind(rom_);
    video_domain_.rebind(video_.memory());
    add_domain(ram_domain_);
    add_domain(unit_.bus_domain());
    add_domain(video_domain_);
    add_domain(rom_domain_);
    offer_debugger(unit_);
    storage_.attach(media_);
    offer<MediaBay>(media_);
    offer<DriveActivity>(storage_.reports());
    offer<DiskInfo>(storage_.reports());
    offer<DriveLight>(storage_.reports());
    offer<OnScreenKeyboard>(*this);
    offer<Printer>(*this);
    offer<SaveRam>(*this);
    sio_.set_transmit_listener(&Nimbus::serial_sent, this);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printed_.clear();
    begin_frame(input);
    keyboard_.sample(input);
    sample_controls(input);
    unit_.run(clock_ - frame_cycle_ + frame_cycles_);
    run_to(unit_.now());
    ay_.end_frame(synth_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kVirtualWidth = 768;
    constexpr int kVirtualHeight = 576;
    return {video_.picture().data(), nimbus::Video::kWidth, nimbus::Video::kHeight,
            nimbus::Video::kWidth,   kVirtualWidth,         kVirtualHeight};
  }

  void put_settings(const SettingsValues& settings) override {
    ay_.set_volume(static_cast<int>(settings.get_int("volume")));
    voice_volume_ = static_cast<int>(settings.get_int("voice_volume"));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("nimbus", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("memory_control", memory_control_);
      archive.sync("enables", enables_);
      archive.sync("joystick", joystick_);
      archive.sync("pending", pending_);
      archive.sync("levels", levels_);
      archive.sync("via_clock", via_clock_);
      archive.sync("strobe", strobe_);
      archive.sync("acknowledge", acknowledge_);
      archive.sync("next_key", next_key_);
      archive.sync("serial_clock_a", serial_clocks_[0]);
      archive.sync("serial_clock_b", serial_clocks_[1]);
      archive.sync("voice_on", voice_on_);
      archive.sync("voice_mode", voice_mode_);
      archive.sync("voice_time", voice_time_);
      archive.sync("voice_high", voice_high_);
      archive.sync("voice_level", voice_level_);
      archive.sync("mouse_time", mouse_time_);
      archive.sync("mouse_left_x", mouse_left_[0]);
      archive.sync("mouse_left_y", mouse_left_[1]);
      archive.sync("mouse_place_x", mouse_place_[0]);
      archive.sync("mouse_place_y", mouse_place_[1]);
      video_.sync_state(archive);
      keyboard_.sync_state(archive);
      controller_8031_.sync_state(archive);
      storage_.sync_state(archive);
      sio_.sync_state(archive);
      via_.sync_state(archive);
      ay_.sync_state(archive);
      voice_.sync_state(archive);
      if (archive.is_reading()) {
        map_memory();
      }
      unit_.sync_state(archive);
    });
  }

  // ---- the 80186's board (see I80186Unit) ----
  devices::X86Page page(std::uint32_t address) {
    if (address >= kRomStart) {
      return {&rom_[address - kRomStart], nullptr, 0};
    }
    std::uint8_t* memory = block_of(address);
    return {memory, memory, 0};
  }
  std::uint8_t read_memory(std::uint32_t) { return 0xFF; }
  void write_memory(std::uint32_t, std::uint8_t) {}
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    if (address >= kRomStart) {
      return rom_[address - kRomStart];
    }
    const std::ptrdiff_t block = blocks_[address / kBlock];
    return block >= 0 ? ram_[static_cast<std::size_t>(block) + address % kBlock] : std::uint8_t{0xFF};
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (address < kRomStart && block_of(address) != nullptr) {
      *block_of(address) = value;
    }
  }

  std::uint16_t read_io(std::uint16_t port, std::uint16_t mask) {
    if (port <= 0x30) {
      return video_.read(port, unit_.now());
    }
    if ((mask & 0xFF) == 0) {
      return 0;
    }
    const std::uint16_t value = read_port(port);
    update_lines();
    return value;
  }

  void write_io(std::uint16_t port, std::uint16_t value, std::uint16_t mask) {
    if (port <= 0x30) {
      video_.write(port, value);
      return;
    }
    if ((mask & 0xFF) != 0) {
      write_port(port, static_cast<std::uint8_t>(value));
      update_lines();
    }
  }

  std::uint8_t cascade_vector(int /*pin*/) {
    std::uint8_t vector = 0;
    if (pending_ != 0) {
      const int source = std::countr_zero(static_cast<unsigned>(pending_));
      pending_ = static_cast<std::uint16_t>(pending_ & (pending_ - 1));
      vector = kVectors[static_cast<std::size_t>(source)];
    } else {
      vector = sio_.acknowledge();
    }
    // The line falls with each acknowledge, so another one that waits makes a new edge.
    unit_.peripherals().set_interrupt_pin(0, false);
    update_lines();
    return vector;
  }

  void run_to(std::int64_t now) {
    if (now < clock_) {
      return;
    }
    advance_clock(static_cast<int>(now - clock_));
    video_.run_to(now);
    storage_.run_to(now);
    controller_8031_.run_to(now);
    run_via(now);
    run_serial(now);
    if (now >= voice_time_) {
      run_voice(now);
    }
    if (now >= mouse_time_) {
      move_mouse(now);
    }
    update_lines();
  }

  [[nodiscard]] std::int64_t next_event() const {
    std::int64_t next = least(video_.next_event(), storage_.next_event(), voice_time_, mouse_time_);
    if (keyboard_.waiting()) {
      next = std::min(next, next_key_);
    }
    for (std::size_t channel = 0; channel < serial_clocks_.size(); ++channel) {
      if (sio_.tx_busy(static_cast<int>(channel))) {
        next = std::min(next, serial_clocks_[channel]);
      }
    }
    return next;
  }

private:
  static constexpr std::uint32_t kRomStart = 0xF0000;
  static constexpr std::uint32_t kBlock = 0x20000;
  static constexpr std::size_t kBlocks = 8;

  // ---- what is fitted ----
  void load_bios(const CoreCreateParams& params) {
    const Bios& bios = find_bios(params.sync_settings.get_string("bios"));
    const auto even = load_rom(params, bios.even, kRomBytes / 2);
    const auto odd = load_rom(params, bios.odd, kRomBytes / 2);
    rom_.resize(kRomBytes);
    for (std::size_t i = 0; i < even.size(); ++i) {
      rom_[i * 2] = even[i];
      rom_[i * 2 + 1] = odd[i];
    }
  }

  void load_settings_rom(const CoreCreateParams& params) {
    const auto data = params.firmware ? params.firmware(kSettingsRom) : std::nullopt;
    if (data) {
      default_settings_ = *data;
    }
    controller_8031_.load_settings(default_settings_);
  }

  void add_inputs() {
    static constexpr std::array<const char*, 5> kDirections{"Left", "Right", "Down", "Up", "Fire"};
    for (std::size_t stick = 0; stick < joysticks_.size(); ++stick) {
      for (std::size_t i = 0; i < kDirections.size(); ++i) {
        joysticks_[stick][i] =
            controller_.add_button("P" + std::to_string(stick + 1) + " " + kDirections[i], "Joysticks");
      }
    }
    mouse_axes_[0] = controller_.add_axis("P1 Mouse X", {-127, 127, 0}, "Mouse");
    mouse_axes_[1] = controller_.add_axis("P1 Mouse Y", {-127, 127, 0}, "Mouse");
    mouse_buttons_[0] = controller_.add_button("P1 Mouse Left", "Mouse");
    mouse_buttons_[1] = controller_.add_button("P1 Mouse Right", "Mouse");
    add_power_buttons();
  }

  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    std::ranges::fill(video_.memory(), std::uint8_t{0});
    reset_line();
  }

  void reset_line() override {
    memory_control_ = 0x07;
    map_memory();
    enables_ = 0;
    pending_ = 0;
    levels_ = 0;
    joystick_ = 0;
    voice_on_ = false;
    voice_time_ = kNever;
    voice_high_ = false;
    set_voice_level(0);
    voice_mode_ = 5;
    voice_.set_mode(voice_mode_);
    voice_.set_reset(true);
    mouse_time_ = kNever;
    mouse_left_ = {};
    strobe_ = false;
    acknowledge_ = 0;
    video_.reset();
    keyboard_.reset();
    controller_8031_.reset();
    storage_.reset();
    sio_.reset();
    sio_.set_cts(0, true); // the serial printer is ready
    via_.reset();
    ay_.reset();
    unit_.reset();
    unit_.refresh_pages();
  }

  // ---- memory ----
  std::uint8_t* block_of(std::uint32_t address) {
    const std::ptrdiff_t block = blocks_[address / kBlock];
    return block >= 0 ? &ram_[static_cast<std::size_t>(block) + address % kBlock] : nullptr;
  }

  // Port 80h: small banks lie one after another; with large ones, two of the three make the two halves.
  void map_memory() {
    const int select = memory_control_ & 0x1F;
    if ((select & 7) != 7) {
      return;
    }
    blocks_.fill(-1);
    for (std::size_t block = 0; block < kBlocks; ++block) {
      const bool upper = block >= 4;
      int bank = -1;
      switch (select) {
      case 0x07:
        bank = block < 3 ? static_cast<int>(block) : -1;
        break;
      case 0x1F:
        bank = upper ? 1 : 0;
        break;
      case 0x0F:
        bank = upper ? 0 : 1;
        break;
      case 0x17:
        bank = upper ? 2 : 1;
        break;
      default:
        break;
      }
      const int offset = select == 0x07 ? 0 : static_cast<int>(block % 4) * 128;
      if (bank < 0 || offset >= memory_.banks[static_cast<std::size_t>(bank)]) {
        continue;
      }
      int start = 0;
      for (int before = 0; before < bank; ++before) {
        start += memory_.banks[static_cast<std::size_t>(before)];
      }
      blocks_[block] = static_cast<std::ptrdiff_t>(start + offset) * kKilobyte;
    }
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(int port) {
    switch (port) {
    case 0x80:
      return memory_control_;
    case 0x92:
      return enables_;
    case 0xA0:
      polled_ = true;
      return joystick_directions();
    case 0xA4:
      polled_ = true;
      return joystick_and_mouse_buttons();
    case 0xC0:
    case 0xC2:
      return controller_8031_.read(port == 0xC2);
    case 0xF0:
    case 0xF2:
    case 0xF4:
    case 0xF6: {
      const int channel = port >> 1 & 1;
      polled_ = polled_ || port == 0xF0;
      return sio_.read(channel, (port & 4) != 0);
    }
    default:
      break;
    }
    if (port >= 0xE0 && port < 0xF0) {
      return (port & 2) == 0 ? static_cast<std::uint8_t>(ay_.read()) : std::uint8_t{0};
    }
    if (port >= 0x400 && port < 0x420) {
      return storage_.read(port);
    }
    if (port >= 0x480 && port < 0x4A0) {
      return via_.read(port >> 1 & 15);
    }
    return 0;
  }

  void write_port(int port, std::uint8_t value) {
    switch (port) {
    case 0x80:
      memory_control_ = value;
      map_memory();
      unit_.refresh_pages();
      return;
    case 0x92:
      write_enables(value);
      return;
    case 0xA0:
    case 0xA2:
      joystick_ = port >> 1 & 1;
      return;
    case 0xB0:
    case 0xB2:
      voice_on_ = port == 0xB0;
      return;
    case 0xC0:
    case 0xC2:
      controller_8031_.write(port == 0xC2, value);
      return;
    case 0xF0:
    case 0xF2:
    case 0xF4:
    case 0xF6:
      write_serial(port >> 1 & 1, (port & 4) != 0, value);
      return;
    default:
      break;
    }
    if (port >= 0xE0 && port < 0xF0) {
      if ((port & 2) == 0) {
        ay_.select_register(value & 0x0F);
      } else {
        write_sound(value);
      }
    } else if (port >= 0x400 && port < 0x420) {
      storage_.write(port, value);
    } else if (port >= 0x480 && port < 0x4A0) {
      via_.write(port >> 1 & 15, value);
    }
  }

  // ---- interrupts and DMA ----
  void set_source(Source source, bool level) {
    const auto bit = static_cast<std::uint16_t>(1U << source);
    if (!level) {
      levels_ = static_cast<std::uint16_t>(levels_ & ~bit);
      pending_ = static_cast<std::uint16_t>(pending_ & ~bit);
    } else if ((levels_ & bit) == 0) {
      levels_ |= bit;
      pending_ |= bit;
    }
  }
  void give_once(Source source) { pending_ = static_cast<std::uint16_t>(pending_ | 1U << source); }

  void update_lines() {
    const std::uint8_t given = controller_8031_.take_interrupts();
    if (given != 0 && (enables_ & kControllerEnable) != 0) {
      using Controller = nimbus::PeripheralController;
      if ((given & Controller::kByteTaken) != 0) {
        give_once(kByteTaken);
      }
      if ((given & Controller::kStatusReady) != 0) {
        give_once(kStatusReady);
      }
      if ((given & Controller::kByteReady) != 0) {
        give_once(kByteReady);
      }
    }
    set_source(kDisk, storage_.interrupt() && (enables_ & kDiskEnable) != 0);
    unit_.peripherals().set_interrupt_pin(0, pending_ != 0 || sio_.interrupt_request());
    unit_.peripherals().set_interrupt_pin(3, via_.irq());
    unit_.peripherals().set_dma_request(1, storage_.dma_request());
  }

  void write_enables(std::uint8_t value) {
    enables_ = value;
    const bool voice = (value & kVoiceEnable) != 0;
    voice_.set_reset(!voice);
    if (voice && voice_time_ == kNever) {
      voice_time_ = clock_ + voice_half_period();
      voice_high_ = false;
    }
    if ((value & kMouseEnable) == 0) {
      for (const Source source : {kMouseUp, kMouseDown, kMouseLeft, kMouseRight}) {
        set_source(source, false);
      }
    }
  }

  // ---- the serial chip ----
  static constexpr std::int64_t kKeyClocks = kClockHz / 960; // ten bits at 9600 baud

  void run_serial(std::int64_t now) {
    if (keyboard_.waiting() && now >= next_key_) {
      sio_.receive(0, keyboard_.take());
      next_key_ = now + kKeyClocks;
    }
    for (std::size_t channel = 0; channel < serial_clocks_.size(); ++channel) {
      const int line = static_cast<int>(channel);
      const std::int64_t period = unit_.peripherals().timer_period(channel);
      while (sio_.tx_busy(line) && serial_clocks_[channel] <= now) {
        sio_.clock(line);
        serial_clocks_[channel] += period > 0 ? period : nimbus::Video::kLineClocks;
      }
    }
  }

  void write_serial(int channel, bool control, std::uint8_t value) {
    const bool was_busy = sio_.tx_busy(channel);
    sio_.write(channel, control, value);
    if (!was_busy && sio_.tx_busy(channel)) {
      const auto index = static_cast<std::size_t>(channel);
      serial_clocks_[index] = clock_ + std::max<std::int64_t>(unit_.peripherals().timer_period(index), 1);
    }
  }

  // ---- the printer ----
  // Port A is the data, CA2 the strobe and CA1 the printer's acknowledge. The printer takes every byte at once.
  void run_via(std::int64_t now) {
    constexpr int kAcknowledgeCycles = 5;
    while (via_clock_ + kViaClocks <= now) {
      via_clock_ += kViaClocks;
      (void)via_.phi2_leading();
      const bool strobe = via_.a.c2 != 0;
      if (strobe_ && !strobe) {
        printed_.push_back(static_cast<std::uint8_t>((via_.a.or_ & via_.a.ddr) | ~via_.a.ddr));
        acknowledge_ = kAcknowledgeCycles * 2;
      }
      strobe_ = strobe;
      if (acknowledge_ > 0) {
        --acknowledge_;
      }
      via_.a.c1 = acknowledge_ > 0 && acknowledge_ <= kAcknowledgeCycles ? 0 : 1;
      (void)via_.phi2_trailing();
    }
  }

  // The SIO's channel A hears the keyboard, and its other direction is MS-DOS's printer.
  static void serial_sent(void* context, int channel, std::uint8_t character) {
    if (channel == 0) {
      static_cast<Nimbus*>(context)->printed_.push_back(character);
    }
  }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  // ---- sound ----
  void write_sound(std::uint8_t value) {
    constexpr int kPortA = 14;
    constexpr int kPortB = 15;
    ay_.update(synth_, static_cast<int>(sound_time()));
    ay_.write(value);
    if (ay_.selected_register() == kPortA) {
      voice_.write_data(value);
      look_at_mouse();
    } else if (ay_.selected_register() == kPortB && voice_on_) {
      voice_mode_ = static_cast<std::uint8_t>(value & 7);
      voice_.set_mode(voice_mode_);
    }
  }

  [[nodiscard]] std::int64_t voice_half_period() const {
    const int clocks = voice_.sample_clocks() > 0 ? voice_.sample_clocks() : 48;
    return std::int64_t{clocks} * kClockHz / kVoiceHz / 2;
  }

  // The voice chip's sampling clock: its rise is the interrupt, and with its fall the chip takes the value.
  void run_voice(std::int64_t now) {
    if ((enables_ & kVoiceEnable) == 0) {
      set_source(kVoice, false);
      voice_time_ = kNever;
      set_voice_level(voice_.sample());
      return;
    }
    voice_high_ = !voice_high_;
    set_source(kVoice, voice_high_);
    if (!voice_high_) {
      set_voice_level(voice_.sample());
    }
    voice_time_ = std::max(voice_time_ + voice_half_period(), now);
  }

  void set_voice_level(int level) {
    constexpr int kFullVolume = 100;
    constexpr int kGain = 5;
    const int heard = level * kGain * voice_volume_ / kFullVolume;
    synth_.add_delta(sound_time(), heard - voice_level_, heard - voice_level_);
    voice_level_ = heard;
  }

  // ---- mouse and joysticks ----
  void sample_controls(const InputFrame& input) {
    for (std::size_t stick = 0; stick < joysticks_.size(); ++stick) {
      int down = 0;
      for (std::size_t i = 0; i < joysticks_[stick].size(); ++i) {
        down |= input.pressed(joysticks_[stick][i]) ? 1 << i : 0;
      }
      joystick_down_[stick] = static_cast<std::uint8_t>(down);
    }
    for (std::size_t axis = 0; axis < mouse_axes_.size(); ++axis) {
      constexpr int kMostSteps = 200; // what is left over from a fast movement
      mouse_left_[axis] = std::clamp(mouse_left_[axis] + input.axis(mouse_axes_[axis]), -kMostSteps, kMostSteps);
      mouse_down_[axis] = input.pressed(mouse_buttons_[axis]);
    }
    if (mouse_time_ == kNever && (mouse_left_[0] != 0 || mouse_left_[1] != 0)) {
      mouse_time_ = clock_;
    }
  }

  // The wheels' light barriers, a quarter of a period at a time.
  void move_mouse(std::int64_t now) {
    constexpr int kStepClocks = kClockHz / 2500;
    for (std::size_t axis = 0; axis < mouse_left_.size(); ++axis) {
      const int step = mouse_left_[axis] > 0 ? 1 : mouse_left_[axis] < 0 ? -1 : 0;
      mouse_left_[axis] -= step;
      mouse_place_[axis] = (mouse_place_[axis] + step) & 3;
    }
    mouse_time_ = mouse_left_[0] != 0 || mouse_left_[1] != 0 ? now + kStepClocks : kNever;
    look_at_mouse();
  }

  [[nodiscard]] bool phase_a(std::size_t axis) const { return mouse_place_[axis] < 2; }
  [[nodiscard]] bool phase_b(std::size_t axis) const { return mouse_place_[axis] == 1 || mouse_place_[axis] == 2; }

  // An axis interrupts when its two phases differ, or when they are equal: the AY's port A says which, and the BIOS
  // turns it round after each. One phase chooses the vector, from which with the last one the BIOS has the direction.
  void look_at_mouse() {
    constexpr int kPortA = 14;
    const int polarity = ay_.registers()[kPortA];
    const bool enabled = (enables_ & kMouseEnable) != 0;
    const bool x = enabled && (phase_a(0) != phase_b(0)) != ((polarity & 0x40) != 0);
    const bool y = enabled && (phase_a(1) != phase_b(1)) != ((polarity & 0x80) != 0);
    set_source(kMouseLeft, x && phase_a(0));
    set_source(kMouseRight, x && !phase_a(0));
    set_source(kMouseDown, y && phase_b(1));
    set_source(kMouseUp, y && !phase_b(1));
  }

  // Right pulls left's contact with it, and up pulls down's.
  [[nodiscard]] std::uint8_t joystick_directions() const {
    int down = joystick_down_[static_cast<std::size_t>(joystick_)] & 0x0F;
    down |= (down & 0x02) != 0 ? 0x01 : 0;
    down |= (down & 0x08) != 0 ? 0x04 : 0;
    return static_cast<std::uint8_t>(0xF0 | down);
  }

  [[nodiscard]] std::uint8_t joystick_and_mouse_buttons() const {
    constexpr int kFire = 0x10;
    int value = 0xC0;
    value |= phase_b(0) ? 0x01 : 0;
    value |= phase_a(0) ? 0x02 : 0;
    value |= phase_a(1) ? 0x04 : 0;
    value |= phase_b(1) ? 0x08 : 0;
    value |= mouse_down_[1] || (joystick_down_[1] & kFire) != 0 ? 0x10 : 0;
    value |= mouse_down_[0] || (joystick_down_[0] & kFire) != 0 ? 0x20 : 0;
    return static_cast<std::uint8_t>(value);
  }

  // ---- OnScreenKeyboard and SaveRam ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"nimbus"}; }

  [[nodiscard]] std::string save_ram_name() const override { return "Nimbus-settings"; }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override { return controller_8031_.settings(); }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    controller_8031_.load_settings(data.size() == default_settings_.size() ? data : std::span(default_settings_));
  }

  const MemorySize& memory_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_;
  std::array<std::ptrdiff_t, kBlocks> blocks_{};
  std::vector<std::uint8_t> default_settings_ = std::vector<std::uint8_t>(32, 0xFF);

  nimbus::Video video_;
  nimbus::Keyboard keyboard_;
  nimbus::PeripheralController controller_8031_;
  nimbus::Storage storage_;
  SlotBay media_;
  devices::Z80Dart sio_;
  devices::Via6522 via_;
  devices::Ay3891x ay_;
  devices::Msm5205 voice_;

  std::uint8_t memory_control_ = 0x07;
  std::uint8_t enables_ = 0;
  std::uint16_t pending_ = 0; // interrupts that wait, a bit for each Source
  std::uint16_t levels_ = 0;  // and the lines that ask for them

  std::int64_t via_clock_ = 0;
  bool strobe_ = false;
  int acknowledge_ = 0;
  std::vector<std::uint8_t> printed_;
  std::int64_t next_key_ = 0;
  std::array<std::int64_t, 2> serial_clocks_{};

  bool voice_on_ = false;
  std::uint8_t voice_mode_ = 5;
  std::int64_t voice_time_ = kNever;
  bool voice_high_ = false;
  int voice_level_ = 0;
  int voice_volume_ = 75;

  std::array<std::array<std::size_t, 5>, 2> joysticks_{};
  std::array<std::uint8_t, 2> joystick_down_{};
  int joystick_ = 0; // the one read
  std::array<std::size_t, 2> mouse_axes_{};
  std::array<std::size_t, 2> mouse_buttons_{};
  std::array<bool, 2> mouse_down_{};
  std::array<int, 2> mouse_left_{}; // steps still to go
  std::array<int, 2> mouse_place_{};
  std::int64_t mouse_time_ = kNever;

  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain video_domain_{"Video RAM", std::span<std::uint8_t>{}};
  I80186Unit<Nimbus> unit_;
};

class NimbusFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "RM ");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"nimbus",
                                "",
                                "RM Nimbus",
                                "RM Nimbus",
                                "Phill Harvey-Smith, Carl, Vitrine contributors",
                                "Research Machines' computer for British schools: an 80186 that runs MS-DOS and has "
                                "colour graphics, sound and speech of its own.",
                                "Research Machines",
                                1985};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Intel 80186, 8 MHz; Intel 8031", "gate array, bitmaps of 320x250 and 640x250",
         "General Instrument AY-3-8910 and Oki MSM5205", "128K to 1.5 MB, 64K video",
         "3.5\" floppy disk (WD2793), SCSI hard disk"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The PC-186, the only Nimbus with an 80186.", "pc-186",
                      {{"pc-186", "Nimbus PC-186"}});
      std::vector<SettingOption> versions;
      for (const Bios& bios : kBioses) {
        versions.push_back({bios.id, bios.label});
      }
      schema.add_enum("bios", "BIOS", "The ROMs. SCSI hard disks need 1.32 or later.", std::string(kDefaultBios),
                      std::move(versions));
      std::vector<SettingOption> sizes;
      for (const MemorySize& size : kMemorySizes) {
        const std::string number = std::to_string(size.kilobytes);
        sizes.push_back({number, number + "K"});
      }
      schema.add_enum("memory", "RAM", "What the board and its expansion card hold.", "1024", std::move(sizes));
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The AY-3-8910.", 75, 0, 100);
      schema.add_int("voice_volume", "Speech volume", "The voice chip.", 75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      constexpr std::uint64_t kHalf = kRomBytes / 2;
      for (const Bios& bios : kBioses) {
        const bool usual = bios.id == kDefaultBios;
        const std::string label = std::string("RM Nimbus: BIOS ") + bios.label;
        list.push_back({bios.even, label + ", even bytes", usual, {{bios.even_sha1, kHalf, label + ", even bytes"}}});
        list.push_back({bios.odd, label + ", odd bytes", usual, {{bios.odd_sha1, kHalf, label + ", odd bytes"}}});
      }
      list.push_back({kControllerRom,
                      "RM Nimbus: peripheral controller (8031)",
                      true,
                      {{kControllerRomSha1, 4096, "RM Nimbus: peripheral controller 1.02u"}}});
      list.push_back({kSettingsRom,
                      "RM Nimbus: settings memory as delivered",
                      false,
                      {{kSettingsRomSha1, 32, "RM Nimbus: settings memory"}}});
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = nimbus::Keyboard::bindings();
    bindings["P1 Mouse Left"] = "Mouse Left";
    bindings["P1 Mouse Right"] = "Mouse Right";
    for (const char* direction : {"Left", "Right", "Up", "Down"}) {
      const std::string name = direction;
      bindings["P1 " + name] = "Pad1 " + name;
      bindings["P2 " + name] = "Pad2 " + name;
    }
    bindings["P1 Fire"] = "Pad1 A";
    bindings["P2 Fire"] = "Pad2 A";
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Nimbus>(params);
  }
};

} // namespace

const emu::CoreFactory& nimbus_factory() {
  static const NimbusFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
