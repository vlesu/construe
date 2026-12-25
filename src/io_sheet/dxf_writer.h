// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/math.h"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace construe::exchange::dxf {

std::string num(double x, int digits = 6);
std::vector<char32_t> codePoints(std::string_view s);
std::string text(const std::string& utf8);
std::string degrees(double rad);
double sweep(double a0, double a1);

class Writer {
public:
    explicit Writer(unsigned& next) : next_(next) {}
    void pair(int code, std::string_view v);
    void number(int code, double x) { pair(code, num(x)); }
    void integer(int code, long long v) { pair(code, std::to_string(v)); }
    void point(int code, const Point2& p, bool z = true);
    std::string handle(int code = 5);
    std::string& str() { return s_; }

private:
    std::string s_;
    unsigned& next_;
};

struct Linetype {
    std::string name, description;
    std::vector<double> dash;
};
struct Layer {
    std::string name;
    int color = 7;
    std::string linetype = "Continuous";
    bool off = false;
};
struct Style {
    std::string name, file;
};
struct Tables {
    std::vector<Linetype> linetypes;
    std::vector<Layer> layers;
    std::vector<Style> styles;
};

class File;
struct PaperSpace {
    std::string layoutName = "Sheet";
    std::string blockName;
    std::function<void(File&)> writeBlock;
};

class File {
public:
    File(double width, double height, const Tables& tables, const PaperSpace* paper = nullptr);
    void entity(const char* type, const std::string& layer);
    Writer& w() { return w_; }
    std::string finish();

private:
    void mainViewport();
    unsigned next_ = 1;
    Writer w_{next_};
    std::string modelSpace_, paperSpace_, owner_;
    std::string viewport_;
    bool paper_ = false;
    bool inBlock_ = false;
    double width_ = 0, height_ = 0;
    std::string layoutName_;
};

}

namespace construe::io {
namespace dxf = construe::exchange::dxf;
}
