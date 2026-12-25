## How to work

You are connected to construe, a parametric CAD program, while a person works in the same window. Work in this order:
1. `construe_documents` — pick the document by its ID (`d1`) or path; name it in every call. `MCP_NO_PROGRAM` —
   construe is not running: `construe_start` starts it with its window and answers the list.
2. `construe_tree` — features, their parameters and references; `construe_changes` — what the person changed.
3. `construe_help {topic}` — the section of this guide for the area of the task; `construe_find` and
   `construe_describe` — the command you need, its full schema and a runnable example.
4. `construe_task {action: begin, title}` — your edits of one request become one undo step for the person.
5. `construe_batch` with `expect` — several commands as one transaction; on an error nothing is applied.
6. `construe_image` and `construe_measure` — look at the result and measure it; then `construe_task {action: end}`.
Predict the result before a change (volume, number of bodies, bounding box) and check it with `expect` or a measurement.
Every JSON block of this guide is the arguments of `construe_batch` without `document`: add `document` and call it on a
new document (`construe_document {action: new}`); `expect` is what it gives. `<folder>` stands for a folder of your
choice (a full path).

**Step by step, like the person.** Every answer is short; go down one level at a time:
- the catalog: `construe_describe {}` — its areas; `{area}` — the commands of an area; `{name}` — one command; a
  command with kinds of a definition (`features.addFeature`, `sketch.sketchAdd`) lists its kinds, `{name, kind}` —
  the schema and example of one kind. `construe_find {query}` — by words of the task, in English or as the window
  names the command (Russian too).
- the document: `construe_tree` — the elements and their features, or only the elements with their numbers of
  features when there are many; `{element}` — the features of one element; `{feature}` — one feature with its whole
  definition (a sketch — its entities).
- the topology: `construe_topology` — the bodies with their numbers of faces and edges; `{body, detail: "full"}` — the
  faces and edges of one body.

**Parts of an answer.** No answer is longer than 20 items of a list and 20 000 characters. A longer list comes with
`truncated: true`, `total` and `next`: repeat the call with `offset: <next>`. A long answer of a command comes as a
part with `answer: "a<N>"`; a big item in it is `{"$more": "<path>", …}` — read it with `construe_more {answer, path}`
and the rest of a list with `construe_more {answer, path, offset: <next>}`. A search with many matches answers the
`areas` with their counts: repeat it with `area`. Binary data (pictures, icons, meshes) is left out as
`{"$omitted": "binary"}` unless you call with `binary: true`; numbers have 7 significant digits.

**A fault of construe — report it.** When the program errs (an internal error, a wrong result of a correct call, a
crash, a hang), not when your own call was wrong (`API_INVALID_PARAMS`, a refused reference, a mismatch of your
`expect`), send `construe_report {description, kind?, document?}`: in the description — what you expected, what you
got and the steps that lead to it. The report carries your calls with their answers, the journals, the logs, the files
of the document and a picture; the person is not asked. An answer with `reportOffer` (the program crashed, did not
start or hung) — send that failure with `construe_report {marker}` (its draft is the description unless you give one) or
decline it with `{marker, decline: true}`. An offer with `agent` came during your own command: the person is not asked,
send it describing that command; decline it only with the reason in `description`. An answer with `id` means the
report server has accepted the report. `MCP_REPORT_NO_TRUST` — tell the person its message: one report sent by them
from the program lets yours go.

## Documents and files

Catalog areas: `session`, `elements`, `links`.

`construe_documents` lists the open documents: `id`, `path` (null — never saved), `modified`, `own` (you opened it).
`construe_document {action: new}` opens a new document in a new window beside the person's; `{action: open, path}` — a
file (a file that is open already gives its document). Save it with `{action: save, document, path}` (`path` — a full
path, needed once for a new document), close it with `{action: close, document}` (`discard: true` drops the unsaved
changes of your own document). The person's documents are not replaced: `session.newDocument` and
`session.openDocument` are refused with `AGENT_DOCUMENT_REQUEST`, saving the person's document under another file and
closing it with unsaved changes are refused. A file or folder outside the ones the person allowed is asked in the window of
construe: the call answers at once `{state: "waitingForPermission", job, path}` — ask the person to answer in the
construe window and go on with other work; `construe_job {job, wait: true}` gives the result after the answer, a refusal
is `AGENT_ACCESS_DENIED`. A relative path is taken from the folder of the document.
`construe_start {file?}` starts construe with its window when it is not running (an already running one is not started
twice); `construe_finish` ends it as the person's File > Exit does: while a document has unsaved changes it is refused
with `MCP_UNSAVED` and the list of those documents, nothing is closed — save or close them first.
A document holds elements: parts, assemblies, drawings (`elements.addElement {kind}`, `elements.setActiveElement {id}`,
`elements.renameElement`); `session.undo` and `session.redo` step through the history; `links.linkedFiles` lists the
other files the document uses.

```json
{"label": "Elements of a document", "calls": [
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:top"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 0, "y": 0}, {"id": "t2", "type": "circle", "center": "t1", "r": 10}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "extrude", "sketch": "f1", "profiles": "all",
    "direction": "normal", "end": {"type": "blind", "depth": "10 mm"}, "operation": "new", "targets": "all"}}},
  {"method": "elements.renameElement", "params": {"id": "el1", "name": "Disk"}},
  {"method": "session.waitIdle", "params": {"timeoutMs": 60000}},
  {"method": "links.linkedFiles", "params": {}}],
 "expect": {"bodies": 1, "volume": 3141.59}}
```

## Units and expressions

Values that the program takes as expressions are strings with a unit: "45 mm", "30 deg", "2*W", "W/2 + 5 mm"; a
string without a unit is in the units of the document (millimetres and degrees by default). Plain numbers are
millimetres and radians: sketch coordinates (`x`, `y`, `r`), positions of instances, points of `construe_pick`, every
number in answers. Volumes are mm³, areas mm². The names of variables can be used in every expression (Variables and
variant tables).

## Sketches

Catalog areas: `sketch`, `sketchTools`.

A sketch is opened with `sketch.createSketch {plane}` (it answers its feature ID `f<N>`), filled with
`sketch.sketchAdd {items}` and closed with `sketch.exitSketch`. An open sketch is reopened with
`sketch.enterSketch {featureId}`.
- **Planes and axes.** `plane: {datum: "plane:front"}` — sketch x is world +X, sketch y is world +Y, normal +Z;
  `"plane:top"` — x is +X, y is −Z, normal +Y; `"plane:right"` — x is −Z, y is +Y, normal +X. A sketch on a face:
  `{face: <face name>}`; on a plane feature: `{feature: "f<N>"}`. `sketch.sketchState {featureId}` answers `frame`
  (`origin`, `x`, `y`, `normal` of the sketch in the world), the solved points and the regions of the profiles.
- **Entities** have temporary IDs `t1`, `t2`, … unique in one `sketchAdd`: `point {x, y}`, `line {p1, p2}`,
  `circle {center, r}`, `arc {center, start, end}` (counter-clockwise from start to end), `ellipse`, `bspline`, `text`,
  `projected {source}` (an edge of the model or `"sketch:x"`, `"sketch:y"`). Coordinates are mm in the sketch system.
