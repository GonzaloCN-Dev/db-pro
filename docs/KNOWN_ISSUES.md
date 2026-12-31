# KNOWN ISSUES — límites conocidos verificados

Última actualización: 2026-12-31. Para lo que sí funciona y su evidencia ver `docs/PROGRESS.md`.

## Cierres y estabilidad
- El cierre de golpe sin diálogo reproducido en el bucle de Slint (excepciones C++ desde `Timer`, `Callback` y `invoke_from_event_loop` hacia Rust) queda contenido y registrado localmente sin datos sensibles; cubierto por el autotest visual `stability`. No se ha podido reproducir ni descartar ninguna causa distinta específica del servidor SQL Server remoto donde el usuario lo observó originalmente (no hay instancia SQL Server disponible en el equipo).
- Los paneles Rust internos de Slint (p. ej. un fallo de GPU/driver del sistema o un fallo fatal de un driver ODBC/libpq C dentro de la propia librería nativa) siguen pudiendo matar el proceso sin excepción C++: esos eventos quedan reflejados por la marca de sesión (`previous-session abnormal-exit`) si no son aborts rápidos con borrado total del proceso.

## Motores y conectores
- SQL Server: la DLL del driver se compila contra `odbc32` de Windows, pero no hay servidor SQL Server instalado para probar consultas, cancelación, monitor ni TLS contra uno real.
- MySQL/MariaDB: existe un servicio de XAMPP en 3306; las pruebas destructivas nunca se ejecutan contra él. Los 5 drivers DLL compilan y enlazan en este build completo; DuckDB 1.5.6 pasa 91/91 integración local y los tests unitarios ejercitan la carga del DLL real de MySQL y su checksum, pero en este pase no se ejecutaron suites contra servidores PostgreSQL/MySQL/MongoDB reales.
- Límites de conexión por perfil (`connect_timeout`): implementado en 0.3.0 (1–120 s) para MySQL/MariaDB, PostgreSQL, SQL Server y MongoDB; pendiente solo la verificación contra servidores reales.

## Seguridad y distribución
- Instalador y EXE siguen sin firma Authenticode (no hay certificado de firma disponible en el equipo).
- La actualización de extremo a extremo desde GitHub Releases reales no se ejecuta aquí (no hay release posterior publicada para probar contra esta copia).

## Límites específicos de 0.3.0
- Autocompletado SQL: la inserción ocurre en el cursor real del editor (`TextInput.paste()`), pero como Slint 1.19 no expone el offset de cursor, el prefijo inicial solo proviene de texto seleccionado o del campo de filtro del popup (no deduce automáticamente la letra que hay justo detrás del cursor sin seleccionarla). Las sugerencias de tablas/columnas usan metadatos ya cargados en árbol y pestañas abiertas (no consultan todo el esquema en segundo plano).
- Filtro por valores: cuando hay más de 200 valores distintos se muestran los primeros 200 y aviso; los valores marcados en una búsqueda previa se conservan al cambiar la búsqueda (contador «Seleccionados»). Aplicar con 0 marcados está deshabilitado. Combinar filtros por valores de varias columnas con filtros de texto funciona vía `FilterGroup` AND/OR; las pestañas guardan sus `value_filters` en memoria (no persisten en disco al cerrar la app).
- Los `connect_timeout` de los drivers cliente están compilados pero no se han ejecutado contra servidores reales lentos/caídos de MySQL/PostgreSQL/MongoDB/SQL Server en este entorno.

## Nota sobre codificación
- Los archivos del repo son UTF-8 válidos; algunas herramientas/consolas de PowerShell muestran acentos con mojibake por la página de códigos de la consola. El mojibake corregido en esta pasada era real en disco y estaba verificado byte a byte (7 literales en `app.cpp` y 2 en `dialogs.slint`).
