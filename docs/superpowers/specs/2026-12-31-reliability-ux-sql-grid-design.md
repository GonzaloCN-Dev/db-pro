# Diseño — Fiabilidad/errores, Autocompletado SQL y Cuadrícula (pin + valores)

**Intento y por qué:** tras corregir los cierres silenciosos en 0.2.9, el usuario eligió 4 paquetes: (1) fiabilidad anti-bloqueos, (4) errores con acción y novedades en Acerca de, (2) autocompletado SQL y (3) fijar columna y filtro por valores. Cada paquete debe ser verificable localmente con SQLite y pruebas unitarias/visuales, sin tocar XAMPP (3306) ni requerir servidores externos.

## Restricciones comunes (AGENTS.md)
- C++20 + Slint 1.19.0, `/utf-8`. Cero dependencias nuevas.
- UI nunca bloquea: operaciones de red/DB en `spawn` worker threads; todo callback/timer/`post` de Slint protegido con `slint_safe` (`src/ui_guard.h`); `post` respeta `loop_on_`/`post_mtx_`. Conectores se cierran con `close_async` fuera de la UI.
- SQL solo vía `sqlgen.cpp` (condiciones tipadas `Condition`/`FilterGroup` con parámetros ligados y columnas de `TableMeta`); prohibido concatenar texto del usuario en SQL. Identidad por PK, concurrencia optimista, D-009 privacidad (sin SQL/hosts/credenciales en `crashes.log`).
- Conservador con motores: capacidades reales; nada de drivers mezclados entre versiones/ABI.

## Estrategia de versiones y ABI
- Nueva versión objetivo: **0.3.0** (`CMakeLists.txt` y `vcpkg.json`), `DBPRO_DRIVER_ABI` **4** (pasa de 3 a 4 porque `DbproConnectParams` añade `int connect_timeout`).
- No se publica GitHub Release 0.3.0 ni tag en este trabajo salvo confirmación explícita del usuario; sí commit en `main` tras verificación completa (y push solo si lo confirma — el usuario ya confirmó push en los pasos previos; se preguntará antes de publicar tag/release).
- Planes en 3 lotes independientes, ejecutados secuencialmente en esta sesión (comparten `app.cpp` y `backend.slint`).

---

## Lote A — Fiabilidad anti-bloqueos y UX de errores
Plan: `docs/superpowers/plans/2026-12-31-reliability-and-error-ux.md`

### A1. `connect_timeout` por perfil + timeouts de socket seguros
- `Profile` (`src/store.h`): nuevo `int connect_timeout = 10;` (segundos, válido 1..120). `store.cpp` serializa `connect_timeout` y lee con `j.value("connect_timeout", 10)` acotado `std::clamp(..., 1, 120)`. Export/import y tests de `Store` preservan el campo.
- `DbproConnectParams` (`src/drivers/driver_api.h`): añadir `int connect_timeout;` al final. `drivers::connect` rellena `p.connect_timeout > 0 ? p.connect_timeout : 10`. Drivers (`src/drivers/{mysql,postgres,mssql,mongodb}_driver.cpp`) copian `cp` a `*Params.connect_timeout`. Cada `*Params` struct recibe `int connect_timeout = 10;`.
- Aplicación por motor:
  - MySQL `open_raw`: `MYSQL_OPT_CONNECT_TIMEOUT = p.connect_timeout` (y `MYSQL_OPT_CONNECT_TIMEOUT` también en `kill_with` vía `open_raw`); socket read/write timeout de la conexión principal = `600` s (`MYSQL_OPT_READ_TIMEOUT`/`WRITE_TIMEOUT`) como techo anti-socket-muerto sin cortar consultas de hasta 10 min; en la conexión de cancel `kill_with` read/write timeout = `5` s (sobrecargar en `open_raw(p, for_cancel)` o helper `open_cancel_raw` para no alargar el cancel hook). `read_timeout` por consulta queda fuera de alcance para no interferir con `Deadline`/`Kill`.
  - PostgreSQL `open_raw`: `connect_timeout` usa `p_.connect_timeout` en vez de literal `"10"`, y `tcp_user_timeout` = `"60000"` (ms de retransmisión TCP sin ACK, no timeout de ejecución de consulta).
  - MSSQL `connect_raw`: `SQL_ATTR_LOGIN_TIMEOUT` = `p_.connect_timeout` (sustituye literal `10`).
  - MongoDB `build_uri`: `connectTimeoutMS` y `serverSelectionTimeoutMS` = `p_.connect_timeout * 1000` (sustituye literal `8000`). Sin `socketTimeoutMS` bajo para no romper consultas largas.
  - SQLite/DuckDB (archivo local): no aplica; UI oculta el campo cuando `cd-file-based` es verdadero.
