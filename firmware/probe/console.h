// Probe console: commands on UART0 RX (GP1), 115200. A line ends with Enter (CR or LF).
// The list of commands is given by the help command.
#ifndef PROBE_CONSOLE_H
#define PROBE_CONSOLE_H

void console_task(void);  // call in the main loop

#endif
