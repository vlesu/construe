// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include <array>
#include <vector>

namespace construe::app {

inline const std::vector<std::array<const char*, 3>>& hotkeyTable() {
    static const std::vector<std::array<const char*, 3>> t = {
        {"Ctrl+N", "Новый", "глобально"},
        {"Ctrl+O", "Открыть…", "глобально"},
        {"Ctrl+S", "Сохранить", "глобально"},
        {"Ctrl+Shift+S", "Сохранить как…", "глобально"},
        {"Ctrl+Z", "Отменить", "глобально, кроме режимов с панелью (фича, экспорт, импорт, настройки, разрез, сопряжение и др.)"},
        {"Ctrl+Y, Ctrl+Shift+Z", "Повторить", "глобально, кроме режимов с панелью (фича, экспорт, импорт, настройки, разрез, сопряжение и др.)"},
        {"Ctrl+Q", "Перестроить", "глобально"},
        {"Ctrl+1 … Ctrl+8", "стандартные виды / Нормально к", "глобально"},
        {"Пробел", "Меню видов у курсора", "вид"},
        {"Ctrl+9", "Перспектива / ортогональная проекция", "глобально"},
        {"Ctrl+K", "Командный поиск", "глобально"},
        {"S", "Командный поиск у курсора", "вид/дерево"},
        {"F1", "Справка по текущей команде", "глобально"},
        {"G", "Уточнить выбор — список объектов под курсором", "вид"},
        {"Tab / Shift+Tab", "перебор объектов под курсором, щелчок — выбрать подсвеченный; при варианте набора, ждущем «Да», — другой вариант", "вид"},
        {"F", "Вписать", "вид/дерево"},
        {"Z / Shift+Z", "Отдалить / Приблизить", "вид/дерево"},
        {"стрелки, Shift+стрелки, Ctrl+стрелки, Alt+←/→", "поворот / поворот 90° / панорама / поворот в плоскости экрана", "вид"},
        {"Del", "Удалить выделенное", "вид/дерево"},
        {"F2", "Переименовать", "дерево"},
        {"Esc", "лестница Esc", "глобально"},
        {"Enter", "OK (в панели); как двойной щелчок (в дереве)", "по месту"},
        {"Ctrl+Enter", "OK панели / Выйти из эскиза", "режимы с ✓ / Sketch"},
        {"Ctrl+A", "Выделить всё", "Sketch"},
        {"Shift+S", "Эскиз", "Part"},
        {"Shift+E", "Выдавливание", "Part"},
        {"Shift+W", "Вращение", "Part"},
        {"Shift+F", "Скругление", "Part"},
        {"Shift+C", "Фаска", "Part"},
        {"P", "Точка", "Sketch"},
        {"L", "Отрезок", "Sketch"},
        {"R / Shift+R", "Прямоугольник по углам / от центра", "Sketch"},
        {"C", "Окружность", "Sketch"},
        {"A / Shift+A", "Дуга по 3 точкам / центр-начало-конец", "Sketch"},
        {"T", "Касательная дуга (в цепочке отрезков — следующий сегмент дугой)", "Sketch"},
        {"M", "Обрезка", "Sketch"},
        {"U", "Проекция рёбер и вершин тела", "Sketch"},
        {"Q", "Конструктивная", "Sketch"},
        {"D", "Размер", "Sketch"},
        {"Shift+D", "Диаметр / радиус от оси у выделенного размера, к которому он применим", "Sketch"},
        {"I, H, V, Shift+L, Shift+T, N, E, O, Shift+M, Y, X", "ограничения", "Sketch"},
        {"Shift+C", "Показать/скрыть ограничения", "Sketch"},
        {"Ctrl+A", "Выделить всё", "лист чертежа"},
        {"Ctrl+C", "Копировать выделенные объекты", "дерево проекта"},
        {"Ctrl+V", "Вставить объекты из буфера обмена", "дерево проекта"},
        {"Enter", "Повторить последнюю команду", "вид, режим Part"},
    };
    return t;
}

inline const std::vector<std::array<const char*, 3>>& hotkeyTableKeys() {
    static const std::vector<std::array<const char*, 3>> t = {
        {"hotkey.53b354c3", "hotkey.c922a346", "hotkey.a6a3a7c6"},
        {"hotkey.24b46455", "hotkey.49922e4c", "hotkey.a6a3a7c6"},
        {"hotkey.30b5381a", "hotkey.e3dd266e", "hotkey.a6a3a7c6"},
        {"hotkey.353b255e", "hotkey.8a10ab92", "hotkey.a6a3a7c6"},
        {"hotkey.496980be", "hotkey.4745b2e3", "hotkey.74618264"},
        {"hotkey.f8b14019", "hotkey.e9bed921", "hotkey.74618264"},
        {"hotkey.debb5936", "hotkey.ea06a880", "hotkey.a6a3a7c6"},
        {"hotkey.34fb6f7d", "hotkey.8afda1ac", "hotkey.a6a3a7c6"},
        {"hotkey.ca84473a", "hotkey.dfb3bf55", "hotkey.69d64243"},
        {"hotkey.9dd2b05c", "hotkey.86e8e540", "hotkey.a6a3a7c6"},
        {"hotkey.23d9a04c", "hotkey.39b99a18", "hotkey.a6a3a7c6"},
        {"hotkey.2060efc3", "hotkey.76eb495d", "hotkey.a6a6fc34"},
        {"hotkey.b624fa46", "hotkey.06b9c3bc", "hotkey.a6a3a7c6"},
        {"hotkey.3aba3bbe", "hotkey.bc40f93e", "hotkey.69d64243"},
        {"hotkey.a99fb1c7", "hotkey.5b3bd281", "hotkey.69d64243"},
        {"hotkey.4dbd0b28", "hotkey.dbcb90e3", "hotkey.a6a6fc34"},
        {"hotkey.c8365e49", "hotkey.93ed8803", "hotkey.a6a6fc34"},
        {"hotkey.a01818e1", "hotkey.e076ff8c", "hotkey.69d64243"},
        {"hotkey.d45c4e9f", "hotkey.aea834ad", "hotkey.a6a6fc34"},
        {"hotkey.2f2dabfc", "hotkey.93c8d1f9", "hotkey.500e3b51"},
        {"hotkey.59b98cee", "hotkey.8c12fefa", "hotkey.a6a3a7c6"},
        {"hotkey.78b1ef6a", "hotkey.e63603cb", "hotkey.9b61d420"},
        {"hotkey.4ad31bf2", "hotkey.9006ef31", "hotkey.6cc7357f"},
        {"hotkey.c30c4952", "hotkey.4a8b5d79", "hotkey.87838b15"},
        {"hotkey.3673212b", "hotkey.3ccbecdb", "hotkey.e93ddff8"},
        {"hotkey.c2a7947a", "hotkey.972bd871", "hotkey.e93ddff8"},
        {"hotkey.311ee532", "hotkey.63601b0e", "hotkey.e93ddff8"},
        {"hotkey.5baec5c0", "hotkey.5700edf0", "hotkey.e93ddff8"},
        {"hotkey.2bc4314f", "hotkey.d29bef07", "hotkey.e93ddff8"},
        {"hotkey.b969be79", "hotkey.7efe1870", "hotkey.87838b15"},
        {"hotkey.ad68e236", "hotkey.22cbe81e", "hotkey.87838b15"},
        {"hotkey.7c2e373e", "hotkey.a9360483", "hotkey.87838b15"},
        {"hotkey.3dd7ffa7", "hotkey.59c08f5a", "hotkey.87838b15"},
        {"hotkey.cf84d42a", "hotkey.e40f43dd", "hotkey.87838b15"},
        {"hotkey.be047a60", "hotkey.491b54f0", "hotkey.87838b15"},
        {"hotkey.da6fd2a0", "hotkey.ef3ac8ae", "hotkey.87838b15"},
        {"hotkey.c9034af6", "hotkey.4fcfcc71", "hotkey.87838b15"},
        {"hotkey.ce6e8eef", "hotkey.d36bc5c2", "hotkey.87838b15"},
        {"hotkey.a3b36a04", "hotkey.75fd0a0b", "hotkey.87838b15"},
        {"hotkey.b5a0a4ec", "hotkey.3cac7413", "hotkey.87838b15"},
        {"hotkey.2a94ceee", "hotkey.bb2cb1d1", "hotkey.87838b15"},
        {"hotkey.2bc4314f", "hotkey.b8828a65", "hotkey.87838b15"},
        {"hotkey.c30c4952", "hotkey.4a8b5d79", "hotkey.96c05fd3"},
        {"hotkey.2d02287e", "hotkey.5787b605", "hotkey.0b4ab76e"},
        {"hotkey.40dfcc95", "hotkey.569671b1", "hotkey.0b4ab76e"},
        {"hotkey.78b1ef6a", "hotkey.cfd233ea", "hotkey.efedf1c4"},
    };
    return t;
}

}