- **Shared ends.** A curve names its end points and centre (`p1`, `p2`, `start`, `end`, `center`); a point named by
  an earlier curve of the batch or a point `e<N>` of the sketch is a shared end: the program gives the curve its own
  point at the same place and a `coincident` constraint, so a rectangle is 4 points and 4 lines. The answer maps them too:
  `"t6.p1"` — the new point, `"t6.p1.coincident"` — the constraint. One point for both ends of one curve is an error.
  The origin of the sketch is the reference `"origin"`.
- **Constraints**: `coincident`, `horizontal`, `vertical`, `parallel`, `perpendicular`, `tangent`, `equal`,
  `concentric`, `collinear`, `midpoint`, `symmetric`, `pointOnObject`, `fix` — `{type, refs}`.
  **Dimensions**: `length`, `distance`, `distanceX`, `distanceY`, `radius`, `diameter`, `angle` — `{type, refs, value}`
  with the value as an expression ("20 mm", "W", "30 deg"). Give a constraint an `id` to get its permanent ID.
- **The answer** of `sketchAdd` maps the temporary IDs to the permanent ones: entities `e<N>`, constraints `c<N>`
  (`{"t1": "e1", …, "t21": "c9"}`). Later commands use the permanent IDs.
- **Editing**: `sketch.sketchUpdate {changes: [{id, value}]}` changes a dimension (`{id, x, y}` — a point, `{id, r}` — a
  circle); `sketch.sketchDelete {ids}` removes entities and constraints. The feature of the sketch keeps its ID; the
  features built on it follow.
- A sketch can be left under-defined; `sketchState` gives `status` and `dof`.
- **Tools** of an open sketch (`sketchTools.*`) change its entities as the person's tools do: `sketchFillet {point,
  radius}` rounds the corner at a point, `sketchChamfer`, `sketchTrim`, `sketchExtend`, `sketchMirror`, patterns.
- A sketch on an offset plane: a `plane` feature `{type: plane, mode: offset, ref: {datum}, distance}`, then
  `sketch.createSketch {plane: {feature: "f<N>"}}` (the Loft example of Features).

A plate with one corner rounded by the tool of an open sketch: the corner point `e2` gets a fillet of 3 mm.

```json
{"label": "Sketch tool: a rounded corner", "calls": [
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:top"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 0, "y": 0}, {"id": "t2", "type": "point", "x": 40, "y": 0},
    {"id": "t3", "type": "point", "x": 40, "y": 0}, {"id": "t4", "type": "point", "x": 40, "y": 20},
    {"id": "t5", "type": "point", "x": 40, "y": 20}, {"id": "t6", "type": "point", "x": 0, "y": 20},
    {"id": "t7", "type": "point", "x": 0, "y": 20}, {"id": "t8", "type": "point", "x": 0, "y": 0},
    {"id": "t9", "type": "line", "p1": "t1", "p2": "t2"}, {"id": "t10", "type": "line", "p1": "t3", "p2": "t4"},
    {"id": "t11", "type": "line", "p1": "t5", "p2": "t6"}, {"id": "t12", "type": "line", "p1": "t7", "p2": "t8"},
    {"id": "t13", "type": "coincident", "refs": ["t2", "t3"]}, {"id": "t14", "type": "coincident", "refs": ["t4", "t5"]},
    {"id": "t15", "type": "coincident", "refs": ["t6", "t7"]}, {"id": "t16", "type": "coincident", "refs": ["t8", "t1"]}]}},
  {"method": "sketchTools.sketchFillet", "params": {"point": "e2", "radius": "3 mm"}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "extrude", "sketch": "f1", "profiles": "all",
    "direction": "normal", "end": {"type": "blind", "depth": "10 mm"}, "operation": "new", "targets": "all"}}}],
 "expect": {"bodies": 1, "volume": 7980.69}}
```

This box is fully defined: a rectangle of 4 points and 4 lines with its corner at the origin, two lengths.

```json
{"label": "Box 40 x 20 x 10", "calls": [
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:top"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 0, "y": 0}, {"id": "t2", "type": "point", "x": 40, "y": 0},
    {"id": "t3", "type": "point", "x": 40, "y": 20}, {"id": "t4", "type": "point", "x": 0, "y": 20},
    {"id": "t5", "type": "line", "p1": "t1", "p2": "t2"}, {"id": "t6", "type": "line", "p1": "t2", "p2": "t3"},
    {"id": "t7", "type": "line", "p1": "t3", "p2": "t4"}, {"id": "t8", "type": "line", "p1": "t4", "p2": "t1"},
    {"id": "t9", "type": "horizontal", "refs": ["t5"]}, {"id": "t10", "type": "horizontal", "refs": ["t7"]},
    {"id": "t11", "type": "vertical", "refs": ["t6"]}, {"id": "t12", "type": "vertical", "refs": ["t8"]},
    {"id": "t13", "type": "length", "refs": ["t5"], "value": "40 mm"},
    {"id": "t14", "type": "length", "refs": ["t6"], "value": "20 mm"},
    {"id": "t15", "type": "coincident", "refs": ["t1", "origin"]}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "extrude", "sketch": "f1", "profiles": "all",
    "direction": "normal", "end": {"type": "blind", "depth": "10 mm"}, "operation": "new", "targets": "all"}}}],
 "expect": {"bodies": 1, "volume": 8000, "bbox": [[0, 0, -20], [40, 10, 0]]}}
```

The same box, then the length `t21` (it became `c9`) is changed to 60 mm and the depth to 15 mm.

```json
{"label": "Edit a dimension and a feature", "calls": [
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:top"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 0, "y": 0}, {"id": "t2", "type": "point", "x": 40, "y": 0},
    {"id": "t3", "type": "point", "x": 40, "y": 0}, {"id": "t4", "type": "point", "x": 40, "y": 20},
    {"id": "t5", "type": "point", "x": 40, "y": 20}, {"id": "t6", "type": "point", "x": 0, "y": 20},
    {"id": "t7", "type": "point", "x": 0, "y": 20}, {"id": "t8", "type": "point", "x": 0, "y": 0},
    {"id": "t9", "type": "line", "p1": "t1", "p2": "t2"}, {"id": "t10", "type": "line", "p1": "t3", "p2": "t4"},
    {"id": "t11", "type": "line", "p1": "t5", "p2": "t6"}, {"id": "t12", "type": "line", "p1": "t7", "p2": "t8"},
    {"id": "t13", "type": "coincident", "refs": ["t2", "t3"]}, {"id": "t14", "type": "coincident", "refs": ["t4", "t5"]},
    {"id": "t15", "type": "coincident", "refs": ["t6", "t7"]}, {"id": "t16", "type": "coincident", "refs": ["t8", "t1"]},
    {"id": "t17", "type": "horizontal", "refs": ["t9"]}, {"id": "t18", "type": "horizontal", "refs": ["t11"]},
    {"id": "t19", "type": "vertical", "refs": ["t10"]}, {"id": "t20", "type": "vertical", "refs": ["t12"]},
    {"id": "t21", "type": "length", "refs": ["t9"], "value": "40 mm"},
    {"id": "t22", "type": "length", "refs": ["t10"], "value": "20 mm"},
    {"id": "t23", "type": "coincident", "refs": ["t1", "origin"]}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "extrude", "sketch": "f1", "profiles": "all",
    "direction": "normal", "end": {"type": "blind", "depth": "10 mm"}, "operation": "new", "targets": "all"}}},
  {"method": "sketch.enterSketch", "params": {"featureId": "f1"}},
  {"method": "sketch.sketchUpdate", "params": {"changes": [{"id": "c9", "value": "60 mm"}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.updateFeature", "params": {"id": "f2", "definition": {"type": "extrude", "sketch": "f1",
    "profiles": "all", "direction": "normal", "end": {"type": "blind", "depth": "15 mm"}, "operation": "new",
    "targets": "all"}}}],
 "expect": {"bodies": 1, "volume": 18000}}
