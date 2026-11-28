#pragma once

#include <cstdint>

// Starts and stops the observability dashboard program (tools/observability) alongside the world server. The
// decisions are in TbDashboardAutostartPure.h; this file owns the one process and the port it answers on.
namespace TortoiseBots::dashboard_launch
{
// No-op unless the module and TortoiseBots.Dashboard.Enable are on and TortoiseBots.Dashboard.AutoStart is 1.
void Start();
// Stops the dashboard this server started, after the last telemetry; a dashboard that was already running is left
// alone. Joins the start worker, so it is safe to call after Start returned.
void Stop();

// The dashboard is switched on for this server (module and TortoiseBots.Dashboard.Enable).
bool Enabled();
// A dashboard answers at the port below: this server started it, or one was already running when the server started.
bool Running();

// The port the dashboard answers on: the one probed at start (the configured port, or the next free one when another
// program holds it), else the configured port.
uint16_t HttpPort();
}
