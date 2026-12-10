# Changelog

Registro de cambios del firmware. Las entradas con cambios **funcionales** deben
acompañarse de una subida de `FW_VERSION` en `config.h` (ver [CLAUDE.md](CLAUDE.md)).

## [0.1.0] - 2026-12-10

- **Pulsos por varios canales (modo paralelo):** cuando el servidor manda un pulso con `plan` (por ejemplo `"F:1,D:1"`), la placa lo saca canal por canal, en el orden del plan. Los canales son C → GPIO 9, D → GPIO 10, E → GPIO 11 y F → GPIO 13. Los pulsos van de a uno, con el mismo ancho y la misma pausa de siempre, y nunca hay dos pines en alto a la vez. Así, un pago de $2.500 sale en 2 pulsos en vez de 25. Spec: `tecnovend/specs/003-multi-channel-pulses`.
- Los GPIO 9, 10 y 11 arrancan como salida en LOW. Sin `plan`, todo sigue igual que antes: todos los pulsos por el GPIO 13.
- Si un plan llega inválido (canal desconocido, o una suma que no da `count`), la placa no pulsa nada ni manda ACK. El pulso vence y el servidor devuelve el pago.
- **API (coordinar con el servidor):** `pending_pulses[]` puede traer el campo `plan` (texto) y la config trae `pulse_mode`. El servidor solo manda `plan` a placas con firmware ≥ 0.1.0. El firmware viejo no lo entiende: mandaría `count` pulsos por el GPIO 13.
- **FW Bump:** `FW_VERSION` pasa a `0.1.0`. Es una función nueva, así que sube la versión menor.

## [0.0.27] - 2026-12-07

- **Reinicio por falta de conexión a los 5 min (antes 30):** si la placa no recibe ninguna respuesta buena del servidor en 5 minutos, se reinicia (`NETWORK_STALE_REBOOT_MS` en `config.h`). Caso que lo motivó: OnFit Lomas de Zamora (ARD-00049) el 07/12 estuvo ~1 h sin cobrar y se recuperó en 9 s apenas se reinició.
- **Fix / Vuelta a la red guardada:** hasta 0.0.26, si la red del cliente fallaba dos intentos seguidos (~25 s), la placa pasaba a la red de instalación `VendPoint` y no volvía a la del cliente hasta reiniciarse. Ahora alterna: si la red de instalación tampoco está, vuelve a intentar la guardada.
- **Registro de cortes de conexión (`outage.*`):** desde 1 min sin respuesta buena se registra un corte: duración, tiempo con y sin WiFi, intentos de conexión WiFi (y cuántos a la red de instalación), reconexiones forzadas, pedidos fallidos por tipo (timeout, sin conexión, error del servidor), prueba de DNS antes de cada reconexión, peor señal y red. Los datos viven en RTC y sobreviven al reinicio por software.
- **API (coordinar con el servidor):** el heartbeat lleva un objeto nuevo opcional `outage` (`ended_by`: `recovered` | `reboot` | `reboot_other`, `duration_s`, `wifi_down_s`, `wifi_up_no_api_s`, `wifi_attempts`, `wifi_attempt_fails`, `wifi_default_attempts`, `wifi_reconnects`, `http_fails`, `http_timeouts`, `http_conn_fails`, `http_status_errors`, `last_http_code`, `dns_ok`, `dns_fail`, `min_rssi`, `ssid`). Va en el heartbeat de inicio si el corte terminó en reinicio, o en un heartbeat con `reason: "network_recovered"` si se recuperó sola. Servidores viejos lo ignoran.
- **FW Bump:** Se incrementó `FW_VERSION` en `config.h` a `0.0.27`.

## [0.0.26] - 2026-09-21

- **Telemetría y Diagnóstico de Pulsos:** Se incorporaron contadores y métricas en `status_log` (`skipped_pulses_busy`, `last_skipped_pulse_id`, `dedup_acks_resent`, `last_dedup_pulse_id`) para monitorear en la nube cuántos pulsos se omiten por máquina ocupada y cuántos reintentos se confirman por deduplicación.
- **FW Bump:** Se incrementó `FW_VERSION` en `config.h` a `0.0.26`.

## [0.0.25] - 2026-09-21

- **Deduplicación e Idempotencia de Pulsos (Memoria RAM):** Se implementó un buffer circular en memoria RAM de 128 posiciones (`MAX_RECENT_PULSES = 128`) para registrar los IDs de pulsos ejecutados. Si un pulso ya procesado vuelve a recibirse en un poll posterior (por reintento de red ante fallas al recibir el ACK en el servidor), la placa omite la activación del relé físico y reenvía directamente el ACK, evitando doble dispensación.
- **FW Bump:** Se incrementó `FW_VERSION` en `config.h` a `0.0.25`.

