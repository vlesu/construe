// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "pmi/pmi.h"

#include "base_json/json.h"

#include "base_util/charconv.h"
#include "base_util/number_format.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <numbers>
#include <optional>
#include <regex>
#include <set>

namespace construe::pmi {

namespace {

const unsigned char kFitTables[] = {
#include "pmi/fit_tables_data.inc"
};

const std::set<std::string> kShaftLetters = {"a", "b", "c", "cd", "d", "e", "ef", "f", "fg", "g", "h", "js", "j", "k", "m",
                                             "n", "p", "r", "s", "t", "u", "v", "x", "y", "z", "za", "zb", "zc"};

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

int rangeIndex(const Json& bounds, double n) {
    for (size_t i = 0; i < bounds.size(); ++i)
        if (n <= bounds[i].get<double>()) return static_cast<int>(i);
    return -1;
}

std::optional<double> cell(const Json& table, const std::string& key, int index) {
    if (!table.contains(key)) return std::nullopt;
    const Json& arr = table[key];
    if (index < 0 || static_cast<size_t>(index) >= arr.size() || arr[static_cast<size_t>(index)].is_null()) return std::nullopt;
    return arr[static_cast<size_t>(index)].get<double>();
}

enum class Datums { None, Required, Optional };
struct CharInfo {
    std::string name;
    Datums datums;
    bool diameter, material;
};

const std::map<std::string, CharInfo>& charTable() {
    static const std::map<std::string, CharInfo> t = {
        {"straightness", {"Прямолинейность", Datums::None, true, true}},
        {"flatness", {"Плоскостность", Datums::None, false, false}},
        {"roundness", {"Круглость", Datums::None, false, false}},
        {"cylindricity", {"Цилиндричность", Datums::None, false, false}},
        {"parallelism", {"Параллельность", Datums::Required, true, true}},
        {"perpendicularity", {"Перпендикулярность", Datums::Required, true, true}},
        {"angularity", {"Наклон", Datums::Required, true, true}},
        {"position", {"Позиционный", Datums::Optional, true, true}},
        {"coaxiality", {"Соосность", Datums::Required, true, true}},
        {"symmetry", {"Симметричность", Datums::Required, false, true}},
        {"radialRunout", {"Радиальное биение", Datums::Required, false, false}},
        {"axialRunout", {"Торцовое биение", Datums::Required, false, false}},
        {"totalRadialRunout", {"Полное радиальное биение", Datums::Required, false, false}},
        {"lineProfile", {"Форма заданного профиля", Datums::Optional, false, false}},
        {"surfaceProfile", {"Форма заданной поверхности", Datums::Optional, false, false}},
        {"longitudinalProfile", {"Профиль продольного сечения", Datums::None, false, false}},
        {"axesIntersection", {"Пересечение осей", Datums::Required, false, true}},
        {"directionRunout", {"Биение в заданном направлении", Datums::Required, false, false}},
        {"totalAxialRunout", {"Полное торцовое биение", Datums::Required, false, false}},
        {"parallelismFlatness", {"Параллельность и плоскостность", Datums::Required, false, false}},
        {"perpendicularityFlatness", {"Перпендикулярность и плоскостность", Datums::Required, false, false}},
        {"angularityFlatness", {"Наклон и плоскостность", Datums::Required, false, false}},
    };
    return t;
}

std::vector<char32_t> codePoints(const std::string& s) {
    std::vector<char32_t> out;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
        char32_t cp = n == 1 ? c : n == 2 ? (c & 0x1F) : n == 3 ? (c & 0x0F) : (c & 0x07);
        for (int k = 1; k < n && i + static_cast<size_t>(k) < s.size(); ++k) cp = (cp << 6) | (static_cast<unsigned char>(s[i + static_cast<size_t>(k)]) & 0x3F);
        out.push_back(cp);
        i += static_cast<size_t>(n);
    }
    return out;
}

}

const std::vector<std::string> STANDARD_HOLE_FIELDS = {"H7", "H8", "H9", "H11", "G7", "F8", "E9", "D10", "JS7", "K7", "M7", "N7", "P7"};
const std::vector<std::string> STANDARD_SHAFT_FIELDS = {"h6", "h7", "h8", "h9", "h11", "g6", "f7", "e8", "d9", "js6", "k6", "m6", "n6", "p6", "r6", "s6"};
const Point2 ROUGHNESS_PARAMETER_AT{1.9, 1.8}, ROUGHNESS_METHOD_AT{1.9, 3.3}, ROUGHNESS_LAY_AT{0.9, 0.1};

const Json& fitTables() {
    static const Json t = [] {
        const std::string text(reinterpret_cast<const char*>(kFitTables), sizeof(kFitTables));
        return Json::parse(text);
    }();
    return t;
}

Result<FieldParts> parseField(const std::string& field) {
    Error bad("PMI_FIELD_SYNTAX");
    bad.with("name", field);
    size_t i = 0;
    while (i < field.size() && std::isalpha(static_cast<unsigned char>(field[i]))) ++i;
    const std::string letters = field.substr(0, i), digits = field.substr(i);
    if (letters.empty() || digits.empty() || digits.size() > 2 || digits[0] == '0') return bad;
    for (char c : digits)
        if (!std::isdigit(static_cast<unsigned char>(c))) return bad;
    const bool allUpper = std::all_of(letters.begin(), letters.end(), [](char c) { return std::isupper(static_cast<unsigned char>(c)); });
    const bool allLower = std::all_of(letters.begin(), letters.end(), [](char c) { return std::islower(static_cast<unsigned char>(c)); });
    if (!allUpper && !allLower) return bad;
    if (!kShaftLetters.count(lower(letters))) return bad;
    return FieldParts{letters, std::stoi(digits), allUpper};
}

