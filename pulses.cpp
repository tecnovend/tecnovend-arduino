#include "pulses.h"
#include "config.h"
#include "globals.h"
#include "led.h"
#include "api.h"
#include "safety.h"

void queuePulseResult(const Pulse& pulse, const String& status, const String& reason) {
  int slot = -1;

  for (int i = 0; i < RESULT_QUEUE_SIZE; i++) {
    if (resultQueue[i].pending && resultQueue[i].id == pulse.id) {
      slot = i;
      break;
    }
    if (!resultQueue[i].pending && slot < 0) {
      slot = i;
    }
  }

  if (slot < 0) {
    Serial.println("Cola de resultados llena. No se pudo guardar resultado pendiente.");
    return;
  }

  resultQueue[slot].pending = true;
  resultQueue[slot].id = pulse.id;
  resultQueue[slot].channel = pulse.channel;
  resultQueue[slot].count = pulse.count;
  resultQueue[slot].status = status;
  resultQueue[slot].reason = reason;
  resultQueue[slot].attempts = 0;
  resultQueue[slot].nextAttemptMs = millis() + RESULT_RETRY_INTERVAL_MS;
}

bool reportPulseResultWithRetries(const Pulse& pulse, const String& status, const String& reason) {
  for (int attempt = 1; attempt <= 3; attempt++) {
    if (httpPostPulseResult(pulse, status, reason)) {
      return true;
    }

    Serial.print("Reintentando resultado de pulso ");
    Serial.print(attempt);
    Serial.println("/3");
    watchdogDelay(250);
  }

  queuePulseResult(pulse, status, reason);
  return false;
}

void retryPendingPulseResults() {
  unsigned long now = millis();

  for (int i = 0; i < RESULT_QUEUE_SIZE; i++) {
    if (!resultQueue[i].pending || now < resultQueue[i].nextAttemptMs) {
      continue;
    }

    Pulse pulse;
    pulse.id = resultQueue[i].id;
    pulse.channel = resultQueue[i].channel;
    pulse.count = resultQueue[i].count;

    resultQueue[i].attempts++;
    if (httpPostPulseResult(pulse, resultQueue[i].status, resultQueue[i].reason)) {
      resultQueue[i].pending = false;
      continue;
    }

    resultQueue[i].nextAttemptMs = millis() + RESULT_RETRY_INTERVAL_MS;
  }
}

// Letra de canal -> GPIO. -1 si no es un canal conocido.
static int channelPin(char ch) {
  switch (ch) {
    case 'C': return CHANNEL_C_PIN;
    case 'D': return CHANNEL_D_PIN;
    case 'E': return CHANNEL_E_PIN;
    case 'F': return CHANNEL_F_PIN;
    default:  return -1;
  }
}

// Valida y separa "F:1,D:1" en pines y cantidades. Exige que la suma coincida con
// `count`: si el plan llega roto no se pulsa nada (el pulso vence y el server devuelve).
static int parsePlan(const String& plan, int expectedCount, int* pins, int* counts) {
  int segments = 0;
  int total = 0;
  int start = 0;
  while (start < (int)plan.length()) {
    int comma = plan.indexOf(',', start);
    if (comma < 0) comma = plan.length();
    String part = plan.substring(start, comma);
    part.trim();
    int colon = part.indexOf(':');
    if (colon != 1 || segments >= MAX_PLAN_SEGMENTS) return -1;
    int pin = channelPin(part.charAt(0));
    int n = part.substring(colon + 1).toInt();
    if (pin < 0 || n <= 0) return -1;
    pins[segments] = pin;
    counts[segments] = n;
    segments++;
    total += n;
    start = comma + 1;
  }
  if (segments == 0 || total != expectedCount) return -1;
  return segments;
}

static void firePulses(int pin, int count, bool gapBefore) {
  for (int i = 0; i < count; i++) {
    if (gapBefore || i > 0) watchdogDelay(pulseLowMs);
    feedWatchdog();
    setLed(true);
    digitalWrite(pin, HIGH);
    watchdogDelay(pulseHighMs);
    digitalWrite(pin, LOW);
    setLed(false);
  }
}

// Modo estandar: todo por PULSE_PIN. Modo paralelo (pulse.plan): un pulso por vez,
// canal por canal en el orden del plan, con la misma pausa entre todos (nunca dos
// pines en alto a la vez). Devuelve false si el plan es invalido y no pulso nada.
bool executePulse(const Pulse& pulse) {
  Serial.print("Ejecutando pulse_id=");
  Serial.print(pulse.id);
  Serial.print(" channel=");
  Serial.print(pulse.channel);
  Serial.print(" count=");
  Serial.print(pulse.count);
  if (pulse.plan.length() > 0) {
    Serial.print(" plan=");
    Serial.print(pulse.plan);
  }
  Serial.println();

  if (pulse.plan.length() == 0) {
    firePulses(PULSE_PIN, pulse.count, false);
    return true;
  }

  int pins[MAX_PLAN_SEGMENTS];
  int counts[MAX_PLAN_SEGMENTS];
  int segments = parsePlan(pulse.plan, pulse.count, pins, counts);
  if (segments < 0) {
    Serial.printf("[PULSE-PLAN] Plan invalido '%s' para count=%d. No se pulsa.\n", pulse.plan.c_str(), pulse.count);
    return false;
  }
  for (int s = 0; s < segments; s++) {
    firePulses(pins[s], counts[s], s > 0);
  }
  return true;
}

// ============================================================================
// Buffer circular de deduplicacion de pulsos (idempotencia en memoria RAM)
// ============================================================================
struct ExecutedPulseRecord {
  char id[16];
  uint16_t count;
  unsigned long executedAtMs;
};

static ExecutedPulseRecord executedPulseHistory[MAX_RECENT_PULSES];
static int executedPulseCount = 0;
static int executedPulseHead = 0;

bool isPulseAlreadyExecuted(const String& pulseId) {
  if (pulseId.length() == 0) return false;
  int checkCount = (executedPulseCount < MAX_RECENT_PULSES) ? executedPulseCount : MAX_RECENT_PULSES;
  for (int i = 0; i < checkCount; i++) {
    if (pulseId.equals(executedPulseHistory[i].id)) {
      return true;
    }
  }
  return false;
}

void recordExecutedPulse(const Pulse& pulse) {
  if (pulse.id.length() == 0) return;
  if (isPulseAlreadyExecuted(pulse.id)) return;

  strncpy(executedPulseHistory[executedPulseHead].id, pulse.id.c_str(), sizeof(executedPulseHistory[executedPulseHead].id) - 1);
  executedPulseHistory[executedPulseHead].id[sizeof(executedPulseHistory[executedPulseHead].id) - 1] = '\0';
  executedPulseHistory[executedPulseHead].count = (uint16_t)pulse.count;
  executedPulseHistory[executedPulseHead].executedAtMs = millis();

  executedPulseHead = (executedPulseHead + 1) % MAX_RECENT_PULSES;
  if (executedPulseCount < MAX_RECENT_PULSES) {
    executedPulseCount++;
  }
  Serial.printf("[PULSE-DEDUP] Pulso %s registrado en historial (total historico: %d/%d)\n",
                pulse.id.c_str(), executedPulseCount, MAX_RECENT_PULSES);
}

