// Stubs for things which depend on nickel or the device.
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "action.h"
#include "generator.h"
#include "util.h"

void nh_log(const char *fmt, ...) { (void) fmt; }

#define X(name) NM_ACTION_(name) { (void) arg; return NULL; }
NM_ACTIONS
#undef X

static nm_menu_item_t **one_item(struct timespec *t, size_t *n) {
    nm_err_set(NULL);
    if (t->tv_sec)
        return NULL;
    nm_menu_item_t **items = calloc(1, sizeof(*items));
    items[0] = calloc(1, sizeof(**items));
    items[0]->lbl = strdup("Generated");
    t->tv_sec = 1;
    *n = 1;
    return items;
}

#define X(name) NM_GENERATOR_(name) { (void) arg; return one_item(time_in_out, sz_out); }
NM_GENERATORS
#undef X
