// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/edit/carry.h"
#include "media/medium/medium.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Changing what is on a tape image. The image is cut into its own blocks, each kept byte for byte as it was, known or
// not, so that a tape nothing was done to is saved exactly as it came.
namespace vitrine::media {

// A block as its format has it, and that format.
struct TapePiece {
  std::string format; // the registry's id: "tzx"
  std::vector<std::uint8_t> raw;
};

// What a block is, for a list of them.
struct PieceInfo {
  std::string name;     // "Header: GAME", "Data", "Pause"
  std::string about;    // "BASIC LINE 10", "2,000 ms"
  std::size_t at = 0;   // its contents within `raw`...
  std::size_t size = 0; // ...and how many of them there are; 0: it has none that can be changed as bytes
  int pause_ms = -1;    // the silence after it; -1: it doesn't say
  bool checked = false; // it ends with a check
  bool good = true;     // and that is right
  bool jumps = false;   // it goes to other blocks by counting them
  std::string title;    // a header's name, which can be changed
};
[[nodiscard]] PieceInfo describe(const TapePiece& piece);

class TapeEdit {
public:
  [[nodiscard]] static bool can_edit(std::string_view format);
  // Throws std::runtime_error, with a message for the user, if it isn't a tape whose blocks can be changed.
  explicit TapeEdit(const Medium& medium);

  [[nodiscard]] const Medium& medium() const { return *medium_; } // the tape as it now is, with its files
  [[nodiscard]] std::size_t size() const { return pieces_.size(); }
  [[nodiscard]] const TapePiece& piece(std::size_t n) const { return *pieces_.at(n); }

  // Each throws std::runtime_error, with a reason for the user, and then nothing has changed. Places count from 0.
  void insert(std::size_t at, const std::vector<TapePiece>& pieces);
  void remove(std::vector<std::size_t> which);
  // The blocks go, in their order, before the one that is at `to` now. Gives where the first of them is then.
  std::size_t move(std::vector<std::size_t> which, std::size_t to);
  void set_contents(std::size_t n, std::span<const std::uint8_t> bytes); // the check at the end included
  void set_pause(std::size_t n, int ms);
  void set_title(std::size_t n, std::string_view title); // its check is put right with it
  void fix_check(std::size_t n);
  // A file as the machine's ROM would save it: its header and its data, before the block at `at`. Gives how many
  // blocks.
  std::size_t add_file(std::size_t at, const NewFile& file);
  [[nodiscard]] bool can_add_files() const;

  void step(std::string name, const std::function<void()>& work);
  [[nodiscard]] std::string undo_name() const { return at_ > 0 ? states_[at_].name : std::string{}; }
  [[nodiscard]] std::string redo_name() const {
    return at_ + 1 < states_.size() ? states_[at_ + 1].name : std::string{};
  }
  void undo();
  void redo();
  [[nodiscard]] bool changed() const { return states_[at_].id != saved_; }
  void saved() { saved_ = states_[at_].id; }

  // One block as a tape of its own, to be listened to.
  [[nodiscard]] std::vector<std::uint8_t> tape_of(std::size_t n) const { return joined({pieces_.at(n)}); }
  // The changed image. Throws std::runtime_error if it doesn't read back as the same blocks.
  [[nodiscard]] std::vector<std::uint8_t> image() const;

private:
  using Pieces = std::vector<std::shared_ptr<const TapePiece>>;
  struct State {
    std::string name;
    std::uint64_t id = 0;
    Pieces pieces;
  };
  void change(std::string name, const std::function<void(Pieces&)>& work);
  void look_again();
  [[nodiscard]] std::vector<std::uint8_t> joined(const Pieces& pieces) const;

  std::string format_, name_;
  std::vector<std::uint8_t> head_; // what comes before the first block
  bool squeezed_ = false;          // the file is gzipped
  std::vector<std::uint8_t> original_;
  Pieces pieces_;
  std::vector<State> states_;
  std::size_t at_ = 0;
  std::uint64_t saved_ = 0, last_ = 0;
  bool inside_ = false;
  std::shared_ptr<const Medium> medium_;
};

// A block of one format as another has it. What that loses goes into `lost`. Throws std::runtime_error if it can't be.
[[nodiscard]] TapePiece convert_piece(const TapePiece& piece, std::string_view format, std::vector<std::string>& lost);

} // namespace vitrine::media
