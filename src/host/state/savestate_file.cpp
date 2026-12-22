// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/state/savestate_file.h"

#include "common/long_path.h"
#include "common/version.h"
#include "host/state/codec.h"

#include <nlohmann/json.hpp>

#include <chrono>
#include <format>
#include <fstream>
#include <stdexcept>

namespace vitrine::host {

namespace {

constexpr const char* kMarkerName = "BizState 1.0";
constexpr const char* kMarkerValue = "3";
constexpr const char* kVersionName = "BizVersion.txt";
constexpr const char* kCoreName = "Core.bin.zst";
constexpr const char* kSyncName = "SyncSettings.json";
constexpr const char* kFramebufferName = "Framebuffer.png";
constexpr const char* kInfoName = "Info.json";
constexpr const char* kInputLogName = "Input Log.txt";
constexpr const char* kMediaName = "Media.txt";
constexpr int kZstdLevel = 3;

std::string emulator_string() { return std::string("Vitrine ") + version::kString; }

std::string first_media_name(Session& session) {
  if (auto* bay = session.core().service<emu::MediaBay>()) {
    for (std::size_t i = 0; i < bay->slots().size(); ++i) {
      if (auto name = bay->inserted(i)) {
        return *name;
      }
    }
  }
  return {};
}

SavestateInfo parse_info(const std::optional<std::vector<std::byte>>& bytes) {
  SavestateInfo info;
  if (!bytes) {
    return info;
  }
  try {
    const auto j = nlohmann::json::parse(to_string(*bytes));
    info.core = j.value("core", "");
    info.frame = j.value("frame", std::uint64_t{0});
    info.saved_at = j.value("saved_at", "");
    info.media = j.value("media", "");
    info.emulator = j.value("emulator", "");
  } catch (const nlohmann::json::exception&) {
    // Info is advisory; a damaged one never blocks a load.
  }
  return info;
}

} // namespace

std::vector<std::byte> write_savestate(Session& session) {
  const auto state = session.save_state();
  const auto video = session.core().video();

  nlohmann::ordered_json info;
  info["core"] = session.factory().info().id;
  info["frame"] = session.core().counters().frame;
  info["saved_at"] =
      std::format("{:%FT%TZ}", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
  info["media"] = first_media_name(session);
  info["emulator"] = emulator_string();

  ZipWriter zip;
  zip.add_text(kMarkerName, kMarkerValue);
  zip.add_text(kVersionName, emulator_string());
  zip.add(kCoreName, zstd_compress(state, kZstdLevel), false);
  zip.add_text(kSyncName, session.sync_settings().to_json());
  if (video.pixels != nullptr) {
    zip.add(kFramebufferName, encode_png(video), false);
  }
  zip.add_text(kInfoName, info.dump(2));
  if (const MovieSession* movie = session.movie()) {
    // As in BizHawk: a state taken during a movie carries the whole input log.
    zip.add_text(kInputLogName, movie->state_input_log(session.core().counters().frame));
    zip.add_text(kMediaName, movie->movie().media_text());
  }
  return zip.finish();
}

std::optional<SavestateInfo> peek_savestate(std::span<const std::byte> file, std::vector<std::byte>* framebuffer_png) {
  try {
    const ZipReader zip(file);
    if (!zip.read(kMarkerName)) {
      return std::nullopt;
    }
    if (framebuffer_png != nullptr) {
      *framebuffer_png = zip.read(kFramebufferName).value_or(std::vector<std::byte>{});
    }
    return parse_info(zip.read(kInfoName));
  } catch (const std::runtime_error&) {
    return std::nullopt;
  }
}

LoadedSavestate read_savestate(Session& session, std::span<const std::byte> file) {
  std::optional<ZipReader> zip;
  try {
    zip.emplace(file);
  } catch (const std::runtime_error&) {
    throw emu::StateError("this is not a savestate file");
  }
  // 1. Container marker and version. A different version is only a warning (BizHawk prompts).
  if (!zip->read(kMarkerName)) {
    throw emu::StateError("this is not a savestate file");
  }
  LoadedSavestate loaded;
  loaded.info = parse_info(zip->read(kInfoName));
  if (const auto v = zip->read(kVersionName); v && to_string(*v) != emulator_string()) {
    loaded.warnings.push_back("saved by " + to_string(*v) + "; this is " + emulator_string());
  }
  // 2. Sync settings must match exactly: they define the machine.
  const auto sync = zip->read(kSyncName);
  if (!sync) {
    throw emu::StateError("the savestate has no machine settings");
  }
  if (to_string(*sync) != session.sync_settings().to_json()) {
    if (!loaded.info.core.empty() && loaded.info.core != session.factory().info().id) {
      throw emu::StateError("this savestate is for a different machine (" + loaded.info.core + ")");
    }
    throw emu::StateError("this savestate was made with different machine settings");
  }
  // 3. During a movie, the state must carry the movie's input log; read-only loads must also be on
  //    the movie's timeline (checked before anything changes).
  MovieSession* movie = session.movie();
  std::uint64_t state_frame = 0;
  std::vector<std::string> state_frames;
  std::vector<MediaEvent> state_media;
  if (movie != nullptr) {
    const auto log = zip->read(kInputLogName);
    if (!log) {
      throw emu::StateError("this savestate was not made during this movie");
    }
    std::string key;
    state_frame = Movie::parse_input_log(to_string(*log), key, state_frames).value_or(state_frames.size());
    if (const auto media = zip->read(kMediaName)) {
      state_media = Movie::parse_media_text(to_string(*media));
    }
    if (movie->read_only()) {
      try {
        movie->check_timeline(state_frame, state_frames);
      } catch (const std::runtime_error& e) {
        throw emu::StateError(e.what());
      }
    }
  }
  // 4. The state itself (Session also checks the core id and restores itself on failure).
  const auto core = zip->read(kCoreName);
  if (!core) {
    throw emu::StateError("the savestate has no machine state");
  }
  std::vector<std::byte> state;
  try {
    state = zstd_decompress(*core);
  } catch (const std::runtime_error&) {
    throw emu::StateError("the savestate is damaged");
  }
  session.load_state(state);
  if (movie != nullptr) {
    movie->on_state_loaded(state_frame, std::move(state_frames), std::move(state_media));
  }
  // 5. The framebuffer, for showing straight away.
  loaded.framebuffer_png = zip->read(kFramebufferName).value_or(std::vector<std::byte>{});
  return loaded;
}

std::vector<std::byte> read_file(const std::filesystem::path& path) {
  std::ifstream in(long_path(path), std::ios::binary);
  if (!in) {
    throw std::runtime_error("could not open " + path.string());
  }
  in.seekg(0, std::ios::end);
  const auto size = static_cast<std::size_t>(in.tellg());
  in.seekg(0);
  std::vector<std::byte> data(size);
  in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size));
  return data;
}

