// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "automation/remote/dispatch.h"

#include "common/hash.h"
#include "host/runner.h"

#include <nlohmann/json.hpp>

#include <cstring>

namespace vitrine::automation {

namespace {

using json = nlohmann::json;

json digest_json(const host::FrameDigest& d) {
  return {{"video", to_hex(d.video)}, {"audio", to_hex(d.audio)}, {"lagged", d.lagged}};
}

json info_json(const FrameInfo& i) {
  return {{"frame", i.frame}, {"lag_count", i.lag_count}, {"lagged", i.lagged}, {"cycles", i.cycles}};
}

std::vector<std::uint8_t> to_u8(std::span<const std::byte> b) {
  std::vector<std::uint8_t> out(b.size());
  std::memcpy(out.data(), b.data(), b.size());
  return out;
}

const std::vector<std::uint8_t>& attachment(const RemoteMessage& request, std::size_t i) {
  if (i >= request.attachments.size()) {
    throw ApiError("this method needs a binary attachment");
  }
  return request.attachments[i];
}

} // namespace

RemoteMessage dispatch(const RemoteMessage& request, Api& api, const RemoteHost& host) {
  json id = nullptr;
  RemoteMessage response;
  try {
    const json req = json::parse(request.json);
    id = req.value("id", json(nullptr));
    const std::string method = req.value("method", "");
    const json params = req.value("params", json::object());
    json result = json::object();

    if (method == "emu.info") {
      result = info_json(api.info());
      result["core"] = api.core_id();
    } else if (method == "emu.frame_advance") {
      const auto n = params.value("n", std::uint64_t{1});
      const auto d = host.run_frames(n);
      result = info_json(api.info());
      result["digest"] = digest_json(d);
    } else if (method == "emu.run_to_frame") {
      const auto target = params.at("frame").get<std::uint64_t>();
      const auto now = api.info().frame;
      if (target < now) {
        throw ApiError("frame " + std::to_string(target) + " is in the past (now " + std::to_string(now) + ")");
      }
      const auto d = host.run_frames(target - now);
      result = info_json(api.info());
      result["digest"] = digest_json(d);
    } else if (method == "emu.digest") {
      result = digest_json(api.digest());
    } else if (method == "emu.registers") {
      for (const auto& [k, v] : api.registers()) {
        result[k] = v;
      }
    } else if (method == "emu.set_register") {
      api.set_register(params.at("name").get<std::string>(), params.at("value").get<std::uint64_t>());
    } else if (method == "emu.verify_determinism") {
      auto& s = api.session();
      const auto report = host::verify_determinism(s.factory(), s.sync_settings(), params.value("frames", std::uint64_t{600}),
                                                   params.value("seed", std::uint64_t{1}));
      result = {{"passed", report.passed}, {"check", report.check}, {"frame", report.frame}, {"detail", report.detail}};
    } else if (method == "joypad.definition") {
      result = {{"buttons", api.button_names()}, {"axes", api.axis_names()}};
    } else if (method == "joypad.set") {
      // Named locals: iterating items() of a temporary would dangle (pre-C++23 range-for).
      const json buttons = params.value("buttons", json::object());
      const json axes = params.value("axes", json::object());
      for (const auto& [name, down] : buttons.items()) {
        api.set_button(name, down.get<bool>());
      }
      for (const auto& [name, value] : axes.items()) {
        api.set_axis(name, value.get<std::int32_t>());
      }
    } else if (method == "memory.domains") {
      result = json::array();
      for (const auto& d : api.memory_domains()) {
        result.push_back({{"name", d}, {"size", api.domain_size(d)}});
      }
    } else if (method == "memory.read") {
      response.attachments.push_back(api.read(params.value("domain", ""), params.at("address").get<std::uint64_t>(),
                                              params.at("length").get<std::uint64_t>()));
    } else if (method == "memory.write") {
      const auto& bytes = attachment(request, 0);
      api.write(params.value("domain", ""), params.at("address").get<std::uint64_t>(), bytes);
    } else if (method == "memory.hash") {
      result = {{"hash", to_hex(api.hash(params.value("domain", ""), params.at("address").get<std::uint64_t>(),
                                         params.at("length").get<std::uint64_t>()))}};
    } else if (method == "video.frame") {
      int w = 0;
      int h = 0;
      const auto pixels = api.framebuffer(w, h);
      result = {{"width", w}, {"height", h}, {"format", "ARGB8888 little-endian words"}};
      std::vector<std::uint8_t> bytes(pixels.size() * 4);
      std::memcpy(bytes.data(), pixels.data(), bytes.size());
      response.attachments.push_back(std::move(bytes));
    } else if (method == "video.png") {
      response.attachments.push_back(to_u8(api.screenshot_png()));
    } else if (method == "video.save_png") {
      api.screenshot(params.at("path").get<std::string>());
    } else if (method == "state.save") {
      response.attachments.push_back(to_u8(api.save_state()));
    } else if (method == "state.load") {
      const auto& bytes = attachment(request, 0);
      api.load_state(std::as_bytes(std::span(bytes)));
    } else if (method == "state.save_file") {
      api.save_state_file(params.at("path").get<std::string>());
    } else if (method == "state.load_file") {
      api.load_state_file(params.at("path").get<std::string>());
    } else if (method == "media.insert") {
      api.insert_media(params.at("slot").get<std::size_t>(), params.at("path").get<std::string>());
    } else if (method == "media.eject") {
      api.eject_media(params.at("slot").get<std::size_t>());
    } else if (method == "media.add") {
      api.add_media(params.at("slot").get<std::size_t>(), params.at("path").get<std::string>());
    } else if (method == "media.select") {
      const auto& index = params.at("index");
      api.select_media(params.at("slot").get<std::size_t>(),
                       index.is_null() ? std::nullopt : std::optional<std::size_t>(index.get<std::size_t>()));
    } else if (method == "media.protect") {
      api.protect_media(params.at("slot").get<std::size_t>(), params.at("on").get<bool>());
    } else if (method == "media.remove") {
      api.remove_media(params.at("slot").get<std::size_t>(), params.at("index").get<std::size_t>());
    } else if (method == "media.queue") {
      const auto slot = params.at("slot").get<std::size_t>();
      const auto current = api.media_current(slot);
      result = {{"queue", api.media_queue(slot)}, {"current", current ? json(*current) : json(nullptr)}};
    } else if (method == "tape.blocks") {
      json blocks = json::array();
      for (const auto& b : api.tape_blocks()) {
        json fields = json::object();
        for (const auto& [k, v] : b.fields) {
          fields[k] = v;
        }
        blocks.push_back({{"title", b.title},
                          {"type", b.type},
                          {"program", b.program},
                          {"program_name", b.program_name},
                          {"starts_program", b.starts_program},
                          {"start_seconds", b.start_seconds},
                          {"length_seconds", b.length_seconds},
                          {"checksum_ok", b.checksum_ok ? json(*b.checksum_ok) : json(nullptr)},
                          {"screen", b.screen},
                          {"fields", fields}});
      }
      result = {{"blocks", blocks},
                {"position", api.tape_position()},
                {"playing", api.tape_playing()},
                {"loader", api.tape_loader()}};
    } else if (method == "tape.seek") {
      api.tape_seek(params.at("block").get<std::size_t>());
    } else if (method == "client.exit") {
      host.exit(params.value("code", 0));
    } else {
      throw ApiError("unknown method '" + method + "'");
    }
    json out = {{"id", id}, {"result", result}};
    out["attachments"] = response.attachments.size();
    response.json = out.dump();
  } catch (const std::exception& e) {
    response.attachments.clear();
    response.json = json{{"id", id}, {"error", e.what()}, {"attachments", 0}}.dump();
  }
  return response;
}

} // namespace vitrine::automation
