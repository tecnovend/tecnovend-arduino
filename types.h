#pragma once

#include <Arduino.h>

// ============================================================================
// Tipos compartidos del firmware.
// ============================================================================

enum CommunicationState {
  COMM_NO_CONNECTION,
  COMM_API_REACHED,
  COMM_WEB_LINK_OK
};

struct Pulse {
  String id;
  int channel;
  int count;
  String plan;  // modo paralelo: "F:1,D:1" (canal:cantidad, de mayor a menor). Vacio = todo por PULSE_PIN.
};

struct PulseResult {
  bool pending;
  String id;
  int channel;
  int count;
  String status;
  String reason;
  int attempts;
  unsigned long nextAttemptMs;
};
