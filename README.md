# CCXVis

**A Linux desktop viewer for CalculiX finite element results.** Inspect stress and displacement contours, compare integration-point values across element boundaries, plot solution histories and export figures or movies. CCXVis uses Qt Widgets and VTK. You can explore all four included examples without running a solver.

[Installation](#installation) · [First result](#check-your-first-result) · [Input files](#input-files) · [Viewer controls](#viewer-controls) · [Batch export](#export-contours-in-batch) · [Tests](#test) · [Release notes](#release-notes) · [License](#source-and-license)

## Current status

**Version 0.1.0 is the first MVP, dated December 28, 2026.** The tested desktop configuration is Rocky Linux 9.6 x86_64, Qt 5.15.9 and ParaView OpenMPI 5.11.1. The repository contains source, build scripts and sample results. The RPM and binary archive are separate build outputs. A fresh clone can [build the viewer directly](#build-from-source).

| Check | MVP result |
| --- | --- |
| Automated tests | 21 passed with the optional CGX reference file and CalculiX welding suite enabled. GUI checks ran offscreen. |
| Packaging | Verified RPM installation and removal in an isolated directory. Checked both binary formats and their runtime libraries. |
| CalculiX 2.23 FRD files | All 226 reference files opened. Two contained empty energy datasets. |
| CalculiX 2.23 DAT files | 478 of 507 nonempty reference files yielded plottable data. Some specialized output remains unsupported. |

Opening a file does not establish numerical accuracy for every field. The [validation examples](examples/README.md) give expected stress values at specific nodes. See [result coverage and limitations](docs/result-capabilities.md) for the complete reference checks. Interactive OpenGL rendering and captured PNG or MP4 output still need verification on a graphical desktop.

## Installation

| What you have | Recommended route |
| --- | --- |
| A Rocky Linux 9 x86_64 system and the RPM | [Install with DNF](#install-the-rpm) for a system command and a desktop launcher. |
| A binary archive and the runtime libraries already installed | [Run without root](#run-the-binary-archive) from the extracted directory. |
| A Git checkout or source archive | [Build from source](#build-from-source) and run directly from the build directory. |
| A source checkout and a need to distribute binaries | [Build the MVP packages](#build-the-mvp-packages) on Rocky Linux 9 x86_64. |

The binary packages use the system `qt5-qtbase-gui`, `paraview-openmpi` and `fontconfig` packages. The graphical viewer, PNG capture and movie export require an OpenGL-capable display. Command-line help and the batch menu work without a display. MP4 encoding requires FFmpeg with `libx264` or `libopenh264`. CalculiX is needed only to solve input decks or run the optional solver tests.

### Install the RPM

Run these commands in the directory containing the release files, such as `dist/0.1.0/` after a local package build. The packages are unsigned. Use files from a trusted source. If you have the complete set of archives, check it with `sha256sum -c SHA256SUMS` first.

```sh
sudo dnf install ./ccxvis-0.1.0-1.el9.x86_64.rpm
ccxvis --version
ccxvis /usr/share/ccxvis/examples/01-plate/plate.frd
```

Expect `CCXVis 0.1.0`. You can also launch **CCXVis** from the desktop application menu. The RPM installs example results under `/usr/share/ccxvis/examples/` and the [batch guide](docs/batch.md) under `/usr/share/doc/ccxvis/`. To uninstall, run `sudo dnf remove ccxvis`.

### Run the binary archive

Extract the archive in a writable directory on Rocky Linux 9 x86_64. You need the same runtime libraries as the RPM. If they are missing, an administrator can install them with `sudo dnf install qt5-qtbase-gui paraview-openmpi fontconfig`.

```sh
tar -xzf ccxvis-0.1.0-el9-x86_64.tar.gz
cd ccxvis-0.1.0-el9-x86_64
./bin/ccxvis --version
./bin/ccxvis share/ccxvis/examples/01-plate/plate.frd
```

Use `./bin/ccxvis` in place of `ccxvis` in the examples below. To uninstall, remove the extracted directory after saving any personal files elsewhere.

### Build from source

Use a C++17 compiler, CMake 3.20 or newer and Ninja. Qt Widgets and Concurrent must use the same Qt major version as VTK. Start with the repository root as the working directory. To get a fresh checkout, run

```sh
git clone https://github.com/junghoon-vane/CCXVis.git
cd CCXVis
```

If you have the source archive instead, run `tar -xzf ccxvis-0.1.0-source.tar.gz` and `cd ccxvis-0.1.0`.

#### Rocky Linux 9 with Qt 5 and ParaView OpenMPI

The tested build uses VTK headers and libraries from the ParaView OpenMPI RPMs under `/usr`. Install the build dependencies from your enabled repositories.

```sh
sudo dnf install gcc-c++ cmake ninja-build qt5-qtbase-devel \
  paraview-openmpi-devel openmpi-devel libglvnd-devel fontconfig
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCCXVIS_QT_MAJOR=5 -DCCXVIS_PARAVIEW_VTK_ROOT=/usr
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
./build/ccxvis examples/01-plate/plate.frd
```

To install for your own account, run `cmake --install build --prefix "$HOME/.local"`. Launch with `"$HOME/.local/bin/ccxvis"` or put `$HOME/.local/bin` on your `PATH`.

#### Standalone Qt 6 and VTK

This alternative source configuration requires Qt OpenGL Widgets and VTK built with Qt 6 support. For VTK 9.5.2, set `VTK_QT_VERSION=6` and `VTK_MODULE_ENABLE_VTK_GUISupportQt=YES` when building VTK. See the [VTK build settings](https://docs.vtk.org/en/v9.5.2/build_instructions/build_settings.html). Replace the two paths with your installation prefixes and use a separate build directory.

```sh
cmake -S . -B build-qt6 -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCCXVIS_QT_MAJOR=6 -DCMAKE_PREFIX_PATH="/path/to/qt6;/path/to/vtk"
cmake --build build-qt6 --parallel 4
./build-qt6/ccxvis examples/01-plate/plate.frd
```

### Build the MVP packages

On Rocky Linux 9 x86_64, install the Qt 5 build dependencies above. The packaging script also uses CPack, RPM tools, GNU tar and cpio.

```sh
sudo dnf install rpm-build tar cpio
./packaging/build-el9.sh
cd dist/0.1.0
sha256sum -c SHA256SUMS
```

The script builds a clean source snapshot, runs the configured tests and checks both binary packages after extraction. It writes the RPM, binary archive, matching source archive and checksums to `dist/0.1.0/`. It leaves an existing release directory intact. See the [packaged installation guide](packaging/README.md).

## Check your first result

Use the plate example opened by any of the installation methods above.

1. Choose **Result → Integration Point Averaging**. Select **Stresses · EALL**, **SXX**, **Average at nodes** and a **100%** threshold.
2. Look for **20 / 24 elements (83.3%)** and four grey elements in the centre. The deck deliberately omits them from EALL. With **Average at partial nodes** enabled, top node **45** reads approximately **23.3333 MPa** from three elements.
3. Choose **Merge ELSETs → CORE**. Coverage should rise to **24 / 24 (100%)**. Node **45** now reads **25 MPa** from four elements. Use **Export CSV** to check the contributor count.

The [example guide](examples/README.md) also covers overlapping sets, two load steps and a shell cantilever. Copy installed examples into a writable directory before editing a deck or exporting results beside it.

## Input files

| File | Purpose |
| --- | --- |
| `.frd` | Mesh, result frames and nodal contours. Open with **File → Open FRD** or pass a path on launch. |
| `.dat` | Solver print output. Integration-point averaging requires matching `*EL PRINT` rows. Supported histories can also be plotted independently. |
| `.inp` | Companion input deck for **Tools → Modify input deck** and shell definitions. |
| `.12d` | Original shell connectivity for expanded output. Composite layups also need the input deck. |
| `.sta`, `.cvg` | Solver progress and convergence records for **Tools → XY Plot**. |
| `.csv`, `.txt` | Tabular XY data. |
| `.json` | Batch export manifest for PNG and MP4 jobs. |

Keep related files together with matching base names such as `beam.frd`, `beam.dat`, `beam.inp` and `beam.12d`. CCXVis uses the model's unit system. Match the model, time and element set before comparing results.

## Viewer controls

| Task | Menu |
| --- | --- |
| Open an FRD results file | **File → Open FRD** |
| Edit the companion CalculiX input deck and save a new copy | **Tools → Modify input deck** |
| Choose a frame, result field, or component | **Result → Step/Frame** and **Result → Field Output** |
| Inspect a cross-section or read a nodal value | **Tools → Section View** or **Tools → Probe** |
| Preview a contour sequence or export an MP4 | **Animate → Contour Animation** |
| Average integration-point results on a mesh | **Result → Integration Point Averaging** |
| Plot CSV, tables, DAT histories or STA/CVG progress | **Tools → XY Plot** |
| Save the model view and its overlays as a PNG | **File → Export PNG** |
| Export contour PNGs and MP4s from a job file | `ccxvis --batch jobs.json` |

## Inspect results

1. Choose **File → Open FRD** or pass the FRD path on launch.
2. Choose a **Frame** and a **Field** in the toolbar. The **Component** dropdown updates to show the components of that field. For example, **Stress** offers **von Mises** when the required tensor components are available. You can also select results through **Result → Step/Frame** and **Result → Field Output**.
3. Drag to orbit and use the wheel to zoom. Click **Fit** or press **F** to center the mesh. The **View** dropdown immediately after **Fit** offers isometric, front, back, right, left, top, and bottom views. Toggle **View → Orthogonal** to switch between orthographic and perspective projection.
4. Turn on **Plot → Show deformation** when the frame includes complete displacement data. An **Options → Deformation scale** value of 1 applies the recorded displacements directly. Use global displacement output (`GLOBAL=YES`) in CalculiX so the vectors align with the mesh coordinates.
5. Choose a palette under **Options → Colormap**. In **Options → Legend**, set **Scale** to **Continuous** for smooth colors or **Discrete** for equal-width bands. For example, **8 Steps** divides the full range into eight bands on both the model and legend.
6. Choose **Tools → Probe** and click a visible node to see its original node ID, reference coordinates, and current value in the status bar. **File → Export PNG** saves the viewport with its legend.

CCXVis starts with a **White Smoke** desktop and viewport (`#F5F5F5`) and black **18 pt** legend text. Choose one of ten grayscale presets under **Options → Background Color**. The legend and viewport labels switch to light text on dark backgrounds. Under **Options → Legend**, select an installed font and set the size in points for the contour title and tick labels. The font list uses Fontconfig's `fc-list` utility, and **Built-in Sans** is always available.

The toolbar also provides **Deform**, **Section**, **Probe**, **Animate**, and **PNG** shortcuts. On narrow windows, hover over each icon for its command.

Right-click the viewport and choose **Set Rotation Center** to orbit around the clicked point. A click on the model uses the visible surface or wireframe. A click on the background keeps the current focal depth. **Fit** restores the model center.

The **Style** dropdown and the **Plot** menu share the following display modes.

| Mode | Display |
| --- | --- |
| Surface | Shaded geometry and result contours |
| Edge | Wireframe of exterior element edges, colored by the selected result when available |
| Mesh | Shaded geometry with an exterior element-edge overlay |
| Featured Edge | Shaded geometry with open boundaries, non-manifold edges, and creases over 30° |
| Featured Edge with Mesh | Both overlays, with featured edges emphasized |

Featured edges are identified on the reference mesh. Both overlays follow the displayed deformation.

The viewer opens one read-only mesh at a time. It supports short and long ASCII FRD, little-endian CalculiX binary FRD, and real nodal results. Gray contour regions indicate missing nodal values. Values use the solver's unit system.

## Modify the input deck

When you open an FRD, CCXVis also looks beside it for an input deck with the same base name. For example, opening `beam.frd` loads `beam.inp` when that file is available.

1. Choose **Tools → Modify input deck**. The editor opens the companion input deck as text.
2. Use **Find Next** or **Ctrl+F** to locate cards such as `*CLOAD`, `*DLOAD`, or `*BOUNDARY`. Edit the load values or constraints and keep the node and element definitions for the existing mesh.
3. Click **Save As** and enter a new name, such as `beam-new-load.inp`. The original deck stays intact. If the deck uses relative paths to other files, save the copy beside the original and use the same working directory when running it.
4. Run CalculiX with the new deck name, for example `ccx -i beam-new-load`.

The editor is available when the opened FRD has a readable text input deck.

## Engineering contours and overlays

Select the field first. **Component** lists the quantities available from its channels. The same derived scalar components work in [batch jobs](docs/batch.md).

| Field | Additional results |
| --- | --- |
| Stress | Principal values, von Mises, maximum shear, Tresca, mean stress, triaxiality and factor of safety |
| Total, mechanical or thermal strain | Maximum, intermediate and minimum principal strain |
| Displacement, force, heat flux, velocity, current and electromagnetic vectors | Magnitude and **Plot → Vector Arrows** |
| Contact | Tangential slip magnitude, shear magnitude and positive pressure only |

For **Factor of safety**, first enter a positive value in **Options → Yield Strength**. CCXVis divides that uniform strength by nodal von Mises stress. Use consistent model units. Opening another file clears the strength. This calculation assumes a single material strength throughout the mesh. A zero denominator leaves a gap for both safety factor and triaxiality.

Use **Plot → Principal Directions** to overlay one principal axis per sampled node. Double-ended arrows indicate an axis. Repeated eigenvalues have no unique direction and are omitted. **Plot → Velocity Streamlines** traces the current velocity field in both directions through volume cells. Use global vector components. **Plot → Clear Overlay** removes the overlay. Changing fields, positions or starting animation also clears it.

For harmonic fields, choose **Animate → Harmonic Response**. Select a component and switch between amplitude, phase in degrees and the instantaneous contour. Drag the cycle angle or choose **Play cycle**. Complete displacement channels also enable animated deformation with an independent scale. Close the preview to restore the previous result.

## Average integration-point results

Open the mesh with **File → Open FRD**, then choose **Result → Integration Point Averaging**. The separate 3D window looks for a same-named `.dat` or `.DAT` and initially selects a matching time if available. **Open DAT** lets you choose another file. Use results from the same model and verify the block number, time and element set. Matching element IDs cannot establish that two meshes are identical.

For example, request stresses and strains inside a CalculiX analysis step with an existing element set named `EALL`.

```text
*EL PRINT, ELSET=EALL, GLOBAL=YES
S, E
```

The FRD supplies the mesh. The DAT supplies the original integration-point values. Previously averaged nodal contours cannot recover discontinuities. Select the desired DAT block and component, then choose a method.

| Method | Calculation |
| --- | --- |
| **Average at nodes** | Extrapolate to each element's nodes. Combine contributions at a shared node with equal weight when the threshold permits. |
| **Extrapolate without averaging** | Keep a separate value for every element at each node. Use this to inspect jumps. |
| **Element mean** | Assign the arithmetic mean of the element's integration points to the entire element. Each point has equal weight, independent of quadrature weights or element volume. |

The default **75%** threshold compares the spread at a shared node with the full range of extrapolated values in its material region. Larger relative jumps remain separate. **0%** keeps all contributions separate. **100%** combines all complete contributions within a region. **Across materials** makes the selected block one region. Elements without an FRD material label share the default region. This follows the [Abaqus result averaging approach](https://docs.software.vt.edu/abaqusv2025/English/SIMACAECAERefMap/simacae-c-resconceptaverage.htm) with FRD material labels defining the regions.

For a derived result such as von Mises, the default calculates each element's scalar from its extrapolated tensor before averaging. **Compute invariant after averaging** averages the tensor components first and disables the threshold. Material boundaries still apply. Click the mesh to probe a node. **Export CSV** saves one row per element and node, including the original IDs and number of contributors.

Nodal recovery supports solid bricks (8 nodes with 1 or 8 points, 20 nodes with 8 or 27), tetrahedra (4 nodes with 1 point, 10 nodes with 4) and wedges (6 nodes with 2 points, 15 nodes with 9). CCXVis infers the integration rule from FRD topology and point count. Supply complete, consecutive point numbers starting at 1, in global coordinates. Local tensor transformations are unsupported. For shell results, see [shell section-point averaging](#shell-section-point-averaging). A missing or incompatible block produces a message in the window.

**Try it** with the [two-material example](tests/fixtures/averaging/interface.inp). Run `ccx -i interface` in a working directory containing that input file. Open `interface.frd`, choose **Stresses → SXX** in the averaging window and inspect nodes 2, 3, 6 or 7. The two elements give 10 and 30. Enable **Across materials** and set **Threshold** to 100% to obtain 20 at each shared node.

### Integration-point data coverage

[Open four ready-to-use validation examples](examples/README.md) for partial coverage, overlapping sets, load steps and shell sections. Start with `./build/ccxvis examples/01-plate/plate.frd` and check the grey centre patch under **Result → Integration Point Averaging**.

In **Result → Integration Point Averaging**, check the coverage line before reading a contour. A set named `EALL` can contain only part of a model. CCXVis counts unique elements in the selected DAT output against the mesh in the averaging window. Reconstructed composite shells count once per original element. Coverage measures the presence of element records. It cannot certify the accuracy of the values or detect every truncated integration rule.

**Partial coverage** shows the number and percentage of covered elements, the number missing and the number of nodes shared by covered and missing elements. These boundary nodes are counted once each. The main FRD view stays unchanged.

| Control | Effect |
| --- | --- |
| **Show missing in grey** | Shows omitted elements as translucent grey geometry by default. Turn it off to isolate the selected sets. Omitted elements have no value and never contribute to the colour scale, averages, probes or CSV rows. |
| **Average at partial nodes** | Enabled by default for nodal averaging at a coverage boundary. Only available contributions participate, subject to the material and threshold settings. Clear it to keep the printed element values separate at that boundary. Fully covered nodes retain the usual averaging rules. Probes flag partial nodes. |
| **Merge ELSETs** | Check additional sets in the same DAT output with matching time, field and component order. Identical overlapping elements count once. Conflicting records stop recovery until you deselect the conflicting set. Changing the base DAT block clears the selection. |

If **Merge ELSETs** is disabled, the current block has no compatible partner. Check that the sets were printed for the same step and increment in the same DAT file. For files without increment markers, CCXVis uses time changes and repeated field/set headings to separate outputs. Verify the block numbers before merging. If the needed elements were never printed, request them with `*EL PRINT` and rerun CalculiX.

**Try the [three-element coverage example](tests/fixtures/averaging/coverage.inp)** with `ccx -i coverage`. Open `coverage.frd`, select **PAIR → SZZ**, enable **Across materials** and set **Threshold** to **100%**. Inspect node 1 or 2.

| Selection | Coverage | SZZ at the shared node |
| --- | --- | --- |
| PAIR with partial averaging on | 2 / 3 (66.7%) | 15 |
| PAIR with partial averaging off | 2 / 3 (66.7%) | 10 and 20, kept separate |
| PAIR merged with LAST | 3 / 3 (100%) | 20 |
| PAIR merged with OVERLAP | 3 / 3 (100%) | 20, with element 2 counted once |

### Shell section-point averaging

Open **Result → Integration Point Averaging**, select the stress or strain block and choose **Shell section point**. Use a matching `*EL PRINT, ELSET=PLATE, GLOBAL=YES` request for your shell set. The main FRD view stays unchanged. The averaging window displays the selected result on the shell reference geometry. Changing the point changes the contour and probe values.

| CalculiX shell | Recorded stations through the thickness | In-plane samples per station |
| --- | --- | --- |
| S3 | Lower and upper | 1 |
| S4 | Lower and upper | 4 |
| S4R | Middle only | 1 |
| S6 | Lower, middle and upper | 3 |
| S8 | Lower, middle and upper | 9 |
| S8R | Lower and upper | 4 |
| Composite S6 or S8R | Lower and upper in each ply | 3 or 4 |

**Lower** and **upper** refer to the negative and positive directions of each element's local normal. Check that adjacent shells have consistent normals. The Gauss points lie inside the shell. **Bottom face** and **Top face** extrapolate to the physical faces of the selected ply. With two stations, **Midplane** interpolates between them. With three stations, the middle point is recorded directly. S4R has only one station, so it offers no face extrapolation.

CCXVis selects the ply and station before extrapolating in the element plane. **Average at nodes** uses the existing material and threshold settings. **Element mean** uses only the selected station's in-plane samples. Shells and solids stay in separate averaging regions, even with **Across materials** enabled. Mixed blocks offer only the ply and station choices common to their shells. Use separate element sets to inspect different layups. **Export CSV** includes ply and section point for shell results.

- **2D output** supplies the original shell connectivity directly. For **3D output**, keep the matching `.12d` expansion log or an `.inp` containing the original shell element records beside the FRD. Without that information an expanded shell looks like a solid. The reconstructed display uses the geometric midsurface of the expanded element.
- **Composite shells** require an input deck with explicit Cartesian nodes, shell elements, element set membership and `*SHELL SECTION, COMPOSITE` ply records. Use a flattened deck for geometry or layups defined in includes. Ply numbers follow the input order. CalculiX can assign new FRD IDs to individual plies, so the averaging window uses the original deck connectivity and DAT element IDs. See the [CalculiX shell description](https://www.feacluster.com/CalculiX/ccx_2.18/doc/ccx/node41.html).
- **Tools → XY Plot → Add IP Means** adds histories for each recorded Gauss station and an **All points** mean when the matching input deck or expansion log identifies the shells. With a standalone DAT, the available mean spans all recorded points of each element.

**Bending example.** Run `ccx -i shell-bending` beside [shell-bending.inp](tests/fixtures/averaging/shell-bending.inp). Open the resulting FRD and select **Stresses → SXX** in the averaging window. At node 1, the lower and upper Gauss points give approximately −10.5532 and +10.5532. The interpolated midplane value is near zero. At a 100% threshold the shared nodes 2 and 5 average contributions from both elements at the selected station.

## Inspect a section

Choose **Tools → Section View** to open the controls below the viewport. Select X, Y, or Z, then move the slider or enter a plane coordinate in model units. **Flip Side** switches the half of the model that remains visible. Toggle **Section View** off to restore the full model.

Solid sections show the selected contour interpolated on the displayed geometry, including deformation. Shells and beams show intersection lines and points. **Edge** shows the clipped exterior wireframe. Right-click the cut to set the rotation center. **Probe** continues to report original visible mesh nodes, and **Export PNG** captures the current section and legend.

## Animate a contour

1. Open an FRD file and select the field and component to animate. Set the camera, palette, deformation scale, and section plane before opening **Animate → Contour Animation**.
2. Select **First frame**, **Last frame**, and **FPS**. The dialog lists compatible saved frames from the active analysis series in FRD order, including saved modes, and reports frames missing the selected field or component. The default range covers all matching frames at 12 FPS. Playback and export require at least two matching frames.
3. Use **Play** to preview, **Pause** to hold a frame, or **Stop** to return to the original view. Choose **Export MP4** to capture the selected sequence to a file.

CCXVis computes one finite color range for the whole selection so the same color represents the same value throughout. With deformation enabled, each selected frame needs complete, usable nodal displacements. The animation retains the camera, palette, color bands, section plane, legend, and orientation triad, and adds the step, increment, or mode label to the viewport.

Preview works independently of FFmpeg. MP4 export requires a working `ffmpeg` on `PATH` with the `libx264` or `libopenh264` encoder. It writes one H.264 video frame per matching FRD frame at the chosen FPS, using `yuv420p` and even image dimensions. You can cancel during capture or encoding. CCXVis publishes the destination after encoding succeeds. If export fails to start, check that `ffmpeg -version` runs from the environment used to launch CCXVis. [FFmpeg codec documentation](https://ffmpeg.org/ffmpeg-codecs.html)

## Export contours in batch

Run a JSON manifest directly or open the interactive terminal menu. Use the Batch help command for a quick reference.

```sh
ccxvis --batch jobs.json
ccxvis --batch-menu
ccxvis --batch --help
```

The [Batch guide](docs/batch.md) includes an example manifest, the supported view settings, and troubleshooting. Rendering requires a working OpenGL display. MP4 export also requires FFmpeg.

## Plot an XY curve

Choose **Tools → XY Plot** and open a data file. Each file opens in its own plot window, including when the FRD viewport is empty. Choose the **X axis** and check one or more **Y series**. The colored keys identify the curves. Scroll to zoom, drag to pan, and use **Reset View** to return to the full data range.

| Input | Default X | How samples are paired |
| --- | --- | --- |
| Comma-separated CSV or a whitespace table (`.dat` or `.txt`) | First column | Values in the same row |
| Solver status (`.sta`) or convergence (`.cvg`) | **Record** | Values on the same solver output line |
| Standalone eigenvalue or buckling table | **Mode** | Values in the same mode row |
| Native CalculiX `.dat` time histories | **Time** | A selected X series is matched to each Y series by exact recorded time |

Tables accept optional headers, quoted CSV fields, and `E` or `D` exponents. Blank and nonfinite samples create gaps, and malformed rows report their line number. Save the following as `history.csv` to try a time history or choose **Displacement (mm)** as X to plot a force–displacement curve.

```csv
Time (s),Displacement (mm),Force (N)
0.0,0.0,0.0
0.1,0.2,12.5
0.2,0.5,26.0
0.3,0.2,9.0
```

Native DAT input covers supported `*NODE PRINT` blocks for displacement, velocity, temperature, force, heat generation, pressure, and mass flow, including printed force and heat totals. Series labels identify the quantity, set, node or set total, and component. The `(L)` marker identifies values printed in local coordinates. Time-aligned XY curves keep the recorded Y sample order so loops stay intact. The plot reports unmatched times and ambiguous duplicate times. Use the Y-series filter to locate a set, node, element, integration point or component.

For `*EL PRINT`, select a series such as **Stresses · EALL · Element 1 · IP 2 · sxx** to inspect the recorded integration-point value. Choose **Add IP Means** to append per-element arithmetic means for each global component. Filter for `IP mean` to find these series. The XY calculation uses the points recorded for each element across the history. Missing, duplicate or nonfinite samples create gaps. The FRD viewport continues to show nodal results. Extrapolation and averaging can make peak values differ. XY Plot also supports element totals, surface resultants, selected contact blocks and standalone eigenvalue and buckling tables.

Open `.sta` or `.cvg` in the same dialog for solver progress. **Record** preserves the order of retries. In STA, **Unconverged** is 1 for an attempt marked `U`. In CVG, select force or flux residuals and displacement or temperature corrections to compare iteration histories.

## Troubleshooting

| Symptom | What to check |
| --- | --- |
| DNF cannot find a ParaView package | Run `dnf list --available 'paraview-openmpi*'` and check the enabled repositories. The build needs the development package. The binary needs the matching runtime. |
| A binary reports a missing shared library | Run `ldd /path/to/ccxvis` on the executable and check for missing Qt or VTK libraries. Verify that the machine uses Rocky Linux 9 x86_64. |
| The 3D view or batch capture cannot start | Check the display and OpenGL driver in the session that launches CCXVis. Running `ccxvis --version` tests the executable without opening a display. |
| The input deck editor is unavailable | Place a readable text input deck next to the FRD with the same base name. |
| The averaging window is empty | Open the matching DAT and check for global integration-point output. [Requesting element output](#average-integration-point-results) shows the required solver cards. |
| MP4 export fails | Check `ffmpeg -version`, H.264 encoder availability and write access to the destination. Use a new output filename. |

When [reporting a problem](https://github.com/junghoon-vane/CCXVis/issues), include the CCXVis version, OS, installation method, field and frame, steps to reproduce and any error text. If possible, reproduce it with a bundled example or a small model you can share.

## Test

For the Qt 5 build above, run `ctest --test-dir build --output-on-failure`. The default suite includes FRD and curve parsing, the four integration-point examples, shell sections, animation state, section geometry, input deck editing and batch preflight. The total depends on the configured options. The MVP run included the upstream FRD and solver-backed tests.

To test only the FRD library without Qt or VTK, run

```sh
cmake -S . -B build-headless -G Ninja -DCCXVIS_BUILD_GUI=OFF
cmake --build build-headless
ctest --test-dir build-headless --output-on-failure
```

Set `CCXVIS_BASELINE_FRD` at configure time to the absolute path to CGX 2.23's `examples/result.frd` to add a modal parity test and, for GUI builds, an offscreen desktop workflow test. Set `CCXVIS_TEST_RENDERING=ON` and run CTest from a working graphical session to exercise batch PNG and MP4 exports. The MP4 test uses `ffmpeg` and `ffprobe`. With the upstream fixture configured, this option also exercises interactive viewport PNG capture.

### Solver-backed welding regressions

Enable `CCXVIS_TEST_WELDING` and supply the absolute path to a CalculiX CrunchiX 2.23 executable. If your solver uses Intel MKL or another external runtime, load that environment in the same shell before running CTest. The runner verifies the version, runs each deck in a separate build directory with one solver thread, and retains solver stdout, stderr, STA, FRD, and DAT output.

```bash
ccx_path=$(realpath "$(command -v ccx)")

cmake -S . -B build-welding-headless -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCCXVIS_BUILD_GUI=OFF -DBUILD_TESTING=ON -DCCXVIS_TEST_WELDING=ON \
  -DCCXVIS_CCX_EXECUTABLE="$ccx_path"
cmake --build build-welding-headless
ctest --test-dir build-welding-headless --output-on-failure

cmake -S . -B build-welding-rocky -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCCXVIS_BUILD_GUI=ON -DCCXVIS_QT_MAJOR=5 -DCCXVIS_PARAVIEW_VTK_ROOT=/usr \
  -DBUILD_TESTING=ON -DCCXVIS_TEST_WELDING=ON -DCCXVIS_CCX_EXECUTABLE="$ccx_path"
cmake --build build-welding-rocky
ctest --test-dir build-welding-rocky --output-on-failure
```

The three cases check free thermal expansion, a nonuniform thermoelastic heating and cooling cycle, and steady-state conduction. They compare physical fields against analytical solutions at four accumulated times. The headless build checks FRD fields. The Rocky Qt 5 build also checks native DAT histories and their agreement with FRD. Failure-injection tests modify copies of solver output and check the expected diagnostics. The option defaults to off for builds without a configured solver.

Use `-L '^welding$'` for the solver and positive post-processing cases or `-L '^welding_negative$'` for failure injections and their required fixtures. Add `--repeat until-fail:3` to check repeatability. The optional `CCXVIS_BASELINE_FRD` still enables the existing upstream fixture tests.

## Release notes

### 0.1.0 MVP · December 28, 2026

| Area | Improvements |
| --- | --- |
| [Desktop and contours](#inspect-results) | Updated the theme, toolbar icons and file chooser controls. **View** follows **Fit**, and the component list follows the selected field. Added ten background shades, installed legend fonts, font sizes and continuous or discrete scales with adjustable bands. |
| [Input decks](#modify-the-input-deck) | Opening an FRD loads its companion input deck. Find and edit loads or boundary conditions under **Tools → Modify input deck**, then save a new simulation deck with **Save As**. |
| [Batch export](docs/batch.md) | Run JSON jobs for PNG and MP4 output with shared or per-job view settings, frame selection and derived fields. Added a terminal menu, command-line help and a batch guide. |
| [FRD compatibility](docs/result-capabilities.md) | Handle repeated headers and underreported ASCII element counts. Report unmatched result rows and empty fields. All 226 CalculiX 2.23 reference FRDs opened in the offscreen GUI check. Two had empty energy datasets. |
| [Engineering results](#engineering-contours-and-overlays) | Added principal stresses and strains, maximum shear, Tresca, mean stress, triaxiality, yield-based safety factor, vector magnitudes and contact pressure, slip and shear inspection. |
| [Direction and motion](#engineering-contours-and-overlays) | Added vector arrows, principal axes, velocity streamlines and harmonic amplitude, phase, cycle playback and deformation. |
| [XY Plot](#plot-an-xy-curve) | Expanded DAT support for element, integration-point, surface and contact histories, totals and standalone modal tables. Added series filtering, element and shell station means, and STA and CVG plots for solver progress and convergence. |
| [Integration points](#average-integration-point-results) | Added a separate 3D window for element means, extrapolation and nodal averaging. Adjust thresholds and material boundaries, choose when to compute invariants, probe nodes and export CSV. |
| [Shell sections](#shell-section-point-averaging) | Inspect lower, middle and upper stations, interpolated midplanes, extrapolated faces and individual composite plies on supported native and expanded shells. |
| [Data coverage](#integration-point-data-coverage) | Check how much of the model has DAT records, show omitted elements in grey, merge compatible element sets and control averaging at partially covered nodes. |

## Source and license

The FRD block layouts and decoding flow in `src/FrdDocument.cpp` were adapted from Klaus Wittig's CalculiX GraphiX 2.23 `src/readfrd.c`. The upstream file SHA-256 is `641bb8256fb7b80417c7ad3576ea83465f3de2eb54995f87464755e950ac7db8`. The adaptation uses compact mesh indices and checked, deferred field reads. [CalculiX source and downloads](https://dhondt.de/)

This source is distributed under [GPL-2.0-only](LICENSE). Qt and VTK are external dependencies with their own license terms.