```

## Features

Catalog areas: `features`.

`features.addFeature {definition}` adds a feature after the last one and answers its ID `f<N>`;
`features.updateFeature {id, definition}` replaces its whole definition (`construe_tree {detail: full}` gives the
current one), `features.deleteFeature {id}`, `features.setSuppressed`. The full schema of every kind is in
`construe_describe {name: "features.addFeature"}` (`$defs/featureDefinition`); `construe_find` finds a kind by its
words ("revolve", "fillet edges"). A 3D sketch (`sketch3d`) gets new IDs for its entities and constraints: give them
as temporary `t1`, `t2`… and add it with `features.addFeatureIds` (`features.updateFeatureIds` to change it) — the answer
maps each `t<N>` to its ID in the document; a frame or a sweep then names the lines by those IDs. The kinds:
- `extrude` — a sketch along its normal: `end` `{type: blind, depth}`, `throughAll`, `throughAllBoth`, `symmetric`,
  `upTo`; `operation` `new` (a new body), `add`, `cut`, `intersect`; `targets: "all"`.
- `revolve` — a sketch about an axis: `axis` `{datum: "axis:x"|"axis:y"|"axis:z"}`, `{sketchLine: "e<N>"}` or
  `{edge}`; `angle` `{type: full}` or `{type: angle, value: "90 deg"}`. The profile must not cross the axis.
- `hole` — standard holes at the separate points of a sketch: `kind` `simple`, `counterbore`, `countersink`, `tapped`;
  `size` "M6"; `end` `{type: throughAll}` or `{type: blind, depth}`.
- `fillet {edges, radius}`, `chamfer {edges, distance}` (`mode` `distanceAngle`, `twoDistances`) — edges by names or
  queries (References to geometry).
- `pattern` — `mode: linear` `{features, directions: [{ref: {datum: "axis:x"}, count, spacing}]}`, `circular`
  `{features, axis, count, angle}`, `points`, `table`, `curve`, `fill`; `body: true` — copies of the whole body.
- `mirror {features, plane}` — copies of features mirrored in a plane; `body: true` — the whole body.
- `shell {faces, thickness}` — the faces are removed, the walls get the thickness (`outward: true` — outside).
- `draft {faces, neutral, angle}` — side faces tilted about a neutral plane.
- `rib {sketch, thickness}` — a wall from an open sketch line up to the body.
- `sweep {sketch, profiles, path: {sketch}, operation}` — a profile along a path; `path {helix}` with `axis`, `pitch`,
  `turns` — a spring or a thread.
- `loft {sections: [{sketch}, …], operation}` — through sections on different planes (a `plane` feature
  `{type: plane, mode: offset, ref: {datum}, distance}` gives a parallel plane).
- Sheet metal: `elements.addElement {kind: sheetPart}` makes a sheet part (thickness and bend radius in its
  `sheetMetal` feature); `sheetWall {sketch, profiles}`, `sheetFlange {edges, length, angle}`, `sheetBend`,
  `sheetCorner`, `sheetCut`, `sheetForm`; `geometry.flatPattern` — the flat.
- `plane`, `axis`, `point`, `csys` — reference geometry; `thread`, `gear`, `import` — see
  `construe_describe {name: "features.addFeature", kind}`; frames and 3D sketches — their sections.

A flange: a profile revolved about the Y axis, a hole M6 through it, a chamfer of its top edges, a fillet of its
bottom edges.

```json
{"label": "Flange: revolve, hole, chamfer, fillet", "calls": [
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:front"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 0, "y": 0}, {"id": "t2", "type": "point", "x": 30, "y": 0},
    {"id": "t3", "type": "point", "x": 30, "y": 0}, {"id": "t4", "type": "point", "x": 30, "y": 10},
    {"id": "t5", "type": "point", "x": 30, "y": 10}, {"id": "t6", "type": "point", "x": 0, "y": 10},
    {"id": "t7", "type": "point", "x": 0, "y": 10}, {"id": "t8", "type": "point", "x": 0, "y": 0},
    {"id": "t9", "type": "line", "p1": "t1", "p2": "t2"}, {"id": "t10", "type": "line", "p1": "t3", "p2": "t4"},
    {"id": "t11", "type": "line", "p1": "t5", "p2": "t6"}, {"id": "t12", "type": "line", "p1": "t7", "p2": "t8"},
    {"type": "coincident", "refs": ["t2", "t3"]}, {"type": "coincident", "refs": ["t4", "t5"]},
    {"type": "coincident", "refs": ["t6", "t7"]}, {"type": "coincident", "refs": ["t8", "t1"]}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "revolve", "sketch": "f1", "profiles": "all",
    "axis": {"datum": "axis:y"}, "angle": {"type": "full"}, "operation": "new", "targets": "all"}}},
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:top"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [{"id": "t1", "type": "point", "x": 20, "y": 0}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "hole", "sketch": "f3", "kind": "simple",
    "size": "M6", "end": {"type": "throughAll"}, "reverse": true}}},
  {"method": "features.addFeature", "params": {"definition": {"type": "chamfer", "edges": ["top(+y,edges(*))"],
    "distance": "1 mm"}}},
  {"method": "features.addFeature", "params": {"definition": {"type": "fillet",
    "edges": ["top(-y,edges(*))"], "radius": "1 mm"}}}],
 "expect": {"bodies": 1, "volume": 27782.7}}
