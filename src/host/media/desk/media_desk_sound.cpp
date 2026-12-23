// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// A tape's sound in the media tool: its wave, what the pulses say, and listening to it.

#include "host/media/desk/media_desk.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>
#include <utility>

namespace vitrine::host {
namespace {

constexpr std::size_t kColumns = 480;
constexpr double kClosest = 0.001; // seconds across the window
constexpr std::size_t kMostListed = 500;
constexpr std::size_t kMostInSight = 60; // boxes; narrower ones would only be a blur

std::string time_text(double seconds) {
  const auto thousandths = static_cast<std::int64_t>(std::llround(seconds * 1000));
  return std::format("{}:{:02}.{:03}", thousandths / 60'000, thousandths / 1000 % 60, thousandths % 1000);
}

} // namespace

void MediaDesk::stop_sound() {
  if (around_.stop_playing) {
    around_.stop_playing();
  }
  playing_ = false;
}

void MediaDesk::play_wave(double from, double to) {
  if (!around_.play || wave_ == nullptr) {
    return;
  }
  try {
    around_.play(wave_->samples(from, to), 1, wave_->rate());
    played_from_ = from;
    playing_ = true;
  } catch (const std::exception& e) {
    view_.note = std::string("Not played: ") + e.what() + ".";
  }
}

// The whole tape's sound, or a block's.
void MediaDesk::show_wave(std::optional<std::size_t> block) {
  auto* h = held(place().id);
  try {
    auto* tape = block ? h->open->tape() : nullptr;
    if (block && tape == nullptr) {
      throw std::runtime_error(h->open->why_not());
    }
    std::string of = h->open->name();
    if (tape != nullptr) {
      const auto& piece = tape->piece(*block);
      wave_ = std::make_shared<media::TapeSound>(piece.format, tape->tape_of(*block));
      of = std::format("Block {}: {}", *block + 1, media::describe(piece).name);
    } else {
      wave_ = std::make_shared<media::TapeSound>(h->open->medium());
    }
    stop_sound();
    closer_ = h->open;
    map_.reset();
    wave_of_ = std::move(of);
    wave_from_ = wave_at_ = 0;
    wave_to_ = wave_->seconds();
    wave_part_ = -1;
    view_.page = Page::Wave;
  } catch (const std::exception& e) {
    view_.note = std::string("No sound to show: ") + e.what() + ".";
  }
}

void MediaDesk::zoom_wave(double times, double around) {
  const double wide =
      std::clamp((wave_to_ - wave_from_) / times, std::min(kClosest, wave_->seconds()), wave_->seconds());
  const double part = wave_to_ > wave_from_ ? (around - wave_from_) / (wave_to_ - wave_from_) : 0.5;
  wave_from_ = std::clamp(around - wide * part, 0.0, wave_->seconds() - wide);
  wave_to_ = wave_from_ + wide;
}

bool MediaDesk::act_sound(std::string_view action, std::size_t i) {
  auto* h = held(place().id);
  if (action == "wave" && h != nullptr) {
    const auto rows = chosen(place());
    show_wave(place().blocks && rows.size() == 1 ? std::optional(rows[0]) : std::nullopt);
    return true;
  }
  if (action == "stop_sound") {
    stop_sound();
    return true;
  }
  if (view_.page != Page::Wave || wave_ == nullptr) {
    return false;
  }
  const double wide = wave_to_ - wave_from_;
  if (action == "wave_at") { // in thousandths of the window
    wave_at_ = wave_from_ + wide * static_cast<double>(std::min<std::size_t>(i, 1000)) / 1000;
    wave_part_ = -1;
  } else if (action == "wave_in" || action == "wave_out") {
    zoom_wave(action == "wave_in" ? 2 : 0.5,
              wave_at_ >= wave_from_ && wave_at_ <= wave_to_ ? wave_at_ : wave_from_ + wide / 2);
  } else if (action == "wave_all") {
    wave_from_ = 0;
    wave_to_ = wave_->seconds();
  } else if (action == "wave_back" || action == "wave_on") {
    const double by = action == "wave_on" ? wide / 4 : -wide / 4;
    wave_from_ = std::clamp(wave_from_ + by, 0.0, wave_->seconds() - wide);
    wave_to_ = wave_from_ + wide;
  } else if (action == "wave_part" && i < wave_->parts().size()) {
    const auto& p = wave_->parts()[i];
    const double room = std::max((p.end - p.start) * 0.05, kClosest);
    wave_part_ = static_cast<int>(i);
    wave_at_ = p.start;
    wave_from_ = std::max(0.0, p.start - room);
    wave_to_ = std::min(wave_->seconds(), p.end + room);
  } else if (action == "play") { // the picked part, or from the cursor on
    const auto n = static_cast<std::size_t>(std::max(0, wave_part_));
    play_wave(wave_at_, wave_part_ >= 0 ? wave_->parts()[n].end : wave_->seconds());
  } else if (action == "play_seen") {
    play_wave(wave_from_, wave_to_);
  } else {
    return false;
  }
  return true;
}

bool MediaDesk::key_sound(std::string_view name) {
  if (view_.page == Page::Files) {
    const auto* open = open_in(place());
    const auto* f = open != nullptr ? open->medium().format() : nullptr;
    if (name == "F8" && f != nullptr && f->kind == media::Kind::Tape) {
      act("wave");
      return true;
    }
    return false;
  }
  if (view_.page != Page::Wave || wave_ == nullptr) {
    return false;
  }
  if (name == "Space") {
    act(playing_ ? "stop_sound" : "play");
  } else if (name == "+" || name == "=" || name == "Up") {
    act("wave_in");
  } else if (name == "-" || name == "Down") {
    act("wave_out");
  } else if (name == "Left") {
    act("wave_back");
  } else if (name == "Right") {
    act("wave_on");
  } else if (name == "Home") {
    act("wave_all");
  } else if (name == "PageDown" || name == "PageUp") {
    const auto last = static_cast<int>(wave_->parts().size()) - 1;
    if (last >= 0) {
      act("wave_part", std::clamp(wave_part_ + (name == "PageDown" ? 1 : -1), 0, last));
    }
  } else {
    return false;
  }
  return true;
}

void MediaDesk::show_sound(View& v) {
  const auto* open = open_in(place());
  const auto* f = open != nullptr ? open->medium().format() : nullptr;
  v.can_hear = f != nullptr && f->kind == media::Kind::Tape && open->medium().data != nullptr;
  if (v.page == Page::Wave && (open == nullptr || open != closer_.get())) {
    v.page = Page::Files;
  }
  if (v.page != Page::Wave || wave_ == nullptr) {
    if (playing_ && v.page != Page::Wave && v.page != Page::Show) {
      stop_sound(); // what is heard is what is shown
    }
    v.wave = {};
    return;
  }
  auto& w = v.wave;
  const double wide = wave_to_ - wave_from_;
  const auto across = [&](double at) { return (at - wave_from_) / wide; };
  w.title = wave_of_;
  w.about = wave_->recorded() ? std::format("A recording, {} samples a second", wave_->rate())
                              : "The sound this image stands for";
  w.stretch = std::format("{} to {} of {}", time_text(wave_from_), time_text(wave_to_), time_text(wave_->seconds()));
  w.peaks = wave_->peaks(wave_from_, wave_to_, kColumns);
  w.parts.clear();
  w.list.clear();
  const auto& parts = wave_->parts();
  for (std::size_t i = 0; i < parts.size(); ++i) {
    const auto& p = parts[i];
    const bool selected = static_cast<int>(i) == wave_part_;
    if (w.list.size() < kMostListed) {
      w.list.push_back({std::format("{}  {}", time_text(p.start), p.name),
                        p.bytes != 0 ? std::format("{} bytes{}", p.bytes, p.good ? "" : ", its check is wrong")
                                     : time_text(p.end - p.start),
                        selected});
    }
    if (p.end > wave_from_ && p.start < wave_to_ && w.parts.size() < kMostInSight) {
      const double left = std::max(0.0, across(p.start)), right = std::min(1.0, across(p.end));
      w.parts.push_back({right - left > 0.08 ? p.name : "", left, right - left, p.bytes != 0, !p.good, selected});
    }
  }
  w.more = static_cast<int>(parts.size() - w.list.size());
  w.cursor = wave_at_ >= wave_from_ && wave_at_ <= wave_to_ ? across(wave_at_) : -1;
  const double played = playing_ && around_.played ? around_.played() : -1;
  const double now = played_from_ + played;
  w.played = played >= 0 && now >= wave_from_ && now <= wave_to_ ? across(now) : -1;
  w.playing = playing_;
  w.can_play = around_.play != nullptr;
  w.zoomed = wide < wave_->seconds() * 0.999;
}

} // namespace vitrine::host
