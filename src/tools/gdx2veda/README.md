# gdx2veda

gdx2veda writes the data of a GDX file as the cube files that VEDA, the analysis tool of the ETSAP/TIMES community, imports. A VEDA data definition file (`.vdd`) maps GAMS symbols to the tabs (dimensions) of the cube.

This is a C++ port of the Delphi gdx2veda (`src/gdx2veda` in devel/products: `gdx2veda.dpr` and `vdd.pas`). It keeps the Pascal structure and names, and its output is byte-identical to the Delphi version, quirks included. `vdd.cpp` is the parser from `vdd.pas`, `gdx2veda.cpp` the main program from `gdx2veda.dpr`.

## Usage

| Command | Result |
|---|---|
| `gdx2veda`, `-h`, `-help`, `/?`, `?` | Usage |
| `gdx2veda --help` | Usage and the `.vdd` syntax |
| `gdx2veda audit` | Audit line |
| `gdx2veda <gdx>` | Symbol table on screen, all records in `<gdx>.csv` |
| `gdx2veda <gdx> <vdd> [<run>] [<dumpfile>]` | Cube files for run `<run>` |

The run name defaults to the GDX file name without extension. `<dumpfile>` receives the parsed `.vdd` file, written back in `.vdd` syntax.

## Output files

| Run name | `[Options] Format` | Files |
|---|---|---|
| `<run>` | `veda` (default) | `<run>.vd`, `<run>.vde`, `<run>.vds` |
| `<run>` | `csv` | `<run>_vdheader.csv`, `<run>_vd.csv`, `<run>_vde.csv`, `<run>_vds.csv` |
| `<run>.csv` | `veda` | `<run>_vd.csv` (column header line, then data), `<run>_vde.csv`, `<run>_vds.csv` |
| `<run>.csv` | `csv` | `<run>_vdheader.csv` (column header line), `<run>_vd.csv`, `<run>_vde.csv`, `<run>_vds.csv` |

- `.vd`: a header of `*Key- value` lines (`ImportID`, `Dimensions`, `SetsAllowed`, `FieldSize`, …), then one line per data record: one column per tab, then the value (`PV`), or the value pair (`PV,DV`) with `ValueDim 2`. A tab the record has no index in gets `"-"`, or an empty field with a `.csv` run name.
- `.vde`: element texts, one line per tab and element: `"Tab","element","text"`. Elements of a text set that have no text get their name as text. With a `[ParentDimension]`, a parent column follows the tab.
- `.vds`: subset memberships: `"Tab","subset","element"`, again with a parent column after the tab if there is a parent dimension.

## The .vdd file

Lines starting with `*` and empty lines are ignored. Blanks, commas and tabs separate tokens, and quotes around a token are optional. Section headers and names are case-insensitive. In `[DataEntries]`, `[DimensionText(All)]` and `[(Parent)SubSets]`, a tab name stands for its tuple members.

| Section | Line | Effect |
|---|---|---|
| `[DataBaseName]` | `name` | `VEDAFlavor` in the `.vd` header (default `MyVEDA`) |
| `[Dimensions]` | `Tab member1 member2 …` | A tab (cube dimension) and its tuple members. A tab without members gets one member `Tab_`. The tab named `Attribute` receives the attribute names. |
| `[DataEntries]` | `attribute gams_name[.suffix] member …` | One `.vd` line per record of the symbol, with each index assigned to a tuple member. Suffixes: `l`, `m`, `lo`, `up`, `lm`. A member `/element/` keeps only records with that element at this index position. |
| `[DimensionText]` | `gams_set member …` | `.vde` texts from the set, for elements that occur in the data |
| `[DimensionTextAll]` | `gams_set member …` | `.vde` texts for all elements of the set |
| `[SubSets]` | `subset gams_symbol member …` | `.vds` lines for the elements of the symbol (set or parameter). Several lines with the same subset name add up. If a GDX symbol is named like the subset, a `"<Tab>SET","subset","text"` line goes to the `.vde` file. |
| `[ParentDimension]` | `parent_tab child_tab …` | Adds the parent column to `.vde` and `.vds`, and `ParentDimensions` to the `.vd` header. One-dimensional tabs only. |
| `[ParentDimensionTextAll]` | `2d_set parent_tab child_tab` (either order) | `.vde` texts of the child tab, with the parent element in the parent column |
| `[ParentSubSets]` | `subset 2d_set parent_tab child_tab` (either order) | `.vds` lines with the parent element in the parent column |
| `[SpecialValues]` | `EPS\|INF\|MINF\|NA\|UNDEF value` | Value written for a special value. Defaults: `0`, `+1e30`, `-1e30`, `9999999999`, `8888888888`. Values that are not numbers are written in quotes. |
| `[Options]` | see below | |

