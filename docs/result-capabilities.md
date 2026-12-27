# Result coverage and limitations

CCXVis reads saved CalculiX outputs. These checks distinguish successful import from the availability of finite values. The numerical examples in the [validation guide](../examples/README.md) cover specific models and settings.

## Baseline

The original offscreen GUI opened 215 of 226 reference FRDs. In 211 files each dataset yielded at least one finite value. The DAT reader found at least one native curve in 389 of 507 nonempty files. These checks measure readability only.

## Verification and limits

The 0.1.0 MVP desktop build passed 21 configured tests, including the four-example validation test, nine positive welding checks and two negative checks. A separate headless build passed its two FRD tests. The [user guide](../README.md#engineering-contours-and-overlays) describes the menu actions and [batch guide](batch.md#select-fields-and-frames) lists manifest keys.

| CalculiX 2.23 reference check | Baseline | Updated |
| --- | --- | --- |
| FRD opened by the offscreen GUI | 215 / 226 | 226 / 226 |
| FRD with at least one finite value in each dataset | 211 / 226 | 224 / 226 |
| Readable datasets in the files that opened | 3,284 / 3,288 | 3,315 / 3,317 |
| Nonempty DAT with some plottable output | 389 / 507 | 478 / 507 |

Opening a file only verifies loading. Each dataset was checked for at least one finite sample across its components. The test does not establish accuracy or completeness for every channel. The GUI and VTK geometry checks ran offscreen. A desktop OpenGL session was unavailable for image inspection.

### FRD compatibility

Nine reference files repeat the initial header. Two ASCII element blocks report fewer elements than they contain. CCXVis reads all complete records through the terminator in `concretebeam` and `shell3`. Connectivity, IDs, short blocks and file termination remain checked. In `induction2` and `modelchel`, 368 temperature and 3 stress rows respectively have no mesh node. The reader discards those rows and reports their count in the status bar. The `square` and `leifer1` meshes open with empty energy blocks. No values are synthesized.

### Engineering results and DAT histories

The symmetric tensor uses the recorded off-diagonal tensor components. Principal values are sorted from largest to smallest. Tresca is the difference between largest and smallest principal stress. Maximum shear is half that difference. Mean stress uses tension-positive sign. Triaxiality divides mean stress by von Mises stress. Only complete, finite samples contribute. In an independent check of 2,000 random symmetric tensors, principal values agreed with NumPy and the largest relative eigenvector residual was below 7 × 10⁻¹⁶.

Of 629 DAT reference files, 122 were empty. The updated reader found 431 time-history files and 47 standalone mode tables. It could not plot 29 nonempty files. Examples include optimization summaries, orientation design variables and repeated slave-face samples without stable point identifiers. Mixed files prioritize time histories. The standalone mode reader takes the first recognized table. Integration-point data are available in XY Plot and in the separate [3D averaging window](../README.md#average-integration-point-results). The main view continues to use FRD nodal contours. A positive uniform yield strength applies only to the current file.

#### Shell sections

[Shell section-point averaging](../README.md#shell-section-point-averaging) supports S3, S4, S4R, S6, S8 and S8R. The regression checks cover in-plane extrapolation, separate Gauss stations, face extrapolation, ply-specific histories, discontinuities and the section selector. CalculiX 2.23 runs of the [two-element bending model](../tests/fixtures/averaging/shell-bending.inp) returned matching lower and upper SXX values at node 1 with 2D and expanded 3D output.

### Directional and harmonic results

Vector overlays sample up to 1,500 nonzero nodes. Principal axes omit repeated eigenvalues. Contact pressure masking keeps only positive CPRESS. Slip and shear use the Euclidean norm of their two tangential components.

The harmonic preview accepts PDISP and PSTRESS magnitude/phase channels and supported real/imaginary pairs in the same frame, including DISP/DISPI and STRESS/STRESSI. At cycle angle θ the response is real × cos θ − imaginary × sin θ. Playback is an interactive cycle at the selected frequency. Saved-frame movie export remains separate. Tests check the phase convention and restore the original deformation on close.

### Flow and convergence

Velocity streamlines use up to 100 cell-center seeds in complete 3D cells. The integrator follows a single saved velocity field in both directions using fourth-order Runge–Kutta integration. It stops at the mesh boundary, after twice the bounding-box diagonal or at the step limit. For structural VELO, the curves illustrate instantaneous nodal velocity, with no implication of fluid transport. A uniform-flow test verifies both directions and rejects a cell with an absent sample.

XY Plot reads the standard seven-column STA and nine-column CVG summaries, including the CalculiX C0NVERGENCE header spelling. Tests cover cutbacks, repeated increments and solver-generated status and convergence logs. Reopen the file to load newly written records.
