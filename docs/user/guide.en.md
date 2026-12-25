# construe — user guide

*Русская версия: [guide.ru.md](guide.ru.md). Both versions are kept in sync.*

construe is a parametric part modeler. A part is built as a **history**: sketches on planes, then features (extrude, revolve, fillet, chamfer). Any dimension or parameter can be changed at any time — the whole model after it is rebuilt. The interface follows what users of parametric CAD programs are used to.

The program interface is available in Russian and English (Program settings → General → Language, section 8a). This guide names menu items and buttons as they are labelled in the English interface. New objects (parts, sketches, features, drawings) get names in the interface language (“Sketch1”, “Cut1” in English; section 8a). The standard parts library and the connection wizard follow the interface language too (catalog sections, item names, attachments, wizard places and options); designations by the standards — the text that goes to the specification and the bearing size names — stay as the standard writes them, in Russian.

Contents: [1. Main window](#1-main-window) · [2. Navigating the 3D view](#2-navigating-the-3d-view) · [3. Your first part in 5 minutes](#3-your-first-part-in-5-minutes) · [3a. Lesson: constraints, dimensions, snaps](#3a-lesson-constraints-dimensions-snaps) · [3b. Lesson: a complex profile](#3b-lesson-a-complex-profile) · [3c. Lesson: a shaft — revolve, chamfers, fillets, shell, a hole](#3c-lesson-a-shaft--revolve-chamfers-fillets-shell-a-hole) · [3d. Lesson: a bracket — rib, mirror, pattern, sweep, loft](#3d-lesson-a-bracket--rib-mirror-pattern-sweep-loft) · [3e. Lesson: a part drawing](#3e-lesson-a-part-drawing) · [3f. Lesson: an assembly](#3f-lesson-an-assembly) · [3g. Lesson: a sheet metal part](#3g-lesson-a-sheet-metal-part) · [3h. Lesson: standard parts and connections](#3h-lesson-standard-parts-and-connections) · [3i. Lesson: a frame of profiles](#3i-lesson-a-frame-of-profiles) · [3j. Lesson: an assembly drawing](#3j-lesson-an-assembly-drawing) · [3k. Lesson: import and recognition](#3k-lesson-import-and-recognition) · [3l. Lesson: working with an agent](#3l-lesson-working-with-an-agent) · [4. Sketch](#4-sketch) · [5. Features](#5-features) · [5a. Part properties](#5a-part-properties) · [5b. Sheet metal part](#5b-sheet-metal-part) · [5c. Gear rim](#5c-gear-rim) · [5d. Free form](#5d-free-form) · [6. Tree and history](#6-tree-and-history) · [6a. Assemblies](#6a-assemblies) · [6b. Drawings](#6b-drawings) · [6c. Manufacturing information in 3D](#6c-manufacturing-information-in-3d) · [6d. Specifications (parts lists)](#6d-specifications-parts-lists) · [6e. Standard parts library](#6e-standard-parts-library) · [6f. Standard connections](#6f-standard-connections) · [6g. Frames of profiles](#6g-frames-of-profiles) · [6h. Strength analysis](#6h-strength-analysis) · [6i. Motion of mechanisms](#6i-motion-of-mechanisms) · [6j. Molds](#6j-molds) · [7. Variables and expressions](#7-variables-and-expressions) · [8. Units](#8-units) · [8a. Program settings](#8a-program-settings) · [9. Files and export](#9-files-and-export) · [9a. Import and design recognition](#9a-import-and-design-recognition) · [9b. Reporting a problem](#9b-reporting-a-problem) · [9c. Exchange with FreeCAD](#9c-exchange-with-freecad) · [9d. Updating the program](#9d-updating-the-program) · [9e. Access for agents and programs](#9e-access-for-agents-and-programs) · [10. Undo and redo](#10-undo-and-redo) · [11. Error messages](#11-error-messages) · [12. Keyboard shortcuts](#12-keyboard-shortcuts)

---

## 1. Main window

At start the program window opens entirely within the screen — above the taskbar, centered; if the screen is smaller
than the usual window size (1600 × 980), the window opens maximized.

- **Menu** at the top: “File”, “Edit” (“Undo”, “Redo”, “Rebuild”, “Recognize design”, “Delete”, “Select all”), “View” (“Reset layout to default” and undocking of the panels — below), “Help”. Views, “Fit” and the style are buttons above the ribbon on the right (section 2), “Variables” is a button there too.
- **Ribbon** under the menu — command buttons with icons; the command name and its key are shown in the tooltip. Tabs: “Part”, “Sketch”, “Assembly”, “Drawing”; the tab switches by itself according to what you are doing. A right click on the title of any tab opens a menu with checkboxes: uncheck a tab to take it off the tab bar, check it to bring it back; “Show all” brings every tab back; the last shown tab cannot be taken off. A tab taken off still appears while you are in its mode (for example, “Drawing” while a drawing is open) and leaves after; with “Switch panels automatically” off it does not appear by itself — bring it back with its checkbox. The same checkboxes are in the program settings, “General” → “Ribbon”. Button groups are separated by a line. Buttons with variants have an arrow ▾: the arrow opens the list, the button itself starts the last chosen variant. A button tooltip appears when the mouse rests on the button for about a third of a second (also when the program window is not active), stays while the mouse is on the button, comes back after a click, and moves to a neighbor button at once.
- **Above the ribbon** on the left — New, Open, Save ▾ (the button menu has “Save as”), Undo, Redo and **Rebuild** (“Rebuild”, circular arrows, Ctrl+Q — recompute the whole model); after a divider — **New part**, **New assembly**, **New drawing**: new objects in the same file. On the right — the view buttons: **“Isometric”**, **“Fit”** and **“Style”** (section 2), followed by **“Variables”** — show or hide the variables panel (section 7); this button is in the upper right corner in every mode. The icons above the ribbon are as large as the ribbon icons.
- **Buttons are available only when pressing them makes sense**; the others are gray. For example, “Fillet” is unavailable while the part has no body, “Mate” — while the assembly has fewer than two instances, PDF export — while no drawing is open. A command that waits for a selection after you press it is available if there is something to select: “Extrude” works in an empty part — a click on a plane opens a sketch on it right away (section 5).
- **Feature tree** on the left — the objects of the document, reference geometry (origin, planes “Front”, “Top”, “Right”, X, Y, Z axes) and features in build order. While there is no body, the reference planes are shown in the 3D view; once there is a body they are hidden and appear while the cursor is over the plane in the tree (or while it is selected).
- **3D view** in the center. Its top right corner holds the confirmation buttons: in a sketch — the green ✓ (exit sketch) and next to it “Normal to”; in command panels — ✓ (OK) and ✗ (Cancel).
- **Property panel** opens on the left under the tree when you create or edit a feature, export, import or change settings; the tree stays visible and you can pick in it. The ✓ (OK) and ✗ (Cancel) buttons are in its header; all command panels (features, section, annotation, mate, weld, instance pattern, import, export, document settings) work alike: ✓ in the header, ✓ in the view corner, Enter in any input field of the panel and Ctrl+Enter (the main Enter or the keypad Enter) accept; ✗ in the header or in the corner and Esc cancel. If ✓ is grey, hover over it — the tooltip lists everything that is still needed or must be fixed. When the reason is an input field (an empty field, a wrong value, a fractional number of teeth, nothing checked in a list), that field gets a red frame with a short line under it saying what is wrong once you leave it or try to press the grey button (in the header or in the view corner); fix it — the line and the frame go at once. A panel that has just opened is not marked red. The “OK” of the export panel, of the drawing pick for printing and PDF, the buttons of the library, the wizards and the problem report window behave the same way. If the command cannot be carried out at OK (for example, the profile sketch has been deleted meanwhile), the feature panel stays open with everything you entered, and the reason is shown in the panel's message bar. When a panel opens, the cursor is in its first value field if all the required objects are already selected. The connection wizard and the standard parts library open in a panel on the right of the view. A side panel can be narrowed with the mouse, but a panel the program opens always gets a working width.
- **Context bar** — a row of icons at the cursor that appears after you select something in the view: the commands that suit the selection (for a plane — “Sketch” and “Normal to”, for a sketch — “Extrude”, “Revolve”, “Edit sketch”, “Normal to”, in a sketch — the allowed constraints, “Dimension”, “Construction”, “Delete”). When you move the cursor away, the bar fades and hides.
- **Status bar** at the bottom — hints, cursor coordinates (only in a sketch while the view looks straight at it, along its normal), sketch state (degrees of freedom), what is selected (“Selected: 2 faces, edge”, “Selected: view, 2 dimensions”), document units (click to open the document settings). When the program waits for you to pick something (a face, an edge, a plane, a place in the wizard), the left of the status bar always says what to pick.
- **“Working” bar:** when the program is busy for more than a moment (model rebuild, adding a view to a drawing — including a 3D view of an assembly, rebuilding drawing views, building the 3D view of a large assembly), a thin running bar appears at the top of the window above the view — wait until it disappears; quick operations do not show it. The same in a part, an assembly and a drawing.
- **Notifications** appear in a corner of the view and disappear by themselves; some have action buttons, for example “Undo”.
- **The place of an error in the view.** When a message refers to particular geometry (the edges a fillet or a chamfer could not be built on, overlapping or open sketch curves, a cut or a hole that misses the part, a missed cut of the connection wizard, the “up to” face behind the sketch of an extrude, a broken sweep path — its whole sketch), that place is highlighted red in the view — through the body, even when it is behind or inside it. The highlight stays while the message is on screen: an error notification, the message bar of a feature panel or the tooltip of a tree row of a feature with an error or a warning icon (hover the row); close the notification and the highlight goes out. Several messages — all their places are highlighted; hovering a message makes its place brighter. Messages without geometry (for example, “file not found”) highlight nothing. The same in an assembly and a drawing: hover the row of a mate with an error or a warning icon — its references (faces, edges, vertices) are highlighted red through the body; hover the row of a drawing view or dimension with an icon — its place is highlighted red on the sheet (a drawn view — by a frame, a view not drawn — by a cross at its point on the sheet, a drawn dimension — the dimension itself).
- **“Help” → “Help”** — the help window: a tree of topics on the left, the chosen topic on the right (the first one when the window opens). In the tree “Guide” holds the sections of this guide with screenshots, “Commands” — a reference of the ribbon buttons by ribbon page (above the ribbon on the left and on the right, “Part”, “Sketch”, “Assembly”, “Drawing”: icon, name, tooltip and what the guide says about the button) and the “Hotkeys” topic — the full table of keys. Links of the guide to other sections open their topics. The help language — Russian or “English” at the top (Russian is listed by its own name, in Russian) of the window (the topic stays when the language changes); the window does not block your work, “Close” is at the bottom.
- **“Help” → “Hotkeys”** — the same help window, right on the “Hotkeys” topic.
- **“Help” → “About”** — the version with the build number — the date and time of the build (UTC) — and the kind of OpenGL: hardware or software. If the graphics card does not support OpenGL 3.0, the program switches to software OpenGL by itself and says so here.

There are almost no modal windows: only file dialogs, the unsaved-changes question and the progress window of a long operation (import, recognition) with the “Abort” button (section 9a). Everything else is a panel that does not hide the model. Panels that can be hidden (“Variables”, “Properties”, “Interference”, the drawing panel with the title block, “Print” and “Export PDF”) close with the ✕ cross in their top right corner; command panels close with the ✓/✗ buttons.

**Reset layout to default.** If panels were narrowed to nothing, “Variables” or the drawing panel are closed, the ribbon
stays on another tab, or the help or settings window moved away — **View → Reset layout to default** (the same button is
in **File → Program settings…**, section “General”, “Window layout”). Back to the default: the widths of the tree, the
view, “Variables” and the right panel, the height of the properties panel under the tree, “Variables” hidden, the
“Drawing and sheet” panel shown again, the ribbon tab of what you are doing, the column widths of the specification, the
size and the place of the separate windows (help, settings, “About”, problem report, update) — centred on the program
window. It works the same in a part, an assembly, a drawing and a specification. The document, the open command and the
program settings do not change, no undo step appears in the document. Changed your mind — **Undo** in the notification
returns the layout as it was; undocked panels (below) come back to their places, and “Undo” undocks them again. The
panel widths and the ribbon tab are not remembered between runs: every start has the default ones.

**Panels in separate windows.** The tree, the properties panel and “Variables” can be taken out of the program window
into their own windows — for example, onto a second monitor: **View → Tree in a separate window**, **Properties in a
separate window**, **Variables in a separate window** (a check mark at the item — the panel is undocked). The panel
window stays above the program window, it can be moved and resized; its place in the program window is freed and the
view gets wider. The panel works as before: you select in the tree, the properties panel has ✓ and ✗, “Variables” is
shown and hidden by its button. To put a panel back, clear the check mark or close the panel window with its cross —
the panel is not lost, it returns where it was. The program remembers which panels are undocked and where their windows
are for the next run too; on a smaller screen a panel window ends up entirely on the screen. The ribbon is not undocked.

**Windows open where they were.** The program window, a second document window and the separate windows (help,
settings, “About”, problem report, update, FreeCAD exchange report) open next time at the same place and of the same
size, a maximized program window — maximized. A second document window opened over the first one moves a little right
and down. If the monitor the window was on is disconnected or the resolution changed, the window opens on the primary
screen entirely visible. The place is remembered when the window closes; it is not part of the settings file (export
and import).

![The program window](images/en/window.png)

**Exit** — File → «Exit» closes all windows of the program; when a document has unsaved changes, the program asks: «Save», «Don't save» or «Cancel».

## 2. Navigating the 3D view

The default mouse profile is **“Rotate with middle button”**. For laptops without a middle button there is the **“Rotate with right button (for laptops)”** profile: “File” → “Program settings”, the “General” section, “Mouse and wheel” (section 8a).

| Action | Rotate with the middle button | Rotate with the right button |
|---|---|---|
| Rotate | middle button (MMB) | right button (RMB) |
| Pan | Ctrl + MMB | MMB or Ctrl + RMB |
| Smooth zoom | Shift + MMB (up — closer) | Shift + RMB |
| Step zoom | wheel (towards the cursor) | wheel |
| Select | left button | left button |
| Context menu | RMB click | RMB click without dragging |

Rotation is around the point under the cursor — while you rotate, it is marked with an orange dot. Wheel zoom direction can be inverted in the same place — the “Invert wheel zoom” check box.

**Standard views**: Ctrl+1 front, Ctrl+2 back, Ctrl+3 left, Ctrl+4 right, Ctrl+5 top, Ctrl+6 bottom, Ctrl+7 isometric, Ctrl+8 "normal to" the selected plane or planar face (press again to look from the other side), F — fit the model. A standard view fits the model into the window and centers it at once. Transitions are smooth; any mouse or key movement interrupts a transition. Above the ribbon on the right there is the **“Isometric”** button: a click gives the isometric view, the arrow lists all standard views; next to it is **“Fit”** (F). The arrow menu lists “Front”, “Back”, “Left”, “Right”, “Top”, “Bottom”, “Isometric”.

**Perspective.** By default the view is orthographic — sizes do not shrink with distance, as is usual in drafting. At the
bottom of the “Isometric ▾” arrow menu there is the **“Perspective”** check (or **Ctrl+9**): near things look larger than far
ones, as in life. Picking faces and edges, snaps, drag arrows (the extrusion depth) and measurement work the same. A sketch
is always shown orthographic: entering a sketch switches the view for the time being, after leaving it the perspective comes
back. Drawings do not depend on this switch. The switch does not change the document; at program start the view is
orthographic again.

**Keyboard** (focus in the view): arrows — rotate, Shift+arrows — rotate 90°, Alt+←/→ — rotate in the screen plane, Ctrl+arrows — pan, Shift+Z / Z — zoom in / out.

**Selection**: hovering highlights a face, edge or vertex, click selects, Ctrl+click (or Shift+click) adds to the selection or removes from it, a click on empty space clears the selection. The selection in the tree and in the view add up: select features in the tree and Ctrl+click an edge in the view (for example, for a pattern along the edge) — Ctrl/Shift in one place keeps what is selected in the other, a plain click replaces everything. The selection stays after commands over it (“Suppress”, “Hide”…), a rebuild, a click on an eye and undo — only what is gone leaves it; opening another file, creating a new one and switching to another part clear it. Commands where the order matters (a plane through three points, an axis through two points) take the objects in the order of the clicks. Esc while dragging a part, a manipulator, a box or a symbol cancels the drag.

**Selection filter** — the button to the right of “Style”: its arrow holds “Everything”, “Faces”, “Edges”, “Vertices”, “Sketches and planes”; a click on the button itself returns “Everything” (the default filter). The filter limits what is highlighted and picked in the 3D view in every mode; in a sketch — what a click on the model takes (whether an edge is projected, a snap to a vertex); on a drawing — what the “Dimension” tool takes from the view lines. If the open panel waits for something the filter does not let through (for example, “Fillet” waits for edges while the filter is “Faces”), the filter button blinks red — clear the filter. The filter stays when you switch modes; a new start of the program begins with “Everything”. Keys for the filters can be assigned in the program settings, the “General” section, “Keys” (none by default). The “Vertices” (and “Everything”) filter also picks the special points of bodies of revolution: the apex of a cone, the poles of a sphere, the pole of a revolved spline; the seams of smooth faces and the points on them are not elements of the body and cannot be picked.

**What is under the point.** One point may hold several objects — an edge, the faces next to it, a plane behind the body. The first click picks by priority (an edge before a face); a repeated click at the same point (or Alt+click) takes the next object in a circle — the status bar shows its name and “k of n”; with Ctrl+Alt a repeated click replaces the object it has just added with the next one (a plain repeated Ctrl+click removes the object); in command panels cycle with Alt+click. The right button in the view → “Select other…” — the list of everything under the point: hovering highlights an object, a click selects it. The **G** key (“Refine selection”) opens this list at once — for what is under the cursor. Without a mouse press, you can go over this list with the **Tab** key (Shift+Tab — back): the object is highlighted brightly, the status bar shows its name and “k of n”, and a click on the spot selects the highlighted one (with Ctrl — adds it to the selection); Esc or moving the cursor away ends it without a pick. **A double click on an edge** selects the whole contour of the face made of edges that run into each other tangentially (a rounded rectangle as a whole, say) — in the part selection and in the “Fillet”, “Chamfer”, “Flange” fields; with Ctrl it adds the contour to the selection or removes it. The origin planes covered by the body are reachable this way too. The same works inside a sketch (a point, a curve, a constraint icon, a dimension), in an assembly (after the faces and edges — the part, then the subassembly it belongs to: its tree node gets selected; a plain repeated click in an assembly goes down to the nested part — cycle the levels with Alt+click) and on a drawing sheet (a construction, a dimension, a text, a symbol or an item number, then the view; in the “Dimension” mode Alt+click cycles the view lines under the point — a repeated Alt+click replaces the line taken with the next one).

**Display style** — the “Style” button at the right above the ribbon: “Shaded with edges”, “Shaded”, “Hidden lines removed”, “Hidden lines dashed”, “Wireframe”, **“Textured”**. The style applies to the whole view and is remembered between sessions. Faces and edges can be selected in any style; in wireframe you can also pick an edge hidden behind faces. Part and face colors are shown only in the shaded styles. In the “Textured” style the parts are shown by their appearances (wood, metal, plastic — with a pattern, a relief and highlights; see “Appearance” below); a part without an appearance — by its color. When the graphics card cannot do textures, the style shows the appearance colors without patterns.

**Surface analysis** — in the “Style” menu under the divider: “Draft analysis”, “Curvature” and “Zebra”. One mode is on
at a time; choosing it again turns it off. The model does not change — only the colouring of the faces. “Draft analysis”
colours the faces by their draft toward the pull direction: green — there is draft, yellow — no draft (below 1°), red —
an undercut. The direction is the normal of the plane or planar face selected before the mode is turned on, otherwise
up (the “Top” view). “Curvature” shows the largest curvature: green — flat, red — convex, blue — concave (full colour at
a radius of 10 mm and less). “Zebra” draws reflection stripes: a kink of the stripes where faces meet shows that the
surfaces do not join smoothly. In an assembly, if faces of parts are selected before the mode is turned on, only those
parts are coloured.

**Part annotations** — a checkable item of the «Style ▾» menu above the ribbon: the 3D view of an assembly also shows the own technical requirement annotations of the inserted parts (roughness, tolerances, datums); off by default. They are only shown — they are edited in their part. «Hide all reference geometry and sketches» (the «View» menu and the context menu of the tree) — section 6.

## 3. Your first part in 5 minutes

A 100 × 60 × 10 plate with a Ø20 hole and a Ø30 boss 15 high; at the end — a change of the width. Every picture outlines the place to click, the number is the order of the clicks. Ribbon buttons are icons; the name of a button shows in its tooltip when you hold the mouse over it. Button names are quoted as in the English interface.

1. **Plane.** Click the “Top” plane in the tree.

   ![Step 1](images/en/first-part-01.png)

2. **Sketch.** Click the “Sketch” button on the ribbon — or press **Shift+S** (or double-click the plane). The view turns to the plane.

   ![Step 2](images/en/first-part-02.png)

3. **Rectangle.** Click the “Rectangle” button — or press **R**. Click at the origin (the ● snap appears) and then at the opposite corner. The sketch is defined at once by pale weak dimensions (section 4.6).

   ![The Rectangle button](images/en/first-part-03.png)

   ![Two corners](images/en/first-part-04.png)

4. **Dimensions.** Double-click the pale width dimension and type `100`, Enter; same for the height (`60`). The dimensions become yours — dark.

   ![Width](images/en/first-part-05.png)

   ![Height](images/en/first-part-06.png)

5. **Circle.** Click the “circle” button — or press **C**; click a center inside the rectangle and a point on the circle.

   ![The Circle button](images/en/first-part-07.png)

   ![Center and a point of the circle](images/en/first-part-08.png)

6. **Diameter.** Click the “Dimension” button — or press **D**; click the circle, then the label position, and type `20`, Enter.

   ![The Dimension button](images/en/first-part-09.png)

   ![The circle and the label position](images/en/first-part-10.png)

7. **Leave the sketch.** Click the “Exit sketch” button — or press **Ctrl+Enter** (or ✓ in the corner of the view).

   ![Exit sketch](images/en/first-part-11.png)

8. **Extrude.** Click the “Extrude” button — or press **Shift+E**: the sketch is already selected, the circle becomes a hole.

   ![The Extrude button](images/en/first-part-12.png)

9. **Depth.** Click the depth field of the panel and type `10`.

   ![The depth field](images/en/first-part-13.png)

10. **OK.** Click “OK” — or press **Enter**. The plate with the hole is ready.

    ![OK](images/en/first-part-14.png)

11. **A face for the boss.** Click the top face of the plate (the view — “Isometric”, the button above the ribbon).

    ![The top face](images/en/first-part-15.png)

12. **A sketch on the face.** Click “Sketch” — or **Shift+S**.

    ![A sketch on the face](images/en/first-part-16.png)

13. **The boss circle.** As in steps 5–6: a circle next to the hole and the diameter `30`.

    ![The boss circle](images/en/first-part-17.png)

14. **Leave the sketch** — “Exit sketch” or **Ctrl+Enter**.

    ![Exit sketch](images/en/first-part-18.png)

15. **Extrude the boss.** “Extrude” or **Shift+E**.

    ![The Extrude button](images/en/first-part-19.png)

16. **Boss height.** Type `15` into the depth field.

    ![Depth 15](images/en/first-part-20.png)

17. **Add.** Click the “Add” operation — the boss joins the plate.

    ![The Add operation](images/en/first-part-21.png)

18. **OK** — or **Enter**.

    ![OK](images/en/first-part-22.png)

19. **Edit.** Double-click “Sketch1” in the tree — the sketch opens.

    ![Sketch1 in the tree](images/en/first-part-23.png)

20. **A new width.** Double-click the `100` dimension and type `140`, Enter.

    ![The 100 dimension](images/en/first-part-24.png)

21. **Leave.** “Exit sketch” or **Ctrl+Enter**. The whole model is rebuilt, the boss stays on the top face.

    ![Exit sketch](images/en/first-part-25.png)

    ![The finished part](images/en/first-part-26.png)

## 3a. Lesson: constraints, dimensions, snaps

A clamp profile of segments and arcs in one chain: snaps put the coincidences and tangencies, inference hints put horizontal and vertical while you draw; the legs are symmetric about a centerline; three dimensions — and the sketch is “Fully defined”; the leg length is a document variable. Every picture outlines the place to click, the number is the order of the clicks.

1. **Plane.** Click the “Front” plane in the tree.

   ![Step 1](images/en/sketch-constraints-01.png)

2. **Sketch.** Click the “Sketch” button on the ribbon — or press **Shift+S**.

   ![Step 2](images/en/sketch-constraints-02.png)

3. **Segment.** Click the “Line” button — or press **L**; click the bottom and the top of the right leg. The segment becomes vertical by itself — an inference hint while drawing.

   ![Step 3](images/en/sketch-constraints-03.png)

   ![Step 3](images/en/sketch-constraints-04.png)

4. **Tangent arc.** Click the “Tangent” variant in the “arc” group — or press **T**: the next piece of the chain is an arc tangent to the segment. Click its end above the left leg, then the bottom of the left leg with **Ctrl** held (no snaps and hints: the symmetry of step 6 places it), the bottom and the top of its inner side: the segments continue the chain, the ends coincide by the snap.

   ![Step 4](images/en/sketch-constraints-05.png)

   ![Step 4](images/en/sketch-constraints-06.png)

5. **Second arc.** Again “Tangent” (**T**): the inner arc, then down the right leg and back to the first point — the outline is closed. The arc centers are pulled to the origin and to each other — the arcs are concentric without a command.

   ![Step 5](images/en/sketch-constraints-07.png)

   ![Step 5](images/en/sketch-constraints-08.png)

   ![Step 5](images/en/sketch-constraints-09.png)

6. **Centerline and symmetry.** Click the “Centerline” button and draw a vertical centerline through the origin — from the bottom up. Then click the outer bottom corner of the left leg, Ctrl+click the same corner of the right leg and the centerline, and choose “Constraints” → “Symmetric” — or press **Y**: the left leg mirrors the right one (the symmetry icon at the centerline).

   ![Step 6](images/en/sketch-constraints-10.png)

   ![Step 6](images/en/sketch-constraints-11.png)

   ![Step 6](images/en/sketch-constraints-12.png)

   ![Step 6](images/en/sketch-constraints-13.png)

7. **Dimensions.** Click “Dimension” — or **D**; click the outer arc and the label position, type `20` (the radius); then the outer and the inner segment of the right leg — the thickness `5`.

   ![Step 7](images/en/sketch-constraints-14.png)

   ![Step 7](images/en/sketch-constraints-15.png)

   ![Step 7](images/en/sketch-constraints-16.png)

8. **Variable.** Click the “Variables” button in the upper right corner — the panel opens; click “+” and type the name `L` and the value `30`.

   ![Step 8](images/en/sketch-constraints-17.png)

   ![Step 8](images/en/sketch-constraints-18.png)

9. **A dimension by the variable.** The length of the right leg: click the segment and the label position and type `L` instead of a number. The status bar says “Fully defined”.

   ![Step 9](images/en/sketch-constraints-19.png)

   ![Step 9](images/en/sketch-constraints-20.png)

10. **Part.** “Exit sketch” (**Ctrl+Enter**), “Extrude” (**Shift+E**), depth `12`, “OK”.

    ![Step 10](images/en/sketch-constraints-21.png)

    ![Step 10](images/en/sketch-constraints-22.png)

    ![Step 10](images/en/sketch-constraints-23.png)

    ![Step 10](images/en/sketch-constraints-24.png)

11. **Edit the variable.** Double-click the value of `L` in the variables panel and type `40`, Enter: the legs get longer, the part is rebuilt.

    ![Step 11](images/en/sketch-constraints-25.png)

    ![Step 11](images/en/sketch-constraints-26.png)


## 3b. Lesson: a complex profile

A plate with a sketch fillet and chamfer, a hole mirrored about a construction line, the hole widened by an offset with the extra trimmed away, and a boss over the hole centered by the projection of a part edge.

1. **Sketch and rectangle.** The “Top” plane in the tree, “Sketch” (**Shift+S**), “Rectangle” (**R**) from the origin; dimensions `60` and `40` (“Dimension”, **D**).

   ![Step 1](images/en/complex-profile-01.png)

   ![Step 1](images/en/complex-profile-02.png)

   ![Step 1](images/en/complex-profile-03.png)

   ![Step 1](images/en/complex-profile-04.png)

   ![Step 1](images/en/complex-profile-05.png)

   ![Step 1](images/en/complex-profile-06.png)

2. **Sketch fillet.** Choose “Fillet” in the “Fillet” group of the sketch ribbon, click the upper right corner and type the radius `8`, Enter.

   ![Step 2](images/en/complex-profile-07.png)

   ![Step 2](images/en/complex-profile-08.png)

   ![Step 2](images/en/complex-profile-09.png)

3. **Sketch chamfer.** In the same group “Chamfer”: click the lower left corner and type `5`, Enter.

   ![Step 3](images/en/complex-profile-10.png)

   ![Step 3](images/en/complex-profile-11.png)

   ![Step 3](images/en/complex-profile-12.png)

4. **Construction line.** Turn on the “Construction geometry” button (**Q**) and draw a vertical line in the middle with “Line” (**L**) — it is dashed and is not a part of the outline; then turn construction off.

   ![Step 4](images/en/complex-profile-13.png)

   ![Step 4](images/en/complex-profile-14.png)

   ![Step 4](images/en/complex-profile-15.png)

5. **Hole.** “circle” (**C**) on the left, diameter `10` (“Dimension”, **D**).

   ![Step 5](images/en/complex-profile-16.png)

   ![Step 5](images/en/complex-profile-17.png)

   ![Step 5](images/en/complex-profile-18.png)

6. **Mirror.** Click the circle, then the “Mirror” button and the construction line: a copy bound by symmetry appears on the right.

   ![Step 6](images/en/complex-profile-19.png)

   ![Step 6](images/en/complex-profile-20.png)

   ![Step 6](images/en/complex-profile-21.png)

7. **Offset.** Click the left circle, the “Offset” button, click outside the circle and type `3`, Enter — a circle 3 larger appears.

   ![Step 7](images/en/complex-profile-22.png)

   ![Step 7](images/en/complex-profile-23.png)

   ![Step 7](images/en/complex-profile-24.png)

8. **Trim.** Click the “Trim” button — or press **M** — and click the original circle: it is highlighted before the click and removed.

   ![Step 8](images/en/complex-profile-25.png)

   ![Step 8](images/en/complex-profile-26.png)

9. **Extrude.** “Exit sketch” (**Ctrl+Enter**), “Extrude” (**Shift+E**), depth `10`, “OK”.

   ![Step 9](images/en/complex-profile-27.png)

   ![Step 9](images/en/complex-profile-28.png)

   ![Step 9](images/en/complex-profile-29.png)

   ![Step 9](images/en/complex-profile-30.png)

10. **Edge projection.** Click the top face, “Sketch” (**Shift+S**), the “Project” button (**U**) and the edge of the left hole — its projection, bound to the part, appears in the sketch.

    ![Step 10](images/en/complex-profile-31.png)

    ![Step 10](images/en/complex-profile-32.png)

    ![Step 10](images/en/complex-profile-33.png)

    ![Step 10](images/en/complex-profile-34.png)

11. **Boss.** “circle” (**C**): the center — a click at the center of the projection (a snap), diameter `24`. “Exit sketch”, “Extrude”, depth `5`, the “Add” operation, “OK” — a boss coaxial with the hole stands over it.

    ![Step 11](images/en/complex-profile-35.png)

    ![Step 11](images/en/complex-profile-36.png)

    ![Step 11](images/en/complex-profile-37.png)

    ![Step 11](images/en/complex-profile-38.png)

    ![Step 11](images/en/complex-profile-39.png)

    ![Step 11](images/en/complex-profile-40.png)

    ![Step 11](images/en/complex-profile-41.png)

    ![Step 11](images/en/complex-profile-42.png)

    ![Step 11](images/en/complex-profile-43.png)


## 3c. Lesson: a shaft — revolve, chamfers, fillets, shell, a hole

A stepped shaft Ø20 / Ø30 / Ø20 by revolving half of the section about an axis, a shell — a hollow shaft with a bottom, — chamfers on the ends, a fillet of the collar and an M6 tapped hole in the bottom.

1. **Sketch.** The “Front” plane in the tree, then “Sketch” — or **Shift+S**.

   ![Step 1](images/en/shaft-01.png)

   ![Step 1](images/en/shaft-02.png)

2. **Half of the section.** “Line” (**L**): click the points in the order of the numbers — from the origin up, along the steps and back along the axis; the last click is at the first point.

   ![Step 2](images/en/shaft-03.png)

   ![Step 2](images/en/shaft-04.png)

3. **Dimensions.** “Dimension” (**D**): the step lengths `30`, `40`, `30`, the end radius `10` (the height of the end) and the collar radius `15` (between the collar and the axis). The sketch is “Fully defined”.

   ![Step 3](images/en/shaft-05.png)

   ![Step 3](images/en/shaft-06.png)

   ![Step 3](images/en/shaft-07.png)

   ![Step 3](images/en/shaft-08.png)

   ![Step 3](images/en/shaft-09.png)

   ![Step 3](images/en/shaft-10.png)

4. **Revolve.** “Exit sketch” (**Ctrl+Enter**), the “Revolve” button — or **Shift+W**; click “X axis” in the tree — the axis of revolution; “OK”.

   ![Step 4](images/en/shaft-11.png)

   ![Step 4](images/en/shaft-12.png)

   ![Step 4](images/en/shaft-13.png)

   ![Step 4](images/en/shaft-14.png)

5. **Shell.** The “Right” view (the menu of the “Isometric” button above the ribbon); the “Shell” button, click the right end face — it becomes open; wall thickness `2`, “OK”: the shaft becomes hollow (make the shell before the chamfers and the fillets — with them the kernel does not build it), a bottom 2 thick stays at the left end.

   ![Step 5](images/en/shaft-15.png)

   ![Step 5](images/en/shaft-16.png)

   ![Step 5](images/en/shaft-17.png)

   ![Step 5](images/en/shaft-18.png)

6. **Chamfers.** Click the edge of one end, Ctrl+click the edge of the other; the “Chamfer” button — or **Shift+C**; size `1`, “OK”.

   ![Step 6](images/en/shaft-19.png)

   ![Step 6](images/en/shaft-20.png)

   ![Step 6](images/en/shaft-21.png)

   ![Step 6](images/en/shaft-22.png)

7. **Fillet.** The same way both outer edges of the collar and the “Fillet” button — or **Shift+F**; radius `2`, “OK”.

   ![Step 7](images/en/shaft-23.png)

   ![Step 7](images/en/shaft-24.png)

   ![Step 7](images/en/shaft-25.png)

   ![Step 7](images/en/shaft-26.png)

8. **Hole point.** The “Left” view (the menu of the “Isometric” button above the ribbon), click the end face, “Sketch”, the “point” button (**P**) and a click at the center of the end; “Exit sketch”.

   ![Step 8](images/en/shaft-27.png)

   ![Step 8](images/en/shaft-28.png)

   ![Step 8](images/en/shaft-29.png)

   ![Step 8](images/en/shaft-30.png)

   ![Step 8](images/en/shaft-31.png)

9. **Tapped hole.** The “Hole” button (in the “Thread” group), the type “Tapped”, the size “M6”, the end “Through all”, “OK” — a tapped hole in the bottom with the conventional thread depiction.

   ![Step 9](images/en/shaft-32.png)

   ![Step 9](images/en/shaft-33.png)

   ![Step 9](images/en/shaft-34.png)

   ![Step 9](images/en/shaft-35.png)

   ![Step 9](images/en/shaft-36.png)

   ![Step 9](images/en/shaft-37.png)


## 3d. Lesson: a bracket — rib, mirror, pattern, sweep, loft

An angle extruded symmetrically, a rib in the mid plane by the “Rib” command, a hole in the base and its mirror copy, a row of holes in the wall by a linear pattern, a hook swept along a path and a tapered foot by a loft.

1. **Angle profile.** The “Front” plane, “Sketch” (**Shift+S**), “Line” (**L**) — the points in the order of the numbers, the last at the first.

   ![Step 1](images/en/bracket-01.png)

   ![Step 1](images/en/bracket-02.png)

   ![Step 1](images/en/bracket-03.png)

   ![Step 1](images/en/bracket-04.png)

2. **Dimensions.** “Dimension” (**D**): the base `40`, the height `30`, the flange thicknesses `5` and `5`.

   ![Step 2](images/en/bracket-05.png)

   ![Step 2](images/en/bracket-06.png)

   ![Step 2](images/en/bracket-07.png)

   ![Step 2](images/en/bracket-08.png)

3. **Symmetric extrude.** “Exit sketch”, “Extrude” (**Shift+E**), the end “Symmetric”, depth `30`, “OK” — an angle 30 wide, 15 to each side of the “Front” plane.

   ![Step 3](images/en/bracket-09.png)

   ![Step 3](images/en/bracket-10.png)

   ![Step 3](images/en/bracket-11.png)

   ![Step 3](images/en/bracket-12.png)

   ![Step 3](images/en/bracket-13.png)

4. **Rib profile.** “Front” and “Sketch” again; “Line” — one line across the inner corner: from a point on the wall (height 17.5) to a point on the base (17.5 from the wall). No dimensions are needed, and the ends need not lie on the faces: the rib extends the profile to the walls itself.

   ![Step 4](images/en/bracket-14.png)

   ![Step 4](images/en/bracket-15.png)

   ![Step 4](images/en/bracket-16.png)

   ![Step 4](images/en/bracket-17.png)

5. **Rib.** “Exit sketch”, the “Rib” button (after “Shell”), thickness `4` (“Both sides” — 2 on each side of the “Front” plane), “OK”: the gusset fills the triangle between the line and the corner.

   ![Step 5](images/en/bracket-18.png)

   ![Step 5](images/en/bracket-19.png)

   ![Step 5](images/en/bracket-20.png)

   ![Step 5](images/en/bracket-21.png)

6. **Hole in the base.** Click the top of the base, “Sketch”, a circle near the edge with the diameter `6`, “Exit sketch”, “Extrude”, the end “Through all”, the “Cut” operation, “OK”.

   ![Step 6](images/en/bracket-22.png)

   ![Step 6](images/en/bracket-23.png)

   ![Step 6](images/en/bracket-24.png)

   ![Step 6](images/en/bracket-25.png)

   ![Step 6](images/en/bracket-26.png)

   ![Step 6](images/en/bracket-27.png)

   ![Step 6](images/en/bracket-28.png)

   ![Step 6](images/en/bracket-29.png)

7. **Mirror feature.** The “Mirror” button of the part ribbon, click “Cut1” in the tree (what to mirror) and the “Front” plane (about what), “OK” — the hole appears on the other side.

   ![Step 7](images/en/bracket-30.png)

   ![Step 7](images/en/bracket-31.png)

   ![Step 7](images/en/bracket-32.png)

   ![Step 7](images/en/bracket-33.png)

8. **Hole in the wall.** The “Left” view, click the outer side of the wall, “Sketch”, a circle `6`, exit, “Extrude” “Through all”, “Cut”, “OK”.

   ![Step 8](images/en/bracket-34.png)

   ![Step 8](images/en/bracket-35.png)

   ![Step 8](images/en/bracket-36.png)

   ![Step 8](images/en/bracket-37.png)

   ![Step 8](images/en/bracket-38.png)

   ![Step 8](images/en/bracket-39.png)

   ![Step 8](images/en/bracket-40.png)

   ![Step 8](images/en/bracket-41.png)

9. **Linear pattern.** The “Pattern” button → “Linear”, “Cut2” and “Y axis” in the tree, count `2`, spacing `12`, “OK” — a row of two holes.

   ![Step 9](images/en/bracket-42.png)

   ![Step 9](images/en/bracket-43.png)

   ![Step 9](images/en/bracket-44.png)

   ![Step 9](images/en/bracket-45.png)

   ![Step 9](images/en/bracket-46.png)

   ![Step 9](images/en/bracket-47.png)

10. **Path.** The “Front” plane, “Sketch”; “Line” (**L**) — from the outer side of the wall at height 20 outwards by 12, then “Tangent” (**T**) — an arc down (a quarter circle R8); “Exit sketch”.

    ![Step 10](images/en/bracket-48.png)

    ![Step 10](images/en/bracket-49.png)

    ![Step 10](images/en/bracket-50.png)

    ![Step 10](images/en/bracket-51.png)

    ![Step 10](images/en/bracket-52.png)

    ![Step 10](images/en/bracket-53.png)

    ![Step 10](images/en/bracket-54.png)

11. **Section.** The “Left” view, click the outer side of the wall, “Sketch”, a circle `6` centered at the start of the path, “Exit sketch”.

    ![Step 11](images/en/bracket-55.png)

    ![Step 11](images/en/bracket-56.png)

    ![Step 11](images/en/bracket-57.png)

    ![Step 11](images/en/bracket-58.png)

12. **Sweep.** The “Sweep” button: click the “Profile” field and the circle sketch in the tree, the “Path” field and the path sketch in the tree, “OK” — a bent Ø6 hook comes out of the wall.

    ![Step 12](images/en/bracket-59.png)

    ![Step 12](images/en/bracket-60.png)

    ![Step 12](images/en/bracket-61.png)

    ![Step 12](images/en/bracket-62.png)

    ![Step 12](images/en/bracket-63.png)

    ![Step 12](images/en/bracket-64.png)

13. **First loft section.** The “Top” plane (the bottom of the base lies on it), “Sketch”, “Rectangle” (**R**) 12 × 12 under the base, “Exit sketch”.

    ![Step 13](images/en/bracket-65.png)

    ![Step 13](images/en/bracket-66.png)

    ![Step 13](images/en/bracket-67.png)

    ![Step 13](images/en/bracket-68.png)

    ![Step 13](images/en/bracket-69.png)

14. **A plane below.** “Top” in the tree again, “Plane” → “Offset”, distance `8`, the “Flip” button — the plane below “Top”, “OK”.

    ![Step 14](images/en/bracket-70.png)

    ![Step 14](images/en/bracket-71.png)

    ![Step 14](images/en/bracket-72.png)

    ![Step 14](images/en/bracket-73.png)

    ![Step 14](images/en/bracket-74.png)

15. **Second section.** The new plane in the tree, “Sketch”, “circle” (**C**) Ø8 under the center of the rectangle, “Exit sketch”.

    ![Step 15](images/en/bracket-75.png)

    ![Step 15](images/en/bracket-76.png)

    ![Step 15](images/en/bracket-77.png)

    ![Step 15](images/en/bracket-78.png)

    ![Step 15](images/en/bracket-79.png)

16. **Loft.** The “Loft” button (the “Loft” group), in the tree — the rectangle sketch, then the circle sketch, “OK” — a foot tapering from the square to the circle stands under the base.

    ![Step 16](images/en/bracket-80.png)

    ![Step 16](images/en/bracket-81.png)

    ![Step 16](images/en/bracket-82.png)

    ![Step 16](images/en/bracket-83.png)

    ![Step 16](images/en/bracket-84.png)


## 3e. Lesson: a part drawing

The drawing of the shaft from lesson 3c: an A3 sheet at 2:1, the main view, a projected view, a section along the axis, the dimensions from the model and your own dimension from the axis, roughness, a tolerance set in the drawing, a framed text of technical requirements and the PDF output. Open the shaft from lesson 3c or your own part and put the marks on it (section 6c): roughness Ra 1.6 on the collar and the fit k6 on a journal — step 7 and the dimension of step 11 bring them to the drawing. Every picture outlines the place to click, the number is the order of the clicks.

1. **New drawing.** Click the “New drawing” button above the ribbon. The sheet and the “Drawing” tab open, with the “Drawing and sheet” panel on the right.

   ![Step 1](images/en/drawing-01.png)

2. **Format and orientation.** In the panel on the right choose the format “A3” and the orientation “Landscape”.

   ![Step 2](images/en/drawing-02.png)

3. **Scale.** Type `2:1` into the “Scale” field, Enter (or choose it from the GOST 2.302 list).

   ![Step 3](images/en/drawing-03.png)

4. **Main view.** Click “View ▾” on the “Drawing” tab, choose “Shaft” (the name of the part) and click on the sheet where the view goes.

   ![Step 4](images/en/drawing-04.png)

   ![Step 4](images/en/drawing-05.png)

5. **Projected view.** While the main view is selected, click “Views ▾” (the main part of the button is “Projected view”) and then to the right of the main view — a view from the left appears, aligned with the main one.

   ![Step 5](images/en/drawing-06.png)

   ![Step 5](images/en/drawing-07.png)

6. **Section along the axis.** Click the main view (a frame selects it), the “Section” button, hover the shaft axis — it is highlighted — and click: the section line goes along the whole axis and is bound to it (after an edit of the shaft the section stays on the axis). The third click — below the view — places the section.

   ![Step 6](images/en/drawing-08.png)

   ![Step 6](images/en/drawing-09.png)

   ![Step 6](images/en/drawing-10.png)

7. **Additional information.** In the arrow menu of the “Insert all model dimensions ▾” button choose “Place all additional information” — the marks of the model appear on the views: the roughness sign of the collar.

   ![Step 7](images/en/drawing-11.png)

8. **Moving a mark.** Drag the roughness sign with the mouse to a free place — the leader goes to the nearest point of the surface by itself. Delete removes the selected sign, Ctrl+Z brings it back.

   ![Step 8](images/en/drawing-12.png)

9. **Dimensions from the model.** Click “Insert all model dimensions” — the dimensions of the shaft sketch appear on the views (the roughness sign is already moved away and does not get in the way).

   ![Step 9](images/en/drawing-13.png)

10. **Dimension from the axis.** Click “Dimension”, then the shaft axis (it is highlighted before the lines it coincides with), the top line of the collar and the place of the dimension — the collar radius `15`. Esc leaves the dimension mode.

    ![Step 10](images/en/drawing-14.png)

    ![Step 10](images/en/drawing-15.png)

11. **Tolerance set in the drawing.** “Dimension”, click the top and the bottom lines of the journal and the place — the dimension `Ø20k6` (the fit of the model); Esc — the dimension stays selected. In the panel on the right turn on “Set in drawing” and type `h6` into the tolerance field, Enter: this drawing shows `Ø20h6` (purple on screen), the fit of the part does not change.

    ![Step 11](images/en/drawing-16.png)

    ![Step 11](images/en/drawing-17.png)

    ![Step 11](images/en/drawing-18.png)

    ![Step 11](images/en/drawing-19.png)

12. **Framed text.** Click “Text” and stretch a frame with the mouse on a free place of the sheet; type the heading “Technical requirements”, Enter, and the text of a requirement — the lines wrap to the frame width by themselves; **Ctrl+Enter** — done, the text stays selected. In the “Text” block of the panel on the right select the heading and click “B” (bold; while typing on the sheet — **Ctrl+B**, **Ctrl+I**, **Ctrl+U**), **Ctrl+Enter**.

    ![Step 12](images/en/drawing-20.png)

    ![Step 12](images/en/drawing-21.png)

    ![Step 12](images/en/drawing-22.png)

13. **PDF.** File → Export → PDF… — a list of the drawings appears on the right with the current one checked; click “OK” and give the file name. The sheet is saved as a vector A3 PDF.

    ![Step 13](images/en/drawing-23.png)

    ![The finished drawing](images/en/drawing-24.png)


## 3f. Lesson: an assembly

An assembly of a plate with two Ø10 holes and two pins: inserting parts, mates, an instance pattern, an interference check, an exploded view and a bill of materials. Build two parts (lesson 3): «Plate» — a rectangle 80 × 40 on the «Top» plane, an extrusion of 10 and two Ø10 through holes centred at (20, 20) and (60, 20); «Pin» — a Ø10 circle, an extrusion of 30. Every screenshot outlines the place to click; the number is the order of clicks.

1. **New assembly.** Click «New assembly» above the ribbon. «Assembly1» appears in the tree and the «Assembly» tab opens.

   ![Step 1](images/en/assembly-01.png)

2. **The first part.** «Insert ▾» → «Plate». The first inserted instance is fixed: «Plate <1>» stays in place and does not move.

   ![Step 2](images/en/assembly-02.png)

3. **The second part.** «Insert ▾» → «Pin». The «Mate» panel opens for the pin at once — a mate series: create them one after another (✓), Esc — exit.

   ![Step 3](images/en/assembly-03.png)

4. **The pin into the hole.** Click the cylindrical face of the left hole of the plate, then the side face of the pin — the type «Concentric» is chosen by itself; ✓. The pin goes onto the hole axis; the panel stays open for the next mate.

   ![Step 4](images/en/assembly-04.png)

   ![Step 4](images/en/assembly-05.png)

5. **Faces flush.** Click the top face of the plate and the top end of the pin — «Coincident»; ✓.

   ![Step 5](images/en/assembly-06.png)

   ![Step 5](images/en/assembly-07.png)

6. **End of the series.** Press Esc. The pin can still only turn about its axis — for a round pin that does not matter.

   ![Step 6](images/en/assembly-08.png)

7. **Instance pattern.** On the «Assembly» tab click «Pattern», in the panel — «Instance», then the pin in the view.

   ![Step 7](images/en/assembly-09.png)

   ![Step 7](images/en/assembly-10.png)

   ![Step 7](images/en/assembly-11.png)

8. **Direction, count and spacing.** Click «Direction» and «X axis» in the tree; «Count» — `2` (together with the source), «Spacing» — `40`; ✓. The copy of the pin goes into the second hole; in the tree it is under the node «Instance pattern1».

   ![Step 8](images/en/assembly-12.png)

   ![Step 8](images/en/assembly-13.png)

   ![Step 8](images/en/assembly-14.png)

   ![Step 8](images/en/assembly-15.png)

9. **Interference check.** Click «Interference»: the notice «No interference» appears — the pins stand in the holes, no parts go into each other. If the pin were thicker than the hole, the «Interference» panel would open with the list of pairs and the volume of the common part, and the pair would be highlighted in red. The cross closes the notice.

   ![Step 9](images/en/assembly-16.png)

   ![Step 9](images/en/assembly-17.png)

10. **Exploded view.** Click «Exploded view»: the pins leave the holes along their axes. Parts can also be pulled apart with the mouse; the working positions and the mates do not change.

    ![Step 10](images/en/assembly-18.png)

    ![Step 10](images/en/assembly-19.png)

11. **Back.** Click «Exploded view» again — the assembly is assembled (the next click brings back your exploded view).

    ![Step 11](images/en/assembly-20.png)

12. **Bill of materials.** Click «New bill of materials» at the end of the «Assembly» tab: the bill of materials of the assembly opens — «Plate» 1 pc., «Pin» 2 pcs. (the copies of a pattern are counted together with the source). The rows are edited in the table on the right (section 6d).

    ![Step 12](images/en/assembly-21.png)

    ![The finished bill of materials](images/en/assembly-22.png)


## 3g. Lesson: a sheet metal part

A tray of 2 mm sheet: a base wall, flanges, a cut, the flat pattern and its export to DXF for laser cutting. Every screenshot outlines the place to click; the number is the order of clicks.

1. **New sheet metal part.** Click the arrow of «New part ▾» above the ribbon and choose «Sheet metal part». A part with «SheetMetal1» — the sheet parameters — appears in the tree (no body yet).

   ![Step 1](images/en/sheet-01.png)

2. **Sheet thickness.** Click «Sheet parameters…» on the ribbon, type `2` in the «Thickness» field and click ✓. Leave the bend radius and the K-factor at their defaults (2 mm and 0.44).

   ![Step 2](images/en/sheet-02.png)

   ![Step 2](images/en/sheet-03.png)

   ![Step 2](images/en/sheet-04.png)

3. **Wall sketch.** Select the «Top» plane in the tree and click «Sketch». Draw a rectangle from the origin and give it the dimensions `100` and `60` (lesson 3), then click «Exit sketch».

   ![Step 3](images/en/sheet-05.png)

   ![Step 3](images/en/sheet-06.png)

   ![Step 3](images/en/sheet-07.png)

   ![Step 3](images/en/sheet-08.png)

4. **Base wall.** Click «Base wall» — the sketch is picked by itself; ✓. You get a 100 × 60 × 2 plate («Wall1»); its sketch is hidden.

   ![Step 4](images/en/sheet-09.png)

   ![Step 4](images/en/sheet-10.png)

5. **Flanges.** Click «Flange» and, in the view, the two long top edges of the wall (each click adds or removes an edge).

   ![Step 5](images/en/sheet-11.png)

   ![Step 5](images/en/sheet-12.png)

6. **Flange length.** Type `20` in the «Length» field (the angle is 90°) and click ✓. You get a tray with two sides («Flange1»).

   ![Step 6](images/en/sheet-13.png)

   ![Step 6](images/en/sheet-14.png)

7. **Cut sketch.** Click the top face of the wall and «Sketch»; draw a Ø20 circle in the middle of the wall and click «Exit sketch».

   ![Step 7](images/en/sheet-15.png)

   ![Step 7](images/en/sheet-16.png)

   ![Step 7](images/en/sheet-17.png)

   ![Step 7](images/en/sheet-18.png)

8. **Sheet cut.** Click «Sheet cut» — the sketch is picked by itself; ✓. The cut always goes through the sheet and gets into the flat pattern.

   ![Step 8](images/en/sheet-19.png)

   ![Step 8](images/en/sheet-20.png)

9. **Flat pattern.** Click the «Unfold» toggle: instead of the part the view shows the flat blank — the wall with the flanges in its plane, the bend lines and the cut.

   ![Step 9](images/en/sheet-21.png)

   ![Step 9](images/en/sheet-22.png)

10. **DXF for cutting.** File → Export → «Flat pattern DXF…»: the panel «Export flat pattern DXF» opens on the right with this part in «Contents» and a check line — the number of cut contours and the area; click ✓ and give the file name. The DXF holds the outline of the blank, the cut and the bend lines (a check box of the panel turns them off).

    ![Step 10](images/en/sheet-23.png)

11. **Back.** Click «Unfold» again — the view shows the folded part again.

    ![Step 11](images/en/sheet-24.png)

    ![The finished part](images/en/sheet-25.png)


## 3h. Lesson: standard parts and connections

Two plates 100 × 40 × 20 fastened together: a bolt and a nut from the library by attachments, a bolted joint with the wizard (holes, bolt, washers and nut in one action) and the solution «Counterbored screw» from the library of methods. Build two parts «Plate 1» and «Plate 2» (lesson 3) — a 100 × 40 rectangle on «Top», an extrusion of 20 (the second one in the opposite direction) and a Ø9 through hole centred at (20, 20) — and insert both into the assembly «Assembly» (lesson 3f). Every screenshot outlines the place to click; the number is the order of clicks.

1. **The assembly.** Click «Assembly» in the tree — it becomes active, the «Assembly» tab opens.

   ![Step 1](images/en/library-01.png)

2. **The library.** «Insert ▾» → «From library…»: the panel «Standard parts library» opens on the right.

   ![Step 2](images/en/library-02.png)

3. **The bolt.** Type `7798` in the search field — the catalog shows the items of this standard; click the hexagon head bolt of GOST 7798.

   ![Step 3](images/en/library-03.png)

   ![Step 3](images/en/library-04.png)

4. **Size and attachments.** In the «Size» list choose «M8×50». The attachments of the bolt are «Hole» and «Bearing surface»: click the hole of the upper plate in the view, then its top face — under the head. Click «Insert by attachments»: the bolt goes into the hole with its head on the face; the program creates the mates itself.

   ![Step 4](images/en/library-05.png)

   ![Step 4](images/en/library-06.png)

   ![Step 4](images/en/library-07.png)

5. **The nut.** «Insert ▾» → «From library…» again, search `5915`, the nut of GOST 5915, size «M8».

   ![Step 5](images/en/library-08.png)

   ![Step 5](images/en/library-09.png)

   ![Step 5](images/en/library-10.png)

   ![Step 5](images/en/library-11.png)

6. **The nut on the bolt.** Show the view from below (Ctrl+6); the hole is taken by the bolt, so give the axis with the bolt shank below the plate, then click the bottom face of the lower plate and «Insert by attachments».

   ![Step 6](images/en/library-12.png)

   ![Step 6](images/en/library-13.png)

   ![Step 6](images/en/library-14.png)

7. **Connection wizard.** Click «Connection» on the «Assembly» tab: the «Connection wizard» opens on the right. Choose «Bolted joint» in the list of solutions.

   ![Step 7](images/en/library-15.png)

   ![Step 7](images/en/library-16.png)

8. **Connection places.** Click the top face of the upper plate where the bolt is needed (the click point is the place of the bolt), show the view from below (Ctrl+6) and click the bottom face of the lower plate — «Face under the nut». Leave the variants (fasteners, thread, length, washers, nut) as proposed — the length is picked by the thickness of the pack. Click «OK»: holes for the bolt appear in the plates, the bolt, the washers and the nut are placed.

   ![Step 8](images/en/library-17.png)

   ![Step 8](images/en/library-18.png)

   ![Step 8](images/en/library-19.png)

   ![Step 8](images/en/library-20.png)

9. **Counterbored screw.** «Connection» once more, «Counterbored screw» in the list of solutions, click the top face near the right end and «OK»: the upper plate gets a counterbore under the head and a clearance hole, the lower one a threaded hole, and the GOST R ISO 4762 screw is in place.

   ![Step 9](images/en/library-21.png)

   ![Step 9](images/en/library-22.png)

   ![Step 9](images/en/library-23.png)

   ![Step 9](images/en/library-24.png)

   ![Step 9](images/en/library-25.png)

10. **Bill of materials.** Click «New bill of materials»: the section «Standard items» lists the bolts, nuts, washers and the screw with their designations by the standards.

    ![Step 10](images/en/library-26.png)

    ![The finished bill of materials](images/en/library-27.png)


## 3i. Lesson: a frame of profiles

A welded frame 600 × 400 with a crossbar of the GOST 8639 square tube: an axes sketch, the profile, mitered corners, the crossbar trimmed to the long sides, welds by the nodes and a cut list table on the drawing. Every screenshot outlines the place to click; the number is the order of clicks.

1. **New assembly.** Click «New assembly» above the ribbon: a frame is built in an assembly on assembly sketches.

   ![Step 1](images/en/frame-01.png)

2. **Skeleton sketch.** Select the «Front» plane in the tree and click «Sketch» on the «Assembly» tab.

   ![Step 2](images/en/frame-02.png)

   ![Step 2](images/en/frame-03.png)

3. **Side axes.** Draw a rectangle from the origin and give it the dimensions `600` and `400` — these are the axes of the future tubes.

   ![Step 3](images/en/frame-04.png)

4. **Crossbar axis.** With the «Line» tool join the middles of the long sides (the «Midpoint» snap is highlighted at the cursor) and click «Exit sketch».

   ![Step 4](images/en/frame-05.png)

   ![Step 4](images/en/frame-06.png)

5. **Frame and profile.** Click «Frame» on the «Assembly» tab. Type `8639` in the profile search field and choose the square tube in the «Profile» list; leave «Size» at its default (40×3).

   ![Step 5](images/en/frame-07.png)

   ![Step 5](images/en/frame-08.png)

   ![Step 5](images/en/frame-09.png)

6. **Sides.** Click any side of the rectangle in the view: «As a chain» is on, so all four sides go into the frame — each becomes a tube of its own.

   ![Step 6](images/en/frame-10.png)

7. **Crossbar.** Clear «As a chain» and click the axis of the crossbar — the fifth member. Its ends are not at the ends of the sides, so it is not in the nodes.

   ![Step 7](images/en/frame-11.png)

   ![Step 7](images/en/frame-12.png)

8. **Corners.** In the «Corners» list — «Miter» (a cut along the bisector of the corner).

   ![Step 8](images/en/frame-13.png)

9. **Trim of the crossbar start.** In the «Member» list choose the crossbar and press «Member end»: in the section that opens — «Start», in «Trim» — «Along the target face», in «Up to» — the bottom side: the crossbar butts against it with a flat cut.

   ![Step 9](images/en/frame-14.png)

   ![Step 9](images/en/frame-15.png)

   ![Step 9](images/en/frame-16.png)

   ![Step 9](images/en/frame-17.png)

   ![Step 9](images/en/frame-18.png)

10. **Trim of the end and done.** «Member end» — «End», «Trim» — «Along the target face», «Up to» — the top side; ✓. The tree shows «Frame1» with five members; the crossbar is between the sides, without an overlap.

    ![Step 10](images/en/frame-19.png)

    ![Step 10](images/en/frame-20.png)

    ![Step 10](images/en/frame-21.png)

    ![Step 10](images/en/frame-22.png)

    ![Step 10](images/en/frame-23.png)

11. **Welds.** Right-click «Frame1» in the tree and choose «Welds by nodes…»: the «Weld» panel opens with the nodes of the frame. Type `3` in the «Leg» field and click ✓ — welds are placed in the four corners and at both ends of the crossbar (six welds).

    ![Step 11](images/en/frame-24.png)

    ![Step 11](images/en/frame-25.png)

    ![Step 11](images/en/frame-26.png)

    ![Step 11](images/en/frame-27.png)

12. **Frame drawing.** Click «New drawing», choose the format «A3», the orientation «Landscape» and type the scale `1:5` in the panel on the right. «View ▾» → «Assembly1» and a click on the sheet — the main view of the frame is placed.

    ![Step 12](images/en/frame-28.png)

    ![Step 12](images/en/frame-29.png)

    ![Step 12](images/en/frame-30.png)

    ![Step 12](images/en/frame-31.png)

13. **Cut list table.** Right-click inside the outline of the view and choose «Cut list table»: a table goes to the right of the view with item numbers, names, blank lengths (the crossbar — 360, between the inner faces of the sides), cut angles at each end, quantity and mass. It follows edits of the frame; its menu has «Save as CSV…» for cutting.

    ![Step 13](images/en/frame-32.png)

    ![The finished drawing](images/en/frame-33.png)


## 3j. Lesson: an assembly drawing

An assembly of a flange on a plate and its assembly drawing: mates, the main view, a view from above, a section through the holes, item numbers, a parts list and technical requirements. Build two parts (lesson 3): «Flange» — a 180 × 40 rectangle on «Top», an extrusion of 10 and two Ø11 through holes centred at (20, 20) and (40, 20); «Plate» — the same rectangle, an extrusion of 10 in the opposite direction (below the «Top» plane). Every screenshot outlines the place to click; the number is the order of clicks.

1. **New assembly.** Click «New assembly» above the ribbon.

   ![Step 1](images/en/asm-lesson-01.png)

2. **The flange.** «Insert ▾» → «Flange»: the first instance is fixed.

   ![Step 2](images/en/asm-lesson-02.png)

3. **The plate.** «Insert ▾» → «Plate»: the «Mate» panel opens for the plate — a mate series.

   ![Step 3](images/en/asm-lesson-03.png)

4. **The plate under the flange.** Click the top face of the plate, show the view from below (Ctrl+6) and click the bottom face of the flange — «Coincident»; ✓.

   ![Step 4](images/en/asm-lesson-04.png)

   ![Step 4](images/en/asm-lesson-05.png)

   ![Step 4](images/en/asm-lesson-06.png)

5. **Front faces flush.** Back to the isometric view (Ctrl+7), click the front face of the plate and the front face of the flange — «Coincident»; ✓.

   ![Step 5](images/en/asm-lesson-07.png)

   ![Step 5](images/en/asm-lesson-08.png)

6. **End faces flush.** The right end face of the plate and the right end face of the flange — «Coincident»; ✓. The plate is fully defined — the series ends by itself.

   ![Step 6](images/en/asm-lesson-09.png)

   ![Step 6](images/en/asm-lesson-10.png)

   ![Step 6](images/en/asm-lesson-11.png)

7. **New drawing.** Click «New drawing» above the ribbon; in the «Drawing and sheet» panel on the right choose the format «A3» and the orientation «Landscape».

   ![Step 7](images/en/asm-lesson-12.png)

   ![Step 7](images/en/asm-lesson-13.png)

8. **Main view.** «View ▾» → «Assembly1» and a click on the sheet where the view goes.

   ![Step 8](images/en/asm-lesson-14.png)

   ![Step 8](images/en/asm-lesson-15.png)

9. **View from above.** While the main view is selected, click «Projected view» and then below the main view — the view from above is placed, aligned with the main one.

   ![Step 9](images/en/asm-lesson-16.png)

   ![Step 9](images/en/asm-lesson-17.png)

10. **Section A-A.** Click the view from above (it is selected with a frame) and «Section»; click two points of the section line — through the hole centres from edge to edge of the view — and with the third click below place the section. The cut parts are hatched, each with its own hatch slope.

    ![Step 10](images/en/asm-lesson-18.png)

    ![Step 10](images/en/asm-lesson-19.png)

    ![Step 10](images/en/asm-lesson-20.png)

11. **Item numbers.** In the arrow menu of «Insert all model dimensions ▾» choose «Place all unplaced item numbers»: every part gets the number of its bill of materials row on a shelf with a leader. A number can be dragged; a single number is placed by «Item number» and a click on a line of the part.

    ![Step 11](images/en/asm-lesson-21.png)

    ![Step 11](images/en/asm-lesson-22.png)

12. **Parts list.** Click «Parts list»: a table per GOST 2.106 goes above the title block — the documentation and parts sections with item numbers, designations, names and quantities. The separate bill of materials document is «New bill of materials» on the «Assembly» tab (lesson 3f).

    ![Step 12](images/en/asm-lesson-23.png)

13. **Technical requirements.** Click «Text», stretch a frame on a free place of the sheet and type the items of the requirements — the lines wrap by the frame width by themselves; **Ctrl+Enter** — done.

    ![Step 13](images/en/asm-lesson-24.png)

    ![Step 13](images/en/asm-lesson-25.png)

    ![The finished drawing](images/en/asm-lesson-26.png)


## 3k. Lesson: import and recognition

A supplier's part came as a STEP file — a body without history. The program recognizes its design in it: sketches and features that are edited like ones you built. The lesson takes a housing 30 × 20 × 10 with a Ø6 hole and a corner pocket: import with recognition, edits of the hole diameter and the thickness, export back to STEP. Every screenshot outlines the place to click; the number is the order of clicks.

1. **Import.** File → Import → STEP… and choose the file: the «Import» panel opens on the right with the file name.

   ![Step 1](images/en/import-01.png)

2. **Recognize design.** In the list below the file name choose «Recognize design» (instead of «Import as body»). Leave the shape healing and the size rounding tolerances as they are.

   ![Step 2](images/en/import-02.png)

3. **Done.** Click ✓: a part named by the file appears with the notice «History recovered» («Details» — what was recognized and how).

   ![Step 3](images/en/import-03.png)

4. **History.** The tree shows the features the program built the body of: «Extrude1» — the 6 mm base under the pocket, «Extrude2» — the 4 mm boss beside the pocket, «Cut1» — the through hole; each has its own sketch with dimensions.

   ![Step 4](images/en/import-04.png)

5. **Hole sketch.** Expand «Cut1» and double-click its sketch: the sketch opens and the view turns to it.

   ![Step 5](images/en/import-05.png)

6. **Diameter.** Double-click the dimension `Ø6` and type `8`, Enter.

   ![Step 6](images/en/import-06.png)

7. **Exit the sketch.** Click «Exit sketch»: the hole is Ø8 now.

   ![Step 7](images/en/import-07.png)

8. **Base.** Double-click «Extrude1» in the tree — the extrusion panel opens.

   ![Step 8](images/en/import-08.png)

9. **Thickness.** Type `10` instead of `6` in the «Depth» field.

   ![Step 9](images/en/import-09.png)

10. **Rebuild.** Click ✓: the base is 4 mm thicker, the boss and the through hole followed it — recognized features are linked just like ones built by hand.

    ![Step 10](images/en/import-10.png)

11. **Back to STEP.** File → Export → STEP… and the file name: the changed part goes to the supplier as a STEP body (section 9).

    ![The finished part](images/en/import-11.png)


## 3l. Lesson: working with an agent

An AI agent (Claude Code, Claude Desktop, ChatGPT/Codex) connects to construe over the MCP protocol and builds the model by your request in words, and you see and check every edit of it in the window. In the lesson the agent builds a 40 × 20 × 10 box with the top edges rounded in your document, sees where you clicked, changes a size and sends a problem report. Save an empty part into the folder where the models will be (for example, `models/box.construe`). In the screenshots the agent is called «test-harness» — the name of the test harness; yours will be «claude-code» or the name of your harness. Connection details — section 9e.

1. **Connecting.** File → Agents → **Connect to Claude Code**: construe writes the settings of Claude Code (the `construe` server and the permission of its tools) and turns the access for agents on; the notice names the changed files. Restart Claude Code.

   ![Step 1](images/en/agent-01.png)

2. **Agent setup.** At the first connection of a new agent the **Agent setup** window opens: the name and the key of the agent, the allowed folders (**Add folder…**, **Revoke**) and the report token. A folder can be added here or later, at the first request of the agent; close the window.

   ![Step 2](images/en/agent-02.png)

3. **Agent connected.** The status bar shows the «Agent connected» indicator with the name of the agent. Click it.

   ![Step 3](images/en/agent-03.png)

4. **List of agents.** The list of the connected agents: the name, the session and the time of connection; the item **Stop** of a long command of an agent appears here too.

   ![Step 4](images/en/agent-04.png)

5. **A request in words.** Write to the agent: «build a box 40 × 20 × 10 in construe and round the top edges along its length with radius 1». The agent sends a batch of commands with the expected result (one body, the volume). The document is in a folder the agent is not allowed yet — construe brings up the **Agent access** window: click **Allow folder** (the permission is remembered). While the window is open, the agent knows that you are being waited for.

   ![Step 5](images/en/agent-05.png)

6. **The result in the window.** The box appears in the view, the tree shows «Sketch1», «Extrude1», «Fillet1»: the edits of the agent are seen at once, and you can work on the document alongside it.

   ![Step 6](images/en/agent-06.png)

7. **The check.** Double-click «Extrude1»: the panel shows the depth `10`, as you asked. Esc closes the panel without changes.

   ![Step 7](images/en/agent-07.png)

   ![Step 7](images/en/agent-08.png)

8. **Show the agent.** Click the top face of the box and ask the agent: «what did I select?» — it reads your click (the face and the point) from the journal of the person's actions.

   ![Step 8](images/en/agent-09.png)

9. **An edit in words.** «Make it 15 high»: the agent changes the depth of the extrusion in the history, the box in the window rebuilds together with the fillet. If the edit is not needed — File → Agents → **Undo agent edits**: the whole task is undone in one step.

   ![Step 9](images/en/agent-10.png)

10. **Agent report.** When the agent notices a program error, it sends a problem report to the developers itself — the same one you send from Help → «Report a problem…» (section 9b): with its description, its calls and answers, the journals and the document files. The agent tells the report number in its answer; the construe window does not change meanwhile. A report of a failure caused by a command of the agent (a hang, a crash) is offered to the agent by the window, and after it is sent the window tells the number in a notice.

11. **Permissions.** File → «Program settings…» → the **Agents** section: the agent and the folder allowed to it; **Revoke** takes the permission back, **Add folder…** gives a new one.

    ![Step 11](images/en/agent-11.png)


## 4. Sketch

![A sketch](images/en/sketch.png)

### 4.1. Entering and leaving

- New sketch: select a plane or planar face → Shift+S (or the “Sketch” button, or double-click a plane in the tree). If nothing is selected, “Sketch” waits for a click: click a reference plane or a datum plane (in the view or in the tree) or a planar face of a body — including a planar end face of a revolved body; Esc cancels.
- Edit: double-click the sketch in the tree or “Edit sketch” in the context menu.
- On entering, the view turns "normal to" the sketch plane and fits the sketch together with the part into the window. The arrows of small dimensions that have no room on the dimension line move outside by themselves.
- Leave: Ctrl+Enter, ✓ in the corner of the view, the “Exit sketch” button. If a dimension value field is open, ✓ applies what is typed (an invalid value keeps the sketch open, the field tells the error); open tool fields (the size while drawing, fillet, chamfer, offset) close without changes. If nothing was changed in the sketch, Esc (with no tool and no selection) closes it, like ✗; after changes Esc does **not** leave the sketch — so that work is never lost by accident.
- **Cancel**: the red ✗ next to the green ✓ in the corner of the view — leave the sketch cancelling all its changes since you opened it (in one step; Ctrl+Z brings them back). A new sketch left empty is deleted, and its plane or face stays selected — you can start again at once.

  ![Accept and cancel the sketch](images/en/ref-sketch-cancel-01.png)

- All changes are recorded immediately; every action is a separate undo step. Ctrl+Z in a sketch undoes one action and keeps the sketch open; the view does not change.

### 4.2. Drawing tools

The first button of the “Sketch” tab is **“Select”** (the default mode; its menu has “Select all”, Ctrl+A), next to it are “Construction geometry” and “Trim” (its menu has “Extend”, “Split”, “Split at intersections”, “Corner”). The button of the current tool is shown pressed. Esc and the end of one-shot commands return to the Select mode.

Variants of one tool are grouped into a button with an arrow: “Rectangle”, “Primitives”, “circle”, “arc”, “Spline”, “Fillet”, “Pattern”. The arrow opens the list of variants; the button itself starts the last chosen one (after the program starts — the first in the list; for “arc” it is “Tangent”).

<!-- table is not sorted, rows are added at the end -->

| Tool | Key | How to draw |
|---|---|---|
| “point” | P | click; a click at the origin or at a vertex of the part puts a point coincident with it; a click on a point of the sketch adds nothing (“There is a point here already”) |
| “line” | L | click — click — …: a chain; a click on the start of the chain closes the contour, a double-click or Esc ends the chain; you can also press at the start, drag and release at the end — a single line |
| “Rectangle” → “By corners” | R | two clicks at opposite corners |
| “Rectangle” → “From center” | Shift+R | center, then a corner |
| “Inscribed N-gon (by vertex)” / “Circumscribed N-gon (by side midpoint)” | — | center, then a vertex (inscribed) or the middle of a side (circumscribed); number of sides (3…40) — the “Sides” field in the left panel under the tree, 6 by default |
| “Star” | — | center, then a ray tip; number of rays — the “Rays” field in the left panel under the tree (5 by default); the inner diameter is half the outer one |
| “Slot by two centers”, “Slot from the middle”, “Arc slot” (Primitives ▾) | — | a straight slot: the centers of both ends (or the middle and an end center), then the width — a click off the axis; an arc slot: the arc center, start, end, then the width; the width and the length are dimensions of the slot, a double click on the slot opens a window to change them; the slot moves and turns as a whole |
| “Circle” → “By center” | C | center, then a point on the circle |
| “By 3 points” | — | three points on the circle; a click on a point — the circle goes through it, on the midpoint of a line, an intersection or a center — a point appears on the circle, tied to them |
| “Ellipse” | — | center, the end of the first semi-axis (its length and tilt), then a click that sets the second semi-axis |
| “Ellipse arc” | — | the ellipse as with “Ellipse” (center, end of the first semi-axis, second semi-axis), then the start and the end of the arc: it runs counterclockwise; a click on a point — the arc end coincides with it |
| Spline (“Spline”: “By control points”, “Through points”, “By a formula”) | — | clicks at the points; a second click on the last point (or a double click, Enter) finishes; a click on the first point gives a closed spline |
| “Arc” → “Tangent” | T | from an end of a line, an arc, an ellipse arc, a spline or a projected edge; in a line chain — the next segment as an arc, then the chain goes on with lines; T after the first point of a line placed at an end of a curve — the arc from that point |
| “Arc” → “By 3 points” | A | start, end, point on the arc |
| “Arc” → “From center” | Shift+A | center, start, end |
| “Centerline” | ribbon button | construction line (axis for revolve) |
| “Construction geometry” | Q | with curves selected — toggles them between construction and normal (construction curves take part in constraints but not in profiles); with nothing selected — turns the **construction mode** on and off: while the button is pressed, everything you draw is created as construction geometry, and a click on an element (with no drawing tool) toggles it. If after a toggle a construction element lies exactly on another one (for example, a construction line under a normal one), the extra one is removed and its constraints and dimensions move to the remaining one — the drawing does not change; if that is not possible, both stay and the status bar shows a hint. Esc turns the mode off; it is off every time a sketch is opened |
| “Text” | ribbon button | a click sets the start of the first line; in the box — text, font, capital height, angle; the text may have several lines (Enter — a new line, Ctrl+Enter or OK — done); the “B”, “I”, “U” buttons (Bold, Italic, Underline; Ctrl+B, Ctrl+I, Ctrl+U) make the selected words bold, italic or underlined (the styles are built by the program from the regular font, the underline is a strip below the line); the “⌀°±” button next to them is a menu of symbols (⌀, R, □, ⌒, °, ±, × and others): the symbol is inserted at the cursor. “Alignment” places the lines about the point of the text: they start at it (Left, the default), have their middle at it (Center) or end at it (Right) — each line separately; the “Kerning” check box brings letter pairs closer by the kerning table of the font (for example “AV”, “Ty”; a font without such a table does not change; texts of earlier versions have it off); the “Styles from font files” check box takes bold and italic from the files of the same family (for example “…-Bold.ttf”, “…-Italic.ttf” in the font folder) instead of the ones the program builds — without such a file the style is built as without the check box; the “Exact letter curves” check box builds the letter outlines from the font’s own curves (splines) instead of arcs and segments close to them — for exact engraving and exchange with other CAD programs; texts of earlier versions have it off). The text field grows with the number of lines (up to half the window height, then it scrolls); drag its bottom right corner to resize it. Double-click a text to edit it; drag a text by the text itself. Letters can be extruded or cut like ordinary regions; stencil fonts come from the fonts folder: Sowjetschablone (Soviet stencil) by default, plus the GOST 2.304 stencil Construe Stencil GOST A and B (letters with closed loops are cut into strokes: “O” into two halves, the bowl of “B”, “P” is separated from the stem — the insides of letters do not fall out); GOST (OpenGost) and ISO (osifont) drafting fonts are in the list too. The default font is changed in the program settings |
| “Trim” | M | hover a piece of a curve — it is highlighted; click removes it up to the nearest intersections (a circle without intersections is removed whole). If constraints were lost in the process, a notification says so and offers to undo. Drag the cursor with the mouse button held across several curves — each crossed curve is trimmed as by a click where it was crossed, in one undo step |
| “Corner” (“Trim” menu) | — | click two curves (lines, arcs) — both are trimmed or extended to their intersection and joined into a corner; click the part of a curve you want to keep. Two selected curves are joined at once when you choose the command. Parallel lines give no corner |
| “Underlay image…” (the “Dimension ▾” menu, before “Sketch grid”) | — | a PNG or JPEG picture under the sketch to trace a contour: the “Underlay” window — “Choose image…”, “Show”, “Opacity”, “Width” and **“Scale by two points”**: click two points of the picture whose distance you know and enter it — the picture gets its real size (the first point stays in place; Esc — cancel). The picture is kept in the document (a large one makes the file larger, the program warns), shown only while the sketch is edited, does not go to drawings or export, nothing snaps to it. Every change is undone with Ctrl+Z |
| “Sketch grid” (the last item of the “Dimension ▾” menu) | — | the checked item turns the sketch grid on: new points go to its nodes when no other snap is near (to a point, a curve, an alignment); a node does not fix the point — its position is set by a dimension. The grid step is in the “Document settings” |
| “Extend” (“Trim” menu) | — | hover near the end of a line or an arc — its continuation up to the nearest line in the curve's direction (another sketch curve, a projection, a sketch axis, a body edge in the sketch plane) is shown dashed; a click extends it and the end stays attached to that line. Select several curves before choosing the command to extend them at once, each to its own line, in one undo step. A circle and an ellipse (no ends), a spline and a projection are not extended — the status line says why |
| “Split” (“Trim” menu) | — | a click on a line, an arc, an ellipse arc or a spline splits the curve there into two parts sharing a point; a circle and an ellipse are split by two clicks (the first marks the point). Constraints go to the part they belong to; a length dimension and equal lengths are removed (a notification offers to undo). “Split at intersections” splits the selected curves at every point where other curves cross them |
| “Project” | U | click a body edge or vertex — it appears in the sketch dash-dotted and follows the model (an ellipse edge, a circle tilted to the sketch and a spline edge project as an ellipse and a spline); right-click a projection → “Detach projection” — it becomes an ordinary curve (or point) at the same place, its dimensions and constraints stay, but it no longer follows the model |

While an element is being drawn, its preview lies in the sketch plane: seen at an angle, a circle looks like an ellipse. An element that is too small is not created — the hint “Element too small” appears. Snap symbols at the cursor (H, V, ∥, ⊥, =, ◠) are large and bold; when a radius or length is almost equal to an existing one (as close as for the other snaps), the sample element is outlined and the new element gets “Equal”.

**Snaps to edges outside the plane.** You can snap to vertices and edges of parts that lie above or below the sketch plane (lines, arcs, circles) at any view angle — to their projection onto the sketch plane: move the cursor to where the edge's projection lies in the sketch plane (in the “normal to” view — right onto the edge), and the target is highlighted; the click creates a construction projection by itself and attaches the point to it, and when the part changes, the point follows the edge. An edge perpendicular to the sketch plane is a point target. Where a part edge or a line of another sketch pierces the sketch plane there is a piercing point target: a click there puts the point exactly at the piercing point, and when the model changes it moves to the new piercing point. In the “Dimension” and “Constraint” tools the object a click will take (a part edge without a projection, a silhouette, an axis included) is highlighted before the click. Only the target under the cursor is highlighted; when several are in one place, the one nearest to the sketch plane wins.

**Snaps to bodies of revolution.** When the axis of a shaft, a tube or a hole lies in the sketch plane (or is parallel to it), you can snap to the side surface directly, without the “Project” button: to the generator lines of cylinders and cones (their outermost lines, outer and inner), and for torus fillets and other curved surfaces — to the profile point farthest from and nearest to the axis. A point lands on the generator, a dimension can start from it; when the part diameter changes, the sketch follows. The generator the snap caught is highlighted.

**Sketch fillet and chamfer** — the “Fillet” button: click the corner of two lines and type the radius (for a chamfer — “3” for equal sides, “3; 4” for two sides, “3; 45°” for a side and an angle). If the same outline already has fillets, the field suggests the radius of the nearest one. The sides of the corner do not move, they are only shortened. The corner stays as a “virtual sharp”: side dimensions are still measured from it, and the fillet is kept when they change. A corner where a line and a spline or two splines meet (the spline starts or ends at the corner) can be filleted too: the arc touches both sides, the spline is shortened up to the tangency point and keeps its shape; dimensions to the corner move the spline too, through its continuation. A chamfer at such a corner takes two lengths (“3; 4” or “3”): on a spline the length is measured along the curve itself; a chamfer by a side and an angle is made only at a corner of two lines.

**Mirror and offset.** “Mirror”: select entities, press the button and click the axis (a line, a projected line, a sketch axis, a straight body edge or a reference axis; the axis is highlighted before the click) — mirrored copies linked by symmetry appear. “Offset”: select entities (projections and construction lines too), press the button, click on the side to offset to, type the distance — an offset copy appears. With nothing selected: press “Offset” and click an element — a menu offers **“This curve only”** (offset only it) or **“Contour”** (the whole closed contour the element belongs to, also one made of projections or construction lines): for a contour you type the value at once — positive offsets outward, negative inward; the corners join by themselves, arcs change radius. A click on a **body edge** (the button works in an empty sketch too) projects the whole visible contour the edge belongs to and asks for the offset value at once. An offset contour has **one value** and one dimension label: change it and the whole contour moves; a value with a minus puts the whole contour on the other side. The offset contour does not over-define the sketch: tangent joints (a line with an arc, an arc with an arc) stay tangent without redundant constraints; documents of earlier versions get their offsets in this form when opened. Double-click the offset contour to edit it: Ctrl+click an element to add it to the contour or remove it, Enter applies, Esc leaves without changes. Offset lines are always regular (a profile for extrusion), even from construction lines and projections. Ellipses are mirrored and patterned the same way as circles. Splines can be offset too (Bezier curves and B-splines, open and closed): the offset spline repeats the source at the given distance and follows it when it is edited. A spline is offset together with lines, arcs and other splines: at a tangent joint the curves continue each other, and at a corner the offset spline is trimmed or extended to the neighboring offset curve and follows it when edited.

![Offset: the ribbon button](images/en/ref-offset-01.png)

![Offset: a click on a body edge](images/en/ref-offset-02.png)

![Offset: the value −3](images/en/ref-offset-03.png)

![Offset: the result](images/en/ref-offset-04.png)

**Primitives.** The N-gon and the star stay linked: double-click a side or a vertex to open the primitive box — the number of sides and the kind (inscribed or circumscribed) for an N-gon, the number of rays and two diameters for a star. Dimensions and constraints you put on sides and vertices are kept (those on sides that disappear are removed with them). “Unlink” in the box turns the primitive into ordinary lines with constraints.

**Ellipse.** Dimension an ellipse with the “Dimension” tool: click the ellipse, then click near the end of the semi-axis you want — the major (“a”) or minor (“b”) semi-axis; the dimension's context menu switches between the semi-axes and the rotation (“∠”). An ellipse can be tangent to a line, a circle, an arc or another ellipse (“Tangent”), pass through a point (“Coincident” of a point and the ellipse) and be concentric with a circle; two ellipses can be made equal (“Equal”). It is extruded like any closed profile. The “Trim” tool trims an ellipse like a circle: a click on the part between two intersections removes it and an **ellipse arc** remains; it is trimmed like an arc and trims other lines itself. An ellipse arc forms profiles together with lines and arcs (e.g. half an ellipse and a line through its center). An ellipse and an ellipse arc are split at their crossings with other lines, like a circle and an arc: e.g. an ellipse across a side of a rectangle gives three regions — the rectangle without half of the ellipse and the two halves of the ellipse. An ellipse that only touches another line at one point is left out of profiles (a warning appears).

**Spline.** “By control points” builds a smooth curve from control points (poles): the curve starts at the first point, ends at the last one and is pulled towards the ones in between (a dashed polygon joins them). Two to four points give a Bezier curve, more give a B-spline; a click on the first point closes the curve. “Through points” builds a curve passing through all the points; a click on the first point gives a closed smooth curve through all of them (without a joint). Drag the poles to change the shape; undo reverts it in one step. Right-click a spline — “Insert pole” (at the click; the shape does not change) and “Degree” (1–5: raising keeps the shape, lowering is approximate); right-click a pole — “Delete pole” (not available at the ends of an open spline). If the shape changes noticeably, the program says by how much; dimensions and constraints of the moved poles are removed. Put dimensions on the poles (distances, coordinates); “Dimension” on a pole and its spline sets the pole **weight** (the larger, the more the curve is pulled towards it). Where a spline meets a line, an arc or another spline (ends joined with “Coincident”), “Tangent” and “Equal curvature” make the joint smooth. Without a common end, “Tangent” with any curve — a line, a circle, an arc, an ellipse, another spline — puts a new contact point between the curves, and they touch there (anywhere on the spline, two splines too — without crossing); the contact point can be dimensioned. You can also select a curve, a spline and a point — the tangency is at that point. “Equal curvature” at a point adds the tangency there too. A point can be put on a spline (“Coincident” of the point and the spline). Closed profiles with splines are extruded, revolved and cut like any other; the “Trim” tool trims a spline and a spline trims other lines; a part with splines is saved to STEP.

**Curve by a formula.** “Spline → By a formula” opens the “Curve by a formula” window: “Parameter” (`t` by default), the “From” and “To” limits, the formulas of the “x” and “y” coordinates in the sketch frame (for example, the involute of a circle of radius `r`: `r*(cos(t) + t/(1 rad)*sin(t))`, `r*(sin(t) - t/(1 rad)*cos(t))` with `t` from `0` to `1.5 rad`) and “Tolerance” (empty — 0.001 mm). Variables and functions work in the formulas, as in a curve by formulas of the part; the window shows an error of the formula and stays open. The curve is fixed — the formula sets its shape, and it changes with the variables; lines and arcs snap to its ends, “Coincident” and dimensions from other geometry go onto the ends, so profiles with it close and are extruded. It cannot be trimmed, extended, split or patterned (the message hints: “make it an ordinary spline first”); a mirror skips it. Right-click the curve: “Change the formula…” and “Make an ordinary spline” — after it the curve is an ordinary spline with the same poles that can be edited and trimmed.

**Sketch pattern.** The “Pattern” button: select entities (lines, circles, arcs, ellipses, ellipse arcs, splines, points) and choose “Linear pattern” — a box appears with the number of copies, the spacing and the direction along two axes (the second axis is used when its count is above 1); “Circular pattern” — then click the center (a point or the origin) and set the number of copies and the angle (360° spreads them evenly). While the box is open the copies are shown dashed; OK creates them. The fields accept expressions with document variables (e.g. the count `n` and the spacing `p`): changing a variable rebuilds the pattern. The “By line” button in the linear pattern box, then a click on a sketch line: the axis directions are measured from that line, and the pattern turns with it. “Direction 2” has its own “By line” button: the second axis is then set by another sketch line — the copies form a grid along the two lines, and the second axis follows the turn of its line. The pattern stays linked: double-click any copy to open the box again, and editing the original entities (dimensions, dragging) moves all copies at once. “Unlink pattern/primitive” in the “Pattern” menu, below the separator — available only while a pattern copy or a primitive side is selected; its tooltip explains what it does — or “Unlink” in the edit box turns the pattern (and an N-gon or a star) into ordinary geometry: the copies stay in place, held to the originals by “translate” ⇉ or “rotate” ↻ relations that you can delete. Delete on a copy removes the whole pattern. Trimming, filleting or chamfering a pattern copy, a side of an N-gon or a star, or an offset contour unlinks its group by itself (in the same step — Ctrl+Z undoes it), and a notification says so; if a trim turns the original circle of a pattern into an arc, the copies become arcs too. The value field while drawing and when filleting always stays inside the view window, an invalid expression gets a red frame.

**Dimension while drawing.** After placing the first point, just type a number — a field appears at the cursor; Enter creates the element towards the cursor together with the dimension: a line of that length (the direction shown at the cursor, for example H, is kept), a circle or an N-gon of that diameter, a star of that outer diameter, a rectangle “width; height” (one number — a square); for an arc from center the number is the radius: then click the end of the arc.

**Transform ▾** — a group button of the sketch ribbon after «Mirror»: «Move», «Rotate», «Copy» and «Scale» of the selected entities (with nothing selected — click the entities and press Enter). «Move» and «Copy» — a click at the base point and at the target point (copying repeats from the same base, Esc — exit); «Rotate» — the centre, the start direction and a click at the wanted angle; «Scale» — the centre, a reference point and a click: the factor is the ratio of the distances from the centre. After the first point a value can be typed: «dx; dy» (for copying «dx; dy; n» with the number of copies), the angle or the factor, Enter. The relations with the rest of the sketch are kept; with Shift at the last click — removed.

### 4.3. Snaps and automatic constraints

While drawing, the cursor snaps; an icon next to it shows to what:

- ● to a point (ends, centers, origin) → coincident;
- ✕ to the intersection of two curves (ellipses and splines too) → a point on both;
- ◆ to the midpoint of a line or an arc → midpoint;
- ⌒ onto a curve or its extension → point on curve;
- H / V horizontal / vertical → constraint on the line;
- ⊥ / ∥ perpendicular / parallel to the previous line (or to a line you hovered for a moment);
- ◠ tangent continuation of an arc; the same at any joint with an arc: a line or an arc started or ended at the end of a line or an arc nearly along its tangent (within 20°) becomes tangent to it — a rounded rectangle drawn as “line, arc, line, arc…” gets all its tangencies even if the points are placed inexactly;
- alignment lines with other points and line midpoints (dashed) → the point goes onto the same horizontal or vertical with them.

Everything highlighted at the moment of the click becomes a constraint. These automatic constraints give way to yours: if a dimension or relation you place contradicts them, the extra automatic constraint is removed by itself (a notification offers “Make reference” if you only wanted to see the value).

**Body geometry in the sketch plane** is available right away: vertices and edges of bodies that lie in the sketch plane (for example, the bottom outline of a block standing on that plane) act as snap points and curves. When such a snap is used, the program adds a construction projection of that vertex or edge by itself — your element will follow the body when it changes. The center of a circular edge or of a projected circle works the same way: a point, a segment end or an arc center placed at that center stays there when the model changes (a circle drawn from such a center becomes concentric with the edge).

Hold **Ctrl** while clicking to place a point without snaps and automatic constraints.

**Midpoint of a line or an arc.** When the cursor snaps onto a sketch line or arc, an outline diamond appears at its
middle — the midpoint marker. Move the cursor to it and the point snaps to the midpoint (◆) just like to an end; the
click places the “midpoint” constraint.

**Snaps while dragging.** Drag a point, a curve end or a whole line and the same snaps work as while drawing: to points
and the origin, to midpoints, onto curves and their extensions, onto the same vertical or horizontal with points (the
sketch axes too — the point sticks to an axis while you drag it across). While you drag, the program only hints; the
constraint is placed when you release the mouse button while the point is stuck (one undo step together with the move).
Drag further and the point comes off — no constraint. With **Ctrl** held there are no snaps, Esc cancels the drag.

«Grid» and «Underlay image…» (the «Dimension ▾» menu) — section 4.2, the table of the tools.

### 4.4. Constraints

Select entities and press a key (or click an icon on the context bar) — or press a key and click entities (the tool stays active for the next ones). All constraints are also in the “constraints” list on the ribbon.

<!-- table is not sorted, rows are added at the end -->

| Constraint | Key | For |
|---|---|---|
| Coincident / on object | I | point + point; point + curve |
| Horizontal | H | line; two points; point + line (on one horizontal with its midpoint) |
| Vertical | V | line; two points; point + line (with the midpoint) |
| Parallel | Shift+L | two lines |
| Perpendicular | Shift+T | two lines |
| Tangent | N | line + circle/arc; two circles/arcs |
| Equal | E | two lines; two circles/arcs |
| Concentric | O | two circles/arcs |
| “Collinear” | — | two lines on one straight line |
| “Coradial” | — | two circles/arcs: common center and radius |
| Midpoint | Shift+M | point + line; point + arc |
| “Point at intersection” | — | point + two curves (the point lies on both) |
| “Path length (sum of lengths)” | — | two or more lines, arcs, ellipse arcs or open splines — a dimension of their total length (with the “Σ” prefix; the button icon is Σ) |
| Symmetric | Y | two points + axis line |
| Fix | X | point, circle, ellipse, arc, ellipse arc (whole — they become fully defined), line (both ends), spline (its poles) |

With several entities selected at once: several lines + H or V — each gets its own constraint; three or more lines (circles) + “Parallel”, “Equal”, “Concentric” — each with the first one selected; several points + “Coincident”, H or V — each with the first point; several points and one curve + “Coincident” — each point goes onto the curve. The context panel shows exactly the constraints that will be set so. A constraint that already exists is not added a second time. A constraint can also be placed to a body edge or vertex — the projection is created automatically.

Constraint icons are shown next to entities; the “Show constraints” item at the end of the “constraints” button menu on the “Sketch” tab (or Shift+C) hides and shows them. Coincident and point-on-curve are shown only while the cursor is over the point. A selected icon is deleted with Del.


**A constraint icon can be moved aside** if it covers the geometry: with the “Select” tool drag it with the mouse — the
icon stays where you dropped it and moves together with its entity; Esc while dragging puts it back. A double click on a
moved icon puts it back in its default place. For parallel, perpendicular, equal and collinear both icons of the pair
move together. The icon position is saved in the file and does not affect the sketch solution.
**Sketch axes.** The horizontal and vertical axes through the sketch origin are not drawn, but you can use them: click near an axis while placing a constraint (“Symmetric”, “Tangent”, “Coincident” etc.) or a dimension — the axis is picked and the constraint is attached to it. From then on the axis is shown in the sketch as a construction line. You do not need to draw a centerline to make geometry symmetric about an axis. A point placed near an axis while drawing is aligned with the origin automatically, i.e. it lies on the axis.

### 4.5. Dimensions

One tool, **D**, picks the right dimension itself: line — length; two points — distance; circle — diameter; arc — radius; ellipse — a semi-axis; spline — its length; two parallel lines — the distance between them; two non-parallel lines — angle (which one depends on the sector the cursor is in); point and line — distance to the line; a point, line or circle and the rim of another circle — the nearest distance to the circle (to its center — click the center point); the same with the rim of an ellipse or an ellipse arc; a point or line and a spline — the nearest distance to the spline. For a line or two points the cursor position chooses a horizontal, vertical or aligned dimension. A dimension can be placed to a projection, and also directly to a body edge or vertex — the projection is created automatically. A dimension only between projections and the origin (for example, between two parallel body edges) is a reference one: it shows the model's size and does not change the sketch.

How to place: click one or two objects (they are highlighted), then click the empty spot where the dimension should go: a line and a spot — the line length; a line, a second line and a spot — the distance between them (or the angle). If you hold the mouse still without clicking, the program shows in a pale color which dimension would be placed there by a click; moving the mouse hides it. Esc clears what you have picked (as if nothing had been clicked), a second Esc leaves the mode. The “Dimension” mode stays on, so you can place the next dimension right away. Placing a dimension does not move the geometry: the dimension first gets the current value.

A just placed dimension is selected at once and its bar appears next to it: for example, “Diameter from axis” can be switched on without leaving the tool. In the “Dimension” tool a click on the label of any dimension opens its bar, and the label can be dragged. After placing, the value field opens at once: type a number or an expression (`= L/2`), Enter; Esc keeps the measured value. Dimensions are always positive: typing a negative number moves the geometry to the other side. Double-click a dimension to change it (in any sketch mode; after you type the value, the tool stays the same). A dimension with an expression is shown with the “ƒ” prefix. In the Select mode a dimension can be dragged by its text or dimension line — only the label position changes. An angle dimension is always drawn as the angle written on it: its label moves only within the two sectors with this angle (on both sides of the vertex) and in the others stops at the edge of a valid sector; likewise the label stays by its angle when the lines get longer or move. A central angle and an arc length are drawn as an arc with arrows along the arc, their label does not leave its extent.

Dimension context menu: “Edit value”, “Radius”/“Diameter”, for an arc and an ellipse arc “Arc length” and “Central angle”, for an angle of two lines “Supplementary angle” (a 45° dimension becomes the 135° dimension of the same pair, the geometry does not change; an expression becomes “180 deg - (expression)”), for an ellipse “Major semi-axis”, “Minor semi-axis”, “Rotation”, for a distance to a circle “Far”/“Nearest” (a dimension between two circles or arcs, one inside the other, concentric ones included, is the wall thickness between them: the thinnest one, and “Far” gives the thickest; for concentric ones both equal the difference of the radii), for a dimension from a point or a line to an axis (centerline), and from a point on an axis (e.g. the origin or a point on a centerline) across the axis, the “Radius from axis”/“Diameter from axis” switch (for revolved bodies the value is entered and shown as Ø and drawn symmetrically on both sides of the axis; the geometry does not change; also Shift+D or “Ø” on the context bar; a model dimension on a drawing is Ø too). The axis may also be a reference axis of the part (“Axis1” etc.): in the “Dimension” tool click a point, then the axis in the view — the dimension goes to its projection into the sketch and switches to Ø as well. A dimension between a line and a centerline is measured from the axis, “Reference”/“Driving”, “Tolerance”, “Delete”. Deleting a dimension does not delete relations. In the “Dimension” tool you can, without leaving it, click an existing dimension (it is highlighted) and press Delete — the dimension is deleted. A click on any dimension, a pale weak one included, shows the dimension bar at the cursor; for a weak one it has “Edit value” and “Diameter / radius from axis” (the dimension then becomes ordinary).

If a new dimension would over-define the sketch, it becomes driven (shows the value but does not control it) — a notification says so and offers “Make driving”.

«Dimension main geometry» and «Dimension all, including splines» (the «Dimension ▾» menu) — section 4.6.

### 4.6. Sketch state

Curve color: **blue** — held only by weak dimensions (can be dragged), **black** — fully defined by your dimensions and relations, **red** — conflict. Construction geometry is dashed in the same color, projections are dash-dotted. Status bar indicator: “Defined: 0 + n weak”, “Fully defined”, “Redundant constraints”, “Constraint conflict”, “Not solved” (free construction geometry attached to nothing is held by weak dimensions too).

**Freedom of a point.** Hover over a sketch point (in “Select”) — a point that can still move shows blue arrows: the directions it can move in without breaking the relations and dimensions. A free point has two arrows (along the axes), the end of a horizontal line has one (along the line), a fully defined point has none. Weak dimensions are not taken into account here: they do not prevent dragging. Right-click a point — “Wiggle”: the point and the lines tied to it swing smoothly along each possible arrow and come back; the sketch does not change and there is no undo step. To stop earlier — Esc or a click in the view. For a defined point the item is unavailable.

**Weak dimensions.** A sketch is always fully defined: the dimensions you did not place are "guessed" by the program from how you drew, and shown pale. Where possible these are widths and heights (side lengths; a slanted line gets its length and the angle to the neighboring side, a lone one — horizontal and vertical distances between its ends; but when a lone line has a round length and a round angle to the nearest axis, for example 100 at 30°, and the distances are not round — the length and the angle to the axis), and the position of each contour is set by one of its reference points. Only the first figure of an empty sketch is measured from the origin; the following figures are measured from the nearest points of those already drawn, and if the sketch has projections of body vertices — from the nearest of them. The first figure in a sketch on a part that already has a body is measured from the nearest body vertex in the sketch plane (on a face — from a vertex of the face); the projection of that vertex appears in the sketch only when you make such a dimension ordinary. Construction geometry not linked to the main geometry (for example, a construction circle) also gets pale dimensions and is held by them; “Dimension all” leaves them alone — you can make them ordinary one by one. If the model under the sketch changes (for example, the length of a boss), whatever is attached to its edges and vertices follows them, and the rest stays in place. A figure already tied to the origin (for example, a rectangle from the center at the origin) is measured by its own size — width and height, not from the origin to the corners; the sides of a construction rectangle also get a width and a height. You can choose the reference point yourself: right-click a point — “Make anchor”; the choice is saved in the file. The same menu has “Dimensions as a chain”: the points of that contour are then measured each from the previous one (a chain starting at this point) instead of from the reference point; choosing the item again returns to dimensions from the reference point. A pale dimension behaves like an ordinary one: drag its label (the dimension becomes ordinary at the new place), or double-click it to open the value field — type the exact value, Enter — the dimension becomes ordinary. A right-click on a pale dimension opens the same menu as for an ordinary one; the chosen item first makes the dimension ordinary with its current value, one Ctrl+Z makes it pale again. A pale dimension cannot be deleted — Delete shows a hint: it disappears by itself once the sketch is defined by your own dimensions. A click on a pale relation (glyph) makes it ordinary at once. Standalone points are drawn as large circles with a white outline, line ends as small squares, so you can see where you placed a point. If you place a dimension or relation that contradicts a weak dimension, the weak one simply disappears — there is no conflict. When you change your own dimension, the rest is held by weak dimensions: e.g. changing a rectangle's width moves one of its sides, not both, while changing a corner coordinate moves the whole rectangle.

**Dimension the main geometry / Dimension everything** — the “Dimension main geometry” and “Dimension all, including splines” items of the “Dimension” button menu on the “Sketch” tab (available when the sketch has weak dimensions): the weak dimensions and relations become ordinary (the first item leaves the spline point dimensions weak, the second dimensions them too), without moving what you drew; undone by one Ctrl+Z. Dimensions go to the main geometry and to the construction geometry it relies on (an axis gets no length; free construction geometry keeps its weak dimensions); the labels are laid out so that they do not overlap each other or the geometry. A notification says how many dimensions became ordinary.

Geometry held only by weak dimensions can be dragged with the mouse — weak dimensions change with it, the solver keeps your constraints.

On a **conflict** a conflict panel opens in a corner of the view: the list of conflicting constraints, a suggestion what to delete (marked “suggested”), a bin icon on each row, buttons “Delete suggested” and “Undo last action”. The panel collapses with its arrow; a click on the indicator in the status bar opens it again (for redundant constraints — only this way). The model does not break.

The items of the context menu of sketch curves — «Change the formula…», «Make an ordinary spline», «Detach projection», «Insert pole», «Delete pole», «Degree» — section 4.2.

### 4.7. Selecting and deleting in a sketch

Click — select, Ctrl+click (or Shift+click) — add. Box selection from an empty spot: left to right — only entities fully inside, right to left — entities touched; with Ctrl or Shift at the release the box adds to the selection. Ctrl+A — select all (as the box does: curves, standalone points, projections and texts, without the ends and centers of curves). Del — delete the selection (an end point cannot be deleted separately from its curve).

Esc works step by step: close the input field or the pattern box → cancel dragging → close a menu → clear what is picked in “Dimension” → leave the tool → clear the selection.

«Select» on the sketch ribbon is the selection tool (Esc from any tool returns to it); its arrow menu and the «Edit» menu have «Select all» (Ctrl+A): all entities of the open sketch.

### 4.8. 3D sketch

A 3D sketch holds lines, arcs and splines right in the space of the part, without a plane: the path of a tube or a
wire, the axes of a space frame, an axis of a revolve or a pattern. The **“3D sketch”** button on the “Part” tab opens
the sketch panel, and clicks in the 3D view place points.

- **Tool**: “Line” — a chain of lines, every click continues it from the last point; “Arc” — three clicks: the start,
  the end and a point on the arc (the arc is less than a half circle); “Spline” — pole points, a double click or Enter
  ends the spline; “Point” — single points. Esc, Enter or a double click end the chain.
- **Snapping**: a sketch point under the cursor — the new line starts from it; a body vertex — the point is tied to it
  and follows it when the model changes; the origin — the point is fixed there. From the last point the cursor snaps to
  the lines along the X, Y, Z axes of the part (the line shows in the axis color), and the line gets the “Along axis”
  relation. Without a snap the point goes into the plane parallel to the screen through the last point.
- **The list** of the panel — the points, lines, relations and dimensions of the sketch. Select rows (Ctrl — several)
  and press a button: “Coincident” (two points), “Along X / Y / Z” (a line), “Parallel”, “Perpendicular” (two lines),
  “Tangent” (two curves with a common end), “On curve” (a point and a curve), “Fix” (a point), “Dimension” — the length
  of a line, the distance between two points, the radius of an arc or the angle between two lines with the current
  value; the value of the selected dimension is changed in the “Value” field (expressions and variables work). “Delete”
  removes the selection with everything that depends on it.
- **The state** under the list: “Fully defined”, “Not defined: N degrees of freedom”, “Redundant constraints”,
  “Conflicting constraints”. The drawing follows the dimensions at once.

A finished 3D sketch is picked in the tree or in the view as a sweep path and guide, the curve of a pattern along a
curve, the axis of a revolve and of a circular pattern (a line), its points — for a reference plane by three points, an
axis by two points and a projection into a plain sketch; its lines and arcs are the axes of frame members. A 3D sketch
cannot be the profile of an extrusion or a revolve: a profile needs a plane.

## 5. Features

![A part](images/en/part.png)

Commands are on the “Part” tab or on keys. **Two “Part” ribbons.** An ordinary part has no sheet metal tools on the tab, a sheet metal part has no revolve, sweep, loft or shell (section 5b): the ribbon changes by itself when another part becomes active and when a part is converted. Rarer tools are in the menus of group buttons (the ▾ arrow on the right of a button; the main part of the button runs the last chosen variant): “Loft” — “Loft” and “Draft”, “Thread” — “Thread” and “Hole”, “Roughness” — “Roughness” and “Roughness of other surfaces”. Part properties — the “Properties” item of the part's context menu in the tree. If a sketch (or edges for a fillet) is selected before the command, it goes straight into the right field; a sketch that has just been drawn and is not used yet is filled in by itself. The model shows a preview while you change parameters: added material in a semi-transparent color, removed material in the cut color. ✓, Enter or Ctrl+Enter — create, ✗ or Esc — cancel. If the preview shows an error, the feature can still be created — it is marked with an error in the tree, and you can finish it later.

**You do not have to draw the sketch first.** If a command waits for a sketch (extrude, revolve, sweep, loft, hole) and you click a plane (in the view or in the tree) or a planar face of a body, a new sketch opens on it right away. Draw it and exit the sketch: the command panel comes back with the values you already entered, and the new sketch is in its field. With a loft you can build the sections one after another this way.

**Selected first, then pressed.** If you select a plane (in the tree or in the view) or a planar face and press “Extrude”, “Revolve”, “Sweep”, “Loft” or “Hole”, the program creates a sketch on it at once; after you leave the sketch, the command panel opens with this sketch. A sketch selected in the tree and the “Sketch” button — the sketch opens for editing.

**Feature panel: the main fields on view, the rest in sections.** Under the panel header with ✓ and ✗ are the main
fields of the command; the extra settings are grouped by meaning in collapsible sections: click the header
«▸ Thin wall» to open the section, click it again to collapse it. Every time the panel opens, the sections are
collapsed. Next to the header of a collapsed section you see what is inside: “set” — the section holds a value other
than the default, a red “!” — a field of the section has an error (an error that appears while editing or in the
preview opens its section itself). The sections of a chosen object — a frame node and a member end, the constraints of
the chosen 3D sketch elements, the reading of the mate pair, a weld spot on a face — appear once the object is chosen.
Fields are never squeezed: when the open sections do not fit, the panel gets a scroll bar. The sheet settings (reliefs,
trims, perforation) are in the “Reliefs and trims” section of the “Sheet metal part” and “Flange” panels (“Trims and
perforation” of “Bend on a line”).

**Extrude “Through all”** switches the operation to “Cut” at once (when there is already a body). If you then reverse the direction, the operation follows the material on the new side: no material — “Add”, the whole profile over material — “Cut”. As soon as you press “Add” or “Cut” yourself, the program no longer changes the operation. A cut from a sketch on a body face points into the material from the start. A cut is named “Cut1”, “Cut2”… in the tree; if you change the operation by editing, the name “Extrude N” ↔ “Cut N” changes by itself as long as you have not renamed it.

| Feature | Key | Parameters |
|---|---|---|
| “Extrude” | Shift+E | profiles (whole sketch or single regions — click a region in the view); end: “Blind”, “Symmetric”, “Through all”, “Through all both sides” (Through all, both directions — only with “Cut”: a through cut on both sides of the sketch plane), “Up to next”, “Up to” (to a chosen object: a planar face or a plane — up to its plane; a cylindrical, conical, spherical or torus face — up to its surface, even if other faces of the body are in the way: the new body stops at that surface and merges with the part; a vertex or an edge parallel to the sketch — up to the plane through them parallel to the sketch; a circle or a planar curve — up to its plane; two edges or an edge and a vertex — up to the plane through them; a surface by formulas or a table — up to the surface itself (click the surface in the tree); “Offset” — stop short of the object by this amount (for a cylindrical, conical, spherical or torus face — at the surface this far from it; a negative one — past the object); pick the objects in the view or in the tree, ✕ removes one); depth (you can drag the arrow manipulator in the view, Shift — no rounding; the value is shown at the cursor, Esc while dragging returns the depth; if the field held an expression, the arrow puts a number in its place and a notification offers “Restore the expression”); reverse direction; operation: “Add” or “Cut” (inside the contour; the “Cut outside the contour” check box cuts outside); the **“Thin wall”** check box — instead of the sketch regions a wall of the given “Wall thickness” is extruded along its curves: from an open chain of lines and arcs (an angle, a channel, a blade) or from a closed contour (a tube, a frame); “Wall side” — “Both sides”, “One side” (for a closed contour — inside), “Other side” (outside); outer corners of a polyline are extended to a sharp corner, those of arcs are rounded; “Start offset” — the extrusion starts not in the sketch plane but at the given distance from it along the direction; the **“Start from a plane or face”** check box — the start moves to the chosen plane or planar face parallel to the sketch (click it in the view, or a plane in the tree; another click — choose another); the **“Second direction”** check box — with a one-sided end the body is also extruded to the other side of the start: “Second end” — “Blind” (“Depth to the other side”), “Through all”, “Up to next” or “Up to” (click the object); the **“Draft”** check box — the side faces are tilted by the “Angle”: the section shrinks from the start to the end (⇅ “Draft outward” — grows), for both directions; holes of the region widen; an angle so large that the prism vanishes is an error. A closed contour in a plane inside the part, cut to a depth that does not reach the surface, makes an inner cavity |
| “Revolve” | Shift+W | profiles; axis — click any line of the profile sketch in the view (a centerline or an ordinary line) or an origin/reference axis, a straight edge of a body, or a cylindrical, conical or toroidal face (the axis of the face becomes the axis) (if the sketch has exactly one centerline, it is picked automatically); angle: “Full turn”, “By angle”, “Symmetric”; ⇅ next to the angle — “Reverse direction” (the body turns to the other side of the sketch plane); with “By angle” — the “Second direction” check box and the angle to the other side: the body takes both angles on both sides of the sketch plane (the sum is at most 360°). **The angle arrow** — at the end of the body (not with “Full turn”): drag it along the turn and the angle changes (in steps of degrees; Shift — no steps; Esc — back; at least 0.1° and at most 360°); operation |
| “Fillet” | Shift+F | body edges or faces — a face takes all its edges (hole outlines too; both rims of a cylindrical wall), a click on an edge of a chosen face excludes it (“without: …”), another click brings it back; radius; the **“Variable radius”** check box — the radius changes along the edge: “Start radius”, “Middle radius” (may be left empty) and “End radius”; “Transition” — “Smooth” or “Linear”; one law for all chosen edges, along a whole chain of tangent edges; a radius of 0 is allowed only at the start or the end — there the fillet runs out smoothly to a point on the edge. **A radius that does not fit:** if the default radius (1 mm) is too large for the chosen edges (a thin plate, a narrow slot), at the first pick of edges the panel puts the largest possible radius in the field (down to 0.1 mm) and says under the field what it was; a value you type is never changed. The **“Reduce the radius in a narrow place”** check box (on) — where the ball of your radius does not fit, the radius there goes down smoothly to the largest that fits (where none fits, the fillet runs out smoothly) and the feature shows a warning with the edge and the least radius; off — an error with the edge and the largest allowed radius. If the kernel cannot do all the edges at once, they are filleted one by one, and a failing edge by a rolling ball on its faces (a chamfer — by the two faces of the edge); a corner where three such filleted edges meet is closed by a sphere. **The arrow on the edge** — at the first chosen edge: drag it and the radius changes (in steps; Shift — no steps; Esc — back); there is no arrow with “Variable radius”. **The “Between faces” type** — instead of edges, two face sets, “Side 1” and “Side 2” (click the field, then the faces; the first face moves the choice to the next field): a fillet of the given radius touches both sets, and whatever lies between them — edges, a chamfer, small faces — is cut away (in an inner corner — filled); sets that do not touch must be planar. **“Full round”** — also “Middle faces”: the middle face is replaced entirely by a round tangent to both sides and to it (the radius is half the distance between the sides, you do not enter it); with curved or non-parallel sides the radius changes across the width between them. If the radius does not reach the faces or the faces belong to different bodies, the feature reports an error and highlights the faces |
| “Chamfer” | Shift+C | body edges or faces (as for the fillet); “Type”: “Distance”, “Distance and angle” (45° by default) or “Two distances”; ⇅ — measure the distance on the other face of the edge; the arrow on the first edge changes “Distance”, as for the fillet |
| “Rib” | — | the “Rib” button (after “Shell”): a sketch with an **open** profile — a line, a polyline or arcs from wall to wall (each separate chain is its own rib); “Thickness”; “Side” — “Both sides”, “One side”, “Other side”; “Direction” — “In the sketch plane” (the rib lies in the sketch plane and fills the space between the profile and the walls — the gusset of an angle bracket) or “Normal to the sketch” (the profile is the top view of the rib, the rib runs from the sketch plane to the body — partitions in a box); ⇅ — material on the other side of the profile; “Draft” — the casting draft angle of the side faces: the rib narrows from its base to its free edge (the given thickness is at the base; empty or 0 — no draft; if at this angle the rib thins to nothing before its edge — the error “The draft is too large”). The profile need not reach the walls: the program extends it along its tangents to the body. A rib is built in a thin-walled part after “Shell” too — between the walls and the floor, curved ones included (a tube, a bowl). If on the chosen side the extension of the profile meets no walls, the feature shows the error “The rib does not close on the body” — flip the side or change the profile. A closed contour does not suit a rib — for a wall from a contour use the “Thin wall” of the extrusion. Sheet metal parts have no rib |
| Sweep along a helical path | — | the “Sweep” button, “Path type” — “Helix”: a profile (a circle or another contour) and an axis in its plane — any line of the profile sketch (click it in the view) or an origin axis; “Pitch”; “Number of turns” or “Height”; “Right-hand”/“Left-hand”; “Start angle”; operation — springs and turns of a non-standard thread; the “Spring: conventional drawing view” checkbox — on a drawing, a spring of more than four turns shows two turns at each end and center lines through the turn sections (GOST 2.401). There is no separate “Coil” command: a coil from a file saved earlier opens as such a sweep with its old name and the same body |

![The extrude end](images/en/ref-upto-01.png)

![“Up to”: a face in the view](images/en/ref-upto-02.png)

![“Up to”: the chosen object and OK](images/en/ref-upto-03.png)

Nested sketch loops become holes: a rectangle with a circle inside extrudes into a plate with a hole. If sketch curves cross each other, they are split at the crossings and give all closed regions: e.g. two crossing circles give three regions (a lens and two crescents), any of which can be extruded alone by clicking it. The exception is a circle touching another curve at a single point: then no regions are built (move the curves apart or trim them, M). Projected edges that cross your curves are left out of profiles (a message warns about it). If “Add” did not change the body, the feature gets a warning.

Editing a feature: double-click it in the tree or “Edit” in the context menu. A feature with an error can be edited too: every selected item in the panel fields (edges, faces, pattern features, axes, path…) has a ✕ cross that removes that item; in a single-item field it clears the field; hovering an item row highlights it in the 3D view, and clicking the row keeps the view direction but pans and zooms so that the item takes about a third of the window; for example, in a pattern whose source feature is suppressed, remove it with the cross and click another one in the tree. Selection fields work the same in every panel, including the section, annotation, mate, weld and instance pattern panels: the field header shows a prompt while the field is empty, the caption of the object (“Face 3”, “Front”, “Part1 <1>: planar face”) when one is picked and the count (“Edges: 2”) when several are; where a panel has several fields and a click goes into one of them, the active field is highlighted blue, clicking a header makes that field active, and an empty required field is written in red.

![The list of selected edges](images/en/ref-selection-01.png)

Hovering over a tree row highlights in the view what this feature built (its faces and edges); hovering over a sketch row shows the sketch. A plane, an axis, the origin and a sketch under the mouse in the tree are seen through the bodies too — in a part, an assembly (including the “Construction” group of an instance while mating), a sketch and while picking the references of any panel. Selected body edges are drawn green and thick.

**Reference planes and axes** — the “plane” and “axis” buttons on the “Part” tab; the construction kind can also be changed in the “Type” row of the panel:
- plane: “Offset” (from a plane or planar face by a distance; “Flip” — to the other side; you can set the distance by dragging the arrow in the view, as the extrusion depth: past the reference plane “Flip” turns on, Esc while dragging returns the distance); “Offset up to object” (parallel to the chosen plane through a vertex, edge or face; the panel has two fields — “Reference” (the plane) and “Object”: a planar face goes into the active field (a click on a field header makes it active), and if you click the face first and the plane next, the face moves into “Object” by itself; if a plane or a planar face and a point (a vertex, a sketch point) are selected before “Offset”, the panel opens in this mode at once; or tangent to a cylindrical, conical or spherical face; the “Far tangent” check box picks the far one of the two tangents); “Offset by distance from object”; “At angle” (through an axis, a straight or circular edge, the axis of a face of revolution or a sketch line, at an angle to a plane); “Through three points”; “Midplane” (between two parallel planes or faces; for two intersecting ones — the bisector halving the angle between them, the “Second bisector” check box takes the other of the two); “Normal to curve” (click a body edge, a curve of a visible sketch — a line, an arc, a circle, an ellipse, a spline — or a curve by formulas; the “Position” field is the fraction of the length from the start of the curve: 0 — the start, 0.5 — the middle, 1 — the end; the plane goes through that point across the curve, “Flip” — the other way; handy for drawing the section of a sweep);
- axis: “Through two points”, “Along edge” (a straight edge; a circular edge — the axis of its circle), “Face axis” (any surface of revolution: cylinder, cone, torus, a revolved spline; a sphere has no axis — the panel says so), “Intersection of planes”;
- **coordinate system** — the last item of the “axis” button: “By offset” — from another coordinate system (click its arrow or origin; without a choice — from the part origin) by “Offset along X/Y/Z” with “Rotation about X”, then the new Y, then the new Z (numbers or formulas with variables); “By references” — the origin (a vertex, the origin or the origin of another system), the X direction (an axis or a straight edge) and the Y direction or the XY plane; the check boxes reverse the axes. A system is shown by three coloured arrows X, Y, Z with its name (“CS1”); in the tree under it — its planes XY, YZ, ZX, axes X, Y, Z and origin. Select a plane of the system in the tree and press “Sketch” — the sketch lies on it; an axis of the system can be a revolve axis, a pattern axis and the axis of an “At angle” plane; its origin — a point of reference geometry. When the system is edited, the sketches and bodies on it follow;
- **point** — the “Point” item of the “axis” button (after “Coordinate system”): “Type” — “At a point” (a vertex, the origin, the origin of a coordinate system or another point), “Center” (a circular edge, a sphere, a torus or a circle, an arc, an ellipse of a visible sketch), “On a curve” (an edge or a sketch curve: “Fraction of length” — 0.5 by default, the middle; the “By distance” check box — a distance along the curve from its start; “From the end” — measured from the other end), “Line and plane intersection” (an axis or a straight edge and a plane or a planar face; if the line is parallel to the plane, no point is built and the feature shows an error), “Projection onto a face” (a point and a face — the point of the face nearest to it) and “By coordinates” (X, Y, Z, optionally in a chosen coordinate system). The point is shown in the 3D view as a cross with its name; it can be picked wherever a point is needed: an axis “Through two points”, a plane “Through three points”, the origin of a coordinate system, a mate support in an assembly. The point follows what it is built on.
- **curve and surface by formulas** — the “Curve by formulas” and “Surface by formulas” items of the “axis” button: “By formulas” — formulas of the X, Y, Z coordinates of a parameter (a curve has `t`, it can be changed to `s`, `u`, `v`, `w`; a surface has `u` and `v`) and the “From” and “To” limits (for example, `0` and `720 deg` — two turns of the helix `r*cos(t)`, `r*sin(t)`, `5*t/(360 deg)`); variables and all the functions work in the formulas, the parameter inside a formula wins over a variable of the same name; Z of a curve may be left empty — the curve is planar then; “Tolerance” is the accuracy of the approximation (0.001 mm by default). A number without a unit next to an angle or a length is in the document units; if both limits have no unit and look like radians (`6.2832`), the panel warns. “By table” — “Load from file…” (CSV or TXT: separators `,` `;` tab or spaces, a header line is allowed; 2 columns — X and Y, 3 — X, Y, Z, 4 — the parameter and X, Y, Z; for a surface the grid rows are separated by an empty line) with the “File units”; the points are copied into the document, “Update from file” reads the same file again; the points of a curve can be edited right in the table of the panel (“Add point”, “Remove point”) and the “Method” chosen: “Through points” or “Smooth with tolerance”. A file error is shown with its line and column. “Coordinate system” — click the coordinate system the formulas and points are given in (no choice — the part origin). A curve is shown in the 3D view as a line with its name, a surface — translucent; they do not change bodies. A curve with coinciding ends is closed. A planar curve can be made a profile: right-click the curve in the tree — “Sketch from the curve” — a new sketch on the plane of the curve with the curve in it; the sketch follows the curve when its formulas and variables change, a closed curve is extruded and revolved as a profile (for a curve that is not planar the item is unavailable, its tooltip says why). A closed surface (a torus, a sphere) can be made a body: right-click the surface in the tree — “Body from surface” (for an open one the item is unavailable — thickening and trimming of surfaces come later); an extrusion can go **up to a surface**: “End” — “Up to”, then click the surface in the tree — the body ends on it (the surface must cover the whole section, otherwise the extrusion reports that the surface is not reached);
- **“By selection”** (the first item of both buttons): just click what to build from — a vertex and a face, three vertices, two parallel faces, two points, two planes… The program shows the result in grey; “Yes” — and the “Type” row shows the kind built with its fields (for example, “Offset up to object”), then OK as usual.

**A plane through the selection.** If only a planar face is selected before “Offset”, the plane goes through it (distance 0); select a plane — an offset plane at a distance; three points, a line and a point, two lines or an axis — the panel opens right away with the plane through the selection.

References are picked by clicking in the view or in the tree (planes, axes, origin); clicking a reference again removes it. Reference geometry follows the model when you edit it. You can start a sketch on a reference plane: select it and press “Sketch”. A reference axis can be used as a revolve axis and as a pattern direction. If a cut later splits a selected planar face (a slot across a plate), the face still works as a plane — for a sketch, a mirror, an offset plane and the “Up to” end — as long as its parts lie in one plane; likewise a cylinder split into parts still gives the axis of a pattern or a reference axis. The feature then shows the warning “The selected element split into parts”.

**New part ▾** above the ribbon — a new part of the document; its arrow menu has «Regular part» and «Sheet metal part» (section 5b). «Shell» and the «Circular» pattern are buttons of the «Part» ribbon («Shell» after «Chamfer», «Circular» — in the «Pattern ▾» menu); «Free form» and «Reassign support» — section 5d. The context menu of a sketch in the tree has «Extrude» and «Revolve» with this sketch (section 6).

### 5.1. Selection: click what is there — the program builds what is needed

Commands do not need a "proper" selection in advance. Click what you see — the program works out what it gives for the command field and shows the result in gray (like a suggested dimension). If there is only one reading and nothing is built, it is accepted at once; if something is built or there are several variants, a hint with the **“Yes”**, **“Other”** and **“Reset”** buttons appears at the click, and nothing changes in the model until “Yes”.

- **Sketch on a plane.** A click on a plane or a planar face — the sketch at once. To build a plane, start with a point: “Sketch” → click a vertex → click a face, or a plane in the tree — a gray plane appears, parallel to the face and through the vertex; “Yes” opens a sketch on it. Three vertices, an edge and a vertex, two edges of one face, a plane and an edge, a plane and a cylinder (a tangent — “Other” switches the near and far one), a plane and a circular edge work the same way. A set can also be started by Ctrl+click on a plane, or select the elements beforehand (a vertex and a face, two faces…) and press “Sketch”. The “Profiles” field of a new feature works the same way while it has no sketch: a click on a vertex, an edge or a cylinder starts a set, “Yes” — a sketch on the built plane, and after leaving the sketch the panel comes back with it. The built plane is shown in the tree as a row before the sketch and can be edited; delete the sketch or undo it (Ctrl+Z) — the plane goes too; suppress the sketch — the plane is suppressed too, unsuppress — it returns (unless something else rests on the plane). Moving such a plane in the tree moves its sketch too.
- **Pattern direction** — anything that gives a direction: an edge, an axis (base or reference), a line or centerline of a visible sketch, a plane or a planar face (the direction is its normal), a face of a body of revolution — cylinder, cone, torus, revolved spline (its axis), a circular edge (the axis of its circle), a revolve in the tree (its axis; click the “Direction” field first), two points (from the first to the second, after “Yes”). The arrow in the view shows where the copies go; “Flip” turns it. The axis of a circular pattern works the same way (instead of a normal — the intersection of two planes).
- **Mirror plane** — a plane or a face at once; two parallel faces — the mid-plane, after “Yes”.
- **Keys** with the cursor in the view: Enter — “Yes”, Tab / Shift+Tab — another variant, Esc — reset the set (a second Esc cancels the command).

Example: “Pattern” → “Linear” → click the cut in the tree → click a side face of the part — the copies go along the normal of the face.

**Skipping copies.** In the “Skip” row of the pattern panel list the numbers of the copies separated by commas: linear — `2` (the second copy along the direction; the source is `0`), with two directions — `1_2` (the number along the first and along the second direction), circular — `3`. A number that no longer exists (the count went down) does no harm.

You do not have to type the number: click a copy in the preview — its number is added to “Skip”; to bring it back,
remove the number from “Skip”.

**Other pattern kinds.** The “Type” row of the pattern panel switches the kind:
- **Along a curve** — pick an edge or a sketch curve; the copies follow it from the source: evenly up to the end of the
  curve (a closed one — over its whole length) or with a set spacing (the check box at “Spacing”); “Reverse” changes the
  direction, “Turn along the tangent” turns the copies with the curve. Copies that run off the curve are not built — a
  warning says so.
- **By points** — click a sketch in the tree: a copy is placed at every point of the sketch (except construction ones).
- **By a table** — pick a plane and fill the rows X, Y (Z and the angle are optional) or paste them with “Paste CSV”
  from a table copied to the clipboard (columns separated by tabs, semicolons or commas).
- **Fill** — pick a sketch region or a planar face, the grid (square, staggered, circular), the spacing and the margin
  from the edge: copies are placed at every grid node inside the area (the grid starts at the source feature).

If some copies of a cut do not touch the part, the pattern is built and a warning lists their numbers.

**Whole body.** The “Whole body” check box of the pattern and mirror panels repeats everything built before the command — with fillets, chamfers and imported geometry. A fillet or a chamfer can also be picked in the tree as a source of its own (with its boss or without): it is repeated on the copies of its edges; a copy where there is no such edge is skipped with a warning. The mirror’s “Only the mirrored body” check box replaces the part with its mirror image — that is how a left-hand part is made from a right-hand one. In a pattern “By points” reference points can be the places of the copies too: click their crosses in the view or their rows in the tree. A reference point can be projected into a sketch with the “Project” tool (a click on its cross), or a dimension can be placed from it as from a body vertex. This is how a symmetric part is made by mirroring its half: a mirror about a plane through the part or along its face joins the halves into one body.

## 5a. Part properties

The “Properties” item in the part's context menu in the tree opens the property panel; the ✓ button closes it. Every change applies at once and is undone with Ctrl+Z.

- **Name** — the part name in the tree.
- **Designation** — free text; the hint shows the GOST 2.201 format (`ABVG.123456.001`) but does not check it. The default export file name is “<designation> <name>”.
- **Material** — from the library (steels St3, 20, 45, 40Kh, 12Kh18N10T; cast iron SCh20; aluminium alloys AMg6, D16T, AD31; brass L63, bronze, copper; plastics PLA, PETG, ABS, PA12; pine, granite, glass; the material also sets the hatching of sections on drawings; the tooltip of a list item shows the standard of the material and the analogue grades of other systems of standards — ISO, DIN, ASTM, JIS, BS — where they are known) or “Custom”: name, density, Young's modulus, Poisson's ratio, yield and tensile strength, the “Hatching” of its sections on drawings (metal, non-metal, wood, stone, glass, liquid) and the “Assign” button. A custom material is stored in the file. A material that the library does not have (a custom one or one from a file of another version of the program) is shown in the list as a separate item under its own name — the file keeps a copy of its properties, and the mass is computed from it.
- **Part color** — color swatches, a `#RRGGBB` field (the “…” button next to it opens a color dialog with a palette and a spectrum) or “By material”. **Face color** — click a face in the view while the panel is open and choose a color; “Reset” brings back the part color. A face keeps its color after the part is edited.
- **Appearance** — how the part looks in the “Textured” style, on the drawing views with “Render with textures” and in glTF, 3MF and OBJ output; it does not affect the mass. The “Appearance” list: “— none —” (remove the appearance), ready appearances (steel, aluminium, brass, copper, cast iron, zinc plating, paint, plastic, rubber, oak, pine, glass) with a ball preview, “In this document” — the appearances already used in the document with the number of places, and “Custom…”. Click a face in the view — the appearance goes to that face. The “Appearance from” line tells what sets the appearance now: the face, the body, the part, the material or the default. “Replace everywhere…” changes the chosen appearance to another one in every place of the document as one undo step. “Custom…” sets the color, a color texture, normal, roughness or gloss maps (“Load…” — PNG, JPEG or BMP; the picture is stored inside the part file, so the file opens with the same appearance on any computer), metallic, roughness, opacity, bump strength and the mapping — “Box”, “Plane” or “Cylinder” with a scale, a rotation and an offset. The pattern is bound to the part when assigned and does not jump when the part's dimensions change.
- **Mass properties**: volume, surface area, mass (when a material is set), center of mass, principal moments of inertia; recomputed after every edit.
- **Transparent in assemblies** — a check box (section 6a).
- **General tolerances** — two lists: the class of general dimension tolerances by GOST 30893.1 (f — fine, m — medium, c — coarse, v — very coarse) and the class of general geometric tolerances by GOST 30893.2 (H, K, L); “—” — no class. Below the lists — the note for the technical requirements, for example “General tolerances by GOST 30893.2 — mK” (the note is written in Russian). On the part drawing the command “Place all additional information” puts this note above the title block, at the right frame line (above the parts list, if the sheet has one); the note follows the part property and can be dragged or deleted like an annotation.

## 5b. Sheet metal part

A sheet metal part is a part of constant thickness made by bending a flat blank. The program stores it as a flat blank
split by bend lines into walls and bend zones, so the flat pattern is always exact. A sheet metal part has its own
“Part” ribbon: right after the sketch, plane and axis — the buttons **“Sheet metal part”**,
**“Base wall”**, **“Flange ▾”** (its arrow menu holds **“Hem”** and **“Corner”**), **“Bend on line ▾”** (the menu holds **“Jog”**), **“Sheet cut ▾”** (the menu holds **“Forming”**) and the **“Unfold”** toggle; in a sheet metal part the first of them is called **“Sheet parameters”**. In an ordinary part its place holds **“Convert to sheet metal part”**: the same as the tree item “Convert to sheet metal”; the button is available only when the part shape
can be converted, otherwise it is unavailable and its tooltip gives the reason. All number fields accept expressions with
variables.

**Kind of part at creation.** “New part” above the ribbon — the arrow opens “Regular part” and “Sheet metal part” (the same — “New sheet metal part”, in the tree context menu). A sheet metal part gets “Sheet1” with the default parameters at once, and its ribbon has only the tools that make sense for sheet metal: sketch, planes and axes, sheet features, extrude, hole, thread, gear rim, fillet and chamfer, pattern and mirror; there is no revolve, sweep, loft, shell or draft on it. In a sheet metal part an **extrude** works with the sheet: “Cut” from a sketch on a plane parallel to a wall — a cut through the sheet (a new cut gets the “Through all” end at once) that stays on the flat pattern and in the DXF; the sketch may also lie at an angle to a wall or beside a bend — then the cut, like “Sheet cut”, cuts the sheet along its middle surface and also goes onto the flat pattern when it cuts through the whole thickness (cuts of files saved before this version open as before); “Add” from a sketch on an end face of a wall (a rectangle over the whole thickness) — the wall grows by the extrude depth (a tab) and unfolds with it. Other extrudes change the body as usual, with a warning that the flat pattern does not include them.

**A tab with extensions.** For “Add” to a depth in a sheet metal part the extrude panel has the “Tab left” and “Tab right” fields (empty — 0): the tab becomes wider than the profile by these lengths along the end face — to the left and to the right as you look at the sketch. The extrude depth is the tab height. A tab may be wider than its wall as long as it overlaps nothing on the flat pattern; if an extension lies over another part of the flat pattern, the feature gets an error naming that part — make the extension shorter. The values are expressions (variables allowed); flanges can be built on the tab edges.

**Converting an ordinary part to sheet metal and back.** The part's context menu in the tree: an ordinary part has “Convert to sheet metal”, a sheet metal part has “Convert to regular”. On conversion to sheet metal the program checks the shape: the thickness is the same everywhere (pairs of parallel faces at the thickness), bends are cylindrical with inner radius r and outer radius r + thickness, walls are joined by bends without a closed ring, and the flat pattern does not overlap itself. If the shape fits, a “Sheet” feature (“sheet from body”) is added at the end of the history: it recognizes the walls and bends, takes the thickness and the bend radius from the shape and builds the flat pattern; the sheet tools and “Unfold” appear. The history stays: if you later change features above the “Sheet”, it recognizes the body again. After the conversion the ribbon changes to the sheet metal one. If the shape does not fit, the part does not change; the message gives the reason (for example, “thickness is not constant”, or “there is an inclined face (bevel)”), and the face where the reason was found is selected in the view. “Convert to regular” is always available: the geometry and the history stay, the ordinary tools (fillet, revolve and others) come back. Each conversion is undone by one Ctrl+Z.
A ready sheet metal part from a supplier (imported from STEP) is unfolded the same way: in the context menu of the **imported body** in the tree — “Convert to sheet metal”. The body becomes a sheet metal part with the same name and in the same place; the assembly instances where it stood stay on it; its history is the import feature and the “Sheet” feature. After that “Unfold” shows the flat pattern, and it can be exported to DXF. Cuts through a bend (a hole or a window reaching into the bend zone: the flat pattern carries the developed cut) and wall contours with splines and ellipses are recognized too. A sharp corner of two walls without a bend is not recognized: such a part cannot be bent from one sheet.

**Assembly of sheets.** A shell part (for example, a box after “Shell”) can be split into sheet metal parts: the context menu of an ordinary part in the tree — “Assembly of sheets…” (a sheet metal part has no such item: it is a sheet already). The program finds the walls of equal thickness and the joints between them and proposes the layout with the fewest parts: joints that can be bent without an overlapping flat pattern become bends, the rest become connections (a box without a top is one “cross” part with four corner connections). The window sets the bend radius, the joint method — “Tab and slot” (tabs of one wall go into slots of the neighbour, the box shape is kept exactly), “Butt” or “Weld” (butt, with a weld seam between the joint faces added to the assembly), the “All joints are connections” check box (each wall is a part of its own), the tab length and number (or pitch), the slot clearance, the slot overhang (above zero the slot is closed, inside the neighbouring wall) and the “Dog-bone” slot corner relief (none by default). In the joints table each joint can change its kind (bend or connection), its method and the wall “on top” — the one that carries the tabs; the layout is recomputed at once. “Done” creates an assembly of sheet metal parts; each “Tab and slot” joint between two different parts becomes a “Tab and slot” feature in the assembly tree (see “Tab and slot joint” below), a joint inside one part becomes tabs in that part itself; the tabs and slots are on the flat patterns and in DXF of the parts. If you later change the source part (add a hole, change a dimension), “Update assembly” in the assembly menu recomputes the parts: parts the change did not touch stay as they were (the same shape, the same instance), only the affected ones change; your own features added to the generated parts are kept. “Assembly of sheets…” in the menu of such an assembly opens the window with its parameters.

**Tab and slot joint.** Two sheet metal parts of an assembly, one of which enters the plane of the other with its edge (at a right or any other angle), can be joined with tabs and slots. Run “Interference check”: for such a pair the interference list shows the “Make a tab and slot” button (pairs that intersect otherwise — plane into plane, edge to edge, a cross — and parts that are not sheet metal have no button, only the usual warning). The click adds a “Tab and slot” feature to the assembly: the part entering with its edge gets the tabs, the other one gets the slots; the bodies no longer intersect — clearances remain between a tab and its slot. The parts may have different thicknesses: the slot depth, the clearances and the relief follow the actual thickness. At an angle other than a right one the slot is wider — by the projection of the tab onto the plane of the part. Double-click the feature to open its panel: “Tab length”, “Number of tabs” (or “by pitch” — “Pitch”), “End offset”, the “Protrusion” of a tab beyond the far plane, “Slot clearance”, “Clearance across the tab”, the “Gap to the plane” between the edge and the plane of the other part and the “Corner relief” of the slots (none or dogbone); after “Done” both parts are updated. The tabs and slots come into the parts themselves as features named after the joint — visible when the part is opened alone, on its flat pattern and in DXF; edit them through the assembly feature. Deleting or suppressing the “Tab and slot” feature removes the tabs and slots from the parts. If a pair has several joint zones, there is a feature per zone. “Assembly of sheets” with the “Tab and slot” method makes the same features itself — one per joint between different parts; “Update assembly” keeps them (the same features with their edits) and removes the features of joints that became bends or changed their method.

**Bolt flange.** The joint method “Bolt flange” (for all joints or for one joint in the table) bends the edge of the wall “on top” into a flange that lies on the neighbouring wall — inside the box or outside (the “Flange” field); the flange and the neighbouring wall get coaxial bolt holes, and the assembly gets a bolted joint (bolt, washers, nut) in every hole, so the mass and the bill of materials of the assembly include the fasteners. You set the flange width (from the outer side of the wall to the edge of the flange), the bolt thread (5 — M5; the hole is the normal-series clearance hole), the bolt pitch and the gap at the corners. Where three walls meet in a corner the flanges are shortened so that they do not cross each other or the third wall (the gap is at least the one given). If a flange is narrower than two hole diameters, the window shows an error — make the flange wider or the thread smaller.

**Plates by a plane.** Any part with one body can be cut into flat plates of equal thickness — for example, to glue a
solid shape out of plywood or to laser-cut its layers: the part's context menu in the tree — “Plates by a plane…”. The
window sets the plate thickness, the plane the layers are parallel to (“Top”, “Front”, “Right” or a reference plane of
the part) and the start of the layers — “From the plane” (the layers are counted from the chosen plane) or “Centred on
the part” (the stack of layers exactly in the middle of the part). The window shows the number of layers and plates at
once. The contour of each plate is chosen in the “Layer contour” list: “In the middle of the layer” (the default) — the
section of the part in the middle of the layer; “Largest” — everything the part is above at some height of the layer (a
blank: a slope or a cone is then made by removing material, there is enough material everywhere); “Smallest” — only what
the part fills through the whole thickness of the layer (the plate lies wholly inside the part, nothing sticks out). For a
part without slopes all three give the same. If the part falls apart into several pieces in a layer, each piece is a
plate of its own. If the height of the part is not a multiple of the
thickness, an outer layer is not filled completely — the plate still has the full thickness, and the window warns about
it. “Done” creates an assembly of sheet metal plates, each in its place. When the source part changes, the assembly is
marked “(out of date)” in the tree; “Update assembly” in its menu recomputes the plates: the plates of the former layers
stay the same parts (with your features), new layers are added, extra ones are removed.
A through hole that goes the same way through several layers in a row (for example, for a stud clamping the stack) is by
default made not in every plate but by a **cut of the assembly** through these plates (the check box “Through holes — cuts
of the assembly”): a standard hole becomes an assembly hole of the same size, others — a cut by the contour. So the hole is
drilled in the assembled stack. Clear the check box — the holes go into the contours of the plates. Inclined holes and holes
of one layer always stay in the contours.

**Waffle frame.** The check box “Waffle frame” builds, instead of the layers, two sets of plates — parallel and
perpendicular to the chosen plane — with the pitch “Plate pitch, mm”. Where they cross, the plates get opposite slots of
half the common height: some from the top, the others from the bottom, as wide as the plate thickness plus “Slot
clearance, mm”. The frame is assembled without glue by sliding the plates into each other; the window shows the number of
plates and slots.

**Develop into sheets.** A part with one body — a pipe, a stove pipe with a transition, a box — can be made a set of sheet
blanks: the context menu of an ordinary part in the tree — “Develop into sheets…”. Every smooth face of the side surface
becomes a sheet metal blank part in its place: a cylinder and a cone — a roll (a rolled sheet, on the flat pattern a
rectangle or a ring sector), a flat face — a flat plate. The window sets the sheet thickness, the K-factor (the position
of the neutral layer, which gives the length of the flat pattern), the side of the material from the surface of the part
(“Inward from the surface” — the outer size of the part is kept; “Outward from the surface”; “Centred on the surface”),
the open faces and the seam. Open faces are not developed: by default they are the flat ends normal to the axis of the
adjacent cylinder or cone (both ends of a pipe); “None” — the ends become plates too. The seam (the cut of a roll) is by
default at the same place of each face; the field “Seam, °” turns it by an angle. Faces that cannot be developed (a
sphere, a torus) are skipped — the window lists them. For example, a pipe Ø100 with a 2 mm sheet “inward” and K = 0.44
gives one blank π·(100 − 2·2 + 2·0.44·2) mm long. “Done” creates an assembly of the blanks; when the source part changes,
the assembly is marked “(out of date)”, and “Update assembly” recomputes the blanks keeping your features on them. The
open faces can be picked right in the view: with the window open, select faces of the part (Ctrl adds) and choose
“Selected in the view” in “Open faces”. In an assembly the same item is in the menu of an instance: select several
instances — each of their parts gets its own assembly of blanks. The blanks get the material of the source part, so
“Create cut plan” of the assembly of blanks labels them with the material and the thickness at once. The seam can pass
through an edge or a vertex of the part: select it in the view and tick “Through the edge or vertex selected in the
view”. A pipe blank can be split: “Parts of a blank” 2 — two halves (two seams), “Largest sheet width” — as many parts as
fit the sheet; “Seam allowance” adds a strip at the seam edge (for a lock seam or an overlap), “Weld gap” makes each part
narrower. “Registration marks” mark points every 90° from the seam on the joint edges — the blanks are matched by them
when assembled. A pipe elbow (a torus face) cannot be developed exactly: in “Torus faces” choose “Segmented elbow” — it is
replaced by links (their number can be given, otherwise the least by the tolerance), the seam of the links on the short
side, the long side or on the side; the links are labelled “(1/4)”, “(2/4)” … — so they are seen on the cut plan. A conical elbow — a pipe whose diameter changes evenly along the arc (for example a loft of two circles along an arc) — is replaced by cone links in the same way. The registration marks are engraved on the cut plan as short lines.

**Sheet by sections.** A transition between two circular sections (for example from Ø200 to Ø100) is built as a sheet at
once: in a sheet metal part draw two sketches — one circle (or arc) each, on parallel planes, the centres on one axis —
select both in the tree (Ctrl) and choose the arrow of “Base wall” → “Sheet by sections”. The result is a roll on a cone
(a cylinder at equal diameters), the sections being its inner side; its flat pattern is a ring sector. When the centres of
the sections are offset sideways, the result is an oblique cone: its flat pattern is built by triangles (the way it is
marked out on a sheet by hand). A section may also be a
closed loop of lines and arcs — for example a square to a circle (square-to-round) or a rectangle with rounded corners:
the sides give flat triangles, the corners — fans to the arc of the other section. The loop must be convex (no inward
corners). Two arcs of one angle offset sideways give an open transition. The sections may also be open profiles — chains of lines and arcs (for example a channel to a smaller channel): the corresponding lines must be parallel, the arcs of one angle, the corners between segments equal; the lines give flat walls, the arcs — bends. A concave closed loop is accepted when it matches the other one segment by segment.

**Step by step:**
1. Create a sheet metal part (“New part ▾ → Sheet metal part”) — “Sheet1” appears in the tree (no body yet); the sheet parameters are edited with “Sheet parameters”.
2. Draw a sketch: a closed contour (a plate) or an open chain of lines and arcs (a bent profile) →
   “Base wall” → ✓. “Wall1” appears, and its sketch is hidden, as with other features.
3. Select straight edges of the wall → “Flange”, set the length and angle → ✓ (“Flange1”).
4. If needed — “Bend on line”, “Sheet cut” (a sketch on a plane parallel to the
   wall) and holes of any type with the “Hole” button — always through the sheet: the flat pattern and DXF get a circle of the
   through diameter (the drill for a “Tapped” hole), while a counterbore or a countersink is only on the bent part, on the
   side of the face the hole sketch is on; a “Tapped” hole gets a thread through the whole sheet thickness. A wall or cut
   outline may also be made of ellipses and ellipse arcs: the flat pattern has them exact, DXF — as a polyline within 0.001 mm.
   **Fillet and chamfer** in a sheet metal part work on edges through the sheet thickness: corners of the wall contour
   and corners of cuts (select these short edges and press “Fillet” or “Chamfer”). Fillets and
   chamfers go to the flat pattern and the DXF too (arcs and cut corners). Edges on a face of the sheet cannot be rounded —
   the program says so. To round all corners at once, select a **face**: a wall face gives every corner of its contour and
   its cuts, an end face — its two corners; a click in the panel on a corner of the selected face excludes it.
   **Round all** — a button of the sheet metal ribbon after “Chamfer”: one press, without a panel, adds one feature “Auto
   fillet” at the end of the tree — a fillet of every corner of the **outer flat pattern contour** not yet rounded
   (corners of walls, flanges, cuts from the part edge). Corners made by reliefs, corners on bend lines and corners of
   inner cuts and holes are not rounded — you can add them to the auto fillet by hand when you edit it. The radius is the
   last one given to an auto fillet (the first time — the sheet thickness). The auto fillet is edited like an ordinary
   fillet (radius, add and remove edges; the field holds all its edges), deleted and suppressed like any feature; it does
   not change its set of corners by itself when the model changes. New bends or cuts after the auto fillet — press “Round
   all” again: there is no second feature — the auto fillet moves to the end of the tree, the new corners are added and
   the corners that are gone are removed. If other features relied on the auto fillet, their references are restored when
   possible; those that cannot be restored (for example, an axis by a fillet face) are broken: a warning lists the
   features and the editor of the auto fillet opens. Ctrl+Z brings everything back.
   **Pattern and mirror** in a sheet metal part repeat cuts, holes, tabs and flanges: click a cut or a flange in the tree,
   then the direction (or the plane of symmetry). The copies go to the flat pattern. A copy must land on a wall: a flange
   copy — on a straight edge, otherwise the feature gets the error "did not land on a sheet wall". Sketched bends, the base
   wall and corner fillets cannot be repeated this way.
5. “Unfold” shows the flat pattern instead of the part (press again for the bent part); “File” → “Export” → “Flat pattern DXF” writes it out for laser cutting (section 9). Places where parts of the flat pattern lie over each other are shown red; if the part runs into itself when bent (for example, flanges on the edges of an inner corner), the place is red on the bent part too, and the feature gets the warning “The part overlaps itself when bent” naming the feature it runs into. If the edge relief or the trim of neighbouring bends removes the overlap, the warning offers to turn it on in the sheet settings; if it would not help, there is no such offer.

Changing the thickness in “Sheet1” rebuilds all sheet features.

| Panel | Fields (defaults) |
|---|---|
| “Sheet parameters” | “Thickness”; “Bend radius” — the inner radius of all bends (2 mm, 0 allowed); “K-factor” — position of the neutral layer from the inner bend surface, 0 to 1 (0.44); reliefs, undercuts and bend perforation — on their tabs (below). If the parameters already exist, the button opens them for editing: there is one set per part |
| “Base wall” | “Profiles”; “Width (open profile)” and ⇅ — put the thickness or width to the other side; “Material side” — “Material inside”, “Material outside”, “Centered”. A closed contour needs neither width nor side. An open profile is one chain without branches; corners between lines become bends of the sheet radius, an arc is allowed only tangent between two lines and sets its own radius |
| “Flange” | “Edges” — straight edges between a sheet side and a wall end face (a click adds or removes); “Length” of the straight part (20 mm); “angle” — above 0° up to 180° (90°), ⇅ — to the other side of the sheet; “Radius”; “Position” — “Material inside”, “Material outside”, “Bend line on edge”; “Start offset”, “End offset”; on the tabs — the relief, the edge relief, the neighbour trim and the perforation (“As sheet” or own). Flanges on edges meeting at a corner are shortened by themselves with a 0.5 mm gap — a tray of four flanges builds without overlaps |
| “Bend on line” | “Bend line” — a sketch with one line on a flat wall, drawn across the wall between parallel edges; “Angle”, ⇅; “Radius”; “Fixed side” — left or right. The flat length does not change |
| “Hem” | A flange folded back to the wall — for edges that must not cut hands and for a stiffer edge. “Edges” — as for a flange (the far edge of a flange too); “Hem type”: “Closed” (the edge pressed to the wall, a 180° bend), “Open” (180° with the “Hem gap” between the wall and the edge; empty — the sheet thickness), “Teardrop” (“Angle” above 180°, 225° by default, and “Radius”), “Rolled” — a curl without a straight part (“Angle” up to 360°, 270° by default, and “Radius”); “Length” of the straight part (none for a rolled hem); “Position” — “Material inside” (the hem stays within the wall contour), “Material outside” (the inner side of the fold at the edge), “Bend line on edge”; offsets and relief — as for a flange; the bend perforation of the part does not cut the hem — it wraps the edge whole along the full edge length. The flat length is the bend length by the K-factor plus the straight part. If the hem runs into the wall or a neighbouring flange (for example, a long straight part of a teardrop), the feature gets an error naming the edge and what the hem runs into. In the tree the feature is “Hem1”; pattern and mirror repeat it as a flange |
| “Jog” | A Z-shaped offset: two bends in opposite directions along a sketch line drawn across the whole wall, from edge to edge (a line ending inside the wall is an error). “Height” (10 mm) — how far the moving part rises (between the same sides of the sheet), ⇅ — the offset to the other side; “Angle” of both bends (90°, below 180°); “Radius”; “Position” — “Bend centerline” (the line is the middle of the first bend), “Material inside”, “Material outside” (as for a flange: the line is the edge the first bend is measured from); “Right side fixed”. A height below two bends (at 90° — 2 radii + thickness) is an error giving the smallest possible height. The flat pattern does not change — it has two bend lines; a hole on the jog line stays a hole and relieves the bends. In the tree — “Jog1” |
| “Corner” | Brings the walls of two flanges with a common corner together (of one feature or of two): click a face of each flange. “Corner type” — “Overlap” (the upper flange covers the end of the other and reaches its outer side, the other reaches the inner side of the upper one less the gap), “Butt” (the end of the upper flange butts against the inner side of the other with the gap, the other reaches the outer side of the upper one) or “Miter” (the ends of both walls are cut at a slant through the thickness and meet along the bisector of the corner — a symmetric seam, a sharp outer corner without a step at any angle between the walls; with a gap each wall steps back by half the gap; on the flat pattern a wall reaches its outer side — the bevel is made after cutting; the upper flange and “Overlap share” are hidden then); ⇅ — the other flange is the upper one; “Corner gap” (0.5 mm; for welding — any, also 0 and more than the sheet thickness); “Overlap share” — the part of the other wall's thickness the covering wall closes (1 — all of it, to its outer side; 0.5 — half; 0 — no overlap, the end of the other wall stays open); “Relief” — none, rounded, square (the size is the diameter or the side, by default 2 × (radius + thickness)) or “By the intersection” (the place where the bends would overlap is cut out); the relief is centered where the bend lines cross. The bend zones at the corner are kept apart by the gap, as for the flanges of one feature. The flat pattern shows the extended walls and the corner cut. Flanges not on adjacent edges of one wall, bent to different sides, and hems are an error. In the tree — “Corner1” |
| “Forming” | Presses the shape of a tool into the wall at every point of the sketch (points as for a hole). “Tool”: “Dimple” (a truncated cone: the base “Diameter”, the “Top diameter” — by default the diameter − 2 × height), “Flanged hole” (a hole of the “Diameter” with a collar of the sheet thickness), “Bead” and “Louver” (“Length”, “Width”; a louver is open on one long side), “Own part” — another part of the document: one body standing with its base on the “Top” plane (the body is taken when chosen; changed the tool — choose it again). “Height” — how far the form rises over the sheet; “Turn” — about the sketch normal (the length axis is the sketch X axis), ⇅ — to the other side of the sheet. A forming is not unfolded: the flat pattern shows the outline of the tool footprint (a flanged hole — also its hole). A tool beyond the wall edge is an error; closer to a bend than its width — a warning. In the tree — “Forming1” |
| “Sheet cut” | “Profiles”. The cut goes through the thickness "as on the flat pattern": if the contour reaches a bend or a neighboring wall, the cut continues through them. On the flat pattern it is always exact; in a bend zone in 3D it is exact when its boundaries run along and across the bend. The sketch may also lie not parallel to a wall — for example on a plane at an angle or beside a bend: then the contour is pushed through the part along the sketch normal both ways and cuts everything on its way (walls and bends; both walls of a box at once), and the cut walls run along the sheet normal — so the flat pattern stays exact. The “Cut walls” field → “As the tool” cuts the bent part by the tool itself (the cut walls follow the sketch direction); the flat pattern then follows the middle surface of the sheet, and a warning shows by how many millimetres the cut edge on the other side of the sheet is shifted. If the contour misses the sheet, the error says there is no wall under the cut. **Cut on the flat pattern** (the arrow of “Sheet cut” → “Cut on the flat pattern”): the part is shown unfolded and the sketch is drawn right on the flat pattern — for example a rectangle across a bend line; after “Done” the cut bends with the sheet (the halves of the rectangle on both walls, a strip on the bend). Such a cut keeps its place on the blank: if you later make a flange longer, the cut on the base does not move. Editing the sketch of such a cut shows the flat pattern again, and after “Done” the part. In a sketch on the flat pattern its edges and bend lines are visible: “Project” and a click on them give lines to which the cut can be tied by dimensions — then the cut follows its edge when the part changes. A finished cut can be moved to the other state: the menu of the cut in the tree — “Move cut to flat pattern…” or “Move cut to bent part…”; after the confirmation the contour stays at the same place of the blank (references to the edges of the other state are not moved — remove the projections first). If you later change the thickness, the radii or K, a cut in the part keeps its place in space, and a cut on the flat pattern keeps its place on the blank |

**Reliefs, undercuts and bend perforation — the section of the sheet settings.** In “Sheet parameters” the thickness,
the radius and the K-factor are on view, and the blocks “Relief at the bend ends · Edge relief · Trim of neighbouring
bends · Bend perforation” are one under another in the section “▸ Reliefs and trims”. Every block has its own check box; a field next to a
check box is available only when the box is checked; an empty field means the default.
- **Relief at the bend ends** — a cut in the wall at the end of a flange shorter than its edge (on by default): “Width w”
  (empty — the thickness), “Straight part, depth d” — how far the cut goes beyond the bend start line with straight sides,
  “Bottom rounding, Rb” (at most w/2; w/2 makes a half-circle bottom; d = 0 — rounding only), “Rounding at the edge, Re” —
  rounds the exit of the cut to the wall edge.
- **Edge relief** — a cut across the whole bend zone at the part edge, where the bend reaches the edge (“Make at the part
  edge”, off by default): “Width w” (empty — 0.5 thickness, at least 0.2 mm), “Overrun beyond the bend zone g” (empty — the
  thickness) into both walls, “Inner corner rounding, Ri” and “Rounding at the edge, Re” — the inner and outer corners may
  have different radii. There is no edge relief at a cut, at a relief or at a neighbouring bend.
- **Trim of neighbouring bends** — not a relief: it shortens the flange itself where the bend zones of two flanges of
  different features run into each other (for example, at a wall corner that is not square); “Gap beyond the neighbour’s
  bend line” (empty — 0.25 mm). Off by default; when it is needed but off, the flange gets the warning “The part overlaps
  itself when bent” with the hint to turn the trim of neighbouring bends on.
- **Bend perforation** — the “Dashed perforation” check box cuts a dashed through-slot along the zone of every bend
  (flanges, bends on lines, bends of a converted part) — so the sheet bends more easily. The slots go across the whole bend
  zone, with bridges between them. The “Bridge Lb” (empty — the thickness) is kept exactly, and the “Slot length Ls”
  (empty — 5 thicknesses) is fitted so that a whole number of equal slots fills the bend with a length as close as
  possible to the given one. At the part edge there is the edge relief (when on) and a bridge after it, at a cut and at a
  relief — a bridge. A bend crossed by a cut or a hole is laid out by segments. If the edges and at least one slot do not
  fit on a segment, it is left without slots and the feature gets a ⚠ warning.

“Flange” has the same blocks in its “Reliefs and trims” section, “Bend on line” — without the reliefs, in the “Trims and
perforation” section; every block has the
“As sheet” check box: checked — the sheet’s block acts, unchecked — the own one (an empty field — as the sheet). All
undercuts and slots are a real cut: they are on the part, on the flat pattern and in the DXF, and they are rebuilt by
themselves when the parameters or sizes change. Models saved before these settings open with the same look: a
rectangular relief — a depth without rounding, a rounded one — the bottom rounding w/2, the trim of neighbouring bends on.

**Own perforation of a single bend.** Under the perforation block in the sheet settings section of “Flange” and “Bend
on line”, in the “Base wall” panel
of an open profile and in the parameters of a converted part (“Sheet from body”) there is the “Own settings of bends”
group: the “+ Own bend perforation” button adds a “Bend no.” row with the “Dashed perforation” check box and the “Slot
length Ls”, “Bridge Lb” fields. So one bend can go without the perforation (the box unchecked) or get its own lengths
while the other bends of the feature stay as they are; an empty field — as the feature or the sheet, ✕ removes the row.
The bend number: for a flange — the number of the edge in the “Edges” list, for a wall — by the profile corners from its
start, for a jog — 1 and 2. A number above the count of the feature’s bends is a feature error.

**Large radius and step bending.** A bend radius has no upper limit: a bend R500 of a 2 mm sheet is built and unfolded
as exactly as an ordinary one. If the radius is more than 10 sheet thicknesses, the “Flange” and “Bend on line” panels
show a hint: such a bend is usually made by roll bending or by step bending — several small bends on a press brake. For
step bending, enter the number of steps n in the “Bend steps” field: on the flat pattern and in the DXF there are
n bend lines instead of one, evenly across the bend zone, each captioned with its angle (for example, 9 lines of 10° for a
90° bend). The part and the flat pattern area stay the same — a smooth bend.

**Conical bend.** If a flange gets an “End radius” different from its “Radius”, the bend becomes conical: the inner radius
is “Radius” at the start of the edge and “End radius” at its end (for example 10 and 60 mm), and the bend zone is a part
of a cone. On the flat pattern the bend lines converge towards the apex of the cone, the zone is a sector of a ring, and
the flange wall turns so that its edge at the bend is not parallel to the edge; with the position “Material inside” or
“outside” each end has its own setback. One of the radii may be zero — the bend is then sharp at that end (the apex of
the cone on the edge). The difference of the radii must be less than the length of the edge, and the
angle of a conical bend cannot reach 180° (the error message names the largest angle). A cut through a conical or an
ordinary bend is built exactly: a hole on the bend is smooth, without steps, and the volume of the part equals that of
the flat pattern. Bend line perforation and hems are not made on a conical bend.

A line bend can be conical too: in the “Bend” panel the “End radius” field is the radius at the end of the sketch line
(its second point), “Radius” — at its start. The flat pattern of the part does not change: the bend zone is a wedge of the
wall between two bend lines converging towards the apex of the cone on the sketch line. A sharp end is impossible on a
line bend (the radius at the edge of the wall would go below zero) — the program reports an error; a jog has no “End
radius” field.

The length of a bend zone on the flat pattern is the length of the neutral layer: θ·(r + K·T), where θ is the bend
angle in radians, r the inner radius, T the thickness. “Unfold” is a display state, not an edit: it is not undone;
a sketch and a feature panel always show the bent part. Overlapping parts of the flat pattern and degenerate bends are
marked with a ⚠ warning on the feature.

**Limitations:** one sheet body and one base wall per part; no hems, jogs, corner closing or forming; no K and radius tables per material; the flat pattern view of a drawing has no bend
table (bend lines with notes are there — see “Flat pattern on a drawing”); a flat pattern whose parts overlap gets a warning both in the DXF export window and on the
cut plan; if an ordinary feature (an extrude outside the rules above) changed the sheet body, the following sheet features are not built.

## 5c. Gear rim

The **“Gear rim”** button on the “Part” tab (after “Thread”) cuts a straight
involute gear rim on a cylindrical face: an external one on a shaft, an internal one in a hole (the kind is taken from
the face), — and also GOST 6033 involute splines (a shaft and a hub). The basic rack is GOST 13755-2015 (20° angle; type
A by default, B, C, D can be chosen). In the tree the feature is named “Rim1”, “Rim2”….

“Operation”: “Cut” — the spaces are cut into the face; “Add” — the teeth grow from the face (outward on a shaft, inward in a hole), the number of teeth is picked so that the root circle matches the face.

**Step by step:**
1. Build a shaft (e.g. a Ø44 circle extruded by 30 mm) or a hole.
2. Select the cylindrical face and press “Gear rim”.
3. Set “Module” — “Number of teeth” is filled in by itself so that the tip circle matches the
   face (Ø44, m 2 → z 20).
4. If needed — “Profile shift”, width, sector, accuracy grade; ✓. Until you type the number of teeth
   yourself, it is also recounted when the module or the shift changes — so that the tips fit on the face (Ø44, m 2,
   shift 0.5 → z 19).

<!-- table is not sorted, rows are added at the end -->

| Field | What it sets (default, limits) |
|---|---|
| “face” | a cylindrical face of a shaft or hole |
| “Module” | module m (2) or, when “Diametral pitch P” is chosen in the list before the field, the number of teeth per inch of the pitch diameter (the default in a part with inch units, P = 12); the part stores the module m = 25.4 / P (P = 10 → m = 2.54 mm), editing shows the entered P again, and the hint below the fields gives P beside the module |
| “Kind” | “Gear rim” or “Involute splines GOST 6033” |
| “Number of teeth” | z: external 5…1000, internal 20…1000; splines 6…1000 |
| “Profile shift” | profile shift coefficient x, −0.8…0.8 (0) |
| “Full length” / “Width” | rim along the whole face (check box on) or of a given width; ⇅ — from the other end of the face |
| “Sector”: “from”, “Angle” | teeth only in a sector (check box off; 0° and 90°); “Between faces” — instead of the angles click two planar faces: the teeth go from the first to the second counterclockwise |
| “Accuracy grade” | a GOST 1643 string (e.g. `7-C`) — only for the table on the drawing |
| “Basic rack” | type A, B, C, D by GOST 13755-2015 (A) |
| “Mating gear”: “Teeth”, “Shift”, “Internal” | the other gear of the pair — for the tip shortening and the checks (off; 40, 0) |
| “Tip relief”: “Depth”, “Height”, “Parabolic” | the tooth tip relieved near the tip (off; 0.04 and 0.8 mm) |
| “Nominal diameter”, “Centring”, “Root” | splines only: D (by the face), on the flanks / on the major diameter, flat / round |

The line under the fields shows the diameters: “external rim on Ø44”.
If the tips do not fit on the face — an error; if the face is larger than the tip circle — the warning “Face … is turned down to the tip diameter of the teeth …” (the material outside the tip circle
is cut away). Warnings point out undercut (too few teeth without shift), a thin tip and a narrow space. Formulas:
d = m·z; external rim — da = d + 2m(1 + x), df = d − 2m(1.25 − x); internal — da = d − 2m(1 − x),
df = d + 2m(1.25 + x). An internal rim with basic rack A, B or C is cut by the program with a standard GOST 9323
shaper cutter of its module (the largest one that does not cut off the tooth tips): the spaces are then exactly as after
cutting — the fillet is generated by the tip of the shaper tooth and df = 2aw₀ + da₀ (GOST 19274, table 3; slightly
different from the formula above). If even the smallest shaper cuts off the rim tips — a warning: increase the shift or
the number of teeth. The last part of the line says what the rim meshes with: rims of the same module, the center
distance by the pitch circles, a = (d₁ + d₂)/2 (with an internal one — (d₂ − d₁)/2).

**Basic rack, mating gear, tip relief.** The “Basic rack” list picks the GOST 13755-2015 type: A (default, as ISO 53),
B, C (smaller root fillet radius) or D (dedendum 1.4m — deeper spaces). The **“Mating gear”** check box opens the
“Teeth” and “Shift” fields of the other gear and the “Internal” check box (the other gear has internal teeth). With them
the program computes the center distance and **shortens the addendum**: in an external pair with profile shift the tips
become lower by 2·Δy·m (GOST 16532); an internal pair follows GOST 19274: the tip diameters of both gears are refined by
the shaper of the rim (without a shaper, e.g. for rack D, the rim tips are 0.2m farther from the axis). The line under
the fields shows the pair: “Pair with z₂ = 40: centre distance aw = …, Δy = …, contact ratio …”; if the tooth tip of one
gear runs into the fillet of the other (interference), the tips of an internal pair with a small difference of the
numbers of teeth hit each other or the contact ratio is below 1.2 — a warning. The **“Tip
relief”** check box relieves the tooth near its tip (GOST 13755, annex DA): “Depth” — how much is removed at the tip,
“Height” — from the tip down, “Parabolic” — a smooth modification line instead of a straight one.

**GOST 6033 involute splines.** Choose “Involute splines GOST 6033” in the “Kind” list — on a shaft you get a spline
shaft, in a hole a spline hub (30° profile angle). Set the “Nominal diameter” D, the module and the number of teeth — as
in the designation `D × m × z` (for example, 50 × 2 × 24). The nominal diameter is suggested by the face: for a shaft
centred on the flanks the face is the tip circle D − 0.2m (Ø49.6 → D = 50), centred on the major diameter — D itself; for
a hub the face is the tip circle D − 2m (Ø46 → D = 50). “Centring” — on the flanks (default) or on the major diameter,
“Root” — flat or round. The line under the fields shows D, the shift x = (D − m·z − 1.1m)/(2m) and the diameters: “Spline
shaft on Ø49.6: D = 50, x = −0.05, da = 49.6, df = 45.6”. A shaft and a hub of the same D, m and z fit each other. The
basic rack, profile shift, mating gear and tip relief are not set for splines.

**Meshing in an assembly.** Every rim has a pitch cylinder — while the “Mate” panel is open it is in the
part's “Construction” group as “pitch cylinder”. Pick the pitch cylinders of
two rims of one module — the type becomes “Gear” by itself and the line under the fields shows the gear
ratio (z₂/z₁). The gear mate puts the gears in the right place (parallel axes, center distance (d₁ + d₂)/2, with an
internal rim — (d₂ − d₁)/2) and **couples their turns**: turn one gear (drag it or the manipulator ring, set the angle of
its mate) — the other one turns by the ratio: external gears the opposite way, a pinion inside an internal rim the same
way. For the position only, without the coupling, choose “Tangent” — it works with an internal rim too.

**In a sheet metal part** the rim is cut from the sheet — this is how a sprocket or a toothed sector is made: select an
edge of a wall (the cylindrical face of a round plate or of a rounded contour corner) — the rim plane is parallel to the
wall, the teeth go through the whole thickness. The spaces (“Cut”) and the teeth (“Add”) are seen
after “Unfold” and go to the flat pattern DXF — the involutes are written there as polylines deviating at
most 0.001 mm. If the face is not an edge of a flat wall (for example, a bend surface) or the rim is narrower than the
sheet thickness, the feature gets an error: the text names the wall or bend whose face carries the rim and the reason;
the part does not change.

**On the drawing** (GOST 2.402) the teeth are not drawn: the gear is shown as a cylinder up to the tip circle, the pitch
circle and lines — thin dash-dotted, in an axial section also the root lines, and the teeth are not hatched (not cut).
A **parameter table** (GOST 2.403) of three parts appears by itself in the top right corner of the sheet: module,
number of teeth, basic rack (type B — “B GOST 13755-2015”, splines — “GOST 6033-80”), profile shift, accuracy grade;
inspection data — the base tangent length W (of an external rim, by GOST 16532); reference data — pitch diameter and
the number of teeth of a sector. A part with several rims has them lettered (Cyrillic capitals on a GOST drawing, A, B, … on the other standards) — in the table (a column per rim)
and at each rim on the views.

**Limitations:** straight teeth only (no helical gears and racks; bevel and worm ones — §6i; of splines — only GOST 6033 involute ones,
without picking a size from the table and without tolerances); the fillet of an internal rim is an arc (no shaper
generation, no shaper undercut checks); the modified racks of GOST 13755 (asymmetric, with protuberance) are not
supported; gear rims are not shown conventionally on assembly drawings.

## 5d. Free form

A **free form** is a smooth body (a housing, a handle, a fairing) shaped from a cage of cubes rather than from
sketches. The cage is made of cube cells; the program smooths it into a closed body of smooth surfaces. The form's
body is an ordinary body of the part: cuts, fillets, shell and extrusions apply to it.

**Creating.** The «Free form» button of the «Part» tab. In the panel set the «Plane» (an origin or reference plane or a
planar face) — the cage stands on it with the middle of its bottom under the part origin; «Length», «Width», «Height»
— the cage size (120 × 80 × 40 mm by default); «Divisions» — how many cells along each direction (3, 2, 1);
«Symmetry planes» — up to three mutually perpendicular planes; the body operation — as for an extrusion. ✓ creates the
form and opens the **form mode**.

**Form mode.** The cage is shown over the body: edges as lines, sharp edges thicker, nodes as points. The nodes of the
mirrored half are paler: you edit the sample, its reflection repeats the edit by itself.

- **Dragging a node** — press on a node and move: the node moves in the screen plane; during the gesture a quick mesh
  of the form is shown. Releasing applies the edit (one undo step), Esc during the gesture puts the node back. A node on
  a symmetry plane stays on it, and a node cannot cross the plane — the program shows a message.
- **Add cell** — click a face of the form body (this selects a side of the cage), set the «Depth» and press «Add cell»:
  a new cell grows on that side. The side's name moves to the far side of the new cell, so features built on that face
  (a cut, a fillet) stay in place. «Remove cell» removes the cell of the selected side.
- **Sharp edge** — select two neighbouring nodes and press «Sharp edge»: that cage edge becomes a sharp crease of the
  body (press again to make it smooth).
- «Done» or Esc leaves the mode; to enter again, double-click the form's row in the tree or choose «Edit».

**Bindings** tie the form to sketches and constructions: edit the sketch and the form follows.

- «Node to support» — the selected node goes to the support point, onto its curve or onto its plane;
- «Surface point» — the point of the surface you clicked passes through a sketch point;
- «Edge along curve» — the nodes of a chain, selected in order, lie on a sketch curve (a spline, a line, an arc), and
  the chain's edges become a sharp crease along that curve;
- «Flat group» — the selected nodes lie on a plane; with «Fold at the edge» you get a flat pad with a sharp rim,
  without it a soft wall.

Choose the kind, pick the «Support» in the view or in the tree and press «Bind». The support must be above the form in
the tree. If the support is deleted, the form stays where it was, and the binding is marked in the list and in the tree
with a «support lost» icon; select the binding, pick a new support and press «Reassign support». Bindings that cannot
be met together (two different places for one node, a point on a symmetry plane with a support off it) give a feature
error naming the binding.

**Quality.** The surface is built within the form tolerance (0.01 mm); the smooth joints between faces are checked for
kinks and curvature jumps — exceeding a threshold gives a warning. If the cage is turned inside out (a node dragged
through a cell), the body is not built: the problem cells are highlighted, and the cage stays editable.

## 6. Tree and history

- **Feature tree**: the top level lists the objects of the document (parts, imported bodies, assemblies, drawings, specifications); inside a part — “Basis” and the features in order; inside an extrude or revolve — the sketch it is built from (if the sketch is used again, it is marked “↗” there). Nodes collapse with the arrow.
- **Tree search** — the field with a magnifier over the tree: type a part of a name (“extr”), a feature type in English or in the language of the interface
  (“sketch”) or the name of a variable used in an expression (“depthVar”). The matching rows are bold on a
  yellow background, the others fade, the folders with matches open. Clear the field and the tree is normal again.
- **Collapse the whole tree** — the button left of the search field (above the expand arrows): every node collapses, only
  the top-level objects stay. The same button is above the catalog in the «Standard parts library» panel.
- **A click on a feature in the tree** highlights its faces in the view (as the hover does), and the highlight stays when
  the cursor leaves the tree; what is selected in the view does not change. A plane, an axis, a sketch highlights itself.
  A click on an empty place of the view removes the highlight.
- **A double click on an object in the 3D view** does the same as a double click on its row in the tree: on a face — editing the feature that created it, on a curve or a region of a sketch — editing the sketch, on a reference plane or axis — editing that object, on an origin plane — a new sketch on it; on an edge — selecting the chain (section 2).
- **Several parts in one file**: “New part” — above the ribbon on the left (after “Rebuild”) or in the tree context menu. Clicking a part in the tree makes it current — the view shows it. Rename (F2), move up/down, delete — from the part's context menu. Undo (Ctrl+Z) is shared by all parts and returns to the part where the edit was made.
- **Feature icons.** A feature row in the tree shows the icon of its ribbon button, and the header of the feature panel (when creating and editing) shows the same icon; a feature with an error or a warning has a ⓧ or ⚠ badge on the icon, a suppressed feature has a gray icon.
- **Right column of the tree** — icons: ⓧ error, ⚠ warning; planes have an eye: clicking it keeps the plane visible even when there is a body. Sketches and annotations (roughness, tolerances, datums) have an eye too: show or hide them in the view (the same — “Show”/“Hide”, in the context menu). A 3D sketch has an eye too. A sketch used by a feature (a frame path too) is hidden by default — the eye shows it. The visibility of sketches, reference planes, axes, points and annotations is saved in the file (it is not an undo step, but the file becomes modified). “View → Hide all reference geometry and sketches” (also in the menu of the tree root) hides them all at once. While the sketch of an extrude or a revolve is shown, the view also shows the length dimension of the feature: the depth of a “Blind” or “Symmetric” extrude (a symmetric one has one dimension over the whole length), the angle of a “By angle” or “Symmetric” revolve; a boss and a cut alike; “Through all”, “Up to next”, “Up to” and a full turn have no dimension. Click the number of the dimension to open a field: type a number, an expression or a variable name (for example, `h+3`) and press Enter — the feature is rebuilt; Esc closes the field without a change; “Undo” returns the previous value in one step. The number of the dimension can also be **dragged**: press it and drag along the dimension (along the arc for an angle) — the value changes in steps (Shift — no steps), the new value shows at the cursor; release — the feature is rebuilt (one undo step), Esc during the drag changes nothing. The value of a dimension given by an expression (with the “ƒ” sign) does not change by dragging — edit it in the field; drag its number, or the dimension line of any dimension, and only the label moves (closer to the body or farther, along the dimension); Esc during the move puts the label back. The label place is kept while the program is open and is not saved in the file. Arrows and extension lines do not drag the dimension. Hide the sketch — the dimension is hidden too.
- **Sections** — the “Section” button on the “Part” tab. “By plane”: click a plane (in the view or in the tree) or a planar face, set the offset as a number or drag the arrow in the view (the value is shown at the cursor, Esc while dragging returns it); the “Flip” button cuts away the other side. The section plane can also be built from what you pick, as in “Sketch”: click a vertex and a plane (a parallel plane through the vertex), three vertices, two parallel planes and so on — a hint with the construction appears at the cursor, confirm it with “Yes” (Enter), “Reset” or Esc cancels the set; the cut by such a plane appears after ✓. The built plane is the section’s own plane: it is shown in the tree and is deleted with the section and when another plane is chosen. “By sketch”: draw a sketch beforehand — a chain of lines, for example a step — and pick it in the list. If the sketch has a closed contour (for example, a rectangle over a quarter of the part), the section cuts it through, like an extruded cut; “Flip” keeps only what is inside the contour. A section only shows the part cut open: the part itself, its mass and export do not change; the cut face is filled with the part color, and only the visible portion can be selected. Sections sit at the bottom of the tree under “Sections”: the eye in the right column turns a section on and off, double-click edits it, the context menu renames, hides or deletes it. Several active sections work together: two planes cut away a quarter. **An active section works always** — in a sketch, in the chamfer, fillet, plane, extrude and any other panels, in mates, welds, the connection wizard, the library: so you can see and pick an inner edge or face (for example, for a chamfer or a projection into a sketch). A section is turned on and off only by the eye in the tree. Sections are saved in the file.

  ![Section: the button](images/en/ref-section-01.png)

  ![Section: the offset](images/en/ref-section-02.png)

  ![Section: the result](images/en/ref-section-03.png)

- **Measure** — the “Measure” button on the “Part” and “Assembly” tabs opens the measurement panel in the corner of the view (✕ or pressing the button again closes it). Click a face, edge, vertex or plane — the panel shows the edge length, the arc radius or circle diameter, the face area, the vertex coordinates, and the volume, mass (when a material is set) and center of mass of the body. Ctrl+click a second entity — the distance between them (points, parallel edges and faces, a point and a face, an edge and a face parallel to it; a circle center counts as a point, a cylinder axis as a line) or the angle (between faces, edges, an edge and a face), and for two different bodies — also the exact shortest distance between the bodies (with an arrow; if the bodies go into each other — “The bodies intersect”). For two faces of which at least one is curved (a cylinder side, say), the distance is the exact shortest one between the faces themselves. While a distance is measured, the view shows a dimension arrow from what to what is measured (between the closest points, along the measured distance). In an assembly the measurement works between parts of different instances, at their positions in the assembly. On the “Drawing” tab the “Measure” button measures view lines: click a view line — the edge length, the circle diameter or the arc radius and length; Ctrl+click a second line of the same view — the distance between them (parallel lines, a point, a circle center) or the angle between non-parallel ones. The values are in model millimeters: the sheet and view scales and a view break do not change them; nothing is placed on the sheet. Esc clears the selection, a second Esc (✕ or pressing the button again) turns the measurement off.

- **Rollback bar** — the bar in the tree. Drag it above a feature to see the model at that point of history; new features are inserted at the bar. At the end of the history the bar is transparent — it does not distract, but you can still grab it and drag it up; anywhere else it is blue. “Roll back here” and “Roll to end” are in the context menu.
- **Which feature made a face.** Click a face in the view — the row of the feature that created it is highlighted in the tree (the nodes expand, the tree scrolls to it); the tree selection does not change.
- **Pattern** — “Pattern” on the “Part” tab: “Linear” or “Circular”. Click the features to repeat in the tree (extrudes, revolves, sweeps, lofts, holes, gear rims, and also other patterns and mirrors — their copies are repeated), then whatever gives the direction (an edge, an axis, a sketch line, a face — by its normal, a cylinder — by its axis, two points; section 5.1; for circular — an axis, a cylindrical face, two points or two planes), set the count and spacing (or angle). For a linear pattern the “Direction 2” check box adds a second direction; it is set the same way as the first one — by an edge, an axis, a sketch line, a face or two points. Copies act like the original feature: holes cut, bosses add; for a cut “beyond the outline” the part keeps what is inside the original outline and all its copies (a pattern of such a cut at the edge of a bar gives several separate pieces). Change the count or spacing later by double-clicking the pattern in the tree.
- **Mirror** — the “Mirror” button on the “Part” tab: click the features in the tree (as for a pattern), then the plane of symmetry (a plane or a planar face). The mirrored copy follows the original feature when it is edited; a copy touching or overlapping the part merges with it into one body. Fillets and chamfers among the chosen features are repeated on the mirrored edges in the same order as in the tree — including an edge that a later cut splits. If a feature cannot be repeated (for example, a variable-radius fillet) or the copy lacks its edges, “Mirror” gets an error or warning icon in the tree naming that feature.
- **Shell** — the “Shell” button on the “Part” tab: click the faces to remove (e.g. the top of a box), set the wall thickness. The “Outward” toggle builds the wall outside, keeping the inner size. The shell acts on the whole body the chosen face belongs to — including parts added to it by other features.
- **Draft** — “Loft” → “Draft” on the “Part” tab: pick the neutral plane (in the tree or a planar face), click the faces to tilt, set the angle. The part narrows along the pull direction; “⇅” flips the direction. The “Select all adjacent faces” button adds all faces adjoining the neutral plane (or the faces already chosen): for a block on its bottom face — the four sides. The neutral plane can also be built as in “Sketch”: click a vertex and a face — a grey plane through the vertex parallel to the face, “Yes”.
- **Sweep** — draw the path (a chain of lines and arcs; corners and closed chains are allowed) in one sketch and the profile in another, on a plane the path passes through: for an open path — its start, for a closed one — any of its points (put the profile point right where the path pierces the sketch plane: there is a ● snap there, and the point stays on the path when the path changes). The “Sweep” button: pick the profile sketch in the tree, then the path sketch (or click model edges — for example, all edges of the bottom face to make a groove or a bead along the outline), choose “Add” or “Cut”. The profile follows the path keeping its tilt to it; at corners the pieces meet mitred. Both sketches are shown in the tree inside the sweep (the profile first, then the path); an open path has no “open curves” warning. Sketch splines and ellipses can be a part of the path too (a full ellipse is a closed path). A **curve by formulas or a table** (see below) can also be the path: in the “Path” field click the curve in the view or its row in the tree — a profile on a plane through the start of the curve (handy — “Plane normal to curve” at its start) follows a helix, a sine or a curve from a table; for a closed curve the profile goes at any of its points on the sketch plane. Fillets and other references to the swept faces survive a change of the formula, the limits and the tolerance of the curve; if the curve becomes closed, the end caps disappear and the references to them report an error. **A spring or a non-standard thread** is the same sweep with the “Path type” “Helix” (the row under the “Profile” field): no path to draw, the profile follows a helix about an axis — the parameters are in the table above; “Curve” brings the ordinary path back. **Twist, orientation, guide.** “Twist” — “Angle” or “Turns”: the profile turns evenly about the path from the start to the end (on a closed path — whole turns only, otherwise the ends do not meet). “Orientation” — “Along the path” (usual) or “Constant”: the profile is carried parallel to itself, not turning with the path. “Guide” — click the field, then a sketch with a curve (lines and arcs) that starts on the profile outline: the profile turns and stretches to touch it (for example, a widening pipe). You can also pick a second guide starting at another point of the outline: the profile turns, stretches and shifts to touch both (for example, a slanted or sideways-bending pipe). Guides go without a twist. **A path through the profile:** if neither end of an open path lies on the profile plane but the path crosses it, the body is built both ways from the profile.
- **Loft** — draw the sections (one contour each) in sketches on different planes. The “Loft” button: click the section sketches in the tree in order, choose “Add” or “Cut”. The body blends smoothly from section to section (e.g. from a square to a circle). If the body comes out twisted, set **start points**: click the “Start points” field, then one vertex in each section — the section vertices are joined starting from the chosen ones; the cross in a row clears the point. **Centerline and guide:** click the “Centerline” field, then a sketch with a chain of lines and arcs (or a single spline or ellipse) crossing the planes of all sections — the body follows it; the “Guide” field and a sketch of a curve through the outlines of all sections — the body touches it between the sections; there can be several guides — click their sketches one after another, a second click removes one. If the guide or the centerline misses a section, the loft reports the number of that section.
- **Hole** — place points in a sketch on a face (the “point” tool), exit the sketch, press “Thread” → “Hole”: type (simple, counterbore, countersink, tapped), fastener size (M3…M20), the pitch for a tapped hole, the fit series for the others (“Close”, “Normal”, “Loose”), the end (“Blind”, or “Through all” — through) and the depth (for counterbored and countersunk holes the default depth is deeper than the counterbore, until you type your own). Diameters and counterbores come from GOST/ISO tables and are shown in a line under the fields — with what the diameter means: for a simple M6 hole it is the screw clearance Ø6.6 (larger than the screw itself), for “Tapped” — the tap drill Ø5, and the M6 thread is shown conventionally by rings inside the hole; each point makes a hole. Vertices of construction geometry count too: draw a polygon and turn its sides into construction lines — the holes go to the vertices (the polygon center does not get one). You can also press “Hole” first and click a face — a sketch opens on it. A “Tapped” hole has the “Tolerance class” row (6H, 5H6H…) as the thread does.
- **Thread** — the “Thread” button: click a cylindrical face (rod or hole) — the designation is picked automatically from the face diameter, and the list keeps only the suitable ones (e.g. for a Ø6.8 hole — M8, M8x1, M7 by nominal and threads of other systems); the table has the whole GOST 8724 metric series (coarse and all fine pitches, up to M600), the parallel pipe thread G (GOST 6357) and the taper pipe thread R/Rc (GOST 6211), the metric taper thread MK (GOST 25229), the inch taper thread K (GOST 6111), the trapezoidal thread Tr — single-start and multi-start (e.g. “Tr20x8(P4)” — lead 8, pitch 4) and the buttress thread S (GOST 10177), and China's threads: the metric taper Mc and parallel Mp (GB/T 1415) and the buttress B (GB/T 13576), as well as the Unified inch thread UN — the UNC, UNF, UNEF series from #0 to 4" and the 8-UN series from 1-1/16 to 6" (ASME B1.1, e.g. “1-5/8-8 UN”, e.g. “1/4-20 UNC”, “#10-32 UNF”, “1-1/4-7 UNC”; an inch document suggests it first) and the American taper pipe thread NPT 1/16 … 24 (ASME B1.20.1, e.g. “1/2-14 NPT”). The suggested thread is of the preferred series (the 1st series of GOST 8724 before the 2nd and 3rd, metric and G before the other systems); a taper thread (R, Rc, MK, K, Mc, NPT) can also be put on a conical face: click a 1:16 cone — the list keeps only the taper threads suiting the cone diameters (the gauge plane of the thread must lie within the face; for R and Rc the suggested thread is the one whose gauge plane is nearest to its place by GOST 6211 — at the length l2 from the small end of an external thread, at the face of the part for an internal one), the thread is drawn with rings and on a drawing with thin lines along the generatrix; on a cylindrical face a taper designation is still shown by the diameter of its gauge plane; NPT will appear once the text of ASME B1.20.1 is obtained; the length is “Full length” or your own, “⇅” starts from the other end of the face. The thread is drawn conventionally with rings; the part shape does not change; an internal thread is accepted both on a tap-drill hole (M8 — Ø6.8; tap drills by GOST 19257, for G — GOST 21348, for Rc — GOST 21350) and on a hole of the nominal diameter (M8 — Ø8; then a hint below the list says the tap drill is Ø6,8). If the diameter suits no thread, the list is empty and a message below it tells which diameters the nearest thread needs and which threads are nearest (e.g. “Ø1.87 does not fit: #2-56 UNC needs Ø1.7–1.8 (for tapping) or Ø2.1–2.1 (nominal); nearest: #2-56 UNC, #1-64 UNC”); OK is unavailable. If the face diameter changes later and no longer suits the thread, the feature gets an error. A tapped hole creates its thread itself. **Thread system**: the “System” list above “Designation” — “All systems” (the default) and the systems of the suitable threads (metric M, pipe G, trapezoidal Tr…); choosing a system keeps only its threads in “Designation” — so on a Ø20 rod Tr20x4 is found at once among dozens of suitable designations. In a part with inch units an inch UN thread (“1/4-20 UNC”) is suggested when it suits; the UN rows will be added to the table once the texts of ASME B1.1 are obtained. **Custom thread**: the “Custom thread” check box opens the “Pitch” and “Profile height” fields (empty — the ISO 68-1 profile); use it when no standard thread suits the diameter. The designation is “M<diameter>x<pitch>”; the thread is drawn conventionally, and an STL export with the realistic thread check box builds its turns with the given pitch and height. **Tolerance class** — the “Tolerance class” row: pick from the list (6H, 6g, 7g6g…; an uppercase letter for an internal thread, a lowercase one for an external one) or type your own per ISO 965-1; an invalid class is shown red. The class is added to the designation after a dash (M8-6g) — this is how the thread is labelled on the drawing. Metric threads only; empty — not stated. **Runout** — the “Runout” row: the length of the incomplete thread at its end (per GOST 10549); empty — no runout; it is shown on the drawing. **By expressions** — a check box: the nominal diameter and the pitch are expressions (for example, a variable `d`), the thread follows them; an empty pitch — coarse.
- **Feature order** — drag a feature in the tree up or down (together with its sketch); the model rebuilds. A feature cannot go above what it relies on (e.g. a sketch on a face — above the feature that made the face): the program says so and keeps the order.
- **Order of document objects** — drag a part, assembly, drawing or specification in the tree up or down (one undo step; Esc while dragging cancels); the order does not affect references. The “Move up” and “Move down” menu items stay too.
- **Object groups** — right-click a part (assembly, drawing, specification) → “Group”: the object (and the other selected ones) goes into a new folder “Group 1”. Add more objects by dragging them onto the group row or between its objects; take one out by dragging it outside the group or with “Remove from group”. A group can be renamed (F2), dragged as a whole and dissolved with “Dissolve group”. Groups have one level — there are no groups inside groups; an empty group disappears. Groups are saved in the file.
- **Folders in the part and assembly tree** — select rows (features; in an assembly also instances, mates, welds, patterns) and choose “Create folder” in the context menu. A part folder takes only features standing one after another in the history — otherwise the program refuses and says why. A row can be dragged onto a folder; in an assembly an instance dragged out of its folder leaves it. The arrow collapses a folder; the folder menu has “Rename”, “Suppress folder”, in a part “Roll back to folder”, and “Dissolve folder”. Folders only arrange the tree: they do not change the model, the assembly or the specification; they are saved in the file.
- **Extract to subassembly** — select assembly instances and choose “Extract to subassembly” in the context menu: they, with the mates, welds and connections between them, go into a new assembly placed instead of them as one instance; the parts stay in place, the mates with the other parts are kept, the specification gets the assembly row. “Dissolve subassembly” in the menu of its instance returns the parts. Each is one undo step.
- **A drawing of one part or assembly** is shown in the tree inside its node (like a specification inside its assembly); a drawing with views of different models stays on the top level. The node moves by itself when you add or delete views.
- **The rollback bar** is shown only where there are history features: an empty part and an assembly without features have none. In an assembly the bar moves only among the assembly features (planes, axes, sketches, cuts, holes, connections) — parts and mates are not rolled back, and the parts stay in place.
- **Suppress / Unsuppress** — temporarily exclude a feature from the model.
- **Rename** — F2 or “Rename” in the menu of any tree row that can be renamed (a feature, a part, a group, an instance, a mate, a weld, a pattern, a section): Enter or a click outside the field applies, Esc drops the new name; **delete** — Del or Edit → “Delete”: everything selected in the tree is deleted at once (for example, several mates, a weld and an instance selected with Ctrl+click), as one undo step. The notification offers to undo, says how many dependent features got errors and names the assemblies, drawings and specifications that referred to the deleted part; what cannot be deleted (for example, a base plane) stays — one message says so. The instance menu commands (“Fix”, “Hide”, “Suppress”, “Transparent”), “Suppress” of a mate and of a pattern, “Hide” of a section and of an annotation also act on all selected rows of the same kind. Every row with an eye has “Show / Hide” in its menu, and the base axes and the origin have an eye too.
- **Command panels work the same way.** In the “Mate”, “Weld”, “Instance pattern”, “Section” and annotation panels, in the connection, solution recording, library and reference repair wizards, as in the feature panels, ✓ is grey until what is needed is chosen, and its tooltip says what is missing; a click on an empty place or an unsuitable object writes in the status bar what to pick; what the panel has chosen is highlighted in the view (in an extrusion — the “Up to” objects, in a revolve — the axis); the selection filter blinks when it lets nothing the field waits for through. While a panel or a wizard is open, a click on another element in the tree does not open it — close the panel first (✓ or ✗); Ctrl+Z and “New”/“Open” do nothing meanwhile. In an open sketch the sketch itself cannot be deleted, suppressed or rolled back by the tree commands.
- **Delete with dependents.** If other objects refer to what you delete in the tree (an extrusion to its sketch, a sketch to the reference plane it lies on, a fillet to an edge of the extrusion, an assembly cut or a pattern along an edge to an assembly part), a window lists these objects: “Delete with dependents” deletes them too (one “Undo”), “Delete only this” (several selected — “Delete only the selected”) deletes only the selection — the dependents get a reference error, “Cancel” deletes nothing. If nothing refers to it, there is no window. The mates of a deleted assembly part and the dimensions of a deleted drawing view go with them.
- **Delete — where the selection is.** Delete and Edit → “Delete” do the same: in the tree they delete the selection, in the variables table — the selected variables, on a sheet — the selected sheet object, and if views are selected — the views themselves with what depends on them (as “Delete” of the view menu, with an “Undo” notification), in the specification table — the selected manual row (not an automatic row — the status bar says why).
- **Icons** — every feature in the tree has the icon of its command (as on the ribbon); a suppressed one is pale grey, a feature with an error or a warning has a ⓧ / ⚠ sticker. The same icon is in the header of the feature panel.
- **Context menu** of a sketch — “Extrude” and “Revolve” with this sketch; extrudes, revolves and other features with a sketch have “Edit sketch”; origin planes, axes and the origin have “Show” / “Hide”.
- **Which feature made it** — hover a face or an edge in the view: the row of the feature that made it lights up in the tree (the tree does not scroll).
- Sketch prefix in the tree: `(−)` — under-defined (held by weak dimensions — not yet dimensioned by you), `(+)` — over-defined or conflict, `(?)` — not solved; no prefix — fully defined.
- Features with an error are shown in red with a ⓧ icon, with a warning — with a ⚠ icon; the tooltip explains why.

References to faces and edges (sketch on a face, edge fillet, projection) are stored by stable names — after edits to earlier steps they stay on the "same" faces and edges.

«Update references» (the context menu of a feature with lost references) — section 11.

## 6a. Assemblies

- **New assembly** — the “New assembly” button above the ribbon (or the tree context menu). An assembly is an object of the file, like a part; while it is active the “Assembly” tab is open.
- **Insert ▾** (“Insert”) — pick a part, an imported body or another assembly of this file. The first inserted instance is fixed. Instances are named after the part with a number: “Pin <1>”, “Pin <2>”.
- **Placing**: drag an instance with the left button (by a face, an edge or a vertex) — it moves parallel to the screen; with Shift it rotates. A fixed instance does not move — release it from the context menu. With mates an instance moves only as they allow: a part that can slide only slides (a pin in a hole slides along the axis wherever you move the mouse); turn it with Shift or with the circular arrow of the manipulator.
- **Mates** — the “Mate” button on the “Assembly” tab: click two objects in the view (faces, edges, vertices, base planes, and also points, lines and centerlines, circles of an assembly sketch; an assembly sketch in the tree — its plane) — the chosen ones are highlighted and the panel tells what is chosen (“Part1 <1>: planar face”); clicking an object again deselects it. Two objects of one part cannot be mated — the panel says so and ✓ is unavailable; objects of a copy of an instance pattern can be mated: the copy and its source stay where they are, the other part moves; a connection fastener is not mated. Ellipses, ellipse arcs and splines of sketches — of the assembly, of parts and of nested subassemblies — can be supports too. Mates can also be set in the exploded view: they belong to the assembled assembly (a lock remembers the assembled placement). Pick a type — coincident, concentric (offered automatically for two cylinders), distance, angle, parallel, perpendicular, tangent, lock; enter the value for distance and angle (a distance can also be set between the axes of two cylinders); a mate does not impose a side — the part stays on the side it stands now, and the “Unfold” button (shown when the pair has a side; mates with a point have none) turns the part over to the other side keeping the other mates. The part moves into place at once, before ✓: changing the type, the value or “Unfold” shows the new placement right away, and a status line under the fields tells the mate error or how many degrees of freedom are left; ✗ or Esc puts everything back. If the parts can still move after this mate, the **“OK / Next”** button under the fields saves the mate and starts the next one for the same pair of parts at once. An angle of 0° or 180° works as parallel; a third mate added to "concentric + coincident end faces" (perpendicular, angle, parallel or coincident faces along the axis) removes the last rotation and is not marked redundant. **Inserting a part into an assembly that already has parts opens mating for it at once:** create mates one after another (✓) until the part is fully defined (the mode then closes by itself) or until you press Esc. Mates are shown in the tree under an instance — the one of the mated instances inserted last: double-click or “Edit” edits it (type, value and the objects themselves can be changed), the menu turns over (“Unfold” — the part goes to the other side), suppresses, renames, deletes. Conflicting mates are marked ⓧ (the assembly stays intact), redundant ones ⚠. An instance that can still move is marked “(−)”. When a part is edited, mates stay on the same faces. **An assembly sketch as a layout:** draw a sketch with centerlines and points in the assembly and mate parts to them (e.g. a shaft axis — concentric with a centerline of the sketch, an end face — coincident with a point); editing the sketch dimensions moves the mated parts.
- **Assembly tree** — the instances; an inserted assembly shows its own instances inside. The eye at the right hides an instance. Context menu: open part, rename, fix/release, hide, suppress, “Transparent”, delete. Double-click opens the part for editing; the notification offers “Back to assembly”.
- **Transparency** — per instance (context menu) or for the whole part (the “Transparent in assemblies” check box in the part properties). You can click through a transparent part onto the parts behind it.
- **From another file** — “Insert ▾ → From file…” (save the assembly first — the path is stored relative to its folder; until the document is saved the item is unavailable): pick a file, then a part or assembly in it. “Open part” on such an instance opens that file in a separate window. If the file changed (for example, you edited and saved the part), one notification “Update links from: …” appears — the “Update” button rebuilds all such instances; the same is File → “Update references”. A missing file is an instance error with the path; the rest of the assembly stays intact. A **FreeCAD file** (`.FCStd`, choose the “FreeCAD” file type in the dialog) is inserted the same way, but the object — with its parts — is **copied into the project** (not referenced): from then on it is yours and the FreeCAD file is no longer needed; the exchange report window opens after the insertion, and undo (Ctrl+Z) removes everything inserted.
- **Copying between projects** — in the context menu of an object in the tree (part, body, assembly, drawing) choose
  “Copy”, open another project (in this window or in another program window) and choose “Paste”
   in the menu of any object or of an empty place of the tree. For an assembly or a drawing the program asks:
  “Copy all dependencies into the project” — its parts and subassemblies are
  copied along (identical ones already in the project are not duplicated), mates and dimensions are kept; “Insert as links” — only the assembly (drawing) itself is copied, its parts stay in the source file and are
  referenced (both projects must be saved). A clashing name gets “(2)”. One undo removes the paste.
- **Copy here** — “Make local copy” in the menu of an instance of a part or assembly from another file (and of a
  drawing base view whose model is in another file): the object is copied into the project, the instance (view)
  refers to the copy, mates and dimensions stay in place.
  “Make local copy with files” (of an instance) does the same and also copies the parts and subassemblies of other
  files inside the copy, at any depth: no reference to another file is left in the project. One undo reverts it.
- **Export to a new document…** — an item of the menu of an object in the tree (part, body, assembly, drawing): the
  selected objects (this object; in the menu of an object group — all objects of the group) with everything they depend on go
  into a new file that you choose in the save window. The parts and subassemblies of assemblies, the used variables,
  the library parts, the materials and the drawings of the selection (all of whose views show the selected objects)
  go along, and parts and assemblies **from other files** are copied in — the new file opens and rebuilds without the
  source project, even on another computer. The current project does not change. The notification tells how many
  objects were exported and how many of them were copied from other files.
- **Replace with** — “Replace with” in the menu of an instance (and of a drawing base view): choose an object of this
  project or “From file” — an object of another project (referenced, not copied). The list holds the same objects as
  “Insert ▾”: parts, bodies and assemblies except the assembly itself and those containing it; a file without parts and
  assemblies gives a message about it. If it is another version
  of the same part, mates and dimensions to its faces are kept; mates whose face is missing in the new part are not
  deleted but marked with the ⓧ error and the hint “object not found” — fix or delete them.
- **Assembly section** — the “Section” button on the Assembly tab: an assembly plane, a planar face of any part or an assembly sketch (a stepped section or a closed contour — for example, a rectangle cutting away a quarter of the assembly), offset, “Flip”; in the “Do not cut” list tick the parts that must stay whole (fasteners, for example); the list also has the single copies of instance patterns and the fasteners of connections, and an excluded source instance of a pattern excludes its copies too; a click on a row sets and clears its tick — as in every list with ticks. Cut faces are filled with the color of their parts.
- **Assembly planes, axes and sketches** — the “Sketch”, “plane” and “axis” buttons on the Assembly tab work as in a part; they can be based on the assembly origin planes and on faces, edges and vertices of any part. They are listed in the assembly tree after the mates; the assembly “Basis” is at the top of the tree. An assembly sketch can drive a stepped section. Parts can be mated to an assembly plane or axis if it is built from the assembly origin geometry (not from parts): click it in the view while picking mate objects (pin it visible with the eye in the tree).
- **Part in the context of an assembly** — “Insert ▾ → New part in context” creates a part right in the assembly, and “Edit in context” in an instance's menu opens a part that is already inserted. The other parts of the assembly are shown semi-transparent gray: you can put a sketch on their faces, project their edges and snap to them (for example, make a circle concentric with a hole of the neighboring part), and pick their face or edge as the “Up to” end of an extrusion; reference planes, axes and points take them too. Other fields (fillet, chamfer, hole, pattern and so on) do not take the neighboring parts: a click on them picks nothing, and the status bar asks for an object of your own part; a face or edge of a neighboring part selected before the command does not go into the field either, with the same hint. The part follows them: if the hole in the neighboring part moves, your part is rebuilt. Such a part is marked “ →” in the tree, its features with references show “→” on the right. The part's tree menu has “Freeze references” (the part no longer follows its neighbors, marked “ →*”; “Unfreeze” resumes following) and “Break references”. Parts from other files are not offered for references; if the references of two parts would form a loop, the program does not let you create such a reference. To go back to the assembly use “Back to assembly” in the notification or, once the notification is closed, “Exit in-context editing” in the part's tree menu. Opening another part in context leaves the context of the previous one (if it has no references yet, it stops being a part in context).
- **Instance properties** — “Properties” in an instance's menu, or the “Properties” button on the Assembly tab when an instance is selected in the tree: instance name, inserted object, the part's designation, material and mass (read-only), the “Fixed”, “Hidden”, “Suppressed”, “Transparent” boxes, the **instance color** (swatches, “By part”, the `#RRGGBB` field and “…” — as “Part color”; the color is stored in the assembly and the part itself does not change, so two instances of one part can have different colors; library parts too), the **instance appearance** (the same block as the part's “Appearance”: it is stored in the assembly, the part and its other instances do not change, “— none —” brings back the part's appearance; so one part can be, say, painted in one place of the assembly and zinc-plated in another — in 3D, on the drawing render and in glTF) and the “Open object” button. Every change can be undone with Ctrl+Z. With no instance selected, the button shows the assembly properties.
- **Interferences** — the “Interference” button on the “Assembly” tab: a list of part pairs that overlap, with the volume of the common part; the selected pair is highlighted in red. Touching faces do not count, and neither do threads: a bolt and a nut of the same size (a stud or a screw in a threaded hole) do not interfere in the thread zone, while a nut put off the axis or beyond the thread does. If there are none, the notification says “No interference”. On a large assembly the check runs in the background: the window answers, a stripe runs at the top, and the list appears when the check ends.
- **Clearances** — the “Clearances” button on the “Assembly” tab next to “Interference”: a panel with the “Clearance, mm” field (1 at first) and a list of part pairs closer than this clearance, with the distance between them. The selected pair is highlighted, and a red line shows where the parts come closest. Touching parts have the distance 0; overlapping parts and thread pairs (a bolt with a nut) are not listed here — the former are in “Interference”. For another clearance, type it in the field and press Enter. If there are no pairs, the line under the list says “No pairs closer than … mm”.
- **Contents and mass** — the instance tooltip in the tree: name, designation, material, mass. “Properties” on the Assembly tab — mass, center of mass and moments of inertia of the whole assembly (parts without a material are reported).
- Editing a part shows up at once in all its instances. Deleting an inserted part shows a warning, and its instances show an error ⓧ; the document stays intact. Renaming a part also renames its instances that have default names.
- **Assembly cut and hole** — the “Cut” button on the “Assembly” tab (after
  “Sketch”, “Plane”, “Axis”) and the “Hole” item of the arrow menu of the “Connection ▾” button: machining "in place" after assembly or welding. The cut and the hole exist **only in the
  assembly** — the part documents do not change (a part opened alone has none of them). “Cut” opens the “Assembly cut” panel — like extrude, but always a cut: “Profiles” — an assembly sketch (the “Sketch”
  button of the “Assembly” tab, e.g. on an instance face), end “Blind”, “Symmetric”, “Through all” or “Through all both sides”, depth, reverse direction. “Hole” opens the
  “Assembly hole” panel — like a part hole (points of an assembly sketch, type, size, end); e.g. a
  “Through all” hole through a stack of plates gives a clearance hole from the table in each of them. No
  sketch is needed beforehand: while the “Position” field is empty it says “put a point where the hole will be” — click a part face in the view where the hole should be: the program
  creates a sketch on that face with the point itself; every further click adds one more point (you can open the sketch
  later and dimension the points). The “Where to cut” row — “In assembly” or “In parts”: then the pierced parts get the hole as their own driven feature (marked with the assembly
  hole, edited only through it) and have it even when opened alone; when a part moves in the assembly its hole follows
  the assembly (the parts are updated when you leave the assembly or save the document). Both
  panels have an “Instances” list: the checked instances (a subassembly — all its parts); nothing checked —
  all the tool touches. In the assembly tree the features come after the instances (“Cut1”, “Hole1”); they are
  edited, suppressed, deleted and rolled back with the marker like part features. The cut is shown in the view, on the
  assembly drawing (dimensions can go to its faces), in sections, interference and the assembly mass; the specification
  does not change. Mates are solved before the assembly features, so you cannot mate to a face of an assembly cut. A
  “Tapped” hole in an assembly does not create a thread.
  **Revolve cut** (the button after “Cut”) — the same for a revolve: the “Assembly revolve cut” panel with a profile from
  an assembly sketch, an axis (the “X/Y/Z” axis in the tree, a centerline or a line of the sketch, a reference axis) and
  an angle; the “Instances” list — as above.
  **Feature pattern** (the button after “Revolve cut”) repeats the assembly cuts and holes: click them in the tree, set
  the direction (an axis or an edge), the count and the spacing — as in a part pattern; the copies cut the same instances.
- **Instance pattern** — the “Pattern” button on the “Assembly” tab repeats a part (an instance) of
  the assembly. Press the “Instance” button in the panel and click the part in the view (or select the
  instance in the tree before the command), then choose “Type”:
  - “Linear” — click “Direction”: an edge or axis of a part, the “X/Y/Z” axis in the tree, a
    line or centerline of an assembly sketch (a planar face — by its normal); set “Count”
    and “Spacing”;
  - “Circular” — “Axis” (a cylinder axis, an edge, “Y axis” in the tree, a centerline of an
    assembly sketch), “Count” and “Angle”;
  - “By part pattern” — click the part whose holes are made by a pattern and choose “Part pattern”: the copies go into the copies of the holes (mate the source instance to the original hole);
  - “Mirror” — click “Plane” (an assembly plane in the tree, a reference plane or a planar face): the copy is the same
    part in the mirrored place (an exact mirror for a symmetric part); a subassembly is mirrored part by part; the
    “Mirrored part” box puts a new mirrored (“left”) part instead of the same one: its body is the exact mirror image of
    the source, and the specification lists it in its own row “<name> (mirrored)” right after the source, without a
    designation (give it one yourself); standard items stay the same;
  - “By sketch points” — choose an assembly “Sketch” with points: the copies go to every point but the first (the
    source instance stands at the first one, the copies are moved by the distance from it to each point); a point
    added — a copy added.

  The “Skip” field — the labels of the copies that must not be there, separated by commas (the label is shown in the
  copy name in square brackets: “[2]”, “[1_2]”, for the pattern by points — the point code). **A pattern of a
  pattern:** while the “Instance” field is active click the node of another pattern in the tree — the source instance
  is repeated together with all copies of that pattern (e.g. a mirror of a circular pattern).

  The “Flip” button flips the side. Count, spacing and angle are expressions (variables can be used). The source
  instance is mated as usual; the copies have no mates of their own and follow it and the pattern parameters. The tree
  shows the “Instance pattern 1” node with the copies inside (“Pin <1> [1]”, “Pin <1> [2]”…):
  “Edit”, “Suppress”, “Rename”, “Delete” (the copies go with the
  pattern). The bill of materials counts the copies in the part quantity. Not yet available: a second direction in the
  panel, mates to the copies, a separate “left” mirrored part.
- **Free-degree manipulator** — select an instance that can still move (in the tree or by clicking its face): an icon
  with arrows and a circular arrow appears at the center of the part. Drag it with the mouse — the part moves where you
  pull, but only as its mates allow: a part that can slide only slides (a rod on a single concentric mate — along the
  axis, a part with a single plane coincidence — on the plane; the neighbouring parts stay, the parts held only by it go
  with it); if moving is forbidden it turns (a pin in a hole held by its end face spins about its axis; a part on a lever
  turns together with the lever). Pull the center —
  freely; an arrow — only along it; the circular arrow — a turn about the axis pointing at you (within the mates). A plain
  drag of a part with the mouse (without the icon) works the same: the mated parts follow it. Releasing is one
  action, undone by Ctrl+Z. A subassembly moves the same way — as a whole (select it in the tree or click any of its
  parts). While the “Mate” panel is open, the icon is at the part being mated: you can move it along the mates
  already created without closing the panel and without losing the chosen objects.
- **Several parts at once** — select them with a box (press the mouse button on an empty place of the view and drag:
  left to right picks the parts entirely inside the box, right to left — the parts it touches; with Ctrl — add to the
  selection) or click the parts with Ctrl held. The group gets one common icon with arrows and a circular arrow at its
  center: the group moves and turns as one whole (in the exploded view too), releasing is one action, undone by one
  Ctrl+Z. Mates to parts outside the group are satisfied after the release. If the group has a fixed or fully defined
  part, there is no icon. **In the exploded view** the group can also take the fasteners of the connection wizard
  (bolts, nuts, washers): the box picks each bolt, nut and washer separately, like a part; Ctrl+click — on a fastener in
  the view or on its row under the connection in the tree. A group of parts and fasteners moves together, and the
  fasteners stay where they were moved (saved in the file).
- **Add mate** — the “Add mate” item of an instance's context menu in the tree: opens mating for
  this part (as after an insertion). A fixed or fully defined part has no such item. The “Mate” button is
  on the ribbon right after “Insert”.
- **Deleting a part** from an assembly deletes everything attached to it as well: its mates (also the ones shown under
  other parts), weld seams and bolted joints with it (together with the fasteners). Assembly cuts and holes stay — with
  a lost-reference error. Deleting several selected parts is one action; Ctrl+Z brings everything back.
- **Order of parts** in the assembly tree can be changed by dragging a part or subassembly node. A mated part cannot go
  above the part it is mated to (nor a base below the parts mated to it): at such a place the cursor shows "forbidden"
  and a tooltip names the mate in the way. The placements do not change; Ctrl+Z returns the order.
- **Mates with the parts' construction:** while the “Mate” panel is open, the tree shows a “Construction” group under each part (below its mates) with its “Front”, “Top”, “Right”
  planes, axes, origin, reference planes and axes, pitch cylinders of gear rims and sketch planes; once the panel is closed the groups are gone. The
  planes have an eye, closed by default: open it (or hover over the row) and the plane appears in the view, where it can
  be clicked. The panel's “Part sketches” checkbox shows the points, lines and centerlines of the parts'
  sketches in the view. Pick all of these as mate objects like faces: for example, a face coincident with the “Right” plane of a part, concentric with a centerline of a part sketch, or a sketch point (even off the body)
  coincident with a face. Editing the part re-solves the mate.
- **“Align coordinate systems”:** if the parts (or the assembly) have coordinate systems (the “Axis ▾” button —
  “Coordinate system”), pick the system of one part in its “Construction” group, then the system of another part (or the
  origin of an assembly system in the view) — the type “Align coordinate systems” is set by itself: the part is placed so
  that the origins and the X, Y, Z axes of the systems coincide, however it was turned before. The mate removes all six
  degrees of freedom. If the system is deleted, the mate reports a lost object.
- **Distance and angle tolerance:** to the right of the “Value” field of a “Distance” and an “Angle” there is a tolerance
  field: deviations “±0.1”, “+0.1/−0.05” (for an angle — in degrees and minutes, “±30′”). An assembly dimension is kept by
  machining the parts, so an ISO class (h6, H7) is not accepted here. Empty — no tolerance; the tolerance does not move
  the parts.
- **“Distance” and “Tangent” — between any surfaces:** a distance is the shortest one between the objects: from a point,
  a line, a plane to a cylinder, a cone, a ball, a torus, a circle; between cylinders and balls — the gap between the
  surfaces (a new mate measures from the surface of a body of revolution). Tangent is the same
  distance 0: a plane with a cylinder, a ball, a cone, a torus; cylinders and balls with each other — outside or inside.
  The side (which side of the plane, outside or inside) is remembered in the mate and changed by “⇅ Flip” — a new value
  or new variables do not make the part jump to the other side. So does a distance between two planes: the part stays
  on the side of the plane where it stands, and “⇅ Flip” turns it over to the other side. Pairs of axes, lines and cylinders have the check box
  **“Do not make parallel”**: off by default — the axes become parallel; on — the shortest distance between skew axes.
  A tangent of a ball and a cone has the choice **“Contact”**: “Along a circle (in the seat)” — the ball sits in the
  conical seat on its axis, “In a point” — it touches the cone in one point.
- **Mates with faces and edges of free form** (a spline, an ellipse, a loft, a sweep, a surface of revolution of a
  spline or an ellipse, an imported surface): “Distance” is the shortest one between the face and a plane, a point, a
  line, a ball, a cylinder or another such face (the side — which side of the face, “⇅ Flip” — the other one);
  “Tangent” — the face touches a ball, a plane, a cylinder or another face in one point; “Coincident” — a point on such a
  face or on such an edge. The contact point slides over the surface while the part moves and may leave the edge of the
  face — the surface is taken as extended. A surface of revolution has an axis: concentric and angle use it. Faces
  without an axis (a spline, a loft) have no concentric, angle, parallel or perpendicular — such a mate gets the error
  “object … is not suitable for this type”.
- **The axis, centre and apex of a face:** with the “Mate” panel open, hover over a cylindrical or conical face, a torus
  or a surface of revolution — the view shows its axis dash-dotted and a round handle on it; a click on the handle picks
  the axis (“face axis” in the “Objects” field), a click beside it — the face itself. A ball has a centre handle, a cone
  also an apex handle. The same axes are in the tree: the collapsed subgroup “Face axes” in the instance's
  “Construction” group, one row per axis (“Axis: cylinder Ø8”; coaxial steps of a stepped shaft — one row); hover over a
  row to see the axis in the view.
- **Panel hints and settings:** under “Objects” the panel tells how each object is read (“Part1 <1>: cylinder surface
  Ø12”, “…: cylinder axis Ø12”, “…: plane”) and how many degrees of freedom the mate removes. “Coincident” and
  “Distance” offer “From the axis” / “From the surface” for a body of revolution (a ball — “From the centre”, a circle —
  “From the circle”): a new mate takes the surface where it can, so the mate stays right when the diameter changes. All
  settings are rows under the type in one order. The “Flip” button is captioned by its meaning: “⇅ Other side” (the side
  of a plane), “⇅ Inside / outside” (cylinders, balls). If the pair cannot be mated so, the panel says “plane and
  cylinder axis Ø12: choose “Coincident”, “Tangent” or …”. The type follows the pair: two faces of revolution —
  concentric; a surface and a plane, two balls, a ball and a cylinder — tangent; a point and a surface — coincident.
- **The mate type follows the pair:** if “Coincident” is impossible for the chosen objects (for example,
  because of the mates already made) while “Parallel” is possible, the type switches by itself and the
  reason is shown under the fields. If parallel is impossible too, “Distance” or “angle” with the
  current value is set — the parts stay where they are. Choose a type in the list yourself — it is not changed any more.
- **Movable subassembly** — if the parts inside a subassembly are not fully fixed by its mates (for example, a hinge: a
  pin and a lever on it), every instance of it in an assembly has its own placement of those parts. A click on the
  subassembly — the manipulator moves it as a whole; a second click on a part of the already selected subassembly (or
  selecting the nested part in the tree) — the manipulator of that part: the lever turns about the pin in this instance
  only, the other instances and the subassembly itself (opened separately) do not change. Mates of the assembly may also
  reference parts of the subassembly — they turn its movable parts. The placements are saved in the assembly file. A
  fully determined subassembly moves only as a whole. A movable part can be dragged with the mouse too: in a fixed
  subassembly (or once the subassembly is selected) pressing on the lever and moving turns the lever, otherwise the
  whole subassembly moves. “Flip” and the hints of the “Mate” panel (“Degrees of freedom”, “OK / Next”) refer to the part
  itself. In the exploded view the parts of a subassembly do not move separately — the subassembly moves as a whole.
- **A subassembly looks as when opened by itself:** its welds, reference axes and planes and visible sketches (at any
  nesting depth) are shown in the assembly in place and move with the subassembly. In the “Mate” panel
  their axes, planes (when shown), sketch points, lines and circles can be clicked in the view and used to mate the
  assembly's parts; ellipses and splines of the subassembly's sketches are shown too.
- **Exploded view** — the “Exploded view” toggle on the “Assembly” tab: the parts move apart
  automatically — from the assembly center along their mates (a bolt leaves its hole along the axis). In this mode the
  parts can be pulled apart with the mouse (along the remaining mates — e.g. a bolt slides along the hole axis), and the
  mode's mates can be suppressed or enabled in the tree; the working placements and mates do not change. Pressing the
  button again assembles, the next press brings back exactly your exploded view; it is saved in the file. “Explode again” — the automatic explosion anew. The parts
  are only moved apart, never turned; the transition to the exploded view and back is smooth. Mates belong to the
  assembled state: in the exploded view their icons do not change and no warnings such as “redundant”
  appear. **On a drawing:** in the view properties of an assembly view
  set “Assembly” to “Exploded”; such a view shows the exploded view and follows its editing (model
  dimensions are not placed on it). **Fasteners** (library bolts, screws, nuts, washers, studs and the fasteners of
  standard connections) move apart by their own rule: a bolt comes out along its axis entirely above the bearing face of
  its head and 2 of its diameters more, a nut and a washer move 2 diameters away from their face (and do not overlap each
  other); a fastener moves together with the part it bears on. You can drag it with the mouse by itself — then it stays
  where you left it and no longer follows the part (“Explode again” restores the rule). Weld seams are
  not shown on the exploded view (they reappear once the assembly is assembled again). Dragging in the exploded view starts from where the part stands
  — it does not jump to its assembled place. Library parts (bearings, eyebolts and the others, except fasteners) are
  exploded and dragged with the mouse just like your own parts. A part inserted and mated after the exploded view was
  saved is exploded automatically too the next time the exploded view is shown, and its mates do not hold it to the
  neighboring part. In a file saved by an earlier version of the program such a part could stay “glued” to its
  neighbor — then choose “Explode again” once.
  **Several exploded views:** the arrow menu of the “Exploded view” button lists the views of the assembly (the checked
  one is the current one; a click on another shows it), “New exploded view” (its own placements from scratch) and
  “Delete exploded view” (the current one; the first remaining one is shown). Each view has its own placements of the
  parts and its own suppressed mates. A copy of an instance pattern can be dragged in the exploded view apart from the
  other copies; a fastener bearing on the copy moves with it. **Explode lines** (an item of the same menu) — thin
  dash-dot lines from the assembled place of each moved part to its exploded one; shown on the model and on the drawing
  views that chose this view. On a drawing, in the properties of an assembly view with “Assembly: Exploded”, the field
  “Exploded view” chooses the view shown (none chosen or deleted — the first one).
- **Welds** — the “Weld” button on the “Assembly” tab (after “Mate”; available when the assembly
  has at least two instances). A weld is a GOST 2.312 symbol; it does not change the part geometry. Press “Weld” and
  click the **faces of the parts to be welded** — e.g. the side face of the web and the top face of the base of a tee,
  or the end face of a sleeve and the cylinder of a pipe (a second click removes a face): the weld line — where the parts
  touch — is found by itself, no edge needs to be picked (clicking edges still works — the former way). Fill in the panel
  and press ✓:
  - “Standard” — GOST 5264-80 (manual arc welding), GOST 14771-76 (gas-shielded), GOST 8713-79 (submerged arc),
    GOST 11534-75 and GOST 23518-79 (joints at acute and obtuse angles) or GOST ISO 9692-1-2016 (types of joint
    preparation, numbers like “1.3”); “Type” — e.g. “T1 — tee, no bevel, one-sided” (butt types are C…, corner — U…,
    tee — T…, lap — N…); “Process” — for standards with welding processes (GOST 14771-76 and 23518-79 — IN, INp, IP, UP;
    GOST 8713-79 — AF, AFf, MF…; GOST ISO 9692-1 — process numbers 111, 135, 141…);
  - “Leg”, “Side” — “Arrow side” or “Other side”;
  - check boxes “All around”, “Open line” (a half circle at the bend; one excludes the other), “Field weld”, “Remove reinforcement”,
    “Smooth transition”, “Intermittent” (then “Segment length”, “Pitch” and
    “Arrangement”: “Chain” or “Staggered”);
  - for a two-sided type (T3, C7…) — the check box “Reverse side — other parameters”: if the weld differs on the other
    side, set the “Reverse side leg” and its “Remove reinforcement”, “Smooth transition”; on the drawing the arrow side
    parameters are above the shelf, the other side ones below it;
  - the “Designation” line shows the text at once, e.g. “GOST 5264-80-T3-⊿6-50Z100” (with a different reverse side —
    “GOST 5264-80-T3-⊿6 | ⊿4⌒”: after the bar — the reverse side).

  **Weld spots** (resistance spot and projection welding, GOST 15878-79): choose the “Standard” “GOST 15878-79” and
  the “Type” “Kt” (spot) or “Kr” (projection). Instead of faces the panel asks for **vertices**: click the vertices of the
  parts where the spots are (a second click removes a spot; a face or an edge is not taken — “Required: a vertex”); the
  “Spots” line shows their count. Instead of the “Leg” — the “Spot diameter” (the design diameter of the weld nugget, 5
  by default); spots have no “All around”, “Open line”, “Intermittent” check boxes. The designation is e.g.
  “GOST 15878-79-Kt-5”. In 3D each spot is shown as a red ball of that diameter (it counts in the deposited metal mass);
  on the drawing a visible spot is drawn as a “+” sign, a hidden one is not drawn, the leader with the designation starts
  at the first visible spot.

  **Spots along a line and seam welding.** A spot type has the “Spots” switch: “Single” (by vertices, as above) or
  “Along a line” — then faces or edges are picked as for an ordinary weld and the “Spot pitch” (20 by default) and the
  “Row arrangement” (chain or staggered) are set: the spots are placed along the weld line with that pitch, centred on
  each of its pieces; the designation is “GOST 15878-79-Kt-5/20” (staggered — “…-5Z20”). The type “Ksh” is resistance
  seam welding: a weld by faces or edges with the “Fused zone width” instead of the leg (in 3D — a red strand of that
  width). The “Joint group” (A or B, GOST 15878-79) selects the table of the smallest sizes: when the spot diameter, the
  fused zone width or the spot pitch is below the smallest one for the part thickness, the weld in the tree gets a ⚠ icon
  and a tooltip with the smallest size (the weld is still built).

  **Weld body shape.** For butt welds with bevelled edges (e.g. S8, S17) the weld body in 3D and on drawing sections fills
  the groove: a triangle to the depth of the part (two-sided — half from each side) plus the reinforcement bead. A
  two-sided weld on a tube wall builds its second side along the bore.

  **Deposited metal on the drawing.** On an assembly drawing the check box “Deposited metal mass in the technical
  requirements” adds the item “Deposited metal mass … kg.”; in the menu of an assembly view “Weld list” places a table:
  the number, name, designation, length and deposited metal mass of each weld and the total (weld spots and resistance
  seam welds are not in it — they have no filler metal). The table is recalculated on every change of the welds and parts.

  **Welds by frame nodes:** in the frame menu in the tree — “Welds by nodes…”: the same “Weld” panel opens without
  picking faces (the “Nodes” line says how many nodes of two members the frame has); set the type and the leg and press
  ✓ — every node gets a weld along the contact contour (a miter corner — on the ends of both members, a butt — on the end
  of the trimmed member against the through one). Nodes where the members do not touch (a gap) or that already have the
  weld are skipped; one step undoes it.
  On a large frame the welds are searched in the background: the window answers, a stripe runs at the top, and the welds
  appear when the search ends.

  A weld is shown in 3D as the **weld body** — the red deposited metal: a "triangle sausage" with the weld leg along
  the line for corner and tee welds, a bead for butt welds; for a two-sided type (T3, C7…) — on both sides of the part (the
  other side with its own leg, the sections of a staggered intermittent weld offset). The weld body is shaded and hidden by parts in front of it
  like an ordinary part (a weld is not seen through parts); there are no separate weld lines; the body follows the
  parts. A click on the weld body selects the weld, Delete deletes it (the body is only shown: it is not in
  the mass, the specification or the drawing). In the tree — the “Welds” node (“Weld 1”, “Weld 2”…): double-click or “Edit” — edit, “Rename”, “Delete”. On the **assembly drawing** welds are placed by the “Place all additional information” button (only the assembly's own welds; the same button places its technical requirement symbols, section 6c):
  the visible part as a thick line, the hidden part dashed, the designation with a leader and shelf once per drawing
  (the leader with a one-sided arrow from the weld image; if the weld is hidden on that view, the leader goes from the
  dashed line and the text is below the shelf, as for the other side; “Side: other side” — also below
  the shelf; all around — a circle, field weld — a flag at the bend; the text — standard, type, process, the leg sign and
  the leg, intermittence, auxiliary signs). If the assembly has several identical welds, turn on the drawing check box
“Identical welds by one designation” (the “Drawing and sheet” block): the full designation stays at one weld, its leader
gets the number and the count (“№1 ×3”), the other identical welds get only the number “№1” on the shelf (GOST 2.312).
If an edge or a face is gone (the part changed, the instance was deleted) or
  the chosen faces do not touch, the weld gets an ⓧ error. Not yet available: spot welds,
  ISO 2553 symbols, welds on sections and detail views, welds in the specification.

**Isolate** — an item of the context menu of an instance in the tree (and of the view menu by Space): only the selected instances stay in the 3D view — a subassembly shows its parts, the rest is not drawn and not picked. The visibility of the document does not change, there is no undo step. Exit — the «Exit isolation» button in the top left corner of the view, Esc or going to another document. «Extract to subassembly» and «Dissolve subassembly» — section 6.

## 6b. Drawings

A drawing is built from the 3D model: you can set up its sheets, place views of a part or an assembly, sections and detail views, add dimensions, fill in the title block and export a sheet to PDF, SVG and DXF.

- **New drawing** — the “New drawing” button above the ribbon. A drawing is an object of the file, like a part or an assembly; it is created with one A3 landscape sheet at scale 1:1 (the standard and the projection method come from the program settings). While a drawing is active, the sheet is shown instead of the 3D view and the “Drawing” tab is open. With its first view the drawing “Drawing1” is named after the model by itself — “Drawing Shaft” (with a number if the name is taken); a name you set by renaming is not changed any more.
- **Sheet:** format (A5…A0 and the GOST 2.301 extra formats; A5 of a GOST drawing is landscape only, otherwise the title block does not fit), orientation and scale — in the top block “Drawing and sheet” of the panel to the right of the sheet (it is open from the start; the “Edit title block data” button hides and shows it, double-clicking the drawing in the tree shows it too); pick the scale from the GOST 2.302 series or type your own (“1:3”). The mouse wheel zooms at the cursor, the middle button pans the sheet.
- **Sheets of a drawing:** “New sheet” — in the arrow menu of the “Edit title block data” button on the “Drawing” tab; sheets are listed in the tree under the drawing, clicking a sheet shows it; delete a sheet from its context menu (the last sheet cannot be deleted).
- **Base view:** “view” on the “Drawing” tab — choose a part, a body or an assembly, then click on the sheet where the view goes. The view is built from the 3D model with exact hidden line removal: visible edges are drawn with the thick line. The orientation (front, back, top, bottom, left, right, isometric) and the view scale (“From sheet” — as the sheet, or your own) are changed in the “view” block of the panel on the right while the view is selected.
- **3 views:** “3 views” on the “Drawing” tab — choose a model and click on the sheet: the main view, the top view and the left view (the right view with third angle) appear with gaps for dimensions. The views are placed inside the frame clear of the title block: click near an edge and they move into the sheet. On a new drawing, until you change the sheet scale, the scale goes down the standard series (1:2, 1:2.5, 1:4…) by itself so that a large part fits; a scale you have chosen is never changed. They are ordinary views: each can be moved, changed or deleted; one undo removes all three. A model of another file — the last item “From file” in “3 views” and “view”: choose the file (the drawing must be saved, otherwise the item is unavailable), then click on the sheet.
- **Projected views** (ESKD, first-angle projection): select a view and press “Views ▾” → “Projected view” (or press the button and then click the parent view), then click to one side of it: below — top view, above — bottom view, to the right — left view, to the left — right view (for an ISO drawing with third-angle projection it is the other way round: the top view goes above, the left view to the left). A projected view is always aligned with its parent and moves with it.
- **Working with views:** a click selects a view (a frame is shown), dragging moves it; a main view moves together with all its projected views as one whole, while a projected view moves alone and only along its line of alignment with the main view (the main view stays). Right-click a view on the sheet or in the tree — “Hidden lines”, “Tangent edges”, “Delete” (together with the projected views made from it). Esc cancels placing a view or clears the selection.
- **Section** (GOST 2.305): select a view and press “Section” on the “Drawing” tab (or press the button and then click the view), then click the two points of the cutting line — draw it across the picture (the section is taken from the view the line is drawn over, even if another view was selected before), the line strokes go beyond its ends; with the third click choose where the section goes: the viewing direction (arrows) points that way, and the section is placed in projection with the view. The section shows the cut area hatched by the part material (GOST 2.306): metal — lines at 45°, non-metals (plastics, rubber) — a grid, wood — rings, stone, glass and liquids — strokes, and a custom material can also take ceramics, concrete, ground, mesh or backfill (GOST 2.306, table 1); a part without a material — as metal, a custom material — by the hatching chosen for it; narrow sections (thinner than 2 mm on the sheet, such as the wall of a sheet metal part) are blackened (GOST 2.306); on an ISO drawing (ISO 128-50) — lines at 45° for any material; the cut faces of model sections on views are hatched the same way, and so are PDF and DXF; the section has the label “A–A” above it, and the view gets the cutting line with arrows and letters. Letters go in the order of the Russian alphabet (skipping the letters that look like digits or are easily confused). In the section's context menu: “Section only” — show only the figure in the cutting plane, “Reverse direction” — look the other way. The cutting line snaps to the view: while you enter it, the axis, circle center, vertex, edge midpoint or edge under the cursor is highlighted; a click on an axis draws the line along the whole axis at once, a click on a point puts the line end there. A snapped line follows the model: after sizes change the section still goes through the same axis or center. If the snap is lost (the element was deleted), the section is built along the old line with a warning. **A straight line with Shift:** hold Shift at the second point and the line from the first point turns to the nearest multiple of 15° (horizontal, vertical, 45° and so on) while its end follows the cursor along that direction; this way a horizontal section never comes out slightly tilted. Release Shift and the line is free again. Shift works the same way at the points of a broken section, the first segment of a stepped one and the second point of a segment and an axis line in “Construction” (there the circle quadrant points that Shift gives still come first). **Snaps like in a sketch:** the points of a section line — straight, stepped and broken — also snap to guides: vertically and horizontally from vertices, centers, edge midpoints and the points of the line already put, and to edge extensions; in a stepped line — to where the next segment passes over a model point or crosses an edge; the hint at the cursor names the snap. With **Ctrl** held there is no snapping. A bound stepped or broken section follows the model too: move the hole and the step of the section moves with it.
- **Stepped section** (GOST 2.305): the “Stepped section” item of the “Sections ▾” button on the “Drawing” tab — select a view (or click it after pressing the button), click the first point of the line, then the next ones: the second click sets the direction of the first segment, after that the segments alternate by themselves — across the first one and along it again (the line keeps right angles wherever you click). Finish the line with Enter on a segment along the first one and click the place of the section — as for an ordinary section. All cutting planes are shown merged into one: the section hatches the cut on every step, and the transition lines between the steps are not drawn; the view gets the section line with strokes at the ends and corners at the bends.
- **Broken section** (GOST 2.305): the “Broken section” button — select a view, click the start of the line, the bend point and the end (the segments may go at any angle), then the place of the section. The part beyond the bend is conventionally turned into the first cutting plane, so the section shows both planes in one line; the view gets the section line with arrows at each end and a corner at the bend.
- **Section designation:** the letter of a section, a detail view or an auxiliary view can be set by hand — the “Letter” field in the view properties (empty — the next letter in order; manual letters are not given to other views). The “Without designation” check box in the context menu of a section removes the section line and the label — the way a section along the symmetry axis aligned with its view is drawn. The same menu has “Without rotation” — an inclined section is drawn along the arrows, not turned to the sheet edges (no “rotated” sign); “Without letters” — the arrows of the section line have no letters and the section has no label (an asymmetric section in a break or a superimposed one); “Superimposed” — the section is drawn right on the view, at the section line, with a thin contour. A rotated auxiliary view has the “Rotation angle” check box that adds the angle to the label, e.g. “A ⟳ 26.6°”. In the view context menu “Half section” joins half a view and half a section: the right half of the image is shown cut, the boundary is a dash-dot axis; for a local section the “Boundary with breaks” check box draws the boundary as a thin line with breaks instead of the wavy one. The viewing direction arrows have filled heads.
- **Local section** (GOST 2.305): the “Local section” item of the “Sections ▾” button — select a view, click around the contour of the area to show cut and press Enter. Then click a point on another view of the same part — the depth of the cut (for example, a hole axis on the top view), or press Enter — the cut goes through the middle of the part. Inside the contour the part is shown cut with hatching, the boundary is a thin line (wavy by GOST). Any view can have local sections — main, projected, a section; a detail view of a view shows its local sections too. The “Smooth local section contour” check box in the context menu makes the contour of the last local section a smooth curve through the clicked points. Remove them with “Remove local sections” in the context menu of the view; undo works as for any action.
- **Broken view** (GOST 2.305): a long part (a shaft, a profile) can be shown shortened. Select a view, press “View break” and click the two edges of the part to remove: when the second click is offset along the view horizontally, the band between them is removed across (vertical break lines), when vertically — a horizontal band. The parts of the view move to each other with a 5 mm gap, the edges are shown with thin wavy break lines (“Zigzag break line” in the context menu of the view). A view can have several breaks; the top or bottom view of a broken main view is broken the same way. Dimensions, marks and item numbers on the view go with their parts, and a dimension across the break shows the true length. Remove the breaks with “Remove breaks” in the context menu of the view.
- **Auxiliary view** (GOST 2.305): an inclined face of a part can be shown without distortion. Select a view on which the face is seen as a line, press “Views ▾” → “Auxiliary view”, click the line of the face (or a straight edge — then the view looks along it) and then the place of the view. The view is aligned along the viewing direction and moves only along it; while it is aligned, the arrow and the letter are not drawn (GOST 2.305 cl. 5.5). In the context menu of the view: “Rotated” — rotate the image to the horizontal, “Without projection alignment” — place the view anywhere; in both cases the original view gets an arrow with a letter and the new view — the same letter above (with the ⟳ sign when rotated). An aligned view also gets the designation when its letter is set by hand. If the face is removed from the model, the view is marked with the “reference lost” error.
- **Local view** (GOST 2.305): the “Local view” item of the “Views ▾” button — select a view, click around the part you need and press Enter: the view shows only what is inside the contour, the boundary is a thin wavy line. Show the whole view again with “Show the whole view” in the context menu.
- **Detail view:** select a view and press “Views ▾” → “Detail view” (or click the view after pressing it), click the center and then a point on the circle — which part of the view to enlarge, and with the third click the place. The detail scale is twice the view's (the nearest one from the GOST 2.302 series); change it in the “view” block of the panel on the right. The view gets a thin circle with a letter on a leader shelf, the detail gets the label “B (2:1)”; lines beyond the circle are cut off. When the center is set with a click on a vertex, a hole center or the middle of an edge (they are highlighted under the cursor), the detail view is bound to it: after a model change the circle moves after the element; if the element is gone, the detail view stays in place with a warning. A dimension on a detail view picks only the lines inside the circle.
- **Center lines and threads** are drawn automatically: axes of holes and shafts seen from the side and center lines of circles seen end-on — thin chain lines extending 3 mm beyond the outline; model threads (the “Thread” feature and tapped holes) per GOST 2.311: a thin line along the minor diameter of an external thread or the major diameter of an internal one, the thread end line, and end-on a 3/4 circle arc. To turn center lines off for a view, clear “Center lines” in the view's context menu. Deleting a view deletes the sections and detail views made from it. Esc cancels entering a section or detail view at any step.
- **Views follow the model:** after you edit a part, its views are rebuilt automatically. If the model is deleted, the view is marked with a red ⓧ in the tree and the tooltip explains why; the drawing itself is kept.
- **Dimensions** (GOST 2.307): the “Dimension” button on the “Drawing” tab turns the dimension mode on (press again or Esc to turn it off). The edge or vertex of a view under the cursor is highlighted. Click an edge, then the place for the dimension line: you get the edge length; the type (horizontal, vertical or aligned) follows where you click. Clicking a second object of the same view before placing gives the distance between them (from the center of a circle; for two circles with a common center, e.g. a tube seen end-on, between the rims: the wall thickness), two non-parallel edges (or an edge and the axis of a cylinder or cone) give an angle: where you click chooses which of the angles between them. A placed angle does not change any more: its label can be dragged, but only within its two (vertically opposite) sectors — elsewhere it stops at the edge of its sector, so the number is always the angle drawn, also after the part is edited. For the other (supplementary) angle of the same pair right-click the dimension, “Supplementary angle”. A circle gives a diameter “Ø”, an arc a radius “R”; for a dimension on an arc the “Type” list of the “Dimension” block offers “Radius”, “Diameter”, “Arc length”, “Central angle”. Only what is drawn on the view is offered: hidden lines — when they are shown, tangent edges — when they are on, on a “Section only” view — only the section; the fillet of a shaft on a side view is an arc, its radius “R” is set with one click. On bodies of revolution (shafts, bushes) circles seen from the side are dimension objects too: a click on such a circle (it looks like a line) gives a diameter “Ø”, two such circles give the distance between them. Outline lines without an edge of their own can be picked too: the side lines of a cylinder or cone (click both and the place — the diameter of a shaft or hole “Ø20”) and the outline of a sphere, and on a section — the cut lines. Curves can be picked too — spline and ellipse edges and the outline of a body of revolution with a spline profile (e.g. a Bezier curve): the dimension goes to the extreme point of the curve along the dimension (the one farther from the second object), so clicks on the upper and lower outline of such a body and a place to the side give its greatest diameter “Ø”, and an edge with a spline give the distance to the “top” of the spline; with a curve the dimension is only horizontal, vertical or perpendicular to the picked edge. The number is the model size in millimetres (the view scale does not change it), 3.5 mm text, arrows and extension lines per GOST (on an ISO drawing — per ISO 129: 30° arrows, a gap at extension lines). If the number does not fit between the arrows, it goes beyond the extension line, and if the arrows do not fit either — onto the shelf of a leader. Dimensions can also be placed on sections and detail views; on a detail view a dimension is clipped by its circle.
- **Baseline, chain and ordinate dimensions** (GOST 2.307): in the arrow menu of the “Dimension ▾” button — “Dimensions from a base”, “Chain of dimensions”, “Ordinate dimensions”. Click the base (a line or a point of a view), then the points and lines to dimension one by one, and click an empty place — the group goes there. From a base — parallel dimension lines 8 mm apart (the smaller dimension nearer to the view); a chain — dimensions one after another on one line (if an overall dimension between the end points of the chain is already there, the last chain dimension gets “*” — for reference); ordinate — numbers on the extension lines from “0” at the base. A group is one object: the “Dimension” panel has the “Add”, “Remove” and “Base” buttons (press one and click a line or a point of the view), “Type” changes the kind of the group, dragging moves the whole group, Delete removes all of it.
- **Working with dimensions:** a click selects a dimension — the “Dimension” block appears in the panel on the right: “Type”, “Point 1” and “Point 2” (for a distance to a circle or an arc: from the center, the near or the far rim point), “Prefix”, “Text”, “Suffix” (the “Prefix”, “Text” and “Suffix” fields have a down arrow at the right: a menu of the GOST 2.307 symbols — diameter ⌀, radius R, square □, arc ⌒, sphere S⌀ and SR, thread M, degree °, minute ′, second ″, ±, ×, slope ⌳, taper ⌲; a click on a symbol inserts it at the cursor — Enter applies), “tolerance” — how to show the tolerance from the model (a fit on the face or a sketch dimension tolerance): field with deviations (“Ø10H7(+0,015)”, the default), hide, field only (“Ø10H7”) or deviations (“Ø10 +0,015”), — the “Broken” check box (the dimension line with one arrow goes past the middle — for half of a symmetric view) and the “Theoretically exact” check box (GOST 2.308: the number in a frame, without limit deviations — a dimension giving the nominal location of a feature with a position, angularity or line/surface profile tolerance). Dragging moves the dimension line; Delete or “Delete” in the context menu removes it. Dimensions are listed in the tree under their views.
- **Model dimensions:** the “Insert all model dimensions” button on the “Drawing” tab puts the dimensions defined in the model onto the sheet views. For a part — all of them: sketch dimensions — on the view where the sketch is seen true to size (if a corner is cut by a fillet or chamfer, the dimension is tied to the neighboring edges), extrusion depth — on a side view, fillet radii (“R3”), chamfers (“2×45°” — only for a 45° chamfer), hole diameters, the revolve angle (also over 180°), arc lengths (“⌒40”) and arc central angles, path length, the distance to the near or far point of a circle, shell thickness, draft angle, linear pattern spacing (“3×20”), plane offset (e.g. between loft sections), the thread designation (“M10” instead of the number; so does a dimension set by hand on a thread circle), the fillet radius of a shaft on a side view (“R2” by the fillet outline); the thread designation, the “3×” of a pattern spacing and the “×45°” of a chamfer follow the model: change the thread, the copy count or the chamfer angle — the text on the drawing changes by itself (in files saved by earlier versions such texts follow the model too); reference sketch dimensions and dimensions of parts from other files are transferred too; on bodies of revolution dimensions from the axis become diameters. Extra dimensions can simply be deleted. Linear dimensions are laid out in rows above and to the left of the view: a chain in one row, smaller dimensions closer to the view. For an assembly — only the dimensions defined in the assembly itself (non-zero “Distance” and “angle” mates) and the overall dimensions of the whole assembly along all three axes as reference ones in parentheses, e.g. “(90)” (the extreme point may also lie on the outline of a cylinder or sphere, on a spline or on the outline of a body of revolution). A part gets overall dimensions in parentheses too — but only where the overall size is not given by another dimension yet: so a body of revolution with a spline profile gets its length and greatest diameter “(Ø50)”, and a box already dimensioned by its sketch gets no extra overall dimensions. Each dimension is placed once per drawing — pressing the button again or other sheets with the same model add no duplicates. They are ordinary drawing dimensions (move, change, delete them). Dimensions that cannot be tied to model edges are skipped.
- **Model dimensions by view:** if a view is selected before pressing “Insert all model dimensions”, the dimensions go onto that view first, and those that cannot be shown on it — onto other views of the same model; with no selection — onto the connected views of each model (and what cannot be shown there — onto other views of the same model, e.g. a second main view), the main view first if there is room on it (a dimension must not leave the frame, enter the title block or cover other views), otherwise onto another view with room. Dimensions are not placed on top of each other: if the place is taken, the dimension moves further from the view (a diameter turns its leader). A dimension already standing on any view of the same model is not repeated on another one. On a shaft with chamfered ends and steps, step lengths and distances to the end faces are tied to the circles of the end faces and steps, and a diameter set from an axis point to the generatrix — to the circle or the outline of the cylinder.
- **Item numbers on an assembly drawing:** on the “Drawing” tab click “Item number” and click a line of a part on a view — the part gets its item number from the assembly specification on a shelf with a leader line ending in a dot on the part (GOST 2.109, GOST 2.316). You can click parts one after another; Esc exits. Drag the shelf of a number with the mouse (for example, to line the numbers up in a column); the leader follows the part, and when the view is moved, rescaled or moved by a change of the projection method the number moves with it — as do the roughness, tolerance, datum and weld designations on that view. The number follows the specification: when the items are renumbered, the number on the drawing changes by itself. Delete removes a number. The dot at the end of the leader sits inside the part — not on a seam or an edge shared with a neighbouring part; you can drag it with the mouse too, but only within that part (dropped off the part, the dot stays where it was and a message appears); if the part moves later and the dot is off it, the dot moves onto the part by itself. If the part is deleted, its item number is deleted with the message “Sheet objects … were deleted” and an “Undo” button; for a suppressed part the number is just not drawn and comes back when the part is enabled again. On an exploded assembly view the number points at the part where it is drawn. The “Item number” and “Parts list” buttons are grey while the sheet has no assembly view; the other view tools are grey on an empty sheet — the button tooltip says what is missing.
- **All item numbers at once:** the context menu of an assembly view has “Place item numbers”: numbers are placed for all parts that have none yet, each on the view where the part shows most (the view of the menu first), the shelves in free places of the sheet without overlapping. The bolt, washers and nut of one joint get separate leaders; one leader with the numbers in a column (allowed by GOST 2.109) — the item “Place item numbers with a common leader for fasteners”. If a part already has its number, “Item number” warns and places a second number of the same item. Running the command again places only the missing ones; a part seen on no view of the sheet gets no number, and the message lists those numbers.
- **All item numbers at once:** the “Place all unplaced item numbers” item of the arrow menu of the “Insert all model dimensions ▾” button gives every assembly part without a number its item number — where “Show undimensioned” shows it in blue (with a view selected — on it, without a selection — on the main view). It is one action — “Undo” removes all the placed numbers at once; if there is nothing to place, the program says so.

![Item number: the button](images/en/ref-asm-drawing-03.png)

![Item number: a click on a part line](images/en/ref-asm-drawing-04.png)

- **Parts list on the sheet:** the “Parts list” button on the “Drawing” tab places the table of the items of the assembly whose view is on this sheet above the title block, with the GOST columns item, designation, name, quantity and note — the same rows as in the specification, fasteners of joints included. The table updates itself when the assembly changes; drag it with the mouse, Delete removes it. The table follows the drawing standard: GOST — the specification columns; ISO and GB — the ISO 7573 parts list (“Part ref.”, “Qty”, “Part number”, “Part name”, “Technical data, designation”, “Remarks”; the header at the bottom next to the title block, the rows numbered upward; standard items in “Technical data, designation”); ANSI — the ASME Y14.34 parts list (“FIND NO.”, “QTY REQD”, “CAGE CODE”, “PART OR IDENTIFYING NO.”, “NOMENCLATURE OR DESCRIPTION”, “NOTES”). The rows are the same in every variant, and standard items are written by the designation standard chosen when they were inserted.

![Parts list: the button](images/en/ref-asm-drawing-05.png)

![The parts list above the title block](images/en/ref-asm-drawing-06.png)

- **Show undimensioned:** the “Show undimensioned” toggle (the icon is a dimension with an eye) on the “Drawing” tab draws in blue everything from the model that is not on the drawing yet: dimensions (with the model tolerances) and annotations — roughness, geometric tolerances, datums, welds. A double click on a blue dimension or annotation places it on the drawing (it becomes an ordinary black one); pressing the button again hides the blue ones. With a view selected the blue items are shown only on it (what “Insert all model dimensions” and “Place all additional information” with that view would place on it), and a double click places them there; Ctrl+click adds another view to the selection (or removes a selected one) — then the blue items are on all selected views, and “Insert all model dimensions” dimensions only the models of the selected views; without a selection annotations go onto views where they do not get in the way of what is already there. On an assembly drawing the item numbers of the parts that have no item number yet are shown in blue too (connection fasteners included): the number comes from the assembly specification, one per part; with a view selected they are on it, without a selection on the main view; a double click on a blue number places it as an ordinary item number. Blue items go neither to PDF nor to print.
- **Flat pattern on a drawing:** a flat pattern view of a sheet metal part (the view's “Sheet metal part” field is “Flat pattern”) has its own dimensions: “Show undimensioned” and “Insert all model dimensions” give the overall sizes of the flat pattern and the position of every bend line from one common base edge on it, not the dimensions of the bent part — even when the bent part is already dimensioned on its views. The bend lines are drawn as thin dash-double-dot lines (GOST 2.109), each with a leader and a shelf “Bend line” (in Russian on a GOST drawing; on an ISO drawing “BEND LINE”) and the direction, angle and radius under the shelf (on ISO “UP 90° R2”). A bend line can be dimensioned by hand like an edge. A cut plan has no dimensions at all: “Show undimensioned” shows nothing there.

![Show undimensioned: the button](images/en/ref-asm-drawing-01.png)

![In blue — item numbers and overall dimensions not on the sheet yet](images/en/ref-asm-drawing-02.png)

- **Dimensions from an axis or a center:** in the dimension mode you can also pick the axis lines of cylinders and cones (side view) and the centers of circles (end view) — whatever a click would pick is highlighted as you hover, and an axis or a center wins over the lines that coincide with it. Click the shaft axis, its side line and a place — the radius; the hole center, an edge and a place — the distance from the center. After the model changes the dimension stays on the same axis or center.
- **Tolerance set in the drawing:** select a dimension and tick “Set in drawing” in its panel; type for example “h6” into “Tolerance field” (or pick a field from the list with the arrow, or deviations “±0.1”, “+0.1/−0.05”) — the tolerance applies only to this drawing dimension, the part tolerance does not change and no longer affects it. Untick it — the model tolerance again. On screen such dimensions (and annotations set in the drawing) are purple; in PDF, SVG, DXF and on paper they have the normal color.
- **Annotations set in the drawing:** the “Roughness” and “Geometric tolerance ▾” buttons of the “Drawing” tab (its arrow menu has “Datum”) — click the line of a surface on a view, set the values in the panel on the right and press ✓: the annotation exists only in this drawing and does not go into the part (purple on screen). A double click on a roughness, tolerance or datum sign on the sheet opens the same panel: for an annotation from the model tick “Set in drawing” to give it its own values in this drawing (the part does not change); untick it — the model values again. A roughness, tolerance or datum sign can be dragged to another view of the same part on the sheet: drop it over the image of that view — the annotation moves to it, the leader goes to the same face there (if the face is not on that view, the sign just stays at the new place).
- **Roughness of other surfaces on a drawing:** on the “Drawing” tab “Roughness” → “Roughness of other surfaces” — the same fields as for a part, but the value is stored only in the drawing (the part does not change; the sign is purple on screen and normal in PDF and print). When the part has a roughness of other surfaces too, the drawing value applies on this drawing; “not set” removes the drawing value.
- **Dimensions follow the model:** after you edit the part, the number and position of a dimension update by themselves — the dimension stays on the same edges. If an edge disappears (for example, the hole was deleted), the dimension is deleted by itself — the message “Sheet objects whose model elements disappeared were deleted” appears with an “Undo” button. Other sheet objects that lost their link to the model are deleted the same way: designations and welds whose source was deleted, item numbers of deleted parts, a parts list without its assembly, constructions bound to vanished vertices and edges. “Undo” brings them back and they are not deleted again (a dimension comes back with ⓧ in the tree).
- **Frame and title block** (GOST 2.104) are drawn on every sheet automatically: form 1 (185 × 55 mm) on the first sheet, form 2a (185 × 15 mm) on the others, the binding-margin boxes on the left (original inventory no. etc.) and the designation rotated by 180° at the top left. The font is the GOST drafting type B (OpenGost Type B). Designation, name, material and mass come from the properties of the part of the drawing's first view (mass — when the part has a material; of an assembly — the sum of the masses of its parts when each has a material); scale, format, sheet number and number of sheets come from the drawing; when the part properties change, the title block follows. The drawing's own designation, if set, replaces the part's one. The optional GOST R 2.104 fields — the customer mark and index, the approval decisions (27–30), patents (34), version (35) — appear on the sheet as soon as you fill them in the title block panel. Surnames, the organization and other fields that are the same on your drawings are set once in the program settings, the “Drawings and fonts” section, “Title block” — a new drawing fills its title block with them. **Date:** any field takes the template `{now:d.m.Y}` — the sheet, PDF and print show today's date (“05.03.2026”), the file keeps the template; `d` — day, `m` — month, `Y` — year, `y` — two-digit year (`{now:d.m.y}` → “05.03.26”); plain text stays as it is. **Chinese characters:** characters the drafting font does not have (for example, Chinese names of GB standard parts — “垫圈 GB/T 93 16”) are drawn with the fallback font Noto Sans SC (the characters of GB 2312) — on the sheet, in print and in PDF, SVG, DXF; the characters are as tall as the capital letters of the text.
- **Change table** (GOST R 2.503): in the title block panel, the “Changes” block — a table with the columns “Chg.”, “Sheet”, “Doc. no.”, “Date”, “Zone” and the data for the registration sheet; “Add change” puts the next number, “Remove change” deletes a row. The changes are drawn in the title block on every sheet from the bottom up; when there are more rows than the form has, the table continues upward above the title block. For a specification, the “Change registration sheet” checkbox adds the change registration sheet by this table as the last sheet.
- **Fill in the title block:** the “Edit title block data” button on the “Drawing” tab opens a panel to the right of the sheet (press again to hide it). It holds the boxes of the current sheet: designation, name, material, mass, letter, organization, names and dates (“Drawn by”, “Checked by”, “Tech. control”, an extra row, “Std. control”, “Approved by”), inventory numbers. An empty field shows the default value in gray (from the model or from the first sheet); typed text replaces it, clearing the field brings the default back. A change applies on Enter or when you move to another field and is undone like any action (the “Undo” button, or Ctrl+Z outside the input field). Boxes of the first sheet also apply to the other sheets unless a sheet has its own value. Text that is too long is made smaller to fit its box.
- **GOST or ISO standard:** the “Drawing and sheet” block of the panel on the right has “Standard” and “Projection method”. The standard applies to the whole drawing. ISO: frame per ISO 5457 (20 mm margin on the left, 10 mm on the other sides, centering marks), ISO 7200 title block 180 mm wide with English field names (responsible dept., technical reference, document type and status, legal owner, created by, approved by, title, identification number, revision, scale, material, mass, date of issue, language, sheet “1/2”) and the projection method symbol, ISO 3098 font (osifont). The ISO fields are filled in the same title block panel (for ISO it shows only the ISO fields); common fields you filled in are kept when the standard changes. Changing the projection method moves the projected views to the other side of the main view: with third angle the top view is above the main view and the left view is to its left. The standard and the method for new drawings are set in the program settings, the “Basic” section. A specification as a separate document is always GOST; the parts list on a sheet follows the drawing standard (below).
- **ANSI standard (USA):** “Standard” → “ANSI”. The default projection method is third angle (the top view above the main view); “First angle” can be chosen too. The frame follows the sheet margins (ANSI A…E sheets — by the American tables, A0…A4 sheets — 10 mm on every side); the title block is 180 × 52 mm with ASME Y14.1 fields in English: the tolerance block (“UNLESS OTHERWISE SPECIFIED: DIMENSIONS ARE IN INCHES / MILLIMETERS”, “TOLERANCES”), material, finish, the projection method symbol; “DRAWN”, “CHECKED”, “ENGR”, “APPROVED” with dates, “CONTRACT NO.”; “DESIGN ACTIVITY”, “TITLE”, “SIZE” (the sheet letter), “CAGE CODE”, “DWG NO.”, “REV”, “SCALE”, “WEIGHT”, “SHEET 1 OF 2”. The “Format” list has the sheets ANSI-A (8.5 × 11″) … ANSI-E (34 × 44″). Numbers on an ANSI drawing use the point; when the document is in inches (document settings, “Length units” — inches), dimensions are written in inches without the zero before the point: “.50”, “1.375”, deviations in inches too. The ANSI layout follows open US military standards and manuals (the program has no ASME text) — check it against your customer's requirements.
- **GB standard (China):** “Standard” → “GB”. First angle (third can be chosen). The GB/T 14689 frame with a 25 mm binding margin on the left and 5 mm (A3, A4) or 10 mm (A2 and larger) on the other sides, centering marks; a frame without the binding margin — “Binding margin” → “Without”: 20 mm (A0, A1) or 10 mm (A2…A4) on all sides; the GB/T 10609.1 title block 180 × 56 mm: the change area, “Designed”, “Standard.”, “Checked”, “Process”, “Approved” with dates, material, four “Stage” cells, weight, scale, “Sheet 1 of 2”, organization, title, drawing number and the method symbol. The field names are in English for now (Chinese — with a Chinese interface). Dimensions per GB/T 4458.4: numbers with the point, extension lines from the contour, **angle numbers always horizontal** — in a break of the dimension arc, or outside at its middle when the arc is small; a 45° chamfer reads “C2” (GB/T 4458.4 5.9) instead of “2×45°”.
- **Title block fields by standard:** the title block panel shows only the fields of the drawing's standard: ANSI adds “Engineer”, “Dimension units”, “Tolerances”, “Finish”, “Contract No.”, “Size”, “CAGE code”; GB adds “Process” and the fourth letter (stage) cell. Common fields (designation, name, drawn by, approved by…) carry over between the standards.
- **Sheet export:** “File” → “Export” → PDF… or SVG… — the current sheet as vector graphics, page size = sheet format, lines per GOST 2.303, texts as letter outlines (the file looks the same on any computer, no fonts needed). The default file name is the drawing's designation and name (plus the sheet name if there are several sheets). Export runs in the background; a notification appears when it is done.
- **PDF of several drawings and specifications:** with a drawing or a specification open, File → Export → PDF… first shows a list of the project's drawings and specifications with check boxes to the right of the sheet (the current one checked; “Select all”, “Clear all”); the title block panel is hidden meanwhile. “OK” — choose the file, all sheets of the checked drawings and all pages of the checked specifications go into one PDF, a page per sheet; “Cancel” or the cross in the top right corner of the list — close the list (the title block panel comes back).
- **Print:** File → Export → “Print” — the same list of drawings and specifications, then the usual system print dialog: the sheets are printed as in the PDF, each sheet on a page of its own format.
- **Text on a sheet:** the “Text” button on the “Drawing” tab, then a click on the sheet — a text field right on the sheet: Enter — new line, Ctrl+Enter — done, Esc — cancel. A click on a text selects it: the “Text” block of the right panel has a large field for editing, the font (“As in drawing” or any font of the list: the fonts shipped with the program and your fonts from the `fonts` folder in the program data folder and from your own font folders in the settings; the system fonts of Windows are not listed), the size (GOST 2.304: 2.5, 3.5, 5, 7…), the rotation the “Kerning” check box (letter pairs are brought closer by the kerning table of the font, as in a sketch text) and the “Styles from font files” check box (bold and italic come from the files of the font family when they exist; for example the osifont-italic italic of the ISO font); both are off by default; a double click — edit on the sheet, dragging — move, Delete — remove. Texts go to PDF, SVG, DXF and to print. As in a sketch text, selected words can be made bold, italic or underlined — the “B”, “I”, “U” buttons above the field or Ctrl+B, Ctrl+I, Ctrl+U; the “⌀°±” button is a menu of symbols (⌀, R, □, ⌒, °, ±, × and others), the symbol is inserted at the cursor. Next to them are the buttons aligning the line with the cursor: left (the default), center, right (in a frame — by its width, without a frame — by the longest line); the alignment is kept in PDF, SVG and print. **Text frame:** a selected text has a frame with four corner handles; drag a corner to change the frame width, and the lines wrap by words by themselves (the font size does not change). A new text can be created in a frame right away: after the “Text” button, stretch a frame with the mouse instead of clicking.
- **Table on a sheet:** the “Table” button on the “Drawing” tab (next to “Text”), then a click on the sheet — a 3×3 table (30 mm columns, 8 mm rows) with its top left corner at the click; stretching a frame instead of clicking makes the table fill it (columns of about 30 mm, rows of 8 mm). A click on a cell selects the table and the cell, Shift+click — a range of cells; a double click on a cell — typing the text right in it (Enter — new line, Ctrl+Enter or leaving the field — done, Esc — cancel; styles and symbols as in a text). The right panel has the “Table” block: the column widths and the row heights in millimetres separated by “;” (the number of values is the number of columns and rows), the font size, “Thin border lines” and “Thick cell lines” (by default the border is a thick line and the cells are thin). The context menu of a table: “Merge cells” (the selected range becomes one cell, the texts gather in it), “Split cells”, “Paste from clipboard” (a table copied in an office program — the values by columns and rows from the selected cell; the table grows when there is not enough room), “Text left”, “Text centered”, “Text right” (the alignment of the cell text), “Insert row” and “Insert column” (before the selected cell), “Delete row”, “Delete column”, “Follows the view” (the table moves with the view under it) and “Copy” (a copy shifted by 10 mm). A table is dragged with the mouse, Delete removes it. A cell text may hold templates — on the sheet they are replaced by values that follow the model: the title block field keys `{designation}`, `{name}`, `{material}`, `{mass}`, `{scale}`, `{sheet}`, `{sheets}`, `{format}`, `{organization}` (or their Russian names) — as in the title block of this sheet (for example, “Mass {mass} kg” → “Mass 0.28 kg”; the part’s material changed — the table writes the new one), `{now:d.m.Y}` — today’s date, as in the title block fields; while typing, the cell shows the template as is. A table beyond the frame gives a warning. Tables go to PDF, SVG, DXF and to print.
- **Bend table:** the context menu of a view showing the flat pattern of a sheet metal part has “Bend table”: a table appears right of the view and follows it, with the columns “Bend”, “Direction” (“up” — towards side B of the sheet, “down”), “Angle”, “Radius” (inner) and “Bend length” (the length of the bend zone on the flat pattern); on the view itself each bend gets its bend line (a dash-dot line with two dots) and a label (G1, G2, … in Cyrillic on a GOST drawing; B1, B2, … with English captions on an ISO drawing). The table is filled from the model and follows its edits: when the radius, the number or the angles of the bends change, so do the rows and the labels; the cells are not edited by hand, while the column widths, the row heights (the first value — the header, the second — the bend rows), the font size and the lines are set in the “Table” block as for any table. The labels are drawn when the view looks at the flat pattern along its normal. Deleting the view deletes its bend table too.
- **Construction lines:** the “Construction ▾” button on the “Drawing” tab draws thin lines on a view by GOST 2.303 — “Line”, “Circle” (a center and a point on the circle), “Arc” (a center, a start and an end counterclockwise), “Pitch circle” and “Centerline” (through two points). The points snap to the model: to a vertex, to a hole center (click its circle), to the middle or a point of an edge, to the outline and the axis of a body of revolution seen from the side (a shaft seen from the side has no edges along it), to the intersection of two edges, and a Shift+click — to the quadrant points of a circle and to the middle of an arc (without Shift a click on a circle gives its center) — what the point will snap to is highlighted; a click on an empty place of the view puts a free point. For example, the circle of a coupling's holes: “Pitch circle”, clicks on three or more holes, Enter. The pitch circle and the centerline are thin dash-dot lines, the others are thin solid; the line type (including dash double-dot, wavy and zigzag lines of GOST 2.303) and the circle radius are changed in the “Construction” block of the right panel. Constructions are bound to the model: they follow when the model is edited and when the view is dragged; a dimension put on a construction with the “Dimension” button (a circle — a diameter; two circles with a common center — between the rims) follows too. If the model element a point was bound to is gone, the construction stays where it was and is shown in red — bind it again. The free points of the selected construction are dragged with the mouse; Delete or “Delete” in the context menu removes the construction together with the dimensions on it. Constructions go to PDF, SVG, DXF and to the printer.
  **Drawing like in a sketch:** while you put the points, the program shows what you are building (the line, circle or arc up to the cursor), and next to the cursor a hint tells what the click will snap to: “to point”, “center”, “midpoint”, “intersection”, “on line”, “tangent to circle” (a line tangent to a hole), “tangent to line” (a circle touching an edge), “perpendicular”, “vertically from point”, “horizontally from point”, “line extension” (dashed guides show which point or line the snap comes from). “Line” draws segment after segment: the next one starts at the end of the previous one; Esc breaks the chain, the second Esc leaves the mode. When the cursor is on an edge or an arc, an outline diamond shows the middle of that edge or arc — move the cursor to it and the point goes to the middle (“midpoint”, “arc middle”; no Shift is needed for the arc middle). With **Ctrl** held there is no snapping — the point goes exactly where you click. The arrow button **“Select”** at the start of the “Text, table, constructions” group turns off any drawing and placement mode — after it a click on the sheet selects again.
- **View properties:** the “view” block of the right panel has, besides the orientation and the scale, “Model”, “Projection plane” (the view looks straight at the chosen plane: “Front”, “Top”, “Right” or a reference plane of the model; the view orientation then reads “By plane”; the “By selection…” item opens the model: click a plane or a planar face — or pick elements that define a plane (a vertex and a face, three points) and press “Yes” — and the view comes back to the sheet looking at that plane; Esc — back without a change), “Display” (“Standard drawing”, “Render” or “Render with textures” — the same, but the parts are drawn by their appearances with textures and highlights; “Render” is a picture of the model as in the 3D window: part colors, shading; printed and in PDF — the same picture, while SVG and DXF show such a view in lines, as a usual drawing; a section and a detail view have “Render” too — for a presentation, say: the cut area is filled with the part color without hatching, the letters, the label and the cutting line stay, and a detail view shows the picture only inside its circle; a section with “Section only” has no picture — it stays a drawing with hatching) and “Sheet metal part” (“Folded” or “Flat pattern”: a sheet metal part can be shown flat in any view, e.g. bent in the isometric view and flat in the front view with dimensions; the flat view follows the part changes), “Assembly” (“Assembled” or “Exploded”: an assembly view in its exploded view, see “Exploded view” in section 6a). Technical requirement annotations (roughness, tolerances, datums) on an exploded view stand at the exploded parts — where the part is drawn; they are not placed on a flat pattern, and welds are shown visible or hidden as the lines of the view, with model sections too. The view properties also open with a right click on the view — “Properties”: the panel then shows only the view settings, the drawing settings and the title block are hidden (and back — the “Edit title block data” button shows the drawing settings). **The right panel always shows one thing:** a selected view — its properties, a dimension — the dimension properties, a text — the text properties, an annotation (roughness, tolerance, datum, weld) — its “Annotation” block with the “Edit” and “Delete” buttons; a click past them or Esc brings back “Drawing and sheet” with the title block (when the “Edit title block data” button is pressed). **Any sheet object** — a dimension, a text, an annotation, an item number, a parts list, a construction — is selected with a click, and a click past it or on a view deselects any of them. A right click on an object opens its menu: “Delete” and, when the object has an edit panel, “Edit” (for a text — “Edit text”); a double click does the same as “Edit”. When there is no edit panel (a weld, an item number, a parts list, an annotation of a model from another file), the “Edit” button is grey and its tooltip tells why. When several objects lie under the cursor, “Select other…” lists them: the row under the mouse highlights its object, a click on the row selects it. While placing an annotation or an item number, Alt+click takes the next face under the cursor, e.g. on the common edge of two parts. The annotation panel for placing and editing an annotation on a drawing opens on the right too. **Sections on a view:** when the part or assembly has sections, the view properties have “Sections” check boxes, one per section; the sections enabled in the model are checked at once and the view shows the model cut (in the isometric view too); clear or set a check box — the view is rebuilt. On a cut view dimensions, annotations and item numbers are placed by the cut model: the section lines can be picked (e.g. the wall thickness), the edges of the removed part are not offered. A flat pattern has no check boxes — sections do not cut it. Every view has the check boxes, the top and side views too: a section is turned on or off on one view while the linked views stay as they were; where the section cuts material, the cut is hatched. When the section plane is parallel to the plane of a main view (a section in place of the view) and the sheet has another view of the same model that sees this plane as a line, the section is designated per GOST 2.305: “A–A” above the view and the section line with arrows and letters on the other view. When the plane is the plane of symmetry and the view is aligned, the designation can be removed with “Without designation” in the view context menu.
- **Sheet export to DXF:** “File” → “Export” → DXF… — first the same list of drawings and specifications with check boxes as for PDF; each sheet of the checked drawings is a file of its own: the first under the chosen name, the next ones ending with “-2”, “-3”… (`plan.dxf`, `plan-2.dxf`); a file is a sheet for other CAD programs (DXF of AutoCAD 2000, units — mm, 1:1 to the sheet). Lines are put on layers by purpose: `FRAME` (border), `TITLEBLOCK` (title block), `VISIBLE` (visible lines), `HIDDEN` (hidden lines), `TANGENT` (tangent edges), `CENTER` (center lines), `THREAD` (threads), `HATCH` (section hatching), `DESIGNATION` (section and detail designations), `TRIM` (sheet boundary); line types per GOST 2.303 (`GOST_DASHED`, `GOST_DASHDOT`…), line weights 0.7 and 0.35 mm. Texts are shown as filled letter outlines (as in PDF); editable copies of the texts are on the switched-off layer `TEXT-EDITABLE` — turn it on if you need to edit the texts (their look then depends on the fonts on your computer).
- **Cut plan** (for laser cutting and engraving): in the “Drawing and sheet” block choose “Standard” → “Cut plan”. A cut plan has no frame and no title block, the scale is always 1:1, and the sheet is large on purpose (2500 × 1250 mm) and grows by itself when a part is moved past its edge — 20 mm margins stay. “view” → a sheet metal part — the part is placed at once in a row to the right of the ones already there: the contour of the flattened part in black, under it a blue label with the material and thickness (“Steel 3, 6 mm”; without a material — the thickness only). There are no other drawing lines. Parts are moved with the mouse like views. One sheet holds parts of one thickness: a part of another thickness, a part that is not sheet metal, projected views, sections and “3 views” are not placed (a message appears); for another thickness add a sheet (“New sheet”). Free sketches for engraving lettering — sketches that are not suppressed, lie on the surface of the part (on a wall of the bent or flat part) and that no feature is built on — are shown in red at their place on the flat pattern; a suppressed sketch and a sketch a cut or a wall is made from are not shown. Hiding a sketch with the eye in the tree does not affect engraving; to turn the engraving of a sketch off, suppress it (“Suppress” in the context menu) — nothing else in the part changes, and you can enable it again. Texts (“Text”) on a cut plan are blue, as the part labels. In DXF the contours, engraving and texts have layers and colors of their own: `CUT` (contour, white/black), `ENGRAVE` (engraving, red), `LABEL` (labels and texts, blue). In the PDF and print lists cut plans are not checked by default; in the DXF list they are checked.
- **Sheet nesting:** a cut plan has a “Sheet nesting” block under “Drawing and sheet”. Set the size of the stock sheet (2500 × 1250 mm by default), the gap between the parts and the margin from the edge (10 mm each) and the number of copies of each part (at first — how many times the part is on the plan; 0 removes the part) and press “Lay out”. The parts are laid out in rows on sheets of this size without overlaps: the tall ones first, each row takes parts while they fit; what does not fit goes to the next row, then to a new sheet. Parts of different thicknesses go to different sheets. The sheets of the plan are rebuilt (missing ones are added, extra empty ones removed; texts and tables stay on their sheets), the line under the button shows the number of sheets and parts and how full each sheet is. After nesting a sheet is drawn at the stock size and no longer grows; a part moved past its edge gets a warning. Parts are not rotated when nested; frame end caps and gussets cannot be put on a cut plan yet. Nesting is undone with one “Undo”. Each sheet is exported to DXF as a file of its own, as usual.
- **An assembly on a cut plan:** “View ▾” → an assembly — the flat patterns of **all** sheet metal parts of the assembly are placed on the sheet at once, the parts of nested assemblies, instance patterns and mirror copies included; each has its own label: the designation and the name of the part, under them the material and the thickness. Five instances of one part give five flat patterns (that is how they are cut); for one flat pattern labelled “×5” choose “Quantity” → “One flat pattern with “×N”” in the view properties. A mirror copy is a separate part, its flat pattern is mirrored. The program puts parts of another thickness on new sheets of the plan — one sheet per thickness; parts that are not sheet metal and standard parts (fasteners, library parts), hidden and suppressed instances are not placed — the view properties show how many parts are not included. The flat patterns are laid out without overlaps; each one can be moved with the mouse on its own, and its place is kept. The plan follows the assembly: a changed part — its flat pattern is rebuilt in place; an added instance — the new flat pattern goes to a free place, the others do not move; a deleted one — its flat pattern disappears. A part already lying on the sheet on its own does not appear a second time. If the flat patterns do not fit on a 2500 × 1250 mm sheet, the sheet grows and a warning appears. One Ctrl+Z undoes the insertion of the assembly.
- **“Create cut plan”:** right-click an assembly with sheet metal parts, a sheet metal part or an assembly instance in the tree → “Create cut plan” — the program creates a new cut plan “Cut plan — <name>”, puts all sheet metal parts on it and opens it. With several parts and assemblies selected all of them go to one plan. For an assembly without sheet metal parts and for an ordinary part the item is grey with the hint “No sheet metal parts”.

**GOST 2.109 signs** — buttons of the «Drawing» tab after «Item number»: «Blunted edge» and «Centre hole» — click a line of a face on the view (Alt+click — the next face under the point): a sign with a leader and a shelf is placed; the block of the sign on the right has «Text on the shelf» (the centre hole also the «Not allowed» check box). «Centre of mass» — a click on the view: the centre of mass sign of the part. The signs are selected, dragged and deleted like the other annotations of the sheet.

**«Item N»** — a checkable item of the context menu of the main view of a part on an assembly drawing: above the view — the label «Item 3» (with the scale when it differs from the sheet) with the item number of the part from the bill of materials of the assembly of this sheet (GOST 2.109).

Other items of the view menu: «Technical requirements» — section 6c, «Cut list table» — section 6g, «Weld list», «Make local copy» and «Replace with…» — section 6a, «Hole table» — section 6f; «Measure» on the «Drawing» tab — as in a part (section 6).

## 6c. Manufacturing information in 3D

Surface roughness, size tolerances, geometric tolerances and datums are set right on the 3D part model and stay on
their face when the part is edited. The buttons are on the “Part” tab: **Roughness** and
**Geometric tolerance** (its menu has “Geometric tolerance” and “Datum”); available when the part has a body. There is no separate “Size tolerance”
button: a tolerance is part of the dimension (see below).

- **How to add:** press the button, click a face in the view, fill in the fields in the left panel and press ✓ (Esc
  or ✗ cancels). The symbol is placed where you clicked the face. Numbers may be typed with a comma.
- **Roughness** (GOST 2.309): the symbol (no machining specified, material removal required, material removal
  prohibited), parameter Ra, Rz or Rmax and its value in µm, the sampling length (when it differs from the standard one
  of GOST 2789: written before the parameter through “/” — “0.8/Ra 0.4”; empty — the standard one, not written),
  machining method and lay direction. The same roughness on several faces is one symbol: after the first face,
  Ctrl+click the others (Ctrl+click on an added face removes it); on the drawing and in the 3D view the symbol has a
  leader to each face.
- **Size tolerance** (GOST 25347 / ISO 286) on a cylindrical face — a hole or a shaft: select the face in the view —
  the bar next to the cursor shows the “Size tolerance” button. A tolerance class (H7, h6,
  js9…; by default H7 for a hole, h6 for a shaft) — the program takes the limit deviations from the standard tables
  (sizes up to 500 mm, grades 5–14) and shows them at once: “⌀8H7: +0,015 / 0”; or explicit deviations in the same
  field: “±0.1” or “+0.1/−0.05” (mm). The tolerance field is the same everywhere — in the panel, in the “Tolerance…”
  box, under a sketch dimension and in the panel of a drawing dimension: the arrow on the right opens the list of the
  standard fields, “h6()” is a field shown with its deviations; an invalid record gets a red frame at once. **A fit in an
  assembly:** in the assembly set a hole class (H7) on the hole of one part and a shaft class (g6) on the coaxial face of
  the same diameter of another part — the dimension of this diameter on the assembly drawing shows the fit as a pair:
  “Ø10H7/g6” (with deviations — “Ø10H7(+0,015)/g6(−0,005/−0,014)”).
- **Sketch dimension tolerance** is part of the dimension itself; there is none by default. To the right of the
  dimension value field (when you place a dimension or double-click it) there is a tolerance field: Tab moves into it,
  Enter applies the value and the tolerance together (one undo). Type it as in the label: “h6”, “H7(+0,015)” (class
  with deviations), “±0,1”, “+0,1/−0,05”; an empty field removes the tolerance. The down arrow in the tolerance field
  (or F4) opens the list of standard classes — for a hole (H7, H8, …) and for a shaft (h6, f7, …), frequent ones first:
  the picked one is put into the field. The dimension text gets the tolerance as the standard shows it — the class
  with deviations (“40h6(−0,016)”, “Ø30h6(−0,013)”, “20 +0,1/−0,05”), and the same tolerance stands at this dimension
  on all drawings. The tree does not list dimension tolerances separately — they are part of the dimension. The same can be set in a
  box: right-click a dimension → “Tolerance”.
  An **angular dimension** takes deviations only, in degrees, minutes and seconds (GOST 2.307): “±30′”, “+1°/−15′”,
  “±0,5” (degrees); minutes and seconds can also be typed with the plain apostrophe and quote — “±30'”. The label reads
  “45° ±30′”, the same on the drawing; an ISO 286 class (“H7”) is not accepted on an angle. Instead of the deviations
  you can give the degree of accuracy of the angle by GOST 8908: “AT8” (a tolerance of ±AT/2), “+AT8” or “−AT8” — the
  program takes the tolerance by the length of the shorter side of the angle (of an arc — by its radius) and follows
  it: the label reads “40° AT8(±1′)”, the drawing — “40° ±1′”. The degree of accuracy is set on an angular sketch
  dimension only.
- **Feature dimension tolerance** works the same way for every dimension in the feature panels: extrusion depth,
  revolve angle, fillet radius, chamfer distance, shell thickness, draft angle, pattern spacing, plane offset, sheet
  metal dimensions, thread length, gear width and others. To the right of the value field there is a tolerance field
  (empty by default; Tab moves into it, Enter is the panel's OK), written the same way: “h6”, “H7(+0,015)”, “±0,1”,
  “+0,1/−0,05”, with the same list of standard classes behind the down arrow. For a hole the tolerance field stands to the right of the “Dimension” list — it is the tolerance of
  the hole diameter; the “Size tolerance” button on the wall of such a hole (and a click on it while the “Size tolerance”
  panel is already open) opens the hole for editing right in this field (there is one tolerance); the wall of a
  pattern copy of the hole opens the source hole. An invalid record gets a red frame and OK does not accept it. The
  feature tolerance appears at its dimension on the drawing placed by “Insert all model dimensions” (“20 ±0,1”, “Ø9H7”); “Set in drawing” at a drawing dimension replaces it with
  its own. The pattern instance count, the K factor, the gear module and number of teeth, the thread pitch
  are not dimensions and have no tolerance field.
- **Geometric tolerance** (GOST 2.308): the characteristic (flatness, parallelism, position, runout and others),
  value in mm, the ⌀ sign, material condition Ⓜ/Ⓛ and up to three datums. Form tolerances need no datums — those fields
  are disabled. For position and for the profile of a line and of a surface datums are optional: without datums a
  profile is a form tolerance, with them — a location one; the nominal location is given by theoretically exact
  (framed) dimensions of the drawing.
- **Datum:** a letter (by default the next free one in the Cyrillic alphabet order) on a face.
- **On an assembly** — the same symbols on faces of the assembly's parts: on the “Assembly” tab the
  **Roughness** and **Geometric tolerance** (with “Datum” in the
  menu) buttons; a hole or shaft tolerance — the button next to the cursor after selecting a cylindrical face. The
  symbols are stored in the assembly (not in the part), shown in the assembly tree, hidden by the parts and dragged the
  same way; in the exploded view a symbol moves away with its part and comes back with it when the assembly is
  assembled again; on the **assembly drawing** they are placed by “Place all additional information”; symbols set in the parts themselves go only to the part drawings.
- **“Roughness of other surfaces”** — “Roughness” → “Roughness of other surfaces”: the roughness symbol
  for the surfaces that have no symbol of their own; it is a property of the whole part, no face is picked. Fields:
  “Symbol”, “Parameter”, “Value, µm”
  (by default — material removal, Ra 6.3), “Sampling length, mm”, “Machining method” (the text above the shelf of the symbol, for example
  “Grind”) and “Lay direction” (the symbol under the sign: =, ⊥, X, M, C, R, P; GOST 2.309). On the drawing the symbol stands in the top right corner of the
  sheet where the part is shown first (GOST 2.309); if the part also has symbols on its faces, it is followed by a √
  symbol in brackets (“other surfaces”). In the 3D view of the part the same symbol is shown in the lower right corner
  of the view; there is one value, so the symbol of the view and that of the drawing change together. A double click on
  the symbol in the corner of the view opens it for editing.
- **In the view** the symbols are drawn next to their face with a leader and always face the screen; the symbol of a
  face hidden by the model (for example, the bottom face seen from above) is not shown. The roughness symbol stands on
  the leader shelf with an arrow at the face, as on the drawing (GOST 2.309). Double-click a symbol to edit it. A symbol can be **dragged** with the mouse: by the symbol itself — it follows the cursor and the attachment point on the face adjusts; by the attachment point (the leader end at the face) — it slides over the same face and the symbol stays above it along the normal at the same distance. The position is stored in the annotation and is undone with Ctrl+Z.
- **In the tree** — the “Annotations” node (roughness, geometric tolerances, datums, tolerances on faces; a sketch dimension tolerance is in the dimension text, not in the tree): double-click to edit; the context menu has “Edit”, “Show” / “Hide” and “Delete”, or press Delete. A symbol whose face or dimension
  is gone or whose datum is not defined is shown in red, and its tooltip explains why.
- Every action can be undone (Ctrl+Z) and is saved in the file.
- **On the drawing** the part's roughness, geometric tolerances and datums are placed by the “Place all additional information” button on the “Drawing” tab (a new view shows only its image) — once per drawing:
  on the first view where the face is seen edge-on as an outline line (otherwise on the first view facing the face,
  with a leader from a dot on the face). The roughness symbol stands on the outline or on the shelf of a leader with an
  arrow, the tolerance frame sits on a leader with an arrow to the outline, a datum is a filled triangle on the outline
  with its letter in a box. A sign (roughness, tolerance frame, datum, weld shelf) can be dragged with the mouse — the
  leader arrow moves by itself to the nearest point of its face line and stays on that face after the part changes. The
  leader end (the arrow tip, the dot inside the face, the datum triangle, the weld arrow) can be dragged too — within its
  surface or weld: near the face line it snaps onto the line, inside the face it becomes a dot; dropped elsewhere, the
  end stays where it was and a message appears. On a face turned towards you the leader dot stands inside the visible
  part of the face by default, not on its edge; the Delete key removes the selected symbol; pressing the button again places everything that is not on the sheet, deleted
  symbols included, and does not duplicate symbols already placed. “Insert all model dimensions” works the same way: a deleted model dimension appears again. To hide the symbols on a view, clear “Technical requirements” in the view's context menu; cleared before pressing the button, the symbols go
  to the next suitable view. The tolerance of a hole or shaft goes
  into the text of a diameter dimension of that face: “Ø10H7”, “Ø10H7(+0,015)”; the dimension's own suffix replaces it,
  clearing the suffix brings it back.

## 6d. Specifications (parts lists)

A parts list (specification) of an assembly per GOST 2.106 is built from the assembly automatically. It is a GOST
document: its section names stay in Russian in any interface language — on the sheet, in the panel table and
in the “Section” list; this guide gives them in English (“Parts”, “Assembly units”, “Standard products” and so on).

- **New specification** — open an assembly and click “New bill of materials” on the “Assembly” tab (or right-click the assembly in the tree — “Create bill of materials”). In the tree the specification is shown inside its assembly. A specification is a file object, like a drawing; while it is active, an A4 sheet with the parts list replaces the 3D view, and a panel with rows and the title block is shown on the right.
- **Rows:** every part, body or subassembly inserted into the assembly is one row; the quantity is the number of its instances (suppressed ones are not counted). Parts and bodies go to “Parts”, subassemblies to “Assembly units”; an assembly drawing of the assembly, if there is one, goes to “Documentation” with the assembly designation plus “SB”. Designation and name come from the object properties, rows within a section are sorted by designation, item numbers are assigned in order. The “Format” column shows the format of the part drawing or “BCh” if the part has no drawing; for such a part with a material the “Note” column shows the mass of one part in kilograms.
- **The specification follows the assembly:** insert another instance and the quantity grows; insert a new object and a new row appears.
- **Fasteners of standard joints** — the bolts, nuts and washers placed by the joint wizard — go to “Standard products”, like library parts: equal products of all joints of the assembly make one row, the quantity counts all bolts (a joint on 8 holes with a bolt, two washers and a nut gives “Bolt …” 8, “Washer …” 16, “Nut …” 8). Change the number of bolts or the bolt length and the quantities and rows follow the joint.
- **Editing rows** — double-click in the panel table: for a row from the assembly — the item number (e.g. to leave a gap; the following rows continue from it) and the note; for a manual row — all columns. “Add row” adds a manual row to the section chosen in the “Section” list (e.g. “Materials” or “Other products”); “Delete row” removes the selected manual row.
- **Title block** — form 2 on the first sheet, 2a on the following ones; designation and name are those of the assembly, the sheet count follows the number of rows. The title block fields are in the panel, as for a drawing.
- **ISO standard** — the “Standard” list in the panel: “ISO” builds the sheets as an ISO 7573 parts list (columns “Part ref.”, “Qty”, “Part number”, “Part name”, “Technical data, designation”, “Remarks”) with the ISO 7200 title block — full on the first sheet, reduced (identification number and sheet number) on the following ones — and the ISO font; the rows, their edits and the manual rows stay the same, documentation is not listed. “GOST” brings back the GOST 2.106 form.
- **Sheets** are added automatically when the rows do not fit on one sheet; they are listed in the tree under the specification, clicking a sheet shows it. A long name wraps to the next row.
- **Export:** File → Export → PDF… or SVG… — the current sheet of the specification.
- If the assembly is deleted, the specification node in the tree shows ⓧ and the panel explains why; manual rows are kept.

## 6e. Standard parts library

The library is a catalogue of parametric parts with size tables by standards: fasteners, washers, bearings, rings, keys,
pins, rivets, springs, handles, lubrication devices (grease nipples, plugs, caps) and fixture parts (screws for springs,
load screws, bushings, supports, rollers). An item is inserted into an **assembly**; a copy of it is put into the file, so the document opens without the
library, on any computer. The copies are not updated by themselves — only with “Update from library”.
**Library language** — the interface language: in the English interface the sections, item names, attachments and
variable hints are in English, and a new instance gets an English name (“Bolt <1>”); designations by GOST (the text
for the specification, bearing size names) stay in Russian, as in the standard. Switching the language does not
rename instances already inserted.

**Data accuracy.** Part data and drawing formatting by standards follow the available sources as closely as possible, but **conformance to the standards is not guaranteed**: check important
dimensions and designations against the current standard. If you need a guarantee of conformance, use a commercial
product. You can help with accuracy by providing standard texts or paying for their purchase; what the program has is listed
in [“Supported standards”](standards.en.md). The same note is shown in the library panel while no item is selected (also when the catalogue is empty and when the search finds nothing).

**Inserting.** Make an assembly active → “Insert” → “From library”. The “Standard parts library” panel opens on the right of the view (the tree stays on the left):
1. **Search** — “Search: name, standard, designation”: every word of the
   query is looked up in the name, section, standard number (and the corresponding GOST ↔ ISO standards) and size
   designations. Case, the Russian letters yo and ye (treated as one), Russian letters that look like Latin ones, spaces and hyphens do not matter: “m10x40”
   finds M10×40 bolts, “7089” — the GOST 11371 washer (through the corresponding ISO 7089), “36205K6” — the GOST 831
   bearing. Bearings are also found by their **ISO designation**: “NU220” finds the same item as “32220” (GOST 8328),
   “7208C” — the angular contact bearing 36208, “6205” — the bearing 205 (GOST 8338).
   Sealed and shielded bearings are found by the manufacturers’ notation too: “6205-2RS”, “6205 2RS” — 180205 (GOST
   8882), “6205ZZ” — 80205 (GOST 7242). When you select the found
   item, the found size is already chosen in the “Size” list.
2. **Catalogue** — sections (“Fasteners” → “Bolts”, “Screws”, “Nuts”, “Washers”,
   “Studs”, etc.) and items “<name> - <standard>”, e.g. “Deep groove ball bearing, single row - GOST
   8338-1975”.
3. **Size** — one list “Size”: dimensions set by the standard are not chosen separately. A row of the list is the
   size number with its key dimensions, e.g. “205 (d=25,D=52,B=15)” or “M10×50 (d=10,l=50)”. For bearings, the “ISO designation” row below the
   list shows the ISO designation of the size (e.g. “6205” for 205; “none” when the interchangeability tables
   give no correspondence). The mark “analog” on angular contact bearings means: the dimensions are the same,
   but the nominal contact angle by GOST and by ISO differs (see the row tooltip).
4. At the bottom of the panel — the **picture of the item** of the chosen size (isometric; the attachments
   semi-transparent red behind the part: a washer shows the plane under it and its axis) and the “Attachments” group.
   There is one insert button: an item with attachments has “Insert by attachments ▾” (below) with “Insert without
   attachments” in its menu (the ▾ arrow); an item without attachments — “Insert”. ✓ does the same as the main button.
   Inserted without attachments into an empty assembly the instance is placed fixed; if the assembly already has parts,
   a mate series starts at once, as with an ordinary insert (section 6a). The panel header has the “Refresh catalog”
   icon (rereads the folders, e.g. after copying a package by hand) and the cross that closes the panel.

**Rivets, springs, handles, lubrication devices, fixture parts** (after V. I. Anuryev's handbook) are simplified models
with the same overall and mating dimensions: threads, slots, flats, grooves and end coils are not shown. Rivets are
chosen by `d × L` (lengths from the series of the standard), hollow rivets GOST 12638, 12639, 12640 — also by the wall
thickness `s`: the size list names the materials of each thickness (steel, brass, copper, aluminium alloy); compression springs GOST 13766…13775 — by the position
number of the table of the standard (wire diameter, outer diameter, force); the **number of working coils `n`** of
such a spring is set by the designer in the instance properties (6 by default) — the free length `H0` and the model
follow it. The parts of the designation taken from the examples of the standards — the material group of a rivet
(`mat`), the coating of a grease nipple (`cover`) and the like — are also changed in the instance properties.

**ASME inch fasteners** (bolts, screws and nuts of ASME B18.2.1 and B18.2.2 — hex, square and flange ones, and coupling
nuts) are in the catalog when the system ANSI
is switched on in the program settings. The size is the nominal size in inches ("1/2", "1-1/8", "#10" for machine screw
nuts); the inserted part gets the exact millimetres. The thread is not shown; the designation gives the size and
the threads per inch by ASME B1.1 ("1/2-13 × 2"; the UNC series, the sizes without UNC — 8-UN). **The length of a bolt or screw** (`l`, 4d by default) is set by the designer in the
instance properties — for example `3 in`; the designation becomes "… 1/2-13 × 3".

**Seals.** An O-ring (GOST 9833) is two elements: for a static and for a moving joint; the ring is the same, the groove
of the seat differs (by the appendix of the standard). When inserting by attachments, pick the **piston or shaft** — the
groove is cut on it, the size is chosen by the cylinder diameter `D`, — or the **housing bore** — the groove is cut in the
housing, the size — by the rod diameter `d`; the wall of the groove (a shoulder) may be picked in addition. A lip seal
(GOST 8752) goes on the **shaft** (the size — by the shaft diameter); if the **housing bore** is picked too, the bore by
the mandatory appendix 2 of GOST 8752 is cut in the housing — of the diameter `D` and the depth `h2` (a little more than
the seal height) with a lead-in chamfer at 20° at the housing face; if the **shaft end** the seal is pushed on from is
picked too, a 30° chamfer is cut on the shaft. The models are simplified: an O-ring — a torus in the free state, a lip
seal — a ring `d × D × h` without the lip and the spring; the grooves of O-rings and hydraulic seals are rectangular,
without fillets.
An O-ring for a **face seal** (GOST 9833, a separate element) goes on the axis of the sealed bore and on the **sealed
face** — an annular groove `d4 … D2` of the depth `h` is cut in the face, the ring lies in it. **Hydraulic** U-packing seals
(GOST 14896, types 1 and 3) and **chevron seal sets** (GOST 22704) go like O-rings: on the **piston** (the groove on it, the
size — by the cylinder diameter `D`) or in the **housing bore** for the rod (the groove in the housing, the size — by the rod
diameter `d`); the groove length is that of the seat of the standard (for a chevron set — the set height `H` for the number
of chevrons `n`, 3 by default, `n` is changed in the instance properties). Some sizes of GOST 14896 have a single use —
the instance variable `use` (piston, rod, or both). The models are simplified: a GOST 14896 seal — the
section without the slot between the lips, a chevron set — a ring `d × D × H`.

**After inserting** the instance is an ordinary part instance; its tree tooltip says “Library”,
the designation follows the standard's rule. Change the size in the instance properties (the size table among the
instance variables, section 7); dimensions set by the standard (e.g. D of a bearing) are not set there separately — their
fields are unavailable with the hint “by the standard — choose the size”. The copy of
an item cannot be opened and edited (edit the package in the library folder and run “Update from library”).
**Replacing:** a double click on a library item in the tree (or “Replace…” in its properties) opens the
library panel in the replacement mode — the item, its size and the attachment places are chosen; change the size, the
item itself or the places and press “Replace”: the item takes the same places, its mates are kept. In the **specification** library items go
to the “Standard products” section: identical ones on one row with a quantity, the full
designation in the “Name” column.

**“File” → “Update from library”**
(available when the document has library items or connections) replaces changed copies with the current library
items; the chosen sizes are kept by name (a size that is gone is an instance error). The solutions of connections are
updated the same way: the connections of a file saved earlier get the new choices of the solution (for example, “Pick
the length automatically” of the bolted joint) with their default values. The notification tells how many items were updated and which are
missing from the library. The update is undone with one Ctrl+Z.

**Your own item.** Build a parametric part with variables (a variant table is handy, section 7) and choose “File” →
“Save as library item”. Panel fields:
- “Name”, “Standard”, “Catalog section” (Catalogue
  section) — sections separated by “/”, e.g. “My parts” by default;
- “Designation” — the rule for the specification, `{name}` inserts the value of a variable: `Bushing {d}×{L}`;
- “Size table (paste from Excel: name, then variables):” (Size table, paste from Excel: name, then
  variables) — the first row: the caption of the name column and the names of the part variables, then rows “size
  name; values”; the separator is a tab, “;” or “,”, so the table can be pasted right from Excel (by default — the
  part's first variant table);
- “Key parameters (chosen by the user):” — check boxes for the columns
  used for choosing on insert.

“Save” writes the package to the user library folder and checks it at once (an error is shown in the line
under the fields); the item is visible in the catalogue right away. A package is an ordinary folder (description, part
template, the `sizes.csv` table): it can be shared by copying, the table can be edited in Excel, then “Refresh catalog”
and “Update from library”.

**Folders** — “File” → “Program settings”, the “Library” section (section 8a):
“User folder” (the “Change” button; the program data folder by default), “Shared folders” and the
program's system folder. If the same item is in several folders, the user folder wins, then the shared ones in list
order, then the system one; an overridden item is shown gray in the catalogue with “(overridden by an item from “…”)”
(overridden by the item from …). Folder changes apply at once. An item can carry its own translation: the file
`i18n/en.tsv` in the item's folder (lines “Russian text<TAB>translation”) — with the English language the catalogue
shows its title and section in English, and the translation moves with the item's folder into any library; a
translation in the dictionary of the library folder root wins.

**Standard systems** — on the same tab, the “Standards” check boxes “GOST”, “ISO”, “DIN”, “ANSI/ASME”, “JIS”, “GB”,
“BS” (“GOST” and “ISO” are checked by default). The catalogue shows the items that have a standard of a checked
system — the main one or an exact analog (an analog is labelled “(identical)”); an analog with other dimensions is
labelled “(dimensions differ)” and does not make the item shown. With “GOST” unchecked bearings are listed in “Size” by
their ISO designations (“6205 (d=25,D=52,B=15)”; sizes without an ISO designation are hidden) — the same with “GB
only” or “JIS only”: the bearing GOST 8338 is shown as “6205” labelled “GB/T 276-2013”. The “ISO designation” row is
shown only with “GOST” and “ISO” checked. All boxes cannot be unchecked — the program keeps the last one checked and
says so. The search by a standard number finds the item whatever the boxes: “iso4017”, “ISO 4017”,
“BS EN ISO 4017” — one and the same screw, “din933”, “DIN 933” — the screw DIN 933; a replaced or different standard is
labelled “JIS B 1180 — replaced by GOST R ISO 4017-2013; dimensions differ”. The boxes change only what the catalogue shows: instances already
inserted, their designations and the bill of materials stay as they are.

**Which systems are available.** The program counts the parts of each system in the library and checks whether it has
a drawing standard for it, and marks this at the system check boxes and in the “Standard for new drawings” list — in
the initial setup window and in the “Basic” section of the program settings. A system without a mark has the full set
of parts. An asterisk “*” after the name means an incomplete set or no parts yet; the line under the boxes says which, for example:
“Incomplete set of parts in the library (*): ISO (29), DIN (7)…” (in brackets — how many catalogue items the system
shows), “No parts in the library and no drawing standard yet (*): JIS (0)”. If a system has a drawing standard but no
parts, the line “Drawing standard only, no parts in the library (*): …” says that a drawing can be made by it, but the
catalogue has no parts of it yet. The hint
of a box repeats the number of parts and whether there is a drawing standard. Next to it — the accuracy disclaimer.
Any system can be checked, one without parts too: its items appear in the
catalogue when packages of it appear in the library (the marks are recounted each time the window opens). In the
library panel, while no item is selected, the same line tells about the **checked** systems with an incomplete set; if
only a system without parts is checked (for example “ANSI/ASME”), the catalogue is empty and the line explains why.

**Parts by GB standards** (China) are shown with “GB” checked: spring lock washers GB/T 93 and GB/T 859, retaining rings
for shafts GB/T 894 and for bores GB/T 893 (type A — standard, type B — heavy), open retaining washers GB/T 896 (the
size is the groove diameter, “挡圈 GB/T 896 4”; the shaft is given by a range, so the size is chosen in the insert window), hexagon bolts for reamed holes GB/T 27,
square neck bolts GB/T 10 (countersunk head), GB/T 12 (cup head) and GB/T 14 (mushroom head), nib bolts GB/T 11 (countersunk head) and GB/T 13 (cup head; the nib under the head keeps the bolt from turning), eye bolts GB/T 798, foundation bolts GB/T 799 (type B — 180° bend, type C — 90° bend), torshear type high strength bolts GB/T 3632, wing nuts GB/T 62.1, square head set screws
GB/T 83…86 (long dog point with a spherical end, cup point, long dog point, short dog point with a cone) and
guide keys GB/T 1097 (type A — rounded ends, type B — flat ends; inserted by the places into a keyway like the key
GOST 8790 — “GB/T 1097 B16×100” for type B), taper keys GB/T 1564 (slope 1:100; type A — rounded ends, B — flat ends, C — the thin end rounded; “… GB/T 1564 C16×100”) and gib head taper keys GB/T 1565 (inserted by the places into the keyway of the shaft; the sloped hub keyway is not cut), normal and heavy-duty tangential keys GB/T 1974 (the size is chosen by the shaft diameter; the key is inserted by the places — the bottom of the shaft keyway, the radial wall of the keyway, the end — and cuts the shaft keyway up to the shaft circle; the length L is not set by the standard — it equals the shaft diameter by default and is set by an instance formula; the designation is “Tangential key, normal GB/T 1974 28.6×9×100”, b × t × L; the second key of the set at 120° — by a second insertion into its own keyway). The designation follows the example of the standard: in a Russian bill of materials — the Russian item name with
“GB/T 93 16”, “GB/T 894 40B”; with “Name language” set to “Chinese” — “垫圈 GB/T 93 16”, “挡圈 GB/T 894 40B”,
“螺栓 GB/T 27 M12×80”, “螺栓 GB/T 12 M12×80”, “螺钉 GB/T 84 M10×30”, “键 GB/T 1097 16×100”. The GOST parts of the same purpose (GOST 6402, 13942, 13943, 7817, 8790) are labelled “(dimensions
differ)” at the GB parts and are not shown with “GB only”.

**Thread length** — the screws GOST 1491, 17473, 17474, 17475 (with a straight slot and with a cross recess) have the
“Thread length” list on insertion: “normal” (the default) or “long” by the table of the standard (GOST 1491 prefers
it). The long thread length is part of the designation after the length: “…M8-6g×50-34.48 GOST 1491-80” for l 50, b 34.
Diameters 1…1.6 have no long thread — the item is not available; if the size of an inserted screw is changed to such a
diameter, the thread and the designation become the normal ones.

**Designation standard** — the bolts, screws and nuts GOST R ISO 4014, 4017, 4762 and GOST ISO 4032 have the
“Designation standard” list on insertion: the main GOST R ISO / GOST ISO, “ISO”, “DIN EN ISO” and “BS EN ISO” — one and
the same item (the standards are identical), only the record in the bill of materials changes, by the example of the
chosen standard: “Hexagon head screw ISO 4017 - M10 × 30 - 8.8” (ISO, BS EN ISO), “Sechskantschraube ISO 4017 - M10 ×
30 - 8.8” (DIN EN ISO). The choice is kept when the size changes and when the item is replaced. Standards of other
systems of the same purpose with other dimensions (JIS B 1180, ASME B18.2.1, DIN 471 for the rings GOST 13942
and others) are found by the search by number, labelled “dimensions differ”.
An item to which its author added a designation standard **with its own table of sizes** (for example, an old GOST with
other head dimensions) lists the rows of that table in “Size” when such a standard is chosen; the inserted part takes
the dimensions of that table, and when the standard of an inserted part changes, the size is matched by the same key
dimensions.

**What is supplied** (the data were entered twice from the texts of the standards and checked; sizes "in brackets" are
not included):

<!-- table is not sorted, rows are added at the end -->

| Section | Items |
|---|---|
| Fasteners / Bolts | GOST R ISO 4014-2013 (M1.6–M64), GOST 7798-70 (M6–M48); product grade A GOST 7805-70, product grade C GOST R ISO 4016-2013 and GOST 15589-70, with a reduced head GOST 7796-70 and 7808-70, fit bolts for reamed holes GOST 7817-80 (M3–M20); bolts for reamed holes GB/T 27-2013 (M6–M48); square neck: countersunk head GB/T 10-2013 (M6–M20), cup head GB/T 12-2013 (M6–M20) and mushroom head GB/T 14-2013 (M5–M20) |
| Fasteners / Screws | GOST R ISO 4017-2013, GOST R ISO 4762-2012 (M1.6–M64), GOST 11738-84 (M3–M36); hexagon socket countersunk head GOST R ISO 10642-2012 (M3–M20) |
| Fasteners / Screws | slotted: cheese head GOST 1491-80, pan (round) head GOST 17473-80, raised countersunk GOST 17474-80 and countersunk GOST 17475-80 (M1–M20) |
| Fasteners / Screws | cross recessed: execution 2 of GOST 17473-80, 17474-80, 17475-80 (M2–M12); GOST R ISO 7045-2013, 7046-1-2013, 7047-2013, recess types H and Z (M1.6–M10) |
| Fasteners / Captive screws | GOST 10336-80, 10338-80, 10341-80, 10342-80, 10343-80 (M2.5–M20) |
| Fasteners / Adjusting screws | GOST 13897-68 (M10×1–M33×2) |
| Fasteners / Self-tapping screws | GOST 11650-80, 11651-80, 11652-80 (d 2.5–8) |
| Fasteners / Wood screws | GOST 1144-80, 1145-80 (d 1.6–10) |
| Fasteners / Set screws | slotted with cone point GOST 1476-93, flat point GOST 1477-93, dog point GOST 1478-93, cup point GOST 1479-93 (M1–M12); hexagon socket with cone point GOST 8878-93, flat point GOST 11074-93, dog point GOST 11075-93 (M1.6–M24); square head with dog point GOST 1482-84, cup point GOST 1485-84 (M6–M20), square head collar screws GOST 1488-84 (M5–M20); square head GB/T 83-2018 (M8–M20), GB/T 84…86-2018 (M5–M20) |
| Fasteners / Nuts | GOST ISO 4032-2014 (M1.6–M64), GOST 5915-70 (M1.6–M48); product grade A GOST 5927-70, thin GOST 5916-70, 5929-70 and GOST ISO 4035-2014, high GOST 15524-70 and GOST ISO 4033-2014 (M5–M36), regular product grade C GOST ISO 4034-2014 (M5–M64), with reduced width across flats GOST 15521-70, 2524-70, thin with reduced width across flats GOST 15522-70, 2526-70 (M8–M48), extra high GOST 5931-70 (M8–M48), product grade C GOST 15526-70 (M3–M48), with fine pitch thread GOST ISO 8673-2014 (up to M48 and M64), slotted round nuts GOST 11871-88, executions 1 and 2 (M6×0.5–M200×3), round nuts with holes in the face GOST 6393-73, with a slot in the face GOST 10657-80, with radial holes GOST 8381-73, with a locking screw GOST 12460-67; wing nuts GOST 3032-76, executions 1 and 2 (M3–M24), hexagon nuts with a collar GOST 8918-69 and with a spherical end GOST 14727-69 (M6–M48), cap nuts GOST 11860-85, executions 1 and 2 (M3–M24); slotted round nuts for adapter sleeves KM, KML GOST 8530-90 |
| Fasteners / Washers | plain GOST 11371-78 (M1–M48), large GOST 6958-78 and small GOST 10450-78 (product grade A — M1–M36, grade C — M1–M48), plain small series GOST ISO 7092-2016 (M1.6–M36) and large series GOST ISO 7093-1-2016, 7093-2-2016 (grades A and C, M3–M36), spring GOST 6402-70 — light, normal, heavy, extra heavy, tongued lock washers GOST 11872-89 — light and normal, executions 1 and 2, with mass (for slotted round nuts; the outer tabs are not shown in the model); spring GB/T 93-2025 (standard) and GB/T 859-2025 (light); washers for pins GOST 9649-78 (3–100); spherical and conical washers for machine fixtures GOST 13438-68, 13439-68 (for rods 6–48); lock washers with a tab GOST 13464-77 and with a nose GOST 13466-77, executions 1 and 2 (6–24; the tabs are not bent in the model); taper washers GOST 10906-78 (6–27); conical lock washers with external teeth GOST 10464-81, serrated and cut (3–12; the teeth are not shown in the model); lock washers with a tab GOST 13463-77 and with a nose GOST 13465-77 (3–48), with internal and external teeth GOST 10462-81, 10463-81 (2–24); end washers GOST 14734-69 (diameter 28–90); quick-release retaining washers GOST 11648-75 (for shafts 2–20); lock washers for adapter sleeves MB, MBL GOST 8530-90 |
| Fasteners / Studs | with a 1d screw-in end GOST 22032-76 (M2–M48) and 22033-76, 1.25d GOST 22034-76 and 22035-76, 1.6d GOST 22036-76 and 22037-76, 2d GOST 22038-76 and 22039-76, 2.5d GOST 22040-76 and 22041-76; for parts with plain holes GOST 22042-76 and 22043-76 (M3–M20); for flanged connections GOST 9066-75 (types A, B — with a reduced plain part, G, D — with the axial hole, executions 1 and 2 — with a screw-in end, coarse and fine pitch; M10–M64) |
| Fasteners / Eye bolts | GOST 4751-73 (M8–M100×6) |
| Fasteners / Pins | parallel GOST 3128-70, parallel hardened GOST 24296-93, parallel with internal thread GOST 12207-79, taper GOST 3129-70, taper with internal thread GOST 9464-79 and with threaded stem GOST 9465-79, parallel rivet pins GOST 10774-80 (types 1, 2; d 2–25), grooved pins GOST R ISO 8742-93, 8743-93 (d 1.5–25), grooved pins with round and countersunk head GOST R ISO 8746-93, 8747-93 (d 1.4–20), slotted spring pins GOST 14229-93 (d 1–50) |
| Fasteners / Split pins | split pins GOST 397-79 (nominal diameter 0.6–20 — the hole diameter; lengths 4–280) |
| Rolling bearings | deep groove ball GOST 8338-75, angular contact ball GOST 831-75, cylindrical roller GOST 8328-75, tapered roller GOST 27365-87, thrust ball single and double direction GOST 7872-89 |
| Connection parts / Retaining rings | external GOST 13940-86, 13942-86 and internal GOST 13941-86, 13943-86; for shafts GB/T 894-2017 and for bores GB/T 893-2017 (types A and B); open retaining washers GB/T 896-2020 |
| Connection parts / Set collars | with screw fastening GOST 2832-77, with pin fastening GOST 3130-77; kits — with the screw and the spring ring, with the pin |
| Rolling bearings / End caps | blind GOST 18511-73: types 1 — flat, 2 — low, 3 — high; executions 1 — for screws, 2 — for bolts; with a recess for a cup seal GOST 18512-73 and with grease grooves GOST 18513-73: types 1 — low, 2 — high; executions 1, 2 |
| Rolling bearings / Adapter sleeves | GOST 24208-80: tables 1–6 (bearing series), execution 1; kits with the nut and the washer GOST 8530-90 |
| Pipelines / Welded fittings | elliptical caps GOST 17379-2001: executions 1 and 2; sharply curved bends type 3D GOST 17375-2001: execution 1 — 45°, 90°, 180°, execution 2 — 45°, 60°, 90°, 180°; type 2D GOST 30753-2001: execution 1 — 90°, 180°, execution 2 — 45°, 60°, 90°, 180°; equal and reducing tees GOST 17376-2001: executions 1 and 2; concentric and eccentric reducers GOST 17378-2001: executions 1 and 2 |
| Pipelines / Threaded fittings | steel with the cylindrical pipe thread: straight sockets GOST 8966-75, lock nuts GOST 8968-75, long screws GOST 8969-75; malleable cast iron: short sockets GOST 8954-75 and long sockets GOST 8955-75, elbows 90° and 45° GOST 8946-75 (executions 1, 2), tees GOST 8948-75, crosses GOST 8951-75; reducing: elbows GOST 8947-75 (executions 1, 2), tees GOST 8949-75 and with two reductions GOST 8950-75, crosses GOST 8952-75 and with two reductions GOST 8953-75, sockets GOST 8957-75; compensation sockets GOST 8956-75, double nipples GOST 8958-75, lock nuts GOST 8961-75, caps GOST 8962-75 (executions 1, 2), plugs GOST 8963-75; steel nipples GOST 8967-75 |
| Pipelines / Fastening parts | brackets: single-seat GOST 24133-80, two-seat GOST 24134-80, three-seat GOST 24135-80, four-seat GOST 24136-80: executions 1 and 2; light GOST 17678-80, types I–III |
| Pipelines / Flanges | steel flat welded GOST 12820-80, executions 1 (with the connecting projection), 2 (with the projection), 3 (with the recess), 4 (with the tongue), 5 (with the groove), 8 and 9 (tongue and groove for PTFE gaskets): PN 0.1; 0.25; 0.6; 1.0; 1.6; 2.5 MPa (connecting dimensions and sealing faces — GOST 12815-80, row 1); steel loose flanges on a welded ring GOST 12822-80 (the flange and the welded ring of executions 1–5, 8, 9, Dy 10–500) |
| Couplings / Flexible sleeve-and-pin | GOST 21424-93: executions 1–4 (cylindrical and conical bore, long and short shaft ends); the coupling is an assembly of the half-couplings and the fasteners by the standard; the second half is chosen at insertion |
| Couplings / Flange | GOST 20761-96: executions 1 and 2 (long and short shaft ends), steel and cast iron; the coupling is an assembly of the half-couplings and the fasteners by the standard; the second half is chosen at insertion |
| Couplings / Longitudinally split | GOST 23106-78: executions 1 and 2 (with and without the fixing half-rings); the half-couplings, the half-covers, the half-rings and the fasteners of appendix 1 |
| Couplings / Elastic with a star | GOST R 50894-96: the main and the perspective series, executions 1 and 2 (long and short shaft ends); the half-couplings and the parts by the standard; the second half is chosen at insertion |
| Couplings / Cam-and-disc | GOST 20720-93: executions 1–4 (cylindrical and conical bore); the half-couplings and the parts by the standard; the second half is chosen at insertion |
| Couplings / Elastic with an intermediate disc | GOST 25021-93: executions 1–4 (cylindrical and conical bore); the half-couplings and the parts by the standard; the second half is chosen at insertion |
| Couplings / Hinged | GOST 5147-97: types 1 (single) and 2 (double), executions 1 and 2; the half-couplings and the parts by the standard; the second half is chosen at insertion |
| Couplings / Chain | GOST 20742-93: types 1 and 2 (single-row and double-row chain), executions 1 and 2 (cylindrical and conical bore); the half-couplings and the parts by the standard; the second half is chosen at insertion |
| Couplings / Gear | GOST R 50895-96: type 1 (with a split sleeve), executions 1 and 2, the largest bore; two hubs |
| Couplings / Safety | GOST 15620-93 (cam), GOST R 50893-96 (ball), GOST 15622-96 (friction, Mnom 6.3–2500 N·m): execution 1 (keyed bore); a coupling is one part |
| Couplings / Flexible with a toroidal shell | GOST R 50892-96, type 1: executions 1–4 (cylindrical and conical bore, long and short shaft ends); two half-couplings |
| Couplings / Sleeve | GOST 24246-96: types 1 (pins), 2 (parallel keys, executions 1 and 2), 3 (Woodruff keys); the sleeve and the fasteners of its type |
| Plain bearings / Bushes | metal GOST 1978-81 and bimetal GOST 24832-81 (type A — plain, B — flanged), copper alloy GOST ISO 4379-2006 (types C, F), sintered GOST ISO 2795-2001 (types A, B, C — spherical); for non-split housings GOST 11525-82 |
| Plain bearings / Half-liners | metal for split housings GOST 11611-82 — one half of a liner (two instances in a unit) |
| Connection parts / Spring rings for locking screws | GOST 2833-77 |
| Connection parts / Keys | parallel GOST 23360-78, parallel high GOST 10748-79, Woodruff GOST 24071-97, parallel guide keys fastened to the shaft GOST 8790-79 (types 1, 2, 3; and kits with GOST 1491 screws), tangential normal GOST 24069-97 (shafts 60–1000 mm) and heavy-duty GOST 24070-80 (shafts 100–1000 mm), taper keys GOST 24068-80 (types 1 with gib head, 2, 3, 4), sliding assembled keys with a pin GOST 12208-66 (types 1, 2) |
| Seals | rubber O-rings GOST 9833-73 / 18829-73 (static, moving and face joints), reinforced lip seals for shafts GOST 8752-79 (types 1 and 2), hydraulic U-packing seals GOST 14896-84 (types 1 and 3), chevron seals GOST 22704-77 |

The full list of the standards in the program (library, threads, tolerances, gears, welds, materials, drawings) is in the [“Supported standards”](standards.en.md) document.

Model notes:
- **Slotted screws and set screws** (GOST 1491, 17473…17475, 1476…1479, 8878, 11074, 11075) — a body of revolution with the end chamfer
  P × 45° (set screws — the end of the standard form: cone, flat, dog, cup) and a cosmetic thread with the pitch of the
  standard table. The straight slot of the headed screws is by GOST 24669 (the nominal width, the smallest depth for its
  head), under the cheese and round heads — the fillet by GOST ISO 885. Execution 2 of GOST 17473…17475 and the screws of
  GOST R ISO 7045…7047 have the cross recess of GOST 10753 (a conventional model: two crossed wedges for the screwdriver). A countersunk screw is placed with its head
  top flush with the part surface. For M1…M2.5, M3.5, M14, M18, M24 the thread of the model is designated with its pitch
  (“M1.6x0.35”) until the program thread table has these sizes.
- **Captive, adjusting, self-tapping screws, wood screws** (GOST 10336, 10338, 10341…10343, 13897, 11650…11652, 1144,
  1145) — a captive screw has a shank of the reduced diameter d1 between the head and the threaded part at the end; the
  adjusting screw is a threaded cylinder with a through square wrench hole and countersinks; self-tapping screws and wood
  screws have a 40° pointed end, the thread of a wood screw covers 0.6 of its length. The adjusting, self-tapping and wood
  screws are not offered by the bolted joint wizards.
- **Bolts, screws, nuts, the GOST 22032 stud** — with chamfers (the shank end P × 45°, hexagon corners — a 30° conical
  chamfer, on a nut — on both sides) and a **cosmetic thread** with coarse pitch (bolt thread length — by ISO 888); the
  nut bore is at the thread minor diameter. The thread does not change the body shape: on the drawing it is shown
  conventionally, and on “For printing with tolerances” export (section 9) it becomes real
  turns. Fillets under the head are not modelled.
- **Bearings** — simplified rings with the boundary dimensions from the table; the size name is the bearing designation
  (“36205K6”, “8206N”), in the specification — its GOST designation (bearing 36205K6 GOST 831-75; in Russian, as the standard writes it), even if the bearing was found by its ISO
  designation. ISO designations are taken from open interchangeability tables only where two sources confirm them;
  for GOST 27365 tapered bearings with the sign “A” — by the dimension series of the standard itself (“30206” finds
  7206A); designations with the signs “N”, “K”, “K6”, “K7”, the tapered 276..A, the self-aligning, paired and roller thrust
  bearings have none (the sources give no correspondence rules). Choose the type
  (“type”) first, then d, D, B (T, H). A bearing is put on a shaft in one action — insertion by attachments (below).
- **Insertion by attachments.** Items have **attachments** — places the item is put to: a bearing has “Shaft journal”
   and “Shoulder”, bolts, nuts, washers and eye bolts — an axis (“Hole”, “Threaded hole”, “Bolt or stud”) and “Bearing surface”, keys — “Keyway bottom” and “Keyway side”. In the library panel beside the picture of the item there is the
  “Attachments” group: click faces in the 3D view for every place and press “Insert by attachments” — the item is placed at once with its mates. For example, an eye bolt: click the threaded hole (the size
  follows its diameter) and the part surface around it.
- **Ring groove.** A retaining ring inserted by attachments cuts its groove itself into the part whose journal (or bore)
  it is put on: click the shaft journal and the flat face the ring rests against (a shoulder, a bearing face) — the cut
  “Groove” appears in the part tree, with the groove bottom and width by the standard. The groove is
  part of the part everywhere: in other assemblies, on the drawing, on export. It is changed only through the ring:
  replacing the ring rebuilds the groove, deleting the ring deletes the groove too; Ctrl+Z undoes the insertion with the
  groove. Mates on a journal split by the groove keep working.
- **Guide key GOST 8790** (type 1 — both ends rounded, 2 — one end, 3 — flat ends) — with two holes for the GOST 1491
  fastening screws with counterbores and a middle forcing hole. Inserted by its attachments into the keyway of a shaft
  (click the keyway bottom, its side face and, if needed, the keyway end), it makes the cuts “Keyway (<key>)” and
  “Screw hole (<key>)” in the shaft — holes for the screws to the thread depth of the standard; if the shaft already has
  the keyway, the keyway cut leaves it as is. Deleting the key deletes the cuts too. The groove **follows the ring**: move the ring (change its
  mates), change its size or move the shaft — the groove is rebuilt when you leave the assembly for a part or save the
  assembly; delete the mate of the ring with the shaft — the groove is gone. When the shaft is in **another file**, its
  groove is written into the shaft file when the assembly is saved. Grooves made by earlier versions of the program stay
  where they were (replacing the ring makes them follow too). The **prismatic key GOST 23360**
  (executions 1, 2, 3) and the **segment key GOST 24071** go **on a shaft journal**: click the journal cylinder, its end
  face (a shoulder or the shaft end) and, if needed, the hub bore — the key cuts the “Shaft keyway” of the depth t1 of
  table 2 of the standard itself (the segment key — along its arc) and the “Hub keyway” of the depth t2. The end of the
  prismatic key lies on the end face of the journal, the middle of the segment key — at D/2 from it; the distance is the
  instance variable a. The key section follows the journal diameter: the key 8×7×40 on a Ø50 journal becomes 14×9×40
  (the length is kept when the new section has it). Change the shaft diameter — the key and the keyways follow it when
  you leave the assembly or save it; when no section fits the diameter, the key shows a warning in the tree. Keys put
  into a ready keyway by earlier versions stay as they were. The keyway for the high key GOST 10748 is not cut on
  insertion from the catalog — the “Keyed joint” solution makes it (section 6f).
- **Set collars GOST 2832 and 3130** — a collar d × D × H with a threaded hole for a set screw (the thread is not shown,
  the hole is the tap drill; the second hole of collars with d above 30 mm, at 120°, is not shown in the model) or with a hole for a taper pin. Click the shaft
  journal — the size becomes equal to its diameter (a collar of another diameter is not inserted) — and, if needed, the
  face the collar rests against. The pin collar drills “Pin hole (<collar>)” through the shaft. The specification shows the
  collar mass from the appendix of the standard; the material and coating of the designation (default “20” — steel 20) are changed by an
  instance formula, e.g. “20.066”. The groove for the spring ring on the GOST 2832 collar is not modeled — the kit has it
  (below).
- **Kits** — the guide key GOST 8790 with two GOST 1491 screws, the set collar GOST 2832 with the groove, the GOST 1476
  set screw and the GOST 2833 spring ring, the collar GOST 3130 with the GOST 3129 taper pin, the adapter sleeve
  GOST 24208 with the nut and the lock washer GOST 8530 — are inserted as one element, by the attachments too. The parts of
  a kit are shown in the assembly tree under the element; the size of the element sets the sizes of the parts inside (the
  key screws — d0 × l1 of table 1 of GOST 8790). The freedom the kit leaves to its parts (a screw turning in its hole, a
  nut on the thread) can be taken by mates of the assembly — e.g. turn the nut with a slot to the tab of the washer; the
  base part stays on its attachments. The parts list has the row of the key or of the collar and the rows of the screws,
  of the spring ring, of the pin; a sleeve kit has one row — the designation of the sleeve by
  GOST 24208 — with the mass of the kit (by GOST 24208 the designation and the mass are those of the kit). Rows without a suitable part have no kit: the
  GOST 2832 collars with D 60, 180, 200 and more (no spring ring), the GOST 3130 collars d 10, 12 (no 3×25 pin), the sleeves
  with a trapezoidal thread.
- **Spring ring for locking screws GOST 2833** — a wire ring lying in a groove of a part over the heads of radial screws
  (e.g. of a set collar). The size is the part diameter D; inserted by attachments (the part cylinder and the groove
  wall), it cuts the groove “Groove (<ring>)” D1 × b of the standard.
- **Plain bearing bushes GOST 1978, 24832, GOST ISO 4379, 2795** — a plain, spherical or flanged bush (chamfers, oil holes and grooves
  are not shown). The size is “d/D×L” (GOST ISO 4379 — “d1×d2×b1”, GOST ISO 2795 — “d×D×L”, spherical “d×Ds×L”): one bore has every combination of the series of the
  outer diameter and the length from the table of the standard. Click the shaft journal (a bush of another bore is not
  inserted) and, if needed, a face: a plain bush rests on it with its end, a flanged bush with its flange, the sleeve going
  into the housing. The alloy in the designation of a GOST ISO 4379 bush (default “CuSn8P”) is changed by an instance
  formula, e.g. “Y-CuSn8P” for the 15° outer chamfer.
- **Blind end caps GOST 18511** — a flat, low or high cap with the fastener holes on the circle D1 (execution 1 — with
  counterbores for the screw heads; chamfers, radii and the spot faces for bolts are not shown). The size is “D”, the
  diameter of the housing bore (the outer diameter of the bearing). Click the housing bore (a cap of another D is not
  inserted) and, if needed, the end face of the housing: the flange rests on it, the spigot goes into the bore.
- **End caps with a recess for a cup seal GOST 18512 and with grease grooves GOST 18513** — a low or high cap with a hub
  and a hole for the shaft (GOST 18512 — with the seat of the cup seal; the grease grooves, chamfers and radii are not
  shown, the conical wall of the high cap is simplified). The size is “D×shaft”: the diameter of the housing bore and the
  diameter of the shaft or sleeve, e.g. “68×35”; the designation of a type 1 cap of execution 2 by GOST 18512-73 starts with “12-68×35”. It is placed like a blind cap.
- **Adapter sleeves GOST 24208** — a sleeve with the outer taper 1:12 for a bearing with a tapered bore, the threaded part
  for the nut and the slot of execution 1 (the thread, the split of the sleeve, the nut and the lock washer are not
  shown; the mass in the bill of materials is that of the set by the standard). The size is the designation of the
  sleeve (the series and the bore code, as in the standard). Click the shaft journal (a sleeve of another bore d1 is not inserted) and, if needed, a plane for the
  end face at the nut: the sleeve goes along the journal from it.
- **Elliptical caps GOST 17379** — a cap with the head of the depth D/4 (the 2:1 ellipse is shown by two tangent arcs, deviation ≈ 2 % of D; the
  weld bevel is not shown; the mass in the bill of materials is the reference one of the standard where it gives one).
  The size is “D×T” (“60,3×4”). Click the outer surface of the pipe (a cap of another D is not inserted) and, if needed,
  the end face of the pipe: the cap sits on the end with the head outward.
- **Sharply curved bends GOST 17375 (3D) and 30753 (2D)** — a bend of 45°, 60°, 90° or 180° (a package per execution and angle): the ring D × T
  bent with the radius R (F = R) (the weld bevels and the thicker wall Tv are not shown; the mass in the bill of materials is the
  reference one of the standard, for 45°, 60° and 180° of execution 2 — recalculated from 90° by the note of the standard;
  the standard gives no mass for 180° bends of execution 1 of GOST 30753 — there is none).
  The size is “D×T” (“139,7×4”). Click the outer surface of the pipe (a bend of another D is not inserted) and, if needed,
  the end face of the pipe: the bend sits with its end on the end face and goes away from the pipe; the rotation about the
  pipe axis stays free.
- **Tees GOST 17376** — equal and reducing (a package per execution): the run D × T and the branch D1 × T1 (the fillet r,
  the thicker wall Tv and the weld bevels are not shown; the mass in the bill of materials is the reference one of the
  standard, where the standard gives none there is none). The size is “D×T” for an equal tee (“76×7”) and “D×T-D1×T1”
  for a reducing one (“60,3×2,9-48,3×2,6”). Click the outer surface of the pipe (a tee of another D is not inserted) and,
  if needed, the end face of the pipe: the tee sits with the end of its run on the end face and goes away from the pipe;
  the rotation of the branch about the pipe axis stays free.
- **Reducers GOST 17378** — concentric and eccentric (a package per type and execution): a conical wall of the length L
  from the end D × T to the end D1 × T1, the eccentric one with one straight generatrix (the cylindrical portions at the
  ends, the fillet radii and the weld bevels are not shown; the mass in the bill of materials is the reference one of the
  standard). The size is “D×T-D1×T1” (“76,1×2,9-48,3×2,6”); where the standard gives the same sizes in two lengths, the
  length is added to the size (“57×3-45×2,5 L=60”), it is not part of the designation. Click the outer surface of the
  pipe (a reducer of another D is not inserted) and, if needed, the end face of the pipe: the reducer sits with its
  larger end on the end face and goes away from the pipe; the rotation about the pipe axis (the side of the eccentric
  offset) stays free.
- **Sockets, lock nuts and long screws GOST 8966, 8968, 8969** — steel connecting parts with the cylindrical pipe thread
  (the thread and the chamfers are not shown: the bore is the major diameter of the thread; the mass in the bill of
  materials is the reference one of the standard). The size is the nominal bore Dy (“50”). Click the outer surface of
  the threaded pipe end — the size becomes the one of the thread diameter — and, if needed, a plane: the end face of the
  pipe for a socket (the socket sits with its middle on the end face), the bearing face for a lock nut (the nut goes
  away from it), the end face for a long screw. A long screw is shown as an ordinary pipe GOST 3262.
- **Malleable cast iron sockets, elbows, tees and crosses GOST 8954, 8946, 8948, 8951** — the passages are shown as tubes
  with the bore of the major diameter of the thread and the wall after GOST 8944, with the beads at the ends with the
  internal thread and the ribs of the sockets (the thread is not shown; the mass is the reference one of the standard).
  On insertion, “Wall variant (GOST 8944)” can be chosen: variant 1 (the default) or variant 2 — the walls, the beads and
  the thread lengths of variant 2; the designation does not change, the mass of the caps GOST 8962 follows the chosen
  variant, of the other parts it is that of variant 1. The choice is offered for all the malleable cast iron parts of
  this and the next items except the nipples, the lock nuts and the plugs. The size is the nominal bore Dy (“40”). Click the outer
  surface of the threaded pipe end — the size becomes the one of the thread diameter — and, if needed, the end face of
  the pipe: a socket sits on it with its middle, an elbow, a tee and a cross — with the end face of the first passage,
  going away from the pipe along its axis; the turn of the branch about the pipe axis is set by a mate.
- **Reducing malleable cast iron elbows, tees, crosses and sockets GOST 8947, 8949, 8950, 8952, 8953, 8957** and **long
  sockets GOST 8955** — the same way. The size is the nominal bores joined by “×” (“40×25”: the run 40 with the branch 25,
  “25×15×20” — with two reductions). Clicking the threaded pipe end chooses the size by the thread diameter of the run (if
  there are several, the chosen one stays when it fits, otherwise the first fitting one); a fitting sits on the pipe with
  the end face of the run, a reducing socket — with its middle, the larger end over the pipe.
- **Nipples, plugs, caps, lock nuts and compensation sockets GOST 8956, 8958, 8961, 8962, 8963, 8967** — the same way,
  the size is the nominal bore. A cap sits on the pipe end with its inner bottom (the pipe inside the cap), a lock nut —
  with its bearing face, a compensation socket — with its middle. A nipple and a plug (external thread) go into a fitting:
  click its threaded surface and its end face — the hexagon of the nipple or the square of the plug sits on the end face,
  the threaded end goes inside; a steel nipple sits on the end face with its middle.
- **Elbows with the external thread of one passage (execution 2) GOST 8946, 8947 and 45° elbows GOST 8946** (executions
  1, 2) — the same way: an elbow sits on the pipe with the end face of the passage with the internal thread; the passage
  with the external thread is shown as a tube of the thread diameter with the wall after GOST 8944. A 45° elbow is shown
  as a bent tube (the bend radius on the axis is two outer radii), the lengths from the intersection of the axes to the
  end faces are those of the standard. The standards give no mass of these executions.
- **Flexible sleeve-and-pin couplings GOST 21424** (a package per execution) — an assembly of the half-couplings, the
  pins and the elastic sleeves by the standard, inserted as one instance and giving one row of the bill of materials
  (with the "not more than" mass of the standard). The size is "T-d" (the nominal torque and the bore: "250-40"). Click
  the cylinder of a shaft end (a coupling of another d is not inserted) and, if needed, the shaft end face: the first
  half goes on the shaft up to the end, the second beyond it; the second shaft can be picked too (its diameter is checked
  against the diameter of the second half). **The second half** of another execution and diameter of the same torque is
  chosen in the insertion window; the designation then gets its diameter and execution: "Elastic sleeve-pin
  coupling 250-32-1-40-4 GOST 21424-93". The second half of the couplings GOST 20761, R 50894, 20720, 25021, 5147,
  20742 is chosen the same way.
- **Flange couplings GOST 20761** (a package per execution and material — steel, cast iron) and **sleeve couplings
  GOST 24246** (a package per type and execution) are placed the same way. A flange coupling — two half-couplings of the
  length L/2 meeting with their flanges, with the bolts, washers and nuts of appendix A: the shaft end is in the joint
  plane. A sleeve coupling — the sleeve of the length L with the pins, keys, screw or ring of its type, the shaft end in its
  middle. The designation follows the example of the standard: flange — torque, bore, execution and material
  ("16-12-11", 11 — execution 1, steel; "16-12-12" — cast iron; with a second half — "16-12-11-18-21"); sleeve — type,
  execution, torque, bore ("2-1-280-38").
- **Longitudinally split couplings GOST 23106** are placed like the sleeve ones: the half-couplings, the half-covers, the
  fixing half-rings and the fasteners of appendix 1, the shaft end in the middle of the coupling. Safety couplings GOST 15620,
  R 50893, 15622 are one part on the shaft end, the hub for the gear or the sprocket at the outer end.
  **Couplings with a star GOST R 50894, cam-and-disc GOST 20720, with an intermediate disc GOST 25021, hinged GOST 5147,
  chain GOST 20742, gear GOST R 50895 and with a toroidal shell GOST R 50892** are placed like the sleeve-and-pin ones: the
  first half-coupling on the shaft end, the second beyond the gap; the star, the disc, the cross, the chain by the standard
  (the gear rims and the shell are not shown). The designation follows the example of the standard: torque, bore,
  execution ("125-28-1", "125-32-1"; the perspective series of GOST R 50894 — with the series letter before the torque;
  hinged and chain — torque, type, bore, execution: "140-1-20-1"; with a second half — "1000-2-56-1-60-2").
  A coupling with a toroidal shell GOST R 50892 can have several sizes D for one torque — its size is "200-40-200" (torque,
  bore, outer diameter), the designation of such sizes is the same.
- **GB couplings** (GB/T 4323, 5014, 5843, 5844, 5272) are placed the same way; the insertion window offers the bore of
  the first half (Y, J or Z with the keyway A, B or C — where the table gives them), the diameter and the bore of the
  second. The designation follows GB/T 3852: equal halves — "LT6 联轴器 38×82 GB/T 4323", different ones — a fraction
  "LT8 联轴器 ZC50×84/60×142 GB/T 4323". The couplings with the brake wheel LTZ, LXZ, LML and the brake disc LMP are
  packages of their own (the wheel and the disc of LML, LMP are a separate part of the assembly).
- **Pipe brackets GOST 24133…24136** — choose a bracket, then click the pipe in the 3D view: the bracket goes on it
  coaxially (a multi-seat bracket — with its upper left corner), slide it along the pipe and turn it about the pipe to the
  support. The size is the pipe diameter D; the dimensions are those of the standard table (the bracket in the free
  state, the height H is less than D); the stiffening ribs of execution 1 are not shown.
- **Flat welded flanges GOST 12820** — choose a flange, click the pipe and its end face in the 3D view: the flange goes
  over the pipe, the sealing face (the end of the projection) flush with the pipe end. The size is the nominal bore; Dy
  100, 125, 150 have rows with the letter of the pipe outer diameter (the Cyrillic letters A, B, V: 100A — pipe 108, 100B — 114). The weld chamfer is
  not shown.
- **Seat on a shaft** — the same mechanism. In the library panel choose a bearing, then click the cylindrical journal of the shaft in the 3D
  view — it appears in the places tree under the “Journal” node, and the bearing d becomes equal to the journal diameter by itself;
  press “Insert by attachments”. The program inserts the bearing and at once creates
  two mates — “Concentric” of the bore and the journal and “Coincident” of the reference
  face of the inner ring and the shoulder (the step next to the journal); only the rotation about the axis stays free,
  and a housing can be mated to the outer ring. The program finds the shoulder itself; if the journal lies between two
  steps (or there is no step), click the right flat face — it goes under the “Shoulder” node (clicking a chosen
  face again clears it). The framed node is the current one: a click in the view adds the face to it (a face of the
  other kind goes to its own place by itself); clicking a node makes that place current, the status line names it; an
  empty required place is marked “required”. If the bore diameter differs from the journal diameter or a wrong face is chosen, an
  explanation appears under the button and the assembly does not change. One Ctrl+Z undoes the seating.
- **Spring washers** are shown compressed to the thickness s (the spread ends are not modelled); **rings** — in the
  installed state, at the groove bottom; **keys** — form 2 (flat ends); rings, keys, pins and eye bolts have no thread and
  chamfers yet. The **fit bolt for reamed holes** (GOST 7817) has the plain shank d1 of the length l2 and the threaded
  part d, the split pin hole is not shown; the **stud for plain holes** (GOST 22042, 22043) has threads of the length b at
  both ends (fully threaded studs — from the ends to the middle).
- GOST 14034 center holes, key slots and eye bolt seats are not catalogue items but connection data (section 6f).

**Limitations:** insertion into assemblies only; a copy in the document cannot be edited directly; a standard with other
dimensions is a separate item (the old GOST and GOST R ISO are separate items; the ISO designation of a bearing does not
go into the specification); an assembly item may contain library parts (a bearing inside a “housing + bearing + cover”
unit — then the bill of materials has the row of the bearing besides the row of the unit), but the item's assembly is
rigid — no moving parts inside.

## 6f. Standard connections

A **connection** is a ready design method that the program applies by itself: you point at the place (a face, a hole, a
point) and choose options, and the program picks library parts (bolt, washers, nut, ring, key…) from the standards'
tables and makes the cuts needed (holes, tapped holes, grooves, slots). The methods ("solutions") are stored in the
library folders together with the parts (section 6e); a copy of the solution is put into the document, like a copy of a
library part.

**Connection wizard.** In an active assembly press the “Connection” button on the “Assembly” tab
(a "bolt with a nut through two plates" icon, after “Hole”). The “Connection wizard” panel
opens on the right, laid out as the library panel (the tree stays on the left; after “OK” or the cross of the header
the right panel hides):
- at the top — the list of solutions (e.g. “Bolted joint”) and under it the **places tree**
  “Connection places — click a place, then pick in the 3D view:” (Connection places — click a place, then pick in the
  3D view) — always visible whole, without scrolling; the selected (current) place is filled by clicking a part face in
  the view (face and point places accept only a planar face, an axis place a cylindrical face or another object on the
  axis, see below); under a place — what is picked: every face, axis, point on its own row with ✕ (remove), hovering
  highlights it in the view, a click shows it large; after every click the next unset required place is selected, pick
  another place by clicking it; what to pick now is always written in the status line at the bottom of the window;
- below (scrolling) — the picture of the fastener with the options beside it;
- option rows — the lists keep only the options with which the connection can be built (thread sizes that need a new
  measurement of the stack are checked in the background right after opening, and unsuitable ones leave the list a moment
  later; choosing options and entering the edit do not rebuild the parts — the heavy work is done after “OK”);
- “Where to cut:” — “In assembly” or “In parts” (below);
- “Connections: N” — how many connections will be created (the detailed plan — cuts with diameters and
  parts with designations — is the tooltip of this line); errors in red below it;
- at the bottom — the **connection scheme**: the fastener seen from the top on the left, then left to right along the
  axis in the order of assembly — the fastener, the washer under the head, the joined parts (conventionally, hatched),
  the washer under the nut, the spring washer, the nut, the split pin — in the proportions of the chosen sizes; the
  scheme changes with every choice (a washer “none” is not on it), the tooltip over a part gives its title and
  designation; after a calculation error the scheme of the last valid choice turns grey;
- “OK” (or ✓; available when the calculation passed without errors) creates the connection, the cross of the header
  (✗, Esc) changes nothing.

![Connection: the button](images/en/ref-joint-01.png)

![The connection wizard: the places tree and the first face](images/en/ref-joint-02.png)

![The connection wizard: the second face](images/en/ref-joint-03.png)

![The connection wizard: OK](images/en/ref-joint-04.png)

**Example: bolted joint.**
1. An assembly of two plates lying on each other; “Connection” → “Bolted joint”.
2. Click the top face of the upper plate — this is “Face under the head”, and the click point is
   “Point on face”. Then the wizard asks for “Face under the nut”
   — turn the view (e.g. “Isometric ▾ → Bottom”) and click the bottom face of the lower plate: the
   bolt length is picked by the stack between these two faces; until both faces are given the wizard computes nothing.
   The face under the nut is needed only where the second side of the stack picks the fastener: a bolt with a nut and a
   stud for smooth holes, rivets, a split pin; a screw without a nut, a stud, a set screw and pins go by one face (the
   stack — along the axis to the end of the parts).
   The nuts go onto the face under the nut, and the holes are cut only in the parts between the face under the head and
   the face under the nut — what lies beyond the face under the nut (say, the second flange of a coupling) is not cut.
   **Several bolts at points:** click “Point on face” in the places tree and then more points on the same face — a
   bolt at every point (“Connections: 1, bolts: N”); on “OK” the program creates a sketch on the
   face with these points — open it in the tree to dimension the points, and every point added to it is one more such
   bolt. If there is already a hole, pick its cylindrical face as “Hole axis” instead of the point.
   **Several holes at once:** click “Hole axis” in the places
   tree and then all the holes you need (a second click removes an axis, so does ✕) — you get one connection with a bolt
   on every axis, and the bolt length is picked for every axis by its own stack (“Connections: 1, bolts: N”); in the tree all its bolts, washers and nuts are under it. A hole can be
   given not only by its cylindrical face but also by its circular edge (rim), a sketch circle or point at its center, a
   reference axis on its axis; the “All identical holes of the part” button adds the axes
   of all the holes of the same part with the same diameter and direction as the last picked axis (a hole pattern).
   Editing a connection opens it with all its axes; you can add or remove axes the same way — they stay in this
   connection. Files where every axis had a connection of its own open as they are.
   **Any order:** after the two faces the wizard waits for the places at once (the hint “Pick the places…”) — click
   the holes, their rims, axes or a sketch point of the bolt points sketch without switching anything in the wizard;
   or the other way round — the places first, then the faces. The first place given replaces the point of the first
   click. The places may be mixed in one connection: to the chosen holes add sketch points or clicks on the face under
   the heads where there are no holes — a bolt goes into every hole and to every point. An object the wizard cannot take now is ignored — the wizard says what it waits for. A fastener placed into
   a ready hole of the same shape gives no warning; a cut that missed (nothing at its place or a hole of another
   shape) gives the warning “The connection cut … missed the part …”.
3. Options: “Fastener” — bolt GOST R ISO 4014 (default) or GOST 7798, screws GOST R ISO 4017, 4762, GOST 11738,
   stud GOST 22032; “Thread”; “Hole series” — “Fine”, “Medium”, “Coarse” (GOST 11284 /
   ISO 273); “Washer under the head”; “Nut” — GOST ISO 4032, GOST 5915 or “No nut (thread in the part)”; “Washer under the nut”. Every washer is one
   list: “none” or a flat washer standard — GOST 11371, large GOST 6958 or small GOST 10450 (both flat washers of
   one standard and of the fastener thread size); “Spring washer” — “none” or a GOST 6402 type:
   light, normal, heavy, extra heavy (the list holds only the types that have the chosen thread: extra heavy — from M10). The spring
   washer goes under the nut, without a nut — under the screw head; its height counts in the fastener length. The
   “Fastener” list is always full, also when the joint is edited; when the chosen fastener has no current thread,
   “Thread” goes to M10 (or the nearest available one).
   **Length:** while the “Pick the length automatically” check box is on (it is by default), the fastener length is
   picked anew on any change — the faces and the stack thickness, washers, nut, standard, and when a part gets thicker;
   if no length of the standard fits, the nearest one is taken and the wizard says so. A length chosen by hand in the
   “Length, mm” list clears the check box and does not change any more.
   In the 3D view of an assembly the fasteners placed by the wizard are slightly reddish, and library parts without a
   color of their own are slightly bluish; a color given to the instance in “Properties” wins.
4. ✓. Plates of 10 + 12 mm, M10, medium series, both washers and a nut give Ø11 holes and an M10×45 bolt; make the
   second plate 20 mm thick — the bolt changes to M10×50 by itself.

The fastener length is chosen from the thickness of the stack of parts (with the washers) the axis crosses from the given face: a bolt
sticks out of the nut by at least two thread pitches; a screw without a nut is screwed in by at least d, the last part
gets a tapped hole, the others clearance holes.

**Any fastener of the library.** The “Fastener” list has every bolt, screw and stud of the library (and the “Nut”,
“Washer under the head”, “Washer under the nut”, “Spring washer” lists — every nut and washer), also the elements with an
item kind you added to your library: the wizard finds them itself. The joint follows the kind of the fastener:
- **bolt, screw** — clearance holes and a nut (or “Nut: none” — the thread in the last part);
- **fitted bolt** (GOST 7817) — the hole by the shank diameter with the H7 tolerance;
- **countersunk or raised countersunk screw** — a countersunk hole for the head, no washer under the head;
- **set screw** — a tapped hole in all parts but the last, the screw end flush with the face, the length — the longest
  one not longer than these parts;
- **stud** — screwed into the last part, the nut on the face side;
- **stud for smooth holes** (GOST 22042, 22043) and **flange stud** (GOST 9066, types A and B, execution 1) — clearance holes and nuts on both sides.
The nut must have the thread of the fastener: a fine pitch nut (GOST ISO 8673) for a coarse pitch bolt is shown in the
list but unavailable — hover over it, the tip tells why. A nut of a strength class below the bolt's is unavailable as
well (a class 5 nut with an 8.8 bolt — a class 8 or higher nut is needed), and so is a nut for another wrench size than
the bolt head (the tip “The head and the nut take different wrenches”); low nuts (class “04”, “05”) are not checked by
the class.

**Slotted or castle nut with a split pin.** Pick a slotted or castle nut in the “Nut” list (GOST 5918, 5919, 5932, 5933
— both executions, GOST 2528, 5935; every diameter of these nuts, up to M48) — the joint puts a GOST 397 split pin
through two slots and makes a cross hole for it in the bolt shank; the split pin size follows the table of the nut
standard for its execution (castle M12 — 3.2 × 25, slotted M12 — 3.2 × 32 …), the split pin and the nut are rows of the
bill of materials. The bolts and holes of the wizard cover the whole row of the standards (clearance holes by GOST 11284): a bolt
GOST 7798 or GOST R ISO 4014 M24…M48 stands with the default nut and washers, a bolt GOST 7798 — also with a castle nut
without changing the fastener type (under a bolt 8.8 the nuts of class 5 are unavailable with the reason). A thread missing in the table of a nut or a washer (M56, M64) is unavailable in their list with the
reason; without flat washers the joint is built with it too.

**What is created.** In the assembly tree — the “Bolted joint1” feature with its fasteners under it. The
fasteners are fixed on the connection axis and are shown in the view, interference, mass and specification of the
assembly; other parts cannot be mated to them. When the parts themselves change (plate thickness, shaft diameter), the
connection picks the cuts and fasteners again on rebuild. A double-click on the connection opens “Edit connection”
(places, options, where to cut; the solution itself does not change); while editing, the assembly is shown as it was
before this connection: its fasteners (and those of connections created after it) are hidden, the parts are shown without
its holes — the faces under the bolt can be picked again.
If the wizard panel does not fit the height (a small screen), its content scrolls, while the scheme and “OK” are
always visible at the bottom. Deleting the connection removes
its cuts and fasteners; creating, editing and deleting are one undo step each.

**Where to cut** — in the wizard (“Where to cut:”) and, as the default for new connections, in the program settings, the
“Library” section (“Where to cut connections”):
- **“In assembly”** — the holes exist only in this assembly, the part documents do not change (like the
  assembly “Cut”, section 6a);
- **“In parts”** (default) — every cut becomes a feature in the part document, e.g. “Hole (Bolted joint1)” with a
  connection icon: the hole is seen in the part opened alone, on its drawing, in exports and in all its instances. Such
  a feature is edited only through the connection (editing, renaming and deleting it directly tell you to edit the
  connection). Parts from other files are rewritten when the assembly is saved (undo in the assembly does not roll that
  back); library parts are still cut only in the assembly. When the assembly owning a cut is gone, right-click the cut
  in the part tree — “Detach from the connection”: the cut stays as an ordinary feature of the part (it can be deleted,
  suppressed, renamed; its tooltip says “Detached from connection …”).

**Supplied solutions:**

<!-- table is not sorted, rows are added at the end -->

| Solution | Places | What it does |
|---|---|---|
| “Bolted joint” | face under the head; hole axis or point on the face | holes, fastener, washers, nut (example above) |
| “Retaining ring on a shaft” / “Retaining ring in a bore” | the shaft (hole) and its end face | a GOST 13940–13943 groove at the given “Distance from the end face to the groove” and a ring (shaft Ø20 — groove Ø18.6 × 1.4 and ring A20 GOST 13942-86); after the GOST rings the “Ring” list has every ring of the library of the same purpose (on a shaft — GB/T 894, in a bore — GB/T 893, types A and B): the groove follows the table of the chosen standard (shaft Ø20 with GB/T 894 type A — groove Ø19 × 1.3) |
| “O-ring in a groove” | the shaft (piston) or the housing bore and the end face | the groove of the GOST 9833 seat (static or moving joint) at the given “Distance from the end face to the groove” and a GOST 18829 ring — on a shaft by the cylinder diameter `D`, in a bore by the rod diameter `d`, of the smallest section (shaft Ø25 — ring 021-025-25, groove Ø21.3 × 3.6) |
| “Lip seal in a housing bore” | the shaft and the end face of the housing; optionally the shaft end | the bore in the housing by appendix 2 of GOST 8752 (deeper than the seal, a 20° lead-in chamfer) and a lip seal of type 1 or 2 at the bottom of the bore by the shaft diameter and the chosen series (shaft Ø30, series 1 — seal 30×52, bore Ø52 of the depth 12 with the chamfer 1.5); with the shaft end — a 30° shaft chamfer (shaft Ø30 — down to Ø27.5). Documents saved before this change keep their former bore (Ø52 × 10) until the update from the library |
| “Chevron seal” | the rod (or the housing bore for the rod) or the piston, and the groove wall | the groove and a GOST 22704 set: for a rod — the groove in the housing up to the diameter `D`, for a piston — the groove on it down to the bottom `d`; the groove length — the height of the set for the chosen number of chevrons 2–10 (rod Ø20, 3 chevrons — set 20×30, groove Ø30 of the length 18) |
| “Hydraulic U-packing seal” | the rod (or the housing bore for the rod) or the piston, and the groove wall | the groove and a GOST 14896 seal of type 1 or 3 whose use fits the side; with a guard ring (fluoroplastic or polyamide, appendix 6) the groove is longer, the ring sits at the heel of the seal (rod Ø22, type 1 — seal 32×22, groove Ø32 of the length 8.5; with a fluoroplastic ring — 10.5); a side without a seal of this diameter is unavailable |
| “Keyed joint” | the shaft and the hub end face | shaft and hub slots and a GOST 23360 or 10748 key of the longest standard length not longer than the hub (shaft Ø30, hub 40 — key 2-8×7×40); a **guide key GOST 8790** (types 1–3, shaft from Ø22) — keyways by table 3 of the standard, the shaft keyway rounded as the key, two holes for the fastening screws in the keyway bottom, the key of the shortest standard length not shorter than the hub plus its travel (the “Hub travel” field; shaft Ø30, hub 38 — key 8×7×40, with travel 10 — 8×7×50) |
| “Lock with a slotted round nut” | the threaded journal of the shaft and the face the washer bears on (a bearing ring, a spacer, a shoulder) | a groove in the shaft for the inner tab of the washer along the journal, a tongued lock washer GOST 11872 (light or normal) and a slotted round nut GOST 11871 by the thread diameter (journal M30×1.5 — nut M30×1.5, washer 30, groove 4.8 mm); you make the thread of the journal, bending a tab into a nut slot is not shown |
| “Center hole” | the shaft and its end face | a GOST 14034 center hole of form A, B, C, E, R (arc generatrix), F or H (threaded) by the shaft diameter (shaft Ø40 — form R by the row D 30, F — M16, H — M10) |
| “Eye bolt” | face and point | a counterbored tapped seat and a GOST 4751 eye bolt of any size (M8–M100×6; the drill — GOST 19257) |
| “Segment key” | the shaft and the hub end face | the segment key GOST 24071, a disc slot in the shaft and a hub slot — series 1 (torque) or 2 (fixing); the key is in the middle of the hub, the field “Key offset from the hub middle” moves it along the shaft (two keys — two connections); the key is in the tree and in the bill of materials (the designation of GOST 24071, the key 5×6,5) |
| “Thread undercut” | the thread surface and the shoulder | a GOST 10549 (type 1, normal or narrow) or GOST 27148 undercut for an external or internal metric thread; the pitch — coarse by the diameter (for a hole — by the tap drill diameter); M20 — width 6, bottom Ø16.5; the undercut follows a change of the diameter |
| “Grinding wheel run-out groove” | the ground cylinder and the shoulder | a GOST 8820 groove (execution 1) by the diameter — outer or inner |
| “Shaper cutter run-out groove” | the neck at the rim and the rim end face | a GOST 14775 groove by the rim width — for a gear or a spline rim |
| “Radius or chamfer at the end” | the shaft and its end face | a 45° chamfer or an edge fillet by GOST 10948: recommended by the diameter (Ø40 — chamfer 2, radius 1.6) or from the rows of the standard |
| “Radius or chamfer at the end (GB)”, “Grinding wheel run-out groove (GB)” | as the GOST solutions | by China’s standards GB/T 6403.4 (recommended by the diameter: Ø40 — 1.6; the chamfer at 45°, 30° or 60° to the axis — the “Chamfer angle” list) and GB/T 6403.5 (by the diameter, e.g. Ø25 — the groove b1 = 2; an inner one — the width b2; the “Grinding” list — on the cylinder, on the shoulder face or on the cylinder and face — the groove in the cylinder, in the face or in both); listed only when the standards system “GB” is on in the program settings |
| “Lubrication groove (GB)” | the sliding surface (the bore of a bushing or a liner, a shaft) and the end face; for a liner — also “Split face” (click this place in the list of places, then the planar split face); for a thrust bearing — the cylinder (the axis) and the thrust face instead of the end face | a longitudinal lubrication groove by GB/T 6403.2 (table 1): “In the bore of a bushing (fig. 1 a)” or “On a shaft (fig. 1 e)” — the arc of the radius r to the depth t with the fillets R at the edges; the depth t by the diameter (up to 50 — 0.8; over 50 to 120 — 2; over 120 — 4) or chosen; “Number of grooves” 1–4 round the circle; “Groove length” from the end face (0 — through). At the liner split — grooves on both split lines: “V-shaped (fig. 1 c)” (a liner Ø40 — the depth 1.6, meeting the bore 4 mm from the split), “V-shaped and annular (fig. 1 b)” (also the annular groove B × f in the middle of the length), “radius (fig. 1 d)”; the depth by the diameter — the first row with B, f, b (Ø40 — 1.6), the forms of fig. 1 b, c are not offered for the rows t 0.8 and 1.0. Thrust bearing (fig. 2): radial grooves from the cylinder to the edge of the thrust face (or over “Groove length”), “Number of radial grooves” 1–8 (4), “one-way motion” — the 10° bevel on one side (“Bevel” in or against the direction of rotation), “two-way” — on both, “shaft end face” — the arc r to the depth t with the fillets 2.5r; “Bevel run-out” — 1…1.5 r. Listed when the system “GB” is on |
| “Grinding wheel run-out groove at an edge (GB)” | the edge of an inner corner (click the edge in the view) and the ground face at it | a groove by GB/T 6403.5 along the whole edge: “Plane grinding (table 2)” — at the wall in the ground face, the width b (2–5) and the depth H (0.5–1.0) with the fillets r, a 90° step; “V-shaped guide (table 3)” — a slot along the bisector of the width b, h deep from the exits of the walls (b 4 — 2.5); “Dovetail guide (table 4)” — the angle 30°–60°, the slot b = h by the height of the guide (20 high at 55° — 4 mm); “Rectangular guide (table 5)” — a 90° step, the 45° slot by the height (30 — b 3, h 2); the forms the angle of the faces does not suit are not offered; clear “Size by the height of the guide” to choose the row of tables 4, 5 yourself; listed when the system “GB” is on |
| “Lubrication groove on a plane (GB)” | a flat face and a point | a lubrication groove by GB/T 6403.2 through the point along the X or Y axis over the given length: “120°, width B” (fig. 3 a, B 4–16), “Straight walls, depth t” (fig. 3 b), “Walls at the angle α, depth t” (fig. 3 c: α 15°, 30°, 45°; t 3–5), “Radius r, depth t” (fig. 4: t 1, 1.6, 2); the edges rounded R0.5; listed when the system “GB” is on |
| “Straight-sided splines” | the outer cylinder of the shaft or the hub bore and the end face | GOST 1139 splines of the light, medium or heavy series over the given length; spaces on a shaft, slots in a hub; centering by d, D or b (the hub tolerance field in the report); the box “Selection by the load mass” picks the thread by “Load mass, kg”, “Number of eye bolts” and the sling direction (“along the eye bolt axis”, “at 45° in the ring plane”, “at 45° off the ring plane”) by the load capacity of table 2 of GOST 4751: 250 kg on one eye bolt along the axis — M12 |
| “Involute splines” | the tooth tip cylinder of the shaft or the hub bore and the end face | GOST 6033 splines (30° pressure angle) over the given length: the module, the nominal diameter D — by the picked cylinder (the box “Nominal diameter by the cylinder”) or from the row of table 2; involute spaces on a shaft and in a hub, a shaft and a hub of one size mate; centering by the flanks or by the major diameter and the fit (the tolerance field in the report) |
| “Shaft end” | the shaft and its end face | a cylindrical GOST 12080 end (chamfer) or a conical GOST 12081 end (taper 1:10 and the threaded end), long or short execution |
| “Tool cone” | face and point | an internal Morse or metric GOST 25557 cone or a 7:24 GOST 15945 cone |
| “T-slot” | face and point | a GOST 1574 T-slot along X or Y over the given length |
| “Pin” | face; hole axis or point on the face; far face of the stack (as the nut face — the length is chosen up to it) | a hole through the stack (parallel H7, taper 1:50, for grooved pins with a head GOST R ISO 8746, 8747 — H11, countersunk 75° for the countersunk head) and any pin or split pin of the library (GOST 3128, 3129, 9464, 9465, 24296, 12207, 14229, GOST R ISO 8746, 8747, split pins GOST 397…) of the shortest standard length not shorter than the stack (for a split pin — plus 2 diameters to bend the legs, the hole — the nominal diameter); a pin with a head is placed with the head over the face (plates 10 + 12, pin GOST R ISO 8746 Ø6 — 6 × 25, hole Ø6 H11) |
| “Riveted joint” | face under the manufactured head; hole axis or point on the face; far face of the stack (as the nut face — the length is chosen up to it) | a hole 0.1 mm larger than the rivet diameter (countersunk for a countersunk head) and any rivet of the library of the shortest standard length not shorter than the stack plus 1.25 diameters for the closing head (plates 10 + 12, rivet GOST 10299 Ø4 — hole Ø4.1, length at least 27); a blind rivet with a break pull mandrel GOST R ISO 15977…15982 — by the grip range of the table of the standard (plates 3 + 4, Ø4 — 4 × 12 for the grip 6.5…8.5; a stack thicker than every range — the longest one with a warning); a rivet of increased accuracy GOST 14797, 14798, 14801 — by GOST 14802: the hole and the length by the table of the standard (plates 2 + 3, Ø4 — 4 × 10), the closing head is shown — flat by the standard or countersunk (the “Closing head” list: a countersink of the far face, the rivet flush); for the other rivets the closing head is not shown |

**Recording your own solution** — “File” → “Record solution” (available when an assembly is
active). A solution is recorded on an example: in the open assembly you point at the inputs, and the panel shows the
result at once.
- “Name”, “Section”, “Description”;
- “Inputs” — “planar face”, “cylindrical face”, “Point on face” (a point comes after its face): “Add input”, select the input in the list and click a face in
  the view; inputs have measurements for formulas (`cyl1.diameter`, `face1.depth`);
- “Measure the part stack, probe radius” — the thickness of the stack of parts
  along the axis (`pack.thickness`);
- “Tables” — library parts or “Hole table (built-in)”;
- “Rules” — “Formula” or “Table row lookup” (Table row choice:
  column, condition, expression, order); the “Names for expressions” hint lists the names
  available;
- “Outputs” — “Cut by revolved body”, “Cut by block”
  or “Library part”; for a cut — which parts to
  cut (the input's part or the stack parts);
- “Result” — the calculation on the example, as in the wizard.

Also in the recording panel:
- the “Optional input” check box — the input may be left unset when applying;
- “Own table (CSV)” in the table list — type the table text (the first line — `name` and the columns, then rows, cells
  are expressions: `10 mm`) and press “Add table”; an error in the text is shown with its line number;
- “Choices” — options the engineer picks in the wizard: “List” (options separated by commas), “Yes / no”, “Length”,
  “Value from a table” (`table.column`), “Table”; the default value;
- a “Table row lookup” rule has “More conditions” (`D >= 29 mm; t < 5 mm`), rules and outputs have “Applies when”
  (`c1 = true`, `c2 != deep`); a cut has “Thread” (`d; pitch; length`) and “Tolerance field”.

“Save as solution” writes it to the user library folder, and it appears in the connection
wizard at once. **Editing a saved solution** — in the same panel pick it in the list above the inputs and press “Open
for editing”; after the changes “Save as solution” replaces the package in its folder (connections already applied do
not change — they keep their own copy of the solution). Solutions with features the panel lacks (automatic picking and
“switches” of options, arcs, discs, prisms and patterns of cuts, the frame by an edge or by a split face) are edited in the `solution.json` file of the solution
folder — the panel does not open them and says why.

## 6g. Frames of profiles

A frame is a welded skeleton of profiles (angles, tubes, bars) along the lines of assembly sketches. Draw the
**skeleton**: assembly sketches with segments and arcs along the axes of the future members (sketches on different planes give a
space frame; construction lines are not part of a frame). Then press **“Frame”** on the “Assembly” tab.

The frame panel: on view — the group, the segments, “As a chain”, the member, the profile, the size, the corners, the
“Node” and “Member end” buttons; the rest is in the sections “▸ Profile placement”, “▸ Joint”, “▸ Node”, “▸ Member
end”, “▸ Plate”.

- **Profile** — a library element of the “profile” kind: find it by the search (“Angle 50”, “50x5”) and choose it in the
  list; “Size” — a row of the profile's table. Under “Anchor” the section of the chosen profile is shown with its
  anchor points; the current point is green.
  The supplied library (section “Profiles”) has equal angles GOST 8509-93 and unequal angles GOST 8510-86 (with the
  root and toe radii R and r of the standard; anchors — the heel and the flange toes), I-beams GOST 8239-89 and with
  parallel flange faces GOST 26020-83 (series B, Sh, K, D), channels GOST 8240-97 of the series U and P (with the slope of
  the inner flange faces as in the standard), pipes GOST 3262-75, seamless pipes GOST 8732-78 and 8734-75, square tubes
  GOST 8639-82 and rectangular tubes GOST 8645-68 (with the rounded corners used by the standard), electric-welded pipes
  GOST 10704-91, flat bars GOST 103-2006, round bars GOST 2590-2006 and square bars GOST 2591-2006; the section “Aluminium
  profiles” has extruded H-sections GOST 13621-90, angles GOST 13737-90 and 13738-91, channels GOST 13623-90 (the size is the
  profile number of the standard, for example “430040”), tubes GOST 18482-2018 and 18475-82 (round, square and rectangular) and a simplified **T-slot
  profile** for machine frames (series 20×6, 30×8, 40×8, 40×10, 45×10: the side and the slot width; the shape of the slot
  cavity is our own, not the section of any manufacturer, the mass is approximate). Inserted into an assembly as a part, such a profile is a 1 m piece.
- **Segments** — click the skeleton lines in the 3D view: with “As a chain” one click takes all segments of the sketch
  joined end to end (all sides of a rectangle at once), without it — one segment; a second click removes it. Each segment
  becomes a separate member of the frame, each arc — a **bent** member (the section follows the arc; the blank length is
  taken along the skeleton line). An arc tangent to its neighbouring segments (a rounded corner of a rectangle) joins them
  without cuts.
- **Anchor** (the “Profile placement” section) — which point of the section lies on the skeleton line: the centroid, the corners and side middles of the
  bounding box or points of the profile itself; “Offset X, Y”, “Rotation” and “Mirrored” turn and move the section. “Up”
  of the section is the normal of the skeleton sketch plane.
- **Corners** — what to do where the ends of two members meet: “Miter” (a cut along the bisector), “Butt, the first /
  second runs through” (one member passes, the other stops at it), “No treatment”; the “Gap” for welding and the bending are in the “Joint” section. Where three
  or more members meet the program warns you — set a trim at the extra ends (below).
- **Groups** — “+” adds a group with its own profile and rules; a click on a segment of another group moves it into the
  current one. Where members of different groups meet, it is a butt joint; the member of the earlier group runs through.
- **Member** — choose a segment in the “Member” list to give it its own profile, size, anchor or rotation (it is marked
  “*” in the list); “Reset” returns it to the group's rules.
- **Joint** — press the “Node” button and click a point of the skeleton in the 3D view where two members meet (a click
  on a point picks the node without the button, too): the “Node” section opens, its “Joint” row names them, and this
  joint can get its own “Joint corner” (“Miter”, “Butt”, “No treatment”), the member that “Runs through” and a “Joint
  gap”; the other joints keep the group rule. “Reset” in the joint gap row returns the joint to the group rule. Pressing “Node” again lets
  the node go.

- **Gusset** — at the chosen joint, in the “Gusset” section inside “Node”, the “Gusset” check box puts a triangular plate into the corner of the two members:
  “Legs” along the members, “Corner chamfer” (a cut-off corner for the weld), “Thickness” and “Position” — “At the
  section center” (in the frame plane, from the inner corner of the members), “On top of the sections” or “Under the
  sections”.
- **Member end** — choose a segment in “Member” and press the “Member end” button: in the section that opens choose
  “Start” or “End”, and for this end:
  - **Trim** to another member, a gusset plate or a part of the assembly (the “To” list): “Along the target face” — a
    plane cut along the nearest face of the target, “Square at the target” — a square cut where the axis enters the
    target (fit for a saw), “To the target shape” — the end goes through the target and is cut to its shape (a tube
    “saddle”). The member is extended if it does not reach the target. “Trim gap” leaves a gap; a negative gap is an
    overlap onto the target. A trimmed end is not part of a joint — this is how joints of three or more members and
    T-joints are made.
  - **End cap** — a plate on the end: “Outer” (by the outer contour of the section, outside the end) or “Inner” (by the
    inner contour of a tube, inside); “Thickness” and “Inset” from the contour. On an oblique end the cap follows the
    cut plane.
- **Gusset plates** — joint plates of trusses of any contour: draw the contour as a closed assembly sketch, then press
  “+” in the header of the “Plate” section (the list of the plates with “+” and “−” is on view with the section
  collapsed); “Contour sketch”, “Thickness” and “Position” (centered on the sketch plane, along the
  normal or against it). Anchor truss bars at the centroid (“Centroid”), set the joints to “No treatment” and cut the end
  of a bar “Square at the target” to the gusset plate with a negative gap (an overlap).

The members of a frame, the end caps, gussets and gusset plates (plate rows are named by their thickness) are listed in
the tree under the frame row: a click on a row selects the member in the view, a click on a member face in the view marks its row.
Plates take the material of their member's profile. To change a frame, double-click its row.

**The frame in the bill of materials and on the drawing.** The members and plates of a frame are in the bill of
materials of the assembly under “Parts” as parts without a drawing: identical blanks are one row with a quantity, the
name is the profile designation and the length (“Bar 40×20, L = 1000”), of plates the thickness and size (“Sheet 4,
40×20”); the assembly mass includes the frame. An item number on a member (and “Place item numbers”) shows the number of
its row. On an assembly drawing the view menu has “Cut list table”: a table right of the view with the items, names,
lengths, cut angles (“in plan” and “in plan/bevel” at each end), quantities and masses; it follows the frame edits, its
cells are not edited. The table menu has “Save as CSV…”: the same rows into a file for cutting. **Frame or truss
scheme:** a main view of an assembly has the check box “Frame scheme” in the view block: instead of the image the view
keeps the member axes (thick solid lines) with the lengths along them — a geometric scheme (bent members as arcs; plates are not
shown on the scheme).

**Holes and slots in members.** “Cut” and “Hole” of the “Assembly” tab cut frame members too: the “Instances” list of the
panel shows, after the instances, the members and plates of frames (“Frame1 / Bar 40×20 (1)” — the member number in the
frame); check the ones you need and the cut goes only through them (nothing checked — through everything it touches,
members included). A cut member is a separate row of the cut list. **Extract a member into a part:** the menu of a member
row under the frame in the tree has “Extract into a part”: an ordinary part with the member body (the profile material)
appears with its instance at the same place; the assembly cuts that cut the member now cut that instance, so the shape and
mass stay the same. From then on the part is not linked to the frame: frame edits do not change it (the neighbouring
members at the node are treated as before). Not yet available:
circles and splines in the skeleton and choosing the material of plates — they will come in later versions.

## 6h. Strength analysis

A strength study shows how a part or an assembly is loaded by the given forces: stresses, displacements and the safety
factor. It is a reference calculation — a linear elastic model; check the result.

**Create a study.** The **«Strength»** button of the «Analysis» ribbon tab (shown for a part, a body and an assembly) creates a study
of the active part, body or assembly and opens its panel over the 3D view. Studies are in the tree under «Analysis»; on
the right of each is its state mark: «○» not computed, «⟳» computing, «✓» ready, «!» outdated (the model or the study
changed after the calculation), «ⓧ» error (the tooltip says what is wrong). A double click on a study opens the panel;
its menu has «Edit», «Compute», «Show results», «Rename», «Suppress» and «Delete»; the menu of the «Analysis»
node has «New strength study».

**Definition** (the first tab of the panel):

- **Materials** — the material of every part comes from its properties (Young's modulus, Poisson's ratio, density,
  yield strength). The link «Change material» or «Assign material» opens the properties of the part. Without a yield
  strength the safety factor is not computed; for materials with approximate properties the analog material is shown.
- **Mesh** — «Coarse», «Medium», «Fine» or the element «Length». A finer mesh is more accurate but takes longer.
- **Fixtures** — select faces in the 3D view and press «Fixed» (the face does not move), «Slider» (a planar face slides
  in its plane) or «Cylindrical support» (the cylinder does not move radially; the check boxes «Fix along the axis» and
  «Prevent rotation»).
- **Loads** — «Force on faces», «Pressure», «Torque», «Gravity», «Remote load»; the value is an expression with units
  (`2 kN`, `1 MPa`, `= F`), the direction — along the normal or along X, Y, Z, «Reverse» — the opposite way. Select
  faces and press «Add load» (gravity needs no faces). The model shows the fixture symbols and the load arrows.
- **Contacts** — in an assembly the touching faces of different parts are glued; «Find contacts» lists the pairs, a
  cleared check box excludes the pair from the study.
- **«Compute»** — the study runs in the background and the window stays responsive: the bar shows the progress,
  «Cancel» stops it. Errors are shown under the buttons: for example, a part without a material — with the link
  «Assign material», a part that is not held — with the list of its free motions.

**Results** (the second tab opens by itself when the calculation ends): a colour map on the part in place of its usual
look and the legend in the top right corner.

- «Quantity» — von Mises stress, displacements, principal stresses and components, safety factor; «Stress unit» (Pa …
  GPa) and «Force unit» (N, kN).
- «In bands» — 10 colour bands instead of a smooth fill; «Scale minimum» and «Scale maximum» set the limits by hand.
- «Deformed shape» — «Auto» (the displacements are magnified to be visible), «1:1», «Undeformed» or a «Custom» scale;
  «Original shape outline» shows the undeformed part translucent; «Show mesh» — the elements.
- «Section» — the map on a plane across the X, Y or Z axis with an offset.
- **Probes** — click the map: the value at the point appears in the list and as a numbered cross in the view; «Copy»
  puts the list on the clipboard. Triangles with numbers in the view mark the largest and the smallest value.
- **Summary** — the largest stress and displacement, the smallest safety factor, the sum of the support reactions and
  the sum of the loads (they should match), mass, mesh and time, remarks (safety below the required one, stress above
  the yield strength, too large displacements); below is the report table.
- «Check convergence» — three calculations on an ever finer mesh; the report shows whether the values converged.
- «Save CSV» — the report and a separate file of the values at all nodes; «Save image» — a picture of the view with the
  map, the legend and a caption.

The **«Result»** button of the «Analysis» tab turns the result over the part on and off (with no open study — of the last
study of the active part or assembly).

After a model edit the result is marked «outdated» and stays visible; press «Compute» to calculate again. The result is
kept in the document cache: a file opened again shows it without a new calculation.
## 6i. Motion of mechanisms

An assembly with moving parts can be moved: set the limits of mate coordinates, rock a part within its limits, drive
the mates over time with checks of the stops and collisions, see the trace of a point and record a video.

**Mechanical mates.** The type list of the “Mate” panel has, after a separator, the “Mechanical” group: “Revolute”
(a turn about the common axis), “Slider” (a shift along the axis), “Cylindrical” (a turn and a shift), “Planar” (a shift
in the plane and a turn about the normal), “Ball” (a turn about the common point), “Pin in slot” and “Universal joint”.
The objects are as for a concentric mate: axes or cylindrical faces, planes for “Planar”, sphere centres for “Ball”. The
free motions of a mate are its **coordinates** (angle, stroke, shifts X and Y).

**Limits.** “Distance” and “Angle” have the “Mode” list — “Value” or “Limits”: in the “Limits” mode there is no value,
the part moves between “from” and “to”. The mates with coordinates have the “Limits” checkbox and a “from … to” row per
coordinate (an empty field — no limit). A mechanism with limits stops at the limit — when dragged, rocked and in a
motion study.

**Gear mate.** “Ratio” — “by the teeth” (by the tooth counts of the rims) or “by hand” (the gear ratio in the value field);
the “Reverse direction” checkbox reverses the turn of the driven gear.

**Rock.** The “Rock” button of the “Motion” tab opens the panel of the mate selected in the tree with a slider: move the
slider or type a value (Enter applies it) — the part moves within the coordinate limits, at a limit the status line says
“At the limit”. ✓ keeps the mate together with the new position in one undo step, ✗ returns the previous position.

![The mate panel: limits and “Rock”](images/en/ref-motion-03.png)

**Motion study.** The “Motion” ribbon tab is shown while an assembly is active. The “Motion study” button creates a
study (the “Motion” node of the tree) and opens its panel over the 3D view with the timeline below:

![The “Motion” tab](images/en/ref-motion-01.png)

- “Duration” and “Frames per second”;
- **Drives** — a row per drive: the mate (a mate of a subassembly too — “<instance> / <mate>”), the coordinate, the law
  (“speed” — constant or “start…end”, “table” — pairs “t:value; t:value”, “expression” — a formula of `t`), the unit
  (°/s, rpm, mm/s), “Back and forth” and “Repeat”;
- the “Check collisions” checkbox;
- **“Compute”** — the frames are computed with a progress bar and the “Stop” button; the report under the button names
  the stops (“Limit: … at t = …”), a jam and the collisions (parts, time and point); “Continue” computes on through the
  collisions; “Go to the frame and keep it” writes the shown position into the assembly.

![Motion study: drives, computing and the timeline](images/en/ref-motion-02.png)

**Timeline** — the buttons “To the start”, “Frame back”, “Play / pause”, “Frame forward”, “To the end”, the frame slider
with the event marks (a limit — blue, a jam — orange, a collision — red), the frame time, the playback speed (×0.25 …
×4), “Loop” and “Ping-pong”. The shown frame does not change the file; the parts colliding in it are highlighted.

**Extreme positions.** “Check extreme positions” (and the “Extreme positions” button of the tab) — a table of the
positions of the mechanism at the coordinate limits: the collisions in each and their volume.

**Trace.** Click a vertex or a sketch point in the view (the “Point” field), choose the frame — of the assembly or of an
instance — and press “Show”: the table `t, x, y, z`; “Save CSV…” — a file of the points, “Curve from the trace” — a
sketch (on a principal plane if the trace lies in it, otherwise a 3D sketch).

**Video.** The “Video” section of the panel has the format (MP4, GIF or PNG frames to a folder), the frame size (as the
view, 1280 × 720, 1920 × 1080 or custom) and the file; “Record video…” (and the “Record video” button of the tab) records
the frames of the study at its frame rate. The progress is in the bar of the panel, “Stop” ends the recording on the
frames written.

**Dynamics.** In the study panel the «Mode» list is «Kinematics» or «Dynamics». In dynamics the motion follows from the
masses, forces, friction and springs, not only from the drives; the drives of the study stay a prescribed motion of their
coordinates. The pages under the list:

- «Masses» — the part, the material, the mass, the centre of mass and the principal moments of inertia; the mass comes
  from the material of the part, as in the mass properties of the assembly; a number in the «Mass» column sets the mass
  by hand (a part without material needs it);
- «Loads» — a force or moment on a coordinate of a mate, or a force at a point; the value is an expression with units
  after the number, for example `20 N` or `0.1 N * 1 m`;
- «Friction» — on a coordinate: the sliding and static coefficients, viscous friction, the friction radius of a turn;
- «Springs» — linear between two points («A; B» — references as of mates) or torsion on a coordinate of turn: the rate,
  the damper, the free length or the preload;
- «Stop» — a condition on a coordinate, for example `q > 90 deg` or `v < 0 deg / 1 s`;
- «Calculation» — gravity and its direction, the tolerance and the largest step; after «Compute» — the summary (time,
  steps, energy residual, warnings), the list of quantities for the plot and the table, and «Save CSV…».

Friction and a spring on a coordinate can also be added from the menu of a mate in the tree — «Friction…» and
«Spring…». The frames of the dynamics play on the timeline like the frames of the kinematics; in the view the springs
are drawn as green signs, the forces and the chosen reactions of mates as red arrows.

**Kinematic scheme.** On an assembly drawing the “Kinematic scheme” checkbox of the view panel draws the conventional
symbols of the kinematic pairs of GOST 2.770-68 instead of the parts: revolute joints, sliders, gear meshes, screws and
cams.

**Bevel and worm rims.** The “Kind” list of the “Gear rim” panel has “Bevel gear GOST 19624” (on a conical face, with
the tooth count of the pair and the shaft angle), “Worm GOST 19650” (the diameter factor q, the starts, the kind ZA or
ZI) and “Worm wheel GOST 19650”; the “Gear” mate mates such pairs as it does cylindrical ones.

**One-sided sketch dimension.** The dimension menu has “Exact”, “At least (≥)” and “At most (≤)”: the dimension becomes
an inequality, the label reads `≥40` or `≤40`; the part stays within the bound, not exactly at the value.

## 6j. Molds

The **“Mold”** tab takes a plastic part to an assembled injection mold.

- **Draft analysis** is a view mode, not a feature: choose the pull direction (the X, Y or Z axis, the “Reverse” box) and
  the least draft in degrees. The faces are coloured by class: draft “+” (green), draft “−” (red), “needs draft” (yellow),
  vertical (blue), cross the parting (violet); the undercuts are orange and listed apart. The legend shows the number of
  faces of every class. Leave with Esc or “Close”.
- **Parting line** is a curve feature: the edges between the “+” and “−” faces along the pull direction.
- **Mold** is a part feature: the direction, the shrinkage (uniform or by axes, %; an empty field takes the middle of the
  shrinkage range of the part material from the material library), the block (a margin from the bounds or sizes, the
  radius of the vertical edges), the parting surface. The result is the “core” and “cavity” bodies.
- **Side core** — click the undercut faces in the view; the kind is a slide or a lifter.
- **Insert** — a sketch contour on the parting plane and a depth cut an insert out of the core or the cavity.
- **Feed system** — a runner along a sketch, a gate at a sketch point, a cold slug well.
- **Assemble the mold** (in a part with the “Mold” feature) makes a new mold assembly named after the part: the plates by GOST
  22065-76 and the other standards of the series, the pillars and bushes, the screws holding the plates, the sprue bush
  with its ring, the ejectors, the slides, the pockets and the cooling channels with plugs on their ends.
- **Opening** (in a mold assembly) — the “Closed”, “Open”, “Ejected” buttons and a slider: the moving half moves away,
  then the ejector pushes the part out. “Check the mold” (or the ribbon button **“Check the mold”**) looks for the
  interferences of the parts in the three positions, a short stroke and cooling channels too near the part; a row of
  the report highlights its parts.
- **Mold drawing** (in a mold assembly) makes a new drawing: the main view, the section along the sprue axis across the
  parting plane, the view onto the moving half, and the mold specification with the standard parts of the library.

## 7. Variables and expressions

The “Variables” button above the ribbon on the right — a table “Name | Expression | Value | Type”; all columns fit the panel. The “+” button above the table creates a variable — dimensionless, with the value `0` (type the unit — mm, degrees — in the expression yourself: `40 mm`; a number without a unit in a length field is taken in document units), “−” (or Delete) deletes the selected ones — several rows selected with Ctrl or Shift clicks go together, in one undo step, the ✕ cross in the top right corner hides the panel; name and expression are edited in place (double-click or F2; Enter applies, Esc cancels the cell edit).

The rows of the table are always in alphabetical order of names (case-insensitive; numbers in names by value: `Var2` before `Var10`); a new or renamed variable takes its place at once and stays selected.

Any numeric field — sketch dimension, depth, radius — accepts an expression: `= L`, `L/2 + 5`, `2*W`. Changing a variable rebuilds the whole model. Circular and invalid expressions are highlighted with an explanation; the model does not break. Deleting a variable that is referenced shows how many references there are and offers to undo. The `=` sign is optional: just the variable name (`L`) also binds the field to it. A typo in a name does not break the sketch: the value is not applied, and the field and the status bar show “Wrong variable name: L2. Did you mean: L.”. Renaming a variable that is already used in formulas asks whether to rename it in all formulas too: “Yes” renames it everywhere (a single Ctrl+Z undoes it all), “No” keeps the old name.


**Name hints.** While you type a name in an expression field (or in the “Expression” column of the variables table), a
list of matching names appears under the field: variables, sketch dimension names, functions (`sqrt(…)`, `max(…)` and
your own). Names that start with what you typed and names that contain it match (`dth` finds `width`). Tab or Enter
inserts the highlighted one (↑/↓ — choose another), Esc closes the list. For a variable of an assembly instance the
instance name comes first (`plate1.…`), after the dot — its variables. When a name is typed in full, no list appears and
Enter applies the field as usual.
**A sketch dimension name.** Type a name before the value in the dimension value field: `w = 40`. Such a dimension is a
variable of this part: its value can be used in another dimension of the same sketch (`w / 2`), in sketches below in
the tree and in the fields of features below (the depth `w / 4`); a reference dimension can have a name too — its value
is measured. The field of a named dimension opens with `w = 40`; another name (`width = 40`) renames the dimension with
every reference in the part, a value without a name removes the name. The name cannot be the name of a document
variable or of another dimension of the part — that is an error with an explanation; document variables and other parts
do not see dimension names.

Numbers may be typed with a comma (`2,5`). In a field holding a number, ↑/↓ change the value by a step (Shift — 10 times more, Ctrl — 10 times less); Tab moves to the next field.

**Functions and conditions in expressions.** Units (right after a number or after spaces: `10 mm`, `5kg`, `5 kg`; each also has a Russian name, written after a number the same way, except `lbf` and `psi`): length `mm`, `cm`, `m`, `km`, `um`, `in`, `ft`; angle `deg`, `rad`; mass `g`, `kg`, `t`, `lb`; area `mm2`, `cm2`, `m2`, `in2`, `ft2`; volume `mm3`, `cm3`, `m3`, `in3`, `l`, `ml`; time `s`, `ms`, `h`; force `N`, `kN`, `lbf`; pressure `Pa`, `kPa`, `MPa`, `GPa`, `bar`, `psi`. Compound quantities are written with operations on quantities: `10 N * 1 m`, `7800 kg / 1 m3`; dimensions are checked (`5 kg + 1 mm` is an error). A unit is recognized only right after a number: elsewhere the same name is a variable (`2 * t` is the variable `t`, `5 t` is 5 tonnes), so variables named `t`, `s`, `l` and the like are allowed. The number `pi`. Functions:

<!-- table is not sorted, rows are added at the end -->

| Function | Gives |
|---|---|
| `sin(x)`, `cos(x)`, `tan(x)` | trigonometry; a number without a unit is in the angle unit of the document (`sin(30)` = 0.5 in degrees) |
| `asin(x)`, `acos(x)`, `atan(x)`, `atan2(y, x)` | inverse functions — the result is an angle |
| `sinh(x)`, `cosh(x)`, `tanh(x)`, `asinh(x)`, `acosh(x)`, `atanh(x)` | hyperbolic functions and their inverses (the argument has no unit) |
| `exp(x)`, `ln(x)`, `log10(x)`, `log2(x)`, `log(x, b)` | exponent; natural, decimal and binary logarithms; logarithm to base b |
| `sqrt(x)`, `cbrt(x)`, `pow(a, b)`, `a ^ b` | roots (square, cube), power (`sqrt(S)` of an area is a length) |
| `abs(x)`, `sign(x)` | absolute value, sign (−1, 0, 1) |
| `floor(x)`, `ceil(x)`, `round(x)`, `trunc(x)` | rounding down, up, to the nearest, dropping the fraction |
| `mod(a, b)` | remainder (the sign of the divisor: `mod(-1, 3)` = 2) |
| `min(a, …)`, `max(a, …)`, `clamp(x, lo, hi)` | smallest, largest, x limited to lo…hi |
| `hypot(a, b, …)` | √(a² + b² + …) |
| `if(condition, yes, no)` | “yes” if the condition holds, otherwise “no”: `if(n > 7, 2 mm, 1 mm)` |

Comparisons `<`, `<=`, `>`, `>=`, `==` (equal), `!=` (not equal) give 1 (true) or 0; join them with `and`, `or`, `not`: `if(L > 100 and n < 4, 3 mm, 2 mm)`. Only the chosen branch of `if` is evaluated, so `if(x > 0, sqrt(x), 0)` is not an error for a negative x. A single `=` inside an expression is an error: a comparison is written `==`.

**Your own functions.** Type a name with parameters in parentheses in the “Name” cell — `f(x)` or `tooth(m, z)` — and a
formula of the parameters and other variables in “Expression”: `x * k`, `m * (z + 2)`. Such a function variable is
called in any field and expression like a built-in one: `f(5)`, `tooth(2, 20) / 2`. Inside the function's formula a
parameter wins over a variable of the same name; units are checked at the call (`f(3 mm)` — a length, `f(2)` — a
number). A wrong number of arguments, a function calling itself (directly or through another one) and a call of an
ordinary variable (`L(2)`) are errors with an explanation. Renaming a function (`f(x)` → `g(x)`) renames every call too;
removing the parentheses from the name makes it an ordinary variable again. Function names and the words `and`, `or`, `not` cannot name a variable; if a file of an older version of the program has a variable with such a name (for example `exp`), it is renamed on opening (`exp_1`) together with every formula, and the program says so.

**Variable types.** After the “Value” column comes the “Type” column; “Values” and
“Help” are fields of the **variable properties** under the table: click the variable's row, type and press
Enter. “Type” is a list: “Number”, “Integer” (a
dimensionless whole number: `7/2` or `5 mm` is an error), “String” (text, not evaluated; it cannot be used in
a number field), “List” — the value is chosen in the “Expression” cell from the “Values”
(the “Values” field of the properties: number expressions separated by “;”, e.g. `8 mm; 10 mm; 12 mm`); choosing an
item rebuilds the model — and “Text list”: the same, but the items are texts (`steel; brass; bronze`) and the value is
the chosen text; it goes into a designation (`Bushing ({mat})`), not into a number field. “Help” is a
description of the variable: it is shown as a tooltip at the name and value, at the variant table column, in instance
properties and when inserting from the library. Variable values can be put into a part designation: `Bolt M{d}x{L}`
with d = 8 and L = 40 gives “Bolt M8x40” in the assembly and the specification. For inch sizes — a format after a colon: `{d:frac}` —
an inch fraction (d = 6.35 mm or 0.25 in → “1/4”, 1.25 in → “1-1/4”; without an exact fraction down to 1/64 — a decimal in inches),
`{d:num}` — an ASME screw number (0.19 in → “#10”; not a number — as `frac`): `{d:frac}-20 UNC` → “1/4-20 UNC”.

**Variant tables** — the “Variant tables” block under the variable table: sets of values of
several variables by variant rows (like sizes M6, M8, M10).
1. Select the rows of the variables you need and press “+” at “Variant tables” — “Table1” appears with
   columns for these variables (with nothing selected — all variables not yet in a table) and one row “1” with the
   current values.
2. “+ row” adds a copy of the active row, “− row” deletes a row; cells and variant names (the
   first column, “Variant”) are edited by double-click. A renamed variant stays chosen wherever it was chosen: as the
   table's active row and in the instances of this file's assemblies (Ctrl+Z restores the previous name in one step).
3. “Active variant” — choose a row: the model is rebuilt with its values.

“Paste” takes a table from the clipboard — a range copied from Excel: the first row is a caption and the
names of existing variables, then rows “variant, values” (the selected table is replaced; with no tables a new one is
created). “Import CSV” and “Export CSV” do the same through a file. A variable belongs to one
table only; its “Expression” in the panel shows and edits the cell of the active variant. There can be several tables,
each with its own active variant. Deleting a table leaves the variables with their expressions. Everything is undone
with Ctrl+Z.

**Variables in an assembly.** Select an instance and open its “Properties”: if the inserted
part has variables, below the check boxes there are the line “Name in expressions”, a variant
list for each variant table of the part (“Default (…)”, or any row) and a formula field for each variable
(the default value in gray, the computed value on the right). The choice and the formulas act on this instance only:
two instances of one part can be M8 and M10 at the same time. A formula wins over a variant; an empty field removes it.
Variable and field expressions can refer to instance variables: `plate1.t` is the variable `t` of the instance
`plate1` (the instance name if it is a valid variable name, otherwise its code, e.g. `i3`), e.g.
`s = plate1.t + plate2.t`. Any depth works: `s2.plate.t` is the variable `t` of the instance `plate` inside the
subassembly `s2`; a circular part ↔ assembly dependency is an error listing the names.

**Variables of a subassembly.** A formula or a variant of a subassembly instance acts on the parts inside it at any
depth: when the subassembly and the parts are in one file, the parts inside the instance without their own formulas take
its values (the formula `L = 30 mm` of a subassembly instance lengthens all its parts depending on `L`); a formula of a
part inside a subassembly is written in the subassembly's variables and follows them. For a subassembly from another
file its variables reach the parts through the formulas of the instances in that file. A subassembly opened by itself
shows its own values.

**Mates of a subassembly in the tree.** The mates of a subassembly are shown under its instance with their status icon;
when the subassembly has a mate error (at any depth), the name of the subassembly instance is in the error colour and its
tooltip names the mate and the error. The mate is fixed in the subassembly itself. When a subassembly is not fully
defined by its mates, its parts without mates can be mated and moved in the top assembly as well; a subassembly without
mates or a fully defined one moves as a whole.

## 8. Units

Units are shared by the whole document: “File” → “Document settings” or click the units in the status bar. Length: mm, cm, m, inch, foot; angle: degrees, radians. The sketch grid step is set there too (in the document length unit; 10 mm by default).

In fields and dimensions you type and see **plain numbers** in document units — without "mm". An explicit unit can be given as an exception (`2 in`). Changing units does not change the model: numbers are converted to the new units.

## 8a. Program settings

“File” → “Program settings” — a single window; it does not block work in the main window. On the left is the list of
sections, on the right the page of the chosen section with subheadings; a long page scrolls. Changes take effect at once
and are remembered — there is no “Apply” button. The window opens on the section that was open last (while the program
runs; after a restart — “Basic”).

![Program settings](images/en/settings.png)

**Search** — the field above the section list: type part of a setting's name (“clearance”, “font”, “folder”). Only the
sections that have such settings stay in the list, and the settings themselves are highlighted in yellow on the page.
The labels of the settings and the subheadings are searched; upper and lower case do not matter. Nothing found — the
list is empty and says “Nothing found”; the cross in the search field brings all sections back.

**Links to a setting.** When a program message sends you to the settings — for example, “The user library folder is not
set…” when saving a library element or “The library has no items…” — it is a link: a click opens the settings window
right on the section and the row (the row is highlighted in light blue).

<!-- table is not sorted, rows are added at the end -->

| Section | Subheading | What is set |
|---|---|---|
| Basic | Language | “Interface language”: “System default”, Russian or “English” (each language is listed by its own name) |
| | Numbers | “Decimal separator”: “By program language” (by default: Russian — comma, other languages — point), “Comma (2,5)” or “Point (2.5)” |
| | Drawing standard | “Standard for new drawings” — GOST, ISO, ANSI/ASME or GB; “Projection method” (first or third angle) — only for ISO, ANSI/ASME and GB (GOST is always first angle); “Units of new documents” (mm or inches) — only for ANSI/ASME, mm for the others. When the standard changes, the projection method and the units become the usual ones of that standard (ANSI/ASME — third angle and inches, the others — first angle and mm); you can change them afterwards. Until the program can lay out ANSI/ASME and GB drawings, new drawings of these standards are created as ISO with the chosen projection method |
| | Library standards | “Library standard systems” — the check boxes “GOST”, “ISO”, “DIN”, “ANSI/ASME”, “JIS”, “GB”, “BS”: which to show in the catalog (section 6e) |
| General | Mouse and wheel | “Mouse profile” (“Rotate with middle button” — rotate with the middle button, or “Rotate with right button (for laptops)” — rotate with the right button, for laptops), “Invert wheel zoom” |
| | Display | display style (same as the “Style” button); “Switch panels automatically” — the ribbon opens the tab of the mode by itself: “Sketch” when you enter a sketch, “Part”, “Assembly” or “Drawing” for the active object; a tab you opened by hand stays until the mode changes (on by default; off — only you switch the tabs); “Theme” — “Light” (default), “Dark” or “As in the system” |
| | Ribbon | “Ribbon tabs” — checkboxes of the tabs “Part”, “Sketch”, “Assembly”, “Drawing”: unchecked — the tab is off the tab bar (the same as the right-click menu of the bar); the last shown one cannot be taken off; all shown by default |
| | Keys | command keys — “Key profile”, the search, the table of commands (see “Your own keys” below); keys of the selection filters (“Everything”, “Faces”, “Edges”, “Vertices”, “Sketches and planes”): click the field and press the shortcut; the cross in the field — no key |
| Files | Autosave | “Autosave every” — 1 to 30 min (1 min by default); “Autosave versions to keep” — for each document (1 to 100, 30 by default) — section 9 |
| | Import | “STEP shape healing tolerance” and “Rounding of reconstructed part dimensions”, “Recognition time per body” and “Recognition time per product” (5 min by default; “Off” — no limit) — section 9a |
| | Drawing export | “Compress PDF” (on by default) — a smaller drawing PDF with the same look; “Binary DXF” (off by default) — the drawing DXF in binary form: a smaller file, read faster, but not every program opens it; “DXF in paper space” (off by default) — the DXF opens on the sheet (a layout tab), the title block is one block; some programs show only model space — keep it off for them; “Text in PDF and SVG” (on by default) — the drawing texts in PDF and SVG can be searched and copied: invisible text lies over the letters, the font is embedded into PDF (a font that forbids embedding — only as the drawn letters) |
| | 3D printing | “Printer clearance” — 0 to 0.5 mm (0.2 mm by default) for the “For printing with tolerances” export (section 9) |
| Drawings and fonts | Drawing fonts | drawing text font for GOST (OpenGost type B by default) and for ISO (osifont) |
| | Text font and font folders | default text font; your own font folders — “Add folder”, “Remove folder” (the `fonts` folder in the program data folder is always read as well; system font folders are not used) |
| | Title block | organization, “Drawn by”, “Checked by”, “Tech. control”, the extra field, “Std. control”, “Approved by” and their dates, the ISO fields “Department”, “Issue date”, “Language” — they fill in the title block of a new drawing (section 6b); a date can be the template `{now:d.m.Y}` — today's date on the sheet |
| Library | Folders | the library “User folder” and “Shared folders” — section 6e |
| | Connections | “Where to cut connections” — “In assembly” or “In parts”, section 6f |

**Initial setup.** At the first start the program shows the “Initial setup” window — the same fields as the “Basic”
section: the language, the decimal separator, the standard of new drawings, the projection method and the units (when
the standard allows a choice) and the library standard systems. The values are suggested by the country of the system
regional settings (without the network): for example, for Russia — Russian, comma, GOST, the GOST and ISO systems; for
the USA — ANSI/ASME, third angle, inches; for China — GB; for Germany — ISO and DIN; for Japan — ISO with the third angle
and JIS; for other countries — English, point and ISO. Changes take effect at once. “Done”, the window cross or Esc close
the window keeping the values shown; all of this can be changed later in the program settings, section “Basic”. The
window appears again only when a new version of the program adds fields or standards — then it shows your values, and
the new fields by country. If a new empty document is open at that moment, it is created again in the chosen units.

The **interface language** changes at once, without a restart: the ribbon, menus, panels, tooltips, messages and the
labels of the 3D view switch to the chosen language. “System default” is the language chosen in the operating system;
if the program does not know it — English. The help opens in the interface language (the help language can be changed in
its window). A few composite labels that did not update at once update at their next change or after a restart — the
settings window reminds about it. New parts, assemblies, drawings, sketches,
features and mates get names in the interface language (“Part1”, “Concentric1” in English); the names of objects already
created do not change.

**Your own keys.** “General ▸ Keys” has a table of all commands with keys: “Command”, “Key”, “Where” (everywhere, part
or sketch). The search field above the table finds a command by its English or Russian name and by its key (“ctrl+s”).
Choose a row, click the “Key” field and press the shortcut — it becomes the command’s key at once instead of the old one
(the key is taken by its place on the keyboard: on any layout the key at the place of L records L); the cross in the field leaves the command
without a key. An assigned key works where the old one did: a sketch tool key — in a sketch, a “Part” key — in the Part
mode, the others — everywhere; the freed old key does nothing. Button tooltips, menu items and the command search show
the new keys. If the key already belongs to another command, the line under the table says which: “Reassign” gives the
key to the chosen command (the other one loses it), “Cancel” changes nothing. Esc, Enter, Del, Ctrl+Enter, Space, the
arrows and the digits (they type dimensions while drawing) cannot be assigned; the rows “Select” (Esc), “Delete” (Del)
and “Exit sketch” (Ctrl+Enter) are grey — their keys are reserved. “Reset” brings back the keys of the chosen command,
“Reset all” — those of every command and filter. “Key profile”: “Default” or “Common in the industry” (Ctrl+B — rebuild,
T — trim, Shift+N — tangent arc, X — construction, Shift+X — fix); after your own changes the profile is “Custom”.
“Save to file…” and “Load from file…” take your keys to another computer (a `*.construe-keys.json` file). Help
“Keyboard shortcuts” and section 12 show the default keys.

**Theme** changes at once, without a restart: “Dark” makes the windows, panels, the 3D view background, the sketch and
the drawing sheet on the screen dark (the sheet lines become light on dark); colors with a meaning (green — selected,
orange — under the cursor, red — conflict, the X/Y/Z axes) are the same in both themes. “As in the system” follows the
color scheme of the system and changes with it. Printing and export of a drawing (PDF, SVG, DXF) are always light — as
on paper.

**Decimal separator.** Input fields show numbers with the chosen sign (2.5 or 2,5); if you type the other sign, the
program replaces it with the chosen one — you can type either a point or a comma. Expressions (`L/2 + 1.5`,
`max(2, 3)`) are not changed: in them the fraction is written with a point and a comma separates function arguments. The
same sign is used in measurement results, panel hints and the tolerance labels of the 3D view. On a drawing the sign
follows the drawing standard: GOST — always a comma, ISO — the one chosen in this setting; the same in PDF, DXF and
printing. Other program messages still write numbers with a point (0.5 mm).

“Export settings” saves all settings to a JSON file, “Import settings” loads them
back (for example, on another computer). Unknown or invalid entries in the file are skipped — the window says which.
Document units are not here but in the document settings (section 8).

## 9. Files and export

- Ctrl+N — new, Ctrl+O — open, Ctrl+S — save, Ctrl+Shift+S — save as. The file is `.construe` (text JSON: the model is a description of the build steps). When closing with unsaved changes, the program asks (“Save”, “Don't save”, “Cancel”). A modified document is marked with “*” in the window title. Saving runs in the background: the window does not wait for the model to be recomputed and saves it as it was at the moment of the command; while the file is being written, a stripe runs at the top of the window, and if it cannot be written, a notification appears and the document is marked with “*” again. “File” → “Exit” closes the program (with the same unsaved-changes question).
- **Fast reopening**: the computed model is remembered in the program's data folder, so a document you have opened before opens without recomputing. If the document or the program version changed, the model is simply recomputed. The `.construe` file itself is not affected and opens on any computer.
- **Recent files**: “File” → “Recent files” — the files you last opened or saved.
- **Opening by drag and drop**: a file from the file manager dropped on any place of the program window opens the same way as through “Open…” (a `.construe` document, a FreeCAD file, STEP and IGES, STL, 3MF and OBJ).
- **Several windows.** Each document opens in its own program window; a file already open in another window is not opened a second time — that window is brought to the front. The program settings and the language are shared by all windows: what is changed in one window applies in all of them. Quitting to install an update asks about unsaved changes in every window in turn; “Cancel” in any of them leaves all windows open.
- **Files of a newer program version**: if a document was saved by a newer version that only added new optional information to the file, this version opens it and, when saving, puts the information it does not know back into the file as it was — back in the newer version it is all there. The information of an object you delete goes with it; copying an object into another document carries only the information this version knows. If the newer version changed the meaning of the file (for example, added a new kind of feature), the file does not open — the message suggests updating the program.
- **Autosave**: once a minute (the period — “Program settings” → “Files”) unsaved work is copied to the program's data folder. If the program closed abnormally, on the next start a notification “Unsaved work found” appears — “Restore” opens it (the document stays unsaved — save it), “Delete” discards the copy.
  - **Autosave versions**: every autosave of a modified document stays as a separate version file — you can go back to them even after you saved the document or closed it answering “Don't save”. Each document has its own versions; the latest 30 are kept (the number — “Program settings” → “Files”), older ones are removed. The versions of a document you have not opened for 90 days are removed when the program starts.
  - **Where they are**: the `versions` folder in the program's data folder — on Windows `%LOCALAPPDATA%\construe\versions`, on Linux `~/.local/share/construe/versions`, on macOS `~/Library/Application Support/construe/versions` (for a copy without installation — `construe-data\versions` next to the program, section 9d). Inside — a folder per document: `<document name>_<code>` (the 8-character code tells apart documents with the same name from different folders); a new document that was never saved — `untitled_<date>_<time>`. A version file is `<document name>_<yyyy-MM-dd>_<HH-mm-ss>.construe`, for example `Bracket_2026-11-07_14-05-00.construe`: the date and time of the autosave.
  - **Going back to a version**: “Open” (Ctrl+O), pick the version file — it opens as an ordinary document; save it with “Save as” over the former file or under a new name. There is no separate menu item.
- **STEP**: “File” → “Export” → STEP… saves the active object — a part with all its bodies, the part color and face colors, or an assembly with its structure, instance names and positions. STEP import — section 9a. **The whole assembly in every export** (STEP, IGES, STL, 3MF, OBJ, glTF, “a file per part”): all its parts, including library parts and the fasteners of the connection wizard; parts with the holes a connection cut “in parts”; sheet metal parts folded, even when the part is shown unfolded now (the flat pattern — only by “Flat pattern DXF”); the exploded view does not go to the file — the parts are at their assembled places.
- **In a coordinate system**: right-click a coordinate system in the tree — “Export STEP in this coordinate system…” or “Export STL in this coordinate system…”: the coordinates of the file are taken from it (its origin is the origin of the file, its axes are the axes of the file). In the STL and 3MF export panel the “Coordinate system” row does the same (it is there when the object has coordinate systems; “Part origin” — as usual).
- **STL and 3MF export** (for 3D printing): “File” → “Export” → STL… or 3MF…. In the panel: “object” — any part or assembly of the document; “Contents” — check boxes for the part's bodies or the assembly's instances (unchecked ones are not written), and for an assembly with connection wizard fasteners or a frame also “Fasteners” and “Frame” (an unchecked instance does not take the fasteners and the frame away; those of a subassembly go with it; pattern copies follow what they copy); assembly parts are written in their positions. For STL — binary or ASCII format and the “File per part” box (pick a folder — each part is written to its own file in its own coordinates). 3MF stores every instance as a separate entry on the bed, and equal instances (six equal bolts) refer to one object with the part's name and color (and face colors); for an assembly the “Assembly as one object (components)” box writes the instances as components of one object named after the assembly, so the slicer does not spread the parts over the bed. Precision — “Coarse”, “Normal”, “Fine” or “Custom”. Below the fields is the mesh check: “The mesh is closed and oriented” or a warning with the number of open, inconsistent and non-manifold edges and degenerate triangles (export is still possible). The default file name is the designation and name. Export runs in the background — you can keep working; a notification appears when it is done.
  - **“For printing with tolerances”** — a check box in the same panel. Surfaces with a size tolerance (Technical requirements → “Size tolerance” on a cylindrical face: a shaft, a hole) are printed at the middle of the tolerance zone plus the printer clearance: the shaft gets thinner, the hole wider by the clearance. Cosmetic threads (external ones and threaded holes) become real turns of the metric profile — a bolt and a nut can be printed and screwed together (fields 6g and 6H plus the printer clearance). The printer clearance is set in “Program settings” → “Files” → “3D printing” and is shown in the check box caption. The model itself does not change — the changes are only in the file. Thread turns take a few seconds to build.
  - Example: a Ø20 h7 shaft and a Ø20 H7 hole with a 0.2 mm clearance are printed as Ø19.79 and Ø20.21; an M10 bolt — 9.77 mm major diameter. Only a “Size tolerance” on a cylindrical part face is used — sketch dimension tolerances and flat surfaces (slots, keys) are not applied; if the toleranced surface is a thread surface, the thread wins. The 6g/6H thread classes cannot be chosen; left-hand and multi-start threads are not printed as turns; in print mode the colors of single faces are not written to the file (the part color is). Shrinkage, supports and orientation are not taken into account.
- **OBJ and glTF export** (for visualization, viewers and game engines): “File” → “Export” → OBJ… or glTF…. The panel is the same as for STL and 3MF (object, contents, coordinate system, precision, mesh check). OBJ is written together with the material library “<name>.mtl” next to it — it holds the colors of parts and faces (without colors there is no library). glTF is written as one `.glb` file: every assembly instance is a separate node with its own position, identical parts are stored once, the color is a material; the file is in meters with the Y axis up, as usual for glTF. **Hidden instances** of an assembly are not written to OBJ and glTF (STL and 3MF still include them); the exploded view does not change the export — parts are written in their assembled positions.
- **IGES**: “File” → “Export” → IGES… opens the same panel with the file “IGES”: choose the object, check the bodies or instances you need in “Contents” and, if needed, a coordinate system; there are no precision and mesh check rows — exact bodies (B-Rep) are written, in millimeters, with colors and names (IGES names are Latin only: other letters become “_”; IGES has no assembly structure — parts are written as bodies in their places, and each body becomes a separate one on import). A drawing is not exported to IGES — sheets are saved to DXF and PDF. The program has no DWG format: for programs that need DWG, save sheets to DXF — all of them read it.
- **Flat pattern export to DXF** (for laser cutting): “File” → “Export” → Flat pattern DXF… — available when a sheet metal part with a base wall or an assembly is active. In the export panel: “object” — a part or an assembly (each sheet metal part of an assembly is taken once), “Contents” — check boxes of the sheet metal parts, “Bend lines” — whether to write bend lines, “File per part” — each part into its own file in the chosen folder (otherwise all parts in one file side by side from left to right with a 10 mm gap). Below the fields is the check: the number of cut contours and the flat pattern area of each part. The file is DXF of AutoCAD 2000, units — mm, scale 1:1, the flat pattern is seen from the side the "up" bends go to. Each cut contour is one closed polyline with exact arcs (a hole circle is a circle) on the `CUT` layer; holes come before the outer contour and run clockwise, the outer contour counterclockwise. Bend lines are on the `BEND-UP` (bend up) and `BEND-DOWN` (down) layers, dash-dot-dot; if your cutting program does not need them, clear the box or turn these layers off.
  - The item is available when a sheet metal part with a base wall or an assembly with instances is active and no other export is running; how to build a sheet metal part — section 5b. The check line for each part is “cut loops N, area S mm²”. If there are no sheet metal parts with a flat pattern or a flat contour is open (“Flat pattern contour “…” is not closed: gap … mm at point (…)”), the check text is highlighted and OK is unavailable. With “File per part” each part is written to “<designation and name>.dxf”.
- **Cancelling an export**: while a STEP, STL/3MF, flat pattern DXF or drawing (PDF, DXF, SVG) export runs, the status bar shows a “Cancel” button on the right next to “Exporting…”. Click it — the export stops, the file is not written (a part already written is removed), and a notification “Export of … cancelled” appears. Export to FreeCAD (.FCStd) runs in a progress window: if it takes long, click “Abort” in that window — no files are written, and the same notification appears.

«Welds by nodes…» (the menu of a frame in the tree) — section 6a, «Extract into a part» (the menu of a frame member) — section 6g.

## 9a. Import and design recognition

**Import.** “File” → “Import” → STEP…, IGES… or STL, 3MF, OBJ… — pick a file, and the import panel opens on the left. It has:

- “Import as body” or “Recognize design” — build a part with history from the body right away (below);
- “Shape healing tolerance” — STEP and IGES only (below);
- “Dimension rounding” — only with “Recognize design”.

The panel values are filled in from the program settings (the “Files” section, “Import”) and apply to this import only. ✓ (or Ctrl+Enter) imports; ✗ or Esc changes nothing — the file is not even read.

- **STEP**: every part of the file becomes an **imported body** — an object in the tree with the part icon and the tooltip “Imported body”; inside are “Basis” and the “Import1” feature. A body has no construction history — features cannot be added to it, but it can be inserted into assemblies, mated, cut by sections, and given a name, designation, material and colors (“Properties”). An assembly of the file becomes an assembly of these bodies with the same positions and names.
- **STEP shape healing**: files from other programs are sometimes saved with inflated tolerances — such bodies do not accept operations. The program heals them on import (the healing tolerance is 0.05 mm by default) and reports: “Imported: “…”; shape healed (bodies: N, entity tolerance A → B mm)”. If the file's tolerance is larger than the healing tolerance or healing failed, the notification warns that design recognition will give only the “Import” base body; in that case raise the healing tolerance and import again. A body whose shape stays invalid (healing is off or did not help) is marked in the tree at its “Import” feature with ⚠; the tooltip of the row names the issue of the check — operations on such a body may fail.
- **IGES** is imported like STEP: the bodies of the file become imported bodies and can be recognized right away (“Recognize design”); the units of the file (inches and others) are converted to millimeters. If the file has only surfaces without a body, the program sews them: closed ones become a body (the notification “the file has only surfaces — sewn into bodies”), open ones are skipped with a warning giving the number of their faces — bodies of surfaces will come with surface modeling.
- **STL, 3MF and OBJ** (triangle meshes; from OBJ the vertices and faces are taken, polygons are split into triangles, each `o` object is a separate body): the program recognizes planes, cylinders, cones, spheres and tori in the mesh and builds an ordinary body with exact faces from them — the notification “Imported “…”: a body of N faces”. If the surfaces cannot be recognized (for example, for a free-form part), the body is imported as a mesh — the notification says how many triangles it has (the same happens if recognizing one body takes more than two minutes: the import does not hang); such a body can be inserted into assemblies, but design recognition will give only the base body. An open (leaky) mesh is not imported — the message gives the number of open edges. **Equal bodies of the file** (for example, the bolts of an assembly saved as STL or 3MF) become one body and instances of an assembly named after the file — each in its place; equal STEP and IGES products are one part too (always, not only with “Recognize design”). **Standard parts of a STEP or IGES assembly** — bolts, screws, nuts, washers and bearings whose shape matches a size of the library — become library parts of that size, each in its place: they get the designation and mass of the standard and go to the “Standard products” section of the bill of materials; a notification tells how many such instances there are. If several standards have a model of the same shape (for example, a bolt of one size under different standards), the standard named in the part name in the file is taken, otherwise the first one in the library; the standard can be changed by replacing the library part. Other parts, and fasteners from STL, 3MF and OBJ meshes, are imported as ordinary parts.

**Recognize design** — the “Recognize design” item of the body's context menu in the tree and the “Edit” → “Recognize design” menu item; available when an imported body is active (including one imported earlier without healing — its shape is healed the same way as on import). The tolerances come from the program settings, the “Files” section, “Import”. The program recognizes the operations from the last one to the first and builds a **part with history**; the part always matches the original body in shape — this is checked. A fully recognized part **takes the body's place**: it gets the body's name, every assembly instance of the body switches to it and stays where it was, mates on the body's faces move to the faces of the part in the same position, and the body itself is removed — a single “Undo” reverts all of it. If some mates could not be moved, a notification gives their number, and in the assembly such a mate is marked with an error — pick its faces again. A part that is not fully recognized is built next to the body as “history”; the body and the assemblies do not change.

- **What is recognized:** the base — an extrusion (also several layers with bosses and pockets, and a single extrusion with a casting draft of its flat and rounded side faces) or a revolution, and a standalone loft body with two planar ends (parallel or not) — as a loft of two sections; cuts, including a loft pocket from an outline on a face down to a planar bottom; constant-radius fillets, including chains of tangent fillets along a contour (the top contour over rounded vertical edges, all edges of a block with corner spheres, a fillet at the foot of a boss) — each as its own feature in construction order; chamfers on straight edges and on round edges, also along a contour over fillets — equal and asymmetric ones (with unequal legs: “two distances”, or “distance and angle” when the angle is a whole number of degrees); holes — simple, counterbored, countersunk, tapped (the “Hole” feature), plain non-standard ones as cuts, and holes of any other form of revolution (steps not by the table, a cone bottom of any angle, a spherical bottom, inner grooves) as a revolved cut of their section; a radial hole through the wall of a bush into its bore — as a blind hole up to the bore, not a through one; patterns and mirrors of holes; patterns of identical features (bosses, slots, pockets, ribs) along a line, on a grid and around a circle — "feature + pattern", including curved (spline) outlines; mirrored copies of such features — "feature + mirror"; on shafts and bushes — keyways, flats, cross slots and grooves; extruded and cut texts — as one operation: a text in a font of the program — as an editable sketch text, also in several lines (lines not spaced as one multi-line text — as separate texts of the same sketch) and mirrored (read from the other side: the sketch is placed on the plane with the opposite normal, the text itself is not mirrored in it); other texts and texts along an arc — as a sketch of letter outlines.
- **Sketches** of the reconstructed part are fully defined by ordinary (not weak) dimensions. Values are rounded within the “Dimension rounding” setting: with 0.01 mm a dimension of 40.003 becomes 40. If the part does not match the body with rounded values, the program builds it with exact values.
- **The “Import” base body.** What is not recognized (a loft of three or more sections, sweep, shell, variable-radius fillets, partial revolutions, spline outlines, etc.) stays as the first feature of the part, “Import1”, and the recognized operations are built on top of it. In the tree it is greyed out and its eye is closed: open the eye — the base body is shown over the part and the part itself becomes semi-transparent, so you can see what was recognized. A fully recognized part has no “Import” feature.
- **The result** is in the notification: “History restored: “…””, “History partly restored: “…”, the unrecognized part is in the “Import” base body” or “No operations recognized: “…” contains only the “Import” base body”; information about shape healing is added to it. A body of any size is recognized for no longer than the time in the settings (“Recognition time per body”, 5 min by default; a product of several bodies also has “Recognition time per product” — the bodies not begun by then stay imported): at that time the program takes the best result found. Recognition of a body with many features that cannot be removed is also limited by the number of attempts. In both cases the notification says “The body is too complex…”, and what was not recognized stays in the “Import” base body. A long recognition can be stopped with the “Abort” button — then the document is not changed.
- **Recognition report.** The result notification has a “Details” button: it opens the report window. It shows the result (“Everything is recognized”, “Partly recognized…” or “No operations recognized” with the reason: the shape cannot be healed, a work limit is reached, or no operation is removed), the shape healing, the list of the recognized features (names as in the tree) and the section “Left in the base body and why”: a row per reason — fillets or chamfers not removed, a hole not recognized, lettering, a loft, a base not split into operations, a work limit. Click such a row and the base-body faces it is about are selected in the 3D view. A product of several bodies has a row per part with its result; a click on it makes the part active. “Copy” puts the report text on the clipboard. While the document is open, the report opens again from the “Recognition report” item of the part’s context menu in the tree. The report is not saved to the file — after the document is closed it is gone.
- **A product of several bodies** (a multi-body STEP part) — each body is reconstructed into a part of its own “history, body N”, and an assembly “history” is built from them right away with the original positions (every instance is fixed in its place, as in the source product); the assembly becomes active. **Identical bodies give one part:** 25 identical bolts in different positions give one part and 25 instances of it in the assembly (the part is recognized once). Bodies are identical if they coincide after a move and a rotation; a mirror copy of an asymmetric body is a different part. The notification says how many parts were reconstructed fully, partly and as a base body only, and how many instances the assembly has.
- When you import with “Recognize design” chosen, recognition runs at once, and **one item per imported part stays in the tree**: fully recognized (down to sketches and operations) — the part with history instead of the body; not fully recognized — only the imported body (a notification says so). For a single body the result becomes active; if the file holds an assembly, each of its bodies is recognized, the assembly instances refer to the parts with history and the imported assembly stays active.
- **Names**: a part is named after the file (for example, the part from the file “shaft” is named “shaft”); for an assembly — the assembly is named after the file and its parts “file name - part name from the file”. Names do not repeat: importing the same file again gives “shaft 2”. A file with one part written by another program inside a wrapping assembly is imported as one part. Repeated occurrences of one part in the file's assembly and parts of identical shape (for example, 25 bolts written by another program as separate products) become one body with several instances in the assembly — and are recognized once. Import and recognition are undone step by step with Ctrl+Z: first the recognition (the body comes back), then the import.

**Long operations.** Importing STEP, STL and 3MF, opening a FreeCAD file and “Recognize design” run in the background: if the operation takes longer than a fraction of a second, a progress window with a bar
and the **“Abort”** button appears. The program does not "freeze" meanwhile. “Abort” stops the
operation — the document stays as it was before it, there is nothing to undo.

## 9b. Reporting a problem

“Help” → “Report a problem” opens the report window (you can keep working while it is
open):

- **Problem description** and **e-mail for a reply** are required; without them “Send” is unavailable. The
  e-mail is remembered after the first successful report and filled in next time.
- **Screenshots** — up to 5 images: “Window snapshot” takes a picture of the program window, “Attach image from
  clipboard” (for example, a screenshot taken by the system: Win+Shift+S on Windows) or **Ctrl+V** in the report window,
  “Attach image file…” (PNG, JPG, BMP, GIF). Each image is shown as a thumbnail; the cross in its corner removes it.
  The program scales down and compresses big images itself. When a button is unavailable, its tooltip says why (no
  image in the clipboard, 5 images already attached). Ctrl+V in the description pastes text when the clipboard holds
  text, and the image when it holds only an image. Image files copied in the file manager are attached the same way —
  with the button or Ctrl+V (even in the description); you can also **drag them with the mouse** into the report window,
  like a picture from another program. A file that is not an image or is over 50 MB is not attached — the line at the
  bottom of the window names such files.
- **“Attach the document files”** is on by default: the current document and every file it references (the parts and
  subassemblies of an assembly, the models of drawing views) are attached so that the developers can reproduce the
  problem. Clear it if these files must not be shared.
- The program log (`construe.log`), the list of your actions of the last 15 minutes (`actions.log`), the version and
  the system are always attached — the window shows them. The list of actions holds the chosen commands and menu
  items, pressed buttons, opened windows and selected objects; of the input fields — only numbers and expressions;
  the description, the e-mail and other typed texts never get there, the home folder in paths is replaced with `~`.
- **“Characters from the picture”** protects against reports sent by robots: the window shows a picture with five
  Latin letters and digits; type them into the field next to it (the case does not matter), otherwise “Send” is
  unavailable. Cannot make the characters out — “Another picture”. A picture is valid for several minutes and for one
  sending only: if the server refuses the report (wrong characters, an outdated picture or any other reason), the
  window shows a new picture at once — type its characters and send again.
- **The picture is needed only once.** After the first report sent with the right characters the server trusts your
  program on this computer with no end: the window opens without the picture, and “Send” needs only the description
  and the e-mail; a connected agent sends its reports without the picture too. The trust is kept in the program
  settings (it survives closing the program and is not written to an exported settings file). If the server stops
  trusting, the window says so and shows the picture — the typed text and the screenshots stay; type the characters
  and send again. A trust token issued by the administrator of the report server is entered in the settings, section
  **Agents** (the field “A token issued by the report server” and the button **Set**), or with the start key
  `--report-trust <token>` — then the picture is not needed even the first time.
- **Why “Send” is grey.** Hover over it — the tooltip lists everything that prevents sending. When you leave a field or
  try to press the grey button, a wrong field gets a red frame and a short line under it says what is wrong: “Describe
  the problem.”, “The e-mail has no @ sign.”, “The character “,” is not allowed in the domain…” (for example, a comma
  instead of the dot in `name@mail,ru`), “The domain has no dot”, “Enter the characters from the picture.” and so on.
  Fix it — the line goes away at once. The address is checked the same way the server checks it: the domain in Latin
  letters (an international domain is written as `xn--…`). If you type a Cyrillic letter into the picture characters
  field, the window does not stay silent but asks you to switch the keyboard layout to English. While the report is
  being sent, the button says “Sending…”.

If the program crashed, the next start opens “The program terminated with an error” —
the same window with the crash dump, the log and the actions before the crash already attached. “Don't send” — this crash is not offered
again.

If the program hung or crashed during a command of a connected agent, the agent sends the report itself, describing
its command: the report window does not open, and a notification says “The program did not respond for N s during a
command of an agent; the agent will send the report”. When the agent has sent it, a notification gives its number
(“Report … was sent by the agent”), and a report window about it that is already open closes. If the agent has not
taken the report within 10 minutes (for example, its session is closed), the report window opens as usual.

No internet or the server is unreachable — instead of the picture the window says that it could not be loaded, and
on sending the program offers to save the report as a zip file; send it to the developers yourself. If the server refuses the report (for example, too many reports in a row), the window shows its
message.

## 9c. Exchange with FreeCAD

The program reads and writes FreeCAD 1.0 and newer documents (`.FCStd`) — FreeCAD itself is not needed for that. Parts
travel together with their build history: sketches, features, variables and assemblies stay editable. What cannot be
transferred as editable is transferred as a shape — a "base body" (an “Import” feature, as in a recognized
part, section 9a), and everything that changed or was lost is listed in the report window.

**Import.** “File” → “Import” → “FreeCAD (.FCStd)…” (File → Import), or “File” → “Open” and pick an
`.FCStd` file. The file opens as a **new unsaved document** in place of the current one (if the current one has unsaved
changes, the program asks about saving). To add a FreeCAD object to an open assembly, pick the `.FCStd` file in
“Insert ▾ → From file…” (section 6a) — the object is copied into the project. The units of the new document are mm and
degrees. Save it with “Save as” as `.construe`. The report window opens after the import. FreeCAD 0.21
and older files are not read — the message suggests opening and saving the file in FreeCAD 1.0 or newer.

**An assembly of several files.** If a FreeCAD assembly links to parts or assemblies of other FreeCAD files, the
program asks on opening whether to import the set: “Import the set” — every linked file becomes a construe document
next to it (`part.FCStd` → `part.construe`; an existing file is not overwritten — the new one is named
`part (2).construe`), and so does the assembly, which opens already saved, with instances of those documents; “This file
only” — as usual, without the instances of other files; “Cancel” — nothing. A file that is missing or cannot be read is
marked in the report, the rest opens. Joints with parts of other files are not transferred (the report says “a joint
with a component of another file is not transferred”).

**Export.** “File” → “Export” → “FreeCAD (.FCStd)…” (File → Export) — the whole document: all parts, bodies and assemblies
and the variables sheet; drawings and specifications are not transferred. “FreeCAD — active object (.FCStd)”
(FreeCAD — active object) — only the active part or body (the item is unavailable while an assembly, drawing or
specification is active; export an assembly with the whole document). After writing — the notification “Exported to FreeCAD: “…”” and the report window. The file opens in FreeCAD with visible bodies right away
and recomputes there without errors; the same document always gives the same file. An assembly with parts of other
files (inserted “From file”) is written as a **set**: every linked document — as its own `.FCStd` next to the main one
(with its name; the notification says “… and linked files (N)”), and the assembly links to them, as FreeCAD itself does.

<!-- table is not sorted, rows are added at the end -->

| FreeCAD | construe |
|---|---|
| PartDesign body | part with sketches and features |
| solid of the Part and other workbenches | imported body (shape only) |
| assembly of the built-in Assembly workbench | assembly with instances and mates |
| Spreadsheet sheet | document variables (a cell with an alias — a variable of that name) |
| VarSet variable set (FreeCAD 1.1) | document variables (a length, angle or number property — a variable of its name) |
| sheet with a configuration table | variant table: configurations are the variants, the active configuration is the active row (both ways; in FreeCAD the sheet property “Configuration” switches the configuration) |
| Pad / Pocket | extrude “Add” / “Cut” (blind, symmetric, through all) |
| Boolean “Common” with a tool body | extrude, revolve, sweep or loft “Intersect” |
| Revolution / Groove | revolve “Add” / “Cut” |
| Fillet, Chamfer (equal distances), Thickness, Draft | fillet, chamfer, shell, draft |
| Hole (ISO metric thread; a counterbore or a countersink of the sizes of our table) | hole (simple, tapped, with a counterbore or a countersink) |
| LinearPattern, PolarPattern, Mirrored, MultiTransform with one transformation or of two linear patterns | pattern, mirror |
| AdditivePipe / SubtractivePipe, AdditiveLoft / SubtractiveLoft | sweep, loft |
| Plane (offset from a reference plane) | reference plane “Offset” |

**Sketches** travel both ways with lines, circles, arcs, points, ellipses and their arcs, splines (Bézier curves and
B-splines with pole weights) and construction geometry, with dimensions and relations; expressions in dimensions and
feature fields (`Spreadsheet.L * 2`, units and the usual functions) become expressions with variables. FreeCAD
hyperbolas, parabolas and offset curves are not transferred. Circles in a sketch used only by holes become center
points. On export an “Intersect” operation becomes a Boolean feature (“Common”), and its sketch and the feature itself
adding material go into a hidden tool body beside the part (both can be edited in FreeCAD; importing back gives one
“Intersect” feature again). An “Add” extrude “through all” is written to FreeCAD as a length up to the bounds of the
bodies (“approximate” in the report): if the bodies change in FreeCAD later, the length does not follow. On export every hole center gets a small marker circle (⌀ 1 mm) in the FreeCAD sketch: FreeCAD finds the center
by it; on import back the markers disappear.

**Assemblies.** Components become instances (fixed and hidden ones stay so), joints become mates: Fixed — lock,
Cylindrical — concentric, Ball — coincident points, Distance — coincident or distance, Parallel, Perpendicular, Angle —
the same. Revolute and Slider are transferred as concentric — the instance keeps one extra free motion ("approximately"
in the report). Gear and belt joints and joints whose references cannot be matched become a lock in the position from
the file; joint limits are not transferred. Mates with faces of parts inside a subassembly are transferred both ways
(FreeCAD 1.1). Coincident and distance of a point or an axis with a plane, the distance from a point to an axis,
the distance between parallel axes, tangent of a plane with a cylinder and of two cylinders are transferred as a
Distance joint both ways; on export the part needs an element of the same kind whose number FreeCAD keeps when it
rebuilds the part: its face for a part with only planar faces, its edge for a part with only straight edges, a segment
of a sketch made only of segments, any face and edge of a body without history (an imported one); otherwise the mate is
not transferred ("the part has no element of the kind" in the report). On export the following are not transferred: a
point on an axis (FreeCAD's joint does not work for it), mates to the assembly's own geometry, suppressed instances and
instances from the library. A FreeCAD 1.1 subassembly (AssemblyLink) becomes an instance of the assembly; a flexible subassembly becomes a
rigid instance ("approximately" in the report). The bill of materials, exploded view and simulation groups of a FreeCAD
assembly hold no geometry and are skipped.

**FreeCAD releases.** An exported file opens both in FreeCAD 1.1 and in FreeCAD 1.0: symmetric extrudes, holes and
patterns in two directions are written so that both releases understand them (a pattern in two directions — as a
MultiTransform of two linear patterns). FreeCAD 1.0 may warn about an unknown origin point of a body when opening — it
does not affect the result. A part of several separate bodies (not touching each other) opens correctly only in
FreeCAD 1.1: FreeCAD 1.0 keeps one body of it.

**Base body.** On import a part is built step by step, and after every feature the program compares the body with the
FreeCAD body. If a feature cannot be transferred or the body does not match, the whole history up to and including it
becomes an “Import” feature (the shape from the file), and the following features are built on top of it;
sketches are always transferred. Export works the same way: features without a counterpart and everything before them
go into the shape (the body's BaseFeature). **Important:** fillets, chamfers, shells, drafts and other features that
reference faces and edges are written with references FreeCAD finds by itself in the rebuilt body when those faces and
edges were made by a pad or a pocket right before the feature (edges — by the first pad of the part); otherwise they
can rest only on the base body, and the history **before the first such feature** goes into the shape — that feature
and everything after it stay editable (all sketches are written).

**Report window** — “FreeCAD import report: “…”” or “FreeCAD export report: “…””
(FreeCAD export report); it does not block your work. Objects are sorted into groups with a count in brackets:
“Transferred, collapsed”, “Transferred approximately”, “As base body”, “Skipped”; the “What changed or why” column gives the reason, e.g. “the body does not match the FreeCAD body” or “point fix — by dimensions from the origin”. The object type is shown by its internal name: on import — the
FreeCAD type (`PartDesign::Pad`), on export — in English (`extrude`, `part`). “Copy” puts the whole report
on the clipboard as text (e.g. to attach to a problem report), “Close” closes the window. The next exchange
replaces the window contents.

**Limitations:**
- the part color and face colors travel both ways (in FreeCAD — the color of the body and its features, face colors —
  on the last feature; FreeCAD keeps them by face numbers, so after a recompute in FreeCAD face colors may shift); so do
  face colors of an imported body and the color of an assembly instance (in FreeCAD — the link’s own color, “Override
  material”);
- an assembly instance with its own variant table row or its own formulas becomes in FreeCAD a link to a copy of the
  part with that row and those formulas (the way FreeCAD itself keeps a link with a changed configuration); on import
  such a link becomes an instance with its own row and formulas again. A formula whose names would mean something else
  in the copy (a variable the instance changes too) is written as its value (the report says “approximately”);
  formulas and rows of an instance of a part from another file are not transferred — the instance shows the active
  variant;
- the part material travels both ways as properties of the body’s “Material” group (FreeCAD shows the name
  `MaterialName`, the density `MaterialDensity` in kg/m³ and the other material properties; FreeCAD does not use them
  for the mass); a material of the
  FreeCAD library travels both ways only for cards under an open license that permits the use (now PLA-Generic); a
  material of other cards is not transferred — the report says so;
  string variables — as text cells of the sheet (a list variable — by its chosen value);
- not transferred: drawings, cosmetic threads, sheet metal features (they go into the shape), the placement of the
  PartDesign body itself;
- on export, a sketch on a face of a pad or a pocket is attached to that face, and a sketch on a reference plane — to
  the plane: in FreeCAD it follows the face, also after early features are edited; a sketch on other faces (a fillet,
  a revolve, a piece of a face) is placed on the body's reference plane with an offset, without a link (the report
  says “the sketch is placed on the body's base plane with an offset, without binding to a face or plane”); a
  projection of an edge of the first pad of the part becomes FreeCAD external geometry, other projections and texts
  (as letter outlines) — blocked geometry; a point lock is written as dimensions from the origin; sketch patterns and
  primitives — as ordinary geometry, as after “Unlink”; weak dimensions are not written;
- assemblies of third-party FreeCAD workbenches are transferred as shapes only;
- import and export run while the window waits (busy cursor) — noticeable on large files.

## 9d. Updating the program

The program finds out about new versions by itself: at start, no more than once a week, it checks the construe
server. If the server is unreachable or there is no new version, nothing happens — the check does not get in the way.
If a new version is out, the window “A new version of construe … is out. Update?” opens with the numbers of the new and the installed versions and a short note on what changed.

- **“Download and install”** — the program downloads the new version (the progress is shown in the window; you can keep
  working while it downloads) and verifies its checksum. What happens next depends on the system:
  - **Windows** — as on exit, the program asks about unsaved changes, closes and starts the installer — the new version
    is installed over the old one, into the same folder; your files and settings stay. If you press “Cancel”
    in the question, the program does not close — press “Download and install” again when you are ready.
  - **Linux, AppImage** — the new program file replaces the old one in the same place, and the window shows the
    **“Restart”** button: it asks about unsaved changes and starts the new version. If the program
    folder cannot be written to, the new version is saved to the “Downloads” folder — the window shows the
    path; replace the old file with it yourself.
  - **Linux, Flatpak** — the system updates the program: the window shows the `flatpak update …` command (the
    **“Copy”** button puts it on the clipboard); you can also update in the software center.
  - **macOS** — the program downloads the disk image (DMG), asks about unsaved changes, opens the image and closes;
    drag construe into the Applications folder.
  - **Windows, without installation** (the program runs from an unpacked zip, [installation notes](install.en.md)) —
    instead of “Download and install” there is the **“Download archive”** button: the archive of the new
    version is saved to the Downloads folder, the program does not close; unpack the archive into a new folder and move
    the `construe-data` folder of the old one there — the settings and recent files move with it.
  - **The program is built from source** — instead of “Download and install” there is the **“Open page”**
    button: the new version is downloaded from the project page.
- **“Cancel”** during the download stops it.
- **“Later”** closes the window; the program reminds you at the next check.
- If the download breaks off or the file is damaged (the checksum does not match), the installer is not started — the
  window shows a message; press “Download and install” again.

The update check only learns the number of the new version — the new version itself is downloaded only after you
press “Download and install”. Each system (Windows, Linux, macOS) has its own releases: the program asks only about releases for its
own.

**“Help” → “Check for updates”** checks right away, without waiting for a week. The update window opens at once (“Checking for updates”), and the result is always shown in it: no new version — “No updates: you have the latest version of construe …”
(if there are no releases for your system yet, below it —
“Updates are not released for your system yet”; the automatic check
stays silent in this case); a new version — its number, what is new and the “Download and install” button; no connection to the server — “Could not check for updates: no connection to the update server …” and the **“Retry”** button. Without a new
version the window closes with “Close”. The installed version and
build number are in “Help” → “About”.

## 9e. Access for agents and programs

The program can be opened to outside helpers — AI agents and your own programs that build and change the model with
commands. Start construe with the `--api-server` key:

```
construe --api-server
```

The program then accepts connections from this computer only and writes the file `api-server-<process number>.json` with the port
number and the access key into its data folder; the key is new at every start, and nobody can connect without it.
The agent works with the same document that is open in the window: its edits show at once in the tree and on the
model, and yours are visible to the agent; any edit of the agent can be undone like your own. If you and the agent
change the document at the same time, the agent learns of your edit before applying its own and repeats it over the new
state. When the program exits, the access closes and the file is removed.

### Connecting an agent

Claude, ChatGPT or another AI harness can work in construe together with you over the MCP protocol: build and edit the
model, look at it (the tree, faces and edges, pictures from any angle), understand what you looked at and where you
clicked. Its edits show in the window at once, and you can keep working.

1. Open construe, choose **File → Agents → Connect to Claude Code** (or **Connect to Claude Desktop**, **Connect to
   ChatGPT/Codex**) and restart the harness. Nothing else needs setting up: no harness commands, no editing of files.
   The item turns on the access for agents (for the next starts too) and changes the settings of the harness, keeping
   everything else in its files:
   - Claude Code — the server `construe` in `~/.claude.json` and the permission of all its tools — the rule
     `mcp__construe` in the `permissions.allow` list of `~/.claude/settings.json`: the agent calls the construe tools
     without questions of the harness, the permission mode of your sessions does not change. The access to your files
     is still asked by the construe window **Agent access**;
   - Claude Desktop — the server `construe` in `claude_desktop_config.json` (Windows — the folder `%APPDATA%\Claude`,
     macOS — `~/Library/Application Support/Claude`, Linux — `~/.config/Claude`); Claude Desktop asks for the
     permission of the tools in its own window at the first call — choose “Always allow”;
   - ChatGPT/Codex — the table `[mcp_servers.construe]` in `~/.codex/config.toml`; the confirmation of calls is set by
     the modes of Codex itself.

   Choosing the item again doubles nothing. When construe is updated or moved (a new version, another folder, a new
   AppImage file name), it corrects the path of the program in these files itself at a start with the access for
   agents on.
2. For another harness choose **Copy connection settings** and paste the copied text into the MCP settings of the
   harness (not into the chat). The fields: server name `construe`, command — the full path of the construe program,
   argument `--mcp-bridge`.
3. When a new agent connects for the first time, construe opens the window **Agent setup**: the name and key of the
   agent, the allowed folders (**Add folder…**, **Revoke**) and the problem report token. Add the folders the agent works
   in and close the window — the agent goes on; while the window is open, its requests to files wait.
4. When the agent turns to a file outside the allowed folders, construe brings the window **Agent access** to the
   front: who asks and for which file. Press **Allow file**, **Allow folder** (all files of the folder and its
   subfolders) or **Deny**. Until you answer, the agent knows it waits for you and goes on with the rest of its work.
   The permissions are kept; the list is in the settings, section **Agents** (the same view as the window **Agent
   setup**).
5. While an agent is connected, the status bar shows the “Agent connected” sign; a click on it lists the agents.
   A long command of an agent runs in the background: the window answers, the progress stripe runs at the top, and the
   list of the agents has the item **Stop “<command>” of the agent “<name>”** — the command is not applied, the agent
   learns that you stopped it.

**Check.** Ask the agent to name the documents open in construe: it calls the tool `construe_documents` and names your
document, and the “Agent connected” sign appears in the status bar of construe. In Claude Code the command `/mcp`
shows the server `construe` connected.

The edits of the agent for one task are undone in one step: **File → Agents → Undo agent edits** (or Ctrl+Z if you
changed nothing after them). Talking to the agent by voice is done by the harness itself.

An agent can build its own work in a separate document: at its request construe opens a new window (a new document
or a file), the agent builds there, saves it and closes the window. The agent does not replace your documents and does
not close them with unsaved changes; it cannot save your document under another name.

The agent starts and closes construe itself. When the program is not running, the agent gets the error “construe is
not running” with a hint and can start it with the tool `construe_start`: the usual construe window opens with the
access for agents on (a running program is not started a second time). The agent can close the program, as the
“Exit” item does, with the tool `construe_finish` only when all documents are saved; otherwise it gets a refusal with
the list of the unsaved documents and nothing is closed.

An error of the program the agent sends to the developers itself as a problem report (the tool `construe_report`) —
the same report you send from **Help → Report a problem**: with its description, all its calls and answers, the
journals, the files of the document and a picture of the model. When the program has crashed, has not started or has
hung, the agent learns it in its very next answer and can send the report of that failure with its dump in one call or
decline it. The agent's report goes
without the picture of characters once at least one report of yours has been sent from this computer (or a trust
token entered); otherwise the agent asks you to send one report yourself.

The agent gets to know the model as you do — step by step: the elements of a document → the features of one element →
one feature, the bodies → the faces of one body, the areas of the catalog of commands → one command. Every answer to
the agent is short: the library it searches and looks through item by item, and a large answer (an assembly of hundreds
of parts, a sketch of thousands of lines) comes by parts, so the connection of the harness to construe does not break. The agent also finds a command by its
name in the window: “Interference”, “mass”, “export STEP”.

The agent sees the model as you do: the bodies of an assembly with all its instances — the tubes and plates of frames,
the fasteners of connections, the copies of patterns; a picture in the styles of the window (with a highlight and a
frame on the parts it needs); the instances, mates and sheets in the tree. After each edit the agent gets in the answer
the features and mates that went into an error. construe runs a batch of edits on a copy of the document: a failed or
trial batch does not change your document, its history or its revision, a successful one is one edit and one undo
step. When the window itself deletes the sheet objects that lost their model elements, the agent learns what was
deleted and why.

**Working without questions of the harness** (the `dontAsk` mode, `claude -p`, scripts). The item **Connect to Claude
Code** has already written the permission. By hand — the rule `mcp__construe` in the `permissions.allow` list of
`~/.claude/settings.json` or of the project file `.claude/settings.local.json`. Claude Code does not apply a rule of
the project file `.claude/settings.json` to a server of the `.mcp.json` file of the same project (protection against
self-approval): writing it there is of no use.

**Common failures.**
- “construe is not running”: start construe or ask the agent to call `construe_start`; the access for agents is turned
  on by the item **Connect to…**.
- The harness does not see the server `construe`: restart the harness after the settings are written; check the path
  of the program and the argument `--mcp-bridge` in the settings file.
- Claude Code refuses the construe calls: the rule `mcp__construe` (or `mcp__construe__<tool>`) is in the
  `permissions.deny` list. construe does not remove it and names it in its message — remove the rule yourself.
- The settings file of the harness is broken (not JSON): construe writes nothing and names the file in its message;
  fix the file and choose the item again.
- The agent is refused the access to a file: **Deny** was pressed in the window **Agent access**; the permissions are
  in the settings, section **Agents**.

Without a window, over a file (command line, build server): `construe --headless <file> --api-server --agent-allow
<folder>`. To allow a folder in advance and for good (an installation script, a workstation of an agent): `construe
--agent-grant <folder>` — to every agent, `--agent-grant <agent key>=<folder>` — to one.

### Recording the work of an agent and checking it

The work of an agent can be recorded once and then check every new version of construe — without running the model
again. The recording starts in one of two ways:
- ask the agent to call `construe_record {action: "start", file: "<folder>/<name>.construe-mcp.json"}` (a full path,
  the extension `.construe-mcp.json`), and at the end `construe_record {action: "stop"}`;
- or add the arguments `--record <file>` (and, if needed, `--record-title <title>`) to the bridge settings of the
  harness: then the whole session is recorded.

The file gets every call of the agent with the answer of construe, your answers in the window **Agent access** and the
notifications; a picture is kept as its size. What changes is written as variables: the IDs of documents, features,
instances and jobs — as a reference to the answer they appeared in, the paths in the folder of the recording —
`${work}/…`. The file is text, a line per call: you can add `"ignore": ["/result/…"]` to a call by hand — these places
are not compared, or `"expect": {…}` — an expectation of your own.

The check: `construe --mcp-replay <file or folder>` starts construe in a clean data folder with its window in the test
mode (`--headless` — without a window), goes through the recorded calls via the bridge, answers the window of access
with the recorded decision and compares the answers: the errors and their codes, the statuses of features, the volume,
the number of bodies and the bounding box (with a tolerance), the fields of an answer. The result is a line per
recording: `PASSED`, or `FAILED` with the number of the call, the place in the answer, what was expected and what came.
The key `--program <construe>` checks a recording with another program (for example, a new build). A recording of an
old version of the format is not checked: construe names its version — record it again.

## 10. Undo and redo

Ctrl+Z — undo, Ctrl+Y or Ctrl+Shift+Z — redo; in the “Edit” menu the items name the action and its object (“Undo: Insert Part1”). Any change to the document is undone: sketches, features, variables, units, rollback, renames, properties. Undo also restores the mode — for example, back into a sketch; in an open sketch Ctrl+Z undoes one action and does not leave the sketch. The camera and the selection are not part of undo (the selection that survives stays). Undo and redo show the part where the edit was made. While a dimension value field is open in a sketch, neither undo nor redo works. While a feature, export or import panel is open, document undo is unavailable (in an input field Ctrl+Z undoes the text edit).

## 11. Error messages

Notifications appear in the bottom-right corner of the view. The icon and the frame colour show the kind: ⓘ blue — information (goes after 4 s), ⚠ yellow — a warning: the command was done, but not fully (8 s), ⓧ red — an error (stays until you close it with the cross). Hover the notification to keep it while you read. The bold line above the text is the source: a feature, a sketch (“Sketch1 · D7” — a dimension of the sketch) or a file. Messages name units in words (“expected length, the value is number”), fields as on the panel (“Depth”), faces and edges as “face”, “edge”; the full internal name is in the tooltip of the feature row in the tree.

A long message is shown in full: if the text does not fit, the notification gets a scroll bar; the text can be selected with the mouse and copied. A message about what is blocking a command right now (for example, “Leave the sketch first…”) closes by itself as soon as it is no longer true — no need to press the cross.

Every message names its source: a feature, constraint or dimension. The feature warning “The surface intersection edges are approximate, accuracy … µm” means that at an intersection of nearly tangent or spline surfaces the kernel built the edges with a small error: the part is correct, the dimensions do not change; if other programs complain about the STEP file, move the element so that the surfaces are not nearly tangent. Feature errors show in the tree (red text, tooltip) and in a notification with “Show” and “Edit” buttons. A sketch error shows in the state indicator and the conflict panel. If some faces of a body could not be displayed, a warning appears — the model itself is fine, but such a body cannot be exported.


**Lost references.** If you delete or suppress a feature whose faces and edges other features rest on (for example, a
chamfer whose edge is filleted), or change a sketch so that an edge no longer exists, no error window appears: the
features that lost references turn red in the tree, and the “Reference repair” wizard opens.
It walks through these features in order: the missing faces and edges are shown in translucent red; click a replacement
for each in the view and press “Apply” (“Skip” goes to the next feature). ✗ “Undo the whole deletion or edit” brings the model back as it was; ✓ closes the
wizard — open it again with “Repair references” in the context menu of a red feature.
References to edges the edit did not touch are not lost.

**A reference found by its shape.** The program remembers not only the name of a selected face or edge but also where
it was and what shape it had. If the name is gone but the same surface is still in the same place (for example, a
sketch segment was deleted and drawn again), the feature does not turn red: it gets the warning “the reference was found
by shape and position”. “Update references” in the context menu of such a feature stores the new name in the model — the
warning goes away. The same item is offered at a feature whose face merged with a neighbour or was chosen by its number;
it acts on all selected features and is undone in one step.
A selected sketch region is found the same way: if a new segment cut a neighbouring region of the sketch and the
selected region got a new internal name while its shape stayed the same, the body is unchanged and the feature gets the
same warning. If the new segment cut the selected region itself, the program does not guess which part to take: the
feature turns red — choose the regions again in its panel.

In an assembly, mates (library part seats included), weld seams and connections that rested on vanished faces and edges
of a part are repaired the same way: after editing the part, return to the assembly — the wizard opens on such an object,
the vanished geometry is shown in red at its place in the assembly; click the face or edge of the right instance. A red
mate or weld in the tree also has “Repair references”. Drawing dimensions whose model elements
are gone are not repaired but deleted when the sheet is shown, with the message “"Dimensions whose model elements are gone were deleted: N"”; “Undo” in the message brings them
back (they stay on the sheet marked with an error).
## 12. Keyboard shortcuts

![The repair wizard: a new edge](images/en/ref-repair-01.png)

![The repair wizard: “Apply”](images/en/ref-repair-02.png)

The full list — “Help” → “Hotkeys” (a topic of the help window).

| Where | Keys |
|---|---|
| Everywhere | Ctrl+N/O/S, Ctrl+Shift+S — files; Ctrl+Z, Ctrl+Y — undo/redo; Ctrl+Q — rebuild; Ctrl+1…8 — views; Ctrl+K — command search; F1 — help on the command; Esc — step-by-step cancel |
| View | F — fit; Z / Shift+Z — zoom; arrows — rotate; S — command search at the cursor; Enter — repeat the last command; Del — delete |
| Panels | Enter or Ctrl+Enter — OK; Esc — cancel; Tab — next field |
| Part | Shift+S sketch · Shift+E extrude · Shift+W revolve · Shift+F fillet · Shift+C chamfer |
| Sketch | P point · L line · R / Shift+R rectangle · C circle · A / Shift+A arc · T tangent arc · M trim · U project · Q construction · D dimension · Shift+D diameter/radius from axis · I H V Shift+L Shift+T N E O Shift+M Y X — constraints · Shift+C show/hide constraints · Ctrl+A select all · Ctrl+Enter exit |
| Tree | F2 rename · Del delete · Enter edit · ↑/↓ move |

These are the default keys; your own keys are assigned in the program settings (section 8a, “Your own keys”).

**On macOS** press ⌘ (Command) instead of Ctrl; the tooltips, menus, command search and help in the program write the
keys with the Mac symbols (⌘ ⌥ ⇧). “Rebuild” on macOS is ⌘R: ⌘Q quits the program there.

**Command search.** Ctrl+K opens the search field over the view, S (with the cursor in the view or the tree) — the same
field at the cursor. Type a part of the name in English or Russian (“extrude”, “extr”) or the command’s key
(“Shift+E”): the list shows the commands you can run now; grey ones are not available now, with the reason next to them.
Enter runs the chosen command just like its button, Esc closes the field. An empty query shows the commands you used
last.

**Repeating the last command.** Enter in the 3D view, when no command panel is open and nothing is being dragged, runs
the last command again — the same way as its button, with the current selection: for example, after “Extrude” Enter
opens the “Extrude” panel at once. The first item of the right-button menu in the view, “Repeat “<command>””, does the
same. The last command is the one run by a ribbon button, a menu item, the command search or a key; the camera, display
styles, files, undo and redo do not change it. Before the first command the item is called “Repeat” and is unavailable;
if the command is not available now, Enter does not run it and the status bar says why. Enter in an input field, in a
panel and in the tree works as before.

**Help on the command (F1).** Point at a button and press F1 — the help opens on that button in the command reference.
With a command panel open or a sketch tool chosen, F1 opens the guide section about that command; in the settings window —
the section about the settings; otherwise — the beginning of the guide.
