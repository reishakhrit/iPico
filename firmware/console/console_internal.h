// Shared inside firmware/console/ only: the state and the functions that more than one console*.c file uses.
// Everything else stays static in its own file; the public API is console.h.
#ifndef CONSOLE_INTERNAL_H
#define CONSOLE_INTERNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "bootcfg.h"
#include "console.h"

// console.c
bool parse_hexnum(const char *a, unsigned long max, unsigned long *v);

// console_info.c
void help(void);
void status(void);

// console_boot.c
extern bootcfg_t boot;
void boot_cmd(char *arg);

// console_cmds.c
void rule_cmd(char *arg);
bool desc_cmd(const char *cmd, char *arg);
void meta_cmd(char *arg);

#endif
