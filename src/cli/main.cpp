// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// vitrine-cli: the headless runner.

#include "common/hash.h"
#include "common/version.h"
#include "cores/registry.h"
#include "host/runner.h"
#include "host/session.h"
#include "host/state/savestate_file.h"

#include <charconv>
#include <cstdio>
#include <exception>
#include <stdexcept>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

namespace {

using namespace vitrine;

// Exit codes, stable for scripts.
constexpr int kExitOk = 0;
constexpr int kExitCheckFailed = 1;
constexpr int kExitUsage = 2;
constexpr int kExitError = 3;

constexpr const char* kUsage = R"(usage:
  vitrine-cli --version
  vitrine-cli list-cores
  vitrine-cli run --core <id> [options]
  vitrine-cli verify-determinism --core <id> [options]

options:
  --sync key=value        set a sync setting (repeatable)
  --setting key=value     set a cosmetic setting (repeatable; run only)
  --frames N              frames to run (default 600)
  --input-seed S          drive the core with seeded pseudo-random input
                          (run: default none; verify-determinism: default 1)
  --record PATH           run: write a JSON run record
  --state-text PATH       run: write the final state as text
  --save-state PATH       run: write the final state as a savestate file

exit codes: 0 ok, 1 check failed, 2 usage error, 3 runtime error
)";

struct UsageError {
  std::string message;
};

struct Args {
  std::string command;
  std::string core;
  std::vector<std::string> sync;
  std::vector<std::string> settings;
  std::uint64_t frames = 600;
  std::optional<std::uint64_t> input_seed;
  std::string record_path;
  std::string state_text_path;
  std::string save_state_path;
};

std::uint64_t parse_u64(std::string_view option, std::string_view text) {
  std::uint64_t v = 0;
  const auto* end = text.data() + text.size();
  const auto [ptr, ec] = std::from_chars(text.data(), end, v);
  if (ec != std::errc{} || ptr != end) {
    throw UsageError{std::string(option) + " expects a non-negative integer"};
  }
  return v;
}

Args parse_args(int argc, char** argv) {
  Args args;
  if (argc < 2) {
    throw UsageError{"no command given"};
  }
  args.command = argv[1];
  for (int i = 2; i < argc; ++i) {
    const std::string_view opt = argv[i];
    auto value = [&]() -> std::string_view {
      if (i + 1 >= argc) {
        throw UsageError{std::string(opt) + " needs a value"};
      }
      return argv[++i];
    };
    if (opt == "--core") {
      args.core = value();
    } else if (opt == "--sync") {
      args.sync.emplace_back(value());
    } else if (opt == "--setting") {
      args.settings.emplace_back(value());
    } else if (opt == "--frames") {
      args.frames = parse_u64(opt, value());
    } else if (opt == "--input-seed") {
      args.input_seed = parse_u64(opt, value());
    } else if (opt == "--record") {
      args.record_path = value();
    } else if (opt == "--state-text") {
      args.state_text_path = value();
    } else if (opt == "--save-state") {
      args.save_state_path = value();
    } else {
      throw UsageError{"unknown option " + std::string(opt)};
    }
  }
  return args;
}

const emu::CoreFactory& require_core(const Args& args) {
  if (args.core.empty()) {
    throw UsageError{"--core is required (see list-cores)"};
  }
  const auto* factory = cores::find_core(args.core);
  if (factory == nullptr) {
    throw UsageError{"unknown core '" + args.core + "' (see list-cores)"};
  }
  return *factory;
}

emu::SettingsValues make_values(const emu::SettingsSchema& schema, const std::vector<std::string>& assignments) {
  emu::SettingsValues values(schema);
  for (const auto& a : assignments) {
    values.set_assignment(a);
  }
  return values;
}

void write_file(const std::string& path, const std::string& content) {
  std::ofstream out(path, std::ios::binary);
  out << content;
  if (!out) {
    throw std::runtime_error("could not write " + path);
  }
}