## [0.0.24] - 2026-08-20

- **API Base URL Update:** Se configuró `API_BASE_URL = "http://www.vendpoint.com.ar"` utilizando HTTP plano en puerto 80. Permite a las placas conectar a la infraestructura de Fly.io sin sobrecarga SSL y sin depender del proxy TCP rígido de Railway.
- **FW Bump:** Se incrementó `FW_VERSION` en `config.h` a `0.0.24`.

## [0.0.23] - 2026-08-10

- **Configuración Dinámica de Polling:** Soporte para frecuencia de polling dinámico enviada por el servidor API (`poll_interval_s` en los endpoints `/arduino/config` y `/arduino/poll`). La placa adapta el intervalo entre 1s y 60s en tiempo real.
- **FW Bump:** Se incrementó `FW_VERSION` en `config.h` a `0.0.23`.

## [0.0.22] - 2026-08-03

- **Fix / Socket Idle Timeout Recovery:** Se eliminó la llamada a `ESP.restart()` ante errores `-11`. Al ser HTTP plano sobre TCP Proxy, el cierre de conexión inactiva del servidor (timeout de 5s) retornaba `-11` y provocaba reinicios continuos. Ahora ante `code <= 0`, simplemente se ejecutan `keepAliveHttp.end()` y `keepAliveClient.stop()`, permitiendo reabrir un socket limpio en la siguiente consulta sin reiniciar la placa.
- **FW Bump:** Se incrementó `FW_VERSION` en `config.h` a `0.0.22`.

## [0.0.21] - 2026-08-03

- **Rendimiento Masivo / HTTP TCP Proxy (Sin SSL):** Se configuró `API_BASE_URL = "http://yamabiko.proxy.rlwy.net:58436"` aprovechando el TCP Proxy directo de Railway. Se migró de `WiFiClientSecure` a `WiFiClient` (TCP plano). Esto elimina la sobrecarga de cifrado SSL, reduce el tiempo de respuesta de 2.5s a 20ms, ahorra 35KB de RAM por consulta y elimina por completo los congelamientos de socket mbedTLS.
- **FW Bump:** Se incrementó `FW_VERSION` en `config.h` a `0.0.21`.

## [0.0.20] - 2026-08-03

- **Fix / Socket -11 Controlled Fast Reboot:** Al detectar un error de timeout `-11` (`HTTPC_ERROR_READ_TIMEOUT`), la placa ejecuta un `ESP.restart()` controlado de 1.5s. Esto limpia la memoria RAM, los descriptores lwIP y el contexto `mbedtls` al 100% a nivel hardware, evitando congelamientos de 30s del Task Watchdog.
- **Fix / Eliminar Parpadeo de Wi-Fi en Error -1:** Ante un error transitorio `code = -1`, la placa cierra el socket (`keepAliveClient.stop()`) sin apagar la interfaz Wi-Fi física, eliminando el parpadeo en rojo y los tiempos de reconexión innecesarios.
- **FW Bump:** Se incrementó `FW_VERSION` en `config.h` a `0.0.20`.

## [0.0.19] - 2026-08-03

- **Fix / Socket Cleanup & WiFi Recovery:** Se agregó `keepAliveClient.stop()` explícito en `executeHttpRequest()` cada vez que la petición retorna error (`code <= 0`), evitando que el socket SSL sucio de `mbedtls` congele la reconexión.
- **Fix / Socket -11 Timeout Recovery:** Al detectar error `-11` (`HTTPC_ERROR_READ_TIMEOUT`) o `-1`, se fuerza la recuperación del vínculo de red con `forceWifiReconnect()` antes del próximo poll.
- **Fix / Config Filter:** Se agregó filtrado de SSIDs placeholders (`user`, `string`, `ssid`, `placeholder`, `null`) traídos por `/arduino/config` para evitar sobrescribir las credenciales guardadas en NVS.
- **FW Bump:** Se incrementó `FW_VERSION` en `config.h` a `0.0.19`.

## [0.0.18] - 2026-08-03

- **Rendimiento / Red:** Se ajustó el intervalo de polling de 1000ms (1s) a 3000ms (3s) (`POLL_INTERVAL_MS = 3000`). Esto reduce el tráfico HTTPS en un 66%, elimina el encolamiento de sockets durante fluctuaciones de Wi-Fi/4G y le da espacio a la pila de red del ESP32 para procesar ACKs y liberar memoria RAM.
- **FW Bump:** Se incrementó `FW_VERSION` en `config.h` a `0.0.18`.

