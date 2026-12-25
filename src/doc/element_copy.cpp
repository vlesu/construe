// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "doc/element_copy.h"
#include "doc/document.h"

#include "doc/traverse.h"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <set>
#include <string>
#include <vector>

namespace construe::doc {

namespace {

const std::set<std::string>& skipKeys() {
    static const std::set<std::string> k{"name", "text", "designation", "field", "fit", "prefix", "suffix", "title", "standard", "comment",
                                         "note", "process", "quantity", "zone", "row", "active", "type", "kind", "brep", "library", "package",
                                         "fingerprint", "font", "color", "key", "method", "role", "output", "size", "accuracy", "titleBlock",
                                         "material", "file"};
    return k;
}

const std::set<std::string>& exprKeys() {
    static const std::set<std::string> k{"angle", "angle1", "angle2", "count", "d1", "d2", "depth", "diameter", "distance", "end", "expr", "gap",
                                         "kFactor", "leg", "length", "module", "offset", "phase", "pitch", "radius", "shift", "spacing", "start",
                                         "step1", "step2", "teeth", "thickness", "value", "values", "width", "slot", "bridge", "height", "bottomRadius", "edgeRadius", "innerRadius",
                                         "minAngle", "sx", "sy", "sz", "margin", "sizeX", "sizeY", "sizeZ", "countX", "countY", "stepX", "stepY", "ejectStroke",
                                         "D", "wallAngle", "b", "h", "l", "d", "cone", "tilt"};
    return k;
}

bool skipKey(const std::string& key) { return skipKeys().count(key) > 0; }

std::optional<IdKind> idKind(const std::string& w) {
    static const std::vector<std::pair<std::string, IdKind>> prefixes{
        {"el", IdKind::Element}, {"dim", IdKind::Dimension}, {"dv", IdKind::View}, {"sh", IdKind::Sheet}, {"f", IdKind::Feature},
        {"e", IdKind::Entity},   {"c", IdKind::Constraint},  {"v", IdKind::Variable}, {"i", IdKind::Instance}, {"m", IdKind::Mate},
        {"w", IdKind::Weld},     {"a", IdKind::Annotation},  {"g", IdKind::Group},  {"t", IdKind::Table},
        {"ip", IdKind::Pattern}, {"tx", IdKind::Text},       {"mk", IdKind::Mark},  {"cs", IdKind::Construction},
        {"eg", IdKind::ElementGroup}, {"st", IdKind::Study}, {"ms", IdKind::Motion}};
    for (const auto& [p, k] : prefixes) {
        if (w.size() <= p.size() || w.compare(0, p.size(), p) != 0) continue;
        const std::string n = w.substr(p.size());
        if (n.size() > 18 || n[0] == '0' || !std::all_of(n.begin(), n.end(), [](char c) { return c >= '0' && c <= '9'; })) continue;
        return k;
    }
    return std::nullopt;
}

bool isInstanceId(const std::string& w) { return idKind(w) == IdKind::Instance; }
bool isPatternId(const std::string& w) { return idKind(w) == IdKind::Pattern; }

const Element* findElement(const Document& d, const std::string& id) {
    const int i = d.elementIndex(id);
    return i < 0 ? nullptr : &d.elements()[size_t(i)];
}

std::string canonUntil(const std::string& s, size_t& i, const std::string& stops) {
    std::string out;
    const auto identChar = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; };
    const auto endsWord = [&](const std::string& w) {
        return out.size() >= w.size() && out.compare(out.size() - w.size(), w.size(), w) == 0 &&
               (out.size() == w.size() || !identChar(out[out.size() - w.size() - 1]));
    };
    while (i < s.size() && stops.find(s[i]) == std::string::npos) {
        const char c = s[i];
        if (c != '(' && c != '{' && c != '[') {
            out += c, ++i;
            continue;
        }
        const char close = c == '(' ? ')' : c == '{' ? '}' : ']';
        char sep = 0;
        if (c == '{' && (endsWord("E") || endsWord("V"))) sep = '|';
        else if (c == '{' && !out.empty() && out.back() == '~') sep = ',';
        else if (c == '[') sep = ',';
        else if (c == '(' && (endsWord("fillet") || endsWord("chamfer") || endsWord("merge"))) sep = ',';
        ++i;
        std::string inner;
        if (!sep) {
            inner = canonUntil(s, i, std::string(1, close));
        } else {
            std::vector<std::string> parts;
            for (;;) {
                parts.push_back(canonUntil(s, i, std::string(1, sep) + close));
                if (i < s.size() && s[i] == sep) {
                    ++i;
                    continue;
                }
                break;
            }
            std::sort(parts.begin(), parts.end());
            parts.erase(std::unique(parts.begin(), parts.end()), parts.end());
            for (size_t k = 0; k < parts.size(); ++k) inner += (k ? std::string(1, sep) : std::string()) + parts[k];
        }
        out += c + inner;
        if (i < s.size() && s[i] == close) out += close, ++i;
    }
    return out;
}

std::string canonicalNameSets(const std::string& s) {
    static const char* const marks[] = {"E{", "V{", "~{", "merge(", ".fillet(", ".chamfer(", ".side(", ".cap("};
    if (std::none_of(std::begin(marks), std::end(marks), [&](const char* m) { return s.find(m) != std::string::npos; })) return s;
    size_t i = 0;
    std::string out = canonUntil(s, i, "");
    return out.size() == s.size() ? out : s;
}

struct Rewriter {
    const Document& src;
    const std::map<std::string, std::string>& ids;
    const std::map<std::string, std::string>& names;

