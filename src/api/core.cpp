// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/core.h"
#include "api/document_save.h"

#include "api/session.h"
#include "api/session_state.h"
#include "kernel/kernel.h"
#include "kernel/kernel_faults.h"
#include "regen/rebuild.h"

#include <utility>

namespace construe::api {

void SessionDeleter::operator()(Session* s) const {
    delete s;
}

SessionPtr createSession(const kernel::Kernel& k, Callbacks callbacks) {
    return SessionPtr(new Session(k, std::move(callbacks)));
}

SessionPtr createSession(std::unique_ptr<kernel::Kernel> k, Callbacks callbacks) {
    return SessionPtr(new Session(std::move(k), std::move(callbacks)));
}

void setHardwareFaultListener(std::function<void(const std::string& entry, const std::string& detail)> f) {
    kernel::setHardwareFaultListener(std::move(f));
}

void setRegenThreads(int n) { regen::setRegenThreads(n); }

int regenThreads() { return regen::regenThreads(); }

static_assert(REGEN_THREADS_MAX == regen::REGEN_THREADS_MAX);

unsigned hardwareFaultCount() {
    return kernel::hardwareFaultCount();
}

Core::Core(Session& s) : s_(&s) {}

Core core(Session& s) {
    return Core(s);
}

const Core core(const Session& s) {
    return Core(const_cast<Session&>(s));
}

Status Core::newDocument(const std::string& lengthUnit, const std::string& angleUnit) {
    return s_->newDocument(lengthUnit, angleUnit);
}

Status Core::openDocument(const std::string& path, const std::optional<std::string>& linksFrom) {
    return s_->openDocument(path, linksFrom);
}

Status Core::openRecovery(const std::string& copyPath, const std::optional<std::string>& originalPath,
                          const std::optional<std::string>& linksFrom) {
    return s_->openRecovery(copyPath, originalPath, linksFrom);
}

std::vector<std::pair<std::string, std::string>> Core::renamedOnOpen() const {
    return s_->renamedOnOpen();
}

std::string Core::documentText() {
    return s_->documentText();
}

Status Core::saveDocument(const std::optional<std::string>& path) {
    return s_->saveDocument(path);
}

Status saveDocumentInBackground(Session& s, const std::optional<std::string>& path, std::function<void(const Status&)> done) {
    return stateOf(s).saveDocumentInBackground(path, std::move(done));
}

std::optional<std::string> Core::path() const {
    return s_->path();
}

Status Core::rebuild() {
    return s_->rebuild();
}

void Core::setRegenCacheDir(const std::string& dir) {
    s_->setRegenCacheDir(dir);
}

void Core::setRegenCacheDir(const std::string& dir, uint64_t maxBytes) {
    s_->setRegenCacheDir(dir, maxBytes);
}

void Core::setEmbedGeometryCache(bool on) {
    s_->setEmbedGeometryCache(on);
}

bool Core::embedGeometryCache() const {
    return s_->embedGeometryCache();
}

Status Core::undo() {
    return s_->undo();
}

Status Core::redo() {
    return s_->redo();
}

Status Core::mergeLastUndo(const std::string& labelKey, const std::string& labelName) {
    return s_->mergeLastUndo(labelKey, labelName);
}

std::optional<UndoLabel> Core::undoLabel() const {
    return s_->undoLabel();
}

std::optional<UndoLabel> Core::redoLabel() const {
    return s_->redoLabel();
}

size_t Core::undoDepth() const {
    return s_->undoDepth();
}

void Core::beginGroup(const std::string& labelKey) {
    s_->beginGroup(labelKey);
}

Status Core::endGroup() {
    return s_->endGroup();
}

Status Core::runInUndoGroup(const std::string& labelKey, const std::function<Status()>& steps) {
    return s_->runInUndoGroup(labelKey, steps);
}

DocumentInfo Core::document() const {
    return s_->document();
}

uint64_t Core::revision() const {
    return s_->revision();
}

std::string Core::activeElement() const {
    return s_->activeElement();
}

EditContext Core::editContext() const {
    return s_->editContext();
}

PartResultPtr Core::regenResult() const {
    return s_->regenResult();
}

std::map<std::string, int> Core::regenStats() const {
    return s_->regenStats();
}

std::map<std::string, double> Core::regenTimings() const {
    return s_->regenTimings();
}

bool Core::waitIdle(int timeoutMs) {
    return s_->waitIdle(timeoutMs);
}

SessionPtr Core::mirror() const {
    return SessionPtr(s_->mirror().release());
}

void Core::mirrorOf(const Session& src) {
    s_->mirrorOf(src);
}

void Core::setRegenDelayForTest(int ms) {
    s_->setRegenDelayForTest(ms);
}

void Core::setRefHintWaitForTest(int ms) {
    s_->setRefHintWaitForTest(ms);
}

}
