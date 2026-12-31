# SQL Autocomplete Implementation Plan (Lote B)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add context-aware SQL autocompletion (keywords, functions, tables and columns from loaded connection metadata) with Ctrl+Space / toolbar button, filter box, keyboard navigation and native cursor insertion via `TextInput.paste()`.

**Architecture:** Pure ranking/formatting engine in `src/core/sqlcomplete.cpp` (unit-tested without Slint). Live catalog assembled from already-loaded `root_` tree and open tab metadata (never blocks UI). Insertion uses clipboard + native Slint `sql-input.paste()` followed by `post()` clipboard restoration.

**Tech Stack:** C++20, Slint 1.19.0.

**Spec:** `docs/superpowers/specs/2026-12-31-reliability-ux-sql-grid-design.md` (Lote B). Depends on Lote A merged in tree (`slint_safe` everywhere, version 0.3.0).

## Global Constraints
- Never use SQL text from queries or user tables for `crashes.log`; only metadata names already shown in tree/tabs are suggested in memory (never logged).
- Every new `b.on_*` and timer lambda wrapped in `slint_safe("tag", ...)`.
- Must work with `text <=> Backend.sql-text` two-way binding (`sql-input.text` changes via `paste()` propagate to `Backend.sql-text` — verified via selftest `sql-text-has=`/`ac-text-is=`).
- Build + test command: full CMake build, `dbpro_tests.exe`, `run-selftests.ps1` (all pass).

