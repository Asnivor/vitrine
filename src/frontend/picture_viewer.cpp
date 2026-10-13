// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/picture_viewer.h"

#include <RmlUi/Core.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace vitrine::frontend {

// ---- PictureViewer ----

namespace {

Rml::String image_path(const std::filesystem::path& path) {
  const auto u = path.generic_u8string();
  Rml::String s(u.begin(), u.end());
  return s.starts_with('/') ? "/" + s : s;
}

Rml::String px(float v) { return Rml::CreateString("%.1fpx", v); }

} // namespace

struct PictureViewer::Impl {
  Rml::Context* context = nullptr;
  SDL_Window* window = nullptr;
  Rml::ElementDocument* document = nullptr;
  Rml::DataModelHandle model;
  std::function<void()> closed;

  std::vector<Picture> pictures;
  std::size_t index = 0;
  ViewerFrame frame;
  bool dragging = false;
  bool dragged = false;
  float last_x = 0, last_y = 0;

  // the model
  Rml::String src, left, top, width, height, caption, position;
  bool many = false;

  [[nodiscard]] float density() const { return SDL_GetWindowPixelDensity(window); }
  [[nodiscard]] std::pair<float, float> window_size() const {
    int w = 0;
    int h = 0;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    return {static_cast<float>(w), static_cast<float>(h)};
  }

  void show_picture(std::size_t i) {
    index = i;
    const auto& p = pictures[index];
    const auto [w, h] = window_size();
    frame.fit(w, h, static_cast<float>(p.width > 0 ? p.width : 1000), static_cast<float>(p.height > 0 ? p.height : 1000));
    src = image_path(p.file);
    caption = p.caption;
    position = std::to_string(index + 1) + " / " + std::to_string(pictures.size());
    many = pictures.size() > 1;
    update();
  }
  void step(int by) {
    if (pictures.size() > 1) {
      const auto n = static_cast<int>(pictures.size());
      show_picture(static_cast<std::size_t>(((static_cast<int>(index) + by) % n + n) % n));
    }
  }
  void update() {
    left = px(frame.left());
    top = px(frame.top());
    width = px(frame.width());
    height = px(frame.height());
    model.DirtyAllVariables();
  }
  // the pointer is on one of the viewer's buttons (RmlUi handles those clicks)
  [[nodiscard]] bool over_control() const {
    for (const auto* e = context->GetHoverElement(); e != nullptr; e = e->GetParentNode()) {
      if (e->IsClassSet("viewer-control")) {
        return true;
      }
    }
    return false;
  }
};

PictureViewer::PictureViewer(Rml::Context* context, SDL_Window* window, const std::filesystem::path& ui_dir,
                             std::function<void()> closed)
    : impl_(std::make_unique<Impl>()) {
  auto& s = *impl_;
  s.context = context;
  s.window = window;
  s.closed = std::move(closed);
  Rml::DataModelConstructor ctor = context->CreateDataModel("viewer");
  if (!ctor) {
    throw std::runtime_error("could not create the viewer data model");
  }
  ctor.Bind("src", &s.src);
  ctor.Bind("left", &s.left);
  ctor.Bind("top", &s.top);
  ctor.Bind("width", &s.width);
  ctor.Bind("height", &s.height);
  ctor.Bind("caption", &s.caption);
  ctor.Bind("position", &s.position);
  ctor.Bind("many", &s.many);
  using Args = const Rml::VariantList&;
  ctor.BindEventCallback("prev", [&s](Rml::DataModelHandle, Rml::Event&, Args) { s.step(-1); });
  ctor.BindEventCallback("next", [&s](Rml::DataModelHandle, Rml::Event&, Args) { s.step(1); });
  ctor.BindEventCallback("close", [this](Rml::DataModelHandle, Rml::Event&, Args) { close(); });
  s.model = ctor.GetModelHandle();
  const auto path = (ui_dir / "viewer.rml").string();
  s.document = context->LoadDocument(path);
  if (s.document == nullptr) {
    throw std::runtime_error("could not load UI document " + path);
  }
}

