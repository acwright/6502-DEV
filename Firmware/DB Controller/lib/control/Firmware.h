/*
 * Firmware.h: the DB Controller's loop(), the same on the Teensy and in devsim.
 *
 * It owns the command layer and its two ports, and moves the console's bytes:
 *
 *   the menu port      (HAL_PORT_MENU)     to and from the Menu
 *   the console        (HAL_PORT_CONSOLE)  to and from the Serial Card's rings
 *   the agent port     (HAL_PORT_AGENT)    to and from the Agent
 *
 * The batches run elsewhere: from the PIT on the Teensy, between passes on the
 * Mac. Nothing here waits.
 */
#ifndef _FIRMWARE_H
#define _FIRMWARE_H

#include <stdint.h>

#include "Agent.h"
#include "Commands.h"
#include "Menu.h"
#include "Output.h"

class Firmware {
  public:
    Firmware(Machine &machine, BusRunner &runner)
      : commands(machine, runner), menu(commands, menuOut), agent(commands, agentOut) {}

    // After machine.begin() and runner.begin().
    void begin(uint32_t unixSeconds);
    // One pass of loop().
    void pass();

    Output menuOut{HAL_PORT_MENU};
    Output agentOut{HAL_PORT_AGENT};
    Commands commands;
    Menu menu;
    Agent agent;

  private:
    uint8_t console[256];          // from the Serial Card, not yet taken by the port
    uint16_t consoleHead = 0, consoleCount = 0;
};

#endif