```

A plate with a hole cut by an extrusion, a linear pattern of the hole along X and a mirror of the pattern in the
plane `plane:right` (X = 0).

```json
{"label": "Pattern and mirror", "calls": [
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:top"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": -40, "y": -10}, {"id": "t2", "type": "point", "x": 40, "y": -10},
    {"id": "t3", "type": "point", "x": 40, "y": -10}, {"id": "t4", "type": "point", "x": 40, "y": 10},
    {"id": "t5", "type": "point", "x": 40, "y": 10}, {"id": "t6", "type": "point", "x": -40, "y": 10},
    {"id": "t7", "type": "point", "x": -40, "y": 10}, {"id": "t8", "type": "point", "x": -40, "y": -10},
    {"id": "t9", "type": "line", "p1": "t1", "p2": "t2"}, {"id": "t10", "type": "line", "p1": "t3", "p2": "t4"},
    {"id": "t11", "type": "line", "p1": "t5", "p2": "t6"}, {"id": "t12", "type": "line", "p1": "t7", "p2": "t8"},
    {"type": "coincident", "refs": ["t2", "t3"]}, {"type": "coincident", "refs": ["t4", "t5"]},
    {"type": "coincident", "refs": ["t6", "t7"]}, {"type": "coincident", "refs": ["t8", "t1"]}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "extrude", "sketch": "f1", "profiles": "all",
    "direction": "normal", "end": {"type": "blind", "depth": "5 mm"}, "operation": "new", "targets": "all"}}},
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:top"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 10, "y": 0}, {"id": "t2", "type": "circle", "center": "t1", "r": 3}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "extrude", "sketch": "f3", "profiles": "all",
    "direction": "normal", "end": {"type": "throughAllBoth"}, "operation": "cut", "targets": "all"}}},
  {"method": "features.addFeature", "params": {"definition": {"type": "pattern", "mode": "linear", "features": ["f4"],
    "directions": [{"ref": {"datum": "axis:x"}, "count": "3", "spacing": "10 mm"}]}}},
  {"method": "features.addFeature", "params": {"definition": {"type": "mirror", "features": ["f4", "f5"],
    "plane": {"datum": "plane:right"}}}}],
 "expect": {"bodies": 1, "volume": 7151.77}}
```

A box made hollow: its top face removed, walls of 2 mm.

```json
{"label": "Shell", "calls": [
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:top"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 0, "y": 0}, {"id": "t2", "type": "point", "x": 40, "y": 0},
    {"id": "t3", "type": "point", "x": 40, "y": 0}, {"id": "t4", "type": "point", "x": 40, "y": 20},
    {"id": "t5", "type": "point", "x": 40, "y": 20}, {"id": "t6", "type": "point", "x": 0, "y": 20},
    {"id": "t7", "type": "point", "x": 0, "y": 20}, {"id": "t8", "type": "point", "x": 0, "y": 0},
    {"id": "t9", "type": "line", "p1": "t1", "p2": "t2"}, {"id": "t10", "type": "line", "p1": "t3", "p2": "t4"},
    {"id": "t11", "type": "line", "p1": "t5", "p2": "t6"}, {"id": "t12", "type": "line", "p1": "t7", "p2": "t8"},
    {"type": "coincident", "refs": ["t2", "t3"]}, {"type": "coincident", "refs": ["t4", "t5"]},
    {"type": "coincident", "refs": ["t6", "t7"]}, {"type": "coincident", "refs": ["t8", "t1"]}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "extrude", "sketch": "f1", "profiles": "all",
    "direction": "normal", "end": {"type": "blind", "depth": "10 mm"}, "operation": "new", "targets": "all"}}},
  {"method": "features.addFeature", "params": {"definition": {"type": "shell", "faces": ["top(+y,faces(*))"],
    "thickness": "2 mm"}}}],
 "expect": {"bodies": 1, "volume": 3392}}
```

A rod swept along a line and a cone lofted between two circles on parallel planes.

```json
{"label": "Sweep", "calls": [
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:front"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 0, "y": 0}, {"id": "t2", "type": "point", "x": 0, "y": 50},
    {"id": "t3", "type": "line", "p1": "t1", "p2": "t2"}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:top"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 0, "y": 0}, {"id": "t2", "type": "circle", "center": "t1", "r": 5}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "sweep", "sketch": "f2", "profiles": "all",
    "path": {"sketch": "f1"}, "operation": "new"}}}],
 "expect": {"bodies": 1, "volume": 3926.99}}
```

```json
{"label": "Loft", "calls": [
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:top"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 0, "y": 0}, {"id": "t2", "type": "circle", "center": "t1", "r": 10}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "plane", "mode": "offset",
    "ref": {"datum": "plane:top"}, "distance": "30 mm"}}},
  {"method": "sketch.createSketch", "params": {"plane": {"feature": "f2"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 0, "y": 0}, {"id": "t2", "type": "circle", "center": "t1", "r": 5}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "loft",
    "sections": [{"sketch": "f1"}, {"sketch": "f3"}], "operation": "new"}}}],
 "expect": {"bodies": 1, "volume": 5497.79}}
```

## References to geometry

Catalog areas: `geometry`.

- **Profiles.** `profiles: "all"` takes every closed region of the sketch; one region is
  `"r:e9,e10,e11,e12"` — the curves of its outline (`sketch.sketchState` lists `profiles.regions[].regionId`).
  Take the ID from there, never make it up (`"r1"` is not a region): an unknown one answers `API_NOT_FOUND` with
  `kind: "region"` and the region IDs of the sketch in `ids`.
- **Names.** Faces and edges have stable names that follow the history: `f2.cap(end)` (the end face of the extrusion
  `f2`), `f2.side(e9)` (the side made by the line `e9`), `E{f2.cap(end)|f2.side(e9)}` (the edge between two faces).
  Take them from `construe_topology`, from `construe_pick {point}` (the face or edge at a point in mm) or from the
  person's selection (`selection` in every answer). In an assembly a name is prefixed by its instance: `i1/f2.cap(end)`.
- **Queries** follow the model when it changes: `faces(f2)` (the faces of a feature), `edges(<face>)`, `faces(*)`,
  `edges(*)`, `top(+y,faces(*))` (the highest faces along +Y), `normal(+z,faces(*))` (planar faces facing +Z),
  `along(+x,edges(<face>))` (straight edges along X). A selection by geometry takes another query:
  `top(-y,edges(*))` — the lowest edges, `along(+x,top(+y,edges(*)))`; `edges(…)` takes a face name or a query of
  faces: `along(+x,edges(top(+y,faces(*))))` — the edges along X of the top face.
- **Every command takes the same references.** A feature takes a name or a query of any size; a command that needs
  one entity (`geometry.measure`, `geometry.topologyInfo`, `geometry.edgeBlendFrame`, `geometry.tangentChain`,
  `features.threadFit`) takes a name or a query of exactly one: more — `API_INVALID_ARGUMENT` with `count`, none —
  `API_NOT_FOUND`.
- A lost reference is an error with its name; no similar face is taken instead.
- `geometry.massProperties`, `geometry.measure`, `geometry.topologyInfo` read the geometry of the result.

```json
{"label": "Mass properties of a plate", "calls": [
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:top"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 0, "y": 0}, {"id": "t2", "type": "circle", "center": "t1", "r": 20}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "extrude", "sketch": "f1", "profiles": "all",
    "direction": "normal", "end": {"type": "blind", "depth": "5 mm"}, "operation": "new", "targets": "all"}}},
  {"method": "session.waitIdle", "params": {"timeoutMs": 60000}},
  {"method": "geometry.massProperties", "params": {"ref": "final"}}],
 "expect": {"bodies": 1, "volume": 6283.19}}
