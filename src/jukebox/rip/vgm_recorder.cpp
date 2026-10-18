// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "jukebox/rip/vgm_recorder.h"

#include "common/hash.h"
#include "jukebox/rip/ay_ripper.h"

#include <algorithm>
#include <stdexcept>

namespace vitrine::jukebox {

namespace {

using Kind = emu::SoundChipLog::Kind;
namespace vgm = cores::vgm;

bool ay_audible(const std::array<std::uint8_t, 16>& r) {
  for (int ch = 0; ch < 3; ++ch) {
    const bool tone = (r[7] >> ch & 1) == 0, noise = (r[7] >> (ch + 3) & 1) == 0;
    if ((r[static_cast<std::size_t>(8 + ch)] & 0x1F) != 0 && (tone || noise)) {
      return true;
    }
  }
  return false;
}

bool saa_audible(const std::array<std::uint8_t, 32>& r) {
  if ((r[0x1C] & 1) == 0) {
    return false;
  }
  for (int ch = 0; ch < 6; ++ch) {
    if (r[static_cast<std::size_t>(ch)] != 0 && ((r[0x14] >> ch & 1) != 0 || (r[0x15] >> ch & 1) != 0)) {
      return true;
    }
  }
  return false;
}

// The SN76489's latches (VgmRecorder::sn_) after a byte.
void sn_apply(std::array<std::uint8_t, 12>& s, std::uint8_t b) {
  if ((b & 0x80) != 0) {
    s[11] = static_cast<std::uint8_t>((b >> 4) & 7);
  }
  const int reg = s[11];
  const bool latch = (b & 0x80) != 0;
  if ((reg & 1) != 0) {
    s[static_cast<std::size_t>(7 + (reg >> 1))] = static_cast<std::uint8_t>(b & 0x0F);
  } else if (reg == 6) {
    s[6] = static_cast<std::uint8_t>(b & 0x07);
  } else {
    const auto i = static_cast<std::size_t>(reg);  // tone reg >> 1, two bytes each
    int period = s[i] | (s[i + 1] << 8);
    period = latch ? (period & ~0x0F) | (b & 0x0F) : (period & 0x0F) | ((b & 0x3F) << 4);
    s[i] = static_cast<std::uint8_t>(period);
    s[i + 1] = static_cast<std::uint8_t>(period >> 8);
  }
}

// The bytes that put an SN76489 in that state: every latch, then the latched register again.
void sn_restore(std::vector<std::uint8_t>& out, const std::array<std::uint8_t, 12>& s) {
  for (int c = 0; c < 3; ++c) {
    const int period = s[static_cast<std::size_t>(c * 2)] | (s[static_cast<std::size_t>(c * 2 + 1)] << 8);
    vgm::put_write(out, vgm::Chip::Sn, 0, static_cast<std::uint8_t>(0x80 | (c << 5) | (period & 0x0F)));
    vgm::put_write(out, vgm::Chip::Sn, 0, static_cast<std::uint8_t>((period >> 4) & 0x3F));
    vgm::put_write(out, vgm::Chip::Sn, 0, static_cast<std::uint8_t>(0x90 | (c << 5) | s[static_cast<std::size_t>(7 + c)]));
  }
  vgm::put_write(out, vgm::Chip::Sn, 0, static_cast<std::uint8_t>(0xE0 | s[6]));
  vgm::put_write(out, vgm::Chip::Sn, 0, static_cast<std::uint8_t>(0xF0 | s[10]));
  // a data byte that follows goes where the machine had latched
  const int reg = s[11];
  if (reg != 7) {
    const auto low = (reg & 1) != 0 ? s[static_cast<std::size_t>(7 + (reg >> 1))]
                     : reg == 6     ? s[6]
                                    : static_cast<std::uint8_t>(s[static_cast<std::size_t>(reg)] & 0x0F);
    vgm::put_write(out, vgm::Chip::Sn, 0, static_cast<std::uint8_t>(0x80 | (reg << 4) | low));
  }
}

bool sn_audible(const std::array<std::uint8_t, 12>& s) {
  return s[7] != 15 || s[8] != 15 || s[9] != 15 || s[10] != 15;
}

vgm::Chip vgm_chip(Kind k) {
  return k == Kind::Ay ? vgm::Chip::Ay : k == Kind::Sn76489 ? vgm::Chip::Sn : vgm::Chip::Saa;
}

} // namespace

VgmRecorder::VgmRecorder(host::Session& session)
    : log_(session.core().service<emu::SoundChipLog>()) {
  if (log_ == nullptr) {
    throw std::runtime_error(session.factory().info().name + " can't record its sound chips as a VGM log");
  }
  chips_ = log_->sound_chips();
  if (chips_.empty()) {
    throw std::runtime_error(session.factory().info().name + " has no sound chip to record (a 48K Spectrum has only its beeper)");
  }
  hz_ = log_->log_hz();
  sn_ = {0, 0, 0, 0, 0, 0, 0, 15, 15, 15, 15, 0};
  for (const auto& c : chips_) {
    const auto r = log_->chip_registers(c.kind);
    if (c.kind == Kind::Ay) {
      std::copy_n(r.begin(), std::min(r.size(), ay_.size()), ay_.begin());
    } else if (c.kind == Kind::Sn76489) {
      for (const auto b : r) {
        sn_apply(sn_, b);
      }
    } else {
      std::copy_n(r.begin(), std::min(r.size(), saa_.size()), saa_.begin());
    }
  }
  log_->set_chip_logging(true);
}

VgmRecorder::~VgmRecorder() { log_->set_chip_logging(false); }

void VgmRecorder::frame_done() {
  if (const auto hz = log_->log_hz(); hz != hz_) {
    base_sample_ += hz_ != 0 ? cycle_ * vgm::kSampleRate / hz_ : 0;
    cycle_ = 0;
    hz_ = hz;
  }
  chips_ = log_->sound_chips();  // (the jukebox's change with the song)
  Frame f;
  f.base_sample = base_sample_;
  f.start_cycle = cycle_;
  f.hz = hz_;
  f.ay_start = ay_;
  f.saa_start = saa_;
  f.sn_start = sn_;
  const auto writes = log_->chip_writes();
  f.writes.assign(writes.begin(), writes.end());
  for (const auto& w : writes) {
    if (w.chip == Kind::Ay) {
      ay_[w.reg & 15] = w.value;
    } else if (w.chip == Kind::Sn76489) {
      sn_apply(sn_, w.value);
    } else {
      saa_[w.reg & 31] = w.value;
    }
  }
  cycle_ += log_->logged_frame_cycles();
  // (the SN's latched register aside: which one a machine last latched doesn't change the sound)
  f.end_hash = (fnv1a64(std::as_bytes(std::span(ay_))) * 31 + fnv1a64(std::as_bytes(std::span(saa_)))) * 31 +
               fnv1a64(std::as_bytes(std::span(sn_).first(11)));
  f.audible = ay_audible(ay_) || saa_audible(saa_) || sn_audible(sn_);
  frames_.push_back(std::move(f));
}

std::uint64_t VgmRecorder::sample_of(const Frame& f, std::uint64_t cycle) {
  return f.base_sample + (f.hz != 0 ? (f.start_cycle + cycle) * vgm::kSampleRate / f.hz : 0);
}

std::uint64_t VgmRecorder::end_sample(std::size_t to) const {
  if (to < frames_.size()) {
    return sample_of(frames_[to], 0);
  }
  return base_sample_ + (hz_ != 0 ? cycle_ * vgm::kSampleRate / hz_ : 0);
}

std::vector<std::uint8_t> VgmRecorder::render(std::size_t from, std::size_t to, std::optional<std::size_t> loop,
                                              const vgm::Tag& tag) const {
  vgm::Build b;
  b.tag = tag;
  bool ay = false, saa = false, sn = false;
  for (const auto& c : chips_) {
    if (c.kind == Kind::Ay) {
      ay = true;
      b.ay_clock = c.clock;
      b.ay_type = c.ay_type;
    } else if (c.kind == Kind::Sn76489) {
      sn = true;
      b.sn_clock = c.clock;
      b.sn_feedback = c.sn_feedback;
      b.sn_width = c.sn_width;
      b.sn_flags = c.sn_flags;
    } else {
      saa = true;
      b.saa_clock = c.clock;
    }
  }
  if (from >= to || to > frames_.size()) {
    return vgm::build(b);
  }
  // the chips as the first frame began
  const auto& first = frames_[from];
  if (ay) {
    for (std::uint8_t r = 0; r < 14; ++r) {
      vgm::put_write(b.commands, vgm::Chip::Ay, r, first.ay_start[r]);
    }
  }
  if (saa) {
    for (std::uint8_t r = 0; r < 0x1A; ++r) {
      vgm::put_write(b.commands, vgm::Chip::Saa, r, first.saa_start[r]);
    }
    vgm::put_write(b.commands, vgm::Chip::Saa, 0x1C, first.saa_start[0x1C]);
  }
  if (sn) {
    sn_restore(b.commands, first.sn_start);
  }
  const auto base = sample_of(first, 0);
  std::uint64_t at = 0;
  std::uint64_t loop_at = 0;
  const auto wait_to = [&](std::uint64_t sample) {
    if (sample > at) {
      vgm::put_wait(b.commands, sample - at);
      at = sample;
    }
  };
  for (std::size_t i = from; i < to; ++i) {
    const auto& f = frames_[i];
    if (loop && i == *loop) {
      wait_to(sample_of(f, 0) - base);
      b.loop_command = b.commands.size();
      loop_at = at;
    }
    for (const auto& w : f.writes) {
      wait_to(sample_of(f, w.cycle) - base);
      vgm::put_write(b.commands, vgm_chip(w.chip), w.reg, w.value);
    }
  }
  wait_to(end_sample(to) - base);
  b.total_samples = static_cast<std::uint32_t>(at);
  if (b.loop_command) {
    b.loop_samples = static_cast<std::uint32_t>(at - loop_at);
  }
  return vgm::build(b);
}

std::vector<std::uint8_t> VgmRecorder::whole(const vgm::Tag& tag) const {
  return render(0, frames_.size(), std::nullopt, tag);
}

std::optional<VgmRecorder::Rip> VgmRecorder::rip(const vgm::Tag& tag, std::size_t min_loop_frames, std::size_t from) const {
  const auto start = std::find_if(frames_.begin() + static_cast<std::ptrdiff_t>(std::min(from, frames_.size())), frames_.end(),
                                  [](const Frame& f) { return f.audible; });
  if (start == frames_.end()) {
    return std::nullopt;
  }
  Rip r;
  r.start_frame = static_cast<std::size_t>(start - frames_.begin());
  std::vector<std::uint64_t> hashes;
  for (auto it = start; it != frames_.end(); ++it) {
    hashes.push_back(it->end_hash);
  }
  std::size_t period = 0;
  const std::size_t k = loop_length(hashes, min_loop_frames, &period);
  std::size_t end = frames_.size();
  std::optional<std::size_t> loop;
  if (k != 0 && period != 0) {
    // frames from k end as the ones a period before did, so the frame after k - p begins as the one
    // after k does: loop there, ending one time round later
    end = r.start_frame + k + 1;
    loop = r.start_frame + k - period + 1;
    r.loop_frame = *loop - r.start_frame;
    r.looped = true;
  } else if (k != 0) {
    end = r.start_frame + k;  // it fell silent (or still): it ends there
  }
  end = std::min(end, frames_.size());
  r.length_frames = end - r.start_frame;
  r.file = render(r.start_frame, end, loop, tag);
  return r;
}

} // namespace vitrine::jukebox
