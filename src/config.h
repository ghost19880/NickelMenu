#ifndef NM_CONFIG_H
#define NM_CONFIG_H
#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>

#include "action.h"
#include "nickelmenu.h"

#if !(defined(NM_CONFIG_DIR) && defined(NM_CONFIG_DIR_DISP))
#error "NM_CONFIG_DIR not set (it should be done by the Makefile)"
#endif

#ifndef NM_CONFIG_MAX_MENU_ITEMS_PER_MENU
#define NM_CONFIG_MAX_MENU_ITEMS_PER_MENU 50
#endif

typedef struct nm_config_t nm_config_t;

typedef struct nm_config_file_t nm_config_file_t;

// nm_config_parse lists the configuration files in NM_CONFIG_DIR. If there are
// errors reading the dir, NULL is returned and nm_err is set.
nm_config_file_t *nm_config_files();

// nm_config_files_update checks if the configuration files are up to date and
// updates them. If the files are already up-to-date, 1 is returned. If the
// files were updated, 0 is returned. If an error occurs, the pointer is left
// untouched and -1 is returned with nm_err set. Warning: if the files have
// changed, the pointer passed to files will become invalid (it gets replaced).
// If *files is NULL, it is equivalent to doing `*files = nm_config_files()`.
int nm_config_files_update(nm_config_file_t **files);

// nm_config_files_free frees the list of configuration files.
void nm_config_files_free(nm_config_file_t *files);

// nm_config_parse parses the configuration files. Invalid lines (and the entire
// menu item, if it is part of one) are skipped, and a menu item which shows the
// errors is added to the beginning of the main menu. If there is another kind
// of error (e.g. a file can't be read, or there are too many items), NULL is
// returned and nm_err is set. On success, the config is returned.
nm_config_t *nm_config_parse(nm_config_file_t *files);

// nm_config_generate runs all generators synchronously and sequentially. Any
// previously generated items are automatically removed if updates are required.
// If the config was modified, true is returned.
bool nm_config_generate(nm_config_t *cfg, bool force_update);

// nm_config_get_menu gets a malloc'd array of pointers to the menu items
// defined in the config. These pointers will be valid until nm_config_free is
// called.
nm_menu_item_t **nm_config_get_menu(nm_config_t *cfg, size_t *n_out);

// nm_config_experimental gets the first value of an arbitrary experimental
// option. If it doesn't exist, NULL will be returned. The pointer will be valid
// until nm_config_free is called.
const char *nm_config_experimental(nm_config_t *cfg, const char *key);

// nm_config_free frees all allocated memory.
void nm_config_free(nm_config_t *cfg);

// nm_global_config_update updates and regenerates the config if needed. If the
// menu items changed (i.e. the old items aren't valid anymore), the revision
// will be incremented and returned (even if there was an error). On error,
// nm_err is set, and otherwise, it is cleared.
int nm_global_config_update();

// nm_global_config_items returns an array of pointers with the current menu
// items (the pointer and the items it points to will remain valid until the
// next time nm_global_config_update is called). The number of items is stored
// in the variable pointed to by n_out. If an error ocurred during the last time
// nm_global_config_update was called, it is returned as a "Config Error" menu
// item. If nm_global_config_update has never been called successfully before,
// NULL is returned and n_out is set to 0.
nm_menu_item_t **nm_global_config_items(size_t *n_out);

// nm_global_config_experimental gets the first value of an arbitrary
// experimental option (the pointer will remain valid until the next time
// nm_global_config_update is called). If it doesn't exist, NULL will be
// returned.
const char *nm_global_config_experimental(const char *key);

// nm_global_config_revision gets the current revision without updating it.
int nm_global_config_revision();

// nm_global_config_lock prevents nm_global_config_update from doing anything
// while it is locked, so the current items remain valid. It is not recursive.
void nm_global_config_lock(bool lock);

// nm_global_config_main_needed returns false if the main menu is empty, but
// there are items in another menu.
bool nm_global_config_main_needed();

#ifdef __cplusplus
}
#endif
#endif
