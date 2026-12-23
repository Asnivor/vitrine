// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cli/media_edit_command.h"

#include "host/media/desk/open_medium.h"
#include "host/media/image_tool.h"
#include "media/edit/transfer.h"

#include <nlohmann/json.hpp>

#include <charconv>
#include <cstdio>
#include <stdexcept>

namespace vitrine::cli {
namespace {

using nlohmann::json;

int number(const std::string& text) {
  int n = -1;
  const auto end = text.data() + text.size();
  if (const auto r = std::from_chars(text.data(), end, n); r.ec != std::errc{} || r.ptr != end || n < 0) {
    throw std::invalid_argument("'" + text + "' isn't a number");
  }
  return n;
}

// Blocks are counted from 1 here, as the lists do.
std::vector<std::size_t> numbers(const std::vector<std::string>& texts) {
  std::vector<std::size_t> out;
  for (const auto& t : texts) {
    const int n = number(t);
    if (n == 0) {
      throw std::invalid_argument("blocks are counted from 1");
    }
    out.push_back(static_cast<std::size_t>(n) - 1);
  }
  return out;
}

std::size_t volume_of(const host::OpenMedium& medium, int part) {
  const auto count = medium.medium().volumes.size();
  for (std::size_t v = 0; v < count; ++v) {
    if (medium.files(v) != nullptr && (part == 0 || v + 1 == static_cast<std::size_t>(part))) {
      return v;
    }
  }
  throw std::runtime_error(medium.name() + ": no files on it that Vitrine can read");
}

media::TapeEdit& tape_of(host::OpenMedium& medium) {
  if (medium.tape() == nullptr) {
    throw std::runtime_error(medium.name() + ": " + (medium.why_not().empty() ? "it isn't a tape" : medium.why_not()));
  }
  return *medium.tape();
}

void show(const media::CopyReport& report) {
  for (const auto& i : report.items) {
    if (i.becomes.empty() && !i.problem.empty()) {
      std::printf("%s  NOT COPIED: %s\n", i.name.c_str(), i.problem.c_str());
      continue;
    }
    std::string line = i.name;
    if (!i.becomes.empty() && i.becomes != i.name) {
      line += "  as " + i.becomes;
    }
    for (std::size_t n = 0; n < i.lost.size(); ++n) {
      line += (n == 0 ? "  without " : ", ") + i.lost[n];
    }
    if (!i.problem.empty()) {
      line += "  DAMAGED: " + i.problem;
    }
    std::printf("%s\n", line.c_str());
  }
}

json to_json(const media::CopyReport& report) {
  json all = json::array();
  for (const auto& i : report.items) {
    json j = {{"name", i.name}, {"becomes", i.becomes}, {"size", i.size}, {"folder", i.folder}, {"lost", i.lost}};
    if (!i.problem.empty()) {
      j["problem"] = i.problem;
    }
    all.push_back(std::move(j));
  }
  return all;
}

void print(const json& j) { std::printf("%s\n", j.dump(1, ' ', false, json::error_handler_t::replace).c_str()); }

} // namespace

int copy_media(const MediaEditOptions& o) {
  if (o.to.empty()) {
    throw std::invalid_argument("copy needs --to and the image to copy to");
  }
  host::OpenMedium from(host::to_path(o.file)), to(host::to_path(o.to));
  std::vector<media::TapePiece> pieces;
  std::vector<media::CopySource> files;
  std::string home;
  if (o.blocks) {
    const auto& tape = tape_of(from);
    for (const auto n : numbers(o.which)) {
      if (n >= tape.size()) {
        throw std::runtime_error("there is no such block on the tape");
      }
      pieces.push_back(tape.piece(n));
    }
  } else {
    const auto& source = *from.files(volume_of(from, o.from_part));
    home = source.name();
    std::vector<media::FileEntry> entries;
    for (const auto& path : o.which) {
      const auto e = media::find_file(source, path);
      if (!e) {
        throw std::runtime_error(path + " isn't on it");
      }
      entries.push_back(*e);
    }
    files = media::gather(source, o.which.empty() ? source.list() : entries);
  }
  const auto run = [&](media::CopyMode mode) {
    if (const auto* f = to.medium().format(); o.blocks || (f != nullptr && f->kind == media::Kind::Tape)) {
      auto& tape = tape_of(to);
      return o.blocks ? media::copy_blocks(pieces, tape, tape.size(), mode)
                      : media::copy_files(files, home, tape, tape.size(), mode);
    }
    if (to.disk() == nullptr) {
      throw std::runtime_error(to.name() + ": " + to.why_not());
    }
    return media::copy_files(files, home, *to.disk(), volume_of(to, o.part), o.folder, mode);
  };
  const auto plan = run(media::CopyMode::Trial);
  const bool write = !o.plan && plan.copied != 0 && (!plan.loses() || o.allow_loss);
  if (write) {
    (void)run(media::CopyMode::Do);
    to.save();
  }
  if (o.json) {
    print({{"written", write}, {"copied", plan.copied}, {"refused", plan.refused}, {"files", to_json(plan)}});
  } else {
    show(plan);
    if (write) {
      std::printf("written: %s\n", o.to.c_str());
    } else if (!o.plan) {
      std::printf("not written%s\n", plan.copied != 0 ? "; --allow-loss writes it all the same" : "");
    }
  }
  return o.plan || (write && plan.refused == 0) ? 0 : 1;
}

int tape_blocks(const std::string& action, const MediaEditOptions& o) {
  host::OpenMedium medium(host::to_path(o.file));
  auto& tape = tape_of(medium);
  if (action == "blocks") {
    json all = json::array();
    for (std::size_t n = 0; n < tape.size(); ++n) {
      const auto info = media::describe(tape.piece(n));
      if (o.json) {
        json j = {{"block", n + 1}, {"name", info.name}, {"about", info.about}, {"size", info.size}};
        if (info.pause_ms >= 0) {
          j["pause"] = info.pause_ms;
        }
        if (info.checked) {
          j["good"] = info.good;
        }
        all.push_back(std::move(j));
      } else {
        std::printf("%4zu  %-28s %s%s\n", n + 1, info.name.c_str(), info.about.c_str(),
                    info.good ? "" : "  WRONG CHECK");
      }
    }
    if (o.json) {
      print(all);
    }
    return 0;
  }
  const bool pair = action == "pause-block" || action == "name-block";
  if (o.which.empty() || (pair && o.which.size() != 2) || (action == "move-blocks" && o.which.size() < 2)) {
    throw std::invalid_argument(action + " needs the blocks' numbers" +
                                (action == "pause-block"   ? " and the silence in milliseconds"
                                 : action == "name-block"  ? " and the new name"
                                 : action == "move-blocks" ? " and the one they go before"
                                                           : ""));
  }
  if (action == "pause-block") {
    tape.set_pause(numbers({o.which[0]})[0], number(o.which[1]));
  } else if (action == "name-block") {
    tape.set_title(numbers({o.which[0]})[0], o.which[1]);
  } else {
    auto which = numbers(o.which);
    if (action == "delete-blocks") {
      tape.remove(which);
    } else if (action == "move-blocks") {
      const auto before = which.back();
      which.pop_back();
      (void)tape.move(which, before);
    } else {
      tape.step("", [&] {
        for (const auto n : which) {
          tape.fix_check(n);
        }
      });
    }
  }
  if (o.to.empty()) {
    medium.save();
  } else {
    host::save_new_file(host::to_path(o.to), medium.image());
  }
  const auto& written = o.to.empty() ? o.file : o.to;
  if (o.json) {
    print({{"file", written}, {"blocks", tape.size()}});
  } else {
    std::printf("written: %s, %zu blocks\n", written.c_str(), tape.size());
  }
  return 0;
}

} // namespace vitrine::cli
