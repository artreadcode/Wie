// (C) Copyright Astryd Park 2024, 2026.

// for the accelerometer: Adafruit ADXL343
#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_ADXL343.h>
#include <Adafruit_PWMServoDriver.h>

#include "MicroMothArduino.h"

// Num of qubits = Num of servos (controllers)
const uint8_t QUBITS = 3;            // Controlling the servos
const uint8_t STATES = 1 << QUBITS;  // 2^3 = 8 basis states

// for Quantum computing
QuantumCircuit qc(QUBITS); // n qubits = n servos

// |000>. initialize() also discards the gates of the previous circuit.
const float ZERO_STATE[STATES] = {1.0f};

// The probability of each basis state, filled when Wie speaks.
float probs[STATES] = {0.0f};

// How many strokes it takes for Wie to react.
const uint8_t BUILD_AT    = 3;   // read the accelerometer and build the circuit
const uint8_t SIMULATE_AT = 6;   // Wie will speak
const uint8_t PERFORM_AT  = 10;  // the servos move

bool isCircuit = false;   // Is there any Quantum Circuit has been built?
bool isSimulated = false; // Has the circuit been simulated?
bool isReset = false;     // Has Wie performed, and is it waiting for the reset?

unsigned long performance = 0;
const unsigned long consistence = 10000; // droid rights

// Assign the accelerometer object
Adafruit_ADXL343 accel = Adafruit_ADXL343(12345); // with its own assigned H/W ID

#define INPUT_PIN_INT1  (19) // Arduino Mega 2560 = 2, 3, 21 (already used), 20 (already used), 19, 18 for interrupt pin

/* For the properties for the HW interrupts. */
volatile uint8_t g_tap_count = 0; // written by the interrupt service routine
uint8_t reaction = 0;
int_config g_int_config_enabled = { 0 };
int_config g_int_config_map = { 0 };

// Interrupt service routine for INT1 events.
void int1_isr() {
  if (g_tap_count < 255) g_tap_count++;
}

// ********************* Adafruit PCA9685 ***********************
// called this way, it uses the default address 0x40 (64)
Adafruit_PWMServoDriver pwm = Adafruit_PWMServoDriver();

uint8_t servonum = 0;

// Depending on your servo make, the pulse width min and max may vary, you
// want these to be as small/large as possible without hitting the hard stop
// for max range. You'll have to tweak them as necessary to match the servos you
// have!
#define SERVOMIN  100 // This is the 'minimum' pulse length count (out of 4096)
#define SERVOMAX  470 // This is the 'maximum' pulse length count (out of 4096)
#define SERVOREST (SERVOMIN + 150) // Where a servo rests: probability 0. c.f. Prevent the 'no response'. Because Wie's listening to you.
#define USMIN  600 // This is the rounded 'minimum' microsecond length based on the minimum pulse of 150
#define USMAX  2400 // This is the rounded 'maximum' microsecond length based on the maximum pulse of 600
#define SERVO_FREQ 50 // Analog servos run at ~50 Hz updates

void setup() {
  Serial.begin(115200);
  while(!Serial);
  Serial.println("Accelerometer Configuration"); Serial.println("");

  /* Initialise the accelerometer */
  if (!accel.begin()) {
    Serial.println("Oops, no ADXL343 detected ... Check your wiring!");
    while(1);
  }
  else {
    Serial.println("ADXL343 - Done.");
    accel.setRange(ADXL343_RANGE_16_G); // Or 8, 4, 2.

    pinMode(INPUT_PIN_INT1, INPUT);
    attachInterrupt(digitalPinToInterrupt(INPUT_PIN_INT1), int1_isr, RISING);

    g_int_config_enabled.bits.single_tap = true;
    accel.enableInterrupts(g_int_config_enabled);

    g_int_config_map.bits.single_tap = ADXL343_INT1;
    accel.mapInterrupts(g_int_config_map);

    Serial.println("ADXL343 init complete. Waiting for love...");
  }

  accel.printSensorDetails();
  Serial.println("");

  pwm.begin();
  pwm.setOscillatorFrequency(27000000); // Officially it's 25kHz
  pwm.setPWMFreq(SERVO_FREQ); // Analog servos run at ~50Hz updates

  delay(10); // Give some time to relax

  restServos();
}

