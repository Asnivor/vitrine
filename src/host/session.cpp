// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/session.h"

#include <format>
#include <stdexcept>

namespace vitrine::host {

namespace {

constexpr std::uint16_t kSessionStateVersion = 1;

} // namespace

Session::Session(const emu::CoreFactory& factory, emu::SettingsValues sync_settings, emu::SettingsValues settings,
                 SessionOptions options)
    : factory_(&factory), sync_settings_(std::move(sync_settings)), settings_(std::move(settings)) {
  if (&sync_settings_.schema() != &factory.sync_schema() || &settings_.schema() != &factory.settings_schema()) {
    throw std::invalid_argument("settings were not made from this core's schemas");
  }
  const emu::CoreCreateParams params{sync_settings_, settings_, options.deterministic, {}, {}};
  core_ = factory.create(params);
}

emu::FrameResult Session::run_frame(const emu::InputFrame& input, emu::RunFlags flags) {
  if (rewinder_ && !rewind_suspended_) {
    const auto frame = core_->counters().frame;
    if (rewinder_->should_capture(frame)) {
      capture_buffer_.clear();
      auto ar = emu::StateArchive::writer(capture_buffer_);
      sync_with_header(ar);
      rewinder_->capture(frame, capture_buffer_);
    }
  }
  const auto result = core_->run_frame(input, flags);
  last_lagged_ = result.lagged;
  return result;
}

FrameDigest Session::digest() const { return {hash_video(core_->video()), hash_audio(core_->audio()), last_lagged_}; }

void Session::put_settings(emu::SettingsValues settings) {
  if (&settings.schema() != &factory_->settings_schema()) {
    throw std::invalid_argument("settings were not made from this core's schema");
  }
  settings_ = std::move(settings);
  core_->put_settings(settings_);
}

std::vector<std::byte> Session::save_state() {
  std::vector<std::byte> out;
  auto ar = emu::StateArchive::writer(out);
  sync_with_header(ar);
  return out;
}

void Session::sync_with_header(emu::StateArchive& ar) {
  std::string core_id = factory_->info().id;
  std::string sync_json = sync_settings_.to_json();
  ar.section("session", kSessionStateVersion, [&] {
    ar.sync("core", core_id);
    ar.sync("sync_settings", sync_json);
    ar.sync("last_lagged", last_lagged_);
  });
  if (ar.is_reading()) {
    if (core_id != factory_->info().id) {
      throw emu::StateError(std::format("this state is for core '{}', not '{}'", core_id, factory_->info().id));
    }
    if (sync_json != sync_settings_.to_json()) {
      throw emu::StateError("this state was saved with different sync settings (" + sync_json + ")");
    }
  }
  core_->sync_state(ar);
}

void Session::load_state(std::span<const std::byte> state) {
  load_state_keep_rewind(state);
  if (rewinder_) {
    rewinder_->clear();
  }
}

void Session::enable_rewind(const RewindConfig& config) { rewinder_.emplace(config); }

bool Session::rewind_step() {
  if (!rewinder_) {
    return false;
  }
  const auto current = core_->counters().frame;
  if (current < 2) {
    return false;
  }
  const auto state = rewinder_->newest_before(current - 1);
  if (state.empty()) {
    return false;
  }
  load_state_keep_rewind(state);
  return true;
}

void Session::load_state_keep_rewind(std::span<const std::byte> state) {
  // A failed load can leave a core half-written (and the header check runs after last_lagged_ is
  // read), so keep a known-good copy and restore it on any failure.
  const auto backup = save_state();
  try {
    auto ar = emu::StateArchive::reader(state);
    sync_with_header(ar);
    ar.finish();
  } catch (...) {
    auto restore = emu::StateArchive::reader(backup);
    sync_with_header(restore);
    throw;
  }
}

std::string Session::dump_state_text() {
  std::string out;
  auto ar = emu::StateArchive::text(out);
  sync_with_header(ar);
  return out;
}

} // namespace vitrine::host