Result<double> standardTolerance(int grade, double nominal) {
    const double n = std::round(nominal / FIT_NOMINAL_ROUND) * FIT_NOMINAL_ROUND;
    if (!(n > 0) || n > FIT_MAX_NOMINAL) return Error("PMI_SIZE_RANGE").with("actual", nominal);
    const Json& t = fitTables();
    const std::string key = grade == GRADE_IT01 ? "01" : std::to_string(grade);
    const auto it = cell(t["it"], key, rangeIndex(t["mainRanges"], n));
    if (!it) return Error("PMI_FIELD_UNDEFINED").with("name", "IT" + key).with("actual", nominal);
    return *it / 1000.0;
}

Result<Deviations> fieldDeviations(const std::string& field, double nominal) {
    auto parts = parseField(field);
    if (!parts) return parts.error();
    const double n = std::round(nominal / FIT_NOMINAL_ROUND) * FIT_NOMINAL_ROUND;
    if (!(n > 0) || n > FIT_MAX_NOMINAL) return Error("PMI_SIZE_RANGE").with("actual", nominal);
    const Json& t = fitTables();
    const int mi = rangeIndex(t["mainRanges"], n), di = rangeIndex(t["detailedRanges"], n);
    Error undefined("PMI_FIELD_UNDEFINED");
    undefined.with("name", field).with("actual", nominal);
    const int g = parts->grade;
    const std::string gs = std::to_string(g), l = lower(parts->letters);
    if (n <= FIT_SMALL_NOMINAL && (l == "a" || l == "b" || g >= 14 || (parts->hole && l == "n" && g > 8))) return undefined;
    const auto it = cell(t["it"], gs, mi);
    if (!it) return undefined;
    const double T = *it;
    const auto delta = [&]() { return cell(t["delta"], gs, mi); };
    const auto shaftEi = [&](const std::string& letter) -> std::optional<double> {
        if (letter == "k") return (g >= 4 && g <= 7) ? cell(t["shaftEiMain"], "k", mi) : std::optional<double>(0.0);
        if (letter == "m" || letter == "n" || letter == "p") return cell(t["shaftEiMain"], letter, mi);
        return cell(t["shaftEiDetailed"], letter, di);
    };
    double up = 0, lo = 0;
    if (!parts->hole) {
        if (t["shaftEs"].contains(l)) {
            const auto es = cell(t["shaftEs"], l, di);
            if (!es) return undefined;
            up = *es, lo = *es - T;
        } else if (l == "js") {
            up = T / 2, lo = -T / 2;
        } else if (l == "j") {
            const auto ei = cell(t["shaftEiJ"], gs, mi);
            if (!ei) return undefined;
            lo = *ei, up = *ei + T;
        } else {
            const auto ei = shaftEi(l);
            if (!ei) return undefined;
            lo = *ei, up = *ei + T;
        }
    } else {
        if (t["shaftEs"].contains(l)) {
            const auto es = cell(t["shaftEs"], l, di);
            if (!es) return undefined;
            lo = -*es, up = lo + T;
        } else if (l == "js") {
            up = T / 2, lo = -T / 2;
        } else {
            double ES = 0;
            if (n > FIT_DELTA_MAX_NOMINAL && l != "j") {
                if (l == "k" && g > 8) return undefined;
                const auto ei = shaftEi(l);
                if (!ei) return undefined;
                ES = -*ei;
            } else if (l == "j") {
                const auto es = cell(t["holeEsJ"], gs, mi);
                if (!es) return undefined;
                ES = *es;
            } else if (l == "k" || l == "m" || l == "n") {
                if (mi == 0) {
                    ES = l == "k" ? 0 : l == "m" ? -2 : -4;
                } else {
                    const auto ei = cell(t["shaftEiMain"], l, mi);
                    if (!ei) return undefined;
                    if (g <= 8) {
                        const auto d = delta();
                        if (!d) return undefined;
                        ES = -*ei + *d;
                    } else {
                        if (l == "k") return undefined;
                        ES = l == "m" ? -*ei : 0;
                    }
                }
            } else {
                const auto ei = shaftEi(l);
                if (!ei) return undefined;
                if (g <= 7) {
                    const auto d = delta();
                    if (!d) return undefined;
                    ES = -*ei + *d;
                } else {
                    ES = -*ei;
                }
            }
            up = ES, lo = ES - T;
        }
    }
    for (const auto& e : t["exceptions"])
        if (e["field"].get<std::string>() == field && n > e["above"].get<double>() && n <= e["upTo"].get<double>()) {
            up = e["upper"].get<double>();
            lo = up - T;
        }
    return Deviations{up / 1000.0, lo / 1000.0};
}