void loop() {

  // Take the taps counted by the interrupt, without the interrupt changing them halfway.
  noInterrupts();
  uint8_t taps = g_tap_count;
  g_tap_count = 0;
  interrupts();

  if (taps > 0) {
    Serial.println("Single tap detected."); Serial.println("");
    // Clear the interrupt as a side-effect of reading the interrupt source register
    accel.checkInterrupts();

    // Give audience time to enjoy petting Wie. No counting while Wie rests after a performance.
    if (!isReset) {
      reaction = min(reaction + taps, (int)PERFORM_AT);
    }
  }

  // Until the reaction gauge, no reaction.
  if (!isCircuit && reaction >= BUILD_AT) {
    sensors_event_t pet;
    accel.getEvent(&pet);

    yarnCircuit(pet.acceleration.x, pet.acceleration.y, pet.acceleration.z);
    isCircuit = true;
    delay(100);
  }

  // Wie will speak
  if (isCircuit && !isSimulated && reaction >= SIMULATE_AT) {
    if (simulate_probabilities(qc, probs)) {
      isSimulated = true;
    }
    else {
      Serial.print("MicroMoth error: "); Serial.println(micromoth_error());
      resetWie(); // Start again rather than move the servos on a broken result
    }
  }

  if (isSimulated && !isReset && reaction >= PERFORM_AT) {
    Serial.println("Time for Performance..."); Serial.println("");
    perform();

    performance = millis(); // Read the current system clock
    isReset = true;
  }

  // Post-performance: reset the quantum circuit
  if (isReset && millis() - performance > consistence) {
    // c.f. 10000: 10 seconds of relaxation (ringing wind chimes)
    resetWie();
  }
}

// Update servos based on the statevector simulation result!
void perform() {
  // Translate the probabilities of the basis states into one number per qubit:
  // the probability that this qubit is 1. This is mapped onto each servo.

  // Servo 0: Qubit 0 is 1.
  // |001>, |011>, |101>, |111>

  // Servo 1: Qubit 1 is 1.
  // |010>, |011>, |110>, |111>

  // Servo 2: Qubit 2 is 1.
  // |100>, |101>, |110>, |111>

  for (uint8_t i = 0; i < QUBITS; i++) {
    float position = 0.0f;
    for (uint8_t s = 0; s < STATES; s++) { // iterating basis states
      bool isOne = (s >> i) & 1; // Is qubit i 1 in this state?
      if (isOne) {
        position += probs[s];
      }
    }
    position = constrain(position, 0.0f, 1.0f); // Rounding can leave it a hair outside

    // ****** Translate position to servo range (REST to MAX) ********
    // SERVOREST and SERVOMAX are pulse length counts, so they go to setPWM(), not writeMicroseconds().
    uint16_t pulselen = SERVOREST + (uint16_t)(position * (SERVOMAX - SERVOREST) + 0.5f); // The 'angle' of the servo

    // Serial.print("Qubit "); Serial.print(i); Serial.print(": "); Serial.println(position, 4);
    pwm.setPWM(i, 0, pulselen);
    delay(300);
  }
}

// Every servo back to its resting position.
void restServos() {
  for (uint8_t i = 0; i < QUBITS; i++) {
    pwm.setPWM(i, 0, SERVOREST); // reset to minimum position to stop overflow
  }
}

void resetWie() {
  isCircuit = false;
  isSimulated = false;
  isReset = false;
  reaction = 0;

  // Forget the taps that arrived while Wie was resting, and clear the sensor's interrupt.
  noInterrupts();
  g_tap_count = 0;
  interrupts();
  accel.checkInterrupts();

  restServos();
  Serial.println("Reset Completed."); Serial.println("");
}

