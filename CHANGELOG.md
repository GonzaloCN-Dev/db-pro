# Changelog

## 0.3.0
- Tiempo límite de conexión configurable por perfil (`connect_timeout`, 1–120 s, por defecto 10 s) en el diálogo de conexión y persistido en `connections.json`. Aplicado en MySQL/MariaDB (`MYSQL_OPT_CONNECT_TIMEOUT` + timeouts de lectura/escritura), PostgreSQL (`connect_timeout` y `tcp_user_timeout`), SQL Server (`SQL_ATTR_LOGIN_TIMEOUT`) y MongoDB (`connectTimeoutMS`/`serverSelectionTimeoutMS`).
- Botón «Drivers» en Ajustes para descargar y actualizar de una vez todos los drivers guardados en la carpeta del usuario que estén obsoletos o sean incompatibles (no toca drivers al día ni ausentes).
- Botón «Informe» en Ajustes que copia al portapapeles un informe de diagnóstico sin datos sensibles: versión, ABI, estado de drivers y líneas permitidas de `crashes.log` (lista blanca y filtro anti SQL/contraseñas).
- Errores con acción recomendada (`ErrKind`): mensajes claros según el tipo de fallo con botones para reconectar, reintentar carga, recargar tras un conflicto (pasando siempre por la guarda de cambios sin guardar) o abrir ajustes de tiempo límite. Botón de acción también en la barra del editor SQL.
- «Acerca de» incluye un botón «Novedades de esta versión» que despliega las notas de la versión instalada integradas en el binario.
- Autocompletado SQL (`Ctrl+Espacio` o botón «Autocompletar» en el editor SQL): filtra tablas/columnas ya cargadas en la sesión más palabras clave y funciones SQL; inserta en el cursor real del editor (o reemplaza selección) usando el portapapeles de forma transitoria y restaurándolo; el prefijo inicial sale de la selección o del filtro del popup porque Slint 1.19 no expone el offset del cursor. MongoDB sugiere campos sin keywords SQL.
- Cuadrícula: fijar/anclar columnas desde el diálogo «Columnas», con overlay fijo a la izquierda que no se desplaza horizontalmente; el diseño se guarda por nombre de columna.
- Cuadrícula: filtro por valores con casillas mediante un botón desplegable junto a cada filtro (`distinct_values` en servidor, búsqueda con debounce, selección acumulada entre búsquedas, valores `NULL` y condiciones `IN` tipadas por chunks de ≤1000 valores sin concatenar SQL).
- `DBPRO_DRIVER_ABI` sube a **4** (nuevo campo `connect_timeout` en `DbproConnectParams`); versión de aplicación **0.3.0**.
- Endurecimiento tras revisión independiente: Reconectar reintenta exactamente el perfil que falló (no el perfil anterior activo ni nulo); informe de diagnóstico valida la gramática exacta de cada línea sin tokens extra; Aplicar sin tocar selección en filtro de valores no genera filtro y reabrir conserva todos los valores elegidos previos aunque superen la página de 200; filas ancladas sincronizadas verticalmente con la cuadrícula y gutter de números fijo; carga de perfiles tolerante a `connect_timeout` con tipo JSON incorrecto y a perfiles corruptos individuales sin perder hermanos ni ajustes; guarda de cambios sin guardar y bloqueo de atajos de cuadrícula mientras el diálogo de valores está abierto. 146 pruebas unitarias y 15 autotests UI.

