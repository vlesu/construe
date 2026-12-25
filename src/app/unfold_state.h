// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <optional>
#include <string>

namespace construe::app {

class UnfoldState {
public:
    bool shown(const std::string& active) const { return part_ && *part_ == active; }
    void toggle(const std::string& active) {
        if (shown(active)) part_.reset();
        else part_ = active;
    }
    bool settle(const std::string& active, bool partMode, bool sheetBody) {
        if (!part_ || (*part_ == active && (sheetBody || !partMode))) return false;
        part_.reset();
        return true;
    }
    bool reset() {
        const bool was = part_.has_value();
        part_.reset();
        return was;
    }

private:
    std::optional<std::string> part_;
};

}
