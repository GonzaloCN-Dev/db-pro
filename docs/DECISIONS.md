# Decisions

Each entry is binding until superseded by a newer entry that states why.

## D-001 — Product name is "Db Pro"
The brief's text says "DB Lite" in places; the owner explicitly asked for **Db Pro**. All identity strings come from `src/core/brand.h`.

## D-002 — C++20 + Slint instead of Rust + Slint
The initial brief asked for Rust; the owner then explicitly asked to use C++ like Rclone Lite. A first Rust workspace scaffold was started and discarded before any commit (no code was kept). Consequences:
- Rust-only crates named in the brief (SQLx, Tiberius, redis-rs, keyring, rustls…) are replaced by C/C++ client libraries.
- SQL Server: ODBC Driver 18 (present on the dev machine, 64-bit).
- PostgreSQL: libpq. MySQL/MariaDB: MariaDB Connector/C (libmariadb). MongoDB: mongo-cxx-driver. SQLite: sqlite3 amalgamation via vcpkg.
- Credentials: Windows Credential Manager API instead of the `keyring` crate.
- Mirrors the Rclone Lite toolchain: CMake + Ninja + MSVC, Slint via FetchContent (v1.19.0), `winit-software` backend by default.

## D-003 — Dependency management with vcpkg manifest
`vcpkg.json` with pinned `builtin-baseline`; vcpkg cloned in `third_party/vcpkg` (not committed). Triplet `x64-windows-static-md` (static libs, dynamic CRT) keeps the distribution to one exe plus Slint's DLL and the VC runtime, as in Rclone Lite.
`libmariadb` on Windows uses Schannel natively, so no OpenSSL feature is requested for it.

## D-004 — Filtering is typed, SQL is generated in one place
`core/sqlgen.cpp` is the only producer of SQL for grid operations. User text is bound as parameters; identifiers must match table metadata and are delimited per dialect; LIKE patterns are escaped (`ESCAPE '!'`).

## D-005 — Optimistic concurrency by original-value WHERE
Updates include the originally loaded values in the WHERE clause. Zero rows affected ⇒ Conflict, whole batch rolled back. Works on every SQL engine without schema changes. Large/JSON/binary columns are excluded from the check.

