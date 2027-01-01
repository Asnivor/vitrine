// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::host {

// Where a game's artwork is, and how it was told that the file is this game's.
struct ArtworkMatch {
  enum class How : std::uint8_t {
    None,
    Chosen,       // by the user, for this game
    MameName,     // called as MAME calls the game: "gnw_ball.zip"
    OtherName,    // called after the game: "Game & Watch - Ball (Nintendo).zip", "AC-01.png"
    Layout,       // a zip archive whose layout file says whose it is
    Set,          // MAME's file for many games has it
    Ambiguous,    // called so that it may be another game's too: it is for the user to say
    ChosenMissing // the file that was chosen is no longer there
  };
  How how = How::None;
  std::filesystem::path path;      // Ambiguous: the file in question
  std::vector<std::string> rivals; // Ambiguous: the titles of the games it may be for

  [[nodiscard]] bool found() const { return how != How::None && how != How::Ambiguous && how != How::ChosenMissing; }
};

// What to say of it: "gnw_ball.zip, by MAME's name". `wanted` is the name that a file would be found by.
[[nodiscard]] std::string describe(const ArtworkMatch& match, std::string_view wanted);

// Why a file can't be used as artwork; empty if it can.
[[nodiscard]] std::string artwork_fault(const std::filesystem::path& path);

// Finds the screen artwork that the user has put in a folder, in any folders within it. What a file holds is never
// compared with a list: any picture of a game's background does, whoever made it. Its name decides, and where that
// leaves a doubt, nobody guesses.
class ArtworkFiles {
public:
  explicit ArtworkFiles(std::filesystem::path folder) : folder_(std::move(folder)) {}

  [[nodiscard]] const std::filesystem::path& folder() const { return folder_; }
  // The file that the user chose for a game (an empty path forgets it).
  void choose(const std::string& id, std::filesystem::path file);
  [[nodiscard]] const std::map<std::string, std::filesystem::path>& choices() const { return choices_; }

  // For each of a core's games, in their order.
  [[nodiscard]] std::vector<ArtworkMatch> find(std::span<const emu::ArtworkItem> games) const;

  // What a core asks for after emu::kArtworkFile: a game's id, or '?' and the name of a cartridge's file.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> load(std::span<const emu::ArtworkItem> games,
                                                              std::string_view wanted) const;

private:
  struct File {
    std::filesystem::path path;
    std::string stem; // UTF-8
    bool zip = false;
  };
  [[nodiscard]] std::vector<File> list() const;

  std::filesystem::path folder_;
  std::map<std::string, std::filesystem::path> choices_;
};

} // namespace vitrine::host
