// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/devices/bus/multitech/mpf1/{prt,sgb,ssb}.cpp (BSD-3-Clause, Nigel Barnes), for the boards'
// addresses
// Modifications: written anew as a part of Vitrine's machines

#pragma once

#include "cores/boards/mtp_printer.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/sound/tms5220/tms5220_clocked.h"
#include "emu/services.h"
#include "emu/state_archive.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vitrine::cores::boards {

// The boards that go on the Micro-Professors' processor bus, at the ports above the machine's own:
//
//   C1-C3  the sound board (SGB-MPF): an AY-3-8910's data to read, data to write and register
//   CA-CB  the printer (PRT-MPF)
//   FE     the speech board (SSB-MPF): a TMS5200, or a TMS5220 on the MPF-IP's
//
// Their ROMs are the machine's to put in its memory. Times are cycles into the frame.
class MpfAddOns final : public emu::Printer {
public:
  void add_speech(devices::Tms5220::Variant variant, int clock_hz) {
    speech_.emplace(std::vector<std::uint8_t>{}, kSpeechHz, clock_hz, variant);
  }
  void add_printer(int clock_hz) { printer_.emplace(clock_hz); }
  void add_sound(int clock_hz) {
    psg_.emplace();
    psg_->set_variant(devices::Ay3891x::Variant::AY_3_8910);
    psg_->init_variable(clock_hz, clock_hz);
    psg_->set_pan(devices::Ay3891x::Pan::Mono);
  }
  [[nodiscard]] bool has_printer() const { return printer_.has_value(); }
  // The last rows on the paper; for a machine with a printer.
  [[nodiscard]] std::span<const std::uint8_t> paper() const { return printer_->paper(); }

  void set_volume(int percent) {
    if (psg_) {
      psg_->set_volume(percent);
    }
  }
  void power_on() {
    if (speech_) {
      speech_->reset();
    }
    if (printer_) {
      printer_->clear();
    }
  }
  void reset(devices::StereoSynth& out, int time) {
    if (psg_) {
      psg_->update(out, time);
      psg_->reset();
    }
    if (printer_) {
      printer_->write(0);
    }
    waiting_ = false;
  }

  // A read of a port that none of them has gives FF.
  std::uint8_t read(std::uint8_t port, devices::StereoSynth& out, int time) {
    if (port == 0xC1 && psg_) {
      psg_->update(out, time);
      return static_cast<std::uint8_t>(psg_->read());
    }
    if (port == 0xCB && printer_) {
      return printer_->read();
    }
    return port == kSpeechPort && speech_ ? read_speech(out, time) : 0xFF;
  }
  void write(std::uint8_t port, std::uint8_t value, devices::StereoSynth& out, int time) {
    if (psg_ && port == 0xC3) {
      psg_->select_register(value & 0x0F);
    } else if (psg_ && port == 0xC2) {
      psg_->update(out, time);
      psg_->write(value);
    } else if (printer_ && port == 0xCA) {
      printer_->write(value);
    } else if (speech_ && port == kSpeechPort) {
      auto& chip = speech_->at(time, out);
      chip.set_lines(kSpeechWrite);
      chip.data_w(value);
      waiting_ = true;
    }
  }

  void begin_frame() {
    if (printer_) {
      printer_->begin_frame();
    }
  }
  // Every cycle. True while the processor is held: the speech chip hasn't taken its byte yet.
  bool tick(devices::StereoSynth& out, int time) {
    if (printer_) {
      printer_->tick();
    }
    if (waiting_) {
      auto& chip = speech_->at(time, out);
      if (!chip.ready_low()) {
        chip.set_lines(kSpeechIdle);
        waiting_ = false;
        return true; // this cycle still
      }
    }
    return waiting_;
  }
  void end_frame(devices::StereoSynth& out, int cycles) {
    if (speech_) {
      speech_->end_frame(cycles, out);
    }
    if (psg_) {
      psg_->end_frame(out, cycles);
    }
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("add_ons", 1, [&] {
      if (speech_) {
        archive.section("speech", 1, [&] { speech_->sync_fields(archive); });
      }
      if (psg_) {
        psg_->sync_state(archive);
      }
      if (printer_) {
        printer_->sync_state(archive);
      }
      archive.sync("waiting", waiting_);
    });
  }

  // ---- emu::Printer ----
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return {}; }
  [[nodiscard]] int dot_width() const override { return MtpPrinter::kColumns; }
  [[nodiscard]] std::span<const std::uint8_t> printed_dots() const override { return printer_->printed(); }

private:
  static constexpr int kSpeechHz = 640'000;
  static constexpr std::uint8_t kSpeechPort = 0xFE;
  static constexpr std::uint8_t kSpeechWrite = 0x02; // /WS low
  static constexpr std::uint8_t kSpeechRead = 0x01;  // /RS low
  static constexpr std::uint8_t kSpeechIdle = 0x03;

  std::uint8_t read_speech(devices::StereoSynth& out, int time) {
    auto& chip = speech_->at(time, out);
    chip.set_lines(kSpeechRead);
    while (chip.io_pending()) { // about 20 microseconds
      chip.io_clock();
    }
    const std::uint8_t status = chip.status_r();
    chip.set_lines(kSpeechIdle);
    return status;
  }

  std::optional<devices::Tms5220Clocked> speech_;
  std::optional<devices::Ay3891x> psg_;
  std::optional<MtpPrinter> printer_;
  bool waiting_ = false;
};

} // namespace vitrine::cores::boards
