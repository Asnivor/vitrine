// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// copyright-holders:Sergey Svishchev
// Derived from: MAME @ db241df3f0
//               src/mame/pc/poisk1.cpp and src/devices/bus/isa/p1_fdc.cpp (the memory, the ports, the trap and the
//   picture)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// The Poisk (Kiev, 1989): a home computer that runs a PC's programs. It has no 6845 and no text screen: its picture is
// always one of dots, and when a program writes a character to the display's memory or one of a CGA's registers, the
// board keeps the address and the data and interrupts the processor (NMI); the ROM then draws the character. Its ports:
//
//   20  8259                        60, 69-6B  8255: the keyboard's lines, and part of the picture's mode
//   28  what the trap caught        68, 61-63  8255: colours and mode, the loudspeaker, the beam and the tape
//   40  8253                        C0-C7      the disk card: a WD1793, and a register
//   3D4, 3D5, 3D8, 3D9  trapped     3DA        the second 8255's port C again

#include "cores/ibmpc/color_monitor.h"
#include "cores/poisk/machines.h"
#include "cores/poisk/soviet_pc.h"
#include "devices/io/ppi8255/ppi8255.h"

namespace vitrine::cores::poisk {
namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 5'000'000; // 15 MHz / 3
constexpr int kDotsPerClock = 3;
constexpr int kLineDots = 912;
constexpr int kLines = 262;
constexpr int kWidth = 640;
constexpr int kHeight = 200;
// What a monitor shows of it, with a border: that it is black is a guess.
constexpr int kShownWidth = 720;
constexpr int kShownHeight = 240;
constexpr int kFrameClocks = kLines * kLineDots / kDotsPerClock;

constexpr std::uint32_t kVideoStart = 0xB8000;
constexpr std::uint32_t kVideoEnd = 0xC0000;
constexpr std::uint32_t kTrapEnd = 0xBC000; // of the first half of it, which a program sees as a CGA's
constexpr std::size_t kVideoBytes = kVideoEnd - kVideoStart;
constexpr std::uint32_t kCartridgeStart = 0xC0000;
constexpr std::size_t kCartridgeBytes = 0x2000;
constexpr std::uint32_t kDiskRomStart = 0xE0000;
constexpr std::size_t kDiskRomBytes = 0x800;
constexpr std::uint32_t kRomStart = 0xFE000;
constexpr std::size_t kRomBytes = 0x2000;

std::size_t ram_bytes(const CoreCreateParams& params) {
  constexpr std::size_t kKilobyte = 1024;
  const std::string kilobytes = params.sync_settings.get_string("ram_poisk");
  for (const std::size_t size : {std::size_t{128}, std::size_t{640}}) {
    if (kilobytes == std::to_string(size)) {
      return size * kKilobyte;
    }
  }
  return 512 * kKilobyte;
}

class Poisk1 final : public SovietPc<Poisk1> {
public:
  static constexpr std::array<int, 1> kFloppyWaitPorts{0xC4};

  explicit Poisk1(const CoreCreateParams& params)
      : SovietPc({"Poisk Controller", kClockHz, kFrameClocks, poisk_keys(), ram_bytes(params),
                  params.sync_settings.get_string("drives") == "360"}),
        rom_(load_firmware(params, "poisk.bios-" + params.sync_settings.get_string("rom_poisk"), kRomBytes)),
        disk_rom_(load_firmware(params, "poisk.disk-" + params.sync_settings.get_string("disk_rom"), kDiskRomBytes)) {
    if (const std::string test = params.sync_settings.get_string("test_cartridge"); test != "none") {
      cartridge_ = load_firmware(params, "poisk.test-" + test, kCartridgeBytes);
    }
    video_domain_.rebind(video_);
    rom_domain_.rebind(rom_);
    add_domain(video_domain_);
    add_domain(rom_domain_);
    picture_.assign(static_cast<std::size_t>(kShownWidth * kShownHeight), 0xFF000000);
    put_settings(params.settings);
    power_on();
  }

  [[nodiscard]] VideoView video() const override {
    constexpr int kVirtualHeight = 576; // as a CGA's is shown
    return {picture_.data(), kShownWidth, kShownHeight, kShownWidth, kShownWidth, kVirtualHeight};
  }

  void sync_state(StateArchive& archive) override {
    sync_common(archive);
    archive.section("poisk", 1, [&] {
      archive.sync_array("video", std::span(video_));
      archive.sync_array("trap", std::span(trap_));
      archive.sync("colours", colours_);
      archive.sync("mode", mode_);
      archive.sync("line", line_);
      archive.sync("line_start", line_start_);
      keys_.sync_state(archive);
      board_.sync_state(archive);
    });
  }

