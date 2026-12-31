# Reliability and Error UX Implementation Plan (Lote A)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task (native execution chosen because later lots share `app.cpp` and `backend.slint`). Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add per-profile connection timeouts, one-click update of stale downloaded drivers, a privacy-safe diagnostic report clipboard button, `ErrKind` actionable error dialogs, and embedded release notes in About.

**Architecture:** Pure, unit-testable helpers for advice mapping, report formatting and timeout JSON serialization in `dbpro_core`; drivers receive `connect_timeout` through `DbproConnectParams` (ABI bumped 3→4, app 0.2.9→0.3.0). All network/IO runs in `spawn` workers; all Slint callbacks/timers use `slint_safe` and `post` (which already guards `loop_on_` and `post_mtx_`).

**Tech Stack:** C++20, Slint 1.19.0, nlohmann-json, vcpkg `x64-windows-static-md` (all client libs installed locally), prebuilt Slint 1.19.0 SDK.

**Spec:** `docs/superpowers/specs/2026-12-31-reliability-ux-sql-grid-design.md` (Lote A + Global Constraints).

## Global Constraints
- UI thread never blocks; never close connectors on UI thread (`close_async`); wrap every `b.on_*`, `Timer` and `post` lambda with `slint_safe`.
- Never write SQL, hostnames, credentials or `e.what()` to `crashes.log` or diagnostic report log excerpts.
- SQL only via `sqlgen.cpp` typed `Condition`/`FilterGroup` with bound parameters and metadata-validated columns.
- Version target **0.3.0** and `DBPRO_DRIVER_ABI` **4**; do NOT create tags or GitHub Releases 0.3.0.
- Local build/test command: run `$env:TEMP\dbpro-verify-loteA.bat` pattern (vcvars64 + VS CMake/Ninja on PATH; configure `-DDBPRO_BUILD_EXTRA_DRIVERS=ON -DCMAKE_PREFIX_PATH="C:/Users/GonzaloCN/AppData/Local/Temp/opencode/slint-1.19.0"` once; then `cmake --build build`, `build\dbpro_tests.exe`, `powershell -NoProfile -ExecutionPolicy Bypass -File tests\ui\run-selftests.ps1`). Default `run-selftests.ps1` expects all 5 drivers — they will be built.

## Review Focus
- Profile JSON from 0.2.8 without `connect_timeout` key (or with invalid `0`/`-5`/`9999` value): must load with default `10` or clamped to `1..120`, never throw.
- Batch driver update when zero drivers are outdated or all DLLs are missing (must not download everything unnecessarily; report "0 drivers to update" cleanly).
- Diagnostic report must never include manually written non-event lines in `crashes.log` containing `password` or SQL.
- `ErrKind::Conflict` during Save must NOT auto-discard pending edits; its reload action must pass through `guard` confirmation.
- `connect()` failure still sets `last_connection_failed_ = true` and `dlg_confirm_open = true` so existing `connection-error.txt` UI selftest keeps passing.

---

### Task 1: Version 0.3.0, ABI 4, Profile `connect_timeout` and `DbproConnectParams`
**Files:**
- Modify: `CMakeLists.txt:2`, `vcpkg.json:3`, `src/drivers/driver_api.h:9,27`, `src/store.h:28`, `src/store.cpp` (`to_json`, `from_json`), `src/drivers/driver_manager.cpp` (`connect`, ~line 341)
- Test: `tests/test_export_store.cpp` or new `tests/test_reliability.cpp` (register new file in `CMakeLists.txt` `dbpro_tests`)

**Interfaces:**
- Produces: `Profile::connect_timeout` (`int`, default `10`); `DbproConnectParams::connect_timeout` (`int`); `DBPRO_DRIVER_ABI == 4`; `APP_VERSION == "0.3.0"`.

- [ ] **Step 1: Write failing tests in `tests/test_reliability.cpp`**
  - Test `profile_connect_timeout_defaults_and_clamps_in_json`: save a `Profile` with default `connect_timeout` via `Store` in temp dir, reload -> `10`. Write `connections.json` JSON by hand with profile missing `connect_timeout` -> `Store::load()` -> `10`; with `connect_timeout: 0` -> `10` (or clamp 1: pin exact rule `from_json` uses `std::clamp(j.value("connect_timeout", 10), 1, 120)` so `0` becomes `1`; test pins exact `1` for `0` and `120` for `999`). Round-trip `p.connect_timeout = 25` -> saved & reloaded == `25`.