- UI `ConnectionDialog` (`ui/dialogs.slint`, `backend.slint`): `in-out property <string> cd-connect-timeout: "10";` + campo `FieldLabel`/`TextField` visible `!Backend.cd-file-based`, etiqueta i18n `conn.connect-timeout` («Timeout de conexión (s)» / «Connect timeout (s)»). `read_profile` valida entero 1..120 -> `conn.bad-timeout` nuevo i18n; `open_connection_editor` rellena desde `p.connect_timeout` o `"10"`.

### A2. Actualización en 1 clic de drivers descargados obsoletos/incompatibles
- Nueva función libre testeable en `src/drivers/driver_manager.h/.cpp`:
  `std::vector<std::string> outdated_user_driver_ids();` devuelve los driver ids (`"mysql"`, `"postgres"`, `"mssql"`, `"mongodb"`, `"duckdb"`) cuyo archivo existe en `user_dir()` y `status_for_engine(engine_for_id(id)).state == State::Incompatible` (o para estado no Ready/Missing cuando archivo existe en user dir pero no shipped? Regla exacta: archivo regular presente en `user_dir()` y `status_for_engine` devuelve `State::Incompatible`). Son seguros para reinstalar porque un DLL incompatible fue liberado por `load_dll` (`FreeLibrary`) y nunca está en `g_loaded`.
- En SettingsDialog sección Drivers: fila con texto contador de drivers descargados desactualizados + botón «Actualizar drivers» (`Backend.settings-update-drivers` callback, `Backend.drivers-update-busy` bool, `Backend.drivers-outdated` int).
- Al pulsar: `spawn` secuencial llama `drivers::install_for_engine(engine, progress post, cancel, err)` para cada id obsoleto (mapear `engine` = id para los 5), recoge éxitos/fallos por motor, `post` final refresca estado, `refresh_engines()`, muestra resumen en `set_status` y `notify` solo si hubo fallos (evita diálogos innecesarios en éxito total).

### A3. Botón «Copiar informe de diagnóstico»
- En `src/diagnostics.h/.cpp` (unit-testeable en `dbpro_tests`):
  - `std::string read_caught_log_tail(size_t max_lines = 40);` lee los últimos ~64 KiB de `<data_dir>/logs/crashes.log` y conserva **solo** líneas que contengan `"caught-ui-exception"`, `"previous-session abnormal-exit"`, `"exception code="` o `"session-exit-clean"` (nunca copia líneas arbitrarias ni texto que no pase el filtro de prefijos/tokens).
  - `std::string format_diagnostics_report(const std::string &version, uint32_t abi, const std::vector<std::string> &driver_lines, const std::string &log_tail);` — limpia `\r`/`\n` internos de cada `driver_line` (cap 200 chars; los callers pasan solo estado/etiqueta de motor y `library` saneado sin rutas ni hosts).
