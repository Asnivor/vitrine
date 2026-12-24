// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/acornsys/front_panel.h"
#include "cores/acornsys/keyboard.h"
#include "devices/cpu/m6502/m6502.h"
#include "devices/io/ins8154/ins8154.h"
#include "devices/io/via6522/via6522.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/controllers/i8271/i8271.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "devices/video/saa5050/saa5050.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::acornsys {

enum class Model : int { System1 = 1, System2, System3, System4, System5 };

// What a machine is built with: fixed for its life (the sync settings, resolved).
struct Config {
  Model model = Model::System1;
  std::vector<std::uint8_t> monitor;    // the System 1's 512-byte monitor, COS (2K), DOS (4K) or the System 5's 8K
  std::vector<std::uint8_t> character;  // the 80-column card's character ROM; empty: a drawn stand-in
  bool full_memory = false;             // the Systems 2 to 4 with memory everywhere from 0x2000 to 0xDFFF
  std::uint16_t socket = 0xA000;        // where the "ROM" slot's file is seen
};

class Machine;

// The 6502's bus: one call a cycle.
struct CpuLink {
  Machine* m = nullptr;
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
};
using Cpu = devices::M6502<CpuLink>;

// The 6845's listener: the video cards look at its pins themselves.
struct CrtcListener {
  void crtc_hsync_on() {}
  void crtc_hsync_off() {}
  void crtc_vsync_on() {}
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  int crtc_split_address(int, int) { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }
};
using Crtc = devices::Crtc6845<CrtcListener>;

class Machine final : public devices::TapeHost {
public:
  explicit Machine(Config config);
  ~Machine() override = default;
  Machine(const Machine&) = delete;
  Machine& operator=(const Machine&) = delete;

  [[nodiscard]] Model model() const { return config_.model; }
  [[nodiscard]] bool has_panel() const { return config_.model == Model::System1; }
  [[nodiscard]] bool has_tape() const { return config_.model == Model::System1 || config_.model == Model::System2; }
  [[nodiscard]] bool has_disk() const { return config_.model >= Model::System3; }
  [[nodiscard]] bool has_vdu80() const { return config_.model == Model::System5; }
  [[nodiscard]] int cpu_hz() const { return has_vdu80() ? 2'000'000 : 1'000'000; }
  [[nodiscard]] std::uint16_t socket() const { return config_.socket; }

  // ---- running ----
  void execute_frame(bool render);
  std::span<const std::int16_t> end_audio_frame();
  void power_on();
  // The keyboard's BREAK, or the System 1's RST: every card is reset while it is down.
  void set_break(bool down);
  [[nodiscard]] std::uint64_t cpu_cycles() const { return static_cast<std::uint64_t>(cycles_); }

  // ---- input, set before each frame ----
  Keyboard keyboard;
  void set_pad(std::span<const bool> held);
  bool input_read = false;  // the keys were looked at in this frame (else it is a lag frame)

  // ---- media ----
  devices::TapeDeck deck;
  devices::I8271 i8271;
  void insert_disk(int drive, std::shared_ptr<devices::FluxDisk> disk);
  [[nodiscard]] const devices::FloppyDrive& drive(int d) const { return drives_[static_cast<std::size_t>(d & 1)]; }
  void set_socket_rom(std::vector<std::uint8_t> rom) { socket_rom_ = std::move(rom); }

  // ---- the picture ----
  devices::CrtMonitor monitor;
  [[nodiscard]] const FrontPanel* panel() const { return panel_ ? &*panel_ : nullptr; }
  void draw_panel();

  void sync_state(emu::StateArchive& ar);

  // ---- the bus (public for the link and the tools) ----
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const;
  void poke_ram(std::uint16_t address, std::uint8_t value);

  // One piece of the memory map (RAM or ROM), for the memory domains.
  struct Region {
    std::string_view name;
    std::uint16_t base;
    std::uint32_t size;
    bool rom;
  };
  [[nodiscard]] std::span<const Region> regions() const;

  CpuLink cpu_link;
  Cpu cpu;

  // tools (not state): each instruction's address as it begins, and whether it is an interrupt handler's first; each
  // write to a chip; the CPU's data reads and writes
  std::function<void(std::uint16_t, bool)> step_hook;
  std::function<void(std::uint16_t, std::uint8_t)> io_write_hook;
  std::function<void(std::uint64_t, bool)> mem_access_hook;

private:
  // Both video cards have a 12 MHz dot clock, and a line of 64 us.
  static constexpr int kDotsPerMicrosecond = 12;

  [[nodiscard]] static devices::CrtMonitor::Profile monitor_profile(Model model);

  void cycle(bool render);
  void reset_cards();
  void character_cycle(bool render);
  void teletext_cycle(bool render);
  void vdu80_cycle(bool render);
  void build_character_rom();
  // ---- the parallel ports ----
  void update_ports();
  // ---- the System 1's display ----
  void light_display();
  // ---- the cassette interface ----
  [[nodiscard]] std::int64_t wave_count() const { return (cycles_ - tape_rise_) * 3 / 26; }
  void cassette_cycle();
  // ---- TapeHost ----
  [[nodiscard]] std::int64_t total_cycles() const override { return cycles_; }

  Config config_;
  std::vector<std::uint8_t> ram_;       // 64K: `ram_pages_` says where there is any
  std::array<bool, 64> ram_pages_{};    // one for each 1K
  std::vector<std::uint8_t> socket_rom_;
  std::array<std::uint8_t, 0x800> character_rom_{};

  devices::Ins8154 ins8154_;
  devices::Via6522 via_;
  CrtcListener crtc_listener_;
  Crtc crtc_;
  devices::Saa5050 saa_;
  devices::StereoSynth synth_;
  std::array<devices::FloppyDrive, 2> drives_{devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525),
                                              devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525)};

  std::int64_t cycles_ = 0;
  int frame_cycle_ = 0;
  bool break_held_ = false;

  // the video card
  bool display_before_ = false;
  bool vsync_before_ = false;
  std::uint8_t cursor_history_ = 0;  // the cursor's last characters, as late as the SAA5050's output

  // the System 1's keypad and display
  std::array<std::uint8_t, 8> pad_columns_{};  // the rows that are down in each column, bits 0 to 2
  std::array<bool, 32> pad_held_{};
  std::array<std::array<std::uint32_t, FrontPanel::kSegments>, FrontPanel::kDigits> light_{};  // cycles lit
  std::int64_t lit_from_ = 0;
  std::optional<FrontPanel> panel_;

  // the cassette interface
  bool cassette_in_ = true;     // the bit decoded: a 1 while the short waves of the leader come
  bool tape_level_ = false;
  std::int64_t tape_rise_ = 0;  // when the wave last rose
  int cassette_divider_ = 0;    // cycles of the 26 between the circuit's clock pulses
  int cassette_count_ = 0;      // those pulses, since the bit last changed
  bool cassette_bit_ = false;   // the bit that the last pulse saw

  bool interrupt_pending_ = false;  // for step_hook (not state)
};

} // namespace vitrine::cores::acornsys
