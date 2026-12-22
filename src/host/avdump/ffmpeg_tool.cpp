// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/avdump/ffmpeg_tool.h"

#include "common/sha256.h"
#include "host/avdump/av_dump.h"
#include "host/state/codec.h"

#include <curl/curl.h>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace vitrine::host {

namespace {

// Gyan Doshi's Windows build (GPL-3.0), the smallest with every encoder the presets name.
constexpr const char* kUrl =
    "https://github.com/GyanD/codexffmpeg/releases/download/9.1/ffmpeg-9.1-essentials_build.zip";
constexpr const char* kSha256 = "b9bbbb3acece000cbeec994f856649354e52c773807841e78908374b24d658fd";
constexpr const char* kEntry = "ffmpeg-9.1-essentials_build/bin/ffmpeg.exe";
constexpr std::size_t kSize = 119'467'219;

struct Download {
  std::vector<std::byte> data;
  DownloadProgress* progress = nullptr;
};

std::size_t receive(char* data, std::size_t size, std::size_t count, void* user) {
  auto& download = *static_cast<Download*>(user);
  const auto bytes = size * count;
  const bool cancelled = download.progress != nullptr && download.progress->cancel;
  if (cancelled || download.data.size() + bytes > kSize) {
    return 0; // stops the transfer
  }
  const auto* first = reinterpret_cast<const std::byte*>(data);
  download.data.insert(download.data.end(), first, first + bytes);
  if (download.progress != nullptr) {
    download.progress->received = download.data.size();
  }
  return bytes;
}

} // namespace

std::string find_ffmpeg(const std::filesystem::path& folder) {
#ifdef _WIN32
  const auto own = folder / "ffmpeg.exe";
#else
  const auto own = folder / "ffmpeg";
#endif
  std::error_code error;
  return !folder.empty() && std::filesystem::exists(own, error) ? own.string() : find_ffmpeg();
}

bool ffmpeg_download_available() {
#ifdef _WIN32
  return true;
#else
  return false;
#endif
}

void download_ffmpeg(const std::filesystem::path& folder, DownloadProgress* progress) {
  if (!ffmpeg_download_available()) {
    throw std::runtime_error("install ffmpeg from your system's packages");
  }
  Download download;
  download.data.reserve(kSize);
  download.progress = progress;
  const std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl(curl_easy_init(), curl_easy_cleanup);
  if (curl == nullptr) {
    throw std::runtime_error("could not start the download");
  }
  curl_easy_setopt(curl.get(), CURLOPT_URL, kUrl);
  curl_easy_setopt(curl.get(), CURLOPT_USERAGENT, "Vitrine");
  curl_easy_setopt(curl.get(), CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(curl.get(), CURLOPT_MAXREDIRS, 5L);
  curl_easy_setopt(curl.get(), CURLOPT_PROTOCOLS_STR, "https");
  curl_easy_setopt(curl.get(), CURLOPT_REDIR_PROTOCOLS_STR, "https");
  curl_easy_setopt(curl.get(), CURLOPT_CONNECTTIMEOUT, 20L);
  curl_easy_setopt(curl.get(), CURLOPT_LOW_SPEED_LIMIT, 1024L); // give up after a minute of next to nothing
  curl_easy_setopt(curl.get(), CURLOPT_LOW_SPEED_TIME, 60L);
  curl_easy_setopt(curl.get(), CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(curl.get(), CURLOPT_FAILONERROR, 1L);
  curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, receive);
  curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &download);
  const auto result = curl_easy_perform(curl.get());
  if (progress != nullptr && progress->cancel) {
    throw std::runtime_error("the download was stopped");
  }
  if (result != CURLE_OK) {
    throw std::runtime_error(std::string("the download failed: ") + curl_easy_strerror(result));
  }
  if (sha256_hex(download.data) != kSha256) {
    throw std::runtime_error("the download isn't the file expected, so it was thrown away");
  }
  const auto program = ZipReader(download.data).read(kEntry);
  if (!program) {
    throw std::runtime_error("there is no ffmpeg in the download");
  }
  std::filesystem::create_directories(folder);
  const auto target = folder / "ffmpeg.exe";
  auto partial = target;
  partial += ".new";
  {
    std::ofstream out(partial, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(program->data()), static_cast<std::streamsize>(program->size()));
    if (!out) {
      throw std::runtime_error("could not write " + partial.string());
    }
  }
  std::filesystem::rename(partial, target);
}

} // namespace vitrine::host
