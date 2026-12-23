// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/sound/sound_blaster/sound_blaster.h"

#include <algorithm>
#include <span>
#include <string_view>
#include <utility>

namespace vitrine::devices {
namespace {

// How many parameters each command takes, by its high half and then the exceptions.
int parameter_count(std::uint8_t command, bool sixteen) {
  if (command >= 0xB0 && command <= 0xCF) {
    return sixteen ? 3 : 0;
  }
  switch (command) {
  case 0x04:
  case 0x0F:
  case 0x10:
  case 0x38:
  case 0x40:
  case 0xE0:
  case 0xE2:
  case 0xE4:
    return 1;
  case 0x05:
  case 0x0E:
  case 0x14:
  case 0x16:
  case 0x17:
  case 0x24:
  case 0x41:
  case 0x42:
  case 0x48:
  case 0x74:
  case 0x75:
  case 0x76:
  case 0x77:
  case 0x80:
    return 2;
  default:
    return 0;
  }
}

// 65536 x 10^(-dB/20) in steps of 2 dB, from 62 dB down to none: the 16's levels.
constexpr std::array<int, 32> kLevels{52,   66,    83,    104,   131,   165,   207,   261,   329,   414,  521,
                                      655,  825,   1039,  1308,  1646,  2072,  2609,  3285,  4135,  5206, 6554,
                                      8250, 10387, 13076, 16462, 20724, 26090, 32846, 41350, 52057, 65536};

constexpr int kFullScale = 14000; // of the voice in the mix, at a sample's top
constexpr std::int64_t kCommandMicroseconds = 10;
constexpr std::int64_t kResetMicroseconds = 100;
constexpr int kTransferRate = 1'000'000;

} // namespace

SoundBlaster::SoundBlaster(const Config& config)
    : config_(config), interrupt_line_(config.interrupt), byte_channel_(config.byte_channel),
      word_channel_(config.word_channel) {
  reset();
}

void SoundBlaster::reset() {
  interrupt_line_ = config_.interrupt;
  byte_channel_ = config_.byte_channel;
  word_channel_ = config_.word_channel;
  answer_time_ = kNever;
  answer_count_ = 0;
  in_reset_ = false;
  test_register_ = 0;
  restart_dsp();
  reset_mixer();
}

void SoundBlaster::restart_dsp() {
  stop();
  parameters_ = wanted_ = 0;
  command_ = 0;
  byte_interrupt_ = word_interrupt_ = false;
  high_speed_ = false;
  speaker_ = config_.model == Model::k16;
  time_constant_ = 0x83;
  rate_ = 0;
  block_ = 0x800;
  wide_ = stereo_ = is_signed_ = false;
  adpcm_bits_ = 0;
}

// ---- ports ----

std::uint8_t SoundBlaster::read(int port, std::int64_t time) {
  run_to(time);
  const bool has_mixer = config_.model >= Model::kPro;
  switch (port) {
  case 0x4:
    return has_mixer ? mixer_index_ : std::uint8_t{0xFF};
  case 0x5:
    return has_mixer ? read_mixer() : std::uint8_t{0xFF};
  case 0xA:
    if (answer_count_ != 0) {
      last_answer_ = answers_[answer_first_];
      answer_first_ = static_cast<std::uint8_t>((answer_first_ + 1U) % answers_.size());
      --answer_count_;
    }
    return last_answer_;
  case 0xC:
    // Bit 7: a command can't be taken yet, which is so all through a transfer at high speed.
    return time < busy_until_ || in_reset_ || high_speed_ ? 0xFF : 0x7F;
  case 0xE:
    byte_interrupt_ = false;
    return answer_count_ != 0 ? 0xFF : 0x7F;
  case 0xF:
    if (config_.model == Model::k16) {
      word_interrupt_ = false;
    }
    return 0xFF;
  default:
    return 0xFF;
  }
}

void SoundBlaster::write(int port, std::uint8_t value, std::int64_t time) {
  run_to(time);
  switch (port) {
  case 0x4:
    mixer_index_ = value;
    break;
  case 0x5:
    if (config_.model >= Model::kPro) {
      write_mixer(value);
      update_level(time);
    }
    break;
  case 0x6:
    if ((value & 1) != 0) {
      in_reset_ = true;
      answer_time_ = kNever;
    } else if (in_reset_) {
      in_reset_ = false;
      restart_dsp();
      update_level(time);
      answer_count_ = 0;
      answer_time_ = time + kResetMicroseconds * config_.clock_hz / 1'000'000;
    }
    break;
  case 0xC:
    if (!in_reset_ && !high_speed_) {
      busy_until_ = time + kCommandMicroseconds * config_.clock_hz / 1'000'000;
      command_byte(value, time);
    }
    break;
  default:
    break;
  }
}

void SoundBlaster::answer(std::uint8_t value) {
  if (answer_count_ < answers_.size()) {
    answers_[(answer_first_ + answer_count_) % answers_.size()] = value;
    ++answer_count_;
  }
}

bool SoundBlaster::take_midi(std::uint8_t& value) {
  value = midi_;
  return std::exchange(midi_sent_, false);
}

// ---- commands ----

void SoundBlaster::command_byte(std::uint8_t value, std::int64_t time) {
  if (wanted_ == 0) {
    command_ = value;
    parameters_ = 0;
    wanted_ = static_cast<std::uint8_t>(parameter_count(value, config_.model == Model::k16));
  } else {
    parameter_[parameters_++] = value;
  }
  if (parameters_ == wanted_) {
    wanted_ = 0;
    execute(time);
  }
}

void SoundBlaster::set_time_constant(std::uint8_t value) {
  time_constant_ = value;
  rate_ = 0;
}

std::int64_t SoundBlaster::sample_ticks() const {
  if (rate_ != 0) {
    return config_.clock_hz / rate_;
  }
  // 256 - 1000000 / rate, where the rate counts each side of a stereo sample.
  const int sides = stereo_ && config_.model == Model::kPro ? 2 : 1;
  return (256 - time_constant_) * static_cast<std::int64_t>(sides) * config_.clock_hz / kTransferRate;
}

void SoundBlaster::execute(std::int64_t time) {
  const bool automatic = config_.model >= Model::k20; // what the DSP has from version 2 on
  const int word = parameter_[0] | parameter_[1] << 8;
  if (command_ >= 0xB0 && command_ <= 0xCF) {
    if (config_.model == Model::k16) {
      execute_transfer(time);
    }
    return;
  }
  const auto simple = [&](Mode mode, bool repeats, int bits, bool reference, bool fast) {
    if ((repeats || fast) && !automatic) {
      return;
    }
    wide_ = false;
    is_signed_ = false;
    stereo_ = config_.model == Model::kPro && (mixer_[0x0E] & 0x02) != 0 && bits == 0;
    adpcm_bits_ = static_cast<std::uint8_t>(bits);
    adpcm_reference_ = reference;
    adpcm_left_ = 0;
    adpcm_step_ = 0;
    high_speed_ = fast;
    start(mode, repeats, repeats || fast ? block_ : word + 1, time);
  };
  switch (command_) {
  case 0x10: // one sample, now
    stop();
    left_ = right_ = (parameter_[0] - 128) * 256;
    update_level(time);
    break;
  case 0x14:
    simple(Mode::kPlaying, false, 0, false, false);
    break;
  case 0x16:
  case 0x17:
    simple(Mode::kPlaying, false, 2, command_ == 0x17, false);
    break;
  case 0x74:
  case 0x75:
    simple(Mode::kPlaying, false, 4, command_ == 0x75, false);
    break;
  case 0x76:
  case 0x77:
    simple(Mode::kPlaying, false, 3, command_ == 0x77, false);
    break;
  case 0x1C:
    simple(Mode::kPlaying, true, 0, false, false);
    break;
  case 0x1F:
    simple(Mode::kPlaying, true, 2, true, false);
    break;
  case 0x7D:
    simple(Mode::kPlaying, true, 4, true, false);
    break;
  case 0x7F:
    simple(Mode::kPlaying, true, 3, true, false);
    break;
  case 0x90:
  case 0x91:
    simple(Mode::kPlaying, command_ == 0x90, 0, false, config_.model != Model::k16);
    break;
  case 0x20: // the input is silent
    answer(0x80);
    break;
  case 0x24:
    simple(Mode::kRecording, false, 0, false, false);
    break;
  case 0x2C:
    simple(Mode::kRecording, true, 0, false, false);
    break;
  case 0x98:
  case 0x99:
    simple(Mode::kRecording, command_ == 0x98, 0, false, config_.model != Model::k16);
    break;
  case 0x38:
    midi_ = parameter_[0];
    midi_sent_ = true;
    break;
  case 0x40:
    set_time_constant(parameter_[0]);
    break;
  case 0x41:
  case 0x42:
    if (config_.model == Model::k16) {
      rate_ = std::clamp(parameter_[0] << 8 | parameter_[1], 4000, 45'000);
    }
    break;
  case 0x48:
    block_ = word + 1;
    break;
  case 0x80:
    adpcm_bits_ = 0;
    stereo_ = false;
    start(Mode::kSilence, false, word + 1, time);
    break;
  case 0xD0:
  case 0xD5:
    paused_ = true;
    break;
  case 0xD4:
  case 0xD6:
    if (paused_ && mode_ != Mode::kIdle) {
      event_ = time + sample_ticks();
    }
    paused_ = false;
    break;
  case 0xD1:
  case 0xD3:
    if (config_.model != Model::k16) {
      speaker_ = command_ == 0xD1;
      update_level(time);
    }
    break;
  case 0xD8:
    answer(speaker_ ? 0xFF : 0x00);
    break;
  case 0xD9:
  case 0xDA:
    ending_ = true;
    break;
  case 0xE0:
    answer(static_cast<std::uint8_t>(~parameter_[0]));
    break;
  case 0xE1: {
    constexpr std::array<std::array<std::uint8_t, 2>, 4> kVersions{{{1, 5}, {2, 1}, {3, 2}, {4, 5}}};
    const auto& version = kVersions[static_cast<std::size_t>(config_.model)];
    answer(version[0]);
    answer(version[1]);
    break;
  }
  case 0xE3:
    if (config_.model >= Model::kPro) {
      for (const char letter : std::string_view("COPYRIGHT (C) CREATIVE TECHNOLOGY LTD, 1992.")) {
        answer(static_cast<std::uint8_t>(letter));
      }
      answer(0);
    }
    break;
  case 0xE4:
    test_register_ = parameter_[0];
    break;
  case 0xE8:
    answer(test_register_);
    break;
  case 0xF2:
    byte_interrupt_ = true;
    break;
  case 0xF3:
    word_interrupt_ = config_.model == Model::k16;
    break;
  case 0xF8:
    answer(0);
    break;
  default:
    break;
  }
}

// The 16's own: Bx for words and Cx for bytes; bit 3 the direction, bit 2 the automatic start.
void SoundBlaster::execute_transfer(std::int64_t time) {
  wide_ = command_ < 0xC0;
  stereo_ = (parameter_[0] & 0x20) != 0;
  is_signed_ = (parameter_[0] & 0x10) != 0;
  adpcm_bits_ = 0;
  start((command_ & 0x08) != 0 ? Mode::kRecording : Mode::kPlaying, (command_ & 0x04) != 0,
        (parameter_[1] | parameter_[2] << 8) + 1, time);
}

// ---- transfers ----

void SoundBlaster::start(Mode mode, bool automatic, int length, std::int64_t time) {
  mode_ = mode;
  automatic_ = automatic;
  ending_ = false;
  paused_ = false;
  length_ = length;
  to_fetch_ = mode == Mode::kSilence ? 0 : length;
  to_play_ = length;
  fifo_count_ = 0;
  event_ = time + sample_ticks();
}

void SoundBlaster::stop() {
  mode_ = Mode::kIdle;
  paused_ = false;
  to_fetch_ = 0;
  fifo_count_ = 0;
  event_ = kNever;
}

// A stereo sample of words is four bytes; the DSP keeps one ready besides the one it plays.
bool SoundBlaster::wants_data() const {
  const int sample = (stereo_ ? 2 : 1) * (wide_ ? 2 : 1);
  return (mode_ == Mode::kPlaying || mode_ == Mode::kRecording) && !paused_ && to_fetch_ > 0 &&
         fifo_count_ + (wide_ ? 2 : 1) <= (mode_ == Mode::kPlaying ? sample * 2 : sample);
}

std::uint8_t SoundBlaster::dma_read() {
  ++fifo_count_;
  --to_fetch_;
  return is_signed_ ? 0 : 0x80;
}

std::uint16_t SoundBlaster::dma_read_word() {
  fifo_count_ = static_cast<std::uint8_t>(fifo_count_ + 2);
  --to_fetch_;
  return is_signed_ ? 0 : 0x8000;
}

void SoundBlaster::dma_write(std::uint8_t value) {
  fifo_[fifo_count_++] = value;
  --to_fetch_;
}

void SoundBlaster::dma_write_word(std::uint16_t value) {
  fifo_[fifo_count_++] = static_cast<std::uint8_t>(value);
  fifo_[fifo_count_++] = static_cast<std::uint8_t>(value >> 8);
  --to_fetch_;
}

void SoundBlaster::end_block() {
  (wide_ ? word_interrupt_ : byte_interrupt_) = true;
  if (automatic_ && !ending_) {
    to_play_ = length_ = high_speed_ || config_.model != Model::k16 ? block_ : length_;
    to_fetch_ = length_;
    return;
  }
  high_speed_ = false;
  mode_ = Mode::kIdle;
  event_ = kNever;
}

int SoundBlaster::take_value() {
  const auto pop = [this] {
    const std::uint8_t value = fifo_[0];
    std::shift_left(fifo_.begin(), fifo_.end(), 1);
    --fifo_count_;
    return value;
  };
  --to_play_;
  if (wide_) {
    const std::uint8_t low = pop();
    const int value = low | pop() << 8;
    return is_signed_ ? static_cast<std::int16_t>(value) : value - 0x8000;
  }
  const std::uint8_t value = pop();
  return (is_signed_ ? static_cast<std::int8_t>(value) : value - 128) * 256;
}

// Creative's packed samples: a sign and a size of one to three bits, times a step that grows and shrinks with them. The
// byte's first sample is at its top.
int SoundBlaster::decode_adpcm() {
  const int bits = adpcm_bits_ == 3 && adpcm_left_ == 1 ? 2 : adpcm_bits_; // 2.6 bits: three, three and two
  int code = adpcm_byte_ >> (8 - bits) & ((1 << bits) - 1);
  adpcm_byte_ = static_cast<std::uint8_t>(adpcm_byte_ << bits);
  --adpcm_left_;
  if (bits < adpcm_bits_) {
    code <<= 1;
  }
  const int sign = 1 << (adpcm_bits_ - 1);
  const int size = code & (sign - 1);
  const int change = (size << (adpcm_step_ + (adpcm_bits_ == 2 ? 2 : 0))) >> 1;
  adpcm_value_ = static_cast<std::uint8_t>(std::clamp(adpcm_value_ + ((code & sign) != 0 ? -change : change), 0, 255));
  if (size >= 2 * adpcm_bits_ - 3 && adpcm_step_ < 3) {
    ++adpcm_step_;
  } else if (size == 0 && adpcm_step_ > 0) {
    --adpcm_step_;
  }
  return (adpcm_value_ - 128) * 256;
}

void SoundBlaster::play_sample(std::int64_t time) {
  if (mode_ == Mode::kSilence) {
    left_ = right_ = 0;
    --to_play_;
  } else if (mode_ == Mode::kRecording) {
    const int values = std::min(to_play_, stereo_ ? 2 : 1);
    if (fifo_count_ < values * (wide_ ? 2 : 1)) {
      return; // the bus is late
    }
    fifo_count_ = 0;
    to_play_ -= values;
  } else if (adpcm_bits_ != 0) {
    if (adpcm_left_ == 0) {
      if (fifo_count_ == 0) {
        return;
      }
      const int value = take_value() / 256 + 128;
      if (adpcm_reference_) {
        adpcm_reference_ = false;
        adpcm_value_ = static_cast<std::uint8_t>(value);
        left_ = right_ = (value - 128) * 256;
        update_level(time);
        return;
      }
      adpcm_byte_ = static_cast<std::uint8_t>(value);
      adpcm_left_ = static_cast<std::uint8_t>(adpcm_bits_ == 4 ? 2 : adpcm_bits_ == 3 ? 3 : 4);
    }
    left_ = right_ = decode_adpcm();
    update_level(time);
    if (to_play_ == 0 && adpcm_left_ == 0) {
      end_block();
    }
    return;
  } else {
    const int values = std::min(to_play_, stereo_ ? 2 : 1);
    if (fifo_count_ < values * (wide_ ? 2 : 1)) {
      return;
    }
    left_ = take_value();
    right_ = values == 2 ? take_value() : left_;
    // The Pro's stereo begins with the right side.
    if (stereo_ && config_.model == Model::kPro) {
      std::swap(left_, right_);
    }
    update_level(time);
  }
  if (to_play_ <= 0) {
    end_block();
  }
}

void SoundBlaster::run_to(std::int64_t time) {
  if (answer_time_ <= time) {
    answer_time_ = kNever;
    answer(0xAA);
  }
  while (event_ <= time) {
    const std::int64_t at = event_;
    if (paused_) {
      event_ = kNever;
      return;
    }
    event_ += sample_ticks();
    play_sample(at);
  }
}

// ---- the output ----

void SoundBlaster::put_level(int left, int right, std::int64_t time) {
  if (synth_ != nullptr && (left != left_out_ || right != right_out_)) {
    const std::int64_t place = std::max<std::int64_t>(time - frame_start_, 0) / config_.sound_ticks;
    synth_->add_delta(static_cast<std::uint32_t>(place), left - left_out_, right - right_out_);
  }
  left_out_ = left;
  right_out_ = right;
}

void SoundBlaster::update_level(std::int64_t time) {
  if (!speaker_) {
    put_level(0, 0, time);
    return;
  }
  const Gain voice = gain(kVoice);
  const auto scale = [](std::int32_t value, int level) {
    return static_cast<int>(static_cast<std::int64_t>(value) * kFullScale * level / (32768LL * 256));
  };
  put_level(scale(left_, voice.left), scale(right_, voice.right), time);
}

// ---- the mixer ----

void SoundBlaster::reset_mixer() {
  mixer_.fill(0);
  mixer_index_ = 0;
  // The sound chips' and the disc's levels, at the top. The mixer itself starts lower, and the card's own set-up
  // program, which nobody has to run here, raises them.
  for (const std::size_t index : {std::size_t{0x30}, std::size_t{0x31}, std::size_t{0x32}, std::size_t{0x33},
                                  std::size_t{0x34}, std::size_t{0x35}, std::size_t{0x36}, std::size_t{0x37}}) {
    mixer_[index] = 31 << 3;
  }
  mixer_[0x3C] = 0x1F;
  mixer_[0x3D] = 0x15;
  mixer_[0x3E] = 0x0B;
  mixer_[0x44] = mixer_[0x45] = mixer_[0x46] = mixer_[0x47] = 0x80;
}

std::uint8_t SoundBlaster::read_mixer() const {
  const bool sixteen = config_.model == Model::k16;
  const auto pair = [this](std::size_t index) {
    // The Pro's three bits for each side, or the four of the 16, of the 16's five.
    const int unused = config_.model == Model::k16 ? 0 : 0x11;
    return static_cast<std::uint8_t>((mixer_[index] & 0xF0) | mixer_[index + 1] >> 4 | unused);
  };
  switch (mixer_index_) {
  case 0x04:
    return pair(0x32);
  case 0x22:
    return pair(0x30);
  case 0x26:
    return pair(0x34);
  case 0x28:
    return pair(0x36);
  case 0x2E:
    return pair(0x38);
  case 0x80:
    if (!sixteen) {
      return 0xFF;
    }
    return static_cast<std::uint8_t>(interrupt_line_ == 2 || interrupt_line_ == 9 ? 1
                                     : interrupt_line_ == 5                       ? 2
                                     : interrupt_line_ == 7                       ? 4
                                                                                  : 8);
  case 0x81:
    return sixteen ? static_cast<std::uint8_t>(1 << byte_channel_ | 1 << word_channel_) : std::uint8_t{0xFF};
  case 0x82:
    return sixteen ? static_cast<std::uint8_t>((byte_interrupt_ ? 1 : 0) | (word_interrupt_ ? 2 : 0) | 0x20)
                   : std::uint8_t{0xFF};
  default:
    return mixer_[mixer_index_];
  }
}

void SoundBlaster::write_mixer(std::uint8_t value) {
  const auto pair = [&](std::size_t index) {
    const int low = config_.model == Model::k16 ? 0x08 : 0x18;
    mixer_[index] = static_cast<std::uint8_t>((value & 0xF0) | ((value & 0xF0) != 0 ? low : 0));
    mixer_[index + 1] = static_cast<std::uint8_t>((value & 0x0F) << 4 | ((value & 0x0F) != 0 ? low : 0));
  };
  switch (mixer_index_) {
  case 0x00:
    reset_mixer();
    return;
  case 0x04:
    pair(0x32);
    return;
  case 0x22:
    pair(0x30);
    return;
  case 0x26:
    pair(0x34);
    return;
  case 0x28:
    pair(0x36);
    return;
  case 0x2E:
    pair(0x38);
    return;
  case 0x80:
    if (config_.model == Model::k16) {
      interrupt_line_ = (value & 1) != 0 ? 9 : (value & 2) != 0 ? 5 : (value & 4) != 0 ? 7 : 10;
    }
    return;
  case 0x81:
    if (config_.model == Model::k16) {
      byte_channel_ = (value & 0x01) != 0 ? 0 : (value & 0x02) != 0 ? 1 : 3;
      word_channel_ = (value & 0x20) != 0 ? 5 : (value & 0x40) != 0 ? 6 : (value & 0x80) != 0 ? 7 : byte_channel_;
    }
    return;
  default:
    mixer_[mixer_index_] = value;
    return;
  }
}

SoundBlaster::Gain SoundBlaster::gain(Input input) const {
  // Of 256: room for music and a voice at the same time, both at their loudest.
  constexpr int kFull = 192;
  if (config_.model < Model::kPro) {
    return {kFull, kFull};
  }
  const std::size_t index = 0x30 + static_cast<std::size_t>(input) * 2;
  const auto side = [&](std::size_t place) {
    const int own = mixer_[index + place] >> 3;
    const int master = mixer_[0x30 + place] >> 3;
    // Nothing gets through at the Pro's lowest level.
    if (config_.model == Model::kPro && (own == 0 || master == 0)) {
      return 0;
    }
    return static_cast<int>((static_cast<std::int64_t>(kLevels[static_cast<std::size_t>(own)]) *
                                 kLevels[static_cast<std::size_t>(master)] >>
                             24) *
                            kFull / 256);
  };
  return {side(0), side(1)};
}

// ---- states ----

void SoundBlaster::sync_state(emu::StateArchive& archive) {
  archive.section("SoundBlaster", 1, [&] {
    archive.sync("interrupt_line", interrupt_line_);
    archive.sync("byte_channel", byte_channel_);
    archive.sync("word_channel", word_channel_);
    archive.sync("in_reset", in_reset_);
    archive.sync("answer_time", answer_time_);
    archive.sync_array("answers", std::span(answers_));
    archive.sync("answer_first", answer_first_);
    archive.sync("answer_count", answer_count_);
    archive.sync("last_answer", last_answer_);
    archive.sync("command", command_);
    archive.sync("parameters", parameters_);
    archive.sync("wanted", wanted_);
    archive.sync_array("parameter", std::span(parameter_));
    archive.sync("busy_until", busy_until_);
    archive.sync("test_register", test_register_);
    archive.sync("byte_interrupt", byte_interrupt_);
    archive.sync("word_interrupt", word_interrupt_);
    archive.sync("midi", midi_);
    archive.sync("midi_sent", midi_sent_);
    archive.sync("mode", mode_);
    archive.sync("automatic", automatic_);
    archive.sync("ending", ending_);
    archive.sync("paused", paused_);
    archive.sync("wide", wide_);
    archive.sync("stereo", stereo_);
    archive.sync("signed", is_signed_);
    archive.sync("high_speed", high_speed_);
    archive.sync("speaker", speaker_);
    archive.sync("adpcm_bits", adpcm_bits_);
    archive.sync("adpcm_byte", adpcm_byte_);
    archive.sync("adpcm_left", adpcm_left_);
    archive.sync("adpcm_step", adpcm_step_);
    archive.sync("adpcm_value", adpcm_value_);
    archive.sync("adpcm_reference", adpcm_reference_);
    archive.sync("time_constant", time_constant_);
    archive.sync("rate", rate_);
    archive.sync("block", block_);
    archive.sync("length", length_);
    archive.sync("to_fetch", to_fetch_);
    archive.sync("to_play", to_play_);
    archive.sync_array("fifo", std::span(fifo_));
    archive.sync("fifo_count", fifo_count_);
    archive.sync("event", event_);
    archive.sync("left", left_);
    archive.sync("right", right_);
    archive.sync("left_out", left_out_);
    archive.sync("right_out", right_out_);
    archive.sync("mixer_index", mixer_index_);
    archive.sync_array("mixer", std::span(mixer_));
    archive.sync("frame_start", frame_start_);
  });
}

} // namespace vitrine::devices