  // ---- memory ----
  std::uint8_t read_byte(std::uint32_t address) const { return peek(address); }
  void write_byte(std::uint32_t address, std::uint8_t value) {
    poke(address, value);
    constexpr std::uint8_t kTrapOff = 0x08;
    if (address >= kVideoStart && address < kTrapEnd && (colours_ & kTrapOff) == 0) {
      const std::uint32_t offset = address - kVideoStart;
      trap(static_cast<std::uint8_t>(offset & 0xFF), static_cast<std::uint8_t>(0x80 | offset >> 8), value);
    }
  }
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const {
    if (address < ram_.size()) {
      return ram_[address];
    }
    if (address >= kRomStart) {
      return rom_[address - kRomStart];
    }
    if (address >= kVideoStart && address < kVideoEnd) {
      return video_[address - kVideoStart];
    }
    if (address >= kDiskRomStart && address < kDiskRomStart + kDiskRomBytes) {
      return disk_rom_[address - kDiskRomStart];
    }
    if (address >= kCartridgeStart && address - kCartridgeStart < cartridge_.size()) {
      return cartridge_[address - kCartridgeStart];
    }
    return 0xFF;
  }
  void poke(std::uint32_t address, std::uint8_t value) {
    if (address < ram_.size()) {
      ram_[address] = value;
    } else if (address >= kVideoStart && address < kVideoEnd) {
      video_[address - kVideoStart] = value;
    }
  }

  // ---- ports ----
  [[nodiscard]] int read_port(int port) {
    switch (port) {
    case 0x20:
    case 0x21:
      return interrupts_.read(port & 1);
    case 0x28:
      unit_.cpu().set_nmi(false);
      return trap_[0];
    case 0x29:
      return trap_[1];
    case 0x2A:
      return trap_[2];
    case 0x40:
    case 0x41:
    case 0x42:
    case 0x43:
      return timers_.read(port & 3);
    case 0x60:
      return keys_.read(0);
    case 0x69:
    case 0x6A:
    case 0x6B:
      return keys_.read(port & 3);
    case 0x68:
      return board_.read(0);
    case 0x61:
    case 0x62:
    case 0x63:
      return board_.read(port & 3);
    case 0xC0:
    case 0xC1:
    case 0xC2:
    case 0xC3:
      return read_floppy(port);
    case 0xC4:
      return floppy_.data_request() ? 1 : 0;
    case 0xC6:
      return 0;
    case 0x3D4:
    case 0x3D5:
    case 0x3D8:
    case 0x3D9:
      trap(static_cast<std::uint8_t>(port & 0xFF), 0x43, 0);
      return 0;
    case 0x3DA:
      return board_.read(2);
    default:
      return 0xFF;
    }
  }

  void write_port(int port, std::uint8_t value) {
    switch (port) {
    case 0x20:
    case 0x21:
      interrupts_.write(port & 1, value);
      break;
    case 0x40:
    case 0x41:
    case 0x42:
    case 0x43:
      timers_.write(port & 3, value);
      note_outputs(clock_);
      break;
    case 0x60:
      keys_.write(0, value);
      break;
    case 0x69:
    case 0x6A:
    case 0x6B:
      keys_.write(port & 3, value);
      break;
    case 0x68:
      board_.write(0, value);
      break;
    case 0x61:
    case 0x62:
    case 0x63:
      board_.write(port & 3, value);
      break;
    case 0xC0:
    case 0xC1:
    case 0xC2:
    case 0xC3:
      write_floppy(port, value);
      break;
    case 0xC4:
      write_disk_register(value);
      break;
    case 0x3D4:
    case 0x3D5:
    case 0x3D8:
    case 0x3D9:
      trap(static_cast<std::uint8_t>(port & 0xFF), 0xC3, value);
      break;
    default:
      break;
    }
  }

  void timer_edge(int channel, bool high) {
    constexpr int kClockLine = 0;
    constexpr int kKeyboardLine = 6; // the second timer says when to look at the keyboard
    if (channel == 0) {
      interrupts_.set_request(kClockLine, high);
    } else if (channel == 1) {
      interrupts_.set_request(kKeyboardLine, high);
    } else {
      tape_.output(high); // the ROM writes its tapes with the third, as a PC's does
    }
  }
  void run_board() {}

  // A line is drawn once the beam has passed it.
  void run_video() {
    while (line_start_ + kLineDots <= clock_ * kDotsPerClock) {
      if (line_ < kHeight) {
        draw_line(line_);
      }
      line_start_ += kLineDots;
      line_ = line_ + 1 == kLines ? 0 : line_ + 1;
    }
  }

private:
  // The keyboard's 8255, and the rest of the picture's mode.
  struct Keys {
    Poisk1& machine;
    void ppi_port_a_output(int value) { machine.key_lines_ = static_cast<std::uint8_t>(value); }
    [[nodiscard]] int ppi_port_a_input() const { return 0xFF; }
    [[nodiscard]] int ppi_port_b_input() const { return ~machine.keys_down() & 0xFF; }
    [[nodiscard]] int ppi_port_c_pins() const { return ~machine.keys_down() >> 8 & 0xFF; }
    void ppi_port_c_output(int latch, bool, bool) { machine.mode_ = static_cast<std::uint8_t>(latch); }
  };
  struct Board {
    Poisk1& machine;
    void ppi_port_a_output(int value) { machine.colours_ = static_cast<std::uint8_t>(value); }
    [[nodiscard]] int ppi_port_a_input() const { return 0xFF; }
    [[nodiscard]] int ppi_port_b_input() const { return 0xFF; }
    void ppi_port_b_output(int value) {
      machine.timers_.gate(2, (value & 1) != 0);
      machine.set_speaker((value & 2) != 0);
      machine.note_outputs(machine.clock_);
    }
    [[nodiscard]] int ppi_port_c_pins() const { return machine.beam_and_tape(); }
    void ppi_port_c_output(int, bool, bool) {}
  };

