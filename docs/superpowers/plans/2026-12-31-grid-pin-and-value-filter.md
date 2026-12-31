# Grid Pin and Value Filter Implementation Plan (Lote C)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Persist pinned columns per table by column name with a non-scrolling frozen column overlay, and add an Excel-style distinct-value checkbox filter dialog backed by server-side `Connector::distinct_values`.

**Architecture:** Pure layout helpers extended by-name in `column_layouts.cpp`; pure typed `FilterGroup` builder and choice-set helpers in `src/core/value_filter.cpp`. Live distinct queries run on `spawn` workers with `Deadline` + `CancelPtr` and post back guarded by generation counter. Filter SQL produced only via `sqlgen.cpp` `In`/`IsNull` typed conditions.

**Tech Stack:** C++20, Slint 1.19.0.

**Spec:** `docs/superpowers/specs/2026-12-31-reliability-ux-sql-grid-design.md` (Lote C). Depends on Lotes A and B merged in working tree.

## Global Constraints
- `FilterGroup` conditions built only via typed `Condition` (`Op::In`, `Op::IsNull`) with original `Value` types (never converted through display strings — numeric `123` must bind as integer, bool as bool, NULL via `Op::IsNull`).
- Never construct `Condition` with `well_formed() == false`: `Op::In` requires non-empty values (`sqlgen.cpp` throws on `In` empty via `cond_sql` well_formed check), Apply disabled when zero values chosen. Total `In` values per condition must stay ≤ 1000 (`sqlgen.cpp:141` max 1000 — if user selected > 1000 values chunk into multiple `In` conditions joined by `Logic::Or` inside a single `FilterGroup`! Implement chunking in `make_value_filter` with `groups` of ≤1000 `In` values + optional `IsNull` group so 200/500/all selected never violates limit — pure unit-test chunking with 1205 non-null values!).
- UI callbacks/timers wrapped in `slint_safe`; distinct queries run in `spawn` with generation counter and cancelled on close/disconnect/table switch.
- No changes without PK lost; value filters only affect reading `req_.filter` (clear `value_filters_` on table close/disconnect, save/restore per tab).