namespace {

double roundLength(double v) { return std::round(v / FIT_NOMINAL_ROUND) * FIT_NOMINAL_ROUND; }

int openRangeIndex(const Json& bounds, double v) {
    for (size_t i = 0; i < bounds.size(); ++i)
        if (bounds[i].is_null() || v <= bounds[i].get<double>()) return static_cast<int>(i);
    return -1;
}

Error toleranceUndefined(const std::string& name, double length) {
    return Error("PMI_TOLERANCE_UNDEFINED").with("name", name).with("actual", length);
}

const char* const kDash = "\xE2\x80\x94";

bool linearClass(const std::string& c) { return c == "f" || c == "m" || c == "c" || c == "v"; }
bool geometricClass(const std::string& c) { return c == "H" || c == "K" || c == "L"; }

std::optional<double> generalCell(const std::string& key, const std::string& cls, double v) {
    const Json& t = fitTables()[key];
    if (t.contains("from") && v < t["from"].get<double>()) return std::nullopt;
    return cell(t, cls, openRangeIndex(t["ranges"], v));
}

}

Result<AngleTolerance> angleTolerance(int degree, double length) {
    const std::string name = "AT" + std::to_string(degree);
    if (degree < 1 || degree > 17) return Error("PMI_TOLERANCE_CLASS").with("name", name);
    const double l = roundLength(length);
    if (!std::isfinite(length) || !(l > 0) || l > ANGLE_MAX_LENGTH) return toleranceUndefined(name, length);
    const Json& t = fitTables();
    const int i = rangeIndex(t["angleRanges"], l);
    const auto micro = cell(t["angleTolerance"], std::to_string(degree), i);
    const auto rounded = cell(t["angleToleranceRounded"], std::to_string(degree), i);
    if (!micro || !rounded) return toleranceUndefined(name, length);
    return AngleTolerance{*micro, *rounded, *micro * length * 1e-3};
}

Result<Deviations> angleClassDeviations(int degree, const std::string& layout, double length) {
    auto t = angleTolerance(degree, length);
    if (!t) return t.error();
    const double at = t->rounded / 3600.0;
    if (layout == "plus") return Deviations{at, 0};
    if (layout == "minus") return Deviations{0, -at};
    return Deviations{at / 2, -at / 2};
}

bool angleClassFit(const Json& fit) { return fit.is_object() && fit.contains("angleClass"); }

Result<Deviations> featureAngleDeviations(const Json& tolerance, const std::optional<double>& sideLength) {
    if (!angleClassFit(tolerance) || !tolerance["angleClass"].is_number_integer()) return Error("PMI_DIMENSION_KIND");
    const int n = tolerance["angleClass"].get<int>();
    const std::string layout = tolerance.contains("angleLayout") && tolerance["angleLayout"].is_string() ? tolerance["angleLayout"].get<std::string>()
                                                                                                         : std::string("symmetric");
    if (!sideLength) return Error("PMI_TOLERANCE_UNDEFINED").with("name", "AT" + std::to_string(n));
    return angleClassDeviations(n, layout, *sideLength);
}

Result<double> generalLinearDeviation(const std::string& cls, double nominal, bool edge) {
    if (!linearClass(cls)) return Error("PMI_TOLERANCE_CLASS").with("name", cls);
    const std::string name = std::string("ГОСТ 30893.1 ") + kDash + " " + cls;
    const double n = roundLength(nominal);
    if (!std::isfinite(nominal) || !(n > 0)) return toleranceUndefined(name, nominal);
    const auto v = generalCell(edge ? "generalEdge" : "generalLinear", cls, n);
    if (!v) return toleranceUndefined(name, nominal);
    return *v / 1000.0;
}

Result<double> generalAngularDeviation(const std::string& cls, double shorterSide) {
    if (!linearClass(cls)) return Error("PMI_TOLERANCE_CLASS").with("name", cls);
    const double n = roundLength(shorterSide);
    if (!std::isfinite(shorterSide) || !(n > 0))
        return toleranceUndefined(std::string("ГОСТ 30893.1 ") + kDash + " " + cls, shorterSide);
    const auto v = generalCell("generalAngular", cls, n);
    if (!v) return toleranceUndefined(std::string("ГОСТ 30893.1 ") + kDash + " " + cls, shorterSide);
    return *v / 60.0;
}

Result<double> generalGeometricTolerance(const std::string& cls, const std::string& c, double length, const std::string& linearCls) {
    if (!geometricClass(cls)) return Error("PMI_TOLERANCE_CLASS").with("name", cls);
    const std::string name = std::string("ГОСТ 30893.2 ") + kDash + " " + cls + " (" + characteristicName(c) + ")";
    const double n = roundLength(length);
    if (!std::isfinite(length) || !(n > 0)) return toleranceUndefined(name, length);
    const double runout = fitTables()["generalRunout"][cls].get<double>() / 1000.0;
    auto table = [&](const char* key) -> Result<double> {
        const auto v = generalCell(key, cls, n);
        if (!v) return toleranceUndefined(name, length);
        return *v / 1000.0;
    };
    if (c == "straightness" || c == "flatness") return table("generalStraightness");
    if (c == "perpendicularity") return table("generalPerpendicularity");
    if (c == "symmetry") return table("generalSymmetry");
    if (c == "radialRunout" || c == "axialRunout" || c == "directionRunout" || c == "coaxiality") return runout;
    if (c == "roundness" || c == "parallelism") {
        if (!linearClass(linearCls)) return Error("PMI_TOLERANCE_CLASS").with("name", linearCls);
        auto d = generalLinearDeviation(linearCls, length, false);
        if (!d) return d.error();
        return c == "roundness" ? std::min(2 * *d, runout) : 2 * *d;
    }
    return toleranceUndefined(name, length);
}

