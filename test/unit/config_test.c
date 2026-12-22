// Tests for the config parser. NM_CONFIG_DIR is a temporary directory which is
// set by the Makefile.
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "config.h"
#include "util.h"

static int failed = 0;

#define CHECK(cond) do {                                                  \
    if (!(cond)) {                                                        \
        fprintf(stderr, "%s:%d: failed: %s\n", __func__, __LINE__, #cond); \
        failed++;                                                         \
    }                                                                     \
} while (0)

static nm_menu_item_t **items;
static size_t n;

static void put(const char *name, const char *data) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", NM_CONFIG_DIR, name);
    FILE *f = fopen(path, "w");
    if (!f || fputs(data, f) < 0 || fclose(f)) {
        perror(path);
        exit(2);
    }
}

static void load(const char *a, const char *b) {
    unlink(NM_CONFIG_DIR "/a");
    unlink(NM_CONFIG_DIR "/b");
    if (a) put("a", a);
    if (b) put("b", b);
    nm_global_config_update();
    items = nm_global_config_items(&n);
}

static nm_menu_item_t *find(const char *lbl) {
    for (size_t i = 0; i < n; i++)
        if (!strcmp(items[i]->lbl, lbl))
            return items[i];
    return NULL;
}

static bool has_error(const char *msg) {
    return n && !strcmp(items[0]->lbl, "Config Error") && strstr(items[0]->action->arg, msg);
}

static void test_default() {
    load(NULL, NULL);
    CHECK(n == 1 && find("NickelMenu"));
}

static void test_valid() {
    load("# comment\n\nmenu_item : main : A : dbg_msg : x:y\n  chain_failure:dbg_toast:z\nexperimental:k:v\n", NULL);
    CHECK(n == 1);
    CHECK(find("A") && !strcmp(find("A")->action->arg, "x:y"));
    CHECK(find("A") && find("A")->action->next && !find("A")->action->next->on_success);
    CHECK(nm_global_config_experimental("k") && !strcmp(nm_global_config_experimental("k"), "v"));
}

static void test_invalid_line() {
    load("menu_item:main:A:dbg_msg:1\nwhat:ever\nmenu_item:nowhere:B:dbg_msg:1\n  chain_success:dbg_msg:2\nmenu_item:main:C:dbg_msg:1\n", NULL);
    CHECK(n == 3);
    CHECK(has_error("file a: line 2") && has_error("file a: line 3"));
    CHECK(!has_error("line 4")); // it's part of the invalid item
    CHECK(find("A") && !find("A")->action->next);
    CHECK(find("C"));
}

static void test_invalid_chain() {
    load("menu_item:main:A:dbg_msg:1\nmenu_item:main:B:dbg_msg:1\n  chain_success:nope:2\n  chain_success:dbg_msg:3\nmenu_item:main:C:dbg_msg:1\n", NULL);
    CHECK(has_error("line 3"));
    CHECK(find("A") && !find("B") && find("C"));

    load("menu_item:main:B:dbg_msg:1\n  chain_success:nope:2\n", NULL);
    CHECK(n == 1 && has_error("line 2"));

    load("chain_success:dbg_msg:2\nmenu_item:main:A:dbg_msg:1\n", NULL);
    CHECK(n == 2 && has_error("line 1") && find("A"));
}

static void test_many_errors() {
    char buf[8192] = "";
    for (int i = 0; i < 300; i++)
        strcat(buf, "nope:nope\n");
    load(buf, NULL);
    CHECK(n == 1 && has_error("line 5") && !has_error("line 6"));
}

static void test_separator() {
    load("menu_item:main:A:dbg_msg:1\nmenu_separator:main\nmenu_separator:reader:Title: x\n", NULL);
    CHECK(n == 3);
    CHECK(items[1]->kind == NM_MENU_ITEM_KIND_SEPARATOR && !*items[1]->lbl && !items[1]->action);
    CHECK(find("Title: x") && find("Title: x")->loc == NM_MENU_LOCATION(reader));

    load("menu_separator:selection\n", NULL);
    CHECK(has_error("not supported"));

    load("menu_item:main:A:dbg_msg:1\nmenu_separator:main\n  chain_success:dbg_msg:2\n", NULL);
    CHECK(has_error("line 3"));
    CHECK(find("A") && !find("A")->action->next);
}