    std::string words(const std::string& s, bool expr) const {
        std::string out;
        out.reserve(s.size());
        size_t done = 0;
        identifierWords(s, [&](const std::string& w, size_t i) {
            out.append(s, done, i - done);
            const bool afterDot = i > 0 && s[i - 1] == '.';
            if (auto it = ids.find(w); it != ids.end()) out += it->second;
            else if (auto nt = names.find(w); expr && !afterDot && nt != names.end()) out += nt->second;
            else out += w;
            done = i + w.size();
        });
        out.append(s, done, std::string::npos);
        if (!expr && out != s) return canonicalNameSets(out);
        return out;
    }

    std::string ref(const std::string& s, const std::string& owner, bool expr) const {
        if (s.size() < 3 || s[0] != 'i') return words(s, expr);
        std::string out;
        std::string elem = owner;
        size_t pos = 0;
        bool any = false;
        while (true) {
            const size_t slash = s.find('/', pos);
            if (slash == std::string::npos) break;
            const std::string seg = s.substr(pos, slash - pos);
            const bool pattern = isPatternId(seg);
            if (!isInstanceId(seg) && !pattern) break;
            any = true;
            auto it = ids.find(seg);
            out += (it != ids.end() ? it->second : seg) + "/";
            pos = slash + 1;
            const Element* e = findElement(src, elem);
            std::string instanceId = seg;
            if (pattern) {
                const size_t next = s.find('/', pos);
                if (next == std::string::npos) return out + s.substr(pos);
                out += s.substr(pos, next - pos + 1);
                pos = next + 1;
                instanceId.clear();
                if (e)
                    for (const auto& p : e->patterns())
                        if (p.id() == seg) instanceId = p.source();
            }
            const Instance* in = nullptr;
            if (e)
                for (const auto& x : e->instances())
                    if (x.id() == instanceId) in = &x;
            if (!in || !in->refFile().empty()) return out + s.substr(pos);
            elem = in->refElement();
        }
        if (!any) return words(s, expr);
        return out + words(s.substr(pos), expr);
    }

    std::string formPath(const std::string& s, const std::string& owner) const {
        const std::string walked = ref(s + "/#", owner, false);
        return walked.size() >= 2 && walked.compare(walked.size() - 2, 2, "/#") == 0 ? walked.substr(0, walked.size() - 2) : s;
    }

