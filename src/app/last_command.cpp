// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/last_command.h"

#include "app_widgets/command_registry.h"
#include "app_widgets/messages.h"

#include <string>

namespace construe::app {

namespace {

constexpr std::string_view EXCLUDED_PLACES[] = {
    "над лентой слева", "над лентой справа", "угол вида", "только клавиша", "меню ribbon_isoView",
    "меню ribbon_displayStyle", "меню ribbon_newPart", "главное меню ▸ Правка", "главное меню ▸ Вид", "главное меню ▸ Справка"};
constexpr std::string_view FILE_MENU = "главное меню ▸ Файл";
constexpr std::string_view EXCLUDED_NAMES[] = {"ribbon_exitSketch", "actionRepeatLast"};

}

bool repeatableCommand(std::string_view object) {
    const CommandSpec* c = commandSpec(object);
    if (!c || std::string_view(c->object).ends_with('*')) return false;
    for (std::string_view n : EXCLUDED_NAMES)
        if (object == n) return false;
    const std::string_view place = c->place;
    if (place.starts_with(FILE_MENU)) return false;
    for (std::string_view p : EXCLUDED_PLACES)
        if (place == p) return false;
    return true;
}

void LastCommand::note(const QString& object) {
    if (repeatableCommand(object.toStdString())) object_ = object;
}

QString LastCommand::title() const {
    const CommandSpec* c = has() ? commandSpec(object_.toStdString()) : nullptr;
    return c ? commandFullTitle(*c) : QString();
}

QString LastCommand::menuText() const {
    return has() ? text("ui.main.repeatCommand", {{"name", title()}}) : text("ui.main.repeatNone");
}

}