## Review Focus
- Prefix containing spaces/SQL punctuation (`SELECT * FROM public.us`) must filter on last identifier token (`us`), not fail matching everything.
- Identifiers with spaces/accents or reserved words (`select`, `order`) must insert quoted per dialect; ordinary identifiers (`customers`, `id`) insert bare without quotes.
- MongoDB profiles must NOT get SQL `COUNT(`/keywords functions (`sql_keywords=false`) — only field/table names.
- Clipboard must be restored after insertion (user's previous clipboard text not clobbered permanently) and popup focus must return to SQL editor on close/apply.
- Escape closes popup and must NOT propagate into `sql-input` clearing/changing text.

---

### Task 1: Pure completion engine `sqlcomplete`
**Files:**
- Create: `src/core/sqlcomplete.h`, `src/core/sqlcomplete.cpp`, `tests/test_sqlcomplete.cpp`
- Modify: `CMakeLists.txt` (`sqlcomplete.cpp` in `dbpro_core`, `test_sqlcomplete.cpp` in `dbpro_tests`)

**Interfaces:**
- Produces:
  ```cpp
  struct SqlCompletion { std::string label; std::string insert_text; std::string kind; }; // kind: "table","column","keyword","function"
  std::vector<SqlCompletion> sql_completions(const std::vector<std::string> &tables, const std::vector<std::string> &columns,
                                             const std::string &prefix, Dialect dialect, bool sql_keywords = true, size_t limit = 50);
  std::string completion_token(const std::string &prefix); // last [A-Za-z0-9_$] run (or empty)
  ```

- [ ] **Step 1: Write failing tests**
  - `completion_token("SELECT * FROM public.us") == "us"`; `completion_token("SELECT  ")` == `""`; UTF-8 column names in prefix handled without crash (ASCII identifier token rules documented: splits on non-`[A-Za-z0-9_$]` bytes; multi-byte UTF-8 bytes >=0x80 also kept in token so accented prefixes filter — specify: token chars = alnum, `_`, `$`, or byte >= 0x80).
  - `sql_completions({"orders","customer orders"},{"id","select","país"}, "ord", Dialect::Postgres)` first match has `label == "orders"`, `insert_text == "orders"`, and `"customer orders"` present with `insert_text == "\"customer orders\""`.
  - Keyword vs identifier quoting: column `"select"` -> `insert_text` quoted per dialect (`"\"select\""` for Postgres/Sqlite/DuckDb, `` "`select`" `` for MySql, `"[select]"` for MsSql — verify exact `quote_ident` output by checking `sqlgen.cpp` `quote_ident` implementation first and asserting against `quote_ident(Dialect::Postgres, "select")` in test so test is exact, not guessed); keyword `"SELECT"` -> `insert_text == "SELECT"`, `kind == "keyword"`.
  - Functions: `sql_completions({}, {}, "cou", Dialect::Sqlite)` contains `label == "COUNT"`, `insert_text == "COUNT("`, `kind == "function"`.
  - `sql_keywords=false`: `sql_completions({}, {}, "", Dialect::Sqlite, false)` returns empty (or only when tables/columns non-empty -> returns table items only, zero `"keyword"`/`"function"` kinds). Test with `tables={"t"}`: every item `kind == "table" || kind == "column"`.
  - Limit respected (`limit=5` -> size <= 5); prefix match ranks before substring match (e.g. column `"sub_id"` vs `"id"`, prefix `"id"` puts `"id"` before `"sub_id"`).
- [ ] **Step 2: Run `dbpro_tests` (or target build) -> RED (missing `sqlcomplete.h`).**
- [ ] **Step 3: Implement `sqlcomplete.h/.cpp`**
  - Static sorted/constexpr arrays of ~90 common SQL keywords (SELECT, FROM, WHERE, GROUP, BY, ORDER, HAVING, LIMIT, OFFSET, INSERT, INTO, VALUES, UPDATE, SET, DELETE, CREATE, TABLE, ALTER, DROP, JOIN, INNER, LEFT, RIGHT, FULL, OUTER, CROSS, ON, AS, AND, OR, NOT, NULL, IS, IN, EXISTS, BETWEEN, LIKE, ILIKE, DISTINCT, CASE, WHEN, THEN, ELSE, END, UNION, ALL, ASC, DESC, PRIMARY, KEY, FOREIGN, REFERENCES, INDEX, VIEW, BEGIN, COMMIT, ROLLBACK, WITH, OVER, PARTITION, TRUE, FALSE, CAST, DEFAULT, etc.) and ~35 functions (`COUNT`, `SUM`, `AVG`, `MIN`, `MAX`, `COALESCE`, `NULLIF`, `CAST`, `CONVERT`, `SUBSTRING`, `LENGTH`, `UPPER`, `LOWER`, `TRIM`, `CONCAT`, `NOW`, `CURRENT_TIMESTAMP`, `CURRENT_DATE`, `DATE_TRUNC`, `EXTRACT`, `ROUND`, `ABS`, `FLOOR`, `CEIL`, `GREATEST`, `LEAST` — functions insert with `(`).
  - `completion_token`: scan from end of `prefix` backwards while char is ASCII alnum or `_` or `$` or unsigned char >= 0x80; return substring. Trim it.
  - Token-based matching: filter candidates by `tok` (lowercase prefix vs lowercase label); score 0 if label lowercase starts with tok lowercase, score 1 if tok non-empty and substring found; if tok empty include all tables+columns first then keywords/functions. Stable sort `(score, label lowercase alphabetical, table/col priority before keyword on tie? Keep `(score, kind_priority, label_lower)` with kind_priority table=0, column=1, keyword=2, function=3)`. Dedupe by lowercase label keeping first.
  - Bare identifier rule: regex check `[A-Za-z_][A-Za-z0-9_]*` and `lowercase(label)` not in keyword set -> bare `label`, else `quote_ident(dialect, label)` (functions/keywords use literal insert_text).
- [ ] **Step 4: Build `dbpro_tests`, run -> GREEN, run full unit suite -> all pass.**
- [ ] **Step 5: Commit** `feat: add pure SQL completion engine`

### Task 2: Wire autocomplete state, live catalog and insertion in `Controller`
**Files:**
- Modify: `ui/types.slint` (`CompletionUi`), `ui/backend.slint`, `src/app.cpp` (`include "core/sqlcomplete.h"`, state fields, `open_ac`, `apply_ac_choice`, `ac_pick`, catalog builder, `selftest_probe` conditions, `wire()` callbacks)
- Test: unit tests pass; selftest script added in Task 3 (task 2 must build cleanly and pass existing tests).

**Interfaces:**
- Consumes: `sql_completions` (Task 1); `tr`/`i18n`.
- Produces:
  - `CompletionUi` Slint struct: `{ label: string, detail: string, kind: string }`.
  - `Backend` properties: `in property <bool> ac-open: false;`, `in-out property <string> ac-filter: "";`, `in property <[CompletionUi]> ac-rows;` (C++ sets via `std::shared_ptr<slint::VectorModel<CompletionUi>> ac_model_` -> `B().set_ac_rows(ac_model_)` — check how other models bound in constructor `B().set_rows(rows_model_)` pattern: grep `set_rows(` in `app.cpp` constructor and follow exact pattern), `in property <int> ac-sel: 0;`, `in property <int> ac-paste-seq: 0;`, `out property <string> ac-label-0: "";` (for deterministic selftest assertion of first label — simpler probe via C++ member vector `ac_items_` in `selftest_probe`: `ac-first-label=orders` checks `ac_items_[0].label`).
  - Callbacks: `ac-open-selected()`, `ac-open-plain()`, `ac-filter-changed(string)`, `ac-move(int)`, `ac-pick(int)` (picks row index; also `ac-apply()` picks `ac_sel_` — provide `ac-pick(int)` used both by row click and keyboard via `Backend.ac-pick(Backend.ac-sel)`), `ac-close()`.
  - `selftest_probe` conditions: `ac-open` (`B().get_ac_open()`), `ac-closed` (`!B().get_ac_open()`), `ac-sel=<n>`, `ac-count=<n>`, `ac-first-label=<s>`, `ac-text-is=<s>` (exact `U(B().get_sql_text()) == s`), `ac-text-has=<s>` (existing `sql-text-has=` already works — reuse `sql-text-has=`).

- [ ] **Step 1: Define `CompletionUi` in `types.slint` and properties/callbacks in `backend.slint`.**
- [ ] **Step 2: Implement Controller state & logic (in `src/app.cpp`, wrapped with `slint_safe` when registering callbacks)**
  - Members:
    - `std::shared_ptr<slint::VectorModel<CompletionUi>> ac_model_ = std::make_shared<slint::VectorModel<CompletionUi>>();`
    - `std::vector<SqlCompletion> ac_items_;`
    - `int ac_sel_ = 0;`
    - In Controller constructor near other model bindings: find where `B().set_columns(columns_model_)` etc. are set (lines ~228-245) and add `B().set_ac_rows(ac_model_);`.
  - `collect_completion_names(std::vector<std::string> &tables, std::vector<std::string> &columns)` — recursive lambda over `root_` children: if `k.kind >= 3` push `!k.name.empty() ? k.name : k.label`; recurse `k.kids`; plus `meta_.table.name` when `table_open_`, `meta_.columns` names, and `tabs_[i].meta.table.name`/`columns`. Dedup done in engine too.
  - `void open_ac(const std::string &prefix)`: guard `if (!connected_ && root_.kids.empty() && meta_.columns.empty())` — still allow pure keyword completion even disconnected (`sql_completions` works with empty tables/cols; allow always so users can autocomplete keywords in SQL editor before connecting!). Sets `B().set_ac_filter(S(prefix))`, `B().set_ac_open(true)`, calls `refresh_ac()` (computes `sql_completions(tables, columns, U(B().get_ac_filter()), current_dialect(), profile_.engine != "mongodb")`, fills `ac_items_`, `ac_model_->set_vector`, clamps `ac_sel_ = 0`, `B().set_ac_sel(0)`).
  - `ac-filter-changed` -> `refresh_ac()` (keeps `ac_sel_ = 0`).
  - `ac-move(delta)` -> if `!ac_items_.empty()`: `ac_sel_ = (ac_sel_ + delta) % n` with negative wrap fixed (`(x % n + n) % n`), `B().set_ac_sel(ac_sel_)`.
  - `ac-close` -> `B().set_ac_open(false);` and `post([] { ... })`? Focus restoration to SQL input happens via a `Backend` `ac-focus-editor` counter or inside `ac-paste-seq` — for plain close just set `ac-open` false (Slint focus stays inside window; acceptable, and Escape returns reject? In panel Escape handler `return accept` stops propagation).
  - `ac-pick(int row)` -> validate `row` in range of `ac_items_` (or use `ac_sel_` when called with `-1` from keyboard — spec: keyboard calls `Backend.ac-pick(-1)` to pick `ac_sel_`; implement `int r = row < 0 ? ac_sel_ : row;` so row click passes `i` and Enter passes `-1`). Get `insert_text = ac_items_[r].insert_text`.
    - Save clipboard `std::optional<std::string> prev_clip = platform::clipboard_get();`
    - `platform::clipboard_set(insert_text);`
    - `B().set_ac_open(false);`
    - `B().set_ac_paste_seq(B().get_ac_paste_seq() + 1);` (synchronous `changed` handler in `sql-input` runs `sql-input.paste()` + `focus()`)
    - Restore clipboard after paste via `post([prev_clip] { ... })`: capture `prev_clip` in lambda: `post([this, prev_clip] { if (prev_clip) platform::clipboard_set(*prev_clip); else { /* clear via clipboard_set("")? Keep prev if null: don't touch */ } });` — if no previous text, leave empty or set `""` (`platform::clipboard_set("")` sets empty string — clean and safe). Use `platform::clipboard_set(prev_clip.value_or(""))` in `post`.
  - `ac-open-selected` callback:
    - `std::string sel;` if `saved_clipboard_` (set by `selection-begin`) restore it immediately and clear `saved_clipboard_` (same pattern as `on_run_sql_selected` lines 594-598); read prefix from clipboard BEFORE restoring (`std::optional<std::string> got = platform::clipboard_get(); if (got) sel = *got;`). Then `open_ac(sel)` — note `open_ac` -> `sql_completions` applies `completion_token` itself so `sel` can be raw selected text.
- [ ] **Step 3: Build `DbPro` target -> links cleanly; run unit tests -> pass.**
- [ ] **Step 4: Commit** `feat: wire SQL autocomplete state and metadata catalog`

### Task 3: Slint UI panel, Ctrl+Space, `paste()` insertion and visual selftest
**Files:**
- Modify: `ui/app.slint` (`SqlView` toolbar button, `sql-input` keys + paste handler, floating panel), `src/i18n.cpp` (`sql.complete`, `ac.title`, `ac.empty`, `ac.hint` in en/es)
- Test: `tests/ui/sql-autocomplete.txt`, `tests/ui/run-selftests.ps1`

**Interfaces:**
- Consumes: `Backend.ac-*` properties/callbacks from Task 2.

- [ ] **Step 1: Implement Slint changes in `SqlView`**
  - In `SqlView` root Rectangle add `property <bool> ac-ready: false; property <int> ac-seq: Backend.ac-paste-seq; changed ac-seq => { if (self.ac-ready) { sql-input.paste(); sql-input.focus(); } } init => { self.ac-ready = true; }` (declare near `background`).
  - `function open-complete()` in `SqlView` (next to `run()`): as spec (`has-selection` -> `selection-begin`, `copy`, `ac-open-selected`; else `ac-open-plain`).
  - Toolbar `Btn` right after Hist button (`line 402`): `Btn { text: Backend.t("sql.complete"); icon: "\u{E8DD}"; kind: "ghost"; compact: true; clicked => { root.open-complete(); } }`.
  - `sql-input.key-pressed`: prepend before Return check:
    `if (e.modifiers.control && e.text == " ") { root.open-complete(); return accept; }`
    `if (e.text == Key.Escape && Backend.ac-open) { Backend.ac-close(); return accept; }`
  - Floating panel as direct child of `SqlView` AFTER `VerticalLayout` (so drawn on top):
    ```slint
    if Backend.ac-open: Rectangle {
        x: 24px; y: 48px; width: min(440px, root.width - 48px); height: min(330px, root.height - 60px);
        Card {
            VerticalLayout {
                padding: 10px; spacing: 6px;
                Text { text: Backend.t("ac.title") + "  (" + Backend.t("ac.hint") + ")"; font-size: 11px; color: Theme.text-dim; }
                ac-filter := TextInput {
                    text <=> Backend.ac-filter;
                    font-size: 13px; color: Theme.text;
                    single-line: true;
                    selection-background-color: Theme.accent;
                    height: 28px;
                    edited => { Backend.ac-filter-changed(self.text); }
                    key-pressed(e) => {
                        if (e.text == Key.DownArrow) { Backend.ac-move(1); return accept; }
                        if (e.text == Key.UpArrow) { Backend.ac-move(-1); return accept; }
                        if (e.text == Key.Return || e.text == Key.Tab) { Backend.ac-pick(-1); return accept; }
                        if (e.text == Key.Escape) { Backend.ac-close(); return accept; }
                        return reject;
                    }
                    init => { self.focus(); self.select-all(); }
                }
                Rectangle { height: 1px; background: Theme.border; }
                if Backend.ac-rows.length == 0: Text { text: Backend.t("ac.empty"); font-size: 12px; color: Theme.text-faint; }
                ListView {
                    vertical-stretch: 1;
                    for item[i] in Backend.ac-rows: Rectangle {
                        height: 28px;
                        background: i == Backend.ac-sel ? Theme.accent.with-alpha(0.18) : transparent;
                        HorizontalLayout {
                            padding-left: 8px; padding-right: 8px;
                            Text { text: item.label; color: Theme.text; font-size: 12px; font-family: Theme.mono; horizontal-stretch: 1; overflow: elide; vertical-alignment: center; }
                            Text { text: item.detail; color: Theme.text-dim; font-size: 10px; vertical-alignment: center; }
                        }
                        TouchArea { mouse-cursor: MouseCursor.pointer; clicked => { Backend.ac-pick(i); } }
                    }
                }
            }
        }
    }
    ```
    Note `Card` in `widgets.slint` has `clip: true` and default background; TextInput inside plain Rectangle has no box background — wrap filter input in a `TextField`-like `Rectangle` with border so it's visible (`Rectangle { height: 30px; background: Theme.surface2; border-radius: 4px; border-width: 1px; border-color: Theme.border; ac-filter := TextInput { x: 8px; width: parent.width - 16px; ... } }` — check height alignment). Keep simple and visually clean matching theme.
  - `i18n.cpp`: `sql.complete` («Autocomplete» / «Autocompletar»), `ac.title` («SQL Autocomplete» / «Autocompletado SQL»), `ac.hint` («↑↓ select · Enter insert · Esc close» / «↑↓ elegir · Intro insertar · Esc cerrar»), `ac.empty` («No matches» / «Sin coincidencias»).
- [ ] **Step 2: Write selftest script `tests/ui/sql-autocomplete.txt`**
  Flow: size, click SQL view (`click 205 24`? Check existing `sql-history.txt` to copy exact coordinates for switching to SQL view & focusing `sql-input`!). Let's read `tests/ui/sql-history.txt` before writing script in implementation — reuse its known-good SQL navigation coordinates. Script plan:
  - Open SQL view, click editor to focus, `type SELECT `, click Autocomplete toolbar button (get coordinate from toolbar layout — deterministic if placed after `hist.title` with fixed x; or add selftest-only deterministic path: open via clicking toolbar button then `shot ac-open`, `assert ac-open`, `key down`, `assert ac-sel=1` — note `SelfTest` `key down` dispatches to focused widget which is `ac-filter` after `init` focus -> moves selection! `key enter` -> inserts highlighted item via `paste()`, closes panel, returns focus to `sql-input`).
  - Assert `ac-closed`, `sql-text-has=` (chosen item prefix or label; to be deterministic filter first: after opening panel with no selection prefix is empty so first item is a table/column from SQLite `customers`/`orders` (tree loaded after connect!). Connect to SQLite first (`click 100 146`, `wait-for connected 8000`) and expand/open a table so `meta_.columns` non-empty (`click 100 174`, `wait-for table-open 5000`), THEN go to SQL view (`sql-history.txt` coordinate) -> columns of active table (`id`, `name` etc. from `dbpro_seed` customers table — check `tools/seed_sample.cpp` for exact seeded table/column names!) are in `ac_items_` -> assert `ac-rows` via `ac-count` > 0 or `ac-first-label=` known value, filter by typing unique column name (`type` appends into selected-all filter text -> replaces selection!), `key enter`, assert `sql-text-has=<that column name>` AND `sql-text-has=SELECT` (original `SELECT ` preserved!).
- [ ] **Step 3: Add `Invoke-UiScenario "sql-autocomplete" "sql-autocomplete.txt"` in `tests/ui/run-selftests.ps1`. Build all, run unit tests and full selftests -> all pass.**
- [ ] **Step 4: Commit** `feat: add SQL autocomplete UI with metadata catalog and selftest`
