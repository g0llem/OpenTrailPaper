#pragma once

#include <stddef.h>

// Board-level power helpers implemented in main.cpp (which owns the IO
// expander instance).

// Gates the GPS + LoRa 3V3 rail (XL9555 IO0).
void board_radio_power(bool on);

// Side button on the IO expander (PC12), pressed = true.
bool board_side_button_pressed();

// Instantaneous battery voltage (mV) and current (mA, signed: negative =
// discharging) from the fuel gauge. Returns false if the gauge is absent.
// Used by the `power` console command to measure the GPS rail's draw.
bool board_read_power(uint16_t& mv, int16_t& ma);

// Full fuel-gauge snapshot as one printable line: state of charge, voltage,
// current, capacities, health, temperature and the raw status words. Same text
// the battery task writes to the diagnostic log, on demand — for debugging a
// missing / stuck battery percentage without waiting for the 2 min sample.
// Writes into `out`; returns false (with a reason in `out`) if init() failed.
bool board_gauge_report(char* out, size_t n);

// Read charger VBUS_GD. On I2C failure returns false and leaves output alone.
bool board_usb_power_present(bool& present);

// --- Fietsdisplay: really off -------------------------------------------------
// Deep sleep still draws ~20-30 mA on this board, which empties the cell in two
// or three days. The charger (BQ25896) can disconnect the battery instead (ship
// mode, BATFET_DIS). Everything loses power; the PWR button (charger QON) or
// plugging in USB brings it back. No effect while USB is connected.
void board_battery_cut();

// First thing in setup(). Puts the device back to sleep, or cuts the battery,
// when this boot is only the "is the cable still in?" check, or when the cell is
// too empty to run without USB. Returns only when booting should go on.
void board_power_gate();

// How long to sleep between cable checks after a shutdown on USB power.
constexpr unsigned long long BOARD_CABLE_CHECK_US = 10ULL * 60 * 1000000;

// Set by the battery task: cell empty and no USB. The UI task shuts down.
extern volatile bool g_batteryEmpty;
