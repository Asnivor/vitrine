// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The clock and what the motors hang on are described by MAME's h_88_5.cpp (BSD-3-Clause, Mark Garlanger).

#include "cores/heathkit/cassette_card.h"

#include "devices/storage/tape/formats/h8t/h8t.h"

#include <cstddef>
#include <span>
#include <string_view>
#include <vector>

namespace vitrine::cores::heathkit {
namespace {

using devices::CutsInterface;
using devices::I8251;

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view /*name*/) {
  return devices::read_h8t(image);
}

} // namespace

CassetteCard::CassetteCard(const std::int64_t& clock, int clock_hz)
    : clock_(clock), tick_clocks_(clock_hz / CutsInterface::kTicksPerSecond),
      recorders_{{Cassette({"h8t"}, read_tape, clock, clock_hz), Cassette({"h8t"}, read_tape, clock, clock_hz, 2)}} {
  demodulator_.set_slow(true);
}

void CassetteCard::attach(emu::ControllerDefinition& controller, SlotBay& bay) {
  for (Cassette& recorder : recorders_) {
    recorder.add_buttons(controller);
    recorder.set_slot_number(bay.attach(recorder));
  }
}

void CassetteCard::reset() {
  uart_.reset();
  uart_.set_data_set_ready(true);
  demodulator_.reset();
  run_motors();
}

void CassetteCard::sample(const emu::InputFrame& input) {
  for (Cassette& recorder : recorders_) {
    recorder.sample(input);
  }
}

void CassetteCard::run_motors() {
  recorders_[kPlayer].motor((uart_.command() & I8251::kRequestToSend) != 0);
  recorders_[kRecorder].motor(!uart_.transmit_empty());
}

void CassetteCard::tick(std::int64_t now) {
  heard_ = recorders_[kPlayer].playing() && recorders_[kPlayer].deck().ear_bit(now);
  demodulator_.tick(heard_);
  if (demodulator_.data_ready()) {
    uart_.receive(demodulator_.read_data());
  }

  constexpr int kTicksPerUartClock = 4; // it has 4800 Hz, sixteen times 300
  ++ticks_;
  if (ticks_ % kTicksPerUartClock == 0) {
    uart_.run_to(ticks_ / kTicksPerUartClock);
    static_cast<void>(uart_.take_sent()); // it goes out as the line's level
    send_half_cycle();
    run_motors();
  }
  if (recorders_[kRecorder].tape_recording()) {
    recorders_[kRecorder].deck().record_level(output_, now);
  }
}

// Half a cycle of 2400 Hz, which is a quarter of one of 1200 Hz.
void CassetteCard::send_half_cycle() {
  if (uart_.transmit_line()) {
    half_way_ = false;
    output_ = !output_;
    return;
  }
  if (!half_way_) {
    output_ = !output_;
  }
  half_way_ = !half_way_;
}

std::uint8_t CassetteCard::read_data() {
  catch_up();
  return uart_.read_data();
}

std::uint8_t CassetteCard::read_status() {
  catch_up();
  constexpr int kLongest = 2 * CutsInterface::kTicksPerSecond;
  if (accelerated_ && (uart_.command() & I8251::kReceiveEnable) != 0) {
    for (int count = 0; count < kLongest && recorders_[kPlayer].playing() && !uart_.receive_ready(); ++count) {
      recorders_[kPlayer].deck().advance(clock_, tick_clocks_);
      tick(clock_);
    }
  }
  return uart_.status();
}

void CassetteCard::write_data(std::uint8_t value) {
  catch_up();
  uart_.write_data(value);
  run_motors();
}

void CassetteCard::write_control(std::uint8_t value) {
  catch_up();
  uart_.write_control(value);
  run_motors();
}

void CassetteCard::sync_state(emu::StateArchive& archive) {
  archive.section("cassette_card", 1, [&] {
    for (Cassette& recorder : recorders_) {
      recorder.sync_state(archive);
    }
    uart_.sync_state(archive);
    demodulator_.sync_state(archive);
    archive.sync("heard", heard_);
    archive.sync("next_tick", next_tick_);
    archive.sync("ticks", ticks_);
    archive.sync("output", output_);
    archive.sync("half_way", half_way_);
  });
}

} // namespace vitrine::cores::heathkit