std::string generalToleranceNote(const std::string& linearCls, const std::string& geometricCls) {
    const std::string dash = std::string(" ") + kDash + " ";
    if (!linearCls.empty() && !geometricCls.empty()) return "Общие допуски по ГОСТ 30893.2" + dash + linearCls + geometricCls;
    if (!linearCls.empty()) return "Общие допуски по ГОСТ 30893.1" + dash + linearCls;
    if (!geometricCls.empty()) return "Общие допуски формы и расположения" + dash + "по ГОСТ 30893.2" + dash + geometricCls;
    return {};
}

const std::vector<std::string>& characteristics() {
    static const std::vector<std::string> v = {"straightness", "flatness", "roundness", "cylindricity", "parallelism",
                                               "perpendicularity", "angularity", "position", "coaxiality", "symmetry",
                                               "radialRunout", "axialRunout", "totalRadialRunout", "lineProfile", "surfaceProfile",
                                               "longitudinalProfile", "axesIntersection", "directionRunout", "totalAxialRunout",
                                               "parallelismFlatness", "perpendicularityFlatness", "angularityFlatness"};
    return v;
}

bool characteristicKnown(const std::string& c) { return charTable().count(c) > 0; }
bool needsDatums(const std::string& c) {
    const auto it = charTable().find(c);
    return it != charTable().end() && it->second.datums == Datums::Required;
}
bool allowsDatums(const std::string& c) {
    const auto it = charTable().find(c);
    return it != charTable().end() && it->second.datums != Datums::None;
}
bool allowsDiameter(const std::string& c) {
    const auto it = charTable().find(c);
    return it != charTable().end() && it->second.diameter;
}
bool allowsMaterial(const std::string& c) {
    const auto it = charTable().find(c);
    return it != charTable().end() && it->second.material;
}
bool allowsZone(const std::string& c, const std::string& zone) {
    if (!characteristicKnown(c)) return false;
    if (zone == "radius") return allowsDiameter(c);
    if (zone == "T" || zone == "T/2")
        return c == "symmetry" || c == "axesIntersection" || c == "position" || c == "lineProfile" || c == "surfaceProfile";
    if (zone == "sphereDiameter" || zone == "sphereRadius") return c == "position";
    return false;
}

int characteristicCells(const std::string& c) {
    return c == "parallelismFlatness" || c == "perpendicularityFlatness" || c == "angularityFlatness" ? 2 : 1;
}

std::string characteristicName(const std::string& c) {
    const auto it = charTable().find(c);
    return it != charTable().end() ? it->second.name : c;
}

bool toleranceDimension(const std::string& t) {
    return sizeDimension(t) || angularDimension(t) || t == "radius" || t == "arcLength" || t == "pathLength";
}
bool angularDimension(const std::string& t) { return t == "angle" || t == "arcAngle" || t == "ellipseAngle"; }
bool sizeDimension(const std::string& t) {
    return t == "distance" || t == "distanceX" || t == "distanceY" || t == "length" || t == "diameter";
}

bool validDatumLetter(const std::string& s) {
    const auto cps = codePoints(s);
    if (cps.empty() || cps.size() > 2) return false;
    for (char32_t c : cps)
        if (!((c >= U'A' && c <= U'Z') || (c >= 0x0410 && c <= 0x042F) || c == 0x0401)) return false;
    return true;
}

const std::vector<std::string>& designationLetters() {
    static const std::vector<std::string> v = {"А", "Б", "В", "Г", "Д", "Е", "Ж", "И", "К", "Л", "М", "Н",
                                               "П", "Р", "С", "Т", "У", "Ф", "Ц", "Ш", "Щ", "Э", "Ю", "Я"};
    return v;
}

const std::vector<std::string>& latinDesignationLetters() {
    static const std::vector<std::string> v = {"A", "B", "C", "D", "E", "F", "G", "H", "J", "K", "L", "M",
                                               "N", "P", "R", "S", "T", "U", "V", "W", "X", "Y", "Z"};
    return v;
}

std::string nextDatumLetter(const std::vector<std::string>& used, const std::vector<std::string>& series) {
    for (const auto& l : series)
        if (std::find(used.begin(), used.end(), l) == used.end()) return l;
    return series.empty() ? std::string() : series.front();
}

std::string laySymbol(const std::string& lay) {
    static const std::map<std::string, std::string> m = {{"parallel", "="}, {"perpendicular", "⊥"}, {"crossed", "X"}, {"multi", "M"},
                                                         {"circular", "C"}, {"radial", "R"}, {"particulate", "P"}};
    const auto it = m.find(lay);
    return it != m.end() ? it->second : std::string();
}

std::string formatNumber(double v, int decimals) { return localizeNumber(fixedTrimmed(v, decimals)); }

std::string formatDeviation(double v) {
    const std::string body = formatNumber(std::abs(v), DEV_DECIMALS);
    if (body == "0") return "0";
    return (v > 0 ? "+" : "−") + body;
}

bool axisTolerance(const Json& a) {
    const std::string c = a.value("characteristic", std::string());
    return c == "coaxiality" || c == "position" || c == "symmetry" || a.value("diameter", false);
}

