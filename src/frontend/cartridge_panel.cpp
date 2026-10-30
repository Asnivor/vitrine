// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "frontend/cartridge_panel.h"

#include <RmlUi/Core.h>

#include <stdexcept>

namespace vitrine::frontend {

namespace {

struct ValueView {
  Rml::String label, value;
};

struct LineView {
  Rml::String name, title;
  bool on = false;
};

} // namespace

struct CartridgePanel::Impl {
  Rml::ElementDocument* document = nullptr;
  Rml::DataModelHandle model;
  Callbacks callbacks;

  bool has_cart = false;
  Rml::String placement = "floating";
  Rml::String offset = "0px";
  Rml::String name, type, rom, ram;
  bool freezer = false;
  Rml::Vector<ValueView> values;
  Rml::Vector<LineView> lines;

  std::optional<emu::CartridgeInfo::Report> report;
  emu::CartridgeInfo::Live live;
};

CartridgePanel::CartridgePanel(Rml::Context* context, const std::filesystem::path& ui_dir, Callbacks callbacks)
    : impl_(std::make_unique<Impl>()) {
  auto& s = *impl_;
  s.callbacks = std::move(callbacks);
  Rml::DataModelConstructor ctor = context->CreateDataModel("cart");
  if (!ctor) {
    throw std::runtime_error("could not create the cartridge data model");
  }
  if (auto v = ctor.RegisterStruct<ValueView>()) {
    v.RegisterMember("label", &ValueView::label);
    v.RegisterMember("value", &ValueView::value);
  }
  ctor.RegisterArray<Rml::Vector<ValueView>>();
  if (auto l = ctor.RegisterStruct<LineView>()) {
    l.RegisterMember("name", &LineView::name);
    l.RegisterMember("title", &LineView::title);
    l.RegisterMember("on", &LineView::on);
  }
  ctor.RegisterArray<Rml::Vector<LineView>>();
  ctor.Bind("has_cart", &s.has_cart);
  ctor.Bind("placement", &s.placement);
  ctor.Bind("offset", &s.offset);
  ctor.Bind("name", &s.name);
  ctor.Bind("type", &s.type);
  ctor.Bind("rom", &s.rom);
  ctor.Bind("ram", &s.ram);
  ctor.Bind("freezer", &s.freezer);
  ctor.Bind("values", &s.values);
  ctor.Bind("lines", &s.lines);
  using Args = const Rml::VariantList&;
  const auto bind = [&](const char* event, std::function<void()> Callbacks::* member) {
    ctor.BindEventCallback(event, [&s, member](Rml::DataModelHandle, Rml::Event&, Args) {
      if (s.callbacks.*member) {
        (s.callbacks.*member)();
      }
    });
  };
  bind("close", &Callbacks::close);
  bind("reset", &Callbacks::reset);
  bind("freeze", &Callbacks::freeze);
  s.model = ctor.GetModelHandle();
  const auto path = (ui_dir / "cartridge.rml").string();
  s.document = context->LoadDocument(path);
  if (s.document == nullptr) {
    throw std::runtime_error("could not load UI document " + path);
  }
}

CartridgePanel::~CartridgePanel() = default;

void CartridgePanel::set_cartridge(const std::optional<emu::CartridgeInfo::Report>& report) {
  auto& s = *impl_;
  const bool same = report.has_value() == s.report.has_value() &&
                    (!report || (report->name == s.report->name && report->type == s.report->type &&
                                 report->rom == s.report->rom && report->ram == s.report->ram));
  if (same) {
    return;
  }
  s.report = report;
  s.has_cart = report.has_value();
  if (report) {
    s.name = report->name;
    s.type = report->type;
    s.rom = report->rom;
    s.ram = report->ram;
    s.freezer = report->freezer;
  }
  s.model.DirtyAllVariables();
}

void CartridgePanel::set_live(const emu::CartridgeInfo::Live& live) {
  auto& s = *impl_;
  if (live.values != s.live.values) {
    s.values.clear();
    for (const auto& v : live.values) {
      s.values.push_back({v.label, v.value});
    }
    s.model.DirtyVariable("values");
  }
  if (live.lines != s.live.lines) {
    s.lines.clear();
    for (const auto& l : live.lines) {
      s.lines.push_back({l.name, l.title, l.on});
    }
    s.model.DirtyVariable("lines");
  }
  s.live = live;
}

void CartridgePanel::show(Placement placement, float offset_px) {
  auto& s = *impl_;
  if (const auto o = Rml::CreateString("%.1fpx", offset_px); o != s.offset) {
    s.offset = o;
    s.model.DirtyVariable("offset");
  }
  const Rml::String p = placement == Placement::Left ? "left" : placement == Placement::Right ? "right" : "floating";
  if (p != s.placement) {
    s.placement = p;
    s.model.DirtyVariable("placement");
  }
  if (!s.document->IsVisible()) {
    s.document->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
  }
}

void CartridgePanel::hide() { impl_->document->Hide(); }

bool CartridgePanel::visible() const { return impl_->document->IsVisible(); }

Rml::Element* CartridgePanel::window() const { return impl_->document->GetElementById("cart-window"); }

void CartridgePanel::raise() { impl_->document->PullToFront(); }

} // namespace vitrine::frontend