## [0.0.17] - 2026-08-03

- **Estabilidad / Rollback a v0.0.12:** Se restauró la implementación exacta de `safety.cpp` y el HTTPS Keep-Alive / reutilización de socket de `api.cpp` de la versión `0.0.12`. Se eliminó el `deinit()` erróneo del WDT que reseteaba la reconfiguración a 5s en ESP-IDF v5, devolviendo el Watchdog real de 30s y el Keep-Alive estable.
- **FW Bump:** Se incrementó `FW_VERSION` en `config.h` a `0.0.17`.

## [0.0.16] - 2026-08-02

- **Fix / Watchdog & SSL Stability:** Se removió la reutilización del objeto estático global `WiFiClientSecure` en `api.cpp`. Cada petición HTTPS instancie su propia conexión limpia en el stack y la destruye al finalizar con `http.end()`, eliminando los cuelgues de sockets/mbedTLS que causaban reinicios por `task_wdt`.
- **FW Bump:** Se incrementó `FW_VERSION` en `config.h` a `0.0.16`.

## [0.0.15] - 2026-07-26

- **Fix / Watchdog:** Se des-inicializó el WDT por defecto de 5s del ESP32 para asegurar el timeout de 30s.
- **FW Bump:** Se incrementó `FW_VERSION` en `config.h` a `0.0.15`.

## [0.0.14] - 2026-07-16

- **Branding / NVS Migration:** Se implementó un mecanismo de migración automática del almacenamiento persistente NVS de `"javopoint"` a `"vendpoint"`. En el primer arranque de esta versión, la placa copia el ID único y las credenciales WiFi al nuevo namespace y vacía el viejo, evitando intervenciones manuales en el campo.
- **FW Bump:** Se incrementó `FW_VERSION` en `config.h` a `0.0.14`.

## [0.0.13] - 2026-07-16

- **Branding / Rename:** Se renombraron las referencias visibles de "JavoPoint" por "VendPoint" (SSIDs por defecto, portal de configuración, documentación y logs). El namespace interno de Preferences se mantiene como "javopoint" para conservar configuraciones existentes tras actualizar.
- **FW Bump:** Se incrementó `FW_VERSION` en `config.h` a `0.0.13`.

## [0.0.12] - 2026-07-14

- **Fix / OTA Bootloop:** Se corrigió la recursión síncrona infinita (stack overflow/panic) en `sendHeartbeat()` al recibir payload OTA en un heartbeat de tipo `"ota_start"`, `"ota_failed"` u `"ota_rollback"`.
- **FW Bump:** Se incrementó `FW_VERSION` en `config.h` a `0.0.12`.

## [0.0.11] - 2026-07-14

- **OTA / HTTPS Keep-Alive:** Conexión persistente HTTPS con reporte de métricas al servidor.

## [0.0.3] - 2026-07-06

- **OTA / Actualización Remota:** Implementación de descarga Over-The-Air, verificación de rollback automático y reporte de éxitos/fallas/rollbacks al servidor en el heartbeat.

## [0.0.2] - 2026-07-06

- **Seguridad / Watchdog:** Se removieron los llamados a `pauseWatchdog()` y `resumeWatchdog()` alrededor de las peticiones HTTP a la API (`GET`, `POST`, `getString`). El watchdog de 30 segundos permanece activo para reiniciar el ESP32 ante un cuelgue real de red.
- **Versionado:** Se implementó el esquema de versionado semántico estricto (`MAJOR.MINOR.PATCH`) y proceso formalizado de releases en Git.

## [1.1.0-heartbeat-in-service-on-change] - 2026-06-16

- **API / heartbeat:** `in_service` ya no se envía en cada heartbeat. Ahora solo se
  incluye en los heartbeats de cambio de estado (los que llevan `reason`:
  `out_of_service`, `recovered`, `sale_timeout`). El keepalive periódico (cada hora)
  manda únicamente `rssi / uptime / fw`.
- **Requiere coordinación con el servidor:** cuando el body del heartbeat no trae
  `in_service`, el server debe conservar el último estado conocido (no interpretarlo
  como cambio).

## [1.0.5-api-arduino-id] - 2026-06-10

- Modularización del firmware: el sketch monolítico se separó en
  `config / types / globals / led / wifi_manager / json_utils / api / pulses / service`.
  Sin cambios funcionales (mismo comportamiento, solo reorganización del código).
