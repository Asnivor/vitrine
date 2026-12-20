// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/drive_sounds.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>

namespace vitrine::frontend {

namespace {

constexpr int kRate = 48000;
constexpr int kFadeFrames = kRate / 50;            // 20 ms, when the motor loop stops
constexpr std::uint64_t kMaxStepsPerFrame = 40;    // a long seek still sounds like one
constexpr std::size_t kClickFade = kRate / 1000;   // 1 ms: a step cut short by the next one fades out over this
constexpr float kMotorLevel = 0.4f;                 // the motor, relative to the head steps
constexpr float kLowCutHz = 200.0f;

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

DriveSounds::HighPass::HighPass(float cutoff_hz, float rate_hz) {
  const double w0 = 2.0 * std::numbers::pi * cutoff_hz / rate_hz;
  const double q = 1.0 / std::numbers::sqrt2;  // Butterworth
  const double alpha = std::sin(w0) / (2.0 * q);
  const double a0 = 1.0 + alpha;
  b0 = static_cast<float>((1.0 + std::cos(w0)) / 2.0 / a0);
  b1 = static_cast<float>(-(1.0 + std::cos(w0)) / a0);
  b2 = b0;
  a1 = static_cast<float>(-2.0 * std::cos(w0) / a0);
  a2 = static_cast<float>((1.0 - alpha) / a0);
}

float DriveSounds::HighPass::operator()(float x) {
  const float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
  x2 = x1;
  x1 = x;
  y2 = y1;
  y1 = y;
  return y;
}

DriveSounds::DriveSounds(std::filesystem::path sounds_dir)
    : dir_(std::move(sounds_dir)), low_cut_(kLowCutHz, static_cast<float>(kRate)) {}

void DriveSounds::reset() {
  seen_.clear();
  voices_.clear();
  low_cut_.clear();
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
    s.bump = load_wav(dir / "bump.wav");
    if (s.bump.empty()) {
      s.bump = s.step;
    }
    // optional: a disk going in and coming out (from this mechanism's folder only; another's would be wrong)
    if (dir == dir_ / kind) {
      s.insert = load_wav(dir / "insert.wav");
      s.eject = load_wav(dir / "eject.wav");
    }
    s.loaded = !s.motor_loop.empty();
  }
  return it->second;
}

void DriveSounds::frame(std::span<std::int16_t> frame, std::span<const emu::DriveActivity::Drive> drives, float volume,
                        bool motor) {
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
      seen = {true, d.motor, d.steps, d.bumps, d.disk};
      if (d.motor) {
        voices_.push_back({&s.motor_loop, 0, 0, true, 0, i, true, kMotorLevel});
      }
    }
    if (d.motor && !seen.motor) {
      voices_.push_back({&s.motor_start, 0, 0, false, 0, i, false, kMotorLevel});
      voices_.push_back(
          {&s.motor_loop, 0, static_cast<std::int64_t>(s.motor_start.size()) * 3 / 4, true, 0, i, true, kMotorLevel});
    } else if (!d.motor && seen.motor) {
      for (auto& v : voices_) {
        if (v.drive == i && v.motor && v.fade == 0) {
          v.fade = kFadeFrames;
        }
      }
      voices_.push_back({&s.motor_stop, 0, 0, false, 0, i, false, kMotorLevel});
    }
    // the steps; the frame's bumps (steps against the stop) are its last ones, a bump sound each
    const auto steps = std::min(d.steps - seen.steps, kMaxStepsPerFrame);
    const auto bumps = std::min(d.bumps - seen.bumps, steps);
    const std::int64_t spacing = std::max(d.step_ms, 1) * kRate / 1000;
    // A seek is a train of separate clicks at the step rate: each step's sound stops where the next begins and only
    // the last rings out. (Played whole, a recording longer than the step time piles up on itself: a 50 ms clunk
    // every 5 ms is ten at once, a low buzz instead of a seek.)
    for (std::uint64_t k = 0; k < steps; ++k) {
      const auto* sound = k >= steps - bumps ? &s.bump : &s.step;
      const std::size_t limit = k + 1 < steps ? static_cast<std::size_t>(spacing) : 0;
      voices_.push_back({sound, 0, static_cast<std::int64_t>(k) * spacing, false, 0, i, false, 1.0f, true, limit});
    }
    // a disk put in or taken out, where the mechanism has the sound
    if (d.disk != seen.disk) {
      const auto& sound = d.disk ? s.insert : s.eject;
      if (!sound.empty()) {
        voices_.push_back({&sound, 0, 0, false, 0, i, false, 1.0f, true});
      }
    }
    seen.disk = d.disk;
    seen.motor = d.motor;
    seen.steps = d.steps;
    seen.bumps = d.bumps;
  }

  // mix onto the bus (or, with no frame, just move every voice on)
  const float gain = std::clamp(volume, 0.0f, 1.0f);
  bus_.assign(frame.empty() ? 0 : static_cast<std::size_t>(length), 0.0f);
  for (auto& v : voices_) {
    const float level = v.head || motor ? v.level : 0.0f;  // a silenced motor still runs, unheard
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
      if (v.limit != 0 && v.pos >= v.limit) {
        v.samples = nullptr;  // cut short by the next step
        break;
      }
      float sample = static_cast<float>((*v.samples)[v.pos++]) * gain * level;
      if (v.limit != 0 && v.limit - v.pos < kClickFade) {
        sample *= static_cast<float>(v.limit - v.pos) / kClickFade;
      }
      if (v.fade > 0) {
        sample *= static_cast<float>(v.fade) / kFadeFrames;
        if (--v.fade == 0) {
          v.samples = nullptr;  // finished
          break;
        }
      }
      if (!bus_.empty()) {
        bus_[static_cast<std::size_t>(t)] += sample;
      }
    }
  }
  if (bus_.empty()) {
    low_cut_.clear();  // silent: start the filter afresh when the sound comes back
  }
  for (std::size_t t = 0; t < bus_.size(); ++t) {
    const float sample = low_cut_(bus_[t]);
    for (std::size_t c = 0; c < 2; ++c) {
      auto& out = frame[t * 2 + c];
      out = static_cast<std::int16_t>(std::clamp(static_cast<float>(out) + sample, -32768.0f, 32767.0f));
    }
  }
  std::erase_if(voices_, [](const Voice& v) {
    return v.samples == nullptr || (!v.loop && v.delay <= 0 && v.pos >= v.samples->size());
  });
}

} // namespace vitrine::frontend