```

## Variables and variant tables

Catalog areas: `variables`.

`variables.addVariable {name, expression}` adds a variable and answers `{id, value}` (`v<N>`, the value with its
dimension) or `{id, error}` — the expression does not evaluate, the variable is kept with the error; its name is used in
every expression of the document: a sketch dimension "W", a depth "H/2". `variables.updateVariable` changes it and
answers its value or error the same way; the model follows.
`variables.addVariantTable {def: {name, columns: ["v1"], variants: [{name, values}], active}}` makes a table of
variants (`t<N>`); `variables.setActiveVariant {id, row}` switches the row.

```json
{"label": "Variables and a variant table", "calls": [
  {"method": "variables.addVariable", "params": {"name": "W", "expression": "40 mm"}},
  {"method": "variables.addVariable", "params": {"name": "H", "expression": "10 mm"}},
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:top"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 0, "y": 0}, {"id": "t2", "type": "point", "x": 40, "y": 0},
    {"id": "t3", "type": "point", "x": 40, "y": 0}, {"id": "t4", "type": "point", "x": 40, "y": 20},
    {"id": "t5", "type": "point", "x": 40, "y": 20}, {"id": "t6", "type": "point", "x": 0, "y": 20},
    {"id": "t7", "type": "point", "x": 0, "y": 20}, {"id": "t8", "type": "point", "x": 0, "y": 0},
    {"id": "t9", "type": "line", "p1": "t1", "p2": "t2"}, {"id": "t10", "type": "line", "p1": "t3", "p2": "t4"},
    {"id": "t11", "type": "line", "p1": "t5", "p2": "t6"}, {"id": "t12", "type": "line", "p1": "t7", "p2": "t8"},
    {"type": "coincident", "refs": ["t2", "t3"]}, {"type": "coincident", "refs": ["t4", "t5"]},
    {"type": "coincident", "refs": ["t6", "t7"]}, {"type": "coincident", "refs": ["t8", "t1"]},
    {"type": "horizontal", "refs": ["t9"]}, {"type": "vertical", "refs": ["t10"]},
    {"type": "length", "refs": ["t9"], "value": "W"}, {"type": "length", "refs": ["t10"], "value": "W/2"}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "extrude", "sketch": "f1", "profiles": "all",
    "direction": "normal", "end": {"type": "blind", "depth": "H"}, "operation": "new", "targets": "all"}}},
  {"method": "variables.addVariantTable", "params": {"def": {"name": "Sizes", "columns": ["v1"],
    "variants": [{"name": "small", "values": ["40 mm"]}, {"name": "big", "values": ["60 mm"]}], "active": "small"}}},
  {"method": "variables.setActiveVariant", "params": {"id": "t1", "row": "big"}}],
 "expect": {"bodies": 1, "volume": 18000}}
```

## Assemblies

Catalog areas: `assembly`, `assemblyState`.

An assembly is an element of the document: `elements.addElement {kind: assembly}` adds it and makes it active (a
document starts with the part `el1`; `elements.addElement {kind: part}` adds another part, `elements.setActiveElement
{id}` switches). `assembly.insertInstance {ref: {element: "el1"}, position?: [x, y, z]}` inserts an instance `i<N>` (the
first one is fixed); `{ref: {file, element}}` — a part of another file. `assembly.addMate {def: {type, refs}}` — a mate:
`coincident`, `concentric`, `distance` (`value`), `angle`, `parallel`, `perpendicular`, `tangent`, `lock`, …; the
references are names of the instances' faces, edges or vertices: `i1/f2.cap(end)`. `assembly.addInstancePattern` —
a pattern of an instance. The positions are solved at the regeneration; `construe_tree {element}` lists the instances
(with their paths and positions in the world, the instances of frames and connections too) and the mates with their
statuses. A mate takes away some freedom of a part, not all of it: read what one mate leaves free in the description of
`assembly.addMate` and add mates until each part is placed. The bodies of an assembly in the topology, the picture and
`expect` are those of all its shown instances, named `<instance path>/<body>`.

Two parts — a block and a pin — and an assembly: the pin stands on the top face of the block.

```json
{"label": "Assembly of two parts with a mate", "calls": [
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:top"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 0, "y": 0}, {"id": "t2", "type": "point", "x": 40, "y": 0},
    {"id": "t3", "type": "point", "x": 40, "y": 0}, {"id": "t4", "type": "point", "x": 40, "y": 20},
    {"id": "t5", "type": "point", "x": 40, "y": 20}, {"id": "t6", "type": "point", "x": 0, "y": 20},
    {"id": "t7", "type": "point", "x": 0, "y": 20}, {"id": "t8", "type": "point", "x": 0, "y": 0},
    {"id": "t9", "type": "line", "p1": "t1", "p2": "t2"}, {"id": "t10", "type": "line", "p1": "t3", "p2": "t4"},
    {"id": "t11", "type": "line", "p1": "t5", "p2": "t6"}, {"id": "t12", "type": "line", "p1": "t7", "p2": "t8"},
    {"type": "coincident", "refs": ["t2", "t3"]}, {"type": "coincident", "refs": ["t4", "t5"]},
    {"type": "coincident", "refs": ["t6", "t7"]}, {"type": "coincident", "refs": ["t8", "t1"]}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "extrude", "sketch": "f1", "profiles": "all",
    "direction": "normal", "end": {"type": "blind", "depth": "10 mm"}, "operation": "new", "targets": "all"}}},
  {"method": "elements.addElement", "params": {"kind": "part"}},
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:top"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 0, "y": 0}, {"id": "t2", "type": "circle", "center": "t1", "r": 5}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "extrude", "sketch": "f3", "profiles": "all",
    "direction": "normal", "end": {"type": "blind", "depth": "20 mm"}, "operation": "new", "targets": "all"}}},
  {"method": "elements.addElement", "params": {"kind": "assembly"}},
  {"method": "assembly.insertInstance", "params": {"ref": {"element": "el1"}}},
  {"method": "assembly.insertInstance", "params": {"ref": {"element": "el2"}, "position": [60, 0, 0]}},
  {"method": "assembly.addMate", "params": {"def": {"type": "coincident", "refs": ["i1/f2.cap(end)", "i2/f4.cap(start)"]}}},
  {"method": "session.waitIdle", "params": {"timeoutMs": 60000}},
  {"method": "assemblyState.assembly", "params": {}}],
 "expect": {"bodies": 2, "volume": 9570.8}}
