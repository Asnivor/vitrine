// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cli/media_command.h"

#include "cli/media_edit_command.h"
#include "cli/media_job_command.h"
#include "cli/media_look_command.h"

#include "host/media/file_sums.h"
#include "host/media/image_tool.h"
#include "host/media/sparse_file.h"
#include "media/convert/convert.h"
#include "media/create/blank.h"
#include "media/edit/edit.h"
#include "media/medium/medium.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <random>
#include <stdexcept>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
// clang-format off: shellapi.h needs windows.h first
#include <windows.h>
#include <shellapi.h>
// clang-format on
#endif

namespace vitrine::cli {

namespace {

using nlohmann::json;
namespace fs = std::filesystem;

struct Options {
  std::string action, file, path, to;
  int part = 0, from_part = 0; // from 1; 0: all
  std::string format, label, folder;
  std::vector<std::string> more; // what follows the path
  std::string at, count;         // where in the bytes, and how many
  int megabytes = 20;
  std::string partitions;        // of a new hard disk, as parse_partitions() reads them
  bool json = false, all = false, allow_loss = false, plan = false, blocks = false;
};

// The actions that take any number of names or blocks (media_edit_command.h).
bool is_edit(const std::string& action) {
  return action == "copy" || action == "blocks" || action == "delete-blocks" || action == "move-blocks" ||
         action == "fix-blocks" || action == "pause-block" || action == "name-block";
}

// Those of media_look_command.h.
bool is_look(const std::string& action) {
  return action == "map" || action == "bytes" || action == "write-bytes" || action == "find" || action == "compare" ||
         action == "sound" || action == "view";
}

Options parse(std::span<const std::string> args) {
  Options o;
  for (std::size_t i = 0; i < args.size(); ++i) {
    const auto& a = args[i];
    const auto value = [&]() -> const std::string& {
      if (++i >= args.size()) {
        throw std::invalid_argument(a + " needs a value");
      }
      return args[i];
    };
    if (a == "--to") {
      o.to = value();
    } else if (a == "--at") {
      o.at = value();
    } else if (a == "--count") {
      o.count = value();
    } else if (a == "--blocks") {
      o.blocks = true;
    } else if (a == "--part" || a == "--from-part") {
      const auto& v = value();
      auto& part = a == "--part" ? o.part : o.from_part;
      part = v.size() < 4 && !v.empty() && v.find_first_not_of("0123456789") == std::string::npos ? std::stoi(v) : 0;
      if (part == 0) {
        throw std::invalid_argument(a + " expects a partition's number, from 1");
      }
    } else if (a == "--format") {
      o.format = value();
    } else if (a == "--folder") {
      o.folder = value();
    } else if (a == "--label") {
      o.label = value();
    } else if (a == "--size") {
      const auto& v = value();
      o.megabytes =
          !v.empty() && v.size() < 7 && v.find_first_not_of("0123456789") == std::string::npos ? std::stoi(v) : 0;
    } else if (a == "--partition") {
      o.partitions += value() + " ";
    } else if (a == "--allow-loss") {
      o.allow_loss = true;
    } else if (a == "--plan") {
      o.plan = true;
    } else if (a == "--json") {
      o.json = true;
    } else if (a == "--all") {
      o.all = true;
    } else if (a.starts_with("--")) {
      throw std::invalid_argument("unknown option " + a);
    } else if (o.action.empty()) {
      o.action = a;
    } else if (o.file.empty()) {
      o.file = a;
    } else if (o.path.empty()) {
      o.path = a;
    } else {
      o.more.push_back(a);
    }
  }
  if (!o.more.empty() && o.action != "add" && o.action != "delete" && !is_edit(o.action) &&
      !is_look(o.action) && (o.action != "rename" || o.more.size() > 1)) {
    throw std::invalid_argument("too many arguments");
  }
  if (o.file.empty() && o.action != "formats" && o.action != "create") {
    throw std::invalid_argument("media needs an action and a file");
  }
  return o;
}

fs::path to_path(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }

const char* certainty_name(media::Certainty c) {
  switch (c) {
  case media::Certainty::Signature:
  case media::Certainty::Contents:
    return "certain";
  case media::Certainty::Size:
    return "likely";
  case media::Certainty::Name:
    return "by its name only";
  case media::Certainty::Possible:
    return "possible";
  }
  return "";
}

json to_json(const media::FileEntry& e) {
  json j = {{"name", e.name}, {"size", e.size}};
  const auto put = [&](const char* key, const std::string& value) {
    if (!value.empty()) {
      j[key] = value;
    }
  };
  j["folder"] = e.folder;
  put("kind", e.kind);
  put("attributes", e.attributes);
  put("date", e.date);
  put("comment", e.comment);
  return j;
}

json identify_json(const media::Medium& m) {
  json j = {{"name", m.name}, {"size", m.size}, {"matches", json::array()}, {"volumes", json::array()}};
  for (const auto& x : m.matches) {
    j["matches"].push_back({{"format", x.format->id},
                            {"name", x.format->name},
                            {"kind", media::kind_name(x.format->kind)},
                            {"certainty", certainty_name(x.certainty)},
                            {"reason", x.reason}});
  }
  for (const auto& v : m.volumes) {
    json volume = {{"name", v.name}, {"type", v.type}, {"offset", v.offset}, {"size", v.size}};
    if (v.files != nullptr) {
      volume["filing_system"] = v.files->name();
      volume["label"] = v.files->label();
      if (const auto free = v.files->free_bytes()) {
        volume["free"] = *free;
      }
    }
    j["volumes"].push_back(std::move(volume));
  }
  if (!m.facts.empty()) {
    j["facts"] = json::array();
    for (const auto& fact : m.facts) {
      j["facts"].push_back({{"name", fact.name}, {"value", fact.value}});
    }
  }
  if (!m.problem.empty()) {
    j["problem"] = m.problem;
  }
  return j;
}

int checksums(const Options& o) {
  const auto files = host::file_sums(o.file);
  json all = json::array();
  for (const auto& file : files) {
    json one = {{"name", file.name},    {"size", file.size},      {"crc32", file.sums.crc32},
                {"md5", file.sums.md5}, {"sha1", file.sums.sha1}, {"sha256", file.sums.sha256}};
    all.push_back(std::move(one));
    if (!o.json) {
      std::printf("%s, %llu bytes\n", file.name.c_str(), static_cast<unsigned long long>(file.size));
      for (const auto& [name, sum] : host::named_sums(file.sums)) {
        std::printf("  %-8s %s\n", name.c_str(), sum.c_str());
      }
    }
  }
  if (o.json) {
    std::printf("%s\n", all.dump(1, ' ', false, json::error_handler_t::replace).c_str());
  }
  return 0;
}

int identify(const media::Medium& m, const Options& o) {
  if (o.json) {
    std::printf("%s\n", identify_json(m).dump(1, ' ', false, json::error_handler_t::replace).c_str());
    return m.matches.empty() ? 1 : 0;
  }
  std::printf("file        %s, %llu bytes\n", m.name.c_str(), static_cast<unsigned long long>(m.size));
  for (std::size_t i = 0; i < m.matches.size(); ++i) {
    const auto& x = m.matches[i];
    if (i > 3 || (i > 0 && x.certainty != m.matches[0].certainty)) {
      break;
    }
    std::printf("%s %.*s (%.*s): %s, %s\n", i == 0 ? "format     " : "or         ",
                static_cast<int>(x.format->name.size()), x.format->name.data(),
                static_cast<int>(media::kind_name(x.format->kind).size()), media::kind_name(x.format->kind).data(),
                certainty_name(x.certainty), x.reason.c_str());
    if (i == 0 && x.certainty >= media::Certainty::Contents) {
      break;
    }
  }
  if (m.layout) {
    std::printf("sectors     %d cylinders, %d side%s, %d of %d bytes from %d%s\n", m.layout->cylinders, m.layout->sides,
                m.layout->sides == 1 ? "" : "s", m.layout->sectors, m.layout->sector_size, m.layout->first_sector,
                m.layout->odd_sectors != 0 ? (", and " + std::to_string(m.layout->odd_sectors) + " odd ones").c_str()
                                           : "");
  }
  for (const auto& fact : m.facts) {
    std::printf("%-11s %s\n", fact.name.c_str(), fact.value.c_str());
  }
  for (const auto& v : m.volumes) {
    if (!v.name.empty()) {
      std::printf("%-11s %s, %llu KB\n", v.name.c_str(), v.type.c_str(),
                  static_cast<unsigned long long>(v.size / 1024));
    }
    if (v.files == nullptr) {
      std::printf("files       none that Vitrine can read\n");
      continue;
    }
    std::printf("files       %s", v.files->name().c_str());
    if (const auto label = v.files->label(); !label.empty()) {
      std::printf(", \"%s\"", label.c_str());
    }
    if (const auto free = v.files->free_bytes()) {
      std::printf(", %llu bytes free", static_cast<unsigned long long>(*free));
    }
    std::printf("\n");
  }
  if (!m.problem.empty()) {
    std::printf("note        %s\n", m.problem.c_str());
  }
  return m.matches.empty() ? 1 : 0;
}

// The volumes the options mean that can be read. With none, says why.
std::vector<const media::Volume*> chosen(const media::Medium& m, const Options& o) {
  std::vector<const media::Volume*> out;
  for (std::size_t i = 0; i < m.volumes.size(); ++i) {
    if ((o.part == 0 || static_cast<std::size_t>(o.part) == i + 1) && m.volumes[i].files != nullptr) {
      out.push_back(&m.volumes[i]);
    }
  }
  if (out.empty()) {
    throw std::runtime_error(m.name + ": " + (m.problem.empty() ? "no files on it that Vitrine can read" : m.problem));
  }
  return out;
}

constexpr int kDeepest = 32; // a damaged folder can hold itself

template <typename F>
void walk(const media::FilingSystem& files, const media::FileEntry* folder, const std::string& path, bool deep,
          F&& each, int depth = 0) {
  for (const auto& e : files.list(folder)) {
    each(e, path + e.name);
    if (deep && e.folder && depth < kDeepest) {
      walk(files, &e, path + e.name + "/", deep, each, depth + 1);
    }
  }
}

int list(const media::Medium& m, const Options& o) {
  json all = json::array();
  bool found = false;
  for (const auto* v : chosen(m, o)) {
    std::optional<media::FileEntry> folder;
    if (!o.path.empty()) {
      folder = media::find_file(*v->files, o.path);
      if (!folder) {
        continue;
      }
    }
    found = true;
    if (!o.json && !v->name.empty()) {
      std::printf("%s:\n", v->name.c_str());
    }
    const auto show = [&](const media::FileEntry& e, const std::string& path) {
      if (o.json) {
        auto j = to_json(e);
        j["path"] = path;
        if (!v->name.empty()) {
          j["volume"] = v->name;
        }
        all.push_back(std::move(j));
        return;
      }
      std::string line = path + (e.folder ? "/" : "");
      line.resize(std::max<std::size_t>(line.size(), 34), ' ');
      line += e.folder ? "          "
                       : std::string(10 - std::min<std::size_t>(9, std::to_string(e.size).size()), ' ') +
                             std::to_string(e.size);
      for (const auto* s : {&e.date, &e.kind, &e.attributes, &e.comment}) {
        line += s->empty() ? "" : "  " + *s;
      }
      std::printf("%s\n", line.c_str());
    };
    if (folder && !folder->folder) {
      show(*folder, o.path);
    } else {
      walk(*v->files, folder ? &*folder : nullptr, o.path.empty() ? "" : o.path + "/", o.all, show);
    }
  }
  if (!found) {
    throw std::runtime_error(o.path + " isn't on it");
  }
  if (o.json) {
    std::printf("%s\n", all.dump(1, ' ', false, json::error_handler_t::replace).c_str());
  }
  return 0;
}

int extract(const media::Medium& m, const Options& o) {
  if (o.to.empty()) {
    throw std::invalid_argument("extract needs --to and a folder");
  }
  int written = 0, damaged = 0;
  bool found = false;
  json report = json::array();
  const auto saved = [&](const host::SavedFile& f) {
    ++written;
    damaged += f.problem.empty() ? 0 : 1;
    const auto text = f.path.u8string();
    const std::string shown(text.begin(), text.end());
    if (o.json) {
      report.push_back({{"file", shown}, {"size", f.size}});
      if (!f.problem.empty()) {
        report.back()["problem"] = f.problem;
      }
    } else {
      std::printf("%s%s\n", shown.c_str(), f.problem.empty() ? "" : ("  DAMAGED: " + f.problem).c_str());
    }
    return true;
  };
  const auto volumes = chosen(m, o);
  for (const auto* v : volumes) {
    auto folder = to_path(o.to);
    if (volumes.size() > 1) {
      folder /= to_path(media::safe_file_name(v->name));
    }
    std::optional<media::FileEntry> one;
    if (!o.path.empty()) {
      one = media::find_file(*v->files, o.path);
      if (!one) {
        continue;
      }
    }
    found = true;
    host::save_files(*v->files, one ? &*one : nullptr, folder, saved);
    if (one) {
      const auto fork = media::find_file(*v->files, o.path + ".rsrc");
      if (fork && media::resource_fork({&*fork, 1}, *one) != nullptr) {
        host::save_files(*v->files, &*fork, folder, saved);
      }
    }
  }
  if (!found) {
    throw std::runtime_error(o.path + " isn't on it");
  }
  if (o.json) {
    std::printf("%s\n", report.dump(1, ' ', false, json::error_handler_t::replace).c_str());
  } else {
    std::printf("%d file%s written%s\n", written, written == 1 ? "" : "s",
                damaged != 0 ? (", " + std::to_string(damaged) + " of them damaged").c_str() : "");
  }
  return damaged != 0 ? 1 : 0;
}

int formats(const Options& o) {
  json all = json::array();
  for (const auto* t : media::all_targets()) {
    if (o.json) {
      all.push_back({{"id", t->id}, {"extension", t->extension}, {"name", t->name}, {"note", t->note}});
    } else {
      std::printf("%-6s %-20s %s\n", std::string(t->id).c_str(), std::string(t->name).c_str(),
                  std::string(t->note).c_str());
    }
  }
  if (o.json) {
    std::printf("%s\n", all.dump(1).c_str());
  }
  return 0;
}

// `create <kind> <file>`; without them, the kinds there are.
int create(const Options& o) {
  if (o.file.empty()) {
    json all = json::array();
    for (const auto& b : media::blanks()) {
      if (o.json) {
        all.push_back({{"id", b.id}, {"extension", b.extension}, {"name", b.name}, {"note", b.note}});
      } else {
        std::printf("%-11s .%-4s %s: %s\n", std::string(b.id).c_str(), std::string(b.extension).c_str(),
                    std::string(b.name).c_str(), std::string(b.note).c_str());
      }
    }
    if (o.json) {
      std::printf("%s\n", all.dump(1).c_str());
    }
    return 0;
  }
  const auto* blank = media::find_blank(o.file);
  if (blank == nullptr) {
    throw std::invalid_argument("no blank medium is called '" + o.file + "'; `media create` lists them");
  }
  if (o.path.empty()) {
    throw std::invalid_argument("create needs the new image's name");
  }
  media::BlankOptions options;
  options.label = o.label;
  options.megabytes = static_cast<std::uint32_t>(o.megabytes);
  // no two disks alike, for the machines that tell a changed disk by its number
  options.serial = static_cast<std::uint32_t>(std::random_device{}()) & 0xFFFFFF;
  const auto partitions = media::parse_partitions(o.partitions);
  if (!partitions.empty() && blank->partitions == 0) {
    throw std::invalid_argument("that isn't divided into partitions");
  }
  options.partitions = partitions;
  const auto image = media::blank_image(*blank, options);
  host::save_new_image(to_path(o.path), image);
  if (o.json) {
    std::printf("%s\n", json({{"file", o.path}, {"size", image.size}}).dump(1).c_str());
  } else {
    std::printf("written: %s, %llu bytes\n", o.path.c_str(), static_cast<unsigned long long>(image.size));
  }
  return 0;
}

// `add`, `delete`, `rename` and `make-folder`: the image itself, or a new one with --to.
int change(const media::Medium& m, const Options& o) {
  if (o.path.empty() || (o.action == "rename" && o.more.empty())) {
    throw std::invalid_argument(o.action + (o.action == "rename" ? " needs a file's name and its new one"
                                            : o.action == "add"  ? " needs a file to put on the image"
                                                                 : " needs a name"));
  }
  media::ImageEdit edit(m);
  std::size_t volume = o.part != 0 ? static_cast<std::size_t>(o.part) - 1 : 0;
  while (o.part == 0 && !edit.can_change(volume) && volume + 1 < m.volumes.size()) {
    ++volume;
  }
  if (!edit.can_change(volume)) {
    throw std::runtime_error("the files on this kind of disk can't be changed yet");
  }
  int count = 0;
  auto all = o.more;
  all.insert(all.begin(), o.path);
  if (o.action == "rename") {
    (void)edit.rename(volume, o.path, o.more[0]);
    count = 1;
  } else if (o.action == "make-folder") {
    (void)edit.make_folder(volume, o.folder, o.path);
  } else {
    for (const auto& one : all) {
      if (o.action == "add") {
        count += host::add_from_disk(edit, volume, o.folder, to_path(one));
      } else {
        edit.remove(volume, one);
        ++count;
      }
    }
  }
  if (o.to.empty()) {
    if (m.data != nullptr) {
      const auto image = edit.image();
      host::save_over(to_path(o.file), *m.data, image);
    } else {
      host::save_over(to_path(o.file), m.sectors, edit.changed_units());
    }
  } else {
    if (m.data != nullptr) {
      const auto image = edit.image();
      host::save_new_file(to_path(o.to), image);
    } else {
      host::save_new_over(to_path(o.to), to_path(o.file), m.sectors, edit.changed_units());
    }
  }
  const auto& written = o.to.empty() ? o.file : o.to;
  const auto free = edit.medium().volumes[volume].files->free_bytes();
  if (o.json) {
    json j = {{"file", written}, {"changed", count}};
    if (free) {
      j["free"] = *free;
    }
    std::printf("%s\n", j.dump(1, ' ', false, json::error_handler_t::replace).c_str());
  } else {
    std::printf("written: %s", written.c_str());
    if (free) {
      std::printf(", %llu bytes free", static_cast<unsigned long long>(*free));
    }
    std::printf("\n");
  }
  return 0;
}

int partition(const media::Medium& m, const Options& o) {
  media::ImageEdit edit(m);
  if (o.action == "add-partition") {
    const auto parts = media::parse_partitions(o.partitions);
    if (parts.size() != 1) {
      throw std::invalid_argument("add-partition needs one --partition value");
    }
    edit.add_partition(parts.front());
  } else {
    if (o.part == 0) {
      throw std::invalid_argument("delete-partition needs --part: which of the partitions, from 1");
    }
    edit.remove_partition(static_cast<std::size_t>(o.part) - 1);
  }
  if (o.to.empty()) {
    if (m.data != nullptr) {
      const auto image = edit.image();
      host::save_over(to_path(o.file), *m.data, image);
    } else {
      host::save_over(to_path(o.file), m.sectors, edit.changed_units());
    }
  } else {
    if (m.data != nullptr) {
      const auto image = edit.image();
      host::save_new_file(to_path(o.to), image);
    } else {
      host::save_new_over(to_path(o.to), to_path(o.file), m.sectors, edit.changed_units());
    }
  }
  const auto& written = o.to.empty() ? o.file : o.to;
  if (o.json) {
    std::printf("%s\n", json({{"file", written}, {"changed", true}}).dump(1).c_str());
  } else {
    std::printf("written: %s\n", written.c_str());
  }
  return 0;
}

int convert(const media::Medium& m, const Options& o) {
  if (o.path.empty()) {
    throw std::invalid_argument("convert needs the new image's name");
  }
  const auto out = to_path(o.path);
  auto wanted = o.format;
  if (wanted.empty()) {
    const auto e = out.extension().u8string();
    for (std::size_t i = 1; i < e.size(); ++i) {
      wanted += static_cast<char>(e[i] >= 'A' && e[i] <= 'Z' ? e[i] + 32 : e[i]);
    }
  }
  const auto* target = media::find_target(wanted);
  if (target == nullptr) {
    throw std::invalid_argument("disks can't be written as '" + wanted + "'; `media formats` lists what they can");
  }
  if (!o.plan && fs::exists(fs::symlink_status(host::long_path(out)))) {
    throw std::runtime_error(o.path + " is there already");
  }
  auto result = media::convert(m, *target);
  const auto losses = result.losses;
  const bool possible = result.possible();
  const bool write = !o.plan && possible && (losses.empty() || o.allow_loss);
  if (write) {
    for (const auto& file : media::output_files(std::move(result), out)) {
      host::save_new_file(file);
    }
  }
  if (o.json) {
    std::printf("%s\n", json({{"format", target->id}, {"written", write}, {"losses", losses}}).dump(1).c_str());
  } else {
    const std::string name(target->name);
    if (losses.empty()) {
      std::printf("%s holds everything on it\n", name.c_str());
    } else {
      std::printf("%s can't hold:\n", name.c_str());
      for (const auto& loss : losses) {
        std::printf("  %s\n", loss.c_str());
      }
    }
    if (write) {
      std::printf("written: %s, %llu bytes\n", o.path.c_str(),
                  static_cast<unsigned long long>(fs::file_size(host::long_path(out))));
    } else if (!o.plan && possible) {
      std::printf("not written; --allow-loss writes it all the same\n");
    }
  }
  return o.plan || write ? 0 : 1;
}

} // namespace

std::vector<std::string> media_args(int argc, char** argv) {
#ifdef _WIN32
  // argv has lost whatever the system's own code page can't hold
  int count = 0;
  if (auto* const wide = CommandLineToArgvW(GetCommandLineW(), &count); wide != nullptr) {
    std::vector<std::string> out;
    for (int i = 2; i < count; ++i) {
      const auto text = fs::path(wide[i]).u8string();
      out.emplace_back(text.begin(), text.end());
    }
    LocalFree(wide);
    return out;
  }
#endif
  return {argv + std::min(argc, 2), argv + argc};
}

int media_command(std::span<const std::string> args) {
  const auto o = parse(args);
  if (o.action == "formats") {
    return formats(o);
  }
  if (o.action == "create") {
    return create(o);
  }
  if (is_edit(o.action)) {
    MediaEditOptions edit;
    edit.file = o.file;
    edit.which = o.more;
    if (!o.path.empty()) {
      edit.which.insert(edit.which.begin(), o.path);
    }
    edit.to = o.to;
    edit.folder = o.folder;
    edit.from_part = o.from_part;
    edit.part = o.part;
    edit.blocks = o.blocks;
    edit.plan = o.plan;
    edit.allow_loss = o.allow_loss;
    edit.json = o.json;
    return o.action == "copy" ? copy_media(edit) : tape_blocks(o.action, edit);
  }
  if (is_look(o.action)) {
    MediaLookOptions look;
    look.file = o.file;
    look.what = o.more;
    if (!o.path.empty()) {
      look.what.insert(look.what.begin(), o.path);
    }
    look.at = o.at;
    look.count = o.count;
    look.to = o.to;
    look.part = o.part;
    look.block = o.blocks;
    look.json = o.json;
    return look_at_media(o.action, look);
  }
  MediaJobOptions job{o.file, o.to, o.format, o.label, o.part, o.allow_loss, o.json};
  if (job.to.empty()) {
    job.to = o.path;
  }
  const bool whole = o.action == "check" || o.action == "extract" || o.action == "convert";
  if (whole && is_folder(o.file)) {
    return folder_job(o.action, job);
  }
  if (o.action == "check") {
    return check_image(job);
  }
  if (o.action == "repair") {
    return repair_image(job);
  }
  if (o.action == "format") {
    return format_partition(job);
  }
  const bool changes = o.action == "add" || o.action == "delete" || o.action == "rename" || o.action == "make-folder";
  const bool partition_change = o.action == "add-partition" || o.action == "delete-partition";
  if (!changes && !partition_change && o.action != "identify" && o.action != "checksums" && o.action != "list" &&
      o.action != "extract" && o.action != "convert") {
    throw std::invalid_argument(
        "media can identify, checksums, list, extract, convert, create, add, delete, rename, make-folder, "
        "copy, blocks, delete-blocks, "
        "move-blocks, fix-blocks, pause-block, name-block, map, bytes, write-bytes, find, "
        "compare, sound, view, check, repair, "
        "format, add-partition and delete-partition, not '" +
        o.action + "'");
  }
  if (o.action == "checksums") {
    return checksums(o);
  }
  const auto m = host::open_image(to_path(o.file));
  if (partition_change) {
    return partition(m, o);
  }
  if (o.action == "convert") {
    return convert(m, o);
  }
  if (changes) {
    return change(m, o);
  }
  return o.action == "identify" ? identify(m, o) : o.action == "list" ? list(m, o) : extract(m, o);
}

} // namespace vitrine::cli