std::string alignDeviationDecimals(const std::string& upper, const std::string& lower) {
    auto decimals = [](const std::string& t) {
        const size_t sep = t.find_last_of(",.");
        return sep == std::string::npos ? size_t(0) : t.size() - sep - 1;
    };
    const char sepChar = (upper.find('.') != std::string::npos || lower.find('.') != std::string::npos) ? '.' : ',';
    auto pad = [&](std::string t, size_t n) {
        const size_t have = decimals(t);
        if (have >= n) return t;
        if (have == 0 && t.find_last_of(",.") == std::string::npos) t += sepChar;
        return t + std::string(n - have, '0');
    };
    const size_t n = std::max(decimals(upper), decimals(lower));
    return pad(upper, n) + "/" + pad(lower, n);
}

std::string deviationsText(const Deviations& d) {
    if (std::abs(d.upper + d.lower) <= 1e-9 && std::abs(d.upper) > 1e-9) return "±" + formatNumber(std::abs(d.upper), DEV_DECIMALS);
    const std::string u = formatDeviation(d.upper), l = formatDeviation(d.lower);
    if (u != "0" && l != "0") return alignDeviationDecimals(u, l);
    if (u != "0") return u;
    if (l != "0") return l;
    return "0";
}

std::string angleText(double deg, bool deviation) {
    const double p = std::pow(10.0, ANGLE_SECONDS_DECIMALS);
    const double s = std::round(std::abs(deg) * 3600 * p) / p;
    const double d = std::floor(s / 3600 + 1e-12);
    const double m = std::floor((s - 3600 * d) / 60 + 1e-12);
    const double c = std::max(0.0, std::round((s - 3600 * d - 60 * m) * p) / p);
    std::string out;
    if (!deviation || d > 0) out += fixedTrimmed(d, 0) + "\xC2\xB0";
    if (m > 0 || (c > 0 && (!deviation || d > 0))) out += fixedTrimmed(m, 0) + "\xE2\x80\xB2";
    if (c > 0) out += formatNumber(c, ANGLE_SECONDS_DECIMALS) + "\xE2\x80\xB3";
    if (out.empty()) out = "0\xC2\xB0";
    if (deg < 0 && s > 0) out = "\xE2\x88\x92" + out;
    return out;
}

std::string angleDeviationsText(const Deviations& d) {
    const std::string zero = "0\xC2\xB0";
    auto one = [&](double v) {
        const std::string b = angleText(std::abs(v), true);
        return b == zero ? b : (v > 0 ? "+" : "\xE2\x88\x92") + b;
    };
    if (std::abs(d.upper + d.lower) <= 1e-9 && angleText(std::abs(d.upper), true) != zero)
        return "\xC2\xB1" + angleText(std::abs(d.upper), true);
    const std::string u = one(d.upper), l = one(d.lower);
    if (u != zero && l != zero) return u + "/" + l;
    if (u != zero) return u;
    return l;
}

std::string toleranceSuffix(const Json& fit, const std::optional<Deviations>& d, bool angular) {
    if (angular && angleClassFit(fit)) {
        const std::string layout = fit.value("angleLayout", std::string("symmetric"));
        std::string s = " " + std::string(layout == "plus" ? "+" : layout == "minus" ? "\xE2\x88\x92" : "") + "AT" +
                        std::to_string(fit["angleClass"].get<int>());
        if (d) s += "(" + angleDeviationsText(*d) + ")";
        return s;
    }
    if (angular) {
        if (fit.contains("upper") && fit.contains("lower"))
            return " " + angleDeviationsText({fit["upper"].get<double>(), fit["lower"].get<double>()});
        return {};
    }
    if (fit.contains("field")) {
        std::string s = fit["field"].get<std::string>();
        if (fit.value("showDeviations", false) && d) s += "(" + deviationsText(*d) + ")";
        return s;
    }
    if (fit.contains("upper") && fit.contains("lower"))
        return " " + deviationsText({fit["upper"].get<double>(), fit["lower"].get<double>()});
    return {};
}

std::string toleranceLabel(const Json& fit, const std::optional<Deviations>& d, bool angular) {
    if (fit.contains("field") && !angular) {
        std::string s = fit["field"].get<std::string>();
        if (d) s += "(" + deviationsText(*d) + ")";
        return s;
    }
    return toleranceSuffix(fit, d, angular);
}

namespace {
std::string roughnessDeviationText(const Json& a) {
    const double up = a.value("devUpper", 0.0), lo = a.value("devLower", 0.0);
    if (up == 0 && lo == 0) return {};
    if (up > 0 && std::abs(up + lo) < 1e-12) return "\xC2\xB1" + formatNumber(up, DEV_DECIMALS) + " %";
    std::string s;
    if (up > 0) s += "+" + formatNumber(up, DEV_DECIMALS) + " %";
    if (lo < 0) s += std::string(s.empty() ? "" : " ") + "\xE2\x88\x92" + formatNumber(-lo, DEV_DECIMALS) + " %";
    return s;
}

std::string roughnessLead(const Json& r) {
    const std::string basis = r.contains("basis") && r["basis"].is_number() ? formatNumber(r["basis"].get<double>(), ROUGHNESS_DECIMALS) + "/" : "";
    const std::string p = r.value("parameter", std::string());
    return basis + (p == "tp" ? "t" + formatNumber(r.value("level", 0.0), DEV_DECIMALS) : p) + " ";
}

int moreOrder(const std::string& p) { return p == "Sm" ? 0 : p == "S" ? 1 : 2; }
}

