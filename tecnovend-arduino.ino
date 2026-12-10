// ============================================================================
// TecnoVend - Firmware VendPoint (ESP32)
//
// Punto de entrada del sketch. La logica esta repartida en modulos:
//   - config.h       : constantes (WiFi, API, pines, tiempos)
//   - types.h        : enum y structs compartidos
//   - globals.*      : estado mutable compartido
//   - led.*          : LED RGB de estado
//   - wifi_manager.* : conexion y persistencia de WiFi
//   - json_utils.*   : parseo de JSON ligero
//   - api.*          : HTTP, heartbeat, config y poll
//   - pulses.*       : ejecucion de pulsos y cola de resultados
//   - service.*      : estado de servicio (pin INHIBIT) y ventas
//   - serial_status.*: diagnostico por Monitor Serie
//   - outage.*       : registro de cortes de conexion (se reporta en el heartbeat)
// ============================================================================

#include <WiFi.h>
#include "config.h"
#include "globals.h"
#include "led.h"
#include "wifi_manager.h"
#include "api.h"
#include "pulses.h"
#include "service.h"
#include "safety.h"
#include "ota.h"
#include "serial_status.h"
#include "outage.h"

void setup() {
  Serial.begin(115200);
  delay(500);
  printSerialBootStatus();
  initBreadcrumbs();
  initOutageTracking();
  setupWatchdog();
  setupOta();
  feedWatchdog();

  pinMode(INHIBIT_PIN, INPUT_PULLUP);
  pinMode(WIFI_RESET_PIN, INPUT_PULLUP);
  pinMode(PULSE_PIN, OUTPUT);
  digitalWrite(PULSE_PIN, LOW);
  // Canales del modo paralelo: siempre en LOW. Sin plan no se tocan.
  const int channelPins[] = {CHANNEL_C_PIN, CHANNEL_D_PIN, CHANNEL_E_PIN, CHANNEL_F_PIN};
  for (int i = 0; i < 4; i++) {
    pinMode(channelPins[i], OUTPUT);
    digitalWrite(channelPins[i], LOW);
  }
  setupLed();
  loadWifiConfig();
  if (usingDefaultWifi) {
    runWifiConfigPortal();
  }
  connectWiFi();
  if (!skipConfigThisBoot) {
    fetchConfigOnce();
  } else {
    Serial.println("Config web omitida por reset WiFi. La placa queda en VendPoint.");
  }

  reportedInService = true;
  lastReportedInService = reportedInService;
  if (!rawMachineInService()) {
    inhibitLowActive = true;
    bootInhibitGraceActive = true;
    inhibitLowSinceMs = millis();
    Serial.println("Inhibit activo al encender. Esperando gracia inicial antes de reportar fuera de servicio.");
  }

  // Primer poll inmediato. El heartbeat y status log quedan diferidos para un arranque instantáneo.
  lastPollMs = millis() - pollIntervalMs;
  lastHeartbeatMs = millis();
  lastNetworkOkMs = millis();
  // El primer status log de diagnóstico se enviará 15 segundos después del arranque.
  lastRemoteStatusLogMs = millis() - REMOTE_STATUS_LOG_INTERVAL_MS + 15000;
}

// Ultimo intento de reportar un corte que termino sin reiniciar.
static unsigned long lastOutageReportAttemptMs = 0;

