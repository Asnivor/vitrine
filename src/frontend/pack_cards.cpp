// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// Writes the start screen's pictures of the machines (ui/models/<core>/<model>.png) again as WebP, for the packages: a
// seventh of the size. The install step runs it (cmake/VitrinePackaging.cmake); it isn't part of a package.

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace {

std::string utf8(const std::filesystem::path& path) {
  const auto text = path.u8string();
  return {text.begin(), text.end()};
}

constexpr float kQuality = 90.0f; // of the colours; WebP keeps the outline as it is

bool pack(const std::filesystem::path& from, const std::filesystem::path& to) {
  SDL_Surface* picture = IMG_Load(utf8(from).c_str());
  if (picture == nullptr) {
    return false;
  }
  const bool done = IMG_SaveWEBP(picture, utf8(to).c_str(), kQuality);
  SDL_DestroySurface(picture);
  return done;
}

int run(const std::filesystem::path& from, const std::filesystem::path& to) {
  std::vector<std::filesystem::path> cards;
  for (const auto& entry : std::filesystem::recursive_directory_iterator(from)) {
    if (entry.path().extension() == ".png") {
      cards.push_back(std::filesystem::relative(entry.path(), from));
      std::filesystem::create_directories((to / cards.back()).parent_path());
    }
  }
  std::atomic<std::size_t> next{0};
  std::atomic<int> failed{0};
  std::vector<std::thread> workers;
  for (unsigned i = 0; i < std::clamp(std::thread::hardware_concurrency() / 2, 1u, 8u); ++i) {
    workers.emplace_back([&] {
      for (std::size_t n = next++; n < cards.size(); n = next++) {
        auto target = to / cards[n];
        std::error_code ec;
        std::filesystem::remove(target, ec); // the .png of an installation made before
        target.replace_extension(".webp");
        if (!pack(from / cards[n], target)) {
          std::fprintf(stderr, "%s: %s\n", utf8(cards[n]).c_str(), SDL_GetError());
          ++failed;
        }
      }
    });
  }
  for (auto& worker : workers) {
    worker.join();
  }
  std::printf("%zu pictures of machines packed\n", cards.size());
  return failed == 0 && !cards.empty() ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
  if (argc != 3) {
    std::fprintf(stderr, "use: vitrine_pack_cards <ui/models> <folder to write>\n");
    return 2;
  }
  try {
    return run(argv[1], argv[2]);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
  }
}
