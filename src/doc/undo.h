// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "doc/doc_export.h"
#include "doc/types.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace construe::doc {

inline constexpr size_t UNDO_DEPTH = 200;

struct CONSTRUE_DOC_API Snapshot {
    DocumentPtr document;
    std::string label;
    std::optional<std::string> editSketch;
    std::string labelName;
    std::string editElement;

    Snapshot(Document d, std::string label, std::optional<std::string> editSketch, std::string labelName = {});
    Snapshot(DocumentPtr d, std::string label, std::optional<std::string> editSketch, std::string labelName = {});
};

class CONSTRUE_DOC_API UndoStack {
public:
    explicit UndoStack(Snapshot initial);
    UndoStack(const UndoStack& o);
    UndoStack(UndoStack&& o) noexcept;
    UndoStack& operator=(const UndoStack& o);
    UndoStack& operator=(UndoStack&& o) noexcept;
    ~UndoStack();

    const Snapshot& current() const;
    const DocumentPtr& currentDocument() const;
    void push(Snapshot s);
    void replaceCurrent(Snapshot s);
    void replaceCurrentService(Document d);
    void rewriteAll(const std::function<bool(Document&)>& f);
    bool dropCurrent();
    bool mergeLast(const std::string& label, const std::string& labelName);
    void setCurrentActiveElement(const std::string& id);
    bool canUndo() const;
    bool canRedo() const;
    bool undo();
    bool redo();
    std::string undoLabel() const;
    std::string undoLabelName() const;
    std::string redoLabel() const;
    std::string redoLabelName() const;

    void markSaved();
    void markUnsaved();
    bool modified() const;
    size_t size() const;
    size_t index() const;

private:
    struct Impl;
    std::unique_ptr<Impl> p_;
};

}
