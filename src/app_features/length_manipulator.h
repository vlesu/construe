// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/math.h"

#include <QString>

#include <optional>

namespace construe::app {

class LengthManipulatorSource {
public:
    virtual ~LengthManipulatorSource() = default;
    struct Axis {
        Point3 base;
        Vec3 dir;
    };
    virtual std::optional<Axis> manipulatorAxis() const = 0;
    virtual std::optional<double> manipulatorValueMm() const = 0;
    virtual QString manipulatorText() const = 0;
    virtual bool manipulatorFlip() const = 0;
    virtual void setFromManipulator(double v0, bool flip0, double along) = 0;
    virtual void restoreManipulator(const QString& text, bool flip) = 0;
    virtual double manipulatorScale() const { return 1; }
    virtual bool manipulatorAngular() const { return false; }
};

}