    void walk(Json& j, const std::string& owner, const std::string& key = {}) const {
        walkStrings(j, skipKey, [&](std::string& v, const std::string& k) { v = ref(v, owner, exprKeys().count(k) > 0); }, key);
    }
};

std::string viewModel(const Element& drawing, const std::string& viewId, int depth = 0) {
    if (depth > 64) return {};
    for (const auto& sh : drawing.sheets())
        for (const auto& v : sh.views()) {
            if (v.id() != viewId) continue;
            if (v.kind() == "base") return v.refFile().empty() ? v.refElement() : std::string();
            return viewModel(drawing, v.parent(), depth + 1);
        }
    return {};
}

std::string ownerOf(const Element& e) {
    if (e.isAssembly()) return e.id();
    if (e.context()) return e.context()->assembly();
    return {};
}

void rewriteKeyReferences(Json& j, const Rewriter& rw) {
    if (j.is_array()) {
        for (auto& x : j) rewriteKeyReferences(x, rw);
        return;
    }
    if (!j.is_object()) return;
    if (auto t = j.find("type"); t != j.end() && t->is_string() && t->get<std::string>() == "frame") {
        if (auto gs = j.find("groups"); gs != j.end() && gs->is_array())
            for (auto& g : *gs) {
                auto ms = g.is_object() ? g.find("members") : g.end();
                if (!g.is_object() || ms == g.end() || !ms->is_object()) continue;
                Json out = Json::object();
                for (auto it = ms->begin(); it != ms->end(); ++it) out[rw.words(it.key(), false)] = it.value();
                *ms = std::move(out);
            }
        return;
    }
    for (auto it = j.begin(); it != j.end(); ++it)
        if (it.key() != "frozen") rewriteKeyReferences(it.value(), rw);
}

void rewriteElement(Json& j, const Element& e, const Rewriter& rw) {
    if (!e.isDrawing()) {
        rw.walk(j, ownerOf(e));
        rewriteKeyReferences(j, rw);
        return;
    }
    for (auto it = j.begin(); it != j.end(); ++it) {
        if (it.key() != "sheets") {
            rw.walk(it.value(), {}, it.key());
            continue;
        }
        for (auto& sh : it.value()) {
            for (auto jt = sh.begin(); jt != sh.end(); ++jt) {
                if (jt.key() != "dimensions") {
                    rw.walk(jt.value(), {}, jt.key());
                    continue;
                }
                for (auto& dim : jt.value()) {
                    const std::string model = viewModel(e, dim.value("view", std::string()));
                    for (auto kt = dim.begin(); kt != dim.end(); ++kt) {
                        if (kt.key() == "refs") {
                            if (!model.empty()) rw.walk(kt.value(), model, kt.key());
                        } else {
                            rw.walk(kt.value(), {}, kt.key());
                        }
                    }
                }
            }
        }
    }
}

void definedIds(const Json& j, std::vector<std::string>& out, const std::string& key = {}) {
    if (key == "frozen") return;
    if (j.is_object()) {
        if (auto it = j.find("id"); it != j.end() && it->is_string() && idKind(it->get<std::string>())) out.push_back(it->get<std::string>());
        for (auto it = j.begin(); it != j.end(); ++it)
            if (it.key() != "id") definedIds(it.value(), out, it.key());
    } else if (j.is_array()) {
        for (const auto& x : j) definedIds(x, out, key);
    }
}

void collectWords(const Json& j, std::set<std::string>& names, std::set<std::string>& idWords) {
    forEachString(j, skipKey, [&](const std::string& s, const std::string& key) {
        const bool expr = exprKeys().count(key) > 0;
        identifierWords(s, [&](const std::string& w, size_t i) {
            if (idKind(w)) idWords.insert(w);
            if (expr && !(i > 0 && s[i - 1] == '.') && !std::isdigit(static_cast<unsigned char>(w[0]))) names.insert(w);
        });
    });
}

std::string canonical(const Json& ej, const Element& e, const Document& src, const std::map<std::string, std::string>& base) {
    std::vector<std::string> defs;
    definedIds(ej, defs);
    std::map<std::string, std::string> m = base;
    int k = 0;
    for (const auto& d : defs)
        if (d != e.id()) m[d] = "#" + std::to_string(++k);
    static const std::map<std::string, std::string> none;
    Json c = ej;
    rewriteElement(c, e, Rewriter{src, m, none});
    c.erase("id");
    c.erase("name");
    c.erase("origin");
    return c.dump();
}

bool localRef(const Json& ref) { return ref.is_object() && !ref.contains("file") && !ref.contains("library"); }

}

