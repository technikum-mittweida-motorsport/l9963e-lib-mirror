/* SPDX-FileCopyrightText: 2026 Formula Student Team TMM (Technikum Mittweida Motorsport) */
/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * Target-independent helpers of the HIL runner (protocol output, operator questions).
 */
#include "hil.h"

void hil_print(const char *s)
{
    while (*s != '\0') {
        hil_putc(*s);
        s++;
    }
    hil_putc('\r');
    hil_putc('\n');
}

bool hil_confirm(const char *action, const char *expected)
{
    int c;
    hil_print("");
    hil_print(">>> ACTION:   ");
    hil_print(action);
    hil_print(">>> EXPECTED: ");
    hil_print(expected);
    hil_print(">>> seen? [y/n]");
    do {
        c = hil_getc();
    } while ((c != 'y') && (c != 'n') && (c != 'Y') && (c != 'N'));
    hil_print(((c == 'y') || (c == 'Y')) ? "yes" : "no");
    return (c == 'y') || (c == 'Y');
}
