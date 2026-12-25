// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "doc/undo.h"
#include "doc/document.h"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <iterator>

namespace construe::doc {

namespace {
void stressRealloc([[maybe_unused]] std::vector<Snapshot>& v) {
#ifdef CONSTRUE_UNDO_STRESS
    std::vector<Snapshot> moved(std::make_move_iterator(v.begin()), std::make_move_iterator(v.end()));
    for (auto& s : moved) s.document = std::make_shared<const Document>(*s.document);
    v.swap(moved);
#endif
}
}

Snapshot::Snapshot(Document d, std::string label, std::optional<std::string> editSketch, std::string labelName)
    : Snapshot(std::make_shared<const Document>(std::move(d)), std::move(label), std::move(editSketch), std::move(labelName)) {}
Snapshot::Snapshot(DocumentPtr d, std::string label, std::optional<std::string> editSketch, std::string labelName)
    : document(std::move(d)), label(std::move(label)), editSketch(std::move(editSketch)), labelName(std::move(labelName)) {}

struct UndoStack::Impl {
    std::vector<Snapshot> snapshots_;
    size_t index_ = 0;
    std::optional<size_t> saved_;
};

UndoStack::UndoStack(Snapshot initial) : p_(std::make_unique<Impl>()) {
    p_->snapshots_.push_back(std::move(initial));
    p_->saved_ = 0;
}
UndoStack::UndoStack(const UndoStack& o) : p_(std::make_unique<Impl>(*o.p_)) {}
UndoStack::UndoStack(UndoStack&& o) noexcept = default;
UndoStack& UndoStack::operator=(const UndoStack& o) {
    if (this != &o) p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
UndoStack& UndoStack::operator=(UndoStack&& o) noexcept = default;
UndoStack::~UndoStack() = default;

const Snapshot& UndoStack::current() const { return p_->snapshots_[p_->index_]; }
const DocumentPtr& UndoStack::currentDocument() const { return p_->snapshots_[p_->index_].document; }
bool UndoStack::canUndo() const { return p_->index_ > 0; }
bool UndoStack::canRedo() const { return p_->index_ + 1 < p_->snapshots_.size(); }
std::string UndoStack::undoLabel() const { return canUndo() ? p_->snapshots_[p_->index_].label : std::string(); }
std::string UndoStack::undoLabelName() const { return canUndo() ? p_->snapshots_[p_->index_].labelName : std::string(); }
std::string UndoStack::redoLabel() const { return canRedo() ? p_->snapshots_[p_->index_ + 1].label : std::string(); }
std::string UndoStack::redoLabelName() const { return canRedo() ? p_->snapshots_[p_->index_ + 1].labelName : std::string(); }
void UndoStack::markSaved() { p_->saved_ = p_->index_; }
void UndoStack::markUnsaved() { p_->saved_.reset(); }
bool UndoStack::modified() const { return !p_->saved_ || *p_->saved_ != p_->index_; }
size_t UndoStack::size() const { return p_->snapshots_.size(); }
size_t UndoStack::index() const { return p_->index_; }

void UndoStack::push(Snapshot s) {
    if (s.editElement.empty()) s.editElement = s.document->activeElement();
    if (p_->saved_ && *p_->saved_ > p_->index_) p_->saved_.reset();
    p_->snapshots_.erase(p_->snapshots_.begin() + std::ptrdiff_t(p_->index_ + 1), p_->snapshots_.end());
    p_->snapshots_.push_back(std::move(s));
    p_->index_ = p_->snapshots_.size() - 1;
    if (p_->snapshots_.size() > UNDO_DEPTH) {
        p_->snapshots_.erase(p_->snapshots_.begin());
        --p_->index_;
        if (p_->saved_) {
            if (*p_->saved_ == 0) p_->saved_.reset();
            else --*p_->saved_;
        }
    }
    stressRealloc(p_->snapshots_);
}

void UndoStack::replaceCurrent(Snapshot s) {
    if (s.editElement.empty()) s.editElement = s.document->activeElement();
    p_->snapshots_[p_->index_] = std::move(s);
    if (p_->saved_ && *p_->saved_ == p_->index_) p_->saved_.reset();
    stressRealloc(p_->snapshots_);
}

void UndoStack::replaceCurrentService(Document d) {
    p_->snapshots_[p_->index_].document = std::make_shared<const Document>(std::move(d));
    stressRealloc(p_->snapshots_);
}

void UndoStack::rewriteAll(const std::function<bool(Document&)>& f) {
    for (auto& snap : p_->snapshots_) {
        Document d = *snap.document;
        if (f(d)) snap.document = std::make_shared<const Document>(std::move(d));
    }
    stressRealloc(p_->snapshots_);
}

bool UndoStack::dropCurrent() {
    if (p_->index_ == 0 || p_->index_ + 1 != p_->snapshots_.size()) return false;
    if (p_->saved_ && *p_->saved_ == p_->index_) p_->saved_.reset();
    p_->snapshots_.pop_back();
    --p_->index_;
    stressRealloc(p_->snapshots_);
    return true;
}

bool UndoStack::mergeLast(const std::string& label, const std::string& labelName) {
    if (p_->index_ < 2) return false;
    p_->snapshots_.erase(p_->snapshots_.begin() + long(p_->index_) + 1, p_->snapshots_.end());
    Snapshot merged = p_->snapshots_[p_->index_];
    merged.label = label;
    merged.labelName = labelName;
    merged.editElement = p_->snapshots_[p_->index_ - 1].editElement.empty() ? merged.editElement : p_->snapshots_[p_->index_ - 1].editElement;
    if (p_->saved_ && *p_->saved_ == p_->index_) p_->saved_ = p_->index_ - 1;
    else if (p_->saved_ && *p_->saved_ == p_->index_ - 1) p_->saved_.reset();
    p_->snapshots_[p_->index_ - 1] = std::move(merged);
    p_->snapshots_.pop_back();
    --p_->index_;
    stressRealloc(p_->snapshots_);
    return true;
}

void UndoStack::setCurrentActiveElement(const std::string& id) {
    DocumentPtr& d = p_->snapshots_[p_->index_].document;
    if (d->activeElement() == id) return;
    auto changed = std::make_shared<Document>(*d);
    changed->activeElement() = id;
    d = std::move(changed);
    stressRealloc(p_->snapshots_);
}

bool UndoStack::undo() {
    if (!canUndo()) return false;
    --p_->index_;
    return true;
}

bool UndoStack::redo() {
    if (!canRedo()) return false;
    ++p_->index_;
    const std::string& el = p_->snapshots_[p_->index_].editElement;
    if (!el.empty() && p_->snapshots_[p_->index_].document->elementIndex(el) >= 0) setCurrentActiveElement(std::string(el));
    return true;
}

}