## D-006 - One optional DLL per engine family; the base app ships only SQLite
Reason: users should not download client libraries for engines they never use.
- `DbPro.exe` links SQLite only. Each other engine family is `dbpro_driver_<id>.dll` (today: `mysql`, covering MySQL and MariaDB) and statically contains its client library (libmariadb, later libpq, ODBC glue, mongo-cxx).
- Contract in `src/drivers/driver_api.h` (three C exports). The `Connector` object crosses the DLL boundary as a C++ object, so app and drivers must be built together; the loader rejects a driver whose ABI number or app version differs.
- Lookup order: `<exe>\drivers\` (shipped, trusted like the exe) then `%APPDATA%\DbPro\drivers\` (downloaded). A DLL in the user folder loads only if its SHA-256 equals the hash recorded when Db Pro installed it, so a file dropped there by someone else is refused.
- Download happens only when the user presses "Download and install driver". HTTPS only, certificate validation on, size cap, SHA-256 from `drivers.json` of release `v<app version>` checked before the file is written. No background or automatic downloads.
- Trade-off accepted: dropping the vcpkg libraries from the main exe makes the driver DLLs larger than a shared-library design, but each is independent and removable.

## D-007 - Engine catalog and phased scope (owner request: "connect to everything")
The owner asked for ~230 engines (SQL, NoSQL, key-value, graph, embedded, analytic, big data, time series, search).
- `src/core/engines.cpp` is the single catalog of engines the UI offers. A row exists only if a real route to the engine exists in that build (own driver, or a driver speaking a compatible protocol). Nothing is listed "to look complete".
- Status is `Tested` only after integration tests pass against a real server of that exact engine. Everything else is `Experimental` and shows a note in the connection dialog. `tests/test_engines.cpp` pins the Tested list.
- Routes: A) compatible wire protocol on an existing driver (PostgreSQL, MySQL, TDS, MongoDB); B) new driver on an open protocol (DuckDB, Redis/Valkey, ClickHouse, Elasticsearch/OpenSearch, Firebird, ...); C) generic ODBC driver plus a dialect per engine (Oracle, Db2, HANA, Teradata, ...); D) Java-only engines.
- **Java-only engines are excluded** (H2, HSQLDB, Derby, H2GIS embedded, GemFire XD, SnappyData). The no-JVM rule stands. H2 Server is reachable through its PostgreSQL mode.
- Non-tabular families (key-value, graph, search, time series) are shown in the data grid, read-only first. Editing is added only where it is safe and tested.
- Phases: 0.2.0 = route A presets + first route B drivers that can be tested locally. 0.3.0 = generic ODBC driver + dialects. Later = graph, time series, cloud-only services. Each phase is published with honest per-engine status.
- ODBC vendor drivers are the user's to install (often licensed, not redistributable).

## D-008 — Optional updater, table tabs and live activity
- Update checks are opt-in at startup (maximum once per day), or user-triggered in Settings. The updater contacts only the project's GitHub Releases API over validated HTTPS; it refuses releases without a verified SHA-256, checks the downloaded installer before launch and starts the existing Inno Setup installer silently with relaunch requested. A user-triggered update is blocked while any table tab has pending changes.
- Table tabs are per-connection, in-memory snapshots managed by the Controller. The active table uses the existing single working state; inactive tabs retain their page, filters, sort, column widths, selection and pending ChangeSet. SQL editor state is intentionally not tabbed. Closing a dirty tab uses the existing save/discard guard. Disconnect clears all tabs.
- The performance view is capability-driven and polls only while visible, on a worker thread, through each supported connector's separate monitor connection. Unsupported engines show an explicit empty state. Cumulative counters are rendered as rates between samples; killing a session is opt-in per connector, hidden for unsupported/read-only connections, and requires confirmation.
- Settings persist the theme, language, opt-in update preference, last check time and monitor refresh interval. No telemetry or database information is sent by update checks.

## D-009 — Privacy-safe crash metadata and attribution
- Process crash records are local under `%APPDATA%\DbPro\logs\crashes.log` (or the configured data directory) and contain only exception code/address, module basename and last operation phase. SQL, row contents, hosts and credentials must never be recorded. The UI exposes the folder in Settings.
- Workers must not outlive the Controller they capture. Shutdown waits for active worker completion after best-effort cancellation; this favors memory safety over prompt exit. If a connector can block indefinitely, add and verify connector-specific timeouts/cancellation before weakening this invariant.
- The About dialog and installer metadata show the author copyright and repository link; identity remains sourced from `src/core/brand.h`.

## D-010 — Local activity and portable distribution
- SQLite and DuckDB may expose only metrics provided by their embedded engines/connections. They do not claim server-wide sessions, blocking graphs or kill-session support. If a metric API is unavailable, the UI must remain explicitly unsupported rather than synthesize one.
- Portable distribution uses a launcher setting `DBPRO_DATA_DIR` to a writable sibling `data` directory. Passwords remain exclusively in the current Windows user's Credential Manager and are not portable.
- Authenticode signing is opt-in and requires a user-provided, currently valid trusted code-signing certificate and private key. A release without one remains unsigned and must state that fact.
- The Inno Setup package requests a conservative disk reserve in addition to its automatically calculated selected-file size; the build also emits an estimate for the release.

## D-011 — Slint exception boundary and event-loop lifetime
- Slint 1.19 C++ callbacks (`Callback::set_handler`), `Timer` callbacks and `invoke_from_event_loop` trampolines run C++ functors from Rust without a `try/catch`. A C++ exception escaping one terminates the process immediately (observed exit code `0xE06D7363`, no dialog). All `Backend` callbacks, `Timer` callbacks and `post()` bodies must therefore be wrapped with `slint_safe` (`src/ui_guard.h`).
- `slint_safe` and worker guards record only a static site tag, `typeid(e).name()` and phase via `diagnostics::record_caught_exception`. `e.what()`, SQL, hosts and credentials are never written to `crashes.log` (extends D-009's privacy rule).
- `Controller::post` must not call `slint::invoke_from_event_loop` after `ui_->run()` has returned (`loop_on_` atomic flag, also checked inside the posted lambda). Shutdown continues to wait for active workers before destroying `Controller` (D-009).
- `main()` catches any last-resort exception escaping `run_app()` and leaves the session marker unclean instead of marking a broken exit clean.

## D-012 — CancelToken hook lifetime, Deadline thread and driver build options
- `CancelToken::clear_hook()` blocks until any in-flight hook invocation finishes and prevents new ones from starting while clearing; `set_hook()` also waits for any in-flight `clear_hook()` so hook installation and clearing linearize. By contrast `cancel()` never blocks waiting for an in-flight slow network cancel hook and never runs a second copy of a hook already running (UI thread must never block on network). Connectors rely on `HookGuard` scope to release raw handles (`sqlite3*`, `duckdb_connection`) safely; hooks must never reenter `cancel()`/`clear_hook()` on the same thread.
- `Deadline` joins its worker timer thread in its destructor (clears `done` and token under lock, notifies, then joins) rather than detaching a thread that keeps `CancelToken` alive after scope exit.
- Reason for `CMakeLists.txt` / `vcpkg.json` changes:
  - `hiredis` removed from `vcpkg.json`: zero references in `src/`, `tools/`, `scripts/` or `installer/`; it only added unused native build weight. Stack stays vcpkg `x64-windows-static-md`.
  - `DBPRO_BUILD_EXTRA_DRIVERS` (default ON) lets developers build core + SQLite + UI without client libraries for MySQL/PostgreSQL/MongoDB/DuckDB. SQL Server driver DLL is always built because it only links Windows `odbc32` (release packaging uses per-driver `#ifexist` and is unaffected).
  - CMake uses a preinstalled/prebuilt Slint SDK via `find_package(Slint 1.19 CONFIG QUIET)` when `Slint_DIR`/`CMAKE_PREFIX_PATH` points to one, and falls back to the pinned `v1.19.0` FetchContent build unchanged otherwise.
