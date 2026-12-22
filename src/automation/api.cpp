// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "automation/api.h"

#include "common/hash.h"
#include "host/media/media_files.h"
#include "host/state/codec.h"
#include "host/state/savestate_file.h"

#include <cstring>
#include <filesystem>
#include <fstream>

namespace vitrine::automation {

FrameInfo Api::info() const {
  const auto c = session_->core().counters();
  FrameInfo out{c.frame, c.lag_count, c.is_lag, 0};
  if (const auto* dbg = session_->core().service<emu::Debuggable>()) {
    out.cycles = dbg->total_cycles();
  }
  return out;
}

std::map<std::string, std::uint64_t> Api::registers() const {
  std::map<std::string, std::uint64_t> out;
  if (const auto* dbg = session_->core().service<emu::Debuggable>()) {
    for (const auto& r : dbg->registers()) {
      out[r.name] = r.value;
    }
  }
  return out;
}

emu::Disassembly Api::disassemble(std::uint64_t address) const {
  const auto* dis = session_->core().service<emu::Disassembler>();
  if (dis == nullptr) {
    throw ApiError("this machine has no disassembler");
  }
  return dis->disassemble(address);
}

void Api::set_register(const std::string& name, std::uint64_t value) {
  auto* dbg = session_->core().service<emu::Debuggable>();
  if (dbg == nullptr || !dbg->set_register(name, value)) {
    throw ApiError("no writable register '" + name + "'");
  }
  session_->machine_changed();
}

void Api::set_button(const std::string& name, bool pressed) {
  const auto index = session_->controller().find_button(name);
  if (!index) {
    throw ApiError("no button '" + name + "'");
  }
  input_->override_button(*index, pressed);
}

void Api::set_axis(const std::string& name, std::int32_t value) {
  const auto index = session_->controller().find_axis(name);
  if (!index) {
    throw ApiError("no axis '" + name + "'");
  }
  input_->override_axis(*index, value);
}

std::map<std::string, bool> Api::buttons() const {
  std::map<std::string, bool> out;
  const auto& frame = input_->current();
  const auto names = session_->controller().buttons();
  for (std::size_t i = 0; i < names.size() && i < frame.button_count(); ++i) {
    out[names[i].name] = frame.pressed(i);
  }
  return out;
}

std::vector<std::string> Api::button_names() const {
  std::vector<std::string> out;
  for (const auto& b : session_->controller().buttons()) {
    out.push_back(b.name);
  }
  return out;
}

std::vector<std::string> Api::axis_names() const {
  std::vector<std::string> out;
  for (const auto& a : session_->controller().axes()) {
    out.push_back(a.name);
  }
  return out;
}

emu::MemoryDomain& Api::domain(const std::string& name) const {
  auto* domains = session_->core().service<emu::MemoryDomains>();
  if (domains == nullptr) {
    throw ApiError("this machine exposes no memory");
  }
  emu::MemoryDomain* d = name.empty() ? domains->main_memory() : domains->find(name);
  if (d == nullptr) {
    throw ApiError("no memory domain '" + name + "'");
  }
  return *d;
}

std::vector<std::string> Api::memory_domains() const {
  std::vector<std::string> out;
  if (auto* domains = session_->core().service<emu::MemoryDomains>()) {
    for (auto* d : domains->domains()) {
      out.emplace_back(d->name());
    }
  }
  return out;
}

std::uint64_t Api::domain_size(const std::string& name) const { return domain(name).size(); }

std::vector<std::uint8_t> Api::read(const std::string& name, std::uint64_t address, std::uint64_t length) const {
  auto& d = domain(name);
  if (address > d.size() || length > d.size() - address) {
    throw ApiError("read past the end of '" + std::string(d.name()) + "'");
  }
  std::vector<std::uint8_t> out(static_cast<std::size_t>(length));
  for (std::uint64_t i = 0; i < length; ++i) {
    out[static_cast<std::size_t>(i)] = d.peek(address + i);
  }
  return out;
}

void Api::write(const std::string& name, std::uint64_t address, std::span<const std::uint8_t> bytes) {
  auto& d = domain(name);
  if (!d.writable()) {
    throw ApiError("'" + std::string(d.name()) + "' is read-only");
  }
  if (address > d.size() || bytes.size() > d.size() - address) {
    throw ApiError("write past the end of '" + std::string(d.name()) + "'");
  }
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    d.poke(address + i, bytes[i]);
  }
  session_->machine_changed();
}

void Api::enable_timeline() {
  if (session_->timeline() == nullptr) {
    session_->enable_timeline({});
  }
}

host::Timeline& Api::timeline() {
  auto* timeline = session_->timeline();
  if (timeline == nullptr) {
    throw ApiError("no timeline is being kept (timeline.enable)");
  }
  return *timeline;
}

void Api::save_timeline_movie(const std::filesystem::path& path, host::Timeline::Position to,
                              std::optional<host::Timeline::Position> from) {
  session_->timeline_movie(to, from, {}).save(path);
}

std::uint64_t Api::hash(const std::string& name, std::uint64_t address, std::uint64_t length) const {
  const auto bytes = read(name, address, length);
  return fnv1a64(std::as_bytes(std::span(bytes)));
}

void Api::save_state_file(const std::filesystem::path& path) { host::save_state_file(*session_, path); }

void Api::load_state_file(const std::filesystem::path& path) { host::load_state_file(*session_, path); }

std::vector<std::byte> Api::screenshot_png() const { return host::encode_png(session_->core().video()); }

void Api::screenshot(const std::filesystem::path& path) const {
  const auto png = screenshot_png();
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
  if (!out) {
    throw ApiError("could not write " + path.string());
  }
}

