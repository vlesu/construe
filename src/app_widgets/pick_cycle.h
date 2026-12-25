// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"
#include "app_widgets/pick_target.h"
#include "app_widgets/theme.h"

#include <QPoint>

#include <optional>
#include <string>
#include <vector>

namespace construe::app {

struct CycleStep {
    int index = 0;
    bool cycled = false;
};
CONSTRUE_APP_WIDGETS_API CycleStep cycleStep(bool samePoint, bool alt, int prevIndex, int count);

template <class T>
class PickCycle {
public:
    struct Step {
        std::optional<T> pick;
        int index = 0;
        int count = 0;
        bool cycled = false;
        std::optional<T> previous;
    };

    bool samePoint(const QPoint& pos, const std::vector<T>& c) const {
        return !cands_.empty() && (pos - pos_).manhattanLength() <= PICK_CYCLE_SAME_POINT_PX && c == cands_;
    }

    Step click(const QPoint& pos, std::vector<T> c, bool cont, bool alt) {
        Step s;
        s.count = int(c.size());
        const CycleStep st = cycleStep(cont, alt, index_, s.count);
        if (st.cycled && cont) s.previous = c[size_t(index_)];
        index_ = st.cycled ? st.index : 0;
        pos_ = pos;
        cands_ = std::move(c);
        s.cycled = st.cycled;
        s.index = index_;
        if (!cands_.empty()) s.pick = cands_[size_t(index_)];
        return s;
    }

    void chose(const QPoint& pos, std::vector<T> c, int index) {
        pos_ = pos;
        cands_ = std::move(c);
        index_ = index;
    }

    void reset() {
        cands_.clear();
        index_ = 0;
    }

private:
    QPoint pos_;
    std::vector<T> cands_;
    int index_ = 0;
};

CONSTRUE_APP_WIDGETS_API int tabStep(int index, int count, bool back);

inline constexpr const char* INSTANCE_LEVEL_NAME = "instance";
CONSTRUE_APP_WIDGETS_API PickTarget instanceLevel(const std::string& path);
CONSTRUE_APP_WIDGETS_API bool isInstanceLevel(const PickTarget& t);
CONSTRUE_APP_WIDGETS_API std::vector<std::string> instanceLevelsOf(const std::string& body);

}
