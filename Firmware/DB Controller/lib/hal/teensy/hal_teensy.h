/*
 * hal_teensy.h: what src/main.cpp starts in the Teensy's hardware layer.
 */
#ifndef HAL_TEENSY_H
#define HAL_TEENSY_H

// The SD card, on the built-in socket.
void hal_teensy_sd_begin();
// USB host: the keyboard and joysticks; and loop()'s share of its work.
void hal_teensy_usb_begin();
void hal_teensy_usb_task();
void hal_teensy_usb_joystick();
// The DEV Board's buttons' pull-ups. Before the batches start: pinMode() is
// never called on GPIO6-9 once they run.
void hal_teensy_buttons_begin();

#endif
