// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "doc/doc_export.h"

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace construe::doc {

CONSTRUE_DOC_API int currentSchemaVersion();

inline constexpr int64_t MAX_ID_COUNTER = 9007199254740991;

enum class FeatureType { Sketch, Extrude, Revolve, Fillet, Chamfer, Plane, Axis, Pattern, Mirror, Shell, Draft, Sweep, Loft, Hole, Thread, Import,
                         SheetMetal, SheetWall, SheetFlange, SheetBend, SheetCut,
                         Gear,
                         Connection,
                         ConnectionCut,
                         Frame,
                         Rib,
                         Freeform,
                         Csys,
                         SheetCorner,
                         SheetForm,
                         ParamCurve,
                         ParamSurface,
                         SolidFromSurface,
                         TabSlot,
                         Point,
                         Sketch3d,
                         SurfaceCopy,
                         Thicken,
                         SurfaceTrim,
                         Sprocket,
                         PulleyGroove,
                         Drive,
                         PartingLine,
                         Mold,
                         MoldSide,
                         MoldInsert,
                         MoldFeed,
                         MoldPocket,
                         MoldCooling,
                         Derive };
CONSTRUE_DOC_API size_t featureTypeCount();
CONSTRUE_DOC_API std::span<const FeatureType> allFeatureTypes();
CONSTRUE_DOC_API const char* featureTypeName(FeatureType t);
CONSTRUE_DOC_API std::optional<FeatureType> featureTypeFromName(std::string_view name);
CONSTRUE_DOC_API bool isToolFeature(FeatureType t);
CONSTRUE_DOC_API bool isPatternSource(FeatureType t);

enum class ExprDim { Length, Angle, Number, Free };

enum class IdKind { Element, Feature, Entity, Constraint, Variable, Instance, Mate, Sheet, View, Annotation, Dimension, Group, Table, Weld, Text, Pattern, Mark,
                    ElementGroup,
                    Construction, SheetTable, Study, Motion };

inline constexpr const char* LIBRARY_REF_PREFIX = "library:";
CONSTRUE_DOC_API bool isLibraryRef(const std::string& refFile);
CONSTRUE_DOC_API std::string libraryRef(const std::string& libraryPartId);
inline constexpr char LIBRARY_KEY_OWNER_SEPARATOR = '|';
CONSTRUE_DOC_API std::string libraryRefId(const std::string& refOrKey);

inline constexpr double LIBRARY_DIAMETER_TOL = 1e-6;
CONSTRUE_DOC_API std::string expandLibraryTitle(const std::string& rule, const std::string& title);
inline constexpr const char* LIBRARY_MASS_VARIABLE = "mass";

inline constexpr double SKETCH_GRID_DEFAULT_MM = 10.0;

struct ConstructionPoint;
struct Counters;
struct CutItem;
struct DimensionRef;
struct DismissedMark;
struct DocImage;
struct Document;
struct DocumentChange;
struct DrawingView;
struct EdgeFeatureData;
struct Element;
struct ElementGroup;
struct Exploded;
struct ExplodedPlacement;
struct ExprField;
struct ExtrudeData;
struct Feature;
struct FeatureRefInDef;
struct FrozenInstance;
struct Instance;
struct InstanceOverride;
struct InstancePattern;
struct MotionStudy;
struct InstanceVariantRow;
struct LibraryPart;
struct LocalSection;
struct Mate;
struct ParseOptions;
struct PartContext;
struct PatternData;
struct Profiles;
struct RefGeomData;
struct RevolveData;
struct Rollback;
struct SavedBy;
struct Section;
struct Sheet;
struct SheetConstruction;
struct SheetDimension;
struct SheetMark;
struct SheetTable;
struct SheetTableCell;
struct SheetText;
struct SolutionCopy;
struct SolutionTable;
struct UnknownField;
struct Variable;
struct VariantRow;
struct VariantTable;
struct ViewBreak;
class DocumentBox;
class SketchBox;

using FeaturePtr = std::shared_ptr<const Feature>;
using DocumentPtr = std::shared_ptr<const Document>;

}