- UI: botón en SettingsDialog «Copiar informe de diagnóstico» (`callback copy-diagnostics`) -> construye líneas por los 5 motores (`estado` textual Ready/Missing/Incompatible/BuiltIn + `library` sin rutas usando último componente tras `/` o `\`) + versión + ABI, llama `platform::clipboard_set`, muestra `set_status` de confirmación.

### A4. Mensajes de error con acción recomendada (`ErrKind`)
- Nuevo módulo puro `src/core/erraction.h/.cpp` (en `dbpro_core`, tests en `tests/test_erraction.cpp`):
  ```cpp
  enum class ErrContext { Connect, PageLoad, Save, Sql };
  enum class ErrAction { None, Reconnect, RetryLoad, IncreaseTimeout, ReloadAfterConflict };
  struct ErrAdvice { std::string hint_key; ErrAction action = ErrAction::None; std::string action_label_key; };
  ErrAdvice err_advice(ErrKind kind, ErrContext ctx);
  ```
  - `Connection` (cualquier ctx) -> hint `err.hint.connection`, action `Reconnect`, label `err.act.reconnect`.
  - `Timeout` -> `err.hint.timeout`, `IncreaseTimeout`, `err.act.settings-timeout` (abre Ajustes).
  - `Conflict` (Save) -> `err.hint.conflict`, `ReloadAfterConflict`, `err.act.reload-discard` (pasa por `guard` de cambios no guardados antes de `load_page(true)`).
  - `Query` en `PageLoad` -> `err.hint.query`, `RetryLoad`, `err.act.retry`.
  - Resto (`Validation`, `Unsupported`, `ReadOnly`, `Cancelled`, `Other`) -> `hint` según kind (o `"err.hint.other"`), `ErrAction::None`.
- Controller: `void show_db_error(const std::string &title, ErrKind kind, const std::string &raw, ErrContext ctx)` — usa `confirm` con texto `tr(hint)`, `detail` = `raw` (en caja monospace existente, NO en `crashes.log`), botón principal `action_label` si hay acción (`info=false` para que haya botón Cancelar `r=0`), y callback que ejecuta la acción solo en `r==1`. Para `Reconnect` llama `guard_all([this] { connect(profile_); })` si hay perfil; `RetryLoad` -> `guard([this] { load_page(false); })`; `ReloadAfterConflict` -> `guard([this] { load_page(true); })`; `IncreaseTimeout` -> `open_settings()`.
- Integración en fallos de `connect()` (sustituye `notify` manteniendo `last_connection_failed_ = true` y `dialog-open`), `run_save` errores `DbError` (incluye Conflict), `start_save` `changes_.build` errores y `load_page` catch `DbError`/`exception` (mostrar diálogo solo si `fg == fetch_gen_` y no cancelado).

### A5. Novedades de la versión en «Acerca de» (E3)
- CMake: `configure_file(src/release_notes.h.in ${CMAKE_CURRENT_BINARY_DIR}/release_notes.h @ONLY)` tras leer `RELEASE_NOTES.md` en variable y reemplazar cualquier `)DBPRO_NOTES"` por texto seguro.
- Función inline en nuevo `src/release_notes.h` (header-only, test unitario en `dbpro_tests`):
  `inline std::string extract_version_notes(const std::string &all, const std::string &version)` -> extrae desde línea `# Db Pro <version>` hasta la línea separadora `---` siguiente o siguiente cabecera `# Db Pro `; si no encuentra la sección devuelve cadena vacía.
- Controller en constructor: `B().set_about_notes(S(extract_version_notes(kReleaseNotesText, brand::kVersion)));`
- `AboutDialog` (`ui/dialogs.slint`): `property <bool> show-notes: false;` botón «Novedades de esta versión» que alterna `show-notes`, y caja `Flickable` de altura 240px con `Text` (`text: Backend.about-notes`, `wrap: word-wrap`, `font-size: 12px`) cuando `show-notes` (y `Backend.about-notes != ""`).

---

## Lote B — Autocompletado SQL (B2)
Plan: `docs/superpowers/plans/2026-12-31-sql-autocomplete.md`

Restricción verificada con `slint-compiler.exe` 1.19.0: `TextInput` NO expone `cursor-position` ni `selection-start/end`; sí expone `has-selection`, `copy()`, `paste()`, `select-all()`, `set-selection-offsets(int,int)`.

