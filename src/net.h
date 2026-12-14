#pragma once
#include <Arduino.h>
#include <time.h>

// Remote MQTT commands handled by the main loop.
enum CommandType : uint8_t { CMD_MODE, CMD_MOOD, CMD_NIGHT, CMD_SCHEDULE };
struct Command { CommandType type; char argument[32]; };

struct NetworkState {
  volatile bool wifiConnected;
  volatile bool mqttConnected;
  volatile bool timeValid;
  volatile bool approximateTime;     // Time restored from memory and not yet synchronized online.
  volatile bool updating;
  volatile int  otaPct;
};
extern NetworkState networkState;

void startNetwork();                              // Start the network task (core 0).
bool pollCommand(Command &c);                    // True when a command is pending.
void publishEvent(const char *msg);                // Publishes to mascota/<id>/ev.
void sendToOtherPet(const char *cmd);            // Send a command to the other pet.
bool getLocalTime(struct tm &t, long *usec = nullptr);   // False until the time is available (NTP).
