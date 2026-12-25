// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/command_availability.h"
#include "doc/model.h"
#include "regen/assembly_model.h"
#include "sketch/data.h"

namespace construe::app {

namespace {

using S = AvailabilityState;

bool part(const S& s) { return s.mode == Mode::Part; }
bool isPart(const S& s) { return s.kind == ElementKind::Part; }
bool isAsm(const S& s) { return s.kind == ElementKind::Assembly; }
bool isDrawing(const S& s) { return s.kind == ElementKind::Drawing; }
bool partOrBody(const S& s) { return s.kind == ElementKind::Part || s.kind == ElementKind::Body; }
bool sketch(const S& s) { return s.mode == Mode::Sketch; }
bool undoMode(const S& s) { return modeTraits(s.mode).undo; }

constexpr std::string_view ALWAYS = "всегда";
constexpr std::string_view PART_MODE = "режим `Part`";
constexpr std::string_view REPEAT_LAST = "`Part`, в сеансе окна есть последняя команда и её элемент показан и доступен (§7.1а)";
constexpr std::string_view PART_EDIT = "`Part`, активна деталь";
constexpr std::string_view PART_BODY = "`Part`, активна деталь, у неё есть тело";
constexpr std::string_view SHEET_WALL = "`Part`, активна деталь, есть параметры листа, нет базовой стенки";
constexpr std::string_view SHEET_BODY = "`Part`, активна деталь, есть тело листа, деталь не преобразована в обычную (S5-SHEET-006)";
constexpr std::string_view PATTERNABLE = "`Part`, активна деталь, есть неподавленная фича с инструментом или тело (S9T-FEAT-007)";
constexpr std::string_view PLAIN_EDIT = "`Part`, активна обычная (не листовая) деталь";
constexpr std::string_view PLAIN_BODY = "`Part`, активна обычная (не листовая) деталь, есть тело";
constexpr std::string_view MOLD_PART = "`Part`, активна обычная (не листовая) деталь, есть тело и неподавленная фича `mold`";
constexpr std::string_view MOLD_ASM = "`Part`, активна сборка формы (у документа есть переменная `openStroke` команды «Собрать форму»)";
constexpr std::string_view PART_OR_BODY = "`Part`, активна деталь или тело";
constexpr std::string_view BODY = "`Part`, активно импортированное тело";
constexpr std::string_view SECTION = "`Part`, активна деталь или тело, есть тело";
constexpr std::string_view PMI = "`Part`, активна деталь или тело, есть тело (грани)";
constexpr std::string_view SKETCH = "`Sketch`";
constexpr std::string_view SKETCH_ENT = "`Sketch`, в эскизе есть сущности (не проекции)";
constexpr std::string_view SELECT_ALL = "`Sketch`, в эскизе есть сущности (не проекции); или `Part`, активен чертёж, на листе есть вид";
constexpr std::string_view SKETCH_CURVE_SEL = "`Sketch`, в выделении есть кривая эскиза";
constexpr std::string_view SKETCH_GROUP_SEL = "`Sketch`, в выделении есть элемент связанной группы (массива)";
constexpr std::string_view SKETCH_WEAK = "`Sketch`, в эскизе есть слабые размеры";
constexpr std::string_view SKETCH_PROJECT = "`Sketch`, во входном состоянии эскиза есть тело (рёбра, вершины)";
constexpr std::string_view NORMAL_TO = "3D-вид показан; `Sketch` или `Part` с выбранной плоскостью, плоской гранью или эскизом";
constexpr std::string_view VIEW3D = "3D-вид показан";
constexpr std::string_view ASM = "`Part`, активна сборка";
constexpr std::string_view ASM_FILE = "`Part`, активна сборка, у документа есть путь";
constexpr std::string_view ASM_MATE = "`Part`, активна сборка, экземпляров не меньше двух";
constexpr std::string_view ASM_INTERF = "`Part`, активна сборка, участников пересечений не меньше двух";
constexpr std::string_view ASM_SECTION = "`Part`, активна сборка, есть экземпляры";
constexpr std::string_view STUDY = "`Part`, активна деталь или тело с телом или сборка с экземплярами";
constexpr std::string_view DRW = "`Part`, активен чертёж";
constexpr std::string_view DRW_FILE = "`Part`, активен чертёж, у документа есть путь";
constexpr std::string_view DRW_VIEW = "`Part`, активен чертёж, на листе есть вид";
constexpr std::string_view DRW_ASM_VIEW = "`Part`, активен чертёж, на листе есть вид сборки";
constexpr std::string_view DRW_PARTS_LIST = "`Part`, активен чертёж, на листе строится перечень составных частей";
constexpr std::string_view UNDO = "режим, где действует отмена (§7.4), история отмены не пуста, в эскизе не открыто поле размера";
constexpr std::string_view REDO = "режим, где действует отмена (§7.4), история повтора не пуста, в эскизе не открыто поле размера";
constexpr std::string_view EXPORT_MESH = "`Part`, есть тело или экземпляр, экспорт не идёт";
constexpr std::string_view EXPORT_SHEET = "`Part`, активен чертёж или спецификация, экспорт не идёт";
constexpr std::string_view EXPORT_DXF = "`Part`, активен чертёж, экспорт не идёт";
constexpr std::string_view EXPORT_FLAT = "`Part`, активна деталь с телом листа или сборка с экземплярами, экспорт не идёт";
constexpr std::string_view EXPORT_FCSTD = "`Part`, экспорт не идёт";
constexpr std::string_view EXPORT_FCSTD_ACTIVE = "`Part`, активна деталь или тело, экспорт не идёт";
constexpr std::string_view LINKS = "в документе есть ссылки на другие файлы";
constexpr std::string_view AGENT_UNDO = "последнее поручение агента в документе — последнее изменение документа";
constexpr std::string_view LIBRARY_PARTS = "`Part`, в документе есть элементы библиотеки или соединения";
constexpr std::string_view CONFIRM = "принять панель можно (как OK панели)";
constexpr std::string_view NEVER = "никогда (заглушка «нет файлов»)";
constexpr std::string_view TREE_SKETCH = "`Part` или `PickPlane`, активна деталь или сборка";
constexpr std::string_view PART_OR_ASM = "`Part`, активна деталь или сборка";
constexpr std::string_view COPY_SEL = "`Part`, в дереве выделен объект — не спецификация";
constexpr std::string_view PASTE_DATA = "`Part`, в буфере обмена есть объект";
constexpr std::string_view DELETE_SEL = "`Part` или `Sketch`, в текущем месте есть выделенное, которое удаляет клавиша Delete";
constexpr std::string_view TREE_PROPS = "`Part`, элемент — деталь, тело или сборка";

bool always(const S&) { return true; }
bool never(const S&) { return false; }
bool partMode(const S& s) { return part(s); }
bool partEdit(const S& s) { return part(s) && isPart(s); }
bool partBody(const S& s) { return partEdit(s) && s.hasBody; }
bool patternable(const S& s) { return partEdit(s) && (s.hasPatternable || s.hasBody); }
bool plainEdit(const S& s) { return partEdit(s) && !s.sheetPart; }
bool plainBody(const S& s) { return partBody(s) && !s.sheetPart; }
bool moldPart(const S& s) { return plainBody(s) && s.hasMold; }
bool sheetWall(const S& s) { return partEdit(s) && s.sheetParams && !s.sheetBody; }
bool sheetBody(const S& s) { return partEdit(s) && s.sheetBody && s.sheetPart; }
bool partOrBodyEdit(const S& s) { return part(s) && partOrBody(s); }
bool bodyCmd(const S& s) { return part(s) && s.kind == ElementKind::Body; }
bool section(const S& s) { return partOrBodyEdit(s) && s.hasBody; }
bool sketchMode(const S& s) { return sketch(s); }
bool sketchEnt(const S& s) { return sketch(s) && s.sketchHasEntities; }
bool selectAll(const S& s) { return sketchEnt(s) || (part(s) && isDrawing(s) && s.hasSheetView); }
bool sketchGroupSel(const S& s) { return sketch(s) && s.sketchGroupSelected; }
bool sketchCurveSel(const S& s) { return sketch(s) && s.sketchCurveSelected; }
bool sketchWeak(const S& s) { return sketch(s) && s.sketchWeak > 0; }
bool sketchProject(const S& s) { return sketch(s) && s.bodyTopology; }
bool normalTo(const S& s) { return s.view3d && (sketch(s) || (part(s) && (s.planeSelected || s.normalToTarget))); }
bool view3d(const S& s) { return s.view3d; }
bool asmCmd(const S& s) { return part(s) && isAsm(s); }
bool asmFile(const S& s) { return asmCmd(s) && s.hasPath; }
bool asmMate(const S& s) { return asmCmd(s) && s.instances >= 2; }
bool asmInterf(const S& s) { return asmCmd(s) && s.interferenceMembers >= 2; }
bool moldAsm(const S& s) { return asmCmd(s) && s.moldAssembly; }
bool asmSection(const S& s) { return asmCmd(s) && s.instances >= 1; }
bool study(const S& s) { return section(s) || asmSection(s); }
bool drw(const S& s) { return part(s) && isDrawing(s); }
bool drwFile(const S& s) { return drw(s) && s.hasPath; }
bool drwView(const S& s) { return drw(s) && s.hasSheetView; }
bool drwAsmView(const S& s) { return drw(s) && s.hasAssemblyView; }
bool drwPartsList(const S& s) { return drw(s) && s.partsListPossible; }
constexpr std::string_view WHY_VIEW = "ui.drawing.needView";
constexpr std::string_view WHY_ASM_VIEW = "ui.drawing.needAssemblyView";
bool undo(const S& s) { return undoMode(s) && s.canUndo; }
bool redo(const S& s) { return undoMode(s) && s.canRedo; }
bool exportMesh(const S& s) { return part(s) && !s.exportPending && (s.hasBody || s.instances > 0); }
bool exportSheet(const S& s) { return part(s) && !s.exportPending && (isDrawing(s) || s.kind == ElementKind::Specification); }
bool exportDxf(const S& s) { return part(s) && !s.exportPending && isDrawing(s); }
bool exportFlat(const S& s) { return part(s) && !s.exportPending && ((isPart(s) && s.sheetBody) || (isAsm(s) && s.instances > 0)); }
bool exportFcstd(const S& s) { return part(s) && !s.exportPending; }
bool exportFcstdActive(const S& s) { return exportFcstd(s) && (s.kind == ElementKind::Part || s.kind == ElementKind::Body); }
bool deletable(const S& s) { return (part(s) || sketch(s)) && s.deletable; }
bool copyable(const S& s) { return part(s) && s.copyable; }
bool pasteable(const S& s) { return part(s) && s.pasteable; }
bool links(const S& s) { return s.hasLinks; }
bool agentUndo(const S& s) { return s.canUndoAgent; }
bool libraryParts(const S& s) { return part(s) && s.hasLibraryParts; }
bool confirm(const S& s) { return s.confirmAcceptable; }
bool repeatLast(const S& s) { return part(s) && s.lastCommandRunnable; }
bool partOrAsm(const S& s) { return part(s) && (isPart(s) || isAsm(s)); }
bool treeSketch(const S& s) { return (part(s) || s.mode == Mode::PickPlane) && (isPart(s) || isAsm(s)); }
bool treeProps(const S& s) { return part(s) && s.subjectKind != ElementKind::Drawing && s.subjectKind != ElementKind::Specification; }

}

const std::vector<CommandRule>& commandRules() {
    static const std::vector<CommandRule> rules = {
        {"ribbon_new", PART_MODE, partMode},
        {"actionNew", PART_MODE, partMode},
        {"ribbon_open", PART_MODE, partMode},
        {"actionOpen", PART_MODE, partMode},
        {"recent_*", PART_MODE, partMode},
        {"recentEmpty", NEVER, never},
        {"actionImportStep", PART_MODE, partMode},
        {"actionImportIges", PART_MODE, partMode},
        {"actionImportMesh", PART_MODE, partMode},
        {"actionImportFcstd", PART_MODE, partMode},
        {"actionDocumentSettings", PART_MODE, partMode},
        {"statusUnits", PART_MODE, partMode},
        {"ribbon_save", ALWAYS, always},
        {"actionSave", ALWAYS, always},
        {"actionSaveAs", ALWAYS, always},
        {"actionSaveAsQuick", ALWAYS, always},
        {"ribbon_undo", UNDO, undo},
        {"actionUndo", UNDO, undo},
        {"ribbon_redo", REDO, redo},
        {"actionRedo", REDO, redo},
        {"ribbon_rebuild", ALWAYS, always},
        {"actionRebuild", ALWAYS, always},
        {"actionDelete", DELETE_SEL, deletable},
        {"actionSelectAll", SELECT_ALL, selectAll},
        {"actionCopyElements", COPY_SEL, copyable},
        {"actionPasteElements", PASTE_DATA, pasteable},
        {"ribbon_newPart", PART_MODE, partMode},
        {"actionNewPlainPart", PART_MODE, partMode},
        {"actionNewSheetPart", PART_MODE, partMode},
        {"ribbon_newAssembly", PART_MODE, partMode},
        {"ribbon_newDrawing", PART_MODE, partMode},
        {"ribbon_newMachining", PART_MODE, partMode},
        {"actionRefreshLinks", LINKS, links},
        {"actionAgentClaudeDesktop", ALWAYS, always},
        {"actionAgentClaudeCode", ALWAYS, always},
        {"actionAgentCodex", ALWAYS, always},
        {"actionAgentCopySettings", ALWAYS, always},
        {"actionAgentUndo", AGENT_UNDO, agentUndo},
        {"actionLibraryUpdate", LIBRARY_PARTS, libraryParts},
        {"actionSaveAsLibrary", PART_OR_ASM, partOrAsm},
        {"actionRecordSolution", ASM, asmCmd},
        {"tree_frameWelds", ASM, asmCmd},
        {"tree_extractMember", ASM, asmCmd},
        {"actionExportStl", EXPORT_MESH, exportMesh},
        {"actionExport3mf", EXPORT_MESH, exportMesh},
        {"actionExportStep", EXPORT_MESH, exportMesh},
        {"actionExportObj", EXPORT_MESH, exportMesh},
        {"actionExportGltf", EXPORT_MESH, exportMesh},
        {"actionExportIges", EXPORT_MESH, exportMesh},
        {"tree_exportStepCsys", EXPORT_MESH, exportMesh},
        {"tree_exportStlCsys", EXPORT_MESH, exportMesh},
        {"tree_sketchFromCurve", PART_EDIT, partEdit},
        {"tree_solidFromSurface", PART_EDIT, partEdit},
        {"tree_solidFromSurfaceCut", PART_EDIT, partEdit},
        {"tree_solidFromSurfaceIntersect", PART_EDIT, partEdit},
        {"actionExportPdf", EXPORT_SHEET, exportSheet},
        {"actionExportSvg", EXPORT_SHEET, exportSheet},
        {"actionPrint", EXPORT_SHEET, exportSheet},
        {"actionExportDxf", EXPORT_DXF, exportDxf},
        {"actionExportFlatDxf", EXPORT_FLAT, exportFlat},
        {"actionExportFcstd", EXPORT_FCSTD, exportFcstd},
        {"actionExportFcstdActive", EXPORT_FCSTD_ACTIVE, exportFcstdActive},
        {"actionAppSettings", ALWAYS, always},
        {"actionExit", ALWAYS, always},
        {"ribbon_isoView", VIEW3D, view3d},
        {"isoView*", VIEW3D, view3d},
        {"viewShowForces", VIEW3D, view3d},
        {"ribbon_fit", VIEW3D, view3d},
        {"ribbon_displayStyle", VIEW3D, view3d},
        {"actionStyle*", VIEW3D, view3d},
        {"actionAnalysis*", VIEW3D, view3d},
        {"actionPartAnnotations", VIEW3D, view3d},
        {"actionMenuView*", VIEW3D, view3d},
        {"ribbon_normalTo", NORMAL_TO, normalTo},
        {"actionNormalTo", NORMAL_TO, normalTo},
        {"actionAbout", ALWAYS, always},
        {"actionHelp", ALWAYS, always},
        {"actionHotkeys", ALWAYS, always},
        {"actionResetLayout", ALWAYS, always},
        {"actionHideReference", PART_OR_ASM, partOrAsm},
        {"actionFloatTree", ALWAYS, always},
        {"actionFloatProperties", ALWAYS, always},
        {"actionFloatVariables", ALWAYS, always},
        {"actionReportProblem", ALWAYS, always},
        {"actionCheckUpdates", ALWAYS, always},
        {"confirmOk", CONFIRM, confirm},
        {"confirmCancel", ALWAYS, always},
        {"ribbon_sketch", PART_EDIT, partEdit},
        {"ribbon_sketch3d", PART_EDIT, partEdit},
        {"ribbon_importVectors", PART_EDIT, partEdit},
        {"ribbon_refPlaneGroup", PART_EDIT, partEdit},
        {"tool_planeAuto", PART_EDIT, partEdit},
        {"tool_planeOffset", PART_EDIT, partEdit},
        {"tool_planeAngle", PART_EDIT, partEdit},
        {"tool_planeThreePoints", PART_EDIT, partEdit},
        {"tool_planeMid", PART_EDIT, partEdit},
        {"tool_planeNormalToCurve", PART_EDIT, partEdit},
        {"ribbon_refAxisGroup", PART_EDIT, partEdit},
        {"tool_axisAuto", PART_EDIT, partEdit},
        {"tool_axisTwoPoints", PART_EDIT, partEdit},
        {"tool_axisPlanes", PART_EDIT, partEdit},
        {"tool_csys", PART_EDIT, partEdit},
        {"tool_refPoint", PART_EDIT, partEdit},
        {"tool_paramCurve", PART_EDIT, partEdit},
        {"tool_paramSurface", PART_EDIT, partEdit},
        {"tool_axisEdge", PART_BODY, partBody},
        {"tool_axisFace", PART_BODY, partBody},
        {"ribbon_extrude", PART_EDIT, partEdit},
        {"ribbon_revolve", PLAIN_EDIT, plainEdit},
        {"ribbon_sweep", PLAIN_EDIT, plainEdit},
        {"ribbon_loftGroup", PLAIN_EDIT, plainEdit},
        {"tool_loft", PLAIN_EDIT, plainEdit},
        {"tool_draft", PLAIN_BODY, plainBody},
        {"ribbon_threadGroup", PART_BODY, partBody},
        {"tool_thread", PART_BODY, partBody},
        {"tool_hole", PART_BODY, partBody},
        {"ribbon_gear", PART_BODY, partBody},
        {"ribbon_pulleyGroove", PART_BODY, partBody},
        {"ribbon_freeform", PLAIN_EDIT, plainEdit},
        {"ribbon_fillet", PART_BODY, partBody},
        {"ribbon_chamfer", PART_BODY, partBody},
        {"ribbon_shell", PLAIN_BODY, plainBody},
        {"ribbon_thicken", PART_EDIT, partEdit},
        {"ribbon_surfaceTrim", PLAIN_BODY, plainBody},
        {"ribbon_rib", PLAIN_BODY, plainBody},
        {"ribbon_patternGroup", PATTERNABLE, patternable},
        {"tool_patternLinear", PATTERNABLE, patternable},
        {"tool_patternCircular", PATTERNABLE, patternable},
        {"ribbon_mirrorFeature", PATTERNABLE, patternable},
        {"ribbon_sheetMetal", PART_EDIT, partEdit},
        {"ribbon_sheetWall", SHEET_WALL, sheetWall},
        {"ribbon_sheetFlange", SHEET_BODY, sheetBody},
        {"ribbon_sheetBend", SHEET_BODY, sheetBody},
        {"tool_sheetHem", SHEET_BODY, sheetBody},
        {"tool_sheetJog", SHEET_BODY, sheetBody},
        {"tool_sheetCorner", SHEET_BODY, sheetBody},
        {"tool_sheetForm", SHEET_BODY, sheetBody},
        {"tool_sheetFlatCut", SHEET_BODY, sheetBody},
        {"tool_sheetLoft", SHEET_WALL, sheetWall},
        {"ribbon_sheetCut", SHEET_BODY, sheetBody},
        {"ribbon_sheetUnfold", SHEET_BODY, sheetBody},
        {"ribbon_sheetRoundAll", SHEET_BODY, sheetBody},
        {"actionRecognize", BODY, bodyCmd},
        {"tree_recognize", BODY, bodyCmd},
        {"ribbon_section", SECTION, section},
        {"ribbon_measure", SECTION, section},
        {"ribbon_study", STUDY, study},
        {"ribbon_studyResult", STUDY, study},
        {"ribbon_motion", ASM_SECTION, asmSection},
        {"ribbon_motionRock", ASM_SECTION, asmSection},
        {"ribbon_motionExtremes", ASM_SECTION, asmSection},
        {"ribbon_motionVideo", ASM_SECTION, asmSection},
        {"ribbon_roughnessGroup", PART_OR_BODY, partOrBodyEdit},
        {"tool_pmiRoughness", PMI, section},
        {"tool_pmiRest", PART_OR_BODY, partOrBodyEdit},
        {"ribbon_geometricGroup", PMI, section},
        {"tool_pmiGeometric", PMI, section},
        {"tool_pmiDatum", PMI, section},
        {"ribbon_variables", ALWAYS, always},
        {"ribbon_selectionFilter", ALWAYS, always},
        {"actionSelFilter*", ALWAYS, always},
        {"ribbon_select", SKETCH, sketchMode},
        {"tool_selectAll", SKETCH_ENT, sketchEnt},
        {"ribbon_construction", SKETCH, sketchMode},
        {"ribbon_trim", SKETCH_ENT, sketchEnt},
        {"tool_extend", SKETCH_ENT, sketchEnt},
        {"tool_split", SKETCH_ENT, sketchEnt},
        {"tool_splitAll", SKETCH_CURVE_SEL, sketchCurveSel},
        {"tool_corner", SKETCH_ENT, sketchEnt},
        {"tool_sketchGrid", SKETCH, sketchMode},
        {"tool_sketchUnderlay", SKETCH, sketchMode},
        {"tool_sketchImportVectors", SKETCH, sketchMode},
        {"ribbon_point", SKETCH, sketchMode},
        {"ribbon_line", SKETCH, sketchMode},
        {"ribbon_centerline", SKETCH, sketchMode},
        {"ribbon_rectangleGroup", SKETCH, sketchMode},
        {"tool_rectangle", SKETCH, sketchMode},
        {"tool_centerRectangle", SKETCH, sketchMode},
        {"ribbon_polygonGroup", SKETCH, sketchMode},
        {"tool_polygonInscribed", SKETCH, sketchMode},
        {"tool_polygonCircumscribed", SKETCH, sketchMode},
        {"tool_star", SKETCH, sketchMode},
        {"tool_slotCenters", SKETCH, sketchMode},
        {"tool_slotCenter", SKETCH, sketchMode},
        {"tool_slotArc", SKETCH, sketchMode},
        {"ribbon_circleGroup", SKETCH, sketchMode},
        {"tool_circle", SKETCH, sketchMode},
        {"tool_circle3", SKETCH, sketchMode},
        {"tool_ellipse", SKETCH, sketchMode},
        {"tool_ellipseArc", SKETCH, sketchMode},
        {"ribbon_splineGroup", SKETCH, sketchMode},
        {"tool_splineControl", SKETCH, sketchMode},
        {"tool_splineThrough", SKETCH, sketchMode},
        {"tool_formulaCurve", SKETCH, sketchMode},
        {"ribbon_arcGroup", SKETCH, sketchMode},
        {"tool_arc3", SKETCH, sketchMode},
        {"tool_arcCenter", SKETCH, sketchMode},
        {"tool_tangentArc", SKETCH, sketchMode},
        {"ribbon_text", SKETCH, sketchMode},
        {"ribbon_mirror", SKETCH_ENT, sketchEnt},
        {"ribbon_sketchTransformGroup", SKETCH_ENT, sketchEnt},
        {"tool_sketchMove", SKETCH_ENT, sketchEnt},
        {"tool_sketchRotate", SKETCH_ENT, sketchEnt},
        {"tool_sketchCopy", SKETCH_ENT, sketchEnt},
        {"tool_sketchScale", SKETCH_ENT, sketchEnt},
        {"ribbon_sketchFilletGroup", SKETCH_ENT, sketchEnt},
        {"tool_sketchFillet", SKETCH_ENT, sketchEnt},
        {"tool_sketchChamfer", SKETCH_ENT, sketchEnt},
        {"ribbon_offset", SKETCH, sketchMode},
        {"ribbon_sketchPatternGroup", SKETCH_ENT, sketchEnt},
        {"tool_sketchPatternLinear", SKETCH_ENT, sketchEnt},
        {"tool_sketchPatternCircular", SKETCH_ENT, sketchEnt},
        {"tool_sketchUnlink", SKETCH_GROUP_SEL, sketchGroupSel},
        {"ribbon_project", SKETCH_PROJECT, sketchProject},
        {"ribbon_dimension", SKETCH, sketchMode},
        {"tool_fullyDefine", SKETCH_WEAK, sketchWeak},
        {"tool_fullyDefineAll", SKETCH_WEAK, sketchWeak},
        {"ribbon_constraints", SKETCH, sketchMode},
        {"actionConstraint_*", SKETCH, sketchMode},
        {"tool_showConstraints", SKETCH, sketchMode},
        {"ribbon_exitSketch", SKETCH, sketchMode},
        {"ribbon_insert", ASM, asmCmd},
        {"insert_*", ASM, asmCmd},
        {"insertInContext", ASM, asmCmd},
        {"insertFromFile", ASM_FILE, asmFile},
        {"insertFromLibrary", ASM, asmCmd},
        {"ribbon_asmSketch", ASM, asmCmd},
        {"ribbon_asmPlane", ASM, asmCmd},
        {"ribbon_asmAxis", ASM, asmCmd},
        {"ribbon_asmCut", ASM, asmCmd},
        {"ribbon_asmRevolveCut", ASM, asmCmd},
        {"ribbon_asmFeaturePattern", ASM, asmCmd},
        {"tool_asmHole", ASM, asmCmd},
        {"ribbon_asmSolution", ASM, asmCmd},
        {"ribbon_asmFrame", ASM, asmCmd},
        {"ribbon_asmDrive", ASM, asmCmd},
        {"ribbon_mate", ASM_MATE, asmMate},
        {"ribbon_weld", ASM_MATE, asmMate},
        {"ribbon_interference", ASM_INTERF, asmInterf},
        {"ribbon_moldDraftAnalysis", PLAIN_BODY, plainBody},
        {"ribbon_moldPartingLine", PLAIN_BODY, plainBody},
        {"ribbon_moldMold", PLAIN_BODY, plainBody},
        {"ribbon_moldSide", MOLD_PART, moldPart},
        {"ribbon_moldInsert", MOLD_PART, moldPart},
        {"ribbon_moldFeed", MOLD_PART, moldPart},
        {"ribbon_moldAssemble", MOLD_PART, moldPart},
        {"ribbon_moldOpening", MOLD_ASM, moldAsm},
        {"ribbon_moldCheck", MOLD_ASM, moldAsm},
        {"ribbon_moldDrawing", MOLD_ASM, moldAsm},
        {"ribbon_clearance", ASM_INTERF, asmInterf},
        {"ribbon_asmMeasure", ASM_SECTION, asmSection},
        {"ribbon_sectionAsm", ASM_SECTION, asmSection},
        {"ribbon_asmPattern", ASM_SECTION, asmSection},
        {"ribbon_asmRoughness", ASM_SECTION, asmSection},
        {"ribbon_asmGeometricGroup", ASM_SECTION, asmSection},
        {"tool_asmPmiGeometric", ASM_SECTION, asmSection},
        {"tool_asmPmiDatum", ASM_SECTION, asmSection},
        {"ribbon_elasticElements", ASM_SECTION, asmSection},
        {"ribbon_exploded", ASM_SECTION, asmSection},
        {"tool_explodeReset", ASM_SECTION, asmSection},
        {"actionExplodedView_*", ASM_SECTION, asmSection},
        {"tool_explodedViewAdd", ASM_SECTION, asmSection},
        {"tool_explodedViewDelete", ASM_SECTION, asmSection},
        {"tool_explodeLines", ASM_SECTION, asmSection},
        {"ribbon_asmProperties", ASM, asmCmd},
        {"ribbon_newSpecification", ASM, asmCmd},
        {"tool_addSheet", DRW, drw},
        {"ribbon_titleBlock", DRW, drw},
        {"ribbon_baseView", DRW, drw},
        {"baseView_*", DRW, drw},
        {"baseViewFromFile", DRW_FILE, drwFile},
        {"ribbon_threeViews", DRW, drw},
        {"threeViews_*", DRW, drw},
        {"threeViewsFromFile", DRW_FILE, drwFile},
        {"ribbon_projectedViewGroup", DRW_VIEW, drwView, WHY_VIEW},
        {"tool_projectedView", DRW_VIEW, drwView, WHY_VIEW},
        {"ribbon_sectionViewGroup", DRW_VIEW, drwView, WHY_VIEW},
        {"tool_sectionView", DRW_VIEW, drwView, WHY_VIEW},
        {"tool_detailView", DRW_VIEW, drwView, WHY_VIEW},
        {"tool_steppedSection", DRW_VIEW, drwView, WHY_VIEW},
        {"tool_brokenSection", DRW_VIEW, drwView, WHY_VIEW},
        {"tool_localSection", DRW_VIEW, drwView, WHY_VIEW},
        {"ribbon_viewBreak", DRW_VIEW, drwView, WHY_VIEW},
        {"tool_auxView", DRW_VIEW, drwView, WHY_VIEW},
        {"tool_localView", DRW_VIEW, drwView, WHY_VIEW},
        {"ribbon_drawingDimension", DRW_VIEW, drwView, WHY_VIEW},
        {"tool_dimBaseline", DRW_VIEW, drwView, WHY_VIEW},
        {"tool_dimChain", DRW_VIEW, drwView, WHY_VIEW},
        {"tool_dimOrdinate", DRW_VIEW, drwView, WHY_VIEW},
        {"tool_dimHoleCallout", DRW_VIEW, drwView, WHY_VIEW},
        {"ribbon_modelDimensions", DRW_VIEW, drwView, WHY_VIEW},
        {"tool_modelMarks", DRW_VIEW, drwView, WHY_VIEW},
        {"tool_placeBalloons", DRW_ASM_VIEW, drwAsmView, WHY_ASM_VIEW},
        {"ribbon_drawingRoughness", DRW_VIEW, drwView, WHY_VIEW},
        {"ribbon_drawingGeometric", DRW_VIEW, drwView, WHY_VIEW},
        {"tool_drawingDatum", DRW_VIEW, drwView, WHY_VIEW},
        {"tool_drawingRestRoughness", DRW_VIEW, drwView, WHY_VIEW},
        {"ribbon_showUndimensioned", DRW_VIEW, drwView, WHY_VIEW},
        {"ribbon_drawingMeasure", DRW_VIEW, drwView, WHY_VIEW},
        {"ribbon_drawingBalloon", DRW_ASM_VIEW, drwAsmView, WHY_ASM_VIEW},
        {"ribbon_partsList", DRW_PARTS_LIST, drwPartsList, WHY_ASM_VIEW},
        {"ribbon_drawingEdgeMark", DRW_VIEW, drwView, WHY_VIEW},
        {"ribbon_drawingCenterHole", DRW_VIEW, drwView, WHY_VIEW},
        {"ribbon_drawingMassCenter", DRW_VIEW, drwView, WHY_VIEW},
        {"viewPosLabel", DRW_ASM_VIEW, drwAsmView, WHY_ASM_VIEW},
        {"ribbon_drawingSelect", DRW, drw},
        {"ribbon_sheetText", DRW, drw},
        {"ribbon_sheetTable", DRW, drw},
        {"ribbon_drawingConsGroup", DRW_VIEW, drwView, WHY_VIEW},
        {"tool_consLine", DRW_VIEW, drwView, WHY_VIEW},
        {"tool_consCircle", DRW_VIEW, drwView, WHY_VIEW},
        {"tool_consArc", DRW_VIEW, drwView, WHY_VIEW},
        {"tool_consPitch", DRW_VIEW, drwView, WHY_VIEW},
        {"tool_consAxis", DRW_VIEW, drwView, WHY_VIEW},
        {"tree_newPart", PART_MODE, partMode},
        {"tree_newSheetPart", PART_MODE, partMode},
        {"tree_convertToSheet", PART_MODE, partMode},
        {"tree_convertToPart", PART_MODE, partMode},
        {"tree_shellSheets", PART_MODE, partMode},
        {"tree_shellSheetsEdit", PART_MODE, partMode},
        {"tree_updateGenerated", PART_MODE, partMode},
        {"tree_platesByPlane", PART_MODE, partMode},
        {"tree_platesEdit", PART_MODE, partMode},
        {"tree_developSheets", PART_MODE, partMode},
        {"tree_developEdit", PART_MODE, partMode},
        {"tree_cutToFlat", PART_MODE, partMode},
        {"tree_cutToFolded", PART_MODE, partMode},
        {"tree_createCutPlan", PART_MODE, partMode},
        {"tree_newAssembly", PART_MODE, partMode},
        {"tree_sketch", TREE_SKETCH, treeSketch},
        {"tree_exportSketch", PART_MODE, partMode},
        {"tree_properties", TREE_PROPS, treeProps},
        {"tree_newSpecification", ASM, asmCmd},
        {"tree_edit", PART_MODE, partMode},
        {"tree_extrude", PART_EDIT, partEdit},
        {"tree_revolve", PLAIN_EDIT, plainEdit},
        {"actionRepeatLast", REPEAT_LAST, repeatLast, "ui.main.repeatNoneWhy"},
    };
    return rules;
}

const CommandRule* commandRule(std::string_view name) {
    const CommandRule* prefix = nullptr;
    for (const auto& r : commandRules()) {
        if (r.name == name) return &r;
        if (!r.name.empty() && r.name.back() == '*') {
            const std::string_view p = r.name.substr(0, r.name.size() - 1);
            if (name.substr(0, p.size()) == p && name.size() > p.size() && (!prefix || p.size() > prefix->name.size() - 1)) prefix = &r;
        }
    }
    return prefix;
}

bool commandAvailable(std::string_view name, const AvailabilityState& s) {
    const CommandRule* r = commandRule(name);
    return !r || r->available(s);
}

const std::vector<std::string_view>& partRibbonLayout(bool sheet) {
    static const std::vector<std::string_view> plain = {
        "sketch", "sketch3d", "importVectors", "refPlaneGroup", "refAxisGroup", "|",
        "extrude", "revolve", "sweep", "loftGroup", "threadGroup", "gear", "freeform", "|",
        "fillet", "chamfer", "shell", "rib", "thicken", "surfaceTrim", "|",
        "patternGroup", "mirrorFeature", "|",
        "sheetMetal", "|",
        "section", "measure", "|",
        "roughnessGroup", "geometricGroup"};
    static const std::vector<std::string_view> sheetPart = {
        "sketch", "importVectors", "refPlaneGroup", "refAxisGroup", "|",
        "sheetMetal", "sheetWall", "sheetFlange", "sheetBend", "sheetCut", "sheetUnfold", "|",
        "extrude", "threadGroup", "gear", "|",
        "fillet", "chamfer", "sheetRoundAll", "|",
        "patternGroup", "mirrorFeature", "|",
        "section", "measure", "|",
        "roughnessGroup", "geometricGroup"};
    return sheet ? sheetPart : plain;
}

const std::vector<const char*>& partKindTreeItems(bool sheetPart) {
    static const std::vector<const char*> sheet = {"tree_convertToPart"};
    static const std::vector<const char*> plain = {"tree_convertToSheet", "tree_shellSheets", "tree_platesByPlane", "tree_developSheets"};
    return sheetPart ? sheet : plain;
}

bool sketchOnFlat(const doc::Document& d, const std::string& sketch) {
    if (d.elements().empty()) return false;
    const auto f = d.active().find(sketch);
    return f && f->sketchData() && f->sketchData()->plane.sheetFlat;
}

bool sheetRibbon(const AvailabilityState& s) { return s.kind == ElementKind::Part && s.sheetPart; }

int assemblyInstanceCount(const doc::Element& el, const regen::AssemblyState* published) {
    int n = int(el.instances().size());
    if (!published) return n;
    for (const auto& e : published->instances) {
        const std::string& owner = !e.frame.empty() ? e.frame : e.connection;
        if (owner.empty() || owner.find('/') != std::string::npos || e.path.size() <= owner.size() || e.path.compare(0, owner.size(), owner) != 0 || e.path[owner.size()] != '/') continue;
        if (e.path.find('/', owner.size() + 1) == std::string::npos) ++n;
    }
    return n;
}

}