## Review Focus
- Stored layout JSON without `"pinned"` (from 0.2.8/0.2.9) loads cleanly with all `pinned == false`; unknown pinned column names ignored; pinned columns cannot be hidden (`colcfg-toggle` on a pinned column either unpins it or refuses hiding — define exact rule: attempting to hide a pinned column unpins+unhides? Clear rule: pinned columns are always shown; toggling visibility on a pinned row does nothing or unpins first? Simplest explicit rule: toggling visibility on pinned row does NOT hide it (button disabled or unchecks pinned? Keep `colcfg-toggle` if pinned -> just unpins and keeps visible so user has one-click to change? No, least surprising: `colcfg-toggle` on pinned row refuses to hide (keeps `hidden=false`); user can unpin via pin button first — document in tooltip/tests).
- Pinned columns stay at fixed left screen `x` while horizontal scrollbar `hs.pos` moves; non-pinned columns scroll underneath and are visually covered by opaque pinned overlay.
- Changing search in value filter must not lose previously checked values from a different search; Apply uses full `vf_chosen_` set and returns `FilterGroup` that produces valid SQL (`build_select` in `sqlgen` tested for 1205 values -> multiple chunks joined with OR, no throw, params count exact).
- `NULL` values in distinct results toggle `IsNull` group and bind zero parameters for NULL itself.
- Pre-selecting on re-open of an already value-filtered column checks previously chosen values.

---

### Task 1: `ColumnLayout`/`ColumnView` pinned support (by name)
**Files:**
- Modify: `src/column_layouts.h`, `src/column_layouts.cpp` (`resolve_layout`, `layout_from_view`, `load`/`save` JSON), `tests/test_column_layouts.cpp` (extend existing test file or new `tests/test_value_pin.cpp` — extend `tests/test_column_layouts.cpp` following its existing style)
- Test: `tests/test_column_layouts.cpp`

**Interfaces:**
- Produces:
  - `ColumnLayout::pinned` (`std::vector<std::string>`).
  - `ColumnView::pinned` (`std::vector<bool>`, size `columns.size()`).

- [ ] **Step 1: Write failing tests in `tests/test_column_layouts.cpp`**
  - Layout with `order={"b","a","c"}`, `pinned={"a"}`, `hidden={"a","b"}` and columns `{"a","b","c"}` -> `resolve_layout` gives: `view.pinned == {true,false,false}`, `view.hidden[0] == false` (pinned forced visible), `view.hidden[1] == true` (b hidden), `view.order` starts with `0` (`view.order[0] == 0` and pinned columns all before non-pinned), `view.hidden` has at least one visible.
  - Multiple pinned `{"c","a"}`: all pinned indices come before non-pinned in `view.order`, relative order of pinned is natural column order (`0` then `2`).
  - `layout_from_view` round-trip preserves pinned names and re-resolves identically.
  - `ColumnLayouts` store round-trip JSON in temp dir persists `"pinned"`; JSON written by hand without `"pinned"` loads with `pinned.empty()`.
- [ ] **Step 2: Run `dbpro_tests` -> RED.**
- [ ] **Step 3: Implement in `column_layouts.h/.cpp`**
  - `ColumnLayout` add `std::vector<std::string> pinned;` `ColumnView` add `std::vector<bool> pinned;`.
  - `resolve_layout`: build `hid` set from `layout.hidden`, `pin_set` from `layout.pinned`. First pass natural base order? Rule: `v.pinned.assign(n, false)` set true for indices whose name in `pin_set`. `v.hidden` from `hid` except `pinned[k] -> hidden[k] = false`. Build `v.order`: first all `k` with `pinned[k]` in natural index order, then non-pinned following existing `layout.order` matching (skip pinned already added & used) then remaining non-pinned. Guarantee `visible > 0` (at least first non-hidden or `v.order[0]` shown).
  - `layout_from_view`: `l.order` from `view.order` (`columns[view.order[p]]`, clear `l.order` only if natural order AND no pins? If pinned exist `view.order` starts with pinned indices which is non-natural so `natural` flag already false — keep `l.order` consistent); `l.pinned` names of `k` where `pinned[k]`.
  - `load`/`save` JSON add `pinned` (`j.value("pinned", std::vector<std::string>{})` / array). Check `save` skip logic if layout empty (`order/hidden` empty -> don't forget `pinned` non-empty must also be considered non-empty so entry is saved! Inspect lines 60-120 of `column_layouts.cpp` and update emptiness condition to include `l.pinned.empty()`).
- [ ] **Step 4: Build `dbpro_tests` -> run tests -> GREEN.**
- [ ] **Step 5: Commit** `feat: support pinned columns in per-table column layouts`

### Task 2: Pure value filter builder & choice-set helpers
**Files:**
- Create: `src/core/value_filter.h`, `src/core/value_filter.cpp`, `tests/test_value_filter.cpp`
- Modify: `CMakeLists.txt` (`src/core/value_filter.cpp` in `dbpro_core`, `tests/test_value_filter.cpp` in `dbpro_tests`)

**Interfaces:**
- Produces:
  ```cpp
  FilterGroup make_value_filter(const std::string &column, const std::vector<Value> &chosen_vals);
  std::vector<bool> initial_value_checks(const FilterGroup *prev_for_column, const std::vector<Value> &vals);
  bool same_value(const Value &a, const Value &b); // compares kind and payload (i for Bool/Int, s otherwise; Null equals Null)
  void toggle_value_in_choices(std::vector<Value> &chosen, const Value &v, bool add);
  ```

- [ ] **Step 1: Write failing tests**
  - `make_value_filter("country", {Value::text("ES")})` -> group non-empty; `build_select(Dialect::Postgres, meta_with_country_text, req_with_group)` -> SQL contains `IN (` with 1 bound param, param is `"ES"` text. (`meta_with_country_text` construct `TableMeta` with `TableRef` and 1 `ColumnInfo` `name="country"`, `cls=TypeClass::Text`.)
  - NULL mixed: `chosen_vals = {Value::null(), Value::integer(5)}` -> `build_select` SQL contains `IN` OR `IS NULL` in a parenthesized group (no `IN ()`), params size == 1 (NULL is not bound as param because `IsNull` op has 0 params), verify `build_select` succeeds with `limit=100`. Single null only `{Value::null()}` -> SQL `IS NULL`, 0 params. Empty `chosen_vals` -> `g.empty()` true (UI never applies empty since `vf-can-apply` is false).
  - >1000 non-null values: `chosen_vals` = 1204 ints (1..1204) -> `make_value_filter` produces `FilterGroup` that passes `build_select` without `too many values in list (max 1000)` throw (chunks `In` lists to ≤1000 using `Logic::Or` groups: `FilterGroup` `logic = Logic::Or` with `groups` each containing one `In` cond ≤1000; with `IsNull` included as one more group in the same `Or` parent so `(IN (...) OR IN (...) OR col IS NULL)` works!). Assert `req` build params count == 1204.
  - `initial_value_checks(prev, vals)`: no prev -> all `true` (open dialog default selects all visible values); prev `In` containing `{5}` plus `IsNull` group -> checks `[false,true]` for `[5,7]` etc. (`initial_value_checks` examines `prev->conds` and `prev->groups` for `Op::In` values and `Op::IsNull`).
  - `toggle_value_in_choices` adds/removes matching `same_value` entries preserving other chosen values; `same_value` distinguishes integer `5` from text `"5"` (`Value::integer(5)` vs `Value::text("5")` -> `false` so typed matching stays exact).
- [ ] **Step 2: Run RED -> implement `value_filter.h/.cpp` -> run GREEN and full `dbpro_tests`.**
- [ ] **Step 3: Commit** `feat: add typed value filter builder and choice helpers`

### Task 3: Pin UI overlay and ColumnsDialog toggle in `Controller` + Slint
**Files:**
- Modify: `ui/types.slint` (`ColumnUi.pinned`, `ColumnUi.px`, `ColumnCfgUi.pinned`), `ui/backend.slint` (`pinned-width`, callback `colcfg-pin`), `src/app.cpp` (`ensure_view`, `make_col_ui`, `col_x`, `pinned_width`, `colcfg` handlers, `store_view`, `ensure_layout_sizes`), `ui/grid.slint` (skip pinned in scrolling rows/headers; add frozen overlay), `ui/dialogs.slint` (`ColumnsDialog` pin button), `src/i18n.cpp` (`cols.pin`, `cols.unpin`, `cols.pinned-hint`), `tests/ui/columns.txt` or new `tests/ui/pin-columns.txt`
- Test: unit layout tests + new `tests/ui/pin-columns.txt` UI selftest.

**Interfaces:**
- Consumes: `ColumnLayout::pinned`, `ColumnView::pinned` (Task 1).
- Produces:
  - `ColumnUi` new fields `pinned: bool`, `px: length` (position inside pinned overlay, starting at `0px`).
  - `Backend`: `in property <length> pinned-width: 0px;`, callback `colcfg-pin(int)`.
  - Controller `double pinned_width();` returns sum of `widths_[k]` for visible pinned columns; `make_col_ui(ci)` sets `u.pinned = view_.pinned[ci]`, and `u.x`:
    - For pinned columns: `u.x` = normal display offset (`col_x(ci)` including preceding widths — used by scroll layer only for non-pinned), `u.px` = sum of widths of earlier pinned columns (position inside pinned overlay).
    - For non-pinned columns: `u.x` = `col_x(ci)` where `col_x` for non-pinned accumulates from `pinned_width() +` non-pinned widths before it in `view_.order`. (Check existing `col_x` semantics and tests — `tests/test_column_layouts` doesn't call Controller `col_x`; UI selftest `columns` checks `columns-first=` probe reading `view_.order[0]`.)
  - Rule for `view_.order` with pinned: whenever pin toggled on for `k`: `view_.pinned[k] = !view_.pinned[k]`; if now pinned set `view_.hidden[k] = false`; then rebuild `view_.order` moving all pinned indices to front in their current relative order and non-pinned after (stable partition of `view_.order` by `view_.pinned[idx]`!). Also in `apply_layout`/`ensure_view` if `view_.pinned` size mismatch resize `view_.pinned` false. Stable-partition helper `normalize_pinned_order()` keeps pinned columns at front of `view_.order` and preserves user relative ordering.
  - `colcfg-toggle(row)` rule: if `view_.pinned[col]` -> refuse to hide (return without changing `hidden`), optionally `set_status(tr("cols.pinned-hint"))` so user knows to unpin first.

- [ ] **Step 1: Extend `types.slint`, `backend.slint`, `app.cpp` pin logic.**
  - Update all constructors of `ColumnView`/`resolve_layout` compile sites (`grep ColumnView` in `src` and `tests` — `ensure_view` checks `view_.pinned.size()` too; `save_tab`/`restore_tab`/`TabState` check whether `view_`/`widths_`/`order` saved in TabState: read `save_tab`/`restore_tab` in `app.cpp` to ensure `view_` or `layouts_` persists pins across tabs — `apply_layout()` already called on restore from `layouts_` or saved `view_` in `TabState`? Verify by reading `save_tab`/`restore_tab` before editing so `view_.pinned` travels with tabs).
  - `store_view()` builds `ColumnLayout` via `layout_from_view(view_, column_names())` (already does — now includes pinned automatically once `layout_from_view` writes `pinned`) -> `layouts_.set(layout_key(), ...)` + `layouts_.save()`.
  - `refresh_columns()` after building `v` also calls `B().set_pinned_width((float)pinned_width());`. Ensure `clear_table_ui()` sets `pinned-width` 0.
- [ ] **Step 2: Slint grid frozen overlay (`ui/grid.slint`)**
  - In scrolling `Flickable` (header, filter row, and `for cell[ci] in row.cells` loop): add `visible: !col.hidden && !col.pinned` for header & filter rectangles, and for `GridCellView` `visible: !col.hidden && !col.pinned`. Non-pinned `x` from C++ already starts at `pinned_width()` inside scrolled content (`content-width: max(root.width, Backend.content-width + GridMetrics.gutter)` stays full total width — right edge aligns with scrollbar `total-width`).
  - Frozen overlay: find the parent container that wraps the `Flickable` (lines ~170-220 of `ui/grid.slint` — read full `DataGrid` component header and `hs` scrollbar position so overlay sits over header+filter+rows at correct `x` and `height`, excluding horizontal scrollbar height!). Add after `Flickable` block (as later sibling inside same parent Rectangle so drawn on top):
    - Overlay `Rectangle { x: GridMetrics.gutter; y: 0px; width: Backend.pinned-width; height: parent.height - (hs.visible ? hs.height : 0px); visible: Backend.pinned-width > 0px; clip: true; background: Theme.surface; ... }` — but header & filter rows inside overlay have `Theme.surface2` backgrounds; rows background per row state like main list. Inside overlay reproduce 3 compact sections using `Backend.columns` and `Backend.rows` with `x: col.px`:
      - header `height: GridMetrics.header-height` (same text/sort/pk + click -> `Backend.sort-clicked(ci, ...)` + resize handle + optional pin icon `\u{E718}` marker).
      - filter row `height: GridMetrics.filter-height` with `FilterBox` same bindings (`visible: col.filterable`).
      - rows `ListView` with `for row[ri] in Backend.rows: Rectangle` (`height: GridMetrics.row-height`, background matching main row logic) and inner `for col[ci] in Backend.columns: GridCellView { visible: col.pinned; x: col.px; width: col.width; ... cell: row.cells[ci]; clicked/double-clicked same callbacks }` (note `GridCellView` is private `component` in `grid.slint` — accessible inside same file!). Include vertical divider accent on right of overlay (`x: parent.width - 2px; width: 2px; background: Theme.accent`).
    - Keep `z` order: overlay declared after `Flickable` draws above scrolled cells. Horizontal scrollbar `hs` declared — check where `hs` is instantiated (line ~175 before Flickable? If `hs` drawn under overlay `hs.height` subtracted so overlay stops above scrollbar).
- [ ] **Step 3: `ColumnsDialog` pin button + `selftest_probe` additions**
  - `types.slint` `ColumnCfgUi` add `pinned: bool`. `rebuild_colcfg()` sets `u.pinned = view_.pinned[k]` (read `rebuild_colcfg` lines 1900 area and update). `colcfg-pin` toggles `view_.pinned[col]`, `ensure_view()`/`normalize_pinned_order()`, `refresh_columns()`, `store_view()`, `rebuild_colcfg()`.
  - Add small `IconBtn { glyph: c.pinned ? "\u{E718}" : "\u{E77A}"; tint: c.pinned ? Theme.accent : Theme.text-dim; clicked => { Backend.colcfg-pin(i); } }` in `ColumnsDialog` row (check `IconBtn` supports `tint` — grep `tint` in `widgets.slint` IconBtn; if not add `tint` property defaulting to `Theme.text` or use two states).
  - `selftest_probe`: add `columns-pinned=<n>` (count `view_.pinned[k]` true), `first-col-pinned` (`!view_.order.empty() && view_.pinned[view_.order[0]]`).
  - New selftest script `tests/ui/pin-columns.txt`: connect & open table (`core-flow` coords), open Columns dialog (`columns` script `tests/ui/columns.txt` has exact coordinate to click «Columnas» button — read `tests/ui/columns.txt` to copy coords), pin first row via pin button coordinate (compute from row layout: `ColumnsDialog` modal width 460 centered in 1360x800 window -> x left = (1360-460)/2 = 450 + padding; y of first row inside modal — safer compute from existing `columns.txt` which already clicks toggle/move buttons and has known coordinates! Read `columns.txt` first and mirror its coordinates adjusted for the new icon position), assert `columns-pinned=1`, `first-col-pinned`, `colcfg` close, `shot pinned-column`, `quit`. Add scenario to `run-selftests.ps1`.
- [ ] **Step 4: Build all, run unit tests + UI selftests -> all pass (including existing `columns` scenario!).**
- [ ] **Step 5: Commit** `feat: add pinned column overlay and pin toggle`

### Task 4: Distinct-value filter dialog, worker fetch and typed filter integration
**Files:**
- Create: `ui/` additions in `dialogs.slint` (`ValueFilterDialog`), `types.slint` (`ValueItemUi { label: string, selected: bool }`)
- Modify: `ui/backend.slint` (props/callbacks below), `ui/app.slint` (mount `if Backend.vf-open: ValueFilterDialog ...`), `ui/grid.slint` (`FilterBox` value-list button -> `Backend.vf-open-clicked(root.index)`), `src/app.cpp` (state, `value_filters_`, `ColFilter` flag, `evaluate_filters` merge, worker `load_vf_values`, apply/toggle/select-all/search debounce, tab save/restore/clear, probes), `src/i18n.cpp`
- Test: `tests/ui/value-filter.txt` UI selftest + unit tests from Task 2 + existing filter selftests.

**Interfaces:**
- Consumes: `make_value_filter`, `initial_value_checks`, `toggle_value_in_choices` (Task 2); `Connector::distinct_values(const TableMeta&, const DistinctRequest&, const CancelPtr&)` (existing).
- Produces `Backend`:
  - `in property <bool> vf-open: false;`
  - `in property <string> vf-title: "";`
  - `in-out property <string> vf-search: "";`
  - `in property <bool> vf-loading: false;`
  - `in property <int> vf-selected-count: 0;`
  - `in property <bool> vf-can-apply: false;`
  - `in property <bool> vf-truncated: false;`
  - `in property <int> vf-col: -1;`
  - `in property <[ValueItemUi]> vf-rows;` (via `vf_model_` `VectorModel<ValueItemUi>`)
  - Callbacks: `vf-open-clicked(int)`, `vf-search-changed(string)`, `vf-toggle(int)`, `vf-select-all(bool)`, `vf-apply()`, `vf-close()`.
  - `ColFilter` gets `int value_count = -1;` (>=0 when a value filter is active on that column). `Controller` gets `std::map<int, FilterGroup> value_filters_;` and `TabState` gets `std::map<int, FilterGroup> value_filters;` (update `save_tab`/`restore_tab`/`clear_tabs`/disconnect clear).
  - Probes: `vf-open`, `vf-closed`, `vf-selected=<n>`, `vf-rows=<n>`.

- [ ] **Step 1: Implement pure filter integration in `app.cpp` + unit tests for `FilterGroup` merge (optional helper)**
  - In `evaluate_filters()` (lines ~2100): for each `ci`: if `value_filters_.count(ci)` (active value filter): set `f.value_count = chosen_count_for(ci)` (`ColFilter` add `int value_count = -1` plus store count `int` — simplest store `value_count` in `ColFilter` updated on apply and reset on `f = ColFilter()`), add group into `g.groups` and count in `g` (`g.count()` counts `conds.size()` + sub `groups.count()` — if a `FilterGroup` for value filter has 1 cond or nested groups `g.count()` might add more than 1 to `filter-count` — `filter-count` UI label uses `g.count()`; make `FilterGroup` for value filter a SINGLE `Condition{Op::In, values}` when no NULL and ≤1000 -> `g.count()` adds 1 per `conds` of sub-group? `FilterGroup::count` recursively sums so nested OR chunk groups count >1 — acceptable (`filter-count` shows total conditions; tests `filter-count=` assert specific small numbers so only assert our own scenario with simple values). Also increment `applied_filter_count_`? Check `apply_filters` lines 2080-2100 to use same counting — read before editing so `pager` «filtered» label stays consistent).
  - For value-filtered column: skip text parsing (`f.active = true`, `f.text` set to summary label `trf("vf.summary", {n})` when applying; in `evaluate_filters` don't overwrite `f.text` with parser state if `f.value_count >= 0` — keep `filters_[ci].text` summary and `f.active = true`). Also `filter_edited(ci, text)`: if `value_count >= 0` ignore/reset? User shouldn't type into a value-filter box: in `FilterBox` add `in property <bool> locked` or pass `state` normal and disable `TextInput` when value filter active (`ti.enabled: !root.locked` — add `in property <bool> value-locked: false` to `FilterBox`? Simpler: `FilterBox` has `in property <bool> locked` and `TextInput { enabled: !root.locked }` + clickable funnel button opens dialog to edit).
  - Save/clear filters: `clear_filters()` also `value_filters_.clear()`; `open_table`/`restore_tab` load/save `value_filters` and refresh `ColFilter.value_count` from saved `filters_`.
- [ ] **Step 2: `FilterBox` trigger button in `ui/grid.slint`**
  - `FilterBox` width currently `parent.width - 6px`, `ti` width `parent.width - 40px`, `x: 34px`. Add `in property <bool> has-values: false;` (pass `Backend.columns[ci].cls` filterable & non-binary -> `col.filterable`), add right-side small `TouchArea` at `x: parent.width - 24px; width: 22px` with small funnel/arrow glyph Text (`"\u{E972}"` or `"\u{E70D}"` chevron — Segoe Fluent/MDL2 icon font `Theme` font? Check Icon glyph font in `widgets.slint` — reuse `Icon` component with `glyph: "\u{E972}"` size 10px) -> `clicked => { Backend.vf-open-clicked(root.index); }`. Reduce `ti` width to `parent.width - 62px` so button doesn't overlap text. Note existing `columns`/`core-flow` selftests click/type filter boxes at coordinates — `ti` shifted right edge narrower by 24px doesn't break typing at start of box (check `core-flow` filter clicks from `PROGRESS` — `core-flow` doesn't filter; no other script uses hardcoded filter text coordinates except `columns.txt` maybe — run and verify all UI selftests after).
  - Also when `Backend.vf` active on column -> highlight border via `FilterBox` existing `state` (already `state: col.filter-state` = 1 when `f.active`).
- [ ] **Step 3: Implement `ValueFilterDialog` in `ui/dialogs.slint` and mount in `ui/app.slint`**
  - Modal `dlg-width: 480px`, `title: Backend.vf-title`, `dismissed => { Backend.vf-close(); }`.
  - VerticalLayout: `TextField { value: Backend.vf-search; edited(t) => { Backend.vf-search = t; Backend.vf-search-changed(t); } }` (`placeholder` i18n), info row (`vf-selected-count` + loading spinner + `vf-truncated` hint `if Backend.vf-truncated: Text { text: Backend.t("vf.truncated"); ... }`), box `height: 260px` `ListView` of `Backend.vf-rows` rows: `Check { checked: item.selected; text: ""; toggled => { Backend.vf-toggle(i); } }` + `Text` label (`horizontal-stretch: 1`, full row clickable too via `TouchArea` -> `vf-toggle(i)`). Buttons row: `Btn` «Todos» (`vf-select-all(true)`), «Ninguno» (`vf-select-all(false)`), spacer, `Btn` «Cancelar» (`vf-close`), primary `Btn` «Aplicar» (`enabled: Backend.vf-can-apply`, `clicked => { Backend.vf-apply(); }`).
- [ ] **Step 4: Implement Controller distinct fetch & apply logic**
  - Members: `slint::Timer vf_timer_;` (wrap callback `slint_safe("timer.vf-search", ...)`), `int vf_col_ = -1;`, `std::vector<Value> vf_vals_;` (parallel to `vf_model_` rows — on search change `vf_vals_` holds visible rows values; `vf_chosen_` holds global chosen `Value`s; on render `selected` = value in `vf_chosen_` via `same_value`), `std::vector<Value> vf_chosen_;`, `std::shared_ptr<CancelToken> vf_cancel_;`, `uint64_t vf_gen_ = 0;`, `std::shared_ptr<slint::VectorModel<ValueItemUi>> vf_model_`.
  - Constructor binds `B().set_vf_rows(vf_model_)`.
  - `open_value_filter(int ci)`:
    - Validate `table_open_ && ci >= 0 && ci < (int)meta_.columns.size()` and `meta_.columns[ci].cls != TypeClass::Binary`; `B().set_vf_col(ci); vf_col_ = ci;`
    - `vf_chosen_` initial: if existing `value_filters_` for `ci` -> after fetch use `initial_value_checks(&grp, vf_vals_)` to compute initial chosen subset; simpler uniform: on first fetch (not subsequent search!) build `chosen` from `initial_value_checks(prev_or_null, fetched)` (or all `vals` when no prev — spec says default all selected when opening fresh). Store flag `bool vf_first_load = true` so first fetch initializes `vf_chosen_` and subsequent search fetches only refresh `vf_vals_`/`vf_model_` keeping `vf_chosen_`.
    - Cancel previous `vf_cancel_`, create new `CancelToken`, `Deadline dl(tok, store_.settings.query_timeout)` inside worker (just like `load_page`), spawn worker `c->distinct_values(meta, DistinctRequest{col_name, search, 200}, tok)` -> post guarded by `cg == conn_gen_`, `fg/vf gen == vf_gen_`, `table_open_` -> fill `vf_vals_` (`v` values as returned — note for SQL NULL row `distinct_values` returns `Value::null()`), labels via `v.kind == Null ? "NULL" : v.display()` (`cell_text(..., 120)` for cap), `vf_model_->set_vector`, `vf-loading` false, `vf-truncated` = `vals.size() >= 200`, `update_vf_counts()` (`vf-selected-count` = `vf_chosen_.size()`, `vf-can-apply` = `!vf_chosen_.empty() && vf_chosen_.size() <= 1000*...` — any non-zero count works since chunking handles >1000! Just `!vf_chosen_.empty()`).
    - Catch errors in worker -> post sets `vf-loading` false and `B().set_vf_title(...)` or status + error text property `vf-error` string (add `in property <string> vf-error: "";` shown in dialog if non-empty — clean UX on permission/timeout errors!). Also on `ErrKind::Timeout` pass message so user knows.
  - `vf-close`: `vf_open` false, `vf_timer_.stop()`, `if (vf_cancel_) vf_cancel_->cancel(); ++vf_gen_;`
  - `vf-apply`: if `vf_chosen_.empty()` return; build `fg = make_value_filter(meta_.columns[vf_col_].name, vf_chosen_?` — signature is `(column, vals, checked)` — adapt call: build parallel `vals = vf_chosen_`, `checked(vals.size(), true)` and pass -> `make_value_filter` returns `FilterGroup{}` when all `checked` true! If `all checked` special-case only applied relative to `vals` argument — passing all `checked=true` would always return empty filter! **Fix interface contract**: `make_value_filter` must NOT treat "all checked of input" as empty — its `vals` parameter IS the list of chosen values (make signature simpler: `FilterGroup make_value_filter(const std::string &column, const std::vector<Value> &chosen_vals)`! Update Task 2 plan/test accordingly — chosen list already computed from `vals+checked` by UI! Cleaner contract and zero ambiguity). Also helper `initial_value_checks(prev, vals)` used on first load to build `vf_chosen_` from `vals` where checks true.
    - Update `value_filters_[vf_col_] = fg` (or erase if `fg.empty()`), set `filters_[vf_col_].text = trf("vf.summary", { std::to_string(n) })`, `filters_[vf_col_].value_count = n`, `filters_[vf_col_].active = true`, `value_filters_` erase on clear, close dialog (`vf-close` without clearing chosen needed), run `apply_filters(true)` (check `apply_filters` calls `evaluate_filters()` which reads `value_filters_` — make sure `apply_filters` merges value_filters AFTER `evaluate_filters` — inspect `apply_filters` lines 2075-2105 in code and place merge so `pending_sig_` changes and `req_.filter` gets groups). `req_.offset = 0` happens in `apply_filters` — verify by reading `apply_filters`.
- [ ] **Step 5: Confirm `make_value_filter` call matches Task 2 signature**
  - `make_value_filter(const std::string &column, const std::vector<Value> &chosen_vals)` returns `FilterGroup{}` for empty `chosen_vals`; builds `In` chunks (≤1000 non-null values each) and optional `IsNull` group combined under one `Logic::Or` `FilterGroup` (`g.logic = Logic::Or`, each alternative in `g.groups` with `logic = And` and one `Condition`) so `group_sql` emits `( (col IN (...)) OR (col IS NULL) )`. Single alternative still works cleanly inside parenthesized OR group.
- [ ] **Step 6: Write UI selftest `tests/ui/value-filter.txt`**
  - Connect to SQLite sample (has 200 rows from `dbpro_seed` with `country` cycling 5 countries like `itest`? Check `tools/seed_sample.cpp` country values — earlier PROGRESS line 14 said `country` has `Chile` etc. Read `tools/seed_sample.cpp` first for exact column names/values!). Open table, click funnel button on `country` column (coordinate: filter row y ~ header/filter — compute from grid layout or use deterministic selftest callback? Better avoid fragile pixel coordinate: add selftest command or click coordinate verified via `shot` screenshot in test run; we can compute from `FilterBox` layout `x = column_x + width - 14` — read `columns.txt` for known filter box positions or use a probe command `open-vf=<col>`? Selftest script commands are fixed; we CAN extend `selftest_probe` with a side-effect? No, probe is `const` query. Extending `SelfTest::run_line` `fault` style — cleaner: `SelfTest` script `click` at computed coordinate — we will run selftest, inspect screenshot PNG with `read` (tool reads images!) to verify exact position if click misses! That's reliable and self-verifying).
  - Assert `vf-open`, `wait-for` probe `vf-rows>0` (add numeric probe `vf-rows>=<n>`), click «Aplicar» (or press Enter? Apply button coordinate from modal center — verify via screenshot) -> `vf-closed`, `filter-count>=1` (existing `filter-count=` exact probe or add `filter-count>=`), `shot value-filtered`, `quit`.
- [ ] **Step 7: Add `Invoke-UiScenario "value-filter" "value-filter.txt"` and `pin-columns` scenario to `run-selftests.ps1`; build all, run full unit tests + all UI selftests -> all pass.**
- [ ] **Step 8: Commit** `feat: add server-side distinct value filter dialog`

### Task 5: Final verification, docs and local commit (+ push only per user confirmation)
**Files:**
- Modify: `CHANGELOG.md` (new `## 0.3.0` section replacing/organizing entries — note `0.2.9` stays as already-released section), `RELEASE_NOTES.md` (add `# Db Pro 0.3.0` section at top — note embedded `kReleaseNotesText` reads `RELEASE_NOTES.md` at CMake configure time so re-run CMake configure before final build to embed new section!), `docs/PROGRESS.md`, `docs/DECISIONS.md` (D-013 ABI 4 / 0.3.0 reason + autocomplete paste design + pinned layout by name + value filter chunking/typed values).

- [ ] **Step 1: Re-run CMake configure (to regenerate `release_notes_data.h` from updated `RELEASE_NOTES.md`) and full build of all targets.**
- [ ] **Step 2: Run `dbpro_tests.exe` (all pass, exact count recorded) and full `tests/ui/run-selftests.ps1` (all scenarios pass).**
- [ ] **Step 3: Run DuckDB `dbpro_itest` 91/91 on temp `.duckdb` file with final drivers and `ITEST_DB=test ITEST_SCHEMA=main`.**
- [ ] **Step 4: Request code review subagent on `git diff` since `a485e78` (or since `397b162` covering 0.2.9 + new lots); fix any Critical/Important findings and re-run verification.**
- [ ] **Step 5: Commit remaining changes locally. Do NOT create git tag or GitHub release without user confirmation (publishing 0.3.0 release would auto-update all 0.2.9 users — ask first).**
