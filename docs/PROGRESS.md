# PROGRESS — qué funciona de verdad

Última actualización: 2026-11-25. Solo se anota lo que se ha ejecutado y comprobado.

## Verificado
| Área | Evidencia |
|---|---|
| Núcleo (valores, filtros tipados, generador SQL de 4 dialectos, ChangeSet, exportadores, store, seguridad SQL) | 52 tests automáticos pasan (`build\dbpro_tests.exe`) |
| Conector SQLite | tests contra ficheros temporales |
| Drivers opcionales (DLL por motor) | 6 tests: SHA-256, driver ausente, DLL ajena sin checksum rechazada, checksum incorrecto rechazado, driver real carga y devuelve error de conexión claro. UI: el diálogo muestra «driver por descargar» y el botón de instalar; la descarga devuelve el error 404 esperado porque aún no hay release |
| Compilación | `DbPro.exe` enlaza (MSVC, Slint 1.19.0, backend `winit-software`) |
| Arranque | ~30 MB de RAM en reposo (medido con WorkingSet, sin carga) |
| Abrir tabla de 70.000 filas | muestra 100 filas, total «desconocido» hasta pulsar *Contar* |
| Filtro por columna en servidor | `country ~ Chile` y `email ~ user6` combinados; *Contar* da 1.569, igual que una consulta independiente (`dbpro_sqlq`) |
| Limpiar filtros, orden remoto | comprobado con capturas |
| Editar celda → Guardar | diálogo con el SQL exacto (`UPDATE … WHERE id=2 AND name='Customer 2'`); tras aplicar, la base contiene el cambio y solo esa fila cambió (verificado con `dbpro_sqlq`) |
| Exportar todo lo filtrado (CSV) | 10.000 filas, todas con `country=Chile`, igual que el recuento independiente; BOM UTF-8; sin inyección de fórmulas |

