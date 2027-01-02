// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// The Amiga as Vitrine's core sees it: vAmiga's emulation (src/cores/amiga/vamiga, MPL-2.0) behind a small interface.
// Only machine.cpp includes vAmiga's headers, so their many include folders stay out of the rest of Vitrine.

#pragma once

#include "devices/storage/optical/cd_image/cd_image.h"
#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vitrine::cores::amiga {

enum class Model : int { A500, A1000, A2000, A500Plus, A600, A1200, A4000, CD32, CDTV, A3000 };

struct MachineConfig {
  Model model = Model::A500;
  bool ntsc = false;
  int chip_ram_kb = 512;
  int slow_ram_kb = 512;       // the A501 trapdoor expansion ("slow" or "ranger" RAM at 0xC00000)
  int fast_ram_kb = 0;         // on an autoconfig expansion
  bool port1_joystick = false; // a joystick in port 1 (two-player games) instead of the mouse
  bool cd32_pads = false;      // the joysticks are CD32 pads
  // The CD32: `kickstart` is its 1 MB ROM, Kickstart in the first half and the CD32's own in the second (the
  // extended ROM at 0xE00000); Akiko at 0xB80000 runs the CD drive.
  int floppy_drives = 1;               // DF0 to DF3
  std::vector<std::uint8_t> kickstart; // 256 KB or 512 KB
  // The CDTV: its 256 KB extended ROM at 0xF00000 (Kickstart 1.3 is `kickstart`); the DMAC runs the CD drive.
  std::vector<std::uint8_t> extended_rom;
  // The A570 CD drive on an A500's expansion port: the CDTV's DMAC and drive with its own ROM (`extended_rom`, the
  // CDTV's 2.30) at 0xF00000 and its 2 KB of bookmark EEPROM at 0xDC8000; none of the CDTV's own parts (the Fat
  // Agnus, the clock).
  bool a570 = false;
  // The Action Replay's ROM, on an A500's or A2000's processor bus (empty: none).
  std::vector<std::uint8_t> action_replay;
  // The A1000: `kickstart` is its boot ROM, which reads Kickstart from a disk into the 256 KB writable control store
  // (WOM) and write-protects it. A Kickstart here is put there and protected before the machine starts, as after its
  // disk was read (a reset keeps it, as on the machine); empty: the boot ROM asks for the disk.
  std::vector<std::uint8_t> wom_kickstart;
  // The A3000 (and A3000T): the 68030's own clock, in Hz; the fast RAM on the motherboard, below 0x08000000; Zorro III
  // RAM; a CD-ROM drive on the SCSI bus.
  std::int64_t cpu_hz = 25'000'000;
  int motherboard_ram_kb = 4096;
  int zorro3_ram_kb = 0;
  bool scsi_cdrom = false;
  // What the real-time clock (the A2000's and A500 Plus's) shows at power-on, in seconds since 1970 (UTC); it counts
  // emulated time from there, never the computer's.
  std::int64_t rtc_start = 0;
};

// The emulator's picture, one frame: 0xAARRGGBB, `kWidth` x `kHeight`, two buffer rows per Amiga line (the fields of
// an interlaced picture land on alternate rows; a progressive picture fills both rows).
struct Frame {
  static constexpr int kWidth = 768;      // hires pixels, from the end of horizontal blanking
  static constexpr int kHeight = 574; // 287 lines (PAL; NTSC has 243) from the end of vertical blanking, two rows each
  static constexpr int kMaxHeight = 1152; // a programmed interlaced frame: up to 576 lines a field, two rows each
};

struct CpuRegisters {
  std::uint32_t d[8] = {};
  std::uint32_t a[8] = {};
  std::uint32_t pc = 0;
  std::uint16_t sr = 0;
  std::uint32_t usp = 0;
  std::uint32_t isp = 0;
};

class Machine {
public:
  explicit Machine(const MachineConfig& config);
  ~Machine();
  Machine(const Machine&) = delete;
  Machine& operator=(const Machine&) = delete;

