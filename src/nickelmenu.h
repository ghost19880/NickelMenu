#ifndef NM_H
#define NM_H
#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include "action.h"

#define NM_MENU_LOCATION(name) NM_MENU_LOCATION_##name

#define NM_MENU_LOCATIONS \
    X(main)               \
    X(reader)             \
    X(browser)            \
    X(library)            \
    X(selection)          \
    X(selection_search)   \
    X(on_boot)            \
    X(on_wake)            \
    X(on_sleep)           \
    X(key)

typedef enum {
    NM_MENU_LOCATION_NONE = 0, // to allow it to be checked with if
    #define X(name) \
    NM_MENU_LOCATION(name),
    NM_MENU_LOCATIONS
    #undef X
} nm_menu_location_t;

// NM_MENU_LOCATION_IS_MENU checks whether a location is an ordinary menu (i.e.,
// not an event, a key binding, or one of the selection menus), which can have
// separators and submenus.
#define NM_MENU_LOCATION_IS_MENU(loc) (  \
    (loc) == NM_MENU_LOCATION(main)    || \
    (loc) == NM_MENU_LOCATION(reader)  || \
    (loc) == NM_MENU_LOCATION(browser) || \
    (loc) == NM_MENU_LOCATION(library))

typedef enum {
    NM_MENU_ITEM_KIND_ACTION    = 0,
    NM_MENU_ITEM_KIND_SEPARATOR = 1, // if lbl is not empty, it is a section title
    NM_MENU_ITEM_KIND_SUBMENU   = 2,
} nm_menu_item_kind_t;

typedef struct nm_menu_action_t {
    char *arg;
    bool on_success;
    bool on_failure;
    nm_action_fn_t act; // can block, must return zero on success, nonzero with nm_err set on error
    struct nm_menu_action_t *next;
} nm_menu_action_t;

typedef struct {
    nm_menu_location_t loc;
    char *lbl;
    nm_menu_action_t *action; // NULL unless kind is NM_MENU_ITEM_KIND_ACTION
    nm_menu_item_kind_t kind;
    int submenu; // if kind is NM_MENU_ITEM_KIND_SUBMENU, the (nonzero) id of the submenu it opens
    int parent;  // the id of the submenu the item is in, or 0 if it is directly in the menu
} nm_menu_item_t;

#ifdef __cplusplus
}
#endif
#endif