  void power_on() override {
    clear_memory();
    video_.fill(0);
    reset_line();
  }
  void reset_line() override {
    trap_.fill(0);
    colours_ = 0;
    mode_ = 0;
    key_lines_ = 0;
    keys_.reset();
    board_.reset();
    reset_common();
    write_disk_register(0);
  }

  void trap(std::uint8_t low, std::uint8_t high, std::uint8_t data) {
    trap_ = {low, high, data};
    unit_.cpu().set_nmi(true);
  }

  // Which drive, its side and its density; the motors; and the controller's reset, with the bit low.
  void write_disk_register(std::uint8_t value) {
    if ((value & 0x40) == 0) {
      floppy_.reset();
    }
    floppy_.set_system((value & 0x02) != 0 ? 1 : 0, value >> 4 & 1, (value & 0x20) == 0);
    set_motors((value & 0x04) != 0, (value & 0x08) != 0);
  }

  [[nodiscard]] int keys_down() {
    polled_ = true;
    std::uint32_t down = 0;
    for (std::size_t line = 0; line < 8; ++line) {
      if ((key_lines_ >> line & 1) != 0) {
        down |= keyboard_.line(line);
      }
    }
    return static_cast<int>(down);
  }

  [[nodiscard]] int beam_and_tape() {
    constexpr int kHigh = 0xC6; // lines that nothing pulls down
    const bool below = line_ >= kHeight;
    const bool beside = clock_ * kDotsPerClock - line_start_ >= kWidth;
    return kHigh | (below || beside ? 1 : 0) | (below ? 8 : 0) | (tape_.ear() ? 0x10 : 0) |
           (timer_output(2) ? 0x20 : 0);
  }

  // ---- the picture ----
  void draw_line(int line) {
    constexpr int kBytes = kWidth / 8;
    constexpr std::uint8_t kFine = 0x80; // of 640 dots
    const std::size_t start = static_cast<std::size_t>((line >> 1) * kBytes) + ((line & 1) != 0 ? 0x2000U : 0U) +
                              ((colours_ & 0x40) != 0 ? 0x4000U : 0U);
    const int background = (colours_ & 7) | (colours_ >> 1 & 8);
    constexpr int kFirst = (kShownHeight - kHeight) / 2 * kShownWidth + (kShownWidth - kWidth) / 2;
    std::uint32_t* out = &picture_[static_cast<std::size_t>(line * kShownWidth + kFirst)];
    const auto put = [&](int colour) { *out++ = ibmpc::kRgbiColors[static_cast<std::size_t>(colour)]; };
    const std::span<const std::uint8_t> bytes = std::span(video_).subspan(start, static_cast<std::size_t>(kBytes));
    if ((colours_ & kFine) == 0) {
      const int blue = (colours_ & 0x20) != 0 ? 9 : 0; // the second set is bright too
      const std::array<int, 4> palette{background, 2 | blue, 4 | blue, 6 | blue};
      for (const std::uint8_t data : bytes) {
        for (int shift = 6; shift >= 0; shift -= 2) {
          const int colour = palette[static_cast<std::size_t>(data >> shift & 3)];
          put(colour);
          put(colour);
        }
      }
      return;
    }
    constexpr int kWhite = 15;
    // For text, a byte's first bit gives its other seven dots another colour.
    const bool plain = (mode_ & 0x80) != 0;
    const int marked = (colours_ & 0x20) != 0 ? 10 : 11;
    for (const std::uint8_t data : bytes) {
      const int ink = plain || (data & 0x80) == 0 ? kWhite : marked;
      const int dots = plain ? data : data & 0x7F;
      for (int bit = 7; bit >= 0; --bit) {
        put((dots >> bit & 1) != 0 ? ink : background);
      }
    }
  }

  std::array<std::uint8_t, kVideoBytes> video_{};
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> disk_rom_;
  std::vector<std::uint8_t> cartridge_;
  std::vector<std::uint32_t> picture_;
  std::array<std::uint8_t, 3> trap_{}; // the address, with the kind of access above it, and the data
  std::uint8_t colours_ = 0;           // port 68
  std::uint8_t mode_ = 0;              // port 6A
  std::uint8_t key_lines_ = 0;         // the 8255 has it too
  int line_ = 0;
  std::int64_t line_start_ = 0; // in dots
  Keys key_listener_{*this};
  Board board_listener_{*this};
  devices::Ppi8255<Keys> keys_{key_listener_};
  devices::Ppi8255<Board> board_{board_listener_};
  ByteSpanDomain video_domain_{"Video RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

} // namespace

std::unique_ptr<Core> make_poisk1(const CoreCreateParams& params) { return std::make_unique<Poisk1>(params); }

} // namespace vitrine::cores::poisk