## 0.2.9
- Versión subida de 0.2.8 a **0.2.9** y `DBPRO_DRIVER_ABI` de 2 a **3**: la distribución en memoria de `CancelToken` cambia y cruza la frontera entre el EXE y las DLL de drivers. Impide que un EXE 0.2.9 cargue DLL de drivers antiguas etiquetadas también como 0.2.8. Las DLL de drivers de esta versión deben usarse junto al EXE de esta versión.
- Corrección del cierre de golpe sin diálogo tras conectar: las excepciones C++ que salían de callbacks de Slint (`on_*`), temporizadores o `post()` cruzaban al código Rust de Slint y terminaban el proceso al instante (reproducido con salida `0xE06D7363`, sin diálogo). Todos esos límites pasan ahora por un escudo `slint_safe` que registra solo la etiqueta del punto y el tipo de excepción, nunca el mensaje del servidor, SQL ni credenciales.
- Se impide publicar tareas en el bucle de eventos de Slint después de que se haya cerrado (`post` protegido con bandera atómica), y las excepciones no previstas de hilos de trabajo ya no se descartan en silencio.
- Carrera de cancelación resuelta en `CancelToken`: `clear_hook` espera a que termine cualquier hook en curso y los hooks no se ejecutan concurrentemente. `Deadline` une su hilo en el destructor en lugar de dejar hilos separados reteniendo el token. Esto elimina riesgos de uso tras liberación sobre handles de SQLite y DuckDB.
- SQLite y DuckDB lanzan ahora `ErrKind::Connection` («conexión cerrada») en lugar de ejecutar SQL con handle nulo si se usan tras `close()`. `ChangeSet::current` y el monitor protegen índices fuera de rango.
- Cierre de conexiones fuera del hilo de interfaz (`close_async`) también en resultados de conexión/reconexión obsoletos; red de seguridad en `main()` que no marca como limpia una sesión que escapó del bucle de eventos.
- Diagnóstico local: `crashes.log` ya no suprime todos los registros posteriores al primero, escribe cada línea completa en una sola operación atómica, rota a `crashes.prev.log` por encima de 512 KiB y anota salida limpia al cerrar.
- Textos corruptos (mojibake) corregidos en interfaz: `Español`, puntos suspensivos (`…`), raya (`—`) y separadores (`·`, `×`).
- Instancia única más robusta: una segunda apertura espera brevemente a que exista la ventana de la primera y la trae al primer plano; el mutex se cierra siempre. Escritura atómica de `installed.json` de drivers.
- Compilación: se puede usar un SDK precompilado de Slint 1.19.x sin compilar Rust; opción `DBPRO_BUILD_EXTRA_DRIVERS` (por defecto activada); el driver de SQL Server (solo ODBC de Windows) se compila siempre; eliminada dependencia `hiredis` no usada de `vcpkg.json`.
- Revisión de concurrencia adicional: `cancel()` ya no espera detrás de un hook de cancelación lento (p. ej. red caída en hilo `Deadline`) ni ejecuta el hook dos veces desde la interfaz; `set_hook` se serializa con `clear_hook`; `post()` usa mutex para cerrar la ventana TOCTOU con la salida del bucle; `run()` siempre ejecuta `shutdown()` aunque `ui_->run()` lanzara una excepción; el handle de log es atómico y no se cierra en reinstalaciones para que los manejadores SEH nunca escriban en un handle cerrado (`FILE_SHARE_DELETE` permite rotar el log entre instancias).
- 128 pruebas unitarias (incluye carreras de cancelación, plazos, escudo de excepciones y SQLite tras cerrar) y nuevo autotest visual `stability` que inyecta fallos en el bucle real de Slint.

## 0.2.8
- Diagnóstico de cierres ampliado: además de excepciones y terminate, ahora se registran abort(), parámetros inválidos, llamadas virtuales puras y desbordamiento de pila (se reserva espacio para poder escribir).
- Marca de sesión: si la sesión anterior no terminó limpiamente (fallo rápido, panic de Rust, proceso matado), el siguiente arranque lo anota en logs\crashes.log con la versión y la fase en que iba. Solo versión y fase; sin SQL ni credenciales.
- 117 pruebas unitarias.

## 0.2.7
- Cuadrícula: ocultar y reordenar columnas desde el botón «Columnas»; el diseño se guarda por conexión y tabla, por nombre de columna. No se puede ocultar la última columna visible ni una con filtro activo.
- Copiar como TSV, CSV, JSON o INSERT (fila seleccionada o página), con las columnas visibles y el entrecomillado del motor; límite de 8 MB.
- Pegar filas desde una hoja de cálculo: se validan todas las celdas antes de tocar nada, con vista previa; se añaden como filas nuevas pendientes de guardar (máx. 2000 filas, 4 MB).
- Filtros guardados con nombre por conexión y tabla (solo el estado de las cajas, nunca SQL; máx. 30).
- 115 pruebas unitarias y 9 autotests visuales (solo SQLite). Fijar la primera columna no está hecho.

