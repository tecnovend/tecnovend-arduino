#pragma once

#include <Arduino.h>

// ============================================================================
// Registro de cortes de conexion: mide cada corte (cuanto duro, si habia WiFi,
// si resolvia DNS, cuantas reconexiones intento) y lo reporta al servidor
// cuando vuelve la conexion, aunque haya tenido que reiniciarse en el medio.
// ============================================================================

// Llamar en setup(), despues de initBreadcrumbs(). Recupera un corte que
// termino en reinicio (los datos sobreviven al reinicio por software en RTC).
void initOutageTracking();

// Llamar en cada vuelta del loop: abre el corte si lleva mas de
// OUTAGE_MIN_MS sin respuesta buena y acumula tiempo con/sin WiFi.
void outageTick(unsigned long now, unsigned long lastNetworkOkMs);

// Eventos que suman al registro del corte en curso.
void outageNoteHttpError(int code);
void outageNoteWifiAttempt(bool ok, bool defaultWifi);
void outageNoteWifiReconnect();
void outageNoteDnsProbe(bool ok);

// Llamar cuando hay una respuesta 200: si habia un corte en curso, lo cierra
// como "se recupero sola" y queda pendiente de reportar.
void outageNoteNetworkOk(unsigned long now, unsigned long prevOkMs);

// Llamar justo antes del reinicio por falta de conexion: cierra el corte como
// "reinicio" y lo deja guardado en RTC para reportarlo al arrancar.
void outageMarkReboot(unsigned long durationMs);

// Hay un corte cerrado sin reportar todavia.
bool outageReportPending();

// Objeto JSON del ultimo corte cerrado, para el heartbeat: ,"outage":{...}
// Devuelve "" si no hay nada pendiente.
String outageJsonField();

// El servidor confirmo el heartbeat que llevaba el corte: no reportarlo otra vez.
void outageReportSent();