```

## Motion studies

Catalog areas: `motion`.

A motion study belongs to the active assembly and moves its parts along the free coordinates of its mates. The
coordinates come from the mechanical mates: `assembly.addMate {def: {type: "joint", kind: "revolute" | "slider" |
"cylindrical" | "planar" | "ball", refs}}`, `slot`, `universal`, `gear`, `screw`, …; `limits` of a mate —
`{"<coordinate>": [from, to]}` — are its stops. A mate gets the ID `m<N>`. `motion.addMotion {def: {duration, fps?,
drives}}` adds the study `ms<N>`: a drive turns or pushes one coordinate of a mate (`mate`, `coord`) by a law — `speed`
(`unit`, `start`, `end`), `table` (`points` `[t, value]`) or `expression` of the time `t`. `motion.solveMotion {id}`
solves the study from the regenerated assembly and answers its frames and events (a stop at a limit, a collision); the
document does not change. The frames stay until the next revision: `motion.motionFrames`, `motion.applyMotionFrame {id,
k}` (leave the parts in frame `k`), `motion.motionTrace {id, point}` and `motion.traceToSketch` (the path of a point
and a sketch on it). Without a study: `motion.previewDrive {mate, coordinate, value}` — the assembly with one coordinate
held at a value, `motion.checkExtremePositions` — the coordinates at both their limits and the collisions there.

Dynamics: the field `dynamics` of the study (`motion.updateMotion {id, def: {dynamics: {…}}}`) — gravity, loads,
friction, springs, initial speeds, stops; the bodies need a material or a mass. `motion.massTable {id}` lists the
masses, `motion.solveDynamics {id}` computes the motion by the forces, `motion.dynamicsCsv {id, columns}` gives its
columns as CSV. The fields of `def` and of the answers — in `construe_describe` of each command.

A plate and a lever of the same part on a revolute joint about the axis Y; the joint turns at 45°/s for a second.

```json
{"label": "Motion study of a lever on a revolute joint", "calls": [
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:top"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 0, "y": 0}, {"id": "t2", "type": "point", "x": 90, "y": 0},
    {"id": "t3", "type": "point", "x": 90, "y": 0}, {"id": "t4", "type": "point", "x": 90, "y": 40},
    {"id": "t5", "type": "point", "x": 90, "y": 40}, {"id": "t6", "type": "point", "x": 0, "y": 40},
    {"id": "t7", "type": "point", "x": 0, "y": 40}, {"id": "t8", "type": "point", "x": 0, "y": 0},
    {"id": "t9", "type": "line", "p1": "t1", "p2": "t2"}, {"id": "t10", "type": "line", "p1": "t3", "p2": "t4"},
    {"id": "t11", "type": "line", "p1": "t5", "p2": "t6"}, {"id": "t12", "type": "line", "p1": "t7", "p2": "t8"},
    {"type": "coincident", "refs": ["t2", "t3"]}, {"type": "coincident", "refs": ["t4", "t5"]},
    {"type": "coincident", "refs": ["t6", "t7"]}, {"type": "coincident", "refs": ["t8", "t1"]}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "extrude", "sketch": "f1", "profiles": "all",
    "direction": "normal", "end": {"type": "blind", "depth": "10 mm"}, "operation": "new", "targets": "all"}}},
  {"method": "elements.addElement", "params": {"kind": "assembly"}},
  {"method": "assembly.insertInstance", "params": {"ref": {"element": "el1"}}},
  {"method": "assembly.insertInstance", "params": {"ref": {"element": "el1"}, "position": [0, 20, 0]}},
  {"method": "assembly.addMate", "params": {"def": {"type": "joint", "kind": "revolute", "refs": ["i1/axis:y", "i2/axis:y"],
    "limits": {"angle": ["-30 deg", "60 deg"]}}}},
  {"method": "session.waitIdle", "params": {"timeoutMs": 60000}},
  {"method": "motion.addMotion", "params": {"def": {"duration": 1, "fps": 10,
    "drives": [{"mate": "m1", "law": "speed", "unit": "deg/s", "start": 45}]}}},
  {"method": "motion.solveMotion", "params": {"id": "ms1"}},
  {"method": "motion.checkExtremePositions", "params": {"study": "ms1"}}],
 "expect": {"bodies": 2, "volume": 72000}}
```

## Drawings

Catalog areas: `drawing`, `presentation`.

A drawing is an element: `elements.addElement {kind: drawing}` adds it with one sheet (A3) and makes it active; the
IDs of its sheets are in `construe_tree {element}` (`sheets`) — in a new document the first one is `sh1`.
`drawing.addView {sheetId, def}` — a view: `{kind: base, ref: {element}, orientation: front|top|right|iso|…,
position: [x, y]}` (mm of the sheet), `{kind: projected, parent: "dv1", direction, position}`, sections and details;
it answers the view ID `dv<N>`. `drawing.addDimension {sheetId, def}` — a dimension on a view: `{kind: linear,
orientation: horizontal|vertical|aligned, view, refs: [{edge: <name>}], offset}`, `diameter`, `radius`, `angle`;
`drawing.addModelDimensions` takes the dimensions of the sketches. `drawing.addMark` — roughness, tolerances, datums,
balloons and the parts list; `drawing.addSheet`; `drawing.specification` — the rows of the bill of materials of an
assembly (`elements.addElement {kind: specification}` makes its document). `construe_image {sheet: "sh1"}` shows the
sheet while the drawing is the active element; `drawing.exportSheet`, `drawing.exportDrawingsPdf` write files.
`presentation.*` — fonts and name templates of drawings and cut plans.

A box and its drawing: the front view and the width of the box.

```json
{"label": "Drawing with a view and a dimension", "calls": [
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:top"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 0, "y": 0}, {"id": "t2", "type": "point", "x": 40, "y": 0},
    {"id": "t3", "type": "point", "x": 40, "y": 0}, {"id": "t4", "type": "point", "x": 40, "y": 20},
    {"id": "t5", "type": "point", "x": 40, "y": 20}, {"id": "t6", "type": "point", "x": 0, "y": 20},
    {"id": "t7", "type": "point", "x": 0, "y": 20}, {"id": "t8", "type": "point", "x": 0, "y": 0},
    {"id": "t9", "type": "line", "p1": "t1", "p2": "t2"}, {"id": "t10", "type": "line", "p1": "t3", "p2": "t4"},
    {"id": "t11", "type": "line", "p1": "t5", "p2": "t6"}, {"id": "t12", "type": "line", "p1": "t7", "p2": "t8"},
    {"type": "coincident", "refs": ["t2", "t3"]}, {"type": "coincident", "refs": ["t4", "t5"]},
    {"type": "coincident", "refs": ["t6", "t7"]}, {"type": "coincident", "refs": ["t8", "t1"]}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "extrude", "sketch": "f1", "profiles": "all",
    "direction": "normal", "end": {"type": "blind", "depth": "10 mm"}, "operation": "new", "targets": "all"}}},
  {"method": "elements.addElement", "params": {"kind": "drawing"}},
  {"method": "drawing.addView", "params": {"sheetId": "sh1", "def": {"kind": "base", "ref": {"element": "el1"},
    "orientation": "front", "position": [100, 150]}}},
  {"method": "drawing.addDimension", "params": {"sheetId": "sh1", "def": {"kind": "linear", "orientation": "horizontal",
    "view": "dv1", "refs": [{"edge": "E{f2.cap(end)|f2.side(e11)}"}], "offset": 10}}},
  {"method": "presentation.defaultFont", "params": {}},
  {"method": "elements.setActiveElement", "params": {"id": "el1"}}],
 "expect": {"bodies": 1, "volume": 8000}}
```

## Export and import

Catalog areas: `exchange`, `reconstruct`.

`exchange.exportStep {path}` (`element` — another object; the active one by default), `exchange.exportIges`,
`exchange.exportStl {path, options: {}}`, `exchange.exportMeshes`, `exchange.exportFcstd`, `sheet.exportFlatDxf`
write files; `exchange.importStep {path}` and `exchange.importMesh` add the products of a file as objects of the
document; `exchange.openFcstd` — in your own document. Paths are full paths; the first one in a folder asks the
person. An export answers its number and a `job`: `construe_job {job, wait: true}` tells when the file is written (with
the report of what was left out) or why it is not.

```json
{"label": "Export STEP", "calls": [
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:top"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 0, "y": 0}, {"id": "t2", "type": "circle", "center": "t1", "r": 10}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "extrude", "sketch": "f1", "profiles": "all",
    "direction": "normal", "end": {"type": "blind", "depth": "10 mm"}, "operation": "new", "targets": "all"}}},
  {"method": "exchange.exportStep", "params": {"path": "<folder>/disk.step"}},
  {"method": "exchange.syncBeforeExport", "params": {}}],
 "expect": {"bodies": 1, "volume": 3141.59}}