- Version bumped to **0.2.9** and `DBPRO_DRIVER_ABI` to **3**: `CancelToken`'s inline member layout changed and it crosses the EXE/driver-DLL boundary via `CancelPtr` and `HookGuard`. Keeping version `0.2.8` and ABI `2` would let the loader accept 0.2.8 driver DLLs with incompatible `CancelToken` layout and corrupt memory. Drivers and app must ship together (or use `drivers/` next to the exe, which has lookup priority).

## D-013 — 0.3.0 features and driver ABI 4
- `Profile::connect_timeout` (1–120 s, default 10) is passed via a new trailing `int connect_timeout` in `DbproConnectParams`. Because that struct crosses DLL boundaries, `DBPRO_DRIVER_ABI` moves 3→4 and version becomes 0.3.0 so older driver DLLs are cleanly rejected rather than reading past the struct.
- Driver batch update in Settings only reinstalls user-folder DLLs that fail compatibility (`outdated_user_driver_ids()` -> `Incompatible` with file present). Rejected DLLs were `FreeLibrary`-released and are never in `g_loaded`, so overwriting them cannot race live connectors. Loaded/Ready drivers are never re-downloaded.
- Value filters use typed `Condition` (`Op::In` for non-null values chunked at ≤1000 for `sqlgen` cap, `Op::IsNull` for NULL) combined under a parenthesized `Logic::Or` `FilterGroup` so they compose safely with AND filters. Checkbox selection tracks original `Value` payloads (`same_value` typed comparison, never `display()` strings). Applying a value filter never touches pending `ChangeSet` edits.
- Pinned columns are stored by name in `ColumnLayout::pinned`, forced visible, ordered first in `ColumnView`, and rendered in an opaque frozen left overlay while non-pinned columns scroll underneath starting at `pinned_width`.
- Slint 1.19 `TextInput` does not expose cursor offset (`cursor-position`/`selection-start` absent, verified with `slint-compiler`). SQL completion insertion therefore uses native `TextInput.paste()` (inserts at real cursor or replaces selection) with clipboard save/restore on the next event-loop turn, and its initial prefix comes from selected text (via `selection-begin`/`copy`) or the popup filter box. For MongoDB `sql_keywords=false` omits SQL keywords/functions.
