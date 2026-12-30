// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/midi/roland_module.h"

#include <algorithm>
#include <cstdarg>
#include <cstdlib>
#include <limits>
#include <mt32emu/mt32emu.h>
#include <string_view>
#include <utility>

namespace vitrine::host {

namespace {

constexpr std::int64_t kModuleRate = MT32Emu::SAMPLE_RATE; // 32 kHz: what its event times count
constexpr std::int64_t kOutputRate = 48'000;               // of the accurate analogue output, and of Vitrine's sound
constexpr std::int64_t kFarAhead = kModuleRate / 5;

struct RomImage {
  RomImage(std::span<const std::uint8_t> bytes)
      : data(bytes.begin(), bytes.end()), file(data.data(), data.size()),
        image(MT32Emu::ROMImage::makeROMImage(&file)) {}
  ~RomImage() { MT32Emu::ROMImage::freeROMImage(image); }
  RomImage(const RomImage&) = delete;
  RomImage& operator=(const RomImage&) = delete;

  [[nodiscard]] bool is(MT32Emu::ROMInfo::Type type) const {
    const auto* info = image != nullptr ? image->getROMInfo() : nullptr;
    return info != nullptr && info->type == type;
  }

  std::vector<std::uint8_t> data;
  MT32Emu::ArrayFile file;
  const MT32Emu::ROMImage* image;
};

} // namespace

struct RolandModule::Synth {
  struct Report : MT32Emu::ReportHandler {
    void printDebug(const char* /*format*/, va_list /*values*/) override {}
    void showLCDMessage(const char* text) override {
      std::string_view message(text);
      message = message.substr(std::min(message.find_first_not_of(' '), message.size()));
      message = message.substr(0, message.find_last_not_of(' ') + 1);
      if (display && !message.empty()) {
        display(message);
      }
    }
    emu::MessageSink display;
  };

  Synth(std::span<const std::uint8_t> control_rom, std::span<const std::uint8_t> pcm_rom, emu::MessageSink display)
      : control(control_rom), pcm(pcm_rom), synth(&report), parser(synth) {
    report.display = std::move(display);
  }

  RomImage control, pcm;
  Report report;
  MT32Emu::Synth synth;
  MT32Emu::DefaultMidiStreamParser parser;
};

RolandModule::RolandModule(std::unique_ptr<Synth> synth) : synth_(std::move(synth)) {}
RolandModule::~RolandModule() = default;

std::unique_ptr<RolandModule> RolandModule::open(std::span<const std::uint8_t> control,
                                                 std::span<const std::uint8_t> pcm, emu::MessageSink display) {
  auto made = std::make_unique<Synth>(control, pcm, std::move(display));
  if (!made->control.is(MT32Emu::ROMInfo::Control) || !made->pcm.is(MT32Emu::ROMInfo::PCM) ||
      !made->synth.open(*made->control.image, *made->pcm.image, MT32Emu::AnalogOutputMode_ACCURATE)) {
    return nullptr;
  }
  // the machine's own port already spaces the bytes as the wire does
  made->synth.setMIDIDelayMode(MT32Emu::MIDIDelayMode_IMMEDIATE);
  return std::unique_ptr<RolandModule>(new RolandModule(std::move(made)));
}

void RolandModule::set_volume(int percent) {
  const float gain = static_cast<float>(percent) / 100.0F;
  synth_->synth.setOutputGain(gain);
  synth_->synth.setReverbOutputGain(gain);
}

emu::AudioView RolandModule::play(std::span<const emu::MidiOut::Byte> sent, emu::AudioView machine,
                                  std::size_t frames) {
  auto& synth = synth_->synth;
  frames = machine.samples.empty() ? frames : machine.frames();
  if (sent.empty() && !synth.isActive()) {
    timed_ = false; // its clock stands still while it isn't played
    return machine;
  }

  const std::int64_t now = synth.getInternalRenderedSampleCount();
  const auto frame = static_cast<std::int64_t>(frames) * kModuleRate / kOutputRate;
  for (const auto& byte : sent) {
    const auto at = static_cast<std::int64_t>(byte.time_us) * kModuleRate / 1'000'000;
    if (!timed_ || at - offset_ < now || at - offset_ > now + frame + kFarAhead) {
      timed_ = true;
      offset_ = at - now - frame;
    }
    synth_->parser.setTimestamp(static_cast<MT32Emu::Bit32u>(at - offset_));
    synth_->parser.parseStream(&byte.value, 1);
  }

  // Munt takes the unevenness of the module's pitch timer from rand(): the same each time it is played.
  std::srand(++played_);
  mix_.resize(frames * emu::kAudioChannels);
  synth.render(mix_.data(), static_cast<MT32Emu::Bit32u>(frames));
  if (machine.samples.empty()) {
    return machine;
  }
  std::ranges::transform(mix_, machine.samples, mix_.begin(), [](int a, int b) {
    using Limits = std::numeric_limits<std::int16_t>;
    return static_cast<std::int16_t>(std::clamp<int>(a + b, Limits::min(), Limits::max()));
  });
  return {mix_};
}

void RolandModule::silence() {
  constexpr MT32Emu::Bit32u kController = 0xB0, kHold = 64, kAllNotesOff = 123;
  auto& synth = synth_->synth;
  synth.flushMIDIQueue();
  for (MT32Emu::Bit32u channel = 0; channel < 16; ++channel) {
    synth.playMsgNow(kController | channel | kHold << 8);
    synth.playMsgNow(kController | channel | kAllNotesOff << 8);
  }
  timed_ = false;
}

} // namespace vitrine::host