Options:

- `TupleSeparator "s"`: separator between tuple members in a column (default `.`).
- `ShowAllSeparators`: keep separators next to empty tuple members (`"a."` instead of `"a"`).
- `ValueDim 2`: write `PV,DV` pairs. `.lm` entries of variables and equations write level and marginal, all others the value and `0`.
- `SetsAllowed tab …`: the tabs listed in the `SetsAllowed` header line (default: all but `Attribute`).
- `Scenario set`: writes the text of the element named like the run from this one-dimensional set as a `"Scenario"` line to the `.vde` file.
- `Format veda|csv`: see the output files.
- `RelaxDimensionAll`: allow `[DimensionTextAll]` sets whose dimension differs from the number of members listed.
- `Not-0 attribute …`: skip records of these attributes whose value is zero after mapping the special values, so EPS counts as zero by default.

## Quirks kept for compatibility

- The `.vde` and `.vds` lines of a tab are sorted neither by name nor by UEL order. The Delphi version stores each tuple as a string of the bytes of its UEL numbers in a case-sensitive hash list, which inherits the case-insensitive comparison of `TXStrHashList`. So the lines are in the order of the little-endian bytes of the UEL numbers, with bytes 97 to 122 compared as 65 to 90. The `veda_example` tests show it: year 2084 comes between 2051 and 2052.
- The suffix `.lm` without `ValueDim 2` writes the scale, not the level. In the GDX dump mode, the `.lm` line of a variable or equation is the scale as well.
- Errors found while writing the `.vds` file (a set with too many dimensions, a duplicate tuple member, an index that is not a member of the tab) end gdx2veda with exit code 0, after a part of the `.vde` and `.vds` files was written. So does `Record … has not a valid tab`.
- A `<Tab>SET` line is written for every GDX symbol named like a subset. The Delphi version meant to require a set, but its check (`not SyType = integer(dt_set)`) is never true.
- `[ParentSubSets]` lines in the order `subset 2d_set child_tab parent_tab` file the subset under the parent tab, so the `.vds` lines name the parent tab with the child elements.
- The "not unique" errors of `[Dimensions]` never appear: adding a name that exists returns its existing entry instead of failing.
- The checks for duplicate indices in `[DimensionText(All)]`, and for children used in both `[DimensionText(All)]` and `[ParentDimensionTextAll]`, compare with the last entry only.
- Element texts are written in quotes without escaping quotes inside them.
- A token ends at the first blank before it ends at a comma: `a,b c` gives the tokens `a,b` and `c`.
- Strings are cut at 255 characters like Pascal short strings, and attribute and GAMS names at 63. A `.vdd` line is cut at 255 characters as well.
- In the GDX dump mode, the name column of a scalar parameter is `""`.

## Tests

`src/tools/tests/gdx2veda.py` runs gdx2veda on `tests/examples/veda_example.py` and the `.vdd` files in `tests/examples/vdd`, and compares the exit code, stdout and all files written with `tests/output/gdx2veda/<case>`. The golden files come from the Delphi gdx2veda of a GAMS installation. To write them again, for example after adding a case:

```sh
UV_PROJECT_ENVIRONMENT=$PWD/.venv uv run --no-dev --directory src/tools -m tests.gdx2veda_golden
```
