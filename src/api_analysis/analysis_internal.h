// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/session_types.h"
#include "fea/fea.h"
#include "femesh/femesh.h"
#include "kernel/shape.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace construe::doc {
struct Document;
struct Element;
}

namespace construe::api {
class Session;
class CacheBytesOut;
class CacheBytesIn;
}

namespace construe::api_analysis::detail {

inline constexpr double STUDY_SIZE_COARSE = 0.1;
inline constexpr double STUDY_SIZE_MEDIUM = 0.05;
inline constexpr double STUDY_SIZE_FINE = 0.025;
inline constexpr double STUDY_INTERFERENCE_REL = 1e-6;
inline constexpr uint32_t STUDY_CACHE_FORMAT = 1;
inline constexpr double STUDY_DEFAULT_GROWTH = 1.3;
inline constexpr double STIFFNESS_FORCE_N = 1000;
inline constexpr const char* STIFFNESS_STUDY_NAME = "Жёсткость";
inline constexpr double STUDY_TETS_PER_CUBE = 6;
inline constexpr double STUDY_MAX_ELEMENTS = 2000000;

struct InputPart {
    std::string name;
    std::string element;
    std::string path;
    kernel::Shape shape;
    fea::Material material;
    bool approximate = false;
    std::string analog;
    femesh::MeshParams mesh;
    std::vector<std::string> faceNames;
};

struct PendingNormal {
    int load = 0;
    double magnitude = 0;
    bool reverse = false;
};

struct Input {
    std::string studyId, studyName, element;
    std::vector<InputPart> parts;
    fea::Model model;
    std::vector<PendingNormal> normals;
    std::vector<std::string> fixtureIds, fixtureKinds, loadIds, loadKinds;
    std::vector<fea::Warning> warnings;
    struct Contact {
        std::string a, b;
        int partA = 0, faceA = 0, partB = 0, faceB = 0;
        double area = 0;
        bool excluded = false, added = false;
    };
    std::vector<Contact> contacts;
    double requiredSafety = 1;
    double size = 0;
    uint64_t key = 0;
    int directMaxDof = -1, maxIterations = -1;
};

Result<Input> buildInput(api::Session& s, const std::string& studyId, bool withContacts = true);
Result<Input> buildInputOf(api::Session& s, const doc::Document& doc, const doc::Element& el, const Json& st,
                           const std::string& studyId, bool withContacts = true);

bool findStudy(const doc::Document& d, const std::string& id, int& element, int& study);

struct Stored {
    uint64_t key = 0;
    fea::Model model;
    fea::Solution solution;
    std::vector<std::string> partNames;
    Json answer;
};
using StoredPtr = std::shared_ptr<const Stored>;

Result<StoredPtr> solveInput(const kernel::Kernel& k, Input in, const Cancel* cancel,
                             const std::function<void(const std::string&, double)>& stage);
Result<std::vector<femesh::TetMesh>> meshInput(const kernel::Kernel& k, const Input& in, double divide, const Cancel* cancel,
                                               const std::function<void(double)>& progress);

Json answerOf(const Input& in, const fea::Model& m, const fea::Solution& s, double seconds);
std::string reportCsv(const Json& answer);
std::string nodesCsv(const Stored& r);

void writeStored(api::CacheBytesOut& o, const Stored& r);
StoredPtr readStored(api::CacheBytesIn& in);

bool quantityOf(const std::string& name, fea::Quantity& q);
const char* quantityName(fea::Quantity q);

}
