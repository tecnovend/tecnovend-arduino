// Registro de cortes de conexion: mide cada corte y lo reporta en el heartbeat.
#include "outage.h"
#include <WiFi.h>
#include <esp_attr.h>
#include "config.h"
#include "json_utils.h"

// Datos de un corte. Vive en RTC (RTC_NOINIT) para sobrevivir al reinicio por
// software: si el corte termina en reinicio, se reporta al arrancar. Un corte
// de luz borra la RTC, y en ese caso no hay nada que reportar (y el servidor
// ya lo ve como "encendido / corte de luz").
struct OutageRecord {
  uint32_t magic;
  uint8_t open;           // 1 = hay un corte en curso
  uint8_t endedBy;        // 1 = se recupero sola, 2 = reinicio, 3 = reinicio por otra causa
  uint32_t durationS;     // desde la ultima respuesta buena hasta que volvio (o se reinicio)
  uint32_t wifiDownMs;    // tiempo del corte SIN WiFi asociado
  uint32_t wifiUpNoApiMs; // tiempo del corte CON WiFi pero sin respuesta del servidor
  uint16_t wifiAttempts;        // intentos de conectarse a un WiFi
  uint16_t wifiAttemptFails;    // de esos, cuantos fallaron
  uint16_t wifiDefaultAttempts; // intentos a la red de instalacion "VendPoint"
  uint16_t wifiReconnects;      // reconexiones forzadas (apagar y prender el WiFi)
  uint16_t httpFails;           // pedidos al servidor que fallaron
  uint16_t httpTimeouts;        // de esos: timeout de lectura (-11)
  uint16_t httpConnFails;       // de esos: no pudo abrir la conexion (-1)
  uint16_t httpStatusErrors;    // de esos: el servidor respondio con error (4xx/5xx)
  int16_t lastHttpCode;
  uint16_t dnsOk;               // pruebas de DNS que resolvieron
  uint16_t dnsFail;             // pruebas de DNS que fallaron
  int8_t minRssi;               // peor señal vista con WiFi conectado (0 = no hubo)
  char ssid[33];                // ultima red WiFi a la que estuvo asociada
};

#define OUTAGE_MAGIC 0x0A7A6E01

RTC_NOINIT_ATTR static OutageRecord current;  // contadores desde la ultima respuesta buena
RTC_NOINIT_ATTR static OutageRecord report;   // ultimo corte cerrado, pendiente de reportar

static unsigned long lastTickMs = 0;

static void clearRecord(OutageRecord& r) {
  memset(&r, 0, sizeof(r));
  r.magic = OUTAGE_MAGIC;
}

static void closeCurrent(uint8_t endedBy, uint32_t durationS) {
  current.open = 0;
  current.endedBy = endedBy;
  current.durationS = durationS;
  report = current;
  clearRecord(current);
}

void initOutageTracking() {
  if (report.magic != OUTAGE_MAGIC) {
    clearRecord(report);
  }
  if (current.magic != OUTAGE_MAGIC) {
    clearRecord(current);
    return;
  }
  // Habia un corte abierto y la placa se reinicio sin pasar por outageMarkReboot
  // (cuelgue, watchdog): lo cerramos con lo que alcanzo a medir.
  if (current.open) {
    uint32_t measuredS = (current.wifiDownMs + current.wifiUpNoApiMs + OUTAGE_MIN_MS) / 1000;
    closeCurrent(3, measuredS);
  } else {
    clearRecord(current);
  }
}

