# construe

**construe** is a free and open-source parametric 3D CAD program for designing mechanical parts, assemblies and their
drawings. A part is built as a history of sketches and features; change any dimension or variable and the whole model is
rebuilt. The interface follows the habits of users of parametric CAD programs: a ribbon, a feature tree, sketches with
geometric constraints, panels instead of modal dialogs.

> **Status: alpha (0.1.0-alpha).** The program is under active development. It is usable for real parts, but file
> formats and behavior may still change, and you should expect bugs. Please report problems — from the program
> (Help → Report a problem) or as an issue in this repository.
>
> The features below are those of the source code in this repository; some of them are not in the released packages
> yet — what each release contains is listed in [What's new](docs/user/changes.en.md).
>
> The interface and the user guide are available in **English** and **Russian** (the interface language is chosen in the
> program settings). construe runs on Windows (64-bit), Linux (x86_64) and macOS (Apple Silicon).

## Who it is for

- Engineers and designers who build machine parts and assemblies and need production drawings.
- Makers and hobbyists who design parts for 3D printing and CNC machining.
- Anyone who wants a parametric CAD program they can study, build and change themselves.

## Features

**Sketching**
- 2D sketches on planes and on model faces: points, lines, rectangles, polygons and stars, circles, ellipses, arcs,
  splines, text.
- Geometric constraints and dimensions with a live solver; the sketch is always fully defined — dimensions you have not
  set are inferred and shown as weak (pale) ones.
- Snaps and inferred constraints while drawing, trim, mirror, offset (also of model edges and projections), patterns,
  projection and intersection of model geometry, fillets and chamfers of sketch corners.
- Variables and expressions in any dimension (`= L/2`), with units.

**Part modeling**
- Extrude (to a depth, symmetric, through all, up to a face or plane, up to the next face), revolve, sweep, loft, rib,
  hole, shell, draft, thread, fillet, chamfer, mirror and patterns.
- Reference planes, axes and points; sections of the model.
- Sheet metal parts with flanges, bends and flat patterns, nesting of flat patterns on a sheet for cutting; gear rims.
- Free form: smooth bodies (housings, handles, fairings) shaped from a cage of cells, combined with ordinary features.
- A feature tree with rollback, suppression and editing of any feature; a repair wizard re-attaches features whose
  references were lost after an edit.
- Part properties: material, mass, color of the part and of single faces; appearances with textures (wood, metal,
  plastic) for a realistic picture in the 3D view and on drawings.
- Technical requirements in 3D: tolerances, fits, roughness and datums on the model faces, carried over to drawings.

**Assemblies**
- Insert parts and subassemblies, mates (coincident, concentric, distance, angle and others) with degrees-of-freedom
  feedback, dragging within the mates, exploded views, interference check.
- Editing a part in the context of the assembly.
- Welding: weld seams and spot welds in assemblies, their symbols on drawings and their lines in the specification.

**Catalogs of parts and solutions**
- A library of standard parts by GOST, ISO and DIN (fasteners, bearings, profiles, springs, chains, belts, ropes and
  more) with search by designation.
- A catalog of standard design solutions and a connection wizard: bolted, pinned, keyed, welded and other joints are
  chosen by the parts they connect, with the holes and fasteners created in one step; your own solutions can be recorded
  and reused.

**Frames and structures**
- Welded frames and trusses of profiles (angles, channels, I-beams, pipes) along the lines of assembly sketches: joints
  and corner treatment, member ends, gusset plates, a cut list and a frame scheme on the drawing.

**Motion of mechanisms**
- Mechanical mates (revolute, slider, cylindrical, planar, ball, pin in slot, universal joint, gears) with limits;
  driving the mechanism over time with checks of stops and collisions, traces of points, animation and video recording.
- Dynamics: masses, forces, friction and springs, motion in time.
- Chain and belt drives, ropes, pulley blocks and hoists: sprockets and pulleys by the standards, the chain or belt along
  its path, the design calculation and the link of the shafts.
- Springs and flexible parts: calculation and selection of compression, extension, torsion and disc springs by the
  standards; a spring in an assembly follows the mechanism, a spring drawing gets its force diagram.

**Analysis and manufacturing**
- Strength analysis by the finite element method: fixtures and loads on faces, stresses, displacements and the safety
  factor shown over the model.
- Machining on CNC lathes and milling machines: manufacturability check, setups, operations, cutting data by the
  machining standards, toolpaths and the program for the machine.
- Injection molds for plastic parts: draft analysis, parting line, core and cavity with shrinkage, side cores, inserts,
  the feed system and an assembled mold of standard plates.

**Drawings**
- Drawing sheets with a title block, projected, section and detail views, dimensions, annotations, roughness and fit
  symbols, technical requirements and a bill of materials.
- Dimensions and annotations taken from the model in one click, with tolerances and fits that are part of each model
  dimension; what is not on the sheet yet is shown in blue and placed by a double click.
- Item numbers (balloons) and a parts list on assembly drawings, following the assembly specification; construction
  lines on views (center circles of hole patterns and others) attached to the model.
- Print and export to PDF, SVG and DXF.

**Files and exchange**
- Native `.construe` documents (a part, an assembly and a drawing can live in one file).
- Import and export of STEP and IGES; export of STL and 3MF for 3D printing (with clearances for printed fits), of OBJ
  and glTF with appearances; import of STL, 3MF and OBJ meshes; exchange of `.FCStd` files with FreeCAD.
- Design recognition on import: an imported solid body or mesh becomes an editable part with sketches and features.

**Agents and automation**
- An MCP interface: Claude, ChatGPT or another AI agent builds and edits the model together with you in the same open
  document; every edit of the agent can be undone, and its work can be recorded and checked.
- Claude Code is connected to construe in one action; the agent can start and close the program and has a reference of
  all its functions.
- Every command of the program is callable by name with JSON parameters — for agents and for your own programs over a
  local API.

**Standards**
- Drawings follow GOST (ESKD), ISO, ANSI/ASME or GB: frame, title block, projection method and parts list by the
  standard chosen for each drawing.
- The library of parts is full for GOST and partial for ISO and DIN; for ANSI/ASME, JIS, GB and BS the catalog shows
  the parts that have an identical analog. Support of the standards is partial: the program says which systems have an
  incomplete set of parts. The list of supported standards: [English](docs/user/standards.en.md) ·
  [Russian](docs/user/standards.ru.md).

**Help and updates**
- Built-in help with the user guide, a command reference and the full hotkey table; an update check.

What each command does, with screenshots, is described in the user guide.

## Documentation

- User guide: [English](docs/user/guide.en.md) · [Russian](docs/user/guide.ru.md) — also available in the program
  (Help → Help).
- Installing on Windows, Linux and macOS: [English](docs/user/install.en.md) · [Russian](docs/user/install.ru.md).
- Building from source on Windows, Linux and macOS: [English](docs/user/build.en.md) · [Russian](docs/user/build.ru.md).
- What's new: [English](docs/user/changes.en.md) · [Russian](docs/user/changes.ru.md); packages — on the
  [releases page](https://github.com/vlesu/construe/releases).

## License

construe is licensed under the **GNU Affero General Public License v3.0 only** (`AGPL-3.0-only`); the full text is in
[LICENSE](LICENSE). Everything you create with the program — `.construe` documents, exported STEP, STL, 3MF, PDF, DXF,
SVG and other files — belongs to you and is not covered by the program's license (see section 2 of [LICENSE](LICENSE)).
Third-party components and their licenses are listed in [THIRD_PARTY_NOTICES](THIRD_PARTY_NOTICES). Bug reports
are the main way to help; pull requests are not merged but are welcome as suggestions — see
[CONTRIBUTING.md](CONTRIBUTING.md).