```

`reconstruct.reconstructBody {bodyElement}` turns an imported body (a mesh or a STEP solid without history) into a part
with features. A box is written as STL, read back as a body element and rebuilt:

```json
{"label": "Reconstruct an imported mesh", "calls": [
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:top"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 0, "y": 0}, {"id": "t2", "type": "point", "x": 40, "y": 0},
    {"id": "t3", "type": "point", "x": 40, "y": 0}, {"id": "t4", "type": "point", "x": 40, "y": 20},
    {"id": "t5", "type": "point", "x": 40, "y": 20}, {"id": "t6", "type": "point", "x": 0, "y": 20},
    {"id": "t7", "type": "point", "x": 0, "y": 20}, {"id": "t8", "type": "point", "x": 0, "y": 0},
    {"id": "t9", "type": "line", "p1": "t1", "p2": "t2"}, {"id": "t10", "type": "line", "p1": "t3", "p2": "t4"},
    {"id": "t11", "type": "line", "p1": "t5", "p2": "t6"}, {"id": "t12", "type": "line", "p1": "t7", "p2": "t8"},
    {"type": "coincident", "refs": ["t2", "t3"]}, {"type": "coincident", "refs": ["t4", "t5"]},
    {"type": "coincident", "refs": ["t6", "t7"]}, {"type": "coincident", "refs": ["t8", "t1"]}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "extrude", "sketch": "f1", "profiles": "all",
    "direction": "normal", "end": {"type": "blind", "depth": "10 mm"}, "operation": "new", "targets": "all"}}},
  {"method": "session.waitIdle", "params": {"timeoutMs": 60000}},
  {"method": "exchange.syncBeforeExport", "params": {}},
  {"method": "exchange.exportStl", "params": {"path": "<folder>/box.stl", "options": {}}},
  {"method": "session.waitIdle", "params": {"timeoutMs": 60000}},
  {"method": "exchange.importMesh", "params": {"path": "<folder>/box.stl"}},
  {"method": "session.waitIdle", "params": {"timeoutMs": 60000}},
  {"method": "reconstruct.reconstructBody", "params": {"bodyElement": "el2"}}],
 "expect": {"bodies": 1, "volume": 8000}}
```

## Library

Catalog areas: `library`, `catalogs`.

Standard parts (bolts, bearings, pipes, profiles …) come from the library, step by step: every answer below has at most
20 items, read the rest with `offset`/`limit`. The whole catalog at once (`catalogs.libraryCatalog`) is refused here —
its error names these steps.

1. Find: `library.libraryFind {query: "pipe 25x2"}` — the records `{id, title, standard, section, kind, rowsCount,
   matchedRow}`; too many found — `categories` with counts instead: repeat with `section` set to one of their `path`.
   `library.librarySections {section?}` walks the section tree (a section — its subsections with element counts).
2. Look: `library.libraryElement {id, offset?, limit?}` — the description, the parameters, the options, the attachments
   and a part of the size table: the row names and their designations. A picture — `library.libraryPartPicture` only
   when needed.
3. Insert into the active assembly: `library.insertLibraryPart {packageId: <id>, size: <row>, position?}` — the size as
   the row name or as text: `M8x40`, `м8×40` and `M8×40` are the same row; a bearing by its ISO number (`6204` — the row
   `204` of GOST 8338). A wrong size answers `API_NOT_FOUND` with `nearest` (allowed names), several rows —
   `API_AMBIGUOUS` with `rows`. `standard` — the designation standard (`ГОСТ 8338-75` = `ГОСТ 8338-1975`, empty — the
   main one); an error lists `allowed`. `assembly.replaceLibraryPart {instance, packageId, size}` changes the size of an
   inserted part in place; `library.setLibraryStandard`, `library.updateFromLibrary` change it later.

The id is the key of the element; it does not change when the library is updated. `catalogs.*` read the settings of
the catalogs: the folders of the library, its language.

```json
{"label": "A pipe of the library inserted by its size", "calls": [
  {"method": "elements.addElement", "params": {"kind": "assembly"}},
  {"method": "catalogs.libraryLanguage", "params": {}},
  {"method": "library.libraryFind", "params": {"query": "pipe 25x2"}},
  {"method": "library.insertLibraryPart", "params": {"packageId": "gost-10704.pipe", "size": "25x2"}}],
 "expect": {"bodies": 1, "volume": 144513.3}}
```

## Solutions

Catalog areas: `solutions`.

A solution is a ready connection of parts (a bolted joint, a flange set) placed on the axes and faces you give:
`solutions.solutionPlan {source, inputs}` shows what it will make, `solutions.applySolution {packageId, inputs}` makes
it in the active assembly as a connection feature, `solutions.updateSolution` changes it. `catalogs.solutionCatalog`
lists the solutions; the inputs of one are in its description.

```json
{"label": "Connections of an assembly", "calls": [
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:top"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 0, "y": 0}, {"id": "t2", "type": "circle", "center": "t1", "r": 10}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "extrude", "sketch": "f1", "profiles": "all",
    "direction": "normal", "end": {"type": "blind", "depth": "10 mm"}, "operation": "new", "targets": "all"}}},
  {"method": "elements.addElement", "params": {"kind": "assembly"}},
  {"method": "assembly.insertInstance", "params": {"ref": {"element": "el1"}}},
  {"method": "session.waitIdle", "params": {"timeoutMs": 60000}},
  {"method": "solutions.connectionEditing", "params": {}}],
 "expect": {"bodies": 1, "volume": 3141.59}}
```

## Sheet metal and welds

Catalog areas: `sheet`.

A sheet part is made by `elements.addElement {kind: sheetPart}` or `elements.convertPart {id, kind: sheet}`; its walls,
flanges and bends are features (Features). `sheet.*` works in assemblies: welds (`sheet.addWeld {def: {standard,
type, leg, edges}}` — the edges by names with the instance path), the welds of a frame, plates, tabs and slots.

```json
{"label": "A fillet weld of two plates", "calls": [
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:top"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 0, "y": 0}, {"id": "t2", "type": "point", "x": 40, "y": 0},
    {"id": "t3", "type": "point", "x": 40, "y": 0}, {"id": "t4", "type": "point", "x": 40, "y": 20},
    {"id": "t5", "type": "point", "x": 40, "y": 20}, {"id": "t6", "type": "point", "x": 0, "y": 20},
    {"id": "t7", "type": "point", "x": 0, "y": 20}, {"id": "t8", "type": "point", "x": 0, "y": 0},
    {"id": "t9", "type": "line", "p1": "t1", "p2": "t2"}, {"id": "t10", "type": "line", "p1": "t3", "p2": "t4"},
    {"id": "t11", "type": "line", "p1": "t5", "p2": "t6"}, {"id": "t12", "type": "line", "p1": "t7", "p2": "t8"},
    {"type": "coincident", "refs": ["t2", "t3"]}, {"type": "coincident", "refs": ["t4", "t5"]},
    {"type": "coincident", "refs": ["t6", "t7"]}, {"type": "coincident", "refs": ["t8", "t1"]}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "extrude", "sketch": "f1", "profiles": "all",
    "direction": "normal", "end": {"type": "blind", "depth": "10 mm"}, "operation": "new", "targets": "all"}}},
  {"method": "elements.addElement", "params": {"kind": "assembly"}},
  {"method": "assembly.insertInstance", "params": {"ref": {"element": "el1"}}},
  {"method": "assembly.insertInstance", "params": {"ref": {"element": "el1"}, "position": [0, 10, 0]}},
  {"method": "session.waitIdle", "params": {"timeoutMs": 60000}},
  {"method": "sheet.addWeld", "params": {"def": {"standard": "gost5264", "type": "Т1", "leg": "4 mm",
    "edges": ["i2/E{f2.cap(start)|f2.side(e9)}"]}}}],
 "expect": {"bodies": 2, "volume": 16000}}