std::vector<RoughnessRow> roughnessRows(const Json& a) {
    std::vector<RoughnessRow> rows;
    if (!a.contains("parameter") || !a.contains("value")) return rows;
    std::string v = formatNumber(a["value"].get<double>(), ROUGHNESS_DECIMALS);
    if (a.value("limit", std::string()) == "min") v += " min";
    v += roughnessDeviationText(a);
    rows.push_back({roughnessLead(a), v});
    if (a.contains("valueMin")) rows.push_back({"", formatNumber(a["valueMin"].get<double>(), ROUGHNESS_DECIMALS)});
    if (a.contains("more") && a["more"].is_array()) {
        std::vector<Json> more(a["more"].begin(), a["more"].end());
        std::stable_sort(more.begin(), more.end(), [](const Json& x, const Json& y) {
            return moreOrder(x.value("parameter", std::string())) < moreOrder(y.value("parameter", std::string()));
        });
        for (const auto& m : more) rows.push_back({roughnessLead(m), formatNumber(m.value("value", 0.0), ROUGHNESS_DECIMALS)});
    }
    return rows;
}

std::string roughnessText(const Json& a) {
    const auto rows = roughnessRows(a);
    std::string s;
    for (size_t i = 0; i < rows.size(); ++i) {
        if (i == 1 && rows[i].lead.empty()) s += "\xE2\x80\xA6";
        else if (i > 0) s += "; ";
        s += rows[i].lead + rows[i].value;
    }
    return s;
}

std::string roughnessFieldsViolation(const Json& a) {
    const bool p = a.contains("parameter") && a.contains("value");
    const bool dev = a.contains("devUpper") || a.contains("devLower");
    if (a.contains("limit") && (!p || a.value("limit", std::string()) != "min" || a.contains("valueMin") || dev)) return "limit";
    if (a.contains("valueMin")) {
        if (!p || dev || !a["valueMin"].is_number() || !(a["valueMin"].get<double>() > 0) ||
            !(a["valueMin"].get<double>() < a["value"].get<double>()))
            return "valueMin";
    }
    if (a.contains("devUpper") && (!p || !a["devUpper"].is_number() || !(a["devUpper"].get<double>() > 0))) return "devUpper";
    if (a.contains("devLower") && (!p || !a["devLower"].is_number() || !(a["devLower"].get<double>() < 0))) return "devLower";
    if (a.contains("more")) {
        if (!p || !a["more"].is_array() || a["more"].empty()) return "more";
        std::set<std::string> seen;
        for (const auto& m : a["more"]) {
            if (!m.is_object()) return "more";
            const std::string mp = m.value("parameter", std::string());
            if ((mp != "Sm" && mp != "S" && mp != "tp") || !seen.insert(mp).second) return "more";
            if (!m.contains("value") || !m["value"].is_number() || !(m["value"].get<double>() > 0)) return "more";
            if (m.contains("basis") && (!m["basis"].is_number() || !(m["basis"].get<double>() > 0))) return "more";
            const bool lv = m.contains("level") && m["level"].is_number() && m["level"].get<double>() > 0 && m["level"].get<double>() < 100;
            if ((mp == "tp") != lv || (mp != "tp" && m.contains("level"))) return "more";
            if (mp == "tp" && !(m["value"].get<double>() <= 100)) return "more";
        }
    }
    return {};
}

std::vector<std::string> frameValueRows(const Json& a) {
    const std::string zone = a.value("zone", std::string());
    std::string s = a.value("diameter", false) ? "⌀"
                    : zone == "radius"         ? "R"
                    : zone == "T"              ? "T"
                    : zone == "T/2"            ? "T/2 "
                    : zone == "sphereDiameter" ? "сфера ⌀"
                    : zone == "sphereRadius"   ? "сфера R"
                                               : "";
    if (a.contains("value")) s += formatNumber(a["value"].get<double>(), DEV_DECIMALS);
    std::string per;
    if (a.contains("perLength")) {
        per = "/" + formatNumber(a["perLength"].get<double>(), DEV_DECIMALS);
        if (a.contains("perWidth")) per += "×" + formatNumber(a["perWidth"].get<double>(), DEV_DECIMALS);
    }
    if (per.empty()) return {s};
    if (a.contains("perValue")) return {s, formatNumber(a["perValue"].get<double>(), DEV_DECIMALS) + per};
    return {s + per};
}

namespace {

std::optional<size_t> cellCount(const Json& n) {
    if (!isIntegral(n) || n.get<long long>() < 1) return std::nullopt;
    return size_t(n.get<long long>());
}

}

std::vector<std::vector<DatumRef>> datumCells(const Json& a) {
    std::vector<std::vector<DatumRef>> cells;
    if (!a.contains("datums") || !a["datums"].is_array()) return cells;
    std::vector<DatumRef> refs;
    for (size_t i = 0; i < a["datums"].size(); ++i) {
        DatumRef r;
        r.letter = a["datums"][i].get<std::string>();
        if (a.contains("datumMaterial") && a["datumMaterial"].is_array() && i < a["datumMaterial"].size() && a["datumMaterial"][i].is_string())
            r.material = a["datumMaterial"][i].get<std::string>();
        refs.push_back(std::move(r));
    }
    std::vector<size_t> sizes;
    if (a.contains("datumCells") && a["datumCells"].is_array())
        for (const auto& n : a["datumCells"])
            if (const auto c = cellCount(n)) sizes.push_back(*c);
    size_t used = 0;
    for (size_t n : sizes) used += n;
    if (sizes.empty() || used != refs.size()) sizes.assign(refs.size(), 1);
    size_t at = 0;
    for (size_t n : sizes) {
        cells.emplace_back(refs.begin() + long(at), refs.begin() + long(at + n));
        at += n;
    }
    return cells;
}