std::vector<std::uint32_t> Api::framebuffer(int& width, int& height) const {
  const auto v = session_->core().video();
  width = v.width;
  height = v.height;
  std::vector<std::uint32_t> out(static_cast<std::size_t>(v.width) * v.height);
  for (int y = 0; y < v.height; ++y) {
    std::memcpy(out.data() + static_cast<std::size_t>(y) * v.width, v.row(y).data(),
                static_cast<std::size_t>(v.width) * 4);
  }
  return out;
}

namespace {

emu::MediaBay& bay_of(host::Session& s) {
  auto* bay = s.core().service<emu::MediaBay>();
  if (bay == nullptr) {
    throw ApiError("this machine has no media slots");
  }
  return *bay;
}

} // namespace

void Api::insert_media(std::size_t slot, const std::filesystem::path& path) {
  auto files = host::read_media_files(path, bay_of(*session_), slot);
  for (std::size_t i = 0; i < files.size(); ++i) {
    auto& f = files[i];
    if (i == 0) {
      session_->insert_media(slot, std::move(f));
    } else {
      session_->add_media(slot, std::move(f));
    }
  }
}

void Api::add_media(std::size_t slot, const std::filesystem::path& path) {
  for (auto& f : host::read_media_files(path, bay_of(*session_), slot)) {
    session_->add_media(slot, std::move(f));
  }
}

std::vector<std::string> Api::media_queue(std::size_t slot) const { return bay_of(*session_).queue(slot); }

std::optional<bool> Api::media_protected(std::size_t slot) const {
  const auto* bay = session_->core().service<emu::MediaBay>();
  return bay != nullptr ? bay->write_protected(slot) : std::nullopt;
}

std::optional<std::size_t> Api::media_current(std::size_t slot) const { return bay_of(*session_).current(slot); }

namespace {

const emu::TapeDeckStatus* deck_of(host::Session& s) { return s.core().service<emu::TapeDeckStatus>(); }

} // namespace

std::vector<emu::TapeDeckStatus::Block> Api::tape_blocks() const {
  const auto* deck = deck_of(*session_);
  return deck != nullptr && deck->loaded() ? deck->block_details() : std::vector<emu::TapeDeckStatus::Block>{};
}

int Api::tape_position() const {
  const auto* deck = deck_of(*session_);
  return deck != nullptr ? deck->current_block() : -1;
}

bool Api::tape_playing() const {
  const auto* deck = deck_of(*session_);
  return deck != nullptr && deck->playing();
}

std::string Api::tape_loader() const {
  const auto* deck = deck_of(*session_);
  return deck != nullptr && deck->loaded() ? deck->loader() : std::string();
}

void Api::arm_load_capture() {
  auto* exporter = session_->core().service<emu::SnapshotExport>();
  if (exporter == nullptr) {
    throw ApiError("this core does not take snapshots");
  }
  exporter->arm_load_capture(true);
}

namespace {
emu::InputRecording& input_recording(host::Session& session) {
  auto* rec = session.core().service<emu::InputRecording>();
  if (rec == nullptr) {
    throw ApiError("this core has no input recordings (RZX)");
  }
  return *rec;
}
} // namespace

void Api::rzx_play(const std::filesystem::path& path) { insert_media(input_recording(*session_).recording_slot(), path); }

emu::InputRecording::Playback Api::rzx_playback() const { return input_recording(*session_).playback(); }

void Api::rzx_stop_playback() { input_recording(*session_).stop_playback(); }

void Api::rzx_record() {
  if (!input_recording(*session_).start_recording()) {
    throw ApiError("can't record while a recording plays");
  }
}

void Api::rzx_take_over() {
  if (!input_recording(*session_).take_over_recording()) {
    throw ApiError("no recording is playing");
  }
}

bool Api::rzx_recording() const { return input_recording(*session_).recording(); }

std::uint64_t Api::rzx_finish(const std::string& path) {
  auto& rec = input_recording(*session_);
  const auto frames = rec.recorded_frames();
  auto done = rec.finish_recording();
  if (!done.error.empty()) {
    throw ApiError("the recording failed: " + done.error);
  }
  std::ofstream out(std::filesystem::path(std::u8string(path.begin(), path.end())), std::ios::binary);
  out.write(reinterpret_cast<const char*>(done.file.data()), static_cast<std::streamsize>(done.file.size()));
  if (!out) {
    throw ApiError("could not write " + path);
  }
  return frames;
}

std::optional<int> Api::take_load_capture(const std::string& path) {
  auto* exporter = session_->core().service<emu::SnapshotExport>();
  if (exporter == nullptr) {
    throw ApiError("this core does not take snapshots");
  }
  const auto capture = exporter->take_load_capture();
  if (!capture) {
    return std::nullopt;
  }
  const auto write = [](const std::string& file, const std::vector<std::uint8_t>& bytes) {
    std::ofstream out(std::filesystem::path(std::u8string(file.begin(), file.end())), std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!out) {
      throw ApiError("could not write " + file);
    }
  };
  write(path, capture->snapshot);
  if (!capture->loading_screen.empty()) {
    write(path + ".scr", capture->loading_screen);
  }
  return capture->next_block;
}

void Api::tape_seek(std::size_t block) {
  const auto* deck = deck_of(*session_);
  if (deck == nullptr || !deck->loaded()) {
    throw ApiError("no tape in");
  }
  if (block >= deck->blocks().size()) {
    throw ApiError("the tape has " + std::to_string(deck->blocks().size()) + " blocks");
  }
  session_->seek_media(deck->media_slot(), block);
}

} // namespace vitrine::automation