std::string describe_field(const emu::SettingField& field) {
  std::string allowed;
  switch (field.type) {
  case emu::SettingType::Bool: allowed = "true|false"; break;
  case emu::SettingType::Int: allowed = std::to_string(field.min) + ".." + std::to_string(field.max); break;
  case emu::SettingType::Enum:
    for (const auto& o : field.options) {
      allowed += allowed.empty() ? o.value : "|" + o.value;
    }
    break;
  case emu::SettingType::String: allowed = "text"; break;
  }
  const std::string def = std::visit(
      [](const auto& v) -> std::string {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, bool>) {
          return v ? "true" : "false";
        } else if constexpr (std::is_same_v<T, std::int64_t>) {
          return std::to_string(v);
        } else {
          return v;
        }
      },
      field.default_value);
  return field.key + "=" + allowed + " (default " + def + ")";
}

void list_schema(const char* option, const emu::SettingsSchema& schema) {
  for (const auto& field : schema.fields()) {
    std::printf("    %s %-40s %s\n", option, describe_field(field).c_str(), field.label.c_str());
  }
}

int cmd_list_cores() {
  for (const auto* f : cores::all_cores()) {
    const auto& info = f->info();
    std::printf("%s  -  %s\n  %s\n", info.id.c_str(), info.system.c_str(), info.description.c_str());
    list_schema("--sync   ", f->sync_schema());
    list_schema("--setting", f->settings_schema());
  }
  return kExitOk;
}

int cmd_run(const Args& args) {
  const auto& factory = require_core(args);
  host::Session session(factory, make_values(factory.sync_schema(), args.sync),
                        make_values(factory.settings_schema(), args.settings));
  host::RunOptions options;
  options.frames = args.frames;
  options.input_seed = args.input_seed;
  options.record_frames = !args.record_path.empty();
  const auto record = host::run(session, options);

  std::printf("core        %s\n", record.core.c_str());
  std::printf("frames      %llu (%llu lag)\n", static_cast<unsigned long long>(record.frames),
              static_cast<unsigned long long>(record.lag_frames));
  std::printf("run digest  %s\n", to_hex(record.run_digest).c_str());
  std::printf("final       video %s  audio %s\n", to_hex(record.final_digest.video).c_str(),
              to_hex(record.final_digest.audio).c_str());
  std::printf("speed       %.0f fps\n",
              record.elapsed_seconds > 0 ? static_cast<double>(record.frames) / record.elapsed_seconds : 0.0);

  if (!args.record_path.empty()) {
    write_file(args.record_path, host::to_json(record));
  }
  if (!args.state_text_path.empty()) {
    write_file(args.state_text_path, session.dump_state_text());
  }
  if (!args.save_state_path.empty()) {
    host::save_state_file(session, args.save_state_path);
  }
  return kExitOk;
}

int cmd_verify_determinism(const Args& args) {
  const auto& factory = require_core(args);
  if (!args.settings.empty()) {
    throw UsageError{"--setting has no effect on determinism; omit it"};
  }
  const auto sync = make_values(factory.sync_schema(), args.sync);
  const auto seed = args.input_seed.value_or(1);
  const auto report = host::verify_determinism(factory, sync, args.frames, seed);
  if (report.passed) {
    std::printf("PASS  %s: %llu frames, input seed %llu\n", factory.info().id.c_str(),
                static_cast<unsigned long long>(args.frames), static_cast<unsigned long long>(seed));
    return kExitOk;
  }
  std::printf("FAIL  %s: %s diverged at frame %llu\n      %s\n", factory.info().id.c_str(), report.check.c_str(),
              static_cast<unsigned long long>(report.frame), report.detail.c_str());
  return kExitCheckFailed;
}

} // namespace

int main(int argc, char** argv) {
  if (argc >= 2 && (std::string_view(argv[1]) == "--version" || std::string_view(argv[1]) == "-v")) {
    std::printf("vitrine-cli %s\n", vitrine::version::kString);
    return kExitOk;
  }
  try {
    const Args args = parse_args(argc, argv);
    if (args.command == "list-cores") {
      return cmd_list_cores();
    }
    if (args.command == "run") {
      return cmd_run(args);
    }
    if (args.command == "verify-determinism") {
      return cmd_verify_determinism(args);
    }
    throw UsageError{"unknown command '" + args.command + "'"};
  } catch (const UsageError& e) {
    std::fprintf(stderr, "vitrine-cli: %s\n\n%s", e.message.c_str(), kUsage);
    return kExitUsage;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "vitrine-cli: error: %s\n", e.what());
    return kExitError;
  }
}
