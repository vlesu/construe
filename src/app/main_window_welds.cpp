// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/core.h"
#include "api_assembly/assembly_state.h"
#include "api_net/server.h"
#include "api_sheet/sheet_metal.h"
#include "app/main_window.h"
#include "app_widgets/busy_indicator_api.h"

#include "app_widgets/messages.h"

namespace construe::app {

namespace {

std::string weldRef(const PickTarget& t, PickTarget::Kind kind) {
    if (t.kind != kind || t.body.empty()) return {};
    const auto slash = t.body.rfind('/');
    if (slash == std::string::npos) return {};
    return t.body.substr(0, slash) + "/" + t.name;
}

}

void MainWindow::cmdWeld() {
    if (mode_ != Mode::Part || !assemblyActive()) return;
    api::Json w = api::Json::object();
    weld_->commandPanel()->left();
    for (const auto& t : view_->selection())
        for (const auto& [key, kind] : {std::pair{"faces", PickTarget::Kind::Face}, std::pair{"edges", PickTarget::Kind::Edge},
                                        std::pair{"points", PickTarget::Kind::Vertex}})
            if (const std::string r = weldRef(t, kind); !r.empty()) {
                if (!w.contains(key)) w[key] = api::Json::array();
                w[key].push_back(r);
                weld_->commandPanel()->rememberTarget(r, t);
            }
    if (w.contains("faces")) w.erase("edges");
    weld_->start(std::nullopt, w);
    setMode(Mode::Weld);
}

void MainWindow::cmdFrameWelds(const std::string& frame) {
    if (mode_ != Mode::Part || !assemblyActive()) return;
    frameWeldNodes_.clear();
    if (const auto v = api_assembly::of(model_->session()).assemblyVirtual())
        if (const auto fe = v->frames.find(frame); fe != v->frames.end() && fe->second.report.contains("nodes")) {
            const auto& nds = fe->second.report["nodes"];
            for (size_t i = 0; i < nds.size(); ++i) {
                const auto& n = nds[i];
                const bool part = n.value("corner", std::string()) == "part" && n.contains("target");
                if (n.contains("members") && n["members"].size() == (part ? 1u : 2u) && n.contains("at") && n["at"].size() == 3)
                    frameWeldNodes_.push_back({i, Point3(n["at"][0].get<double>(), n["at"][1].get<double>(), n["at"][2].get<double>())});
            }
        }
    weld_->commandPanel()->left();
    weld_->startFrame(frame, int(frameWeldNodes_.size()));
    setMode(Mode::Weld);
}

void MainWindow::editWeld(const std::string& id) {
    if (mode_ != Mode::Part) return;
    const auto d = api::core(model_->session()).document().document;
    const int wi = d->active().weldIndex(id);
    if (wi < 0) return;
    weld_->start(id, d->active().welds()[size_t(wi)]);
    setMode(Mode::Weld);
}

CommandPanel::PickOutcome MainWindow::pickedInWeld(const PickTarget& t, const std::optional<QVector3D>& at) {
    if (weld_->frame()) {
        if (t.kind == PickTarget::Kind::SketchEntity && t.body == *weld_->frame() && t.name.size() > 1 && t.name[0] == 'n') {
            weld_->toggleFrameNode(size_t(std::stoul(t.name.substr(1))));
            return CommandPanel::PickOutcome::Taken;
        }
        return CommandPanel::PickOutcome::Refused;
    }
    if (weld_->spot()) {
        if (const std::string v = weldRef(t, PickTarget::Kind::Vertex); !v.empty()) {
            weld_->commandPanel()->rememberTarget(v, t);
            weld_->togglePoint(v);
            return CommandPanel::PickOutcome::Taken;
        }
        const std::string f = weldRef(t, PickTarget::Kind::Face);
        auto* fp = app_assembly::weldFacePoints(weld_);
        if (f.empty() || !at || !fp) return CommandPanel::PickOutcome::Refused;
        const auto uv = api_sheet::of(model_->session()).weldFacePoint(f, {double(at->x()), double(at->y()), double(at->z())});
        if (!uv) {
            feedback_->fail(uv.error());
            return CommandPanel::PickOutcome::Refused;
        }
        weld_->commandPanel()->rememberTarget(f, t);
        fp->addFacePoint(f, (*uv)[0], (*uv)[1]);
        return CommandPanel::PickOutcome::Taken;
    }
    if (const std::string r = weldRef(t, PickTarget::Kind::Face); !r.empty()) {
        weld_->commandPanel()->rememberTarget(r, t);
        weld_->toggleFace(r);
    } else if (const std::string e = weldRef(t, PickTarget::Kind::Edge); !e.empty()) {
        weld_->commandPanel()->rememberTarget(e, t);
        weld_->toggleEdge(e);
    } else {
        return CommandPanel::PickOutcome::Refused;
    }
    return CommandPanel::PickOutcome::Taken;
}

void MainWindow::acceptWeld() {
    if (!weld_->ready()) {
        showToast(weld_->commandPanel()->whyNotAccept(), true);
        return;
    }
    auto& s = model_->session();
    Status r = okStatus();
    api::Json def = weld_->definition();
    if (weld_->frame()) {
        def.erase("faces");
        def.erase("edges");
        if (!weld_->frameNodes().empty()) {
            api::Json ns = api::Json::array();
            for (size_t n : weld_->frameNodes()) ns.push_back(n);
            def["nodes"] = ns;
        }
        if (!frameWeldsPending()) startFrameWelds(*weld_->frame(), def);
        return;
    }
    if (weld_->editing()) {
        for (const char* k : {"process", "leg", "side", "allAround", "openLine", "field", "intermittent", "removeReinforcement", "smooth", "reverse", "faces",
                              "edges", "points", "diameter", "spacing", "group", "facePoints"})
            if (!def.contains(k)) def[k] = nullptr;
        r = api_assembly::of(s).updateWeld(*weld_->editing(), def);
    } else if (auto a = api_sheet::of(s).addWeld(def); !a) {
        r = a.error();
    }
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    setMode(Mode::Part);
}

void MainWindow::startFrameWelds(const std::string& frame, const api::Json& def) {
    auto& s = model_->session();
    if (!frameWeldsMirror_) frameWeldsMirror_ = api::core(s).mirror();
    else api::core(*frameWeldsMirror_).mirrorOf(s);
    const uint64_t revision = api::core(s).revision();
    frameWeldsFound_.reset();
    frameWeldsTask_ = app_widgets::createBusyTask(
        [this, frame, def] {
            auto ids = api_sheet::of(*frameWeldsMirror_).addFrameWelds(frame, def);
            frameWeldsFound_.emplace(ids ? Result<size_t>(ids->size()) : Result<size_t>(ids.error()));
        },
        "frameWelds", api_net::UI_BLOCK_LIMIT_MS, this, [this, frame, def, revision] { finishFrameWelds(frame, def, revision); });
    if (frameWeldsTask_->ended()) finishFrameWelds(frame, def, revision);
}

void MainWindow::finishFrameWelds(const std::string& frame, const api::Json& def, uint64_t revision) {
    if (!frameWeldsFound_) return;
    const auto found = std::move(*frameWeldsFound_);
    frameWeldsFound_.reset();
    if (mode_ != Mode::Weld || !weld_->frame() || *weld_->frame() != frame) return;
    auto& s = model_->session();
    if (api::core(s).revision() != revision) return startFrameWelds(frame, def);
    if (!found) return feedback_->fail(found.error());
    if (*found > 0)
        if (auto r = api_net::adoptMirrorStep(s, *frameWeldsMirror_, "undo.frameWelds"); !r) return feedback_->fail(r.error());
    setMode(Mode::Part);
    if (*found == 0) showToast(text("ui.weld.frameNone"), true);
    else showToast(text("ui.weld.frameDone", {{"count", QString::number(int(*found))}}));
}

void MainWindow::updateWeldLines() {
    const auto d = api::core(model_->session()).document().document;
    if (!d->active().isAssembly() || mode_ == Mode::Sketch) {
        view_->setWelds({}, false);
        return;
    }
    auto lines = weldLines(d->active(), view_->bodies());
    for (const auto& w : faceWeldLines_) lines.push_back(w);
    view_->setWelds(std::move(lines), mode_ == Mode::Part);
}

}