  // Runs until Agnus ends the frame (vertical sync); renders the picture into `frame()` and collects the audio.
  // Returns whether the machine read its controls during the frame (see the patches in tools/vamiga).
  bool run_frame();
  void hard_reset();
  void soft_reset();

  [[nodiscard]] const std::uint32_t* frame() const;
  [[nodiscard]] bool interlaced() const;
  // The scan the last frame was drawn at: a programmed beam (ECS's BEAMCON0 VARBEAMEN: productivity and the like)
  // gives one picture row a line, from `rows` lines; the standard ones give two rows a line.
  struct Scan {
    bool programmed = false;
    int rows = Frame::kHeight;
    int rows_per_line = 2;
    std::int64_t line_centihz = 0, field_centihz = 0; // the line and field rates, hundredths of a hertz
    std::int64_t dma_hz = 0, frame_dma_cycles = 0;    // the frame's length: DMA cycles at dma_hz
  };
  [[nodiscard]] const Scan& scan() const;
  // The display window (DIWSTRT, DIWSTOP) of the last frame, the largest if it changed down the screen, in the
  // frame's pixels; empty for a programmed beam or a window off the picture.
  struct Window {
    int x = 0, y = 0, w = 0, h = 0;
  };
  [[nodiscard]] Window display_window() const;
  // The audio of the last frame: interleaved stereo s16 at 48 kHz.
  [[nodiscard]] std::span<const std::int16_t> audio() const;
  [[nodiscard]] double frames_per_second() const;
  [[nodiscard]] std::int64_t cpu_cycles() const;

  // The keyboard by Amiga raw key code (0x00-0x67).
  void set_key(std::uint8_t raw_code, bool down);
  // Port 1 (the mouse port) and port 2 (the joystick port), each as a mouse or a joystick.
  // fire2 and fire3: a two- or three-button stick's extra buttons (on POTGO's pins).
  void set_joystick(int port, bool up, bool down, bool left, bool right, bool fire, bool fire2 = false,
                    bool fire3 = false);
  void set_mouse(int port, int dx, int dy, bool left, bool right);
  // A CD32 pad's buttons, pressed bits: 0 blue, 1 red, 2 yellow, 3 green, 4 forward, 5 reverse, 6 play.
  void set_cd32_buttons(int port, std::uint8_t pressed);
  // A device on the parallel port: its data lines (CIA-A port B's inputs) and BUSY, POUT, SEL (CIA-B port A, bits 0-2),
  // as it drives them (0xFF: nothing pulled low).
  void set_parallel(std::uint8_t data, std::uint8_t status);
  // The joysticks' and mouse buttons' state as last sent (vAmiga is told of changes only), for savestates: 18 bytes
  // (the sticks' extra buttons last; a 14-byte list from an older state leaves them up).
  [[nodiscard]] std::vector<std::uint8_t> input_latches() const;
  void set_input_latches(std::span<const std::uint8_t> latches);

  // Floppy drives DF0-DF3: an ADF, an extended ADF (raw MFM tracks), a DMS archive, an Amiga executable (put on a
  // bootable disk that runs it) or a 720 KB PC disk image (.img). Returns an error message, or nothing.
  [[nodiscard]] std::optional<std::string> insert_disk(int drive, std::span<const std::uint8_t> image,
                                                       const std::string& name);
  void eject_disk(int drive);
  [[nodiscard]] bool drive_motor(int drive) const;
  [[nodiscard]] int drive_cylinder(int drive) const;
  // Head steps taken, ever (for the drive sounds; not part of a state).
  [[nodiscard]] std::uint64_t drive_steps(int drive) const;

