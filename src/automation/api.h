// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "host/frame_digest.h"
#include "host/input/input_chain.h"
#include "host/session.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <span>
#include <stdexcept>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::automation {

// A request a script or remote client got wrong (unknown domain, address out of range...). The
// message is meant for that client.
class ApiError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

struct FrameInfo {
  std::uint64_t frame = 0;
  std::uint64_t lag_count = 0;
  bool lagged = false;
  std::uint64_t cycles = 0;
};

// The one automation API (plan §12.1). Lua scripts and the remote protocol are thin skins over it,
// so both can do exactly the same things. It never runs frames itself - the embedding app (CLI or
// GUI) does, so scripts and clients stay in lockstep with it.
class Api {
public:
  Api(host::Session& session, host::InputChain& input) : session_(&session), input_(&input) {}
  void rebind(host::Session& session, host::InputChain& input) {
    session_ = &session;
    input_ = &input;
  }

  [[nodiscard]] host::Session& session() { return *session_; }

  // ---- emu ----
  [[nodiscard]] FrameInfo info() const;
  [[nodiscard]] std::string core_id() const { return session_->factory().info().id; }
  [[nodiscard]] host::FrameDigest digest() const { return session_->digest(); }
  [[nodiscard]] std::map<std::string, std::uint64_t> registers() const;
  void set_register(const std::string& name, std::uint64_t value);
  // The instruction at `address` (throws ApiError if the machine has no disassembler).
  [[nodiscard]] emu::Disassembly disassemble(std::uint64_t address) const;

  // ---- joypad: forced for the next frame only (BizHawk's joypad.set) ----
  void set_button(const std::string& name, bool pressed);
  void set_axis(const std::string& name, std::int32_t value);
  [[nodiscard]] std::map<std::string, bool> buttons() const;  // as the core last received them
  [[nodiscard]] std::vector<std::string> button_names() const;
  [[nodiscard]] std::vector<std::string> axis_names() const;

  // ---- memory ----
  [[nodiscard]] std::vector<std::string> memory_domains() const;
  [[nodiscard]] std::uint64_t domain_size(const std::string& domain) const;
  [[nodiscard]] std::vector<std::uint8_t> read(const std::string& domain, std::uint64_t address, std::uint64_t length) const;
  void write(const std::string& domain, std::uint64_t address, std::span<const std::uint8_t> bytes);
  [[nodiscard]] std::uint64_t hash(const std::string& domain, std::uint64_t address, std::uint64_t length) const;

  // ---- states ----
  [[nodiscard]] std::vector<std::byte> save_state() { return session_->save_state(); }
  void load_state(std::span<const std::byte> state) { session_->load_state(state); }
  void save_state_file(const std::filesystem::path& path);
  void load_state_file(const std::filesystem::path& path);

  // ---- the session's timeline (host/timeline/timeline.h) ----
  // Kept from here on. A session that already keeps one goes on with it.
  void enable_timeline();
  // Throws ApiError if none is kept.
  [[nodiscard]] host::Timeline& timeline();
  void go_to(host::Timeline::Position position) { session_->go_to(position); }
  void save_timeline_movie(const std::filesystem::path& path, host::Timeline::Position to,
                           std::optional<host::Timeline::Position> from);

  // ---- video / audio ----
  [[nodiscard]] std::vector<std::byte> screenshot_png() const;
  void screenshot(const std::filesystem::path& path) const;
  [[nodiscard]] std::vector<std::uint32_t> framebuffer(int& width, int& height) const;

  // ---- media ----
  // A file, or every medium in a zip, into the slot's queue: insert puts the first in, add only
  // queues them (docs/media-queue.md).
  void insert_media(std::size_t slot, const std::filesystem::path& path);
  void add_media(std::size_t slot, const std::filesystem::path& path);
  void eject_media(std::size_t slot) { session_->eject_media(slot); }
  void select_media(std::size_t slot, std::optional<std::size_t> index) { session_->select_media(slot, index); }
  void remove_media(std::size_t slot, std::size_t index) { session_->remove_media(slot, index); }
  // The inserted disk's write-protect tab: nullopt where the slot has none or nothing is in.
  void protect_media(std::size_t slot, bool on) { session_->set_write_protected(slot, on); }
  [[nodiscard]] std::optional<bool> media_protected(std::size_t slot) const;
  [[nodiscard]] std::vector<std::string> media_queue(std::size_t slot) const;
  [[nodiscard]] std::optional<std::size_t> media_current(std::size_t slot) const;

  // ---- tape (the tape panel's view; docs/tape-disk-panels-and-tape-to-disk.md) ----
  // Every block with its program, title, type and timings; empty with no tape (or no deck).
  [[nodiscard]] std::vector<emu::TapeDeckStatus::Block> tape_blocks() const;
  // The block under the head (-1 with no tape) and whether it is playing.
  [[nodiscard]] int tape_position() const;
  [[nodiscard]] bool tape_playing() const;
  // The tape's loading scheme as the tape panel names it ("Speedlock", "Standard ROM loader"); empty with no
  // tape, or where the core doesn't look.
  [[nodiscard]] std::string tape_loader() const;
  // Winds the tape to a block (logged by a recording movie). Throws if there is no tape or no such block.
  void tape_seek(std::size_t block);
  // The capture as a tape loads (emu::SnapshotExport::arm_load_capture): arm it, then, once loading
  // has ended, write the snapshot to `path` (and the loading screen to `path` + ".scr", if one was
  // seen). Returns the tape block after the last one loaded, or nullopt while not done yet.
  void arm_load_capture();
  [[nodiscard]] std::optional<int> take_load_capture(const std::string& path);

  // The system's own input recordings (emu::InputRecording: the Spectrum's RZX). Playing one is
  // inserting it in its media slot (rzx_play). Throws ApiError if the core has none.
  void rzx_play(const std::filesystem::path& path);
  [[nodiscard]] emu::InputRecording::Playback rzx_playback() const;
  void rzx_stop_playback();
  void rzx_record();
  // Stops the recording playing and records on, keeping it (emu::InputRecording::take_over_recording).
  void rzx_take_over();
  [[nodiscard]] bool rzx_recording() const;
  // Ends the recording and writes it to `path`; returns its frames.
  std::uint64_t rzx_finish(const std::string& path);

private:
  [[nodiscard]] emu::MemoryDomain& domain(const std::string& name) const;

  host::Session* session_;
  host::InputChain* input_;
};

} // namespace vitrine::automation
