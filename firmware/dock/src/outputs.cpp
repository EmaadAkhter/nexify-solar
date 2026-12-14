#include "outputs.h"
#include "compat.h"
#include "pins.h"
#include "config.h"
#include "settings.h"

static volatile bool relayOnCap = false;
static volatile bool pumpOn = false;
static volatile int driveDuty = 0;
static const uint32_t PWM_FREQ = 20000;   // 20 kHz: above hearing, fine for the L9110S (HG7881) and L298N
static const uint8_t PWM_BITS = 8;

static void writeRelay(bool on) {
  bool level = settings.relayActiveLow ? !on : on;
  digitalWrite(PIN_RELAY_K1, level ? HIGH : LOW);
}

void outputsSafeBoot() {
  // MOSFET gates have 10 kΩ pull-downs, but drive them LOW explicitly anyway.
  const uint8_t lows[] = {PIN_TRACER_CHARGE, PIN_TRACER_DISCH, PIN_PUMP,
                          PIN_ROLLER_IN1, PIN_ROLLER_IN2, PIN_DUST_LED};
  for (uint8_t p : lows) { digitalWrite(p, LOW); pinMode(p, OUTPUT); digitalWrite(p, LOW); }
  // Relay: settings are not loaded yet, so use the compile-time polarity.
  bool off = RELAY_ACTIVE_LOW ? HIGH : LOW;
  digitalWrite(PIN_RELAY_K1, off); pinMode(PIN_RELAY_K1, OUTPUT); digitalWrite(PIN_RELAY_K1, off);

  pwmAttach(PIN_DRIVE_IA, LEDC_CH_DRIVE_IA, PWM_FREQ, PWM_BITS);
  pwmAttach(PIN_DRIVE_IB, LEDC_CH_DRIVE_IB, PWM_FREQ, PWM_BITS);
  pwmAttach(PIN_ROLLER_EN, LEDC_CH_ROLLER, PWM_FREQ, PWM_BITS);
  pwmWrite(PIN_DRIVE_IA, LEDC_CH_DRIVE_IA, 0);
  pwmWrite(PIN_DRIVE_IB, LEDC_CH_DRIVE_IB, 0);
  pwmWrite(PIN_ROLLER_EN, LEDC_CH_ROLLER, 0);

  pinMode(PIN_LIMIT_PARK, INPUT_PULLUP);
  pinMode(PIN_LIMIT_FAR, INPUT_PULLUP);
  relayOnCap = false; pumpOn = false; driveDuty = 0;
}

void outputsAllOff() {
  driveSet(0);
  rollerSet(0);
  pumpSet(false);
  tracerCharge(false);
  relayToCapacitor(false);
  // Leave Q2 to the tracer: it may still be emptying C1. Turning it off here
  // is still safe because the 10 kΩ bleeder empties C1 on its own.
  tracerDischarge(false);
}

void relayToCapacitor(bool on) { relayOnCap = on; writeRelay(on); }
bool relayIsOnCapacitor() { return relayOnCap; }
void tracerCharge(bool on) { digitalWrite(PIN_TRACER_CHARGE, on ? HIGH : LOW); }
void tracerDischarge(bool on) { digitalWrite(PIN_TRACER_DISCH, on ? HIGH : LOW); }

void pumpSet(bool on) { pumpOn = on; digitalWrite(PIN_PUMP, on ? HIGH : LOW); }
bool pumpIsOn() { return pumpOn; }

void rollerSet(uint8_t duty) {
  if (duty == 0) {
    pwmWrite(PIN_ROLLER_EN, LEDC_CH_ROLLER, 0);
    digitalWrite(PIN_ROLLER_IN1, LOW);
    digitalWrite(PIN_ROLLER_IN2, LOW);
  } else {
    digitalWrite(PIN_ROLLER_IN1, HIGH);   // IN1 HIGH, IN2 LOW = run (wiring sheet §4)
    digitalWrite(PIN_ROLLER_IN2, LOW);
    pwmWrite(PIN_ROLLER_EN, LEDC_CH_ROLLER, duty);
  }
}

void driveSet(int duty) {
  if (duty > 255) duty = 255;
  if (duty < -255) duty = -255;
  driveDuty = duty;
  bool out = duty > 0;
  uint32_t mag = duty >= 0 ? duty : -duty;
  // DRIVE_OUT_IS_IA: IA = PWM, IB = LOW moves away from the dock.
  bool useIA = (out == (bool)DRIVE_OUT_IS_IA);
  // Never drive IA and IB together: set the idle side to 0 first.
  if (useIA) {
    pwmWrite(PIN_DRIVE_IB, LEDC_CH_DRIVE_IB, 0);
    pwmWrite(PIN_DRIVE_IA, LEDC_CH_DRIVE_IA, mag);
  } else {
    pwmWrite(PIN_DRIVE_IA, LEDC_CH_DRIVE_IA, 0);
    pwmWrite(PIN_DRIVE_IB, LEDC_CH_DRIVE_IB, mag);
  }
}

int driveGet() { return driveDuty; }