### Diseño elegido (preciso y sin cursor-offset)
- Motor puro `src/core/sqlcomplete.h/.cpp` en `dbpro_core`:
  ```cpp
  struct SqlCompletion { std::string label; std::string insert_text; std::string kind; }; // kind: "table","column","keyword","function"
  std::vector<SqlCompletion> sql_completions(const std::vector<std::string> &tables, const std::vector<std::string> &columns,
                                             const std::string &prefix, Dialect dialect, size_t limit = 50);
  ```
  - Filtrado: extrae la última palabra identificadora alfanumérica/subrayada de `prefix` (si el usuario seleccionó `ORD` filtra por `ORD`); coincidencia case-insensitive: prefijo exacto score 0, subcadena score 1; orden estable por score y alfabético; deduplicado case-insensitive; límite `limit` (por defecto 50).
  - `insert_text`: si `label` cumple `^[A-Za-z_][A-Za-z0-9_]*$` y NO es palabra reservada SQL -> `label` sin comillas (ergonómico: `customers`, `id`); si necesita delimitador o es reservada -> `quote_ident(dialect, label)`. Funciones insertan `LABEL(` (p.ej. `COUNT(`). Keywords en mayúsculas.
  - Catálogo de palabras clave ANSI comunes (~90) y funciones comunes (~35). Tablas/columnas deduplicadas case-insensitive.
- Catálogo en vivo en `Controller` (100% en memoria, cero llamadas DB):
  - Tablas: recorre `root_` (nodos `kind >= 3` -> `k.name` si no vacío sino `k.label`) + `meta_.table.name` de la tabla activa + `tabs_[i].meta.table.name`.
  - Columnas: `meta_.columns` activas + `t.meta.columns` de pestañas abiertas (dedupe por nombre).
  - Dialecto desde `profile_.engine` (`postgres`->`Postgres`, `mysql`/`mariadb`->`MySql`, `mssql`->`MsSql`, `duckdb`->`DuckDb`, resto/`sqlite`->`Sqlite`; para `mongodb` se usa `Sqlite` solo como estilo de comillas neutro y funciones SQL se omiten? Incluir funciones está bien para modo documento? Mejor si `profile_.engine == "mongodb"` filtrar `kind == "keyword"/"function"` solo keywords Mongo comunes — simplificar: para Mongo incluir solo tablas/campos + keywords básicas o excluir funciones SQL pasando flag `include_sql_keywords`. Añadir parámetro `bool sql_keywords = true` a `sql_completions` y pasar `false` para MongoDB (entonces solo tablas/campos). Test unitario para `false`.)
- Interacción Slint (`backend.slint`, `types.slint`, `ui/app.slint`):
  - `CompletionUi { label: string, detail: string, kind: string }` en `types.slint` (`detail` = kind localizado o etiqueta breve).
  - Propiedades/callbacks en `Backend`: `ac-open`, `ac-filter` (in-out), `ac-rows` (`[CompletionUi]` vía modelo), `ac-sel` (int), `ac-paste-seq` (int), callbacks `ac-open-selected()`, `ac-open-plain()`, `ac-filter-changed(string)`, `ac-move(int)`, `ac-pick(int)` (índice seleccionado a insertar; cierra), `ac-close()`.
  - En `SqlView`:
    - Botón toolbar «Autocompletar» (`text: Backend.t("sql.complete")`, icon `\u{E8DD}`) -> `root.open-complete()`.
    - `sql-input.key-pressed`: `if (e.modifiers.control && e.text == " ") { root.open-complete(); return accept; }` y `if (e.text == Key.Escape && Backend.ac-open) { Backend.ac-close(); return accept; }`.
    - `open-complete()`: si `sql-input.has-selection`: `Backend.selection-begin(); sql-input.copy(); Backend.ac-open-selected();` si no: `Backend.ac-open-plain()`.
    - `sql-input` recibe además handler para `Backend.ac-paste-seq`: property local `changed` en `SqlView` (`changed ac-seq => { if (self.ac-ready) sql-input.paste(); }`, `property <int> ac-seq: Backend.ac-paste-seq; property <bool> ac-ready: false; init => { self.ac-ready = true; }`). C++ en `ac-pick` guarda `saved_ac_clip_ = clipboard_get()`, `clipboard_set(item.insert_text)`, incrementa `ac-paste-seq` y usa `post(...)` (ejecutado en la siguiente vuelta del bucle en UI) para restaurar el portapapeles previo (o dejar vacío), y cierra `ac-open`. Al devolver el foco a `sql-input`: llamar `sql-input.focus()` dentro del mismo `changed` tras `paste()`.
  - Panel flotante en `SqlView` (hermano posterior al `VerticalLayout` para estar por encima, `x: 24px; y: 52px; width: 430px; height: 330px`): tarjeta `Card` con cabecera (`FieldLabel` hint teclas), filtro `TextInput` (`ac-input`, `text <=> Backend.ac-filter`, `edited` -> `Backend.ac-filter-changed`, `init` -> `focus()` + `select-all()`, `key-pressed` Down/Up/Return/Tab/Escape manejados), `ListView` de `Backend.ac-rows` con clic (`Backend.ac-pick(i)`) y resaltado `i == Backend.ac-sel`, pie con estado vacío.
