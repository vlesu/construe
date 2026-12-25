// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/build.h"

#include "drawing_views/compose_memo.h"

namespace construe::drawing {

namespace {
class MemoImpl final : public contract::ComposeMemo {
public:
    void clear() override { store.clear(); }
    size_t size() const override { return store.size(); }
    int hits() const override { return store.hits(); }
    int misses() const override { return store.misses(); }
    mutable ComposeMemoStore store;
};
}

ComposeMemoStore* memoStore(contract::ComposeMemo* memo) {
    auto* impl = dynamic_cast<MemoImpl*>(memo);
    return impl ? &impl->store : nullptr;
}

namespace contract {

ComposeMemo::~ComposeMemo() = default;
std::unique_ptr<ComposeMemo> makeComposeMemo() { return std::make_unique<MemoImpl>(); }

ModelProvider::~ModelProvider() = default;
const doc::Document* ModelProvider::linkedDocument(const std::string&) const { return nullptr; }
regen::AssemblyPtr ModelProvider::modelAssembly(const std::string&, const std::string&) const { return nullptr; }
std::vector<std::string> ModelProvider::modelColors(const std::string&, const std::string&) const { return {}; }
std::shared_ptr<const appearance::Looks> ModelProvider::modelAppearances(const std::string&, const std::string&) const { return nullptr; }
std::vector<std::string> ModelProvider::modelHatches(const std::string&, const std::string&) const { return {}; }
std::vector<std::string> ModelProvider::modelPartKeys(const std::string&, const std::string&) const { return {}; }
std::vector<std::string> ModelProvider::modelBodyInstances(const std::string&, const std::string&) const { return {}; }
std::vector<std::string> ModelProvider::modelWeldHosts(const std::string&, const std::string&) const { return {}; }
std::vector<regen::DrawingWeld> ModelProvider::modelWelds(const std::string&, const std::string&) const { return {}; }
std::vector<regen::OmittedAxis> ModelProvider::modelOmittedAxes(const std::string&, const std::string&) const { return {}; }
std::vector<regen::DrawingCutFace> ModelProvider::modelCutFaces(const std::string&, const std::string&) const { return {}; }
std::string ModelProvider::selfFileName() const { return {}; }
std::vector<std::pair<std::string, const doc::Document*>> ModelProvider::folderDocuments() const { return {}; }
ComposeMemo* ModelProvider::memo() const { return nullptr; }

}
}
