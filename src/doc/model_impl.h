// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "doc/model.h"

namespace construe::doc {

struct Profiles::Impl {
    bool all = true;
    std::vector<std::string> regions;
};

struct ExtrudeData::Impl {
    std::string sketch;
    Profiles profiles;
    bool reverse = false;
    std::string endType = "blind";
    std::string depth = "10 mm";
    std::string operation = "new";
    std::vector<std::string> targets;
    std::string tabLeft, tabRight;
    std::string sheetCut;
    std::string thinThickness, thinSide;
    Json upTo = Json::array();
    std::string upToOffset;
    Json startFrom;
    std::string startOffset;
    std::string end2Type, end2Depth, end2Offset;
    Json end2UpTo = Json::array();
    std::string draftAngle;
    bool draftOutward = false;
    std::string draft2Angle;
    bool draft2Outward = false;
};

struct RevolveData::Impl {
    std::string sketch;
    Profiles profiles;
    std::string axisSketchLine;
    std::string axisDatum;
    std::string axisFeature;
    Json axisRef;
    std::string angleType = "full";
    std::string angleValue;
    std::string angleValue2;
    bool reverse = false;
    std::string operation = "new";
    std::vector<std::string> targets;
    std::string thinThickness, thinSide;
};

struct EdgeFeatureData::Impl {
    std::vector<std::string> edges;
    std::vector<std::string> faces;
    std::vector<std::string> excludeEdges;
    std::string size;
    std::string mode;
    std::string size2;
    bool flip = false;
    std::vector<VariableEdge> variable;
    std::string transition;
    bool autoRound = false;
    bool reduce = true;
    std::vector<std::string> side1, side2, middle;
};

struct RefGeomData::Impl {
    Json def;
};

struct PatternData::Impl {
    Json def;
};

struct Feature::Impl {
    std::string id;
    FeatureType type = FeatureType::Sketch;
    std::string name;
    bool suppressed = false;
    std::string suppressedBy;
    FeatureData data;
    std::optional<Json> tolerances;
    std::optional<Json> refHints;
};

struct Instance::Impl {
    std::string id;
    std::string name;
    std::string refElement;
    std::string refFile;
    std::array<double, 3> position{0, 0, 0};
    std::array<double, 4> rotation{1, 0, 0, 0};
    bool fixed = false, suppressed = false, hidden = false, transparent = false;
    std::optional<std::string> color;
    std::optional<Json> appearance;
    std::optional<Json> flex;
    std::vector<VariantRow> variantRows;
    std::vector<Override> overrides;
    std::string libraryStandard;
    bool followCuts = false;
    std::map<std::string, std::string> cutPlaces;
    std::vector<FormPlacement> form;
    bool flexible = false;
    bool operator==(const Impl&) const = default;
};

struct LocalSection::Impl {
    std::vector<std::array<double, 2>> contour;
    double offset = 0;
    bool smooth = false;
    std::string style;
    bool operator==(const Impl&) const = default;
};

struct ViewBreak::Impl {
    std::string dir = "x";
    double from = 0, to = 0;
    std::string style;
    bool operator==(const Impl&) const = default;
};

struct CutItem::Impl {
    std::string key;
    std::array<double, 2> position{0, 0};
    bool operator==(const Impl&) const = default;
};

struct DrawingView::Impl {
    std::string id;
    std::string name;
    std::string kind = "base";
    std::string refElement;
    std::string refFile;
    std::string orientation;
    std::string parent;
    std::string direction;
    std::array<std::array<double, 2>, 2> line{};
    std::optional<Json> lineBind;
    std::optional<Json> pathBind;
    std::vector<std::array<double, 2>> path;
    bool flip = false, sectionOnly = false;
    bool noDesignation = false;
    bool noRotate = false, noLetters = false, superimposed = false;
    bool showAngle = false;
    std::string letter;
    std::string assignedLetter;
    std::array<double, 2> center{0, 0};
    std::optional<Json> centerBind;
    double radius = 0;
    std::array<double, 2> position{0, 0};
    std::vector<LocalSection> localSections;
    std::vector<ViewBreak> breaks;
    std::string face, edge;
    bool rotated = false, freePlace = false;
    std::vector<std::array<double, 2>> clip;
    std::string half;
    double halfExtra = 0;
    std::vector<std::string> flatMarks;
    std::map<std::string, double> quarters;
    std::vector<std::string> contourOf;
    std::string patternShow;
    bool overlay = false;
    bool rotateHoles = false;
    bool posLabel = false;
    std::optional<std::string> scale;
    bool hiddenLines = false, tangentEdges = false;
    bool centerLines = true;
    bool pmi = true;
    std::optional<Json> plane;
    std::optional<std::array<double, 3>> normal, up;
    std::string display;
    bool textures = false;
    bool flat = false;
    std::string flatOverlay;
    bool exploded = false;
    std::string explodedView;
    bool fullImage = false;
    bool simplified = false;
    std::vector<std::string> omit, environment;
    std::optional<Extreme> extreme;
    bool frameScheme = false;
    bool kinematicScheme = false;
    std::optional<std::vector<std::string>> sections;
    std::optional<double> cutThickness;
    std::string cutQuantity;
    std::vector<CutItem> cutItems;
    double cutAngle = 0;
    bool operator==(const Impl&) const = default;
};

struct SheetText::Impl {
    std::string id;
    std::array<double, 2> position{0, 0};
    std::string text;
    double height = 5;
    double angle = 0;
    std::string font;
    std::vector<font::StyleSpan> styles;
    double boxWidth = 0, boxHeight = 0;
    std::vector<std::string> aligns;
    bool kerning = false;
    bool styleFiles = false;
    std::string anchor;
    bool frame = false;
    std::string view;
    std::optional<std::array<double, 2>> target;
    bool ligatures = false;
    bool operator==(const Impl&) const = default;
};

struct SheetTable::Impl {
    std::string id;
    std::array<double, 2> position{0, 0};
    std::string view;
    std::vector<double> columns, rows;
    double height = 3.5;
    std::string font;
    bool thinBorder = false;
    bool mainGrid = false;
    std::vector<SheetTableCell> cells;
    std::string bends;
    std::string cutList;
    std::string weldList;
    std::string holes;
    std::string holeOrigin;
    bool operator==(const Impl&) const = default;
};

struct Sheet::Impl {
    std::string id;
    std::string name;
    std::string format = "A3";
    std::string orientation = "landscape";
    std::string scale = "1:1";
    bool scaleManual = false;
    std::optional<std::array<double, 2>> cutSize;
    std::map<std::string, std::string> titleBlock;
    std::vector<DrawingView> views;
    std::vector<SheetDimension> dimensions;
    std::vector<SheetText> texts;
    std::vector<SheetMark> marks;
    std::vector<SheetConstruction> constructions;
    std::vector<SheetTable> tables;
    bool operator==(const Impl&) const = default;
};

struct Mate::Impl {
    std::string id;
    std::string name;
    std::string type;
    std::vector<std::string> refs = std::vector<std::string>(2);
    std::array<std::string, 2> refModes{"axis", "axis"};
    std::optional<std::string> value;
    bool flip = false;
    std::optional<std::array<double, 7>> relative;
    std::optional<std::array<double, 2>> angles;
    std::string gearKind;
    bool pitchCenter = false;
    std::optional<int> starts;
    std::optional<int> side;
    bool nonParallel = false;
    std::string contact;
    bool noRotation = false;
    std::optional<double> rotationAngle;
    std::string angleBranch;
    std::optional<Json> tolerances;
    bool suppressed = false;
    std::string kind;
    std::optional<Json> limits;
    bool operator==(const Impl&) const = default;
};

struct Exploded::Impl {
    std::string id;
    std::string name;
    bool active = false;
    std::optional<std::vector<ExplodedPlacement>> placements;
    std::vector<std::string> suppressedMates;
    std::optional<std::vector<std::string>> knownMates;
    bool lines = false;
    std::vector<ExplodeLinePoints> linePoints;
    bool operator==(const Impl&) const = default;
};

struct MotionStudy::Impl {
    std::string id;
    std::string name;
    Json def;
    bool operator==(const Impl&) const = default;
};

struct InstancePattern::Impl {
    std::string id;
    std::string name;
    Json def;
    bool operator==(const Impl&) const = default;
};

struct PartContext::Impl {
    std::string assembly, instance;
    std::optional<std::vector<FrozenInstance>> frozen;
    bool detached = false;
    bool operator==(const Impl&) const = default;
};

struct Element::Impl {
    std::string id;
    std::string kind = "part";
    std::string name;
    std::string group;
    std::optional<std::string> designation;
    std::optional<Json> material;
    std::optional<Json> elastic;
    std::optional<Json> sheetStock;
    std::optional<std::string> color;
    std::vector<std::pair<std::string, std::string>> faceColors;
    std::optional<Json> appearance;
    std::vector<std::pair<std::string, Json>> bodyAppearances, faceAppearances;
    std::vector<std::pair<std::vector<std::string>, Json>> instanceAppearances;
    Rollback rollback;
    std::vector<FeaturePtr> features;
    std::vector<Section> sections;
    bool transparent = false;
    bool noSection = false;
    std::optional<bool> sheetMetal;
    std::vector<Instance> instances;
    std::vector<Mate> mates;
    std::vector<Json> welds;
    std::vector<InstancePattern> patterns;
    std::vector<MotionStudy> motions;
    std::vector<Exploded> explodedViews;
    std::optional<PartContext> context;
    std::optional<Json> generated;
    std::optional<Json> generatedBy;
    std::optional<Json> mirrorOf;
    std::optional<Json> origin;
    std::vector<Replacement> replacements;
    std::vector<Sheet> sheets;
    std::optional<std::string> standard, projection;
    bool nameManual = false;
    bool sameWelds = false;
    bool weldStandardInNotes = false;
    bool weldMassInNotes = false;
    bool hatchNarrow = false;
    bool hatchEdges = false;
    bool weldedSeparate = false;
    bool cutSubassemblies = false;
    bool threadToStop = false;
    bool weldsInNotes = false;
    bool weldsUnnumbered = false;
    bool bearingsFull = false;
    bool zones = false;
    bool binding = true;
    std::vector<DismissedMark> dismissedMarks;
    std::vector<Json> annotations;
    std::vector<Json> studies;
    std::optional<Json> restRoughness;
    std::optional<Json> generalTolerances;
    std::string specAssembly;
    std::map<std::string, std::string> specTitleBlock;
    std::vector<DocumentChange> changes;
    std::vector<Json> specRows, specExtraRows;
    std::string specLanguage;
    bool specChangeLog = false;
    std::map<std::string, bool> visibility;
    std::vector<TreeFolder> folders;
    std::optional<Json> machining;
};

struct Document::Impl {
    int schemaRevision = currentSchemaRevision();
    std::optional<SavedBy> savedBy;
    std::string lengthUnit = "mm";
    std::string angleUnit = "deg";
    std::optional<double> sketchGridStep;
    Counters counters;
    std::vector<Variable> variables;
    std::vector<VariantTable> variantTables;
    std::vector<ElementGroup> elementGroups;
    std::vector<Element> elements;
    std::vector<LibraryPart> libraryParts;
    std::vector<SolutionCopy> solutions;
    std::vector<DocImage> images;
    std::optional<std::string> geometryCache;
    std::vector<UnknownField> unknownFields;
    std::string activeElement;
};

}