- [ ] **Step 2: Run `dbpro_tests` to see compile/RED failure** (`connect_timeout` missing on `Profile`).
- [ ] **Step 3: Implement version 0.3.0, ABI 4, `Profile::connect_timeout` + JSON + `DbproConnectParams.connect_timeout` in `driver_manager.cpp`**
  - `from_json`: `p.connect_timeout = std::clamp(j.value("connect_timeout", 10), 1, 120);`
  - `to_json`: include `{ "connect_timeout", p.connect_timeout }` (check export `export_profiles_json`/`import_profiles_json` too — they use `to_json`/`from_json`? Verify; if export has separate builder include it).
  - `driver_manager.cpp` `connect`: `cp.connect_timeout = p.connect_timeout > 0 ? p.connect_timeout : 10;` (and check struct init field order warnings).
- [ ] **Step 4: Build `dbpro_core` + `dbpro_tests` and run -> 129/129 pass.** Note: driver targets fail until drivers updated in Task 2 — run `cmake --build build --target dbpro_tests` after also bumping drivers or do Task 2 immediately before full build.
- [ ] **Step 5: Commit** `feat: add per-profile connect_timeout and bump driver ABI to 4`

### Task 2: Apply `connect_timeout` in 4 client connectors and connection dialog UI
**Files:**
- Modify: `src/connectors/mysql_conn.h` & `.cpp` (`MySqlParams`, `open_raw`, `kill_with` timeout helper), `postgres_conn.h`/`.cpp` (`PgParams`, `open_raw`), `mssql_conn.h`/`.cpp` (`MsSqlParams`, `connect_raw` login timeout), `mongodb_conn.h`/`.cpp` (`MongoParams`, `build_uri`), `src/drivers/{mysql,postgres,mssql,mongodb}_driver.cpp` (copy `p->connect_timeout`), `ui/backend.slint`, `ui/dialogs.slint` (`ConnectionDialog`), `src/app.cpp` (`read_profile`, `open_connection_editor`), `src/i18n.cpp` (en/es keys)
- Test: `tests/test_reliability.cpp` (pure builder for Mongo URI options? `build_uri` is private in DLL — factor pure helper `std::string mongo_timeout_opts(int seconds)` in `src/core/core.h` or new `src/core/timeouts.h` returning `"connectTimeoutMS=8000&serverSelectionTimeoutMS=8000"` and unit-test it) + UI selftest `tests/ui/connection-timeout.txt`

**Interfaces:**
- Consumes: `Profile::connect_timeout` (Task 1).
- Produces: `inline std::string mongo_connect_timeout_opts(int seconds)` in `src/core/core.h` returning `"connectTimeoutMS=" + ms + "&serverSelectionTimeoutMS=" + ms` for `std::clamp(seconds, 1, 120) * 1000`. All 4 `*Params` structs expose `int connect_timeout = 10;`. Backend `cd-connect-timeout` string property.

- [ ] **Step 1: Write failing unit test for `mongo_connect_timeout_opts`** (`10` -> `"connectTimeoutMS=10000&serverSelectionTimeoutMS=10000"`, clamps `0`->`1000`, `500`->`120000`). Run RED.
- [ ] **Step 2: Implement `mongo_connect_timeout_opts` and wire the 4 connectors**
  - MySQL `MySqlParams`: `int connect_timeout = 10;`. `open_raw`: `unsigned timeout = (unsigned)std::clamp(p.connect_timeout, 1, 120);` `MYSQL_OPT_CONNECT_TIMEOUT` + `MYSQL_OPT_READ_TIMEOUT`/`WRITE_TIMEOUT` = 600 on main; for cancel `kill_with` call `open_raw` with a second param `bool for_cancel = false` where `for_cancel` sets timeout = `min(timeout, 5)` and read/write timeout = 5. `killer()` calls `kill_with(p_, tid_)` -> `open_raw(p, true)`.
  - PG `open_raw`: `"connect_timeout"` value `std::to_string(std::clamp(p_.connect_timeout, 1, 120))` instead of `"10"`, append keyword `"tcp_user_timeout"` value `"60000"` to `keys`/`vals` vectors.
  - MSSQL `connect_raw`: `SQLSetConnectAttr(dbc_, SQL_ATTR_LOGIN_TIMEOUT, (SQLPOINTER)std::max(1, std::min(120, p_.connect_timeout)), 0);`
  - Mongo `build_uri`: replace `"&serverSelectionTimeoutMS=8000&connectTimeoutMS=8000"` with `"&" + mongo_connect_timeout_opts(p_.connect_timeout)` (check resulting `?appName=Db%20Pro&...` order — keep `appName` first: `"?appName=Db%20Pro&" + mongo_connect_timeout_opts(...)`).
  - 4 driver cpp files: `m.connect_timeout = p->connect_timeout > 0 ? p->connect_timeout : 10;` inside existing try block before `connect_*`.