std::vector<std::string> elementDependencies(const Document& d, const std::string& elementId) {
    std::vector<std::string> out;
    const Element* e = findElement(d, elementId);
    if (!e) return out;
    auto add = [&](const std::string& id) {
        if (std::find(out.begin(), out.end(), id) == out.end() && findElement(d, id)) out.push_back(id);
    };
    forEachObjectRef(*e, [&](const ConstObjectRef& r) {
        if (r.file.empty()) add(r.element);
    });
    return out;
}

std::vector<std::string> allDependencies(const Document& d, const std::string& elementId) {
    std::vector<std::string> out;
    std::vector<std::string> stack = elementDependencies(d, elementId);
    while (!stack.empty()) {
        const std::string x = stack.back();
        stack.pop_back();
        if (x == elementId || std::find(out.begin(), out.end(), x) != out.end()) continue;
        out.push_back(x);
        for (const auto& y : elementDependencies(d, x)) stack.push_back(y);
    }
    return out;
}

void rewritePrefixed(Json& j, const std::string& prefix, const std::function<std::string(const std::string&)>& fn) {
    walkStrings(j, skipKey, [&](std::string& s, const std::string&) {
        if (s.size() > prefix.size() && s.compare(0, prefix.size() + 1, prefix + "/") == 0) s = prefix + "/" + fn(s.substr(prefix.size() + 1));
    });
}

std::string rewriteReference(const std::string& s, const Document& source, const std::string& owner, const CopyResult& r) {
    return Rewriter{source, r.ids, r.names}.ref(s, owner, false);
}