static void test_submenu() {
    load("menu_submenu:main:S\nmenu_item:main:A:dbg_msg:1\nmenu_item:reader:R:dbg_msg:1\ngenerator:main:_test:1\nmenu_submenu_end\nmenu_item:main:B:dbg_msg:1\nmenu_submenu:main:T\nmenu_item:main:C:dbg_msg:1\n",
         "menu_item:main:D:dbg_msg:1\n");
    nm_menu_item_t *s = find("S"), *t = find("T");
    CHECK(s && t && s->kind == NM_MENU_ITEM_KIND_SUBMENU && s->submenu && t->submenu && s->submenu != t->submenu);
    if (!s || !t) return;
    CHECK(find("A")->parent == s->submenu);
    CHECK(find("Generated") && find("Generated")->parent == s->submenu);
    CHECK(find("R")->parent == 0);
    CHECK(find("B")->parent == 0);
    CHECK(find("C")->parent == t->submenu);
    CHECK(find("D")->parent == 0); // it doesn't continue into the next file

    load("menu_submenu_end\n", NULL);
    CHECK(has_error("not in a submenu"));
}

static void test_hide() {
    load("menu_item:main:A:dbg_msg:1\nnope\nexperimental:k:v\n", "hide:a\nmenu_item:main:B:dbg_msg:1\n");
    CHECK(n == 1 && find("B"));
    CHECK(nm_global_config_experimental("k"));
}

static void test_key() {
    load("menu_item:key:0x41:dbg_msg:1\nmenu_item:key:66:dbg_msg:1\n", NULL);
    CHECK(n == 2 && find("0x41"));
    load("menu_item:key:abc:dbg_msg:1\n", NULL);
    CHECK(has_error("expected a key code"));
    load("menu_item:key:0x01000000:dbg_msg:1\n", NULL);
    CHECK(has_error("power button"));
}

static void test_main_needed() {
    load("menu_item:library:A:dbg_msg:1\n", NULL);
    CHECK(!nm_global_config_main_needed());
    load("menu_item:on_wake:A:dbg_msg:1\n", NULL);
    CHECK(nm_global_config_main_needed());
    load("menu_item:library:A:dbg_msg:1\nnope\n", NULL);
    CHECK(nm_global_config_main_needed()); // for the error
}

static void test_lock() {
    load("menu_item:main:A:dbg_msg:1\n", NULL);
    int rev = nm_global_config_revision();
    nm_global_config_lock(true);
    load("menu_item:main:B2:dbg_msg:1\n", NULL);
    CHECK(nm_global_config_revision() == rev && find("A"));
    nm_global_config_lock(false);
    nm_global_config_update();
    items = nm_global_config_items(&n);
    CHECK(nm_global_config_revision() != rev && find("B2"));
}

static void test_too_many() {
    char buf[8192] = "";
    for (int i = 0; i < NM_CONFIG_MAX_MENU_ITEMS_PER_MENU + 1; i++)
        strcat(buf, "menu_item:main:A:dbg_msg:1\n");
    load(buf, NULL);
    CHECK(has_error("too many menu items"));
}

static void test_files() {
    // directories are skipped
    CHECK(!mkdir(NM_CONFIG_DIR "/dir", 0755));
    load("menu_item:main:A:dbg_msg:1\n", NULL);
    CHECK(n == 1 && find("A"));
    CHECK(!rmdir(NM_CONFIG_DIR "/dir"));

    // an unreadable entry is an error, and it must recover afterwards
    CHECK(!symlink("/nonexistent", NM_CONFIG_DIR "/link"));
    load("menu_item:main:A:dbg_msg:1\n", "menu_item:main:B:dbg_msg:1\n");
    CHECK(has_error("could not stat"));
    CHECK(!unlink(NM_CONFIG_DIR "/link"));
    load("menu_item:main:A:dbg_msg:1\n", "menu_item:main:B:dbg_msg:1\n");
    CHECK(n == 2 && find("A") && find("B"));
}

int main() {
    test_default();
    test_valid();
    test_invalid_line();
    test_invalid_chain();
    test_many_errors();
    test_separator();
    test_submenu();
    test_hide();
    test_key();
    test_main_needed();
    test_lock();
    test_too_many();
    test_files();
    printf("config: %s (%d failed)\n", failed ? "FAIL" : "ok", failed);
    return !!failed;
}