void replace_file(const std::filesystem::path& path, std::span<const std::byte> data) {
  auto temp = path;
  temp += ".tmp";
  std::error_code ec;
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    out.close();
    if (!out) {
      std::filesystem::remove(temp, ec);
      throw std::runtime_error("could not write " + temp.string());
    }
  }
  std::filesystem::rename(temp, path, ec);
  if (ec) {
    const auto why = ec.message();
    std::filesystem::remove(temp, ec);
    throw std::runtime_error("could not write " + path.string() + ": " + why);
  }
}

void save_state_file(Session& session, const std::filesystem::path& path) {
  const auto data = write_savestate(session);
  std::error_code ec;
  if (path.has_parent_path()) {
    std::filesystem::create_directories(path.parent_path(), ec);
  }
  auto temp = path;
  temp += ".tmp";
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!out) {
      throw std::runtime_error("could not write " + temp.string());
    }
  }
  if (std::filesystem::exists(path, ec)) {
    auto backup = path;
    backup += ".bak";
    std::filesystem::rename(path, backup, ec);
  }
  std::filesystem::rename(temp, path, ec);
  if (ec) {
    throw std::runtime_error("could not write " + path.string() + ": " + ec.message());
  }
}

LoadedSavestate load_state_file(Session& session, const std::filesystem::path& path) {
  return read_savestate(session, read_file(path));
}

} // namespace vitrine::host