Result<CopyResult> copyElements(const Document& target, const Document& source, const CopyOptions& o) {
    CopyResult r;
    r.document = target;
    Document& T = r.document;
    std::vector<std::string> order;
    std::set<std::string> rootSet(o.roots.begin(), o.roots.end());
    std::set<std::string> visiting;
    std::function<void(const std::string&, int)> visit = [&](const std::string& id, int depth) {
        if (depth > 64 || visiting.count(id) || std::find(order.begin(), order.end(), id) != order.end()) return;
        visiting.insert(id);
        if (o.copyDependencies && !o.sameDocument)
            for (const auto& dep : elementDependencies(source, id)) visit(dep, depth + 1);
        order.push_back(id);
    };
    for (const auto& id : o.roots) {
        const Element* e = findElement(source, id);
        if (!e) return Error("API_NOT_FOUND").with("id", id);
        if (e->isSpecification()) return Error("API_INVALID_ARGUMENT").with("name", std::string("element"));
        visit(id, 0);
    }
    const bool convert = o.convertUnits && !o.sameDocument &&
                         (source.lengthUnit() != T.lengthUnit() || source.angleUnit() != T.angleUnit());
    auto inTargetUnits = [&](Element el) {
        if (!convert) return el;
        Document one;
        one.elements().push_back(std::move(el));
        visitExpressions(one, [&](std::string& text, ExprDim dim) { o.convertUnits(text, dim, source, T); });
        return std::move(one.elements().front());
    };
    std::set<std::string> copied;
    std::map<std::string, Json> originals;
    for (const auto& id : order) {
        const Element& e = *findElement(source, id);
        Json ej = elementToJsonValue(e);
        originals[id] = ej;
        const bool mayDedupe = !o.sameDocument && (!rootSet.count(id) || o.dedupeRoots) && !e.context() && !e.isDrawing();
        bool deduped = false;
        if (mayDedupe) {
            const std::string mine = canonical(convert ? elementToJsonValue(inTargetUnits(e)) : ej, e, source, r.ids);
            static const std::map<std::string, std::string> none;
            for (const auto& x : T.elements()) {
                if (x.kind() != e.kind() || x.context()) continue;
                const Json xj = elementToJsonValue(x);
                if (canonical(xj, x, T, none) != mine) continue;
                std::vector<std::string> a, b;
                definedIds(ej, a);
                definedIds(xj, b);
                if (a.size() != b.size()) continue;
                for (size_t i = 0; i < a.size(); ++i) r.ids[a[i]] = b[i];
                r.ids[e.id()] = x.id();
                deduped = true;
                break;
            }
        }
        if (deduped) continue;
        copied.insert(id);
        std::vector<std::string> defs;
        definedIds(ej, defs);
        for (const auto& d : defs) {
            if (r.ids.count(d)) continue;
            r.ids[d] = allocate(T, *idKind(d));
        }
    }
    std::set<std::string> names, idWords;
    for (const auto& id : order) {
        if (!copied.count(id)) continue;
        Json ej = originals[id];
        if (ej.contains("instances"))
            for (auto& in : ej["instances"])
                if (!localRef(in["ref"])) {
                    in.erase("variantRows");
                    if (in.contains("overrides"))
                        for (auto& ov : in["overrides"]) ov.erase("variable");
                }
        collectWords(ej, names, idWords);
    }
    idWords.insert(o.usedIds.begin(), o.usedIds.end());
    std::set<std::string> used, usedTables, doneTables;
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto& v : source.variables()) {
            if (used.count(v.id) || !(names.count(v.name) || idWords.count(v.id))) continue;
            used.insert(v.id);
            grew = true;
            std::set<std::string> ignored;
            collectWords(Json{{"expr", v.expr}}, names, ignored);
            if (const VariantTable* t = source.tableOfVariable(v.id)) usedTables.insert(t->id);
        }
        for (const auto& t : source.variantTables()) {
            if (doneTables.count(t.id) || !(usedTables.count(t.id) || idWords.count(t.id))) continue;
            doneTables.insert(t.id);
            usedTables.insert(t.id);
            grew = true;
            for (const auto& c : t.columns) idWords.insert(c);
            for (const auto& row : t.variants)
                for (const auto& cell : row.values) {
                    std::set<std::string> ignored;
                    collectWords(Json{{"expr", cell}}, names, ignored);
                }
        }
    }
    std::map<std::string, std::set<ExprDim>> varDims;
    if (convert) {
        Document uses;
        for (const auto& id : order)
            if (copied.count(id)) uses.elements().push_back(*findElement(source, id));
        std::set<std::string> varNames;
        for (const auto& v : source.variables())
            if (used.count(v.id)) varNames.insert(v.name);
        visitExpressions(static_cast<const Document&>(uses), [&](const std::string& text, ExprDim dim) {
            identifierWords(text, [&](const std::string& w, size_t i) {
                if (!(i > 0 && text[i - 1] == '.') && varNames.count(w)) varDims[w].insert(dim);
            });
        });
        for (const auto& v : source.variables())
            if (used.count(v.id)) {
                std::set<std::string> inVars, ignored;
                collectWords(Json{{"expr", v.expr}}, inVars, ignored);
                for (const auto& w : inVars)
                    if (varNames.count(w)) varDims[w].insert(ExprDim::Free);
            }
    }
    auto targetExpr = [&](const Variable& v) {
        std::string e = source.effectiveExpr(v);
        if (!convert || v.type != "float" || source.tableOfVariable(v.id)) return e;
        auto it = varDims.find(v.name);
        if (it == varDims.end() || it->second.size() != 1) return e;
        o.convertUnits(e, *it->second.begin(), source, T);
        return e;
    };
    std::vector<Variable> newVars;
    auto nameTaken = [&](const std::string& n) {
        for (const auto& v : T.variables())
            if (v.name == n) return true;
        for (const auto& v : newVars)
            if (v.name == n) return true;
        return false;
    };
    for (const auto& v : source.variables()) {
        if (!used.count(v.id)) continue;
        if (o.sameDocument) continue;
        const Variable* same = nullptr;
        auto renamedFrom = [&](const std::string& n) {
            const std::string p = v.name + "_";
            return n.size() > p.size() && n.compare(0, p.size(), p) == 0 &&
                   std::all_of(n.begin() + std::ptrdiff_t(p.size()), n.end(), [](char c) { return c >= '0' && c <= '9'; });
        };
        if (!source.tableOfVariable(v.id))
            for (const auto& x : T.variables())
                if ((x.name == v.name || renamedFrom(x.name)) && x.type == v.type && !T.tableOfVariable(x.id) &&
                    T.effectiveExpr(x) == targetExpr(v)) {
                    same = &x;
                    break;
                }
        if (same) {
            r.ids[v.id] = same->id;
            if (same->name != v.name) r.names[v.name] = same->name;
            continue;
        }
        Variable nv = v;
        if (!source.tableOfVariable(v.id)) nv.expr = targetExpr(v);
        nv.id = allocate(T, IdKind::Variable);
        r.ids[v.id] = nv.id;
        nv.name = uniqueName(v.name, nameTaken, UniqueStyle::Underscore);
        if (nv.name != v.name) r.names[v.name] = nv.name;
        newVars.push_back(nv);
    }
    std::vector<VariantTable> newTables;
    if (!o.sameDocument)
        for (const auto& t : source.variantTables()) {
            if (!usedTables.count(t.id)) continue;
            VariantTable nt = t;
            nt.id = allocate(T, IdKind::Table);
            r.ids[t.id] = nt.id;
            auto taken = [&](const std::string& n) {
                for (const auto& x : T.variantTables())
                    if (x.name == n) return true;
                for (const auto& x : newTables)
                    if (x.name == n) return true;
                return false;
            };
            nt.name = uniqueName(t.name, taken, UniqueStyle::Paren);
            newTables.push_back(nt);
        }
    const Rewriter rw{source, r.ids, r.names};
    for (auto& v : newVars) {
        Json j{{"expr", v.expr}};
        rw.walk(j, {});
        v.expr = j["expr"];
    }
    for (auto& t : newTables) {
        for (auto& c : t.columns)
            if (auto it = r.ids.find(c); it != r.ids.end()) c = it->second;
        for (auto& row : t.variants)
            for (auto& cell : row.values) cell = rw.words(cell, true);
    }
    for (auto& v : newVars) T.variables().push_back(std::move(v));
    for (auto& t : newTables) T.variantTables().push_back(std::move(t));
    auto elementTaken = [&](const std::string& n) {
        for (const auto& x : T.elements())
            if (x.name() == n) return true;
        return false;
    };
    for (const auto& id : order) {
        if (!copied.count(id)) continue;
        const Element& e = *findElement(source, id);
        const Json& orig = originals[id];
        Json j = orig;
        rewriteElement(j, e, rw);
        auto fixRef = [&](const Json& ref) -> Result<Json> {
            if (ref.contains("library")) return ref;
            const std::string el = ref["element"];
            if (ref.contains("file")) {
                const auto f = o.rebase ? o.rebase(ref["file"].get<std::string>()) : std::nullopt;
                if (!f) return Error("API_NO_PATH");
                if (f->empty()) return Json{{"element", el}};
                return Json{{"file", *f}, {"element", el}};
            }
            if (auto it = r.ids.find(el); it != r.ids.end()) return Json{{"element", it->second}};
            if (o.sameDocument) return Json{{"element", el}};
            if (o.sourceLink.empty()) return Error("API_NO_PATH");
            return Json{{"file", o.sourceLink}, {"element", el}};
        };
        if (j.contains("instances"))
            for (size_t k = 0; k < j["instances"].size(); ++k) {
                const Json& oi = orig["instances"][k];
                auto nr = fixRef(oi["ref"]);
                if (!nr) return nr.error();
                Json& ji = j["instances"][k];
                ji["ref"] = *nr;
                if (oi.contains("form"))
                    for (size_t q = 0; q < oi["form"].size(); ++q) {
                        const std::string path = oi["form"][q].value("path", std::string());
                        ji["form"][q]["path"] = localRef(oi["ref"]) ? rw.formPath(path, oi["ref"]["element"].get<std::string>()) : path;
                    }
                const bool sameDocObject = localRef(oi["ref"]) && r.ids.count(oi["ref"]["element"].get<std::string>());
                if (!sameDocObject) {
                    if (oi.contains("overrides"))
                        for (size_t q = 0; q < oi["overrides"].size(); ++q) ji["overrides"][q]["variable"] = oi["overrides"][q]["variable"];
                    if (oi.contains("variantRows"))
                        for (size_t q = 0; q < oi["variantRows"].size(); ++q) ji["variantRows"][q]["table"] = oi["variantRows"][q]["table"];
                }
            }
        if (j.contains("sheets"))
            for (size_t si = 0; si < j["sheets"].size(); ++si) {
                if (!j["sheets"][si].contains("views")) continue;
                for (size_t vi = 0; vi < j["sheets"][si]["views"].size(); ++vi) {
                    const Json& ov = orig["sheets"][si]["views"][vi];
                    if (!ov.contains("ref")) continue;
                    auto nr = fixRef(ov["ref"]);
                    if (!nr) return nr.error();
                    j["sheets"][si]["views"][vi]["ref"] = *nr;
                }
            }
        if (e.context() && !copied.count(e.context()->assembly())) {
            std::optional<std::vector<FrozenInstance>> snap = e.context()->frozen();
            if (!snap && o.snapshot) snap = o.snapshot(source, e);
            if (snap) {
                PartContext pc = *e.context();
                pc.frozen() = std::move(snap);
                pc.detached() = true;
                Element tmp;
                tmp.id() = e.id();
                tmp.kind() = "part";
                tmp.context() = pc;
                j["context"] = elementToJsonValue(tmp)["context"];
            } else {
                j.erase("context");
            }
        }
        j.erase("origin");
        if (orig.contains("instances"))
            for (const auto& oi : orig["instances"])
                if (oi["ref"].contains("library")) {
                    const std::string key = oi["ref"]["library"];
                    if (!T.libraryPart(key))
                        if (const LibraryPart* lp = source.libraryPart(key)) T.libraryParts().push_back(*lp);
                }
        const std::string dump = orig.dump();
        for (const auto& lp : source.libraryParts())
            if (!T.libraryPart(lp.id) && dump.find("\"" + lp.id + "\"") != std::string::npos) T.libraryParts().push_back(lp);
        for (const auto& sc : source.solutions())
            if (!T.solution(sc.id) && dump.find("\"" + sc.id + "\"") != std::string::npos) T.solutions().push_back(sc);
        Element ne = elementFromJsonValue(j);
        ne.name() = uniqueName(e.name(), elementTaken, UniqueStyle::Paren);
        T.elements().push_back(inTargetUnits(std::move(ne)));
    }
    for (const auto& id : o.roots) r.roots.push_back(r.ids.count(id) ? r.ids.at(id) : id);
    if (auto s = validate(T); !s) return s.error();
    return r;
}

}