- [ ] **Step 3: UI field + i18n + validation**
  - `backend.slint`: `in-out property <string> cd-connect-timeout: "10";`
  - `dialogs.slint` `ConnectionDialog`: next to timeout/host section (place just before env/read-only row) add `if !Backend.cd-file-based: VerticalLayout { FieldLabel { text: Backend.t("conn.connect-timeout"); } TextField { value: Backend.cd-connect-timeout; edited(t) => { Backend.cd-connect-timeout = t; } } }` — check dialog height/Modal fits (reduce vertical spacing or wrap host/port row so modal stays within 600px window height; inspect lines 119-215 of `dialogs.slint` first and place alongside existing compact grid if available).
  - `i18n.cpp` (keep alphabetical/near other `conn.` keys, both `"en"` and `"es"`): `"conn.connect-timeout"` = `"Connect timeout (s)"` / `"Timeout de conexión (s)"`; `"conn.bad-timeout"` = `"Connect timeout must be 1 to 120 seconds"` / `"El tiempo límite de conexión debe estar entre 1 y 120 segundos"`.
  - `app.cpp` `open_connection_editor`: both branches set `B().set_cd_connect_timeout(S(std::to_string(std::clamp(p.connect_timeout, 1, 120))))` or `"10"`. `read_profile` (non-file branch): parse `cd-connect-timeout` with `strtol` like port -> if `*end || n < 1 || n > 120` return `tr("conn.bad-timeout")`; else `p.connect_timeout = (int)n;`. (For file-based profiles leave default 10.)
- [ ] **Step 4: Rebuild all targets (`cmake --build build`), run `dbpro_tests.exe` (all pass), DuckDB `itest` (91/91) and full `run-selftests.ps1` (all 9 scenarios + stability pass).**
- [ ] **Step 5: Commit** `feat: wire profile connect timeout through client connectors and dialog`