std::string datumCellText(const std::vector<DatumRef>& cell) {
    std::string s;
    for (const auto& r : cell) {
        s += r.letter;
        if (r.material == "M") s += "\xE2\x93\x82";
        if (r.material == "L") s += "\xE2\x93\x81";
    }
    return s;
}

std::string datumFieldsViolation(const Json& a) {
    const size_t n = a.contains("datums") && a["datums"].is_array() ? a["datums"].size() : 0;
    if (a.contains("datumCells")) {
        if (!n || !a["datumCells"].is_array() || a["datumCells"].empty() || a["datumCells"].size() >= n) return "datumCells";
        size_t sum = 0;
        for (const auto& c : a["datumCells"]) {
            const auto k = cellCount(c);
            if (!k) return "datumCells";
            sum += *k;
        }
        if (sum != n) return "datumCells";
    }
    if (a.contains("datumMaterial")) {
        if (!n || !a["datumMaterial"].is_array() || a["datumMaterial"].size() != n) return "datumMaterial";
        bool any = false;
        for (const auto& m : a["datumMaterial"]) {
            if (!m.is_string() || (m != "" && m != "M" && m != "L")) return "datumMaterial";
            any = any || m != "";
        }
        if (!any) return "datumMaterial";
    }
    return {};
}

std::string frameValueText(const Json& a) {
    const auto rows = frameValueRows(a);
    std::string t = rows.size() == 1 ? rows[0] : rows[0] + " " + rows[1];
    if (a.contains("projected") && a["projected"].is_number()) t += " \xE2\x93\x85 " + formatNumber(a["projected"].get<double>(), SIZE_DECIMALS);
    return t;
}

Glyph characteristicGlyph(const std::string& c) {
    Glyph g;
    auto line = [&](double x0, double y0, double x1, double y1) { g.polylines.push_back({Point2(x0, y0), Point2(x1, y1)}); };
    auto circle = [&](double x, double y, double r) { g.circles.push_back({Point2(x, y), r}); };
    auto head = [&](double x0, double y0, double x1, double y1, double x2, double y2) {
        g.filled.push_back({Point2(x0, y0), Point2(x1, y1), Point2(x2, y2)});
    };
    if (c == "straightness") line(0.15, 0.5, 0.85, 0.5);
    else if (c == "flatness")
        g.polylines.push_back({Point2(0.1, 0.3), Point2(0.7, 0.3), Point2(0.9, 0.7), Point2(0.3, 0.7), Point2(0.1, 0.3)});
    else if (c == "roundness") circle(0.5, 0.5, 0.32);
    else if (c == "cylindricity") {
        circle(0.5, 0.5, 0.25);
        line(0.15, 0.15, 0.45, 0.85), line(0.55, 0.15, 0.85, 0.85);
    } else if (c == "parallelism") {
        line(0.25, 0.15, 0.5, 0.85), line(0.5, 0.15, 0.75, 0.85);
    } else if (c == "perpendicularity") {
        line(0.5, 0.2, 0.5, 0.8), line(0.15, 0.2, 0.85, 0.2);
    } else if (c == "angularity") {
        line(0.15, 0.2, 0.85, 0.2), line(0.15, 0.2, 0.75, 0.7);
    } else if (c == "position") {
        circle(0.5, 0.5, 0.28);
        line(0.5, 0.1, 0.5, 0.9), line(0.1, 0.5, 0.9, 0.5);
    } else if (c == "coaxiality") {
        circle(0.5, 0.5, 0.18), circle(0.5, 0.5, 0.35);
    } else if (c == "symmetry") {
        line(0.1, 0.5, 0.9, 0.5), line(0.25, 0.3, 0.75, 0.3), line(0.25, 0.7, 0.75, 0.7);
    } else if (c == "longitudinalProfile") {
        line(0.15, 0.35, 0.85, 0.35), line(0.15, 0.65, 0.85, 0.65);
    } else if (c == "axesIntersection") {
        line(0.2, 0.2, 0.8, 0.8), line(0.2, 0.8, 0.8, 0.2);
    } else if (c == "parallelismFlatness" || c == "perpendicularityFlatness" || c == "angularityFlatness") {
        g = characteristicGlyph(c.substr(0, c.size() - 8));
        Glyph f = characteristicGlyph("flatness");
        for (auto& pl : f.polylines) {
            for (auto& q : pl) q.x() += 1;
            g.polylines.push_back(pl);
        }
    } else if (c == "radialRunout" || c == "axialRunout" || c == "directionRunout") {
        line(0.25, 0.15, 0.75, 0.85);
        head(0.75, 0.85, 0.58, 0.78, 0.7, 0.64);
    } else if (c == "totalRadialRunout" || c == "totalAxialRunout") {
        line(0.15, 0.15, 0.55, 0.85), line(0.45, 0.15, 0.85, 0.85), line(0.15, 0.15, 0.45, 0.15);
        head(0.55, 0.85, 0.38, 0.78, 0.5, 0.64);
        head(0.85, 0.85, 0.68, 0.78, 0.8, 0.64);
    } else if (c == "lineProfile" || c == "surfaceProfile") {
        std::vector<Point2> arc;
        for (int i = 0; i <= 16; ++i) {
            const double t = std::numbers::pi * double(i) / 16;
            arc.push_back(Point2(0.5 + 0.35 * std::cos(t), 0.3 + 0.35 * std::sin(t)));
        }
        if (c == "surfaceProfile") arc.push_back(arc.front());
        g.polylines.push_back(std::move(arc));
    }
    return g;
}

