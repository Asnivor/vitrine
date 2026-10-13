// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/drive_sounds.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>

namespace vitrine::frontend {

namespace {

constexpr int kRate = 48000;
constexpr int kFadeFrames = kRate / 50;            // 20 ms, when the motor loop stops
constexpr std::uint64_t kMaxStepsPerFrame = 40;    // a long seek still sounds like one

std::uint32_t le32(const std::uint8_t* p) {
  return static_cast<std::uint32_t>(p[0] | (p[1] << 8) | (p[2] << 16)) | (static_cast<std::uint32_t>(p[3]) << 24);
}

// A 16-bit mono WAV's samples; empty if the file is missing or another format.
std::vector<std::int16_t> load_wav(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  const std::vector<std::uint8_t> d((std::istreambuf_iterator<char>(in)), {});
  if (d.size() < 12 || std::memcmp(d.data(), "RIFF", 4) != 0 || std::memcmp(d.data() + 8, "WAVE", 4) != 0) {
    return {};
  }
  bool mono16 = false;
  for (std::size_t at = 12; at + 8 <= d.size();) {
    const std::size_t size = le32(d.data() + at + 4);
    if (at + 8 + size > d.size()) {
      break;
    }
    const auto* body = d.data() + at + 8;
    if (std::memcmp(d.data() + at, "fmt ", 4) == 0 && size >= 16) {
      const int channels = body[2] | (body[3] << 8);
      const int bits = body[14] | (body[15] << 8);
      mono16 = channels == 1 && bits == 16 && le32(body + 4) == kRate;
    } else if (std::memcmp(d.data() + at, "data", 4) == 0 && mono16) {
      std::vector<std::int16_t> out(size / 2);
      std::memcpy(out.data(), body, out.size() * 2);
      return out;
    }
    at += 8 + size + (size & 1);
  }
  return {};
}

} // namespace

DriveSounds::DriveSounds(std::filesystem::path sounds_dir) : dir_(std::move(sounds_dir)) {}

void DriveSounds::reset() {
  seen_.clear();
  voices_.clear();
}

const DriveSounds::Samples& DriveSounds::samples(const std::string& kind) {
  auto [it, added] = sets_.try_emplace(kind);
  if (added) {
    auto dir = dir_ / kind;
    if (!std::filesystem::exists(dir / "motor_loop.wav")) {
      dir = dir_ / "3inch";  // the one mechanism recorded so far stands in for the others
    }
    auto& s = it->second;
    s.motor_start = load_wav(dir / "motor_start.wav");
    s.motor_loop = load_wav(dir / "motor_loop.wav");
    s.motor_stop = load_wav(dir / "motor_stop.wav");
    s.step = load_wav(dir / "step.wav");
    s.loaded = !s.motor_loop.empty();
  }
  return it->second;
}

void DriveSounds::frame(std::span<std::int16_t> frame, std::span<const emu::DriveActivity::Drive> drives, float volume) {
  const std::int64_t length = static_cast<std::int64_t>(frame.empty() ? kRate / 50 : frame.size() / 2);
  if (seen_.size() != drives.size()) {
    reset();
    seen_.resize(drives.size());
  }
  for (std::size_t i = 0; i < drives.size(); ++i) {
    const auto& d = drives[i];
    auto& seen = seen_[i];
    const auto& s = samples(d.kind);
    if (!s.loaded) {
      continue;
    }
    if (!seen.known) {  // first sight: a motor already running just hums; no backlog of steps
      seen = {true, d.motor, d.steps};
      if (d.motor) {
        voices_.push_back({&s.motor_loop, 0, 0, true, 0, i, true});
      }
    }
    if (d.motor && !seen.motor) {
      voices_.push_back({&s.motor_start, 0, 0, false, 0, i, false});
      voices_.push_back({&s.motor_loop, 0, static_cast<std::int64_t>(s.motor_start.size()) * 3 / 4, true, 0, i, true});
    } else if (!d.motor && seen.motor) {
      for (auto& v : voices_) {
        if (v.drive == i && v.motor && v.fade == 0) {
          v.fade = kFadeFrames;
        }
      }
      voices_.push_back({&s.motor_stop, 0, 0, false, 0, i, false});
    }
    const auto steps = std::min(d.steps - seen.steps, kMaxStepsPerFrame);
    const std::int64_t spacing = std::max(d.step_ms, 1) * kRate / 1000;
    for (std::uint64_t k = 0; k < steps; ++k) {
      voices_.push_back({&s.step, 0, static_cast<std::int64_t>(k) * spacing, false, 0, i, false});
    }
    seen.motor = d.motor;
    seen.steps = d.steps;
  }

  // mix (or, with no frame, just move every voice on)
  const float gain = std::clamp(volume, 0.0f, 1.0f);
  for (auto& v : voices_) {
    for (std::int64_t t = 0; t < length; ++t) {
      if (v.delay > 0) {
        --v.delay;
        continue;
      }
      if (v.pos >= v.samples->size()) {
        if (!v.loop || v.samples->empty()) {
          break;
        }
        v.pos = 0;
      }
      float sample = static_cast<float>((*v.samples)[v.pos++]) * gain;
      if (v.fade > 0) {
        sample *= static_cast<float>(v.fade) / kFadeFrames;
        if (--v.fade == 0) {
          v.samples = nullptr;  // finished
          break;
        }
      }
      if (!frame.empty()) {
        for (int c = 0; c < 2; ++c) {
          auto& out = frame[static_cast<std::size_t>(t) * 2 + static_cast<std::size_t>(c)];
          out = static_cast<std::int16_t>(std::clamp(static_cast<float>(out) + sample, -32768.0f, 32767.0f));
        }
      }
    }
  }
  std::erase_if(voices_, [](const Voice& v) {
    return v.samples == nullptr || (!v.loop && v.delay <= 0 && v.pos >= v.samples->size());
  });
}

} // namespace vitrine::frontend