- `selftest_probe` nuevas condiciones: `ac-open` / `ac-closed`, `ac-rows>=N`, `ac-sel=N`, `sql-text-has=...` (ya existe), `ac-text-is=<text>` (compara `U(B().get_sql_text())` con resto de condición). Nuevo script `tests/ui/sql-autocomplete.txt` + caso en `run-selftests.ps1` que abre SQL, escribe `SELECT `, dispara botón Autocompletar (o Ctrl+Space por evento de teclado con control? El arnés `SelfTest` `key` solo envía texto simple sin Ctrl — por eso el botón toolbar se prueba con clic y `ac-pick` por teclado Enter en el panel). También test de teclado ↑/↓ en el panel.

---

## Lote C — Fijar columna y filtro por valores (C1 restante + filtro Excel)
Plan: `docs/superpowers/plans/2026-12-31-grid-pin-and-value-filter.md`

### C1. Fijar columnas (`pinned`) persistidas por nombre
- `src/column_layouts.h/.cpp`:
  - `ColumnLayout` añade `std::vector<std::string> pinned;` (nombres; máximo práctico sin tope artificial pero `resolve_layout` los ordena primero en orden natural).
  - `ColumnView` añade `std::vector<bool> pinned;` (indexado por índice real de columna, tamaño = `columns.size()`).
  - `resolve_layout`: fija `pinned[k]` para nombres de `layout.pinned` que existan y no estén ocultos tras aplicar hidden; las columnas fijadas nunca pueden quedar ocultas (forzar `hidden[k] = false` para fijadas y recalcular `visible`). `view.order` coloca todas las columnas fijadas primero (en orden natural de índices, ignorando un `order` guardado que las mezclara) y luego el resto según `layout.order`/orden natural. `layout_from_view` guarda `pinned` por nombre y `order` tal cual (que ya tiene fijadas delante). Mantener reglas actuales: nunca todas ocultas.
  - Persistencia JSON en `ColumnLayouts::load/save` incluye clave `"pinned"` (por defecto `[]` si ausente).
- `types.slint` `ColumnUi` añade `pinned: bool` (default false en construcciones existentes); `ColumnCfgUi` añade `pinned: bool`.
- C++ `Controller`:
  - `col_x(ci)`: ancho total de columnas fijadas visibles (`pinned_width()`); para columna no fijada posición horizontal de scroll content = `pinned_width() + suma anchos de no fijadas que la preceden en view_.order` — y para fijada, `x` acumulativo entre fijadas (el overlay usa `x` directo). En `refresh_columns`/`refresh_col` incluir `u.pinned` e `u.x` relativo dentro del área desplazable para no fijadas (`u.x` ya no incluye `pinned_width` para no fijadas si el contenedor no fijado se desplaza con offset adicional? Ver abajo diseño Slint).