| Instalador (Inno Setup, como Rclone Lite) | `installer\build-installer.ps1` genera `dist\DbPro-Setup-0.1.0.exe` (9,7 MB). Probado: instalación silenciosa en carpeta temporal, archivos y registro correctos, la app instalada arranca y detecta el driver de `drivers\` sin descargar, desinstalación limpia (carpeta, registro y acceso directo). No probado: instalación en el Program Files con permisos de administrador, ni actualizar sobre una versión anterior |
| Usabilidad UI | `tests\ui\run-selftests.ps1`: core, persistencia de ajustes y error de conexión pasan en perfiles/SQLite temporales. Comprueba pestañas sucias y descarte, cambio de tamaño de página, Acerca de, monitor local y persistencia tras reiniciar. |
| Monitor más espacioso | En la vista Rendimiento se oculta el explorador lateral y se amplían las filas a 34 px. La actividad local SQLite se verificó visualmente; queda pendiente comprobar la tabla de procesos con un servidor real. |
| Cancelación SQLite | Las pruebas verifican que SQL, recuento, valores distintos y exportación por lotes respetan un token ya cancelado; también se prueba la cancelación durante la entrega de un lote. Esto no demuestra cancelación ni tiempos de espera para otros motores. |
| Cancelación en drivers | PostgreSQL, MySQL/MariaDB, MongoDB, DuckDB y SQL Server comprueban un token ya cancelado antes de iniciar operaciones de lectura/streaming. La compilación verifica esas rutas; la cancelación real contra servidor solo está verificada localmente en SQLite y DuckDB. |
| Editor SQL | Puede copiar el resultado visible como TSV con encabezados, para pegarlo en una hoja de cálculo sin ejecutar una consulta adicional. |
| Updater | Compilación y 3 tests unitarios (comparación de versiones, validación de release/checksum/URL, vector SHA-256). El flujo real de descarga, instalación y relanzamiento no se ha ejecutado. |
| Monitor | Búsqueda, solo bloqueadas, orden asc/desc con desempate estable por ID y selección por identidad. 4 tests de modelo para filtro/orden/nulos. La tabla de sesiones no se verificó contra servidor real. |
| Actividad local | SQLite expone uso de caché/esquema/statement y contadores `sqlite3_db_status`; DuckDB expone memoria y almacenamiento temporal vía `duckdb_memory()`. No se inventan sesiones ni se permite terminar sesiones locales. |
| Suite | `build\dbpro_tests.exe`: **79 tests, 0 fallidos**. DuckDB 1.5.6: **91/91** integración local. |
| Diagnóstico de cierres | Formateo privacy-safe, fase thread-local y sanitización del nombre de módulo cubiertos por tests. Reproducción visual en SQLite temporal: conectar y abrir tabla sin cierre. El cierre remoto SQL Server reportado no se pudo reproducir; no se considera resuelto. |
| Acerca de y ajustes | Autotest visual: «Derechos de autor © 2026 Gonzalo Cruz Núñez» visible permanentemente en la barra inferior y destacado en Acerca de; controles de tamaño de página, idioma, tema e intervalo visibles. |
| Pestañas | Guardar/descartar explícito en cierre de pestaña. El autotest verifica dirty guard, descarte y cierre; no automatiza todavía el guardado efectivo ni cancelar. |
| Artefactos 0.2.0 | Build MSVC, instalador Inno Setup y paquete de 5 drivers con `drivers.json` generados; checksum SHA-256 del instalador. Instalación silenciosa y actualización end-to-end aún no verificadas. |
| Instalador/actualización 0.2.2 | Instalación 0.2.0 y actualización silenciosa 0.2.2 sobre la misma carpeta temporal; versión del EXE cambia correctamente y una carpeta de datos de usuario separada permanece intacta. El instalador reserva 50 MiB adicionales y el archivo `*-space.txt` informa ≈111 MiB para el paquete actual. |
| Tiempo límite de consultas (0.2.5) | `Deadline` expira el token de cancelación y reutiliza el gancho de cada conector. Probado con SQLite (consulta recursiva detenida a 1 s, conexión reutilizable, sin disparo tras terminar). Sin verificar contra PostgreSQL, MySQL/MariaDB, MongoDB ni SQL Server. Falta el tiempo límite de conexión por perfil. |
| Reconexión automática (0.2.5) | Esperas 1/2/4/8/16 s, 5 intentos; solo ante `ErrKind::Connection`; conserva cambios pendientes y no repite guardados. Probadas la política y la detección con una conexión SQLite cerrada; la reconexión en la interfaz no tiene autotest ni se probó con caídas reales de servidor. |
| Actualizador (0.2.5) | `verify_file` borra el instalador si el SHA-256 no coincide; la descarga rechaza hosts ajenos, HTTP y otros repositorios (pruebas unitarias). `tests/updater/run-update-test.ps1`: 0.2.3 → 0.2.4 con la app abierta, reapertura, datos intactos, desinstalación limpia. No se descargó de GitHub real (no hay release posterior) ni se probó la ruta Program Files. |
| Portable 0.2.2 | ZIP extraído en carpeta temporal; launcher `DbPro-Portable.cmd` inicia la app, conecta a SQLite de la carpeta `data` y abre tabla (autotest PASS). Contraseñas no portables: Credential Manager sigue ligado al usuario Windows. |
| Firma | No se encontró certificado Authenticode válido en CurrentUser/LocalMachine ni `signtool` en PATH. El script de firma verifica certificado/chain/firma; artefacto actual no firmado. |
| Historial, selección y pestañas SQL (0.2.6) | Autotests `sql-history`, `sql-selection` y `sql-tabs` con SQLite. Autocompletado no implementado: Slint 1.19 no expone cursor ni selección. Sin verificar: atajos de la selección, borrado desde UI. |
| Columnas, copiar/pegar y filtros guardados (0.2.7) | Pruebas unitarias del diseño de columnas, formatos de copia, lectura/validación del pegado y filtros guardados; autotests `columns`, `clipboard` y `saved-filters` con SQLite. **115 tests, 0 fallidos.** Sin verificar: fijar primera columna (no hecho), persistencia tras reiniciar, edición con columnas reordenadas, pegado confirmado y guardado en servidor, Excel real, servidores reales. |
| 0.3.0: revisión final aplicada (2026-12-31) | Revisión independiente del rango 0.3.0: 0 críticos y 6 importantes + menores de seguridad re-gravados, todos corregidos con TDD (RED visto antes de cada corrección): Reconectar reintenta el perfil realmente intentado (autotest `reconnect-target` que en rojo conectó al perfil A equivocado y ahora pasa, y `connection-error` reintenta con `profile_` vacío); informe de diagnóstico valida gramática completa anclada sin tokens extra; Aplicar en diálogo de valores recién abierto sin tocar nada no crea filtro IN y reabrir conserva elección previa completa aunque >200 valores; overlay de columnas ancladas sincroniza `content-y` con la lista principal y cubre gutter fijo izquierdo (autotest no vacuo `main-grid-scrolled`+`rows-in-sync`+`overlay-covers-gutter`); JSON `connect_timeout` con tipo incorrecto no aborta carga de perfiles hermanos ni ajustes; guarda de cambios sin guardar y aislamiento de teclado en diálogo de valores; guard de generación `cg` en errores de guardado; keywords de SQL completas sin `CURRENT_TIMESTAMP(`. Suite final: **146 tests unitarios, 15 autotests UI + persistencia, DuckDB 91/91**. |
| 0.3.0: timeouts, drivers, errores, autocompletado, pin y valores (2026-12-31) | Unidad: `connect_timeout` JSON default/clamp, `outdated_user_driver_ids` solo DLLs incompatibles presentes, informe de diagnóstico con lista blanca sin SQL/passwords, `err_advice`/`extract_version_notes`, `sql_completions` (quotes/dialectos/skip inválidos), `make_value_filter` (IN/IsNull/chunks >1000) y layout `pinned` por nombre. UI visual (14 escenarios + persistencia): incluye `about-notes` (texto de 0.3.0 en Acerca de y despliegue), `sql-autocomplete` (botón, flechas, filtrar `country`, Enter inserta `SELECT country` exacto en editor, Esc no modifica) y `pin-columns` y `value-filter` (elegir solo Chile -> 29 filas reales en SQLite servidor, reabrir preseleccionado, quitar filtro y Contar -> 200). `Ctrl+Space` handler compilado pero el autotest ejercita el botón de barra (el arnés de teclas no inyecta modificadores). Sin servidor real para probar los timeouts de red de MySQL/PG/Mongo/MSSQL. |
| Estabilidad Slint y cancelación (0.2.9, 2026-12-31) | Reproducido en vivo que lanzar excepciones desde `Timer`, `Callback` y `post()` de Slint mata `DbPro.exe` al instante con código `0xE06D7363` sin diálogo. Con `slint_safe` en todos los límites, el nuevo autotest `stability` inyecta fallos en los cuatro puntos y pasa con `ExitCode=0`, registros `caught-ui-exception` y `session-exit-clean`. Suite `dbpro_tests.exe`: **128 tests, 0 fallidos** (incluye carrera `CancelToken::clear_hook`, cancel no bloqueante ni duplicado con hook en vuelo, serialización `set_hook`/`clear_hook`, hilo `Deadline` unido, límites de `ChangeSet::current` y operaciones SQLite tras `close()` devolviendo `ErrKind::Connection`). Revisión por subagente independiente aplicada: mutex `post_mtx_` para TOCTOU en `post`, `try/catch` con `shutdown()` en `run()` y `shutdown()` sin lanzar, handle de log atómico no cerrado en reapertura. Los 8 autotests UI previos + persistencia pasan. Build completo verificado con SDK precompilado Slint 1.19.0 (`winit-software`) y vcpkg `x64-windows-static-md` completo: **los 5 drivers DLL compilan y enlazan**. `dbpro_tests.exe` pasa **128/128** incluyendo carga del DLL real de MySQL y verificación SHA-256 (no omitidos). Integración DuckDB 1.5.6 con `dbpro_itest` sobre archivo temporal: **91/91**. Los 8 autotests UI previos + persistencia + `stability` pasan con los 5 drivers en `build\drivers`. Sin servidor SQL Server para ejecutar integración MSSQL; PostgreSQL/MySQL/Mongo siguen sin integración de servidor en esta pasada. |

## Cómo se prueba la interfaz
`DBPRO_SELFTEST=<script>` activa `src/selftest.cpp`: inyecta clics/teclas en la ventana de Slint y guarda capturas de esa ventana (`shot`). No toca el escritorio real. Variables: `DBPRO_SELFTEST_OUT`, `DBPRO_SELFTEST_EXPORT` (ruta sin extensión, evita el diálogo nativo), `DBPRO_DATA_DIR` (perfiles aislados / modo portable).

## Sin verificar todavía
- Conflicto de edición concurrente en la UI (el test unitario del núcleo sí existe).
- Insertar / duplicar / eliminar filas, deshacer/rehacer en la UI.
- Editor SQL, importación, cancelar consulta/exportación, ventana con muchos datos (scroll horizontal con ratón real).
- Medidas de arranque en frío y de memoria con 70k filas cargadas (`docs/BENCHMARKS.md` pendiente).
- Monitor de sesiones, orden/filtros y permisos contra servidores PostgreSQL/MySQL/MariaDB/MongoDB/SQL Server reales; SQLite/DuckDB muestran métricas locales y no tienen sesiones de servidor.
- Descarga de una release y actualización/relanzamiento con el instalador en una instalación separada.
- Firma del instalador: requiere un certificado Authenticode de confianza con clave privada y cadena válida; no disponible aquí.
- La finalización real de tareas de drivers al cerrar se espera sin límite para evitar UAF; un conector bloqueado podría retrasar la salida. Se debe validar y mejorar con cancelación/timeouts por driver.

## Motores
| Motor | Estado |
|---|---|
| SQLite | Implementado. Probado con tests y UI sobre ficheros temporales. |
| MySQL / MariaDB | Integración **58/58** contra un MariaDB 10.4.32 real desechable (`tools/itest.cpp`). MySQL propiamente dicho sin probar. |
| PostgreSQL | Integración **59/59** contra PostgreSQL 17.5 real desechable. |
| MongoDB | Integración **61/61** contra MongoDB 8.0.9 standalone real desechable (	ools/itest_mongo.cpp). Sin probar: Atlas/SRV, auth, TLS, transacciones (réplica). |
| SQL Server | Compila; error de conexión comprobado. **Funcionalidad sin probar:** no hay servidor SQL Server. |
| YugabyteDB, EDB, Cloudberry, Greengage, Materialize, RisingWave, CrateDB, Kingbase, Fujitsu PG, Yellowbrick (driver PG); TiDB, OceanBase (driver MySQL); Babelfish (driver MSSQL) | Experimentales: solo reutilizan el driver compatible, sin probar contra sus servidores. |

La interfaz marca '(driver por descargar)' los motores cuyo driver no está instalado.
