// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/session.h"

#include "api/session_state.h"
#include "api/export_api.h"
#include "api/catalogs_api.h"

#include <utility>

namespace construe::api {

Session::Session(const kernel::Kernel& k, Callbacks callbacks)
    : st_(std::make_unique<SessionState>(this, k, std::move(callbacks))) {}

Session::Session(std::unique_ptr<kernel::Kernel> owned, Callbacks callbacks)
    : st_(std::make_unique<SessionState>(this, std::move(owned), std::move(callbacks))) {}

Session::~Session() = default;

SessionState& stateOf(Session& s) {
    return *s.st_;
}

std::unique_ptr<Session> Session::mirror() const {
    auto m = std::make_unique<Session>(st_->kernel());
    m->mirrorOf(*this);
    return m;
}

void Session::mirrorOf(const Session& src) { st_->mirrorOf(*src.st_); }

ExportApi Session::exportApi() {
    return ExportApi(*st_);
}

const ExportApi Session::exportApi() const {
    return ExportApi(*st_);
}

CatalogsApi Session::catalogsApi() {
    return CatalogsApi(*st_);
}

const CatalogsApi Session::catalogsApi() const {
    return CatalogsApi(*st_);
}

Status Session::newDocument(const std::string& lengthUnit, const std::string& angleUnit) {
    return (*st_).newDocument(lengthUnit, angleUnit);
}

Status Session::openDocument(const std::string& path, const std::optional<std::string>& linksFrom) {
    return (*st_).openDocument(path, linksFrom);
}

Status Session::openRecovery(const std::string& copyPath, const std::optional<std::string>& originalPath,
                             const std::optional<std::string>& linksFrom) {
    return (*st_).openRecovery(copyPath, originalPath, linksFrom);
}

const std::vector<std::pair<std::string, std::string>>& Session::renamedOnOpen() const {
    return std::as_const((*st_)).renamedOnOpen();
}

std::string Session::documentText() {
    return (*st_).documentText();
}

Status Session::saveDocument(const std::optional<std::string>& path) {
    return (*st_).saveDocument(path);
}

Status Session::rebuild() {
    return (*st_).rebuild();
}

std::optional<std::string> Session::path() const {
    return std::as_const((*st_)).path();
}

void Session::setRegenCacheDir(const std::string& dir) {
    st_->setRegenCacheDir(dir);
}

void Session::setRegenCacheDir(const std::string& dir, uint64_t maxBytes) {
    st_->setRegenCacheDir(dir, maxBytes);
}

void Session::setEmbedGeometryCache(bool on) {
    return (*st_).setEmbedGeometryCache(on);
}

bool Session::embedGeometryCache() const {
    return std::as_const((*st_)).embedGeometryCache();
}

Status Session::undo() {
    return (*st_).undo();
}

Status Session::redo() {
    return (*st_).redo();
}

std::optional<UndoLabel> Session::undoLabel() const {
    return std::as_const((*st_)).undoLabel();
}

std::optional<UndoLabel> Session::redoLabel() const {
    return std::as_const((*st_)).redoLabel();
}

void Session::beginGroup(const std::string& labelKey) {
    return (*st_).beginGroup(labelKey);
}

Status Session::endGroup() {
    return (*st_).endGroup();
}

std::string Session::activeElement() const {
    return std::as_const((*st_)).activeElement();
}

DocumentInfo Session::document() const {
    return std::as_const((*st_)).document();
}

PartResultPtr Session::regenResult() const {
    return std::as_const((*st_)).regenResult();
}

std::map<std::string, int> Session::regenStats() const {
    return std::as_const((*st_)).regenStats();
}

std::map<std::string, double> Session::regenTimings() const {
    return std::as_const((*st_)).regenTimings();
}

EditContext Session::editContext() const {
    return std::as_const((*st_)).editContext();
}

size_t Session::undoDepth() const {
    return std::as_const((*st_)).undoDepth();
}

bool Session::waitIdle(int timeoutMs) {
    return (*st_).waitIdle(timeoutMs);
}

void Session::setRegenDelayForTest(int ms) {
    return (*st_).setRegenDelayForTest(ms);
}

void Session::setRefHintWaitForTest(int ms) {
    return (*st_).setRefHintWaitForTest(ms);
}

uint64_t Session::revision() const {
    return std::as_const((*st_)).revision();
}

Status Session::mergeLastUndo(const std::string& labelKey, const std::string& labelName) {
    return (*st_).mergeLastUndo(labelKey, labelName);
}

Status Session::runInUndoGroup(const std::string& labelKey, const std::function<Status()>& steps) {
    return (*st_).runInUndoGroup(labelKey, steps);
}

Status Session::runInUndoGroupForTest(const std::string& labelKey, const std::function<Status()>& steps) {
    return (*st_).runInUndoGroupForTest(labelKey, steps);
}

}