- Renderizado en `ui/grid.slint` con dos capas sin duplicar estado:
  - Capa desplazable existente (`Flickable` con `hs.pos`): muestra solo `!col.pinned` en cabecera, fila de filtros y celdas. Sus posiciones `col.x` (en C++ para no fijadas) empiezan en `0` relativo al origen de la capa desplazable; el contenedor desplazable tiene `padding-left`? Mejor: dentro del contenedor desplazable, `x` de cada columna no fijada es `pinned_w + x_nonpinned` (en píxeles lógicos C++ ya lo devuelve incluyendo `pinned_w`), y el overlay fijo pintado encima tapa exactamente los `pinned_w` iniciales. `Backend.content-width` = `total` (ancho total de todas las columnas visibles). Así la capa desplazable no cambia de estructura ni de scroll y el overlay solo pinta columnas fijadas encima.
  - Overlay fijo (`Rectangle` hijo directo del área de cuadrícula fuera del `Flickable`, `x: GridMetrics.gutter; width: Backend.pinned-width; height: header + filter + listView.height`, `clip: true`, fondo `Theme.surface`, borde derecho de acento tenue) pintado para `for col[ci] in Backend.columns` **solo** si `col.pinned` (filtro con `visible: col.pinned`, posiciones `x` usando un `x-pinned` o reutilizando cálculo simple en Slint acumulado? Para evitar acumulación en Slint: C++ añade a `ColumnUi` `x` para el área desplazable y `px` para overlay fijo? Añadir `px: length` en `ColumnUi` para posición dentro del overlay fijo evita todo cálculo repetido). Reutiliza los mismos callbacks (`sort-clicked`, `filter-edited`, `filter-accepted`, `cell-clicked`, `column-resized`) para que selección/edición/filtro funcionan idéntico. Al seleccionar una celda fijada `Backend.sel-col` ya es índice real `ci` — consistente. La fila de cabecera de números de fila (gutter izquierdo) permanece igual en capa desplazable.
  - También un checkbox o `Btn` «Fijar» por fila en `ColumnsDialog` (`ColumnCfgUi.pinned` + callback `Backend.colcfg-pin(int)` que alterna `view_.pinned[k]` y llama `ensure_view`/`apply` ajustando `order` para colocar fijadas delante de no fijadas y `store_view()`/`layouts_.save()`).

### C2. Filtro por valores con casillas (usa `distinct_values`)
- Motor puro `src/core/value_filter.h/.cpp` en `dbpro_core`:
  `FilterGroup make_value_filter(const std::string &column, const std::vector<Value> &vals, const std::vector<bool> &checked);`
  - Si todos `checked` (y `vals` no vacío) -> devuelve `FilterGroup{}` vacío (sin filtro, evita listas `IN` innecesarias de 200 valores).
  - Si ninguno seleccionado -> `Condition{column, Op::In, {}}`? `In` con `values` vacíos tiene `well_formed() == false` (`arity = -1` exige no vacío); por eso UI deshabilita Aplicar con 0 marcados (`vf-can-apply`). En función pura, 0 seleccionados devuelve grupo con condición `Equals` sobre imposible? NO: contrato de función = devuelve `FilterGroup` con un grupo `logic=Or` vacío? Mejor contrato explícito: para 0 seleccionados devuelve condición `Condition{column, Op::In, { Value::null() }}`? Eso sería `IS NULL` (incorrecto). Simplemente documentar precondición `count(checked, true) >= 1` y en tests/UI garantizarla (`vf_can_apply` false si 0 marcados; si `vals` vacío el diálogo no permite aplicar). Para selección parcial con 1+ valores: condiciones `In` con no-nulls y `IsNull` si null marcado: si ambos -> `FilterGroup` con `logic = Logic::Or` y dos subgrupos `groups` (cada subgrupo `logic = And`, `conds = { ... }`) para que `group_sql` envuelva en paréntesis y haga `((col IN (...)) OR (col IS NULL))`; si solo no-nulls -> un único `Condition{col, Op::In, non_nulls}` (hasta 1000; limitar valores a ≤ 1000 por `distinct` cap 200 por defecto — UI permite elegir límite 200/500 y respeta ≤1000). Para `NotIn` no aplica (checkbox selecciona los que SÍ deben verse).
