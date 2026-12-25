// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_analysis/analysis_internal.h"

#include "api/theme_host.h"
#include "kernel/kernel_mass.h"

#include <algorithm>
#include <chrono>
#include <thread>

#include <cmath>
#include <cstdio>
#include <limits>
#include <sstream>

namespace construe::api_analysis::detail {

namespace {

const std::pair<const char*, fea::Quantity> QUANTITIES[] = {
    {"displacement", fea::Quantity::Displacement}, {"displacementX", fea::Quantity::DisplacementX},
    {"displacementY", fea::Quantity::DisplacementY}, {"displacementZ", fea::Quantity::DisplacementZ},
    {"vonMises", fea::Quantity::VonMises},         {"principal1", fea::Quantity::Principal1},
    {"principal2", fea::Quantity::Principal2},     {"principal3", fea::Quantity::Principal3},
    {"stressXX", fea::Quantity::StressXX},         {"stressYY", fea::Quantity::StressYY},
    {"stressZZ", fea::Quantity::StressZZ},         {"stressXY", fea::Quantity::StressXY},
    {"stressYZ", fea::Quantity::StressYZ},         {"stressZX", fea::Quantity::StressZX},
    {"safety", fea::Quantity::Safety}};

Json vec(const Vec3& v) { return Json::array({v.x(), v.y(), v.z()}); }

std::string num(double v) {
    if (!std::isfinite(v)) return v > 0 ? "inf" : "-inf";
    char b[64];
    std::snprintf(b, sizeof b, "%.6g", v);
    return b;
}

Vec3 meanNormal(const fea::Model& m, const std::vector<fea::Where>& where) {
    Vec3 sum = Vec3::Zero();
    for (const auto& w : where) {
        const auto& mesh = m.parts[size_t(w.part)].mesh;
        for (const auto& b : mesh.boundary)
            if (std::find(w.faces.begin(), w.faces.end(), b.face) != w.faces.end()) {
                const Point3 &a = mesh.nodes[size_t(b.nodes[0])], &c = mesh.nodes[size_t(b.nodes[1])], &e = mesh.nodes[size_t(b.nodes[2])];
                sum += (c - a).cross(e - a) / 2;
            }
    }
    return sum;
}

Json extreme(const fea::Extreme& e, const std::vector<std::string>& names) {
    if (e.part < 0) return nullptr;
    return {{"value", e.value}, {"at", vec(e.at)}, {"part", names[size_t(e.part)]}};
}

}

bool quantityOf(const std::string& name, fea::Quantity& q) {
    for (const auto& [n, v] : QUANTITIES)
        if (name == n) {
            q = v;
            return true;
        }
    return false;
}

const char* quantityName(fea::Quantity q) {
    for (const auto& [n, v] : QUANTITIES)
        if (v == q) return n;
    return "";
}

Result<std::vector<femesh::TetMesh>> meshInput(const kernel::Kernel& k, const Input& in, double divide, const Cancel* cancel,
                                               const std::function<void(double)>& progress) {
    std::vector<femesh::TetMesh> out;
    double estimate = 0;
    for (const auto& p : in.parts) estimate += kernel::mass(k).volume(p.shape) * STUDY_TETS_PER_CUBE / std::pow(p.mesh.size / divide, 3);
    if (estimate > STUDY_MAX_ELEMENTS) return Error("FEA_MAX_ELEMENTS").with("elements", estimate);
    for (size_t p = 0; p < in.parts.size(); ++p) {
        femesh::MeshParams mp = in.parts[p].mesh;
        mp.maxElements = int(STUDY_MAX_ELEMENTS);
        mp.size /= divide;
        for (auto& l : mp.local) l.size /= divide;
        auto m = femesh::buildMesh(k, in.parts[p].shape, mp, cancel);
        if (!m) {
            Error e = m.error();
            e.with("part", in.parts[p].name);
            if (e.code == "FEA_UNSUPPORTED_BODY") e.code = "STUDY_UNSUPPORTED_BODY";
            return e;
        }
        out.push_back(std::move(*m));
        if (progress) progress(double(p + 1) / double(in.parts.size()));
    }
    return out;
}

Result<StoredPtr> solveInput(const kernel::Kernel& k, Input in, const Cancel* cancel,
                             const std::function<void(const std::string&, double)>& stage) {
    const auto t0 = std::chrono::steady_clock::now();
    stage("mesh", 0);
    auto meshes = meshInput(k, in, 1, cancel, [&](double x) { stage("mesh", x); });
    if (!meshes) return meshes.error();
    for (size_t p = 0; p < in.parts.size(); ++p) in.model.parts[p].mesh = std::move((*meshes)[p]);
    for (const auto& pn : in.normals) {
        auto& l = in.model.loads[size_t(pn.load)];
        const Vec3 n = meanNormal(in.model, l.where);
        if (!(n.norm() > 0)) return Error("STUDY_BAD_LOAD").with("load", in.loadIds[size_t(pn.load)]);
        l.force = -n.normalized() * pn.magnitude * (pn.reverse ? -1 : 1);
    }
    fea::Options o;
    o.threads = int(std::max(1u, std::thread::hardware_concurrency()));
    o.requiredSafety = in.requiredSafety;
    o.directMaxDof = in.directMaxDof;
    o.maxIterations = in.maxIterations;
    o.progress = [&](fea::Stage s, double x) { stage(s == fea::Stage::Assembly ? "assembly" : s == fea::Stage::Solve ? "solve" : "results", x); };
    auto sol = fea::solve(in.model, o, cancel);
    if (!sol) {
        Error e = sol.error();
        if (auto p = e.numberParam("part"); p && *p >= 0 && size_t(*p) < in.parts.size()) e.with("part", in.parts[size_t(*p)].name);
        return e;
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    auto r = std::make_shared<Stored>();
    r->key = in.key;
    for (const auto& p : in.parts) r->partNames.push_back(p.name);
    r->answer = answerOf(in, in.model, *sol, seconds);
    r->model = std::move(in.model);
    r->solution = std::move(*sol);
    return StoredPtr(r);
}

Json answerOf(const Input& in, const fea::Model& m, const fea::Solution& s, double seconds) {
    std::vector<std::string> names;
    for (const auto& p : in.parts) names.push_back(p.name);
    Json summary = {{"maxVonMises", extreme(s.maxVonMises, names)},
                    {"maxDisplacement", extreme(s.maxDisplacement, names)},
                    {"minSafety", extreme(s.minSafety, names)},
                    {"loadSum", vec(s.loadSum)},
                    {"reactionSum", vec(s.reactionSum)},
                    {"mass", s.mass},
                    {"nodes", s.nodes},
                    {"elements", s.elements},
                    {"dof", s.dof},
                    {"seconds", seconds},
                    {"solver", s.direct ? "direct" : "pcg"},
                    {"iterations", s.iterations},
                    {"requiredSafety", in.requiredSafety}};
    Json reactions = Json::array();
    for (size_t i = 0; i < s.reactions.size(); ++i)
        reactions.push_back({{"id", in.fixtureIds[i]}, {"kind", in.fixtureKinds[i]}, {"force", vec(s.reactions[i].force)},
                             {"moment", vec(s.reactions[i].moment)}, {"at", vec(s.reactions[i].at)}});
    Json warnings = Json::array();
    auto addWarning = [&](const fea::Warning& w) {
        Json j = {{"code", w.code}, {"value", w.value}};
        if (w.part >= 0 && size_t(w.part) < names.size()) j["part"] = names[size_t(w.part)];
        if (w.code == "STUDY_APPROXIMATE_MATERIAL") j["analog"] = in.parts[size_t(w.part)].analog;
        warnings.push_back(j);
    };
    for (const auto& w : in.warnings) addWarning(w);
    for (const auto& w : s.warnings) addWarning(w);
    Json report = Json::array();
    auto row = [&](const std::string& section, const std::string& name, const std::string& value) { report.push_back(Json::array({section, name, value})); };
    row("Исследование", in.studyName, "линейная статика");
    for (size_t p = 0; p < in.parts.size(); ++p) {
        const auto& mt = in.parts[p].material;
        std::string v = "E " + num(mt.youngModulus) + " МПа, ν " + num(mt.poisson) + ", ρ " + num(mt.density) + " кг/м³, σт " +
                        (mt.yieldStrength > 0 ? num(mt.yieldStrength) + " МПа" : std::string("нет"));
        if (in.parts[p].approximate) v += "; прочность приближённая, по аналогии с " + in.parts[p].analog;
        row("Детали и материалы", in.parts[p].name, v);
    }
    for (size_t i = 0; i < in.fixtureIds.size(); ++i) row("Закрепления", in.fixtureIds[i], in.fixtureKinds[i]);
    for (size_t i = 0; i < in.loadIds.size(); ++i) row("Нагрузки", in.loadIds[i], in.loadKinds[i]);
    for (const auto& c : in.contacts)
        if (!c.excluded) row("Контакты", c.a + " — " + c.b, num(c.area) + " мм²");
    row("Сетка", "узлы", std::to_string(s.nodes));
    row("Сетка", "элементы", std::to_string(s.elements));
    row("Сетка", "размер", num(in.size) + " мм");
    if (s.maxVonMises.part >= 0) row("Сводка", "наибольшее напряжение по Мизесу", num(s.maxVonMises.value) + " МПа, " + names[size_t(s.maxVonMises.part)]);
    if (s.maxDisplacement.part >= 0) row("Сводка", "наибольшее перемещение", num(s.maxDisplacement.value) + " мм, " + names[size_t(s.maxDisplacement.part)]);
    if (s.minSafety.part >= 0) row("Сводка", "наименьший запас", num(s.minSafety.value) + ", " + names[size_t(s.minSafety.part)]);
    row("Сводка", "сумма нагрузок", num(s.loadSum.norm()) + " Н");
    row("Сводка", "сумма реакций", num(s.reactionSum.norm()) + " Н");
    row("Сводка", "масса", num(s.mass) + " кг");
    row("Сводка", "время расчёта", num(seconds) + " с");
    for (size_t i = 0; i < s.reactions.size(); ++i)
        row("Реакции", in.fixtureIds[i], "F " + num(s.reactions[i].force.norm()) + " Н, M " + num(s.reactions[i].moment.norm() / 1000) + " Н·м");
    for (const auto& w : warnings) row("Замечания", w.value("part", std::string()), w["code"]);
    row("Расчёт", "", "Расчёт справочный: линейная упругая модель, проверьте результат");
    (void)m;
    return {{"summary", summary}, {"reactions", reactions}, {"warnings", warnings}, {"report", report}};
}

std::string reportCsv(const Json& answer) {
    auto cell = [](const std::string& v) {
        if (v.find_first_of(",\"\n") == std::string::npos) return v;
        std::string o = "\"";
        for (char c : v) o += c == '"' ? std::string("\"\"") : std::string(1, c);
        return o + "\"";
    };
    std::string out;
    for (const auto& r : answer["report"]) out += cell(r[0]) + "," + cell(r[1]) + "," + cell(r[2]) + "\n";
    if (answer.contains("convergence"))
        for (const auto& c : answer["convergence"]["rows"])
            out += "Сходимость," + num(c["size"].get<double>()) + "," + cell(std::to_string(c["nodes"].get<int>()) + " узлов; " +
                                                                           num(c["maxVonMises"].get<double>()) + " МПа; " +
                                                                           num(c["maxDisplacement"].get<double>()) + " мм") + "\n";
    return out;
}

std::string nodesCsv(const Stored& r) {
    std::ostringstream o;
    o << "part,x,y,z,ux,uy,uz,u,vonMises,s1,s2,s3,sxx,syy,szz,sxy,syz,szx,safety\n";
    for (size_t p = 0; p < r.model.parts.size(); ++p) {
        const auto& mesh = r.model.parts[p].mesh;
        std::string name = r.partNames[p];
        if (name.find_first_of(",\"") != std::string::npos) {
            std::string q = "\"";
            for (char c : name) q += c == '"' ? std::string("\"\"") : std::string(1, c);
            name = q + "\"";
        }
        for (size_t i = 0; i < mesh.nodes.size(); ++i) {
            const auto& u = r.solution.parts[p].displacement[i];
            o << name << "," << num(mesh.nodes[i].x()) << "," << num(mesh.nodes[i].y()) << "," << num(mesh.nodes[i].z()) << "," << num(u.x())
              << "," << num(u.y()) << "," << num(u.z());
            for (auto q : {fea::Quantity::Displacement, fea::Quantity::VonMises, fea::Quantity::Principal1, fea::Quantity::Principal2,
                           fea::Quantity::Principal3, fea::Quantity::StressXX, fea::Quantity::StressYY, fea::Quantity::StressZZ,
                           fea::Quantity::StressXY, fea::Quantity::StressYZ, fea::Quantity::StressZX, fea::Quantity::Safety})
                o << "," << num(fea::nodeValue(r.model, r.solution, int(p), int(i), q));
            o << "\n";
        }
    }
    return o.str();
}

void writeStored(api::CacheBytesOut& o, const Stored& r) {
    o.u64(r.key);
    o.str(r.answer.dump());
    o.u32(uint32_t(r.model.parts.size()));
    for (size_t p = 0; p < r.model.parts.size(); ++p) {
        const auto& part = r.model.parts[p];
        const auto& m = part.mesh;
        o.str(r.partNames[p]);
        o.f64(part.material.youngModulus), o.f64(part.material.poisson), o.f64(part.material.density), o.f64(part.material.yieldStrength);
        o.u32(uint32_t(m.nodes.size()));
        for (const auto& x : m.nodes) o.f64(x.x()), o.f64(x.y()), o.f64(x.z());
        o.u32(uint32_t(m.tets.size()));
        for (size_t t = 0; t < m.tets.size(); ++t) {
            for (int v : m.tets[t]) o.u32(uint32_t(v));
            o.u32(uint32_t(t < m.region.size() ? m.region[t] : 0));
        }
        o.u32(uint32_t(m.boundary.size()));
        for (const auto& b : m.boundary) {
            for (int v : b.nodes) o.u32(uint32_t(v));
            o.u32(uint32_t(b.face));
        }
        const auto& s = r.solution.parts[p];
        for (const auto& u : s.displacement) o.f64(u.x()), o.f64(u.y()), o.f64(u.z());
        for (const auto& st : s.stress)
            for (double v : st) o.f64(v);
    }
}

StoredPtr readStored(api::CacheBytesIn& in) {
    auto r = std::make_shared<Stored>();
    r->key = in.u64();
    const std::string answer = in.str();
    try {
        r->answer = Json::parse(answer);
    } catch (...) {
        return nullptr;
    }
    const uint32_t np = in.u32();
    for (uint32_t p = 0; p < np && !in.failed(); ++p) {
        fea::Part part;
        r->partNames.push_back(in.str());
        part.material.youngModulus = in.f64(), part.material.poisson = in.f64(), part.material.density = in.f64(), part.material.yieldStrength = in.f64();
        auto& m = part.mesh;
        const uint32_t nn = in.u32();
        for (uint32_t i = 0; i < nn && !in.failed(); ++i) {
            const double x = in.f64(), y = in.f64(), z = in.f64();
            m.nodes.emplace_back(x, y, z);
        }
        const uint32_t nt = in.u32();
        for (uint32_t t = 0; t < nt && !in.failed(); ++t) {
            std::array<int, 10> v{};
            for (int& x : v) x = int(in.u32());
            m.tets.push_back(v);
            m.region.push_back(int(in.u32()));
        }
        const uint32_t nb = in.u32();
        for (uint32_t t = 0; t < nb && !in.failed(); ++t) {
            femesh::BoundaryTriangle b;
            for (int& x : b.nodes) x = int(in.u32());
            b.face = int(in.u32());
            m.boundary.push_back(b);
        }
        fea::PartResult s;
        for (uint32_t i = 0; i < nn && !in.failed(); ++i) {
            const double x = in.f64(), y = in.f64(), z = in.f64();
            s.displacement.emplace_back(x, y, z);
        }
        for (uint32_t i = 0; i < nn && !in.failed(); ++i) {
            std::array<double, 6> st{};
            for (double& v : st) v = in.f64();
            s.stress.push_back(st);
        }
        for (const auto& t : m.tets)
            for (int v : t)
                if (v < 0 || uint32_t(v) >= nn) return nullptr;
        r->model.parts.push_back(std::move(part));
        r->solution.parts.push_back(std::move(s));
    }
    if (in.failed()) return nullptr;
    return r;
}

}
