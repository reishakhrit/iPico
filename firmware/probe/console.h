// Probe console: commands on UART0 RX (GP1), 115200. A line ends with Enter (CR or LF).
// The list of commands is given by the help command and in HANDOFF.md.
#ifndef PROBE_CONSOLE_H
#define PROBE_CONSOLE_H

void console_task(void);              // in the main loop: receiving and executing lines
void console_exec(const char *text);  // execute one command
void console_load_boot(void);         // read the startup script from flash
void console_run_boot(void);          // execute the startup script

#endif
