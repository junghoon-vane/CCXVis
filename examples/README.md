# Validate integration-point coverage in CCXVis

Each folder contains a CalculiX 2.23 input deck and ready-to-open results. Keep the `.frd`, `.dat`, `.inp` and any `.12d` file together. The models use mm, N and MPa.

| Open this file | Start with | Expected coverage | Merge with | What to check |
| --- | --- | --- | --- | --- |
| [01-plate/plate.frd](01-plate/plate.frd) | EALL · SXX | 20 / 24 (83.3%) | CORE | Grey patch and partial-node averaging |
| [02-overlap/overlap.frd](02-overlap/overlap.frd) | PAIR · SZZ | 2 / 3 (66.7%) | LAST or OVERLAP | Duplicate elements contribute once |
| [03-load-steps/steps.frd](03-load-steps/steps.frd) | LEFT · SXX | 1 / 2 (50%) | RIGHT | Time, component and material boundaries |
| [04-shell/shell.frd](04-shell/shell.frd) | ROOT · SXX | 1 / 2 (50%) | TIP | Expanded shell geometry and section points |

## Start here

From the project root, run `./build/ccxvis examples/01-plate/plate.frd`. For subsequent examples, use **File → Open FRD**.

1. Open **Result → Integration Point Averaging**. The new window reads the matching DAT. The main FRD window continues to show the solver's nodal output.
2. Choose **Stresses** for the indicated set, then select the component. Use **Average at nodes**, **Threshold 100%**, **Show missing in grey** and **Average at partial nodes**. Leave **Across materials** off unless directed below.
3. Check the coverage line. Click a node in the averaging window to probe it. For coincident values, use **Export CSV** and filter by the **Node** column. Each row represents an element and node. **Contributors** is the number of values combined at that point.
4. Open **Merge ELSETs** and check the indicated set. All four examples should now show **100%** with no grey elements. Uncheck the set to return to partial coverage.

## 1. Plate with a missing centre patch

The [plate deck](01-plate/plate.inp) prescribes axial displacements on seven planes. The six columns have SXX values of 10, 20, 30, 40, 50 and 60 MPa. The set named EALL intentionally omits the four centre elements. The plate has no physical hole.

Top view of element IDs, with the CORE elements in brackets

```text
     +Y
      ↑
      19   20   21   22   23   24
      13   14  [15] [16]  17   18
       7    8  [ 9] [10]  11   12
       1    2    3    4    5    6   → +X
```

- **EALL** should report 4 missing elements and 16 boundary nodes. Toggle **Show missing in grey** to hide and restore the centre patch. Coverage and values stay the same.
- At top node **45** at (2, 1, 1), elements 2, 3 and 8 contribute 20, 30 and 20 MPa. Expect **23.3333 MPa** and three contributors.
- Clear **Average at partial nodes**. At node 45, the three CSV rows now show 20, 30 and 20 separately. Node **44** at (1, 1, 1) remains fully covered and reads **15 MPa** from four contributors.
- Merge **CORE**. Element 9 adds 30 MPa at node 45. The new average is **25 MPa** from four contributors. Top centre node **53** at (3, 2, 1) now reads **35 MPa**.

## 2. Overlapping element sets

The [three tetrahedra](02-overlap/overlap.inp) share edge 1–2 and have different materials. Turn on **Across materials** and inspect **SZZ** at node **2**. PAIR includes elements 1 and 2. LAST contains element 3. OVERLAP contains elements 2 and 3.

| Selection | SZZ (MPa) | Contributors |
| --- | --- | --- |
| PAIR | 15 | 2 |
| PAIR with partial averaging off | 10 and 20 separately | 1 per row |
| PAIR + LAST | 20 | 3 |
| PAIR + OVERLAP | 20 | 3 |
| PAIR + LAST + OVERLAP | 20 | 3 |

Check the contributor count even if the stress looks correct. Counting element 2 twice would still give a mean of 20.

## 3. Two load steps and a material interface

The [two-brick deck](03-load-steps/steps.inp) prints stress and strain for each half at two load levels. Choose **Stresses · LEFT** at time **0.5**. The merge menu should offer only **RIGHT** stresses at that time. Merge and inspect node **2**. Repeat at time **1**. Changing the base block clears the previous merge.

| Time | SXX with materials separate (MPa) | SXX with **Across materials** on (MPa) |
| --- | --- | --- |
| 0.5 | 5 and 15 | 10 |
| 1 | 10 and 30 | 20 |

Full coverage and separate stresses can coexist. With **Across materials** off, each material retains its own result at the interface.

## 4. Shell cantilever in bending

The [shell deck](04-shell/shell.inp) requests expanded 3D output for two S4 elements. The averaging window reconstructs the midsurface and original node numbers. ROOT alone should report one missing shell and two boundary nodes, **2** and **5**.

Select **SXX** and inspect node **2**. Expect approximately the following values in MPa.

| Sets | Shell section point | SXX |
| --- | --- | --- |
| ROOT | Lower Gauss point | −10.23146 |
| ROOT + TIP | Lower Gauss point | −6.85743 |
| ROOT + TIP | Midplane (interpolated) | 0 |
| ROOT + TIP | Upper Gauss point | +6.85743 |

The two shell normals point along +Z. Switching between the lower and upper stations reverses the bending stress while coverage stays at 100%.

## Repeat the numerical checks

The desktop test build reads the supplied results through CCXVis and checks element counts, boundary nodes, contributor counts and stresses. Run from the project root with testing enabled.

```sh
cmake --build build --target coverage_examples_test
ctest --test-dir build -R '^coverage_examples$' --output-on-failure
```

To solve a deck again, copy its input to a scratch directory so the reference results stay intact. For example, with CalculiX available as `ccx`, run

```sh
work=$(mktemp -d)
cp examples/01-plate/plate.inp "$work/"
(cd "$work" && ccx -i plate)
./build/ccxvis "$work/plate.frd"
```