- Integración con `filters_` (`Controller`):
  - Nuevo miembro `std::map<int, FilterGroup> value_filters_;` (por índice real de columna `ci`, igual que `filters_`).
  - `TabState` guarda `value_filters` también para pestañas independientes (`save_tab`/`restore_tab`).
  - `evaluate_filters()` al construir `FilterGroup g`: tras añadir condiciones de cajas de texto (para columnas SIN filtro de valores activo), inserta `g.groups.push_back(vf_group)` para cada `value_filters_` activo. Para una columna con filtro de valores activo, su caja de texto se deshabilita o muestra resumen `N valores` y no parsea texto libre (`ColFilter` añade `int value_count = -1` — cuando `>= 0` indica filtro de valores y `evaluate_filters` no llama `make_condition` sobre `f.text` para esa columna). `applied_filter_count_` incluye cada filtro de valores activo como 1. `clear_filters()` y cambio de tabla reinician `value_filters_`.
  - Diálogo nuevo `ValueFilterDialog` (`ui/dialogs.slint`, `Modal`) con:
    - `vf-open` (`Backend.vf_open`), `vf-col` (índice real de columna abierto, para pruebas), `vf-title`, `vf-search` (in-out string), `vf-loading` (bool), `vf-selected-count` (int), `vf-can-apply` (bool), `vf-truncated` (bool, cuando `distinct` devolvió `limit` valores puede haber más -> aviso i18n), modelo `vf-model` de `ValueItemUi { label: string, selected: bool, is-null: bool }`.
    - Callbacks: `vf-open-clicked(int)` (abre para columna `ci`), `vf-search-changed(string)` (debounce 350 ms `vf_timer_` con `slint_safe` -> worker `distinct_values` con `DistinctRequest.search` y `limit=200`), `vf-toggle(int)` (invierte selección de fila visible y actualiza conteos), `vf-select-all(bool)` (selecciona/deselecciona todas las filas cargadas), `vf-apply()` (construye `FilterGroup` con `make_value_filter` y valores **originales `Value`** de las filas marcadas — mantener en C++ `std::vector<Value> vf_values_;` paralelo a filas para no convertir número/bool desde texto display — ¡clave para tipos numéricos y fechas! — actualiza `value_filters_[ci]`, pone `filters_[ci]` resumen, `vf_open` false, `req_.offset = 0`, `apply_filters(true)` o `load_page(false)` respetando `changes_` igual que `filter_accepted`), `vf-close()`.
    - Carga inicial al abrir: `vf_values_.clear()`, worker `distinct_values` con `search` inicial `""` y `Deadline(tok, query_timeout)`; conserva selección previa si la columna ya tenía un `value_filters_`? Mantener simple y predecible: al abrir parte de seleccionar TODOS los valores devueltos (excepto si ya existe `value_filters_[ci]` — reconstruir selección comparando `Value` contra valores del grupo `In` previo para pre-marcar los que siguen elegidos — añade pequeño helper puro `std::vector<bool> initial_value_checks(const FilterGroup *prev, const std::vector<Value> &vals)` unit-testeable que pre-marca los valores incluidos en `In` previo o `false` para los que no). Al cambiar búsqueda conservar `vf_checked_state`? Para evitar confusión de selecciones ocultas: al aplicar se aplican solo las filas actualmente marcadas (visibles) o si búsqueda filtrada mantiene todas? Regla explícita documentada en UI: «Se aplicarán los valores marcados que ves en la lista; usa búsqueda para acotar y vuelve a seleccionar» — más simple: al cambiar búsqueda, los marcados anteriores que ya no aparecen SE CONSERVAN en un `std::vector<Value> vf_chosen_` acumulado (conjunto por igualdad de `Value::kind` + `s`/`i`), y contador `vf-selected-count` muestra total elegido global. Al aplicar usa `vf_chosen_`. `toggle` añade/quita `Value` de `vf_chosen_`. `select-all(true)` añade visibles; `select-all(false)` quita visibles. Eso evita perder selección al buscar — UX estándar de filtros Excel y fácil de testear con helper puro `toggle_value_choice` / `merge_visible_choices` en `value_filter.cpp`.

Verifiquemos `FilterGroup::count` y `well_formed` con `IsNull` (arity 0 -> `values` vacío -> `well_formed` true).

---

## Fuera de alcance (non-goals)
- No publicar GitHub Release 0.3.0 ni tag salvo petición expresa posterior (solo commits en local `main` verificados; push a `origin` solo tras confirmar).
- No implementar autocompletado con posición exacta de cursor en mitad de texto sin selección (Slint 1.19 no expone offset; la inserción sí ocurre en el cursor real mediante `paste()`, pero el prefijo inicial solo proviene de selección o filtro escrito en el popup — documentado en UI).
- No cambiar `vcpkg.json` dependencias ni motor `Dialect` para MongoDB SQL.
- No modificar ni compilar conectores que no podamos compilar localmente (aquí ya están las 5 librerías en `vcpkg_installed`, así que los 5 drivers se compilan completos de verdad).