### Task 3: Batch update of stale downloaded drivers
**Files:**
- Modify: `src/drivers/driver_manager.h/.cpp` (`outdated_user_driver_ids()`), `ui/backend.slint`, `ui/dialogs.slint` (`SettingsDialog` drivers section), `src/app.cpp` (`settings-update-drivers` handler + refresh of `drivers-outdated`), `src/i18n.cpp`
- Test: `tests/test_reliability.cpp` (creates fake/stale DLL files or copies freshly built real DLL into user dir and uses temp `DBPRO_DATA_DIR`/`DBPRO_DRIVERS_DIR` to test `outdated_user_driver_ids()`; read how `test_drivers.cpp` sets env and restores it — write clean RAII env guard so other tests aren't polluted!). UI selftest coverage via probe `drivers-outdated=0`.

**Interfaces:**
- Produces: `std::vector<std::string> dbp::drivers::outdated_user_driver_ids();` — returns subset of `{"mysql","postgres","mssql","mongodb","duckdb"}` whose DLL file exists regularly in `user_dir()` AND `status_for_engine(id).state == State::Incompatible`. Backend props `drivers-outdated` (int), `drivers-update-busy` (bool); callback `settings-update-drivers()`.

- [ ] **Step 1: Write failing unit tests for `outdated_user_driver_ids()`**
  - Use real built `dbpro_driver_mysql.dll` from `DBPRO_TEST_DRIVERS_DIR`: copy to user dir with matching `installed.json` hash -> `outdated_user_driver_ids()` does NOT include `"mysql"`. Then write a corrupt/different bytes file at user dir path and update `installed.json` to a stale matching hash (or version mismatch simulation: fake DLL file with hash recorded -> `load_dll` rejects non-DLL with `Incompatible` -> included!). Ensure `DBPRO_DRIVERS_DIR` points to empty temp dir and `DBPRO_DATA_DIR` to temp dir, and restore previous env vars + call `drivers::unload_all_for_tests()` only when no connector from a DLL is alive (test_drivers also calls `unload_all_for_tests` — restore env before returning and re-call `status_for_engine` so global loaded map clean). Also test empty user dir -> empty vector.
- [ ] **Step 2: Run RED, implement `outdated_user_driver_ids()`** (iterate fixed 5 ids; check `fs::is_regular_file(user_dir() / (d_id + ".dll"))` and `status_for_engine(id).state == State::Incompatible`; note `resolve()` for user DLL checks `installed.json` SHA-256 then `load_dll` version/ABI — wrong checksum OR version mismatch both give `State::Incompatible` which re-download from official release fixes cleanly).
- [ ] **Step 3: UI button in `SettingsDialog` + `app.cpp` handler**
  - Inspect `SettingsDialog` around `open-drivers-dir` button (`dialogs.slint` ~630-690). Add row: `Text` showing `drivers-outdated > 0 ? trf("drv.outdated-count", {string(count)}) : tr("drv.all-current")` (or simpler `Btn` `text: Backend.drivers-outdated > 0 ? Backend.t("drv.update-stale") : Backend.t("drv.check-drivers")`, enabled `!Backend.drivers-update-busy`).
  - `app.cpp` helper `update_outdated_count()`: spawns no work — call `drivers::outdated_user_driver_ids().size()` from worker? `status_for_engine` hashes up to ~200MB total DLLs -> SHA-256 of 60MB takes ~0.2s — run inside a `spawn` worker when opening Settings (`open_settings()` and after batch finishes) and `post` `B().set_drivers_outdated((int)n)`.
  - `b.on_settings_update_drivers`: guard `drivers-update-busy` false -> set true, snapshot `ids = drivers::outdated_user_driver_ids()` in worker (not UI!), if empty -> post message `drv.nothing-to-update`, busy false. Else loop `ids` calling `install_for_engine(id, progress post, nullptr, err)` sequentially, record successes/failures; final post: busy false, refresh `refresh_engines()` and outdated count, `set_status` summary (`trf("drv.updated-summary", {ok_count, fail_count})`), and if `fail_count > 0` `notify(tr("drv.update-stale"), ...list of failed ids + errors...)`.
  - i18n keys en/es: `drv.update-stale` («Update outdated drivers» / «Actualizar drivers desactualizados»), `drv.nothing-to-update`, `drv.updated-summary`, `drv.outdated-note`.
- [ ] **Step 4: Build all + run unit tests + UI selftests -> pass.** (Unit test only checks detection and refuses bogus downloads offline; never hits network in unit tests.)
- [ ] **Step 5: Commit** `feat: add one-click update for stale downloaded drivers`

### Task 4: Privacy-safe diagnostic report button
**Files:**
- Modify: `src/diagnostics.h/.cpp` (`read_caught_log_tail`, `format_diagnostics_report`), `ui/backend.slint`, `ui/dialogs.slint` (`SettingsDialog`), `src/app.cpp` (`copy-diagnostics` callback), `src/i18n.cpp`
- Test: `tests/test_reliability.cpp`

**Interfaces:**
- Produces:
  - `std::string format_diagnostics_report(const std::string &version, uint32_t abi, const std::vector<std::string> &driver_lines, const std::string &log_tail);` — header `Db Pro diagnostics version=<v> abi=<abi>` then lines `driver: <driver_line>` (driver lines accepted only if after stripping `\r`/`\n` and truncating to 200 chars they contain neither `password` nor `select` case-insensitively) then `--- recent crash/caught log ---` then lines from `log_tail` that pass allowlist `is_safe_log_line`: line contains `"caught-ui-exception"` or `"exception code="` or `"previous-session abnormal-exit"` or `"event session-exit-clean"` AND does NOT contain `password` or `select` (case-insensitive). Cap 50 log lines. `read_caught_log_tail` filters with the exact same `is_safe_log_line`.
  - `std::string read_caught_log_tail(size_t max_lines = 40);` reads `<data_dir>/logs/crashes.log` last 64 KiB and returns filtered lines via the same predicate (share internal helper `is_safe_log_line`).

- [ ] **Step 1: Write failing unit tests**
  - `format_diagnostics_report("0.3.0", 4, {"mysql Ready libmariadb", "evil\r\nSELECT * FROM t password=x"}, "line with SQL SELECT and password\n2026-01-01T00:00:00 caught-ui-exception site=b.on_save type=dbpDbError phase=idle\nraw SQL DROP TABLE")` -> contains `version=0.3.0`, `abi=4`, `caught-ui-exception`, `mysql Ready libmariadb`, NOT `DROP TABLE`, NOT `password`, NOT `SELECT`, single-line header count sane.
- [ ] **Step 2: Run RED -> implement functions -> run GREEN.**
- [ ] **Step 3: Wire UI**
  - `backend.slint`: `callback copy-diagnostics();` `dialogs.slint` SettingsDialog button next to `open-logs-dir` («Open logs» row): add `Btn { text: Backend.t("diag.copy"); kind: "ghost"; clicked => { Backend.copy-diagnostics(); } }`.
  - `app.cpp`: handler builds 5 driver status lines using `drivers::status_for_engine(eid)` (`state` -> static word `built-in/ready/missing/incompatible/not-implemented`; `detail` sanitized basename after last `\\`/`/` and no `password`) -> `diagnostics::format_diagnostics_report(brand::kVersion, DBPRO_DRIVER_ABI, lines, diagnostics::read_caught_log_tail(40))` -> `platform::clipboard_set` -> `set_status(tr("diag.copied"))` or status error if clipboard fails. Wrap whole handler via `slint_safe` (already all `b.on_*` wrapped — add inside `wire()` with `slint_safe("b.on_copy_diagnostics", ...)`). Include `#include "drivers/driver_api.h"` for `DBPRO_DRIVER_ABI`.
  - i18n: `diag.copy` («Copy diagnostic report» / «Copiar informe de diagnóstico»), `diag.copied` («Diagnostic report copied to clipboard» / «Informe de diagnóstico copiado al portapapeles»).
- [ ] **Step 4: Build + unit tests + UI selftests pass.**
- [ ] **Step 5: Commit** `feat: add privacy-safe one-click diagnostic report copy`

### Task 5: Actionable `ErrKind` errors and embedded About release notes
**Files:**
- Create: `src/core/erraction.h`, `src/core/erraction.cpp`, `src/release_notes.h`, `src/release_notes.h.in`, `tests/test_erraction.cpp`
- Modify: `RELEASE_NOTES.md` (prepend `# Db Pro 0.3.0` section so embedded notes for 0.3.0 exist immediately), `CMakeLists.txt` (add `erraction.cpp` to `dbpro_core`, read `RELEASE_NOTES.md` -> `configure_file` into `${CMAKE_CURRENT_BINARY_DIR}/release_notes_data.h` with target include dir `${CMAKE_CURRENT_BINARY_DIR}` for `dbpro_core` and `DbPro`; add `tests/test_erraction.cpp` to `dbpro_tests`), `ui/backend.slint` (`in property <string> about-notes: "";`), `ui/dialogs.slint` (`AboutDialog` toggle + scrollable notes box), `src/app.cpp` (`show_db_error`, set `about-notes` in constructor, wire into connect fail, save fail and SQL error action), `src/i18n.cpp`
- Test: `tests/test_erraction.cpp`, UI selftest `tests/ui/connection-error.txt` (existing) + new assertions via selftest script `tests/ui/about-notes.txt` or extend `core-flow`? Prefer standalone script run in `run-selftests.ps1`.

**Interfaces:**
- Produces (`src/core/erraction.h`):
  ```cpp
  enum class ErrContext { Connect, PageLoad, Save, Sql };
  enum class ErrAction { None, Reconnect, RetryLoad, IncreaseTimeout, ReloadAfterConflict };
  struct ErrAdvice { std::string hint_key; ErrAction action = ErrAction::None; std::string action_label_key; };
  ErrAdvice err_advice(ErrKind kind, ErrContext ctx);
  ```
- Produces (`src/release_notes.h`): `inline std::string extract_version_notes(const std::string &all, const std::string &version)`; CMake-generated header provides `inline const std::string kReleaseNotesText = R"DBPRO_NOTES(@RELEASE_NOTES_TEXT@)DBPRO_NOTES";`.
- `Backend`: `in property <string> about-notes: "";`. Controller helper: `void show_db_error(const std::string &title, ErrKind kind, const std::string &raw, ErrContext ctx);`

- [ ] **Step 1: Write failing tests in `tests/test_erraction.cpp`**
  - `err_advice(ErrKind::Connection, ErrContext::Connect)` -> `action == Reconnect`, `hint_key` non-empty, `action_label_key` non-empty; `Timeout` -> `IncreaseTimeout`; `Conflict`+`Save` -> `ReloadAfterConflict`; `Query`+`PageLoad` -> `RetryLoad`; `Query`+`Save` -> `ErrAction::None` (raw SQL error stays visible, no risky auto-reload on save); `Cancelled` -> `None`.
  - `extract_version_notes` on synthetic text with two sections and `---` separators returns exactly section body of requested version without next version text; unknown version -> `""`; real `RELEASE_NOTES.md` content via `kReleaseNotesText`? Tests link `dbpro_core` — expose `erraction` helper or keep `extract_version_notes` pure header in `src/release_notes.h` included directly by test (pure inline function with string param, test passes sample string; ALSO test that `kReleaseNotesText` contains `"0.3.0"`? `dbpro_tests` target needs include dir for generated header — add `target_include_directories(dbpro_tests PRIVATE ${CMAKE_CURRENT_BINARY_DIR})` if testing macro there, or test `extract_version_notes` with literal sample only — simpler: literal sample + verify real generated text via `DbPro` UI selftest `about-notes` probe!).
- [ ] **Step 2: Run RED -> implement `erraction.cpp`, `release_notes.h`, `release_notes.h.in` + CMake `configure_file` -> GREEN.**
  - `release_notes.h.in`:
    ```cpp
    #pragma once
    #include <string>
    inline const std::string kReleaseNotesText = R"DBPRO_NOTES(@RELEASE_NOTES_TEXT@)DBPRO_NOTES";
    ```
    In CMake `file(READ "${CMAKE_SOURCE_DIR}/RELEASE_NOTES.md" RELEASE_NOTES_TEXT)` and `string(REPLACE ")DBPRO_NOTES\"" "DBPRO_NOTES_PLACEHOLDER" RELEASE_NOTES_TEXT "${RELEASE_NOTES_TEXT}")` before `configure_file(src/release_notes.h.in ${CMAKE_CURRENT_BINARY_DIR}/release_notes_data.h @ONLY)`; add `${CMAKE_CURRENT_BINARY_DIR}` to `DbPro` includes (already line 138 `target_include_directories(DbPro PRIVATE ${CMAKE_CURRENT_BINARY_DIR})` exists!).
- [ ] **Step 3: i18n keys for `hint_key`/`action_label_key` (`err.hint.*`, `err.act.*` in en + es).**
- [ ] **Step 4: `AboutDialog` notes toggle**
  - `backend.slint` add `in property <string> about-notes: "";`.
  - `AboutDialog` add `property <bool> show-notes: false;`, inside VerticalLayout before Close row add `if Backend.about-notes != "": Btn { text: Backend.t("about.notes"); kind: "ghost"; clicked => { root.show-notes = !root.show-notes; } }` and `if root.show-notes && Backend.about-notes != "": Flickable { height: 220px; content-height: ntext.preferred-height + 16px; content-width: self.width; Rectangle { width: parent.width; height: ntext.preferred-height + 16px; background: Theme.surface2; ntext := Text { x: 8px; y: 8px; width: parent.width - 16px; text: Backend.about-notes; font-size: 11px; color: Theme.text; wrap: word-wrap; } } }` (check `Flickable` in Slint has `interactive` default true and works with Text content — yes). Add i18n `about.notes` («What's new in this version» / «Novedades de esta versión»). Also `Modal` default height vs content: `AboutDialog` `Modal` computes height from content (`ColumnLayout`/vertical-stretch? Check `Modal` in `dialogs.slint` lines 1-43 to ensure expanding box doesn't clip — if Modal uses fixed vertical layout fit-content, it grows automatically; verify `dlg-height` property exists or default).
  - In `Controller` constructor after `set_about_version` add `B().set_about_notes(S(extract_version_notes(kReleaseNotesText, brand::kVersion)));` and include `"release_notes_data.h"` in `app.cpp`. Add selftest probes `about-notes-present` (`!U(B().get_about_notes()).empty()`), and `selftest` script `about-notes.txt` opens About (`click 1295 24`), asserts `about-notes-present`, `shot about-notes`, `quit` (also test clicking «Novedades» button by coordinate or expose callback? Button click coordinate from screenshot in selftest script — script takes `shot` and clicks button center; we can also just check `about-notes-present` without clicking toggle to avoid brittle coords, or add a tiny selftest callback? Better script uses `about-notes-present` + `shot` — deterministic and sufficient).
- [ ] **Step 5: Wire `show_db_error` into `app.cpp`**
  - `void show_db_error(title, kind, raw, ctx)`:
    - `auto adv = err_advice(kind, ctx);`
    - If `adv.action == ErrAction::None`: `confirm(title, U(tr…)` -> simply `confirm(title, tr(adv.hint_key) + "\n" + raw, "", tr("ok"), "", false, false, nullptr, true);` (text = friendly hint + raw first line, or text = hint and `detail` = raw — detail box shows up to 180px with wrap: use `text` = hint, `detail` = raw so layout clean; keep `dialog-open` true). Preserve existing connection-failed status bar text too.
    - Else `confirm(title, tr(adv.hint_key), raw, tr(adv.action_label_key), "", false, false, [this, action = adv.action](int r) { if (r != 1) return; run_err_action(action); }, false);` (`info=false` shows Cancel + OK).
  - `run_err_action(ErrAction a)`:
    - `Reconnect`: if `!profile_.id.empty() || !profile_.host.empty() || !profile_.path.empty()` `guard_all([this] { Profile p = profile_; connect(p); });` — careful: `connect(p)` calls `disconnect()` which checks `connected_` — fine.
    - `RetryLoad`: `guard([this] { load_page(false); });`
    - `ReloadAfterConflict`: `guard([this] { load_page(true); });`
    - `IncreaseTimeout`: `open_settings();`
  - Replace:
    - `connect()` catch post: keep `last_connection_failed_ = true; set_busy(); rebuild_tree();` and call `show_db_error(tr("status.disconnected"), ErrKind::Connection, m, ErrContext::Connect)` — check `m` actual kind from DbError (`e.kind` — capture `kind` int in catch `(const DbError &e)` and pass `(ErrKind)kind`, non-DbError fallback `ErrKind::Connection`). Verify `tests/ui/connection-error.txt` still passes (`wait-for connection-error`, `assert dialog-open`).
    - `run_save` catch `(const DbError &e)` in `post`: instead of `notify(tr("save.confirm-title"), msg)` use `show_db_error(tr("save.confirm-title"), e.kind, m, ErrContext::Save)` (capture `kind`). Keep `saving_ = false; set_busy(); set_status(msg);`.
    - `load_page` catch `(const DbError &e)` in `post` (when `fg == fetch_gen_` and not cancelled and not timed_out? For timeout show status + action IncreaseTimeout via `show_db_error` too — user gets button to adjust timeout! For `Cancelled` keep quiet status only). Avoid double-modal annoyance when auto-reconnect runs on `lost` (`is_connection_lost`): if `lost` triggers `on_connection_lost` which auto-reconnects silently, skip modal on auto-reconnect path to avoid modal popping while background reconnect is working — decide rule: on page load Connection error show status bar `trf("status.reconnecting")` + existing `on_connection_lost` (non-modal) and NO modal; on Connection error during explicit `connect()` show `show_db_error`. On `Query` error during `load_page` show status bar AND non-modal? Page load errors happen on filter/sort — status bar message is existing UX; adding modal on every bad filter SQL could annoy (filter invalid values already validated before). Better: keep page-load errors in status bar + add a small action button in data view status bar? Simpler & high value: `show_db_error` used for **Connect failures** (modal, existing behavior) and **Save failures / Conflict** (already modal, now with action buttons) and **SQL editor Timeout/Connection errors** via `run_sql` post error handler (already sets `sql-message` banner + `sql_error`; add small `Btn` in `SqlView` status row `if Backend.sql-can-action: Btn { text: Backend.sql-action-text; compact: true; clicked => { Backend.sql-error-action(); } }` wired to `run_err_action` for last SQL error). That covers Connect + Save + SQL without intrusive new popups during filtering!
  - Add `Backend` props `sql-can-action: bool` (in), `sql-action-text: string` (in), callback `sql-error-action()`. In `run_sql` error post: compute `err_advice(kind, ErrContext::Sql)` -> `sql-can-action` = `action != None`, `sql-action-text` = label, store `last_sql_err_action_`. On successful run (`sql_error=false` / start run) set `sql-can-action` false.
- [ ] **Step 6: Full build + all unit tests + DuckDB 91/91 + all UI selftests (including `connection-error` and new `about-notes`) pass.**
- [ ] **Step 7: Commit** `feat: add actionable ErrKind messages and embedded About release notes`