PictureViewer::~PictureViewer() = default;

void PictureViewer::open(std::vector<Picture> pictures, std::size_t first) {
  auto& s = *impl_;
  if (pictures.empty()) {
    return;
  }
  s.pictures = std::move(pictures);
  s.dragging = false;
  s.show_picture(std::min(first, s.pictures.size() - 1));
  s.document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
  s.document->PullToFront();
}

void PictureViewer::close() {
  auto& s = *impl_;
  if (!s.document->IsVisible()) {
    return;
  }
  s.document->Hide();
  s.dragging = false;
  if (s.closed) {
    s.closed();
  }
}

bool PictureViewer::is_open() const { return impl_->document->IsVisible(); }

void PictureViewer::raise() { impl_->document->PullToFront(); }

bool PictureViewer::handle_event(const SDL_Event& event) {
  auto& s = *impl_;
  if (!is_open()) {
    return false;
  }
  const float d = s.density();
  switch (event.type) {
  case SDL_EVENT_KEY_DOWN:
    switch (event.key.key) {
    case SDLK_ESCAPE: close(); break;
    case SDLK_LEFT: s.step(-1); break;
    case SDLK_RIGHT:
    case SDLK_SPACE: s.step(1); break;
    case SDLK_EQUALS:
    case SDLK_KP_PLUS: {
      const auto [w, h] = s.window_size();
      s.frame.zoom_at(1.25f, w / 2, h / 2);
      s.update();
      break;
    }
    case SDLK_MINUS:
    case SDLK_KP_MINUS: {
      const auto [w, h] = s.window_size();
      s.frame.zoom_at(0.8f, w / 2, h / 2);
      s.update();
      break;
    }
    case SDLK_0: s.show_picture(s.index); break;
    default: break;
    }
    return true;  // the keyboard is the viewer's while it is open
  case SDL_EVENT_KEY_UP:
  case SDL_EVENT_TEXT_INPUT: return true;
  case SDL_EVENT_MOUSE_WHEEL: {
    const float x = event.wheel.mouse_x * d;
    const float y = event.wheel.mouse_y * d;
    s.frame.zoom_at(std::pow(1.15f, event.wheel.y), x, y);
    s.update();
    return true;
  }
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
    if (event.button.button == SDL_BUTTON_RIGHT) {
      close();
      return true;
    }
    if (event.button.button == SDL_BUTTON_LEFT && !s.over_control()) {
      const float x = event.button.x * d;
      const float y = event.button.y * d;
      if (event.button.clicks == 2 && s.frame.contains(x, y)) {
        s.frame.toggle_actual_size(x, y);
        s.update();
        return true;
      }
      s.dragging = true;
      s.dragged = false;
      s.last_x = x;
      s.last_y = y;
      return true;
    }
    return false;  // a button: RmlUi's
  case SDL_EVENT_MOUSE_MOTION:
    if (s.dragging) {
      const float x = event.motion.x * d;
      const float y = event.motion.y * d;
      if (std::abs(x - s.last_x) + std::abs(y - s.last_y) > 0) {
        s.frame.pan(x - s.last_x, y - s.last_y);
        s.dragged = true;
        s.last_x = x;
        s.last_y = y;
        s.update();
      }
    }
    return false;  // RmlUi still tracks the hover
  case SDL_EVENT_MOUSE_BUTTON_UP:
    if (event.button.button == SDL_BUTTON_LEFT && s.dragging) {
      s.dragging = false;
      const float x = event.button.x * d;
      const float y = event.button.y * d;
      if (!s.dragged && !s.frame.contains(x, y)) {
        close();  // a click beside the picture
      }
      return true;
    }
    return false;
  case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: {
    const auto [w, h] = s.window_size();
    s.frame.resize(w, h);
    s.update();
    return false;
  }
  default: return false;
  }
}

} // namespace vitrine::frontend
