// hal_usbhost_teensy.cpp: the USB keyboard and joysticks half of hal.h on the
// Teensy 4.1, apart from the rest of hal_teensy.cpp so the core build's USB
// host rung (core/core.h) uses exactly the release's code and nothing else of
// it. Called from loop() and setup(), never from a batch.
#include <Arduino.h>
#include <USBHost_t36.h>
#include <atomic>

#include "../hal.h"
#include "hal_teensy.h"

//
// The USB keyboard and joysticks (USB host), for the GPIO Card: as the DB
// Emulator read them. The keyboard's callbacks come from USB host's
// interrupt; a ring takes them to loop().
//

static USBHost usb;
static USBHub hub1(usb), hub2(usb);
static KeyboardController keyboard(usb);
static JoystickController joystick(usb);

struct HalEvent { uint8_t kind, value; };
static HalEvent ring[64];
static std::atomic<uint8_t> ringHead{0}, ringTail{0};

static void pushEvent(uint8_t kind, uint8_t value) {
  const uint8_t h = ringHead.load(std::memory_order_relaxed);
  if ((uint8_t)(h - ringTail.load(std::memory_order_acquire)) >= 64) return;
  ring[h & 63] = {kind, value};
  ringHead.store((uint8_t)(h + 1), std::memory_order_release);
}

// USBHost_t36 gives the modifiers as 0x67-0x6E; the GPIO Card wants their
// HID codes, 0xE0-0xE7.
static uint8_t hidCode(uint8_t keycode) { return keycode >= 0x67 && keycode <= 0x6E ? (uint8_t)(keycode - 0x67 + 0xE0) : keycode; }
static void onKeyDown(uint8_t keycode) { pushEvent(0 /* INPUT_KEY_DOWN */, hidCode(keycode)); }
static void onKeyUp(uint8_t keycode) { pushEvent(1 /* INPUT_KEY_UP */, hidCode(keycode)); }

// An Xbox controller as the DB joystick: bits A, B, X, Y, up, down, left,
// right, from the buttons and the left stick or the D-pad.
static void readJoystick() {
  if (!joystick.available()) return;
  const uint32_t buttons = joystick.getButtons();
  if (joystick.joystickType() == JoystickController::XBOX360 || joystick.joystickType() == JoystickController::XBOXONE) {
    uint8_t b = (uint8_t)(buttons & 0x0F);
    const int x = joystick.getAxis(0), y = joystick.getAxis(1);
    const int t = 128;
    if ((buttons & 0x0100) || y < -t) b |= 0x10;
    if ((buttons & 0x0200) || y > t) b |= 0x20;
    if ((buttons & 0x0400) || x < -t) b |= 0x40;
    if ((buttons & 0x0800) || x > t) b |= 0x80;
    pushEvent(2 /* INPUT_JOYSTICK */, b);
  }
  joystick.joystickDataClear();
}

void hal_teensy_usb_begin() {
  usb.begin();
  keyboard.attachRawPress(onKeyDown);
  keyboard.attachRawRelease(onKeyUp);
}

bool hal_input_next(uint8_t *kind, uint8_t *value) {
  const uint8_t t = ringTail.load(std::memory_order_relaxed);
  if (t == ringHead.load(std::memory_order_acquire)) return false;
  *kind = ring[t & 63].kind;
  *value = ring[t & 63].value;
  ringTail.store((uint8_t)(t + 1), std::memory_order_release);
  return true;
}

// loop()'s share, in two steps (the diagnostic build marks a stage between):
// USB host's work, then the joystick read.
void hal_teensy_usb_task() { usb.Task(); }
void hal_teensy_usb_joystick() { readJoystick(); }
