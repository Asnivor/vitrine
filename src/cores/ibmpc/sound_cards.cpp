// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/ibmpc/sound_cards.h"

#include <algorithm>
#include <string>

namespace vitrine::cores::ibmpc {
namespace {

constexpr int kBlasterBase = 0x220;
constexpr int kAdLibBase = 0x388;
constexpr int kMpuBase = 0x330;
constexpr int kUltrasoundBase = 0x240; // beside a Sound Blaster
constexpr int kUltrasoundTimers = 8;   // which are at the AdLib's ports too
constexpr int kSoundHz = static_cast<int>(kTicksPerSecond / SoundCards::kSoundTicks);
constexpr int kGameBlasterMultiple = 2; // its chips run at 7.16 MHz
constexpr int kOpl3Multiple = 4;
constexpr int kLongestFrame = kSoundHz / 10;

constexpr std::int64_t kDisneyPeriod = kTicksPerSecond / 7000;
constexpr int kDacLevel = 64; // for each of the converter's 256 steps
constexpr std::uint8_t kDisneyFull = 0x40;
constexpr std::uint8_t kPrinterIdle = 0x9F;
constexpr std::uint8_t kSelectPrinter = 0x08;

constexpr std::uint8_t kMidiAcknowledge = 0xFE;

SoundCards::Card card_from(const std::string& name) {
  return name == "adlib"          ? SoundCards::Card::kAdLib
         : name == "game-blaster" ? SoundCards::Card::kGameBlaster
         : name == "sb-1.5"       ? SoundCards::Card::kSb15
         : name == "sb-2.0"       ? SoundCards::Card::kSb20
         : name == "sb-pro"       ? SoundCards::Card::kSbPro
         : name == "sb-16"        ? SoundCards::Card::kSb16
                                  : SoundCards::Card::kNone;
}

} // namespace

SoundCards::Config SoundCards::config(const emu::SettingsValues& settings, bool later_machine) {
  Config config;
  config.card = card_from(settings.get_string(later_machine ? "sound_at" : "sound"));
  const std::string& dac = settings.get_string("printer_port");
  config.dac = dac == "covox" ? Dac::kCovox : dac == "disney" ? Dac::kDisney : Dac::kNone;
  config.midi = settings.get_bool("mpu401");
  config.ultrasound = later_machine && settings.get_bool("ultrasound");
  config.later_machine = later_machine;
  return config;
}

SoundCards::SoundCards(const Config& config, devices::StereoSynth& synth) : config_(config), synth_(synth) {
  using devices::SoundBlaster;
  using devices::YmOpl;
  const bool opl3 = config.card == Card::kSbPro || config.card == Card::kSb16;
  if (config.card != Card::kNone && config.card != Card::kGameBlaster) {
    opl_.emplace(opl3 ? YmOpl::Kind::kOpl3 : YmOpl::Kind::kOpl2, opl3 ? kOpl3Multiple : 1);
  }
  if (config.card >= Card::kSb15) {
    SoundBlaster::Config card;
    card.model = config.card == Card::kSb15    ? SoundBlaster::Model::k15
                 : config.card == Card::kSb20  ? SoundBlaster::Model::k20
                 : config.card == Card::kSbPro ? SoundBlaster::Model::kPro
                                               : SoundBlaster::Model::k16;
    card.clock_hz = kTicksPerSecond;
    card.sound_ticks = kSoundTicks;
    card.interrupt = config.card == Card::kSb16 ? 5 : 7; // as they left the factory
    blaster_.emplace(card);
    blaster_->set_synth(&synth);
  }
  if (config.ultrasound) {
    ultrasound_.emplace(devices::GravisUltrasound::Config{kTicksPerSecond, kSoundTicks});
    ultrasound_->set_synth(&synth);
  }
  if (config.card == Card::kGameBlaster || config.card == Card::kSb15) {
    game_blaster_.resize(2);
    for (devices::Saa1099& chip : game_blaster_) {
      chip.init(kSoundHz * kGameBlasterMultiple, kSoundHz, kLongestFrame);
    }
  }
}

void SoundCards::reset() {
  if (opl_) {
    opl_->reset();
  }
  if (blaster_) {
    blaster_->reset();
  }
  if (ultrasound_) {
    ultrasound_->reset();
  }
  for (devices::Saa1099& chip : game_blaster_) {
    chip.reset();
  }
  dac_data_ = 0x80;
  dac_control_ = 0;
  queue_count_ = 0;
  queue_event_ = kNever;
  midi_answers_ = 0;
  midi_parameters_ = 0;
  uart_ = false;
  update_gains();
}

int SoundCards::sound_time(std::int64_t time) const {
  return static_cast<int>(std::max<std::int64_t>(time - frame_start_, 0) / kSoundTicks);
}

// ---- ports ----

namespace {

// The UltraSound's ports are in two rows, 100h apart.
bool is_ultrasound(int port) { return (port & ~0x10F) == kUltrasoundBase; }

} // namespace

bool SoundCards::answers(int port) const {
  if (ultrasound_ && (is_ultrasound(port) || (port & ~1) == kAdLibBase)) {
    return true;
  }
  if (opl_ && (port & ~3) == kAdLibBase) {
    return port < kAdLibBase + 2 || config_.card >= Card::kSbPro;
  }
  if ((port & ~15) == kBlasterBase) {
    return blaster_ || !game_blaster_.empty();
  }
  return config_.midi && (port & ~1) == kMpuBase;
}

std::uint8_t SoundCards::read(int port, std::int64_t time) {
  run_to(time);
  if (ultrasound_ && is_ultrasound(port)) {
    return ultrasound_->read(port - kUltrasoundBase, time);
  }
  if (ultrasound_ && !opl_ && (port & ~1) == kAdLibBase) {
    return ultrasound_->read(kUltrasoundTimers + (port & 1), time);
  }
  if (opl_ && (port & ~3) == kAdLibBase) {
    opl_->run_to(sound_time(time), synth_);
    return opl_->read(port & 3);
  }
  if ((port & ~1) == kMpuBase) {
    if ((port & 1) != 0) {
      return static_cast<std::uint8_t>(midi_answers_ != 0 ? 0x3F : 0xBF);
    }
    if (midi_answers_ == 0) {
      return kMidiAcknowledge;
    }
    const std::uint8_t value = midi_answer_[0];
    std::shift_left(midi_answer_.begin(), midi_answer_.end(), 1);
    --midi_answers_;
    return value;
  }
  const int place = port & 15;
  if (!blaster_) {
    // The Game Blaster's way to be known: a byte written at 226h or 227h is read at 22Ah and 22Bh.
    return place == 4 ? std::uint8_t{0x7F} : place == 10 || place == 11 ? game_blaster_latch_ : std::uint8_t{0xFF};
  }
  if (place == 8 || place == 9 || (place < 4 && config_.card >= Card::kSbPro)) {
    opl_->run_to(sound_time(time), synth_);
    return opl_->read(place & 3);
  }
  return blaster_->read(place, time);
}

void SoundCards::write(int port, std::uint8_t value, std::int64_t time) {
  run_to(time);
  if (ultrasound_ && is_ultrasound(port)) {
    ultrasound_->write(port - kUltrasoundBase, value, time);
    if (std::uint8_t byte = 0; ultrasound_->take_midi(byte)) {
      send_midi(byte, time);
    }
    return;
  }
  if (ultrasound_ && (port & ~1) == kAdLibBase) { // both cards hear it
    ultrasound_->write(kUltrasoundTimers + (port & 1), value, time);
    if (!opl_) {
      return;
    }
  }
  if (opl_ && (port & ~3) == kAdLibBase) {
    opl_->run_to(sound_time(time), synth_);
    opl_->write(port & 3, value);
    return;
  }
  if ((port & ~1) == kMpuBase) {
    write_midi(port & 1, value, time);
    return;
  }
  const int place = port & 15;
  if (place < 4 && !game_blaster_.empty()) {
    devices::Saa1099& chip = game_blaster_[static_cast<std::size_t>(place >> 1)];
    chip.update(synth_, sound_time(time));
    if ((place & 1) != 0) {
      chip.write_address(value);
    } else {
      chip.write_data(value);
    }
    return;
  }
  if (!blaster_) {
    if (place == 6 || place == 7) {
      game_blaster_latch_ = value;
    }
    return;
  }
  if (place == 8 || place == 9 || (place < 4 && config_.card >= Card::kSbPro)) {
    opl_->run_to(sound_time(time), synth_);
    opl_->write(place & 3, value);
    return;
  }
  blaster_->write(place, value, time);
  if (place == 5) {
    opl_->run_to(sound_time(time), synth_);
    update_gains();
  }
  if (std::uint8_t byte = 0; blaster_->take_midi(byte)) {
    send_midi(byte, time);
  }
}

void SoundCards::update_gains() {
  if (blaster_) {
    const auto gain = blaster_->fm_gain();
    opl_->set_gain(gain.left, gain.right);
  }
}

// ---- MIDI ----

void SoundCards::send_midi(std::uint8_t value, std::int64_t time) {
  midi_sent_.push_back({static_cast<std::uint64_t>(time / kMicrosecond), value});
}

void SoundCards::answer_midi(std::uint8_t value) {
  if (midi_answers_ < midi_answer_.size()) {
    midi_answer_[midi_answers_++] = value;
  }
}

// The MPU-401 as nearly every game uses it: reset, and then as a plain serial port (its "UART mode"). In its own mode
// the commands are acknowledged and what is to be sent at once is sent; its sequencer isn't there.
void SoundCards::write_midi(int port, std::uint8_t value, std::int64_t time) {
  if (port == 0) {
    if (midi_parameters_ != 0) {
      --midi_parameters_;
    } else {
      send_midi(value, time);
    }
    return;
  }
  constexpr std::uint8_t kReset = 0xFF;
  constexpr std::uint8_t kUart = 0x3F;
  if (uart_ && value != kReset) {
    return;
  }
  midi_answers_ = value == kReset ? std::uint8_t{0} : midi_answers_;
  const bool was_uart = uart_;
  uart_ = value == kUart;
  midi_parameters_ = (value & 0xF0) == 0xE0 ? 1 : 0;
  if (value == kReset && was_uart) {
    return; // leaving that mode isn't acknowledged
  }
  answer_midi(kMidiAcknowledge);
  if (value == 0xAC) {
    answer_midi(0x15);
  } else if (value == 0xAD) {
    answer_midi(0x01);
  }
}

// ---- the printer port's converter ----

void SoundCards::set_dac_level(int level, std::int64_t time) {
  const int step = level - dac_level_;
  dac_level_ = level;
  synth_.add_delta(static_cast<std::uint32_t>(sound_time(time)), step, step);
}

std::uint8_t SoundCards::dac_status(std::int64_t time) {
  run_to(time);
  if (config_.dac == Dac::kCovox) {
    return kPrinterIdle;
  }
  return static_cast<std::uint8_t>((kPrinterIdle & ~kDisneyFull) | (queue_count_ == queue_.size() ? kDisneyFull : 0));
}

void SoundCards::write_dac(int port, std::uint8_t value, std::int64_t time) {
  run_to(time);
  if (port == 0) {
    dac_data_ = value;
    if (config_.dac == Dac::kCovox) {
      set_dac_level((value - 128) * kDacLevel, time);
    }
    return;
  }
  if (port != 2) {
    return;
  }
  const bool taken = (dac_control_ & kSelectPrinter) != 0 && (value & kSelectPrinter) == 0;
  dac_control_ = value;
  if (config_.dac == Dac::kDisney && taken && queue_count_ < queue_.size()) {
    queue_[queue_count_++] = dac_data_;
    if (queue_event_ == kNever) {
      queue_event_ = time + kDisneyPeriod;
    }
  }
}

// ---- time ----

void SoundCards::run_to(std::int64_t time) {
  while (queue_event_ <= time) {
    if (queue_count_ == 0) {
      queue_event_ = kNever;
      break;
    }
    set_dac_level((queue_[0] - 128) * kDacLevel, queue_event_);
    std::shift_left(queue_.begin(), queue_.end(), 1);
    --queue_count_;
    queue_event_ += kDisneyPeriod;
  }
  if (blaster_) {
    blaster_->run_to(time);
  }
  if (ultrasound_) {
    ultrasound_->run_to(time);
  }
}

std::int64_t SoundCards::next_event() const {
  const std::int64_t others = ultrasound_ ? std::min(queue_event_, ultrasound_->next_event()) : queue_event_;
  return blaster_ ? std::min(others, blaster_->next_event()) : others;
}

void SoundCards::begin_frame(std::int64_t start) {
  frame_start_ = start;
  if (blaster_) {
    blaster_->begin_frame(start);
  }
  if (ultrasound_) {
    ultrasound_->begin_frame(start);
  }
}

void SoundCards::end_frame(std::int64_t end) {
  const int length = sound_time(end);
  if (opl_) {
    opl_->run_to(length, synth_);
    opl_->end_frame(length);
  }
  for (devices::Saa1099& chip : game_blaster_) {
    chip.set_frame_length(length);
    chip.end_frame(synth_);
    chip.set_frame_length(kLongestFrame);
  }
}

void SoundCards::sync_state(emu::StateArchive& archive) {
  archive.section("SoundCards", 1, [&] {
    if (opl_) {
      opl_->sync_state(archive);
    }
    if (blaster_) {
      blaster_->sync_state(archive);
    }
    if (ultrasound_) {
      ultrasound_->sync_state(archive);
    }
    for (devices::Saa1099& chip : game_blaster_) {
      chip.sync_state(archive);
    }
    archive.sync("frame_start", frame_start_);
    archive.sync("game_blaster_latch", game_blaster_latch_);
    archive.sync("dac_data", dac_data_);
    archive.sync("dac_control", dac_control_);
    archive.sync_array("queue", std::span(queue_));
    archive.sync("queue_count", queue_count_);
    archive.sync("queue_event", queue_event_);
    archive.sync("dac_level", dac_level_);
    archive.sync_array("midi_answer", std::span(midi_answer_));
    archive.sync("midi_answers", midi_answers_);
    archive.sync("midi_parameters", midi_parameters_);
    archive.sync("uart", uart_);
  });
}

} // namespace vitrine::cores::ibmpc
