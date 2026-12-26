// Startup script: the boot command, loading from flash and running.
#include "console_internal.h"

#include <stdlib.h>
#include <string.h>

#include "log.h"

bootcfg_t boot;  // RAM startup script (boot save — to flash)

void boot_cmd(char *arg) {
    if (!strncmp(arg, "add ", 4)) {
        log_line(bootcfg_add(&boot, arg + 4) ? "CMD ok boot add (RAM; boot save in flash)"
                                             : "CMD error: boot add - no space or long line");
    } else if (!strcmp(arg, "list")) {
        if (!boot.n) log_line("BOOT is empty.");
        for (int i = 0; i < boot.n; i++) log_line("BOOT %d: %s", i, boot.line[i]);
    } else if (!strncmp(arg, "del ", 4)) {
        log_line(bootcfg_del(&boot, atoi(arg + 4)) ? "CMD ok boot del" : "CMD error: there is no such line");
    } else if (!strcmp(arg, "clear")) {
        boot.n = 0;
        log_line("CMD ok boot clear (in RAM)");
    } else if (!strcmp(arg, "save")) {
        log_line(bootcfg_flash_save(&boot) ? "CMD ok boot save: %d lines in flash" : "CMD error: boot save", boot.n);
    } else if (!strcmp(arg, "load")) {
        log_line(bootcfg_flash_load(&boot) ? "CMD ok boot load: %d lines" : "CMD error: no script in flash (%d)",
                 boot.n);
    } else if (!strcmp(arg, "erase")) {
        bootcfg_flash_erase();
        log_line("CMD ok script in flash erased");
    } else if (!strcmp(arg, "run")) {
        console_run_boot();
    } else {
        log_line("CMD error: boot add|list|del|clear|save|load|erase|run");
    }
}

void console_run_boot(void) {
    log_line("BOOT executes %d strings", boot.n);
    for (int i = 0; i < boot.n; i++) console_exec(boot.line[i]);
}

void console_load_boot(void) {
    if (bootcfg_flash_load(&boot)) log_line("BOOT in flash %d strings", boot.n);
    else log_line("BOOT: no script in flash");
}