void yarnCircuit(float X, float Y, float Z) {
  // Start from |000> and forget the previous circuit.
  qc.initialize(ZERO_STATE);

  float dx = constrain(X / 16.0, -1, 1);
  float dy = constrain(Y / 16.0, -1, 1);
  float dz = constrain(Z / 16.0, -1, 1);

  float aX = dx * PI;
  float aY = dy * PI;
  float aZ = dz * PI;

  // Introduce more complex quantum operations based on accelerometer values

  // Apply a series of quantum gates dynamically
  if (fabs(dx) > 0.05) {
    qc.h(0); // Apply Hadamard gate to qubit 0 if X-axis movement is strong enough
    qc.rx(aX, 0); // Rotate qubit 0 along the X axis based on X-axis accelerometer value
  }

  if (fabs(dy) > 0.05) {
    qc.crx(aY, 0, 1); // Conditional RX gate between qubit 0 and 1 based on Y-axis
    qc.ry(aY, 1); // Rotate qubit 1 along Y axis based on Y-axis accelerometer value
  }

  if (fabs(dz) > 0.05) {
    if (dz > 0) {
      qc.rz(aZ, 2); // Apply RZ gate to qubit 2 if Z-axis value is positive
    }
    else {
      qc.swap(1, 2); // Swap qubits 1 and 2 if Z-axis value is negative
    }
  }

  // Add more gates based on further conditions to increase complexity
  if (fabs(dx) > 0.01) {
    qc.crz(aZ, 0, 2); // Conditional RZ gate between qubit 0 and 2 based on X-axis movement
    qc.cx(1, 2); // Apply CNOT gate between qubit 1 and 2
  }

  if (fabs(dy) > 0.01) {
    qc.ry(aY / 2, 2); // Apply rotation on qubit 2 based on Y-axis value
    qc.cx(0, 2); // CNOT gate between qubit 0 and 2
  }

  if (fabs(dz) > 0.01) {
    qc.x(0); // Apply X gate to qubit 0 for more complexity
  }

  // Optional: Additional non-linear gates can be added based on more sophisticated accelerometer input
  if (fabs(dx) < 0.01 && fabs(dy) < 0.01 && fabs(dz) < 0.01) {
    qc.t(1); // Apply T-gate to qubit 1 when no significant movement is detected
  }

  qc.ry(aX, 2); // Apply final rotation on qubit 2 to complete the circuit transformation
}

////////////////////////////////////
/* Test codes for the programming */
////////////////////////////////////
void two_qubit_test() {
  // |000> state
  qc.initialize(ZERO_STATE);

  // Just a traditional phi-plus Bell state
  qc.h(0);
  qc.cx(0, 1);

  simulate(qc, 1024, "statevector");
}

void three_qubit_test() {
  // |000> state
  qc.initialize(ZERO_STATE);

  qc.h(0);
  qc.cx(0, 1);
  qc.ry(PI / 4, 2);
  qc.crx(PI / 3, 0, 2);
  qc.rz(PI / 2, 1);
  qc.swap(1, 2);
  qc.crz(PI / 6, 1, 0);
  qc.rx(PI / 8, 2);

  simulate(qc, 1024, "statevector");
}

// Drive each servo one at a time using setPWM()
void servoTest01() {
  Serial.println(servonum);
  for (uint16_t pulselen = SERVOMIN; pulselen < SERVOMAX; pulselen++) {
    pwm.setPWM(servonum, 0, pulselen);
  }

  delay(500);
  for (uint16_t pulselen = SERVOMAX; pulselen > SERVOMIN; pulselen--) {
    pwm.setPWM(servonum, 0, pulselen);
  }

  delay(500);
}

// Drive each servo one at a time using writeMicroseconds(), it's not precise due to calculation rounding!
void servoTest02() {
  // The writeMicroseconds() function is used to mimic the Arduino Servo library writeMicroseconds() behavior.
  for (uint16_t microsec = USMIN; microsec < USMAX; microsec++) {
    pwm.writeMicroseconds(servonum, microsec);
  }

  delay(500);
  for (uint16_t microsec = USMAX; microsec > USMIN; microsec--) {
    pwm.writeMicroseconds(servonum, microsec);
  }

  delay(500);

  servonum++;
  if (servonum >= QUBITS) servonum = 0; // Testing the first 3 servo channels
}