void loop() {
  feedWatchdog();
  setBreadcrumb("loop: start");
  checkOtaTimeout();
  printSerialStatusIfDue();
  checkWifiResetPin();

  unsigned long now = millis();

  // Si lleva NETWORK_STALE_REBOOT_MS (5 min) sin respuesta buena de la API, reiniciamos el chip.
  // Antes de reiniciar se guarda el registro del corte para reportarlo al volver.
  unsigned long tiempoSinInternet = (lastNetworkOkMs > 0) ? (now - lastNetworkOkMs) : now;
  outageTick(now, lastNetworkOkMs);
  if (tiempoSinInternet >= NETWORK_STALE_REBOOT_MS) {
    setBreadcrumb("reboot: wifi stale");
    outageMarkReboot(tiempoSinInternet);
    Serial.println("[SYSTEM] Alerta: Sin conexion con el servidor. Reiniciando chip...");
    delay(500);
    ESP.restart();
  }

  updateInhibitState();
  updateStatusLed();

  setBreadcrumb("loop: connect_wifi");
  if (!connectWiFi()) {
    updateStatusLed();
    watchdogDelay(1000);
    return;
  }

  now = millis();
  updateStatusLed();

  if (!startupHeartbeatSent &&
      now - lastStartupHeartbeatAttemptMs >= STARTUP_HEARTBEAT_RETRY_MS) {
    lastStartupHeartbeatAttemptMs = now;
    setBreadcrumb("loop: startup_heartbeat");
    if (now <= STARTUP_HEARTBEAT_WINDOW_MS && sendServiceHeartbeat("startup", "")) {
      startupHeartbeatSent = true;
      lastHeartbeatMs = millis();
    } else if (now > STARTUP_HEARTBEAT_WINDOW_MS) {
      sendHeartbeat();
      startupHeartbeatSent = true;
      lastHeartbeatMs = millis();
    }
  }

  // Un corte que termino sin reiniciar se reporta apenas vuelve la conexion.
  if (startupHeartbeatSent && outageReportPending() &&
      now - lastOutageReportAttemptMs >= STATE_HEARTBEAT_RETRY_MS) {
    lastOutageReportAttemptMs = now;
    setBreadcrumb("loop: outage_report");
    sendServiceHeartbeat("network_recovered", "");
  }

  retryPendingPulseResults();

  bool tooManyNetworkFailures = consecutiveNetworkFailures >= NETWORK_FAILURES_BEFORE_RECOVERY;
  bool staleNetworkLink = communicationState == COMM_NO_CONNECTION &&
                          now - lastNetworkOkMs >= NETWORK_STALE_LINK_MS;
  if ((tooManyNetworkFailures || staleNetworkLink) &&
      now - lastNetworkRecoveryMs >= NETWORK_RECOVERY_COOLDOWN_MS) {
    lastNetworkRecoveryMs = now;
    consecutiveNetworkFailures = 0;
    // Antes de reconectar: ¿el WiFi resuelve nombres? Distingue "WiFi sin internet"
    // de "hay internet pero no llega al servidor" en el registro del corte.
    if (WiFi.status() == WL_CONNECTED) {
      setBreadcrumb("loop: dns_probe");
      feedWatchdog();
      IPAddress resolved;
      outageNoteDnsProbe(WiFi.hostByName(apiHost().c_str(), resolved) == 1);
    }
    setBreadcrumb("loop: wifi_recovery");
    forceWifiReconnect(tooManyNetworkFailures ? "fallas consecutivas API" : "vinculo web vencido");
    watchdogDelay(1000);
    return;
  }

#if ENABLE_REMOTE_STATUS_LOG
  bool statusLogDue = now - lastRemoteStatusLogMs >= REMOTE_STATUS_LOG_INTERVAL_MS;
  if (statusLogDue) {
    setBreadcrumb("loop: status_log");
    sendRemoteStatusLog();
    lastRemoteStatusLogMs = millis();
    return;
  }
#endif

  bool pollDue = now - lastPollMs >= pollIntervalMs;
  if (pollDue) {
    setBreadcrumb("loop: poll");
    bool ok = pollOnce();
    lastPollMs = millis();

    if (!ok) {
      // No bloquear mucho: el proximo intento vuelve rapido.
      watchdogDelay(100);
    }
    return;
  }

  bool heartbeatDue = now - lastHeartbeatMs >= HEARTBEAT_INTERVAL_MS;

  if (heartbeatDue) {
    setBreadcrumb("loop: regular_heartbeat");
    sendHeartbeat();
    lastHeartbeatMs = millis();
    return;
  }

  setBreadcrumb("loop: idle");
  watchdogDelay(20);
}