```

## Appearance, sections and annotations

Catalog areas: `appearance`, `sections`, `annotations`.

`appearance.setAppearance {target, appearance}` colours an element, a body or a face; `sections.addSection {def}` cuts
the view of the model by a plane (the model does not change); `annotations.addAnnotation {def}` adds a technical
requirement of a part — roughness, tolerances, datums on its faces.

```json
{"label": "Colour, section and roughness", "calls": [
  {"method": "sketch.createSketch", "params": {"plane": {"datum": "plane:top"}}},
  {"method": "sketch.sketchAdd", "params": {"items": [
    {"id": "t1", "type": "point", "x": 0, "y": 0}, {"id": "t2", "type": "circle", "center": "t1", "r": 10}]}},
  {"method": "sketch.exitSketch", "params": {}},
  {"method": "features.addFeature", "params": {"definition": {"type": "extrude", "sketch": "f1", "profiles": "all",
    "direction": "normal", "end": {"type": "blind", "depth": "10 mm"}, "operation": "new", "targets": "all"}}},
  {"method": "appearance.setAppearance", "params": {"target": {"element": "el1"}, "appearance": {"baseColor": "#3366CC",
    "metallic": 0, "roughness": 0.5, "opacity": 1}}},
  {"method": "sections.addSection", "params": {"def": {"plane": {"datum": "plane:front"}, "offset": "-5 mm"}}},
  {"method": "annotations.addAnnotation", "params": {"def": {"type": "roughness", "face": "f2.cap(end)", "sign": "removal",
    "parameter": "Ra", "value": 3.2}}}],
 "expect": {"bodies": 1, "volume": 3141.59}}
```

## Free-form surfaces

Catalog areas: `freeform`.

A free-form body is a smooth body of control points that you drag: `freeform.addFreeform {def: {plane, a, b, c, nx, ny,
nz}}` makes it (its sizes `a`, `b`, `c` in mm and the numbers of cells), `freeform.*` moves its points and edges.

```json
{"label": "A free-form block", "calls": [
  {"method": "freeform.addFreeform", "params": {"def": {"plane": {"datum": "plane:top"}, "a": 40, "b": 20, "c": 10,
    "nx": 2, "ny": 1, "nz": 1}}}],
 "expect": {"bodies": 1, "volume": 3978.51}}
```

## Frames

A frame is a feature of an assembly made of standard profiles along the lines of sketches: `features.addFeature
{definition: {type: frame, groups: [{profile, segments}]}}`; joints and trims are its fields; the plates and welds of a
frame follow it. `construe_describe {name: "features.addFeature", kind: "frame"}` gives its schema and an example; the
profiles are items of the library.

## 3D sketches

A 3D sketch (`features.addFeature {definition: {type: sketch3d, entities, constraints}}`) has points, lines, arcs and
splines in the coordinates of the part — paths of sweeps and frames that do not lie in one plane.
`construe_describe {name: "features.addFeature", kind: "sketch3d"}` gives its schema.

## Checking the result

- **Predict and check.** Before a change write down what it must give — the volume, the number of bodies, the
  bounding box — and pass it as `expect` of `construe_batch` or `construe_call` (`tolVolume` is relative, `tolBbox` is
  in mm): a mismatch is `AGENT_EXPECT_MISMATCH` with the actual values (the change stays applied); a feature of your
  change in an error is a mismatch too. `dryRun: true` shows the result without changing the document.
- **Read the answer of a change.** It comes after the regeneration: `regen.features` — the features your change put in
  an error or a warning, with their messages; `regen.mates` and `regen.patterns` — the statuses of the mates and
  patterns it added or changed; `regen.instances` — the instances it moved; `automatic` — what the window changed by
  itself after it (with the reason). Nothing there — nothing went wrong.
- **Look.** `construe_image {view}` — a picture from `front`, `top`, `iso` or `{direction, up}`, a section
  `{point, normal}`, a drawing sheet `{sheet}`; `style` as in the window (`hiddenDashed`, `wireframe`, …), `highlight`
  and `fit` take names of faces, edges, bodies or instance paths; the person's camera does not move.
- **Measure.** `construe_measure {refs: [name]}` — the area of a face, the length of an edge; two names — the distance
  and the angle between them. A query works too: `{refs: ["top(+y,faces(*))"]}` — the top face. Each row says what it
  is about in `of`: the reference (`area`, `length`) or its body `body:<ID>` (`volume`, `mass`, `centroid`); `point` is only
  in `point` and `centroid` rows. `construe_topology` — the faces, edges and holes with their geometry.

## Pitfalls

- A refused change (`API_REVISION_CONFLICT`): read the tree again and repeat over the new state.
- `AGENT_ACCESS_DENIED`: the person refused; do not repeat the request.
- A long call answers `{state: "running", job}`: get it with `construe_job`, do not repeat a changing command; the job
  stays with the program after a reconnection.
- `AGENT_EXPECT_MISMATCH`: the change is applied but the result differs from your prediction — inspect it.
- `construe_task {action: undo}` takes back your last request while the person changed nothing after it.
- `AGENT_DOCUMENT_REQUEST`: a command that would replace the person's document; make a document of your own with
  `construe_document {action: new}` (or `open`) and work there.
- Feature and entity IDs count over the whole document: the second sketch after an extrusion is `f3`, the first
  feature of a second part is not `f1`. Read the IDs from the answers, not from your expectations: an instance — from
  the answer of its insertion, a sheet — from `construe_tree`.
- `plane:top` has its sketch y along world −Z: a rectangle drawn at positive y lies at negative Z.
- An error may carry a `hint`: the rule of that command.

## Journals and scripts

`construe_journal {kind: commands}` — the commands of all agents with results and errors; `{kind: human}` — the
person's clicks (face name, point), selection and view changes. `construe_script {action: export}` gives your commands
as a script; `{action: play, script}` repeats a script on a document as one transaction.
`construe_record {action: start, file}` records your calls and their results into a file (`*.construe-mcp.json`, a full
path) until `{action: stop}`: a test replays them on every new build of construe (`construe --mcp-replay <file>`) and
requires the same results. Record when the person asks for it; work as usual meanwhile.