void outageTick(unsigned long now, unsigned long lastNetworkOkMs) {
  unsigned long sinceOk = (now >= lastNetworkOkMs) ? (now - lastNetworkOkMs) : 0;
  if (!current.open) {
    if (sinceOk < OUTAGE_MIN_MS) {
      lastTickMs = now;
      return;
    }
    current.open = 1;
    lastTickMs = now;
    Serial.println("[CORTE] Sin respuesta del servidor hace mas de 1 minuto: registrando corte.");
    return;
  }

  unsigned long delta = (now >= lastTickMs) ? (now - lastTickMs) : 0;
  lastTickMs = now;
  if (WiFi.status() == WL_CONNECTED) {
    current.wifiUpNoApiMs += delta;
    int rssi = WiFi.RSSI();
    if (rssi < 0 && (current.minRssi == 0 || rssi < current.minRssi)) {
      current.minRssi = (int8_t)max(rssi, -127);
    }
    strncpy(current.ssid, WiFi.SSID().c_str(), sizeof(current.ssid) - 1);
    current.ssid[sizeof(current.ssid) - 1] = '\0';
  } else {
    current.wifiDownMs += delta;
  }
}

static void inc(uint16_t& v) {
  if (v < 0xFFFF) v++;
}

void outageNoteHttpError(int code) {
  inc(current.httpFails);
  current.lastHttpCode = (int16_t)code;
  if (code == -11) inc(current.httpTimeouts);
  else if (code == -1) inc(current.httpConnFails);
  else if (code > 0) inc(current.httpStatusErrors);
}

void outageNoteWifiAttempt(bool ok, bool defaultWifi) {
  inc(current.wifiAttempts);
  if (!ok) inc(current.wifiAttemptFails);
  if (defaultWifi) inc(current.wifiDefaultAttempts);
}

void outageNoteWifiReconnect() {
  inc(current.wifiReconnects);
}

void outageNoteDnsProbe(bool ok) {
  if (ok) inc(current.dnsOk);
  else inc(current.dnsFail);
}

void outageNoteNetworkOk(unsigned long now, unsigned long prevOkMs) {
  if (current.open) {
    uint32_t durationS = (now >= prevOkMs) ? (now - prevOkMs) / 1000 : 0;
    Serial.print("[CORTE] Conexion recuperada sin reiniciar despues de ");
    Serial.print(durationS);
    Serial.println(" s.");
    closeCurrent(1, durationS);
    return;
  }
  // Sin corte en curso: los contadores arrancan de cero desde esta respuesta buena.
  clearRecord(current);
}

void outageMarkReboot(unsigned long durationMs) {
  closeCurrent(2, durationMs / 1000);
}

bool outageReportPending() {
  return report.magic == OUTAGE_MAGIC && report.endedBy != 0;
}

String outageJsonField() {
  if (!outageReportPending()) return "";
  const char* endedBy = report.endedBy == 1 ? "recovered" : (report.endedBy == 2 ? "reboot" : "reboot_other");
  String s = ",\"outage\":{";
  s += "\"ended_by\":\""; s += endedBy; s += "\"";
  s += ",\"duration_s\":"; s += report.durationS;
  s += ",\"wifi_down_s\":"; s += report.wifiDownMs / 1000;
  s += ",\"wifi_up_no_api_s\":"; s += report.wifiUpNoApiMs / 1000;
  s += ",\"wifi_attempts\":"; s += report.wifiAttempts;
  s += ",\"wifi_attempt_fails\":"; s += report.wifiAttemptFails;
  s += ",\"wifi_default_attempts\":"; s += report.wifiDefaultAttempts;
  s += ",\"wifi_reconnects\":"; s += report.wifiReconnects;
  s += ",\"http_fails\":"; s += report.httpFails;
  s += ",\"http_timeouts\":"; s += report.httpTimeouts;
  s += ",\"http_conn_fails\":"; s += report.httpConnFails;
  s += ",\"http_status_errors\":"; s += report.httpStatusErrors;
  s += ",\"last_http_code\":"; s += report.lastHttpCode;
  s += ",\"dns_ok\":"; s += report.dnsOk;
  s += ",\"dns_fail\":"; s += report.dnsFail;
  s += ",\"min_rssi\":"; s += report.minRssi;
  s += ",\"ssid\":\""; s += jsonEscape(String(report.ssid)); s += "\"";
  s += "}";
  return s;
}

void outageReportSent() {
  clearRecord(report);
}