double roughnessLongLeg(int rows) { return ROUGHNESS_LONG_H + ROUGHNESS_ROW_STEP * double(std::max(rows, 1) - 1); }

Glyph roughnessGlyph(const std::string& sign, double textWidth, bool shelf, int rows) {
    Glyph g;
    const double h = ROUGHNESS_SHORT_H, H = roughnessLongLeg(rows), xl = ROUGHNESS_SHORT_LEG_X;
    const double xr = rows <= 1 ? ROUGHNESS_LONG_LEG_X : H / std::tan(ROUGHNESS_LEG_DEG * std::numbers::pi / 180);
    g.polylines.push_back({Point2(xl, h), Point2(0, 0), Point2(xr, H)});
    if (sign == "removal") g.polylines.push_back({Point2(xl, h), Point2(-xl, h)});
    if (sign == "noRemoval") g.circles.push_back({Point2(0, 0.667 * h), 0.333 * h});
    if (shelf) g.polylines.push_back({Point2(xr, H), Point2(xr + textWidth + ROUGHNESS_SHELF_PAD, H)});
    return g;
}

Result<std::optional<Json>> parseToleranceText(const std::string& text, bool angular) {
    Error bad("PMI_FIELD_SYNTAX");
    bad.with("name", text);
    std::string t;
    for (size_t i = 0; i < text.size();) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (text.compare(i, 3, "\xE2\x88\x92") == 0) t += '-', i += 3;
        else if (text.compare(i, 2, "\xC2\xB1") == 0) t += '~', i += 2;
        else if (angular && text.compare(i, 2, "\xC2\xB0") == 0) t += 'd', i += 2;
        else if (angular && text.compare(i, 3, "\xE2\x80\xB2") == 0) t += 'm', i += 3;
        else if (angular && text.compare(i, 3, "\xE2\x80\xB3") == 0) t += 's', i += 3;
        else if (angular && c == '\'') t += 'm', ++i;
        else if (angular && c == '"') t += 's', ++i;
        else if (std::isspace(c)) ++i;
        else t += c == ',' ? '.' : char(c), ++i;
    }
    if (t.empty()) return std::optional<Json>();
    if (t.rfind("+-", 0) == 0 || t.rfind("-+", 0) == 0) t = "~" + t.substr(2);
    static const std::regex num(R"(^([+\-~]?)(\d+(\.\d*)?|\.\d+)$)");
    static const std::regex dms(R"(^([+\-~]?)(?:(\d+(?:\.\d*)?)d)?(?:(\d+(?:\.\d*)?)m)?(?:(\d+(?:\.\d*)?)s)?$)");
    auto number = [&](const std::string& s, char& sign, double& v) {
        std::smatch m;
        if (angular && std::regex_match(s, m, dms) && (m[2].length() || m[3].length() || m[4].length())) {
            sign = m[1].length() ? m[1].str()[0] : 0;
            v = 0;
            const double scale[] = {1, 60, 3600};
            for (int k = 0; k < 3; ++k)
                if (m[size_t(k + 2)].length()) v += parseDoublePrefix(m[size_t(k + 2)].str()).value_or(0) / scale[k];
            return true;
        }
        if (!std::regex_match(s, m, num)) return false;
        sign = m[1].length() ? m[1].str()[0] : 0;
        v = parseDoublePrefix(m[2].str()).value_or(0);
        return true;
    };
    if (angular) {
        static const std::regex at(R"(^([+\-]?)[Aa][Tt](\d{1,2})(\(.*\))?$)");
        std::smatch m;
        if (std::regex_match(t, m, at)) {
            const int n = std::stoi(m[2].str());
            if (n < 1 || n > 17) return bad;
            Json j = {{"angleClass", n}};
            if (m[1].length()) j["angleLayout"] = m[1].str() == "+" ? "plus" : "minus";
            return std::optional<Json>(j);
        }
    }
    {
        static const std::regex zone(R"(^([A-Za-z]{1,2}\d{1,2})(\(.*\))?$)");
        std::smatch m;
        if (std::regex_match(t, m, zone)) {
            if (angular || !parseField(m[1].str())) return bad;
            Json j = {{"field", m[1].str()}};
            if (m[2].length()) j["showDeviations"] = true;
            return std::optional<Json>(j);
        }
    }
    char s1 = 0, s2 = 0;
    double v1 = 0, v2 = 0;
    const size_t slash = t.find('/');
    if (slash == std::string::npos) {
        if (!number(t, s1, v1) || !(v1 > 0)) return bad;
        Json j;
        if (s1 == '+') j = {{"upper", v1}, {"lower", 0.0}};
        else if (s1 == '-') j = {{"upper", 0.0}, {"lower", -v1}};
        else j = {{"upper", v1}, {"lower", -v1}};
        return std::optional<Json>(j);
    }
    if (!number(t.substr(0, slash), s1, v1) || !number(t.substr(slash + 1), s2, v2) || s1 == '~' || s2 == '~') return bad;
    const double up = s1 == '-' ? -v1 : v1, lo = s2 == '-' ? -v2 : v2;
    if (!(up > lo)) return bad;
    return std::optional<Json>(Json{{"upper", up}, {"lower", lo}});
}

}