## 0.2.6
- Historial de consultas SQL con búsqueda y favoritas; solo guarda el texto de consultas correctas y omite las que mencionan contraseñas o tokens.
- Ejecutar solo el texto seleccionado (F5, Ctrl+Intro o Ejecutar).
- Pestañas de consulta con texto y resultado propios.
- 96 pruebas unitarias y 6 autotests visuales.
## 0.2.5
- Nuevo ajuste «Tiempo límite de consultas» (sin límite, 30 s, 1, 5 o 10 min) para el editor SQL y la carga de páginas. Al cumplirse se detiene la consulta y se avisa de que el servidor puede seguir terminando el trabajo.
- Reconexión automática con esperas crecientes (1, 2, 4, 8 y 16 s) tras perder la conexión. Los cambios sin guardar se conservan y un guardado interrumpido nunca se repite solo.
- La actualización verifica el SHA-256 y borra el instalador si no coincide; nuevas pruebas de descarga solo desde el repositorio oficial por HTTPS.
- Prueba aislada de actualización de extremo a extremo (`tests/updater/run-update-test.ps1`): 0.2.3 → 0.2.4 con la app abierta, reapertura, datos intactos y desinstalación limpia.
- 88 pruebas unitarias.

## 0.2.4
- La vista Rendimiento aprovecha todo el ancho de la ventana y sus filas de procesos son más altas para facilitar la lectura.
- El editor SQL permite copiar su resultado al portapapeles como TSV, además de exportarlo.
- Los tokens de cancelación ya solicitados se respetan antes de iniciar operaciones de lectura/streaming en SQLite, DuckDB, PostgreSQL, MySQL/MariaDB, MongoDB y SQL Server.
- SQLite prueba que las operaciones precanceladas no devuelven ni modifican datos; DuckDB 1.5.6 pasa 91/91 pruebas de integración local, incluida cancelación real.

## 0.2.3
- El nombre del autor y los derechos de autor quedan visibles permanentemente en la barra inferior y destacados en «Acerca de»: «Derechos de autor © 2026 Gonzalo Cruz Núñez».

## 0.2.2
- Monitor con búsqueda de sesiones, filtro «solo bloqueadas», orden por columnas y mensajes orientativos para permisos de monitorización.
- Actividad local real para SQLite (memoria de caché y contadores) y DuckDB (memoria del motor/almacenamiento temporal); no muestra sesiones ni ofrece terminación para estos motores.
- Autotest UI con aserciones y espera por estado: perfiles temporales, pestañas sucias, ajustes, errores de conexión y monitor local.
- Instalador con reserva de espacio adicional y estimación documentada del espacio instalado; probada la actualización silenciosa 0.2.0 → 0.2.2 en una carpeta temporal.
- Paquete portable ZIP evaluado y probado en carpeta temporal. Los perfiles/ajustes son locales al paquete; contraseñas siguen en Windows Credential Manager y no viajan con él.
- Firma Authenticode condicional; no se encontró certificado de firma disponible en el entorno, por lo que el instalador se publica sin firmar.
- 76 tests unitarios pasan; DuckDB 91/91 en prueba de integración local.

## 0.2.1
- Evita destruir el controlador mientras quedan tareas de conectores en curso al cerrar la aplicación; la salida espera a que terminen.
- Diagnóstico local de cierres: código de excepción, módulo y fase, sin SQL, nombres de servidor ni credenciales; acceso a los registros desde Ajustes.
- Diálogo «Acerca de» con copyright y enlace al repositorio.
- Preferencia persistente de filas por página.
- Guardado/descartado explícito de cambios pendientes al cerrar pestañas o cambiar de conexión.
- 71 tests unitarios pasan. El cierre reportado con SQL Server remoto no se ha podido reproducir ni atribuir a una causa concreta.

## 0.2.0
- Ajustes persistentes para tema, idioma, actualizaciones opcionales e intervalo del monitor.
- Comprobación y descarga de actualizaciones desde GitHub Releases; verificación SHA-256 e instalación silenciosa con relanzamiento.
- Varias tablas en pestañas, con filtros, orden, página y cambios pendientes independientes.
- Vista de rendimiento en vivo para PostgreSQL, MySQL/MariaDB, MongoDB y SQL Server; muestra las capacidades disponibles y requiere confirmación para terminar sesiones.
- Driver DuckDB probado contra DuckDB 1.5.6 (88 comprobaciones).
- Suite 0.2.0: 67 tests unitarios. Las funciones nuevas de monitor y actualización aún no se han probado end-to-end contra servidores reales ni con una actualización publicada.

## 0.1.0
- Núcleo, interfaz Slint, cuadrícula de datos editable con filtros y ordenación en servidor, exportación en streaming.
- SQLite integrado. Drivers opcionales: MySQL/MariaDB, PostgreSQL, MongoDB (probados contra servidores reales desechables) y SQL Server (compilado, sin probar contra un servidor).
- Motores compatibles (YugabyteDB, TiDB, EDB, CrateDB, ...) como experimentales sobre los drivers existentes.
- Instalador con un componente por driver; drivers descargables con verificación SHA-256.