  // The hard drive DH0: an HDF (a bare partition or a whole disk with its RDB), on vAmiga's own autoconfig controller,
  // which Kickstart 1.3 and later boot from (vAmiga patches 1.2's expansion library). The controller is found only at
  // power-on, so attaching or removing the drive restarts the machine. Returns an error message, or nothing. The
  // A3000's are on its own SCSI bus instead, at IDs 0 to 3.
  [[nodiscard]] std::optional<std::string> attach_hard_drive(int unit, std::span<const std::uint8_t> image);
  void detach_hard_drive(int unit);
  // A hard disk image read from its file as the machine uses it, for images too large to hold in memory (several
  // gigabytes). The file is never written: the machine's writes stay in memory, where hard_drive_pages() finds them.
  [[nodiscard]] std::optional<std::string> attach_hard_drive_file(int unit, const std::filesystem::path& path);
  // Whether the unit's disk is read from a file (attach_hard_drive_file).
  [[nodiscard]] bool hard_drive_file_backed(int unit) const;
  // The pages written to a disk, in order: f(offset, bytes). vAmiga's snapshot holds no disk, or its file's path
  // (loading one opens the file afresh), so a state keeps these and write_hard_drive() puts them back.
  void hard_drive_pages(int unit, const std::function<void(std::uint64_t, std::span<const std::uint8_t>)>& f) const;
  // How often it has been written (from 0 when the file is opened, by a snapshot's loading too).
  [[nodiscard]] std::uint64_t hard_drive_writes(int unit) const;
  void write_hard_drive(int unit, std::uint64_t offset, std::span<const std::uint8_t> bytes);

  // The whole machine as vAmiga's snapshot (uncompressed; no hard drive's disk is in it, see hard_drive_pages).
  void save_state(std::vector<std::uint8_t>& out); // vAmiga's snapshot into out (its capacity reused)
  [[nodiscard]] bool load_state(std::span<const std::uint8_t> data);

  // Debugging: the CPU's view of memory (no side effects), the registers, one disassembled instruction.
  [[nodiscard]] std::uint8_t peek(std::uint32_t address) const;
  void poke(std::uint32_t address, std::uint8_t value);
  // The A3000's Super DMAC, its SCSI chip and drives (nothing on the other models), which vAmiga's snapshot doesn't
  // have; the disks' images are not in it, only what was written to them.
  [[nodiscard]] bool has_scsi() const;
  void sync_scsi_state(emu::StateArchive& archive);
  // The CD drive (the CD32's, the CDTV's, the A3000's on its SCSI bus): the disc in it, or none; Akiko's or the DMAC's
  // state for savestates.
  [[nodiscard]] bool has_cd() const;
  void insert_cd(std::shared_ptr<const devices::optical::CdImage> disc);
  void sync_cd_state(emu::StateArchive& archive);
  // The CDTV's remote control: Stop, Play, Rewind and Forward, once each time. They reach the drive or the computer.
  enum class RemoteKey : std::uint8_t { Stop, Play, Rewind, Forward };
  void press_remote(RemoteKey key, bool held);
  void sync_cd_panel(emu::StateArchive& archive);
  // The CD32's NVRAM or the CDTV's battery RAM (empty on the other models), kept between sessions.
  [[nodiscard]] std::vector<std::uint8_t> cd_nvram() const;
  void set_cd_nvram(std::span<const std::uint8_t> data);

  // The Action Replay: its button, and its RAM and registers for savestates (vAmiga's snapshot hasn't them).
  [[nodiscard]] bool has_cartridge() const;
  void press_cartridge_button();
  void sync_cartridge_state(emu::StateArchive& archive);

  [[nodiscard]] std::uint8_t* chip_ram();
  [[nodiscard]] std::size_t chip_ram_size() const;
  [[nodiscard]] CpuRegisters registers() const;
  [[nodiscard]] std::string disassemble(std::uint32_t address, int& length) const;
  // While set, called with each instruction's address before it runs (the exec hook and the trace logger). Not part
  // of the state; it must not change the machine. An empty function removes it.
  void set_step_hook(std::function<void(std::uint32_t pc, std::uint32_t sp, bool interrupt)> hook);

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace vitrine::cores::amiga
