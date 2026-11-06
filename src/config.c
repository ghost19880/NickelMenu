#define _GNU_SOURCE // asprintf
#include <dirent.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>

#include "action.h"
#include "config.h"
#include "generator.h"
#include "nickelmenu.h"
#include "util.h"

struct nm_config_file_t {
    char             *path;
    struct timespec  mtime;
    nm_config_file_t *next;
};

// nm_config_files_filter skips special files, including:
// - dotfiles
// - vim: .*~, .*.s?? (unix only, usually swp or swo), *.swp, *.swo
// - gedit: .*~
// - emacs: .*~, #*#
// - kate: .*.kate-swp
// - macOS: .DS_Store*, .Spotlight-V*, ._*
// - Windows: [Tt]humbs.db, desktop.ini
static int nm_config_files_filter(const struct dirent *de) {
    const char *bn = de->d_name;
    const char *ex = strrchr(bn, '.');
    ex = (ex && ex != bn && bn[0] != '.') ? ex : NULL;
    char lc = bn[strlen(bn)-1];
    if ((bn[0] == '.') ||
        (lc == '~') ||
        (bn[0] == '#' && lc == '#') ||
        (ex && (!strcmp(ex, ".swo") || !strcmp(ex, ".swp"))) ||
        (!strcmp(&bn[1], "humbs.db") && tolower(bn[0]) == 't') ||
        (!strcmp(bn, "desktop.ini"))) {
        NM_LOG("config: skipping %s/%s because it's a special file", NM_CONFIG_DIR, de->d_name);
        return 0;
    }
    return 1;
}

nm_config_file_t *nm_config_files() {
    nm_config_file_t *cfs = NULL, *cfc = NULL;

    struct dirent **nl;
    int n = scandir(NM_CONFIG_DIR, &nl, nm_config_files_filter, alphasort);
    NM_CHECK(NULL, n != -1, "could not scan config dir: %m");

    nm_err_set(NULL);
    for (int i = 0; i < n; i++) {
        char *fn;
        if (asprintf(&fn, "%s/%s", NM_CONFIG_DIR, nl[i]->d_name) == -1) {
            NM_ERR_SET("could not build full path for config file");
            break;
        }

        struct stat statbuf;
        if (stat(fn, &statbuf)) {
            NM_ERR_SET("could not stat %s: %m", fn);
            free(fn);
            break;
        }

        // skip it if it isn't a file
        if (!S_ISREG(statbuf.st_mode)) {
            NM_LOG("config: skipping %s because not a regular file", fn);
            free(fn);
            continue;
        }

        nm_config_file_t *cf = calloc(1, sizeof(nm_config_file_t));
        if (!cf) {
            NM_ERR_SET("could not allocate memory for config file");
            free(fn);
            break;
        }
        cf->path = fn;
        cf->mtime = statbuf.st_mtim;

        if (cfc)
            cfc->next = cf;
        else
            cfs = cf;
        cfc = cf;
    }

    for (int i = 0; i < n; i++)
        free(nl[i]);
    free(nl);

    if (nm_err_peek()) {
        nm_config_files_free(cfs);
        return NULL;
    }
    return cfs;
}

int nm_config_files_update(nm_config_file_t **files) {
    NM_CHECK(false, files, "files pointer must not be null");

    nm_config_file_t *nfiles = nm_config_files();
    if (nm_err_peek())
        return -1; // the error is passed on

    if (!*files) {
        *files = nfiles;
        return 0;
    }

    bool ch = false;
    nm_config_file_t *op = *files;
    nm_config_file_t *np = nfiles;

    while (op && np) {
        if (strcmp(op->path, np->path) || op->mtime.tv_sec != np->mtime.tv_sec || op->mtime.tv_nsec != np->mtime.tv_nsec) {
            ch = true;
            break;
        }
        op = op->next;
        np = np->next;
    }

    if (ch || op || np) {
        nm_config_files_free(*files);
        *files = nfiles;
        return 0;
    } else {
        nm_config_files_free(nfiles);
        return 1;
    }
}

void nm_config_files_free(nm_config_file_t *files) {
    while (files) {
        nm_config_file_t *tmp = files->next;
        free(files->path);
        free(files);
        files = tmp;
    }
}

typedef enum {
    NM_CONFIG_TYPE_MENU_ITEM    = 1,
    NM_CONFIG_TYPE_GENERATOR    = 2,
    NM_CONFIG_TYPE_EXPERIMENTAL = 3,
} nm_config_type_t;

typedef struct {
    char *key;
    char *val;
} nm_config_experimental_t;

struct nm_config_t {
    nm_config_type_t type;
    bool generated;
    union {
        nm_menu_item_t           *menu_item;
        nm_generator_t           *generator;
        nm_config_experimental_t *experimental;
    } value;
    nm_config_t *next;
};

// nm_config_parse__state_t contains the current state of the config parser. It
// should be initialized to zero. The nm_config_parse__append__* functions will
// deep-copy the item to append (to malloc'd memory). Each call will always
// leave the state consistent, even on error (i.e. it will always be safe to
// nm_config_free cfg_s).
typedef struct nm_config_parse__state_t {
    nm_config_t *cfg_s; // config (first)
    nm_config_t *cfg_c; // config (current)

    nm_menu_item_t   *cfg_it_c;     // menu item (current)
    nm_menu_action_t *cfg_it_act_s; // menu action (first)
    nm_menu_action_t *cfg_it_act_c; // menu action (current)

    nm_generator_t *cfg_gn_c; // generator (current)

    nm_config_experimental_t *cfg_ex_c; // experimental (current)

    int                sub_n;   // number of submenus (i.e. the last id used)
    int                sub_c;   // submenu (current), or 0
    nm_menu_location_t sub_loc; // submenu location (current)

    bool  skip_chain; // whether to ignore chains since the item they belong to was invalid
    char *errs;       // errors for skipped lines, or NULL
    int   errs_n;     // number of errors
} nm_config_parse__state_t;

typedef enum nm_config_parse__append__ret_t {
    NM_CONFIG_PARSE__APPEND__RET_OK = 0,
    NM_CONFIG_PARSE__APPEND__RET_ALLOC_ERROR = 1,
    NM_CONFIG_PARSE__APPEND__RET_ACTION_MUST_BE_AFTER_ITEM = 2,
} nm_config_parse__append__ret_t;

static nm_config_parse__append__ret_t nm_config_parse__append_item(nm_config_parse__state_t *restrict state, nm_menu_item_t *const restrict it); // note: action pointer will be ignored (add it with append_action)
static nm_config_parse__append__ret_t nm_config_parse__append_action(nm_config_parse__state_t *restrict state, nm_menu_action_t *const restrict act); // note: next pointer will be ignored (add another one by calling this again)
static nm_config_parse__append__ret_t nm_config_parse__append_generator(nm_config_parse__state_t *restrict state, nm_generator_t *const restrict gn);
static nm_config_parse__append__ret_t nm_config_parse__append_experimental(nm_config_parse__state_t *restrict state, nm_config_experimental_t *const restrict ex);

// nm_config_parse__invalid records an error for an invalid line, removes the
// current item if the line was part of it, and ignores the rest of the chain.
static void nm_config_parse__invalid(nm_config_parse__state_t *restrict state, bool chain, const char *path, int line_n, const char *err);

static const char* nm_config_parse__strerror(nm_config_parse__append__ret_t ret) {
    switch (ret) {
    case NM_CONFIG_PARSE__APPEND__RET_OK:
        return NULL;
    case NM_CONFIG_PARSE__APPEND__RET_ALLOC_ERROR:
        return "error allocating memory";
    case NM_CONFIG_PARSE__APPEND__RET_ACTION_MUST_BE_AFTER_ITEM:
        return "unexpected chain, must be directly after a menu item or another chain";
    default:
        return "unknown error";
    }
}

// note: line must point to the part after the config line type, and will be
//       modified. if the config line type doesn't match, everything will be
//       left as-is and false will be returned with nm_err cleared. if an error
//       occurs, nm_err will be set and true will be returned (since stuff
//       may be modified). otherwise, true is returned with nm_err cleared (the
//       parsed output will have strings pointing directly into the line).

static bool nm_config_parse__lineend_action(int field, char **line, bool p_on_success, bool p_on_failure, nm_menu_action_t *act_out);
static bool nm_config_parse__line_item(const char *type, char **line, nm_menu_item_t *it_out, nm_menu_action_t *action_out);
static bool nm_config_parse__line_chain(const char *type, char **line, nm_menu_action_t *act_out);
static bool nm_config_parse__line_generator(const char *type, char **line, nm_generator_t *gn_out);
static bool nm_config_parse__line_experimental(const char *type, char **line, nm_config_experimental_t *ex_out);
static bool nm_config_parse__line_separator(const char *type, char **line, nm_menu_item_t *it_out);
static bool nm_config_parse__line_submenu(const char *type, char **line, nm_menu_item_t *it_out);

// nm_config_hidden checks if any config file contains a hide line for path.
static bool nm_config_hidden(nm_config_file_t *files, const char *path) {
    const char *bn = strrchr(path, '/');
    bn = bn ? bn + 1 : path;

    bool    hidden = false;
    char   *line   = NULL;
    size_t  bufsz  = 0;
    for (nm_config_file_t *cf = files; cf && !hidden; cf = cf->next) {
        FILE *f = fopen(cf->path, "r");
        if (!f)
            continue; // the error will be handled when it is parsed
        while (!hidden && getline(&line, &bufsz, f) != -1) {
            char *cur = strtrim(line);
            char *typ = strtrim(strsep(&cur, ":"));
            hidden = !strcmp(typ, "hide") && cur && !strcmp(strtrim(cur), bn);
        }
        fclose(f);
    }
    free(line);
    return hidden;
}

nm_config_t *nm_config_parse(nm_config_file_t *files) {
    const char *err = NULL;

    FILE   *cfgfile    = NULL;
    char   *line       = NULL;
    size_t  line_bufsz = 0;
    int     line_n;
    ssize_t line_sz;

    nm_config_parse__append__ret_t ret;
    nm_config_parse__state_t state = {0};

    nm_menu_item_t           tmp_it;
    nm_menu_action_t         tmp_act;
    nm_generator_t           tmp_gn;
    nm_config_experimental_t tmp_ex;

    #define RETERR(fmt, ...) do {       \
        NM_ERR_SET(fmt, ##__VA_ARGS__); \
        if (cfgfile)                    \
            fclose(cfgfile);            \
        free(line);                     \
        free(state.errs);               \
        nm_config_free(state.cfg_s);    \
        return NULL;                    \
    } while (0)

    // skip the current line (use this for errors caused by the config itself)
    #define INVALID(chain, msg) {                                            \
        nm_config_parse__invalid(&state, chain, cf->path, line_n, msg);      \
        continue;                                                            \
    }

    // append something, returning on allocation errors, and skipping the line
    // on other ones
    #define APPEND(chain, call)                                              \
        if ((ret = (call)) == NM_CONFIG_PARSE__APPEND__RET_ALLOC_ERROR)      \
            RETERR("file %s: line %d: error appending to config: %s",        \
                cf->path, line_n, nm_config_parse__strerror(ret));           \
        else if (ret)                                                        \
            INVALID(chain, nm_config_parse__strerror(ret))

    #define PARENT(loc_) ((state.sub_c && state.sub_loc == (loc_)) ? state.sub_c : 0)

    for (nm_config_file_t *cf = files; cf; cf = cf->next) {
        NM_LOG("config: reading config file %s", cf->path);

        bool hidden = nm_config_hidden(files, cf->path);
        if (hidden)
            NM_LOG("config: ... file is hidden, only using experimental options");

        line_n  = 0;
        cfgfile = fopen(cf->path, "r");

        if (!cfgfile)
            RETERR("could not open file: %m");

        while ((line_sz = getline(&line, &line_bufsz, cfgfile)) != -1) {
            line_n++;

            char *cur = strtrim(line);
            if (!*cur || *cur == '#')
                continue; // empty line or comment

            char *s_typ = strtrim(strsep(&cur, ":"));

            if (!strcmp(s_typ, "hide")) {
                if (!cur || !*strtrim(cur))
                    INVALID(false, "parse hide: field 2: expected config file name");
                continue; // see nm_config_hidden
            }

            if (hidden && strcmp(s_typ, "experimental"))
                continue;

            if (nm_config_parse__line_item(s_typ, &cur, &tmp_it, &tmp_act)) {
                if ((err = nm_err()))
                    INVALID(false, err);
                tmp_it.parent = PARENT(tmp_it.loc);
                APPEND(false, nm_config_parse__append_item(&state, &tmp_it));
                APPEND(true, nm_config_parse__append_action(&state, &tmp_act));
                state.skip_chain = false;
                continue;
            }

            if (!strncmp(s_typ, "chain_", 6) && state.skip_chain)
                continue;

            if (nm_config_parse__line_chain(s_typ, &cur, &tmp_act)) {
                if ((err = nm_err()))
                    INVALID(true, err);
                APPEND(true, nm_config_parse__append_action(&state, &tmp_act));
                continue;
            }

            if (nm_config_parse__line_generator(s_typ, &cur, &tmp_gn)) {
                if ((err = nm_err()))
                    INVALID(false, err);
                tmp_gn.parent = PARENT(tmp_gn.loc);
                APPEND(false, nm_config_parse__append_generator(&state, &tmp_gn));
                state.skip_chain = false;
                continue;
            }

            if (nm_config_parse__line_experimental(s_typ, &cur, &tmp_ex)) {
                if ((err = nm_err()))
                    INVALID(false, err);
                APPEND(false, nm_config_parse__append_experimental(&state, &tmp_ex));
                state.skip_chain = false;
                continue;
            }

            if (nm_config_parse__line_separator(s_typ, &cur, &tmp_it)) {
                if ((err = nm_err()))
                    INVALID(false, err);
                tmp_it.parent = PARENT(tmp_it.loc);
                APPEND(false, nm_config_parse__append_item(&state, &tmp_it));
                state.cfg_it_c = NULL; // it can't have actions
                state.skip_chain = false;
                continue;
            }

            if (nm_config_parse__line_submenu(s_typ, &cur, &tmp_it)) {
                state.sub_c = 0;
                if ((err = nm_err()))
                    INVALID(false, err);
                tmp_it.submenu = state.sub_n + 1;
                APPEND(false, nm_config_parse__append_item(&state, &tmp_it));
                state.cfg_it_c = NULL; // it can't have actions
                state.skip_chain = false;
                state.sub_c = ++state.sub_n;
                state.sub_loc = tmp_it.loc;
                continue;
            }

            if (!strcmp(s_typ, "menu_submenu_end")) {
                if (!state.sub_c)
                    INVALID(false, "parse menu_submenu_end: not in a submenu");
                state.cfg_it_c = NULL;
                state.skip_chain = false;
                state.sub_c = 0;
                continue;
            }

            char msg[256];
            snprintf(msg, sizeof(msg), "field 1: unknown type '%s'", s_typ);
            INVALID(false, msg);
        }

        // reset the current per-file state
        state.cfg_it_c     = NULL;
        state.cfg_it_act_s = NULL;
        state.cfg_it_act_c = NULL;
        state.cfg_gn_c     = NULL;
        state.cfg_ex_c     = NULL;
        state.sub_c        = 0;
        state.skip_chain   = false;

        fclose(cfgfile);
        cfgfile = NULL;
    }

    #undef INVALID
    #undef APPEND
    #undef PARENT

    if (state.errs) {
        // append the error item to a new list, then put it before the others
        nm_config_parse__state_t estate = {0};
        if ((ret = nm_config_parse__append_item(&estate, &(nm_menu_item_t){
            .loc = NM_MENU_LOCATION(main),
            .lbl = "Config Error",
        })) || (ret = nm_config_parse__append_action(&estate, &(nm_menu_action_t){
            .act        = NM_ACTION(dbg_msg),
            .on_failure = true,
            .on_success = true,
            .arg        = state.errs,
        }))) {
            nm_config_free(estate.cfg_s);
            RETERR("error appending error item to config: %s", nm_config_parse__strerror(ret));
        }
        estate.cfg_s->next = state.cfg_s;
        state.cfg_s = estate.cfg_s;
        if (!state.cfg_c)
            state.cfg_c = estate.cfg_c;
    }

    if (!state.cfg_c) {
        if ((ret = nm_config_parse__append_item(&state, &(nm_menu_item_t){
            .loc    = NM_MENU_LOCATION(main),
            .lbl    = "NickelMenu",
            .action = NULL,
        }))) RETERR("error appending default item to empty config: %s", nm_config_parse__strerror(ret));

        if ((ret = nm_config_parse__append_action(&state, &(nm_menu_action_t){
            .act        = NM_ACTION(dbg_toast),
            .on_failure = true,
            .on_success = true,
            .arg        = "See " NM_CONFIG_DIR_DISP "/doc for instructions on how to customize this menu.",
            .next       = NULL,
        }))) RETERR("error appending default action to empty config: %s", nm_config_parse__strerror(ret));
    }

    #define X(name) \
    size_t c_##name = 0;
    NM_MENU_LOCATIONS
    #undef X

    for (nm_config_t *cur = state.cfg_s; cur; cur = cur->next) {
        switch (cur->type) {
        case NM_CONFIG_TYPE_MENU_ITEM:
            NM_LOG("cfg(NM_CONFIG_TYPE_MENU_ITEM) : %d:%s",
                cur->value.menu_item->loc,
                cur->value.menu_item->lbl);
            for (nm_menu_action_t *cur_act = cur->value.menu_item->action; cur_act; cur_act = cur_act->next)
                NM_LOG("...cfg(NM_CONFIG_TYPE_MENU_ITEM) (%s%s%s) : %p:%s",
                    cur_act->on_success
                        ? "on_success"
                        : "",
                    (cur_act->on_success && cur_act->on_failure)
                        ? ", "
                        : "",
                    cur_act->on_failure
                        ? "on_failure"
                        : "",
                    cur_act->act,
                    cur_act->arg);
            switch (cur->value.menu_item->loc) {
            case NM_MENU_LOCATION_NONE: break;
            #define X(name) \
            case NM_MENU_LOCATION(name): c_##name++; break;
            NM_MENU_LOCATIONS
            #undef X
            }
            break;
        case NM_CONFIG_TYPE_GENERATOR:
            NM_LOG("cfg(NM_CONFIG_TYPE_GENERATOR) : %d:%s(%p):%s",
                cur->value.generator->loc,
                cur->value.generator->desc,
                cur->value.generator->generate,
                cur->value.generator->arg);
            break;
        case NM_CONFIG_TYPE_EXPERIMENTAL:
            NM_LOG("cfg(NM_CONFIG_TYPE_EXPERIMENTAL) : %s:%s",
                cur->value.experimental->key,
                cur->value.experimental->val);
            break;
        }
    }

    #define X(name) \
    if (c_##name > NM_CONFIG_MAX_MENU_ITEMS_PER_MENU) \
        RETERR("too many menu items in " #name " menu (> %d)", NM_CONFIG_MAX_MENU_ITEMS_PER_MENU);
    NM_MENU_LOCATIONS
    #undef X

    free(line);
    free(state.errs);
    nm_err_set(NULL);
    return state.cfg_s;
}

static void nm_config_parse__invalid(nm_config_parse__state_t *restrict state, bool chain, const char *path, int line_n, const char *err) {
    NM_LOG("config: skipping invalid line: file %s: line %d: %s", path, line_n, err);

    if (chain && state->cfg_it_c) {
        // running only part of a chain could be dangerous, so remove the item
        nm_config_t *prev = NULL, *cur = state->cfg_s;
        while (cur && cur != state->cfg_c) {
            prev = cur;
            cur = cur->next;
        }
        if (prev)
            prev->next = NULL;
        else
            state->cfg_s = NULL;
        state->cfg_c = prev;
        nm_config_free(cur);
    }

    state->cfg_it_c     = NULL;
    state->cfg_it_act_s = NULL;
    state->cfg_it_act_c = NULL;
    state->cfg_gn_c     = NULL;
    state->cfg_ex_c     = NULL;
    state->skip_chain   = true;

    // it needs to fit on the screen
    if (++state->errs_n > 5)
        return;

    const char *bn = strrchr(path, '/');
    char *tmp;
    if (asprintf(&tmp, "%s%sfile %s: line %d: %s", state->errs ?: "", state->errs ? "<br><br>" : "", bn ? bn + 1 : path, line_n, err) == -1)
        return;
    free(state->errs);
    state->errs = tmp;
}

static bool nm_config_parse__line_item(const char *type, char **line, nm_menu_item_t *it_out, nm_menu_action_t *action_out) {
    if (strcmp(type, "menu_item")) {
        nm_err_set(NULL);
        return false;
    }

    *it_out = (nm_menu_item_t){0};

    char *s_loc = strtrim(strsep(line, ":"));
    if (!s_loc) NM_ERR_RET(true, "field 2: expected location, got end of line");
    #define X(name) \
    else if (!strcmp(s_loc, #name)) it_out->loc = NM_MENU_LOCATION(name);
    NM_MENU_LOCATIONS
    #undef X
    else NM_ERR_RET(true, "field 2: unknown location '%s'", s_loc);

    char *p_lbl = strtrim(strsep(line, ":"));
    if (!p_lbl) NM_ERR_RET(true, "field 3: expected label, got end of line");
    it_out->lbl = p_lbl;

    if (it_out->loc == NM_MENU_LOCATION(key)) {
        char *end;
        long key = strtol(p_lbl, &end, 0);
        if (!*p_lbl || *end || key <= 0)
            NM_ERR_RET(true, "field 3: expected a key code, got '%s'", p_lbl);
        // Escape is the power button, so overriding it would make it impossible to turn it off normally
        if (key == 0x01000000 || key == 0x010000b7 || key == 0x01000093)
            NM_ERR_RET(true, "field 3: key code '%s' is used for the power button, so it cannot be overridden", p_lbl);
    }

    return nm_config_parse__lineend_action(4, line, true, true, action_out);
}

static bool nm_config_parse__line_separator(const char *type, char **line, nm_menu_item_t *it_out) {
    if (strcmp(type, "menu_separator")) {
        nm_err_set(NULL);
        return false;
    }

    *it_out = (nm_menu_item_t){ .kind = NM_MENU_ITEM_KIND_SEPARATOR };

    char *s_loc = strtrim(strsep(line, ":"));
    if (!s_loc) NM_ERR_RET(true, "field 2: expected location, got end of line");
    #define X(name) \
    else if (!strcmp(s_loc, #name)) it_out->loc = NM_MENU_LOCATION(name);
    NM_MENU_LOCATIONS
    #undef X
    else NM_ERR_RET(true, "field 2: unknown location '%s'", s_loc);

    if (!NM_MENU_LOCATION_IS_MENU(it_out->loc))
        NM_ERR_RET(true, "field 2: separators are not supported in '%s'", s_loc);

    it_out->lbl = strtrim(*line); // note: optional

    nm_err_set(NULL);
    return true;
}

static bool nm_config_parse__line_submenu(const char *type, char **line, nm_menu_item_t *it_out) {
    if (strcmp(type, "menu_submenu")) {
        nm_err_set(NULL);
        return false;
    }

    *it_out = (nm_menu_item_t){ .kind = NM_MENU_ITEM_KIND_SUBMENU };

    char *s_loc = strtrim(strsep(line, ":"));
    if (!s_loc) NM_ERR_RET(true, "field 2: expected location, got end of line");
    #define X(name) \
    else if (!strcmp(s_loc, #name)) it_out->loc = NM_MENU_LOCATION(name);
    NM_MENU_LOCATIONS
    #undef X
    else NM_ERR_RET(true, "field 2: unknown location '%s'", s_loc);

    if (!NM_MENU_LOCATION_IS_MENU(it_out->loc))
        NM_ERR_RET(true, "field 2: submenus are not supported in '%s'", s_loc);

    it_out->lbl = strtrim(*line);
    if (!it_out->lbl || !*it_out->lbl)
        NM_ERR_RET(true, "field 3: expected label, got end of line");

    nm_err_set(NULL);
    return true;
}

static bool nm_config_parse__line_chain(const char *type, char **line, nm_menu_action_t *act_out) {
    if (strncmp(type, "chain_", 5)) {
        nm_err_set(NULL);
        return false;
    }

    bool p_on_success, p_on_failure;
    if (!strcmp(type, "chain_success")) {
        p_on_success = true;
        p_on_failure = false;
    } else if (!strcmp(type, "chain_always")) {
        p_on_success = true;
        p_on_failure = true;
    } else if (!strcmp(type, "chain_failure")) {
        p_on_success = false;
        p_on_failure = true;
    } else {
        nm_err_set(NULL);
        return false;
    }

    return nm_config_parse__lineend_action(2, line, p_on_success, p_on_failure, act_out);
}

static bool nm_config_parse__line_generator(const char *type, char **line, nm_generator_t *gn_out) {
    if (strcmp(type, "generator")) {
        nm_err_set(NULL);
        return false;
    }

    *gn_out = (nm_generator_t){0};

    char *s_loc = strtrim(strsep(line, ":"));
    if (!s_loc) NM_ERR_RET(true, "field 2: expected location, got end of line");
    #define X(name) \
    else if (!strcmp(s_loc, #name)) gn_out->loc = NM_MENU_LOCATION(name);
    NM_MENU_LOCATIONS
    #undef X
    else NM_ERR_RET(true, "field 2: unknown location '%s'", s_loc);

    char *s_generate = strtrim(strsep(line, ":"));
    if (!s_generate) NM_ERR_RET(true, "field 3: expected generator, got end of line");
    #define X(name) \
    else if (!strcmp(s_generate, #name)) gn_out->generate = NM_GENERATOR(name);
    NM_GENERATORS
    #undef X
    else NM_ERR_RET(true, "field 3: unknown generator '%s'", s_generate);

    char *p_arg = strtrim(*line); // note: optional
    if (p_arg) gn_out->arg = p_arg;

    gn_out->desc = s_generate;

    nm_err_set(NULL);
    return true;
}

static bool nm_config_parse__line_experimental(const char *type, char **line, nm_config_experimental_t *ex_out) {
    if (strcmp(type, "experimental")) {
        nm_err_set(NULL);
        return false;
    }

    *ex_out = (nm_config_experimental_t){0};

    ex_out->key = strtrim(strsep(line, ":"));
    if (!ex_out->key)
        NM_ERR_RET(true, "field 2: expected key, got end of line");

    ex_out->val = strtrim(strsep(line, ":"));
    if (!ex_out->val)
        NM_ERR_RET(true, "field 2: expected val, got end of line");

    nm_err_set(NULL);
    return true;
}

static bool nm_config_parse__lineend_action(int field, char **line, bool p_on_success, bool p_on_failure, nm_menu_action_t *act_out) {
    *act_out = (nm_menu_action_t){0};

    char *s_act = strtrim(strsep(line, ":"));
    if (!s_act) NM_ERR_RET(true, "field %d: expected action, got end of line", field);
    #define X(name) \
    else if (!strcmp(s_act, #name)) act_out->act = NM_ACTION(name);
    NM_ACTIONS
    #undef X
    else NM_ERR_RET(true, "field %d: unknown action '%s'", field, s_act);

    // type: menu_item - field 5: argument
    char *p_arg = strtrim(*line);
    if (!p_arg) NM_ERR_RET(true, "field %d: expected argument, got end of line\n", field+1);
    act_out->arg = p_arg;

    act_out->on_success = p_on_success;
    act_out->on_failure = p_on_failure;

    nm_err_set(NULL);
    return true;
}

static nm_config_parse__append__ret_t nm_config_parse__append_item(nm_config_parse__state_t *restrict state, nm_menu_item_t *const restrict it) {
    nm_config_t    *cfg_n    = calloc(1, sizeof(nm_config_t));
    nm_menu_item_t *cfg_it_n = calloc(1, sizeof(nm_menu_item_t));

    if (!cfg_n || !cfg_it_n) {
        free(cfg_n);
        free(cfg_it_n);
        return NM_CONFIG_PARSE__APPEND__RET_ALLOC_ERROR;
    }

    *cfg_n = (nm_config_t){
        .type      = NM_CONFIG_TYPE_MENU_ITEM,
        .generated = false,
        .value     = { .menu_item = cfg_it_n },
        .next      = NULL,
    };

    *cfg_it_n = (nm_menu_item_t){
        .loc    = it->loc,
        .lbl    = strdup(it->lbl ? it->lbl : ""),
        .action = NULL,
        .kind    = it->kind,
        .submenu = it->submenu,
        .parent  = it->parent,
    };

    if (!cfg_it_n->lbl) {
        free(cfg_n);
        free(cfg_it_n);
        return NM_CONFIG_PARSE__APPEND__RET_ALLOC_ERROR;
    }

    if (state->cfg_c)
        state->cfg_c->next = cfg_n;
    else
        state->cfg_s = cfg_n;

    state->cfg_c    = cfg_n;
    state->cfg_it_c = cfg_it_n;

    state->cfg_it_act_s = NULL;
    state->cfg_it_act_c = NULL;
    state->cfg_gn_c     = NULL;
    state->cfg_ex_c     = NULL;

    return NM_CONFIG_PARSE__APPEND__RET_OK;
}

static nm_config_parse__append__ret_t nm_config_parse__append_action(nm_config_parse__state_t *restrict state, nm_menu_action_t *const restrict act) {
    if (!state->cfg_c || !state->cfg_it_c || state->cfg_gn_c)
        return NM_CONFIG_PARSE__APPEND__RET_ACTION_MUST_BE_AFTER_ITEM;

    nm_menu_action_t *cfg_it_act_n = calloc(1, sizeof(nm_menu_action_t));

    if (!cfg_it_act_n)
        return NM_CONFIG_PARSE__APPEND__RET_ALLOC_ERROR;

    *cfg_it_act_n = (nm_menu_action_t){
        .act        = act->act,
        .on_failure = act->on_failure,
        .on_success = act->on_success,
        .arg        = strdup(act->arg ? act->arg : ""),
        .next       = NULL,
    };

    if (!cfg_it_act_n->arg) {
        free(cfg_it_act_n);
        return NM_CONFIG_PARSE__APPEND__RET_ALLOC_ERROR;
    }

    if (!state->cfg_it_c->action)
        state->cfg_it_c->action = cfg_it_act_n;

    if (state->cfg_it_act_c)
        state->cfg_it_act_c->next = cfg_it_act_n;
    else
        state->cfg_it_act_s = cfg_it_act_n;

    state->cfg_it_act_c = cfg_it_act_n;

    return NM_CONFIG_PARSE__APPEND__RET_OK;
}

static nm_config_parse__append__ret_t nm_config_parse__append_generator(nm_config_parse__state_t *restrict state, nm_generator_t *const restrict gn) {
    nm_config_t    *cfg_n    = calloc(1, sizeof(nm_config_t));
    nm_generator_t *cfg_gn_n = calloc(1, sizeof(nm_generator_t));

    if (!cfg_n || !cfg_gn_n) {
        free(cfg_n);
        free(cfg_gn_n);
        return NM_CONFIG_PARSE__APPEND__RET_ALLOC_ERROR;
    }

    *cfg_n = (nm_config_t){
        .type      = NM_CONFIG_TYPE_GENERATOR,
        .generated = false,
        .value     = { .generator = cfg_gn_n },
        .next      = NULL,
    };

    *cfg_gn_n = (nm_generator_t){
        .desc     = strdup(gn->desc ? gn->desc : ""),
        .loc      = gn->loc,
        .parent   = gn->parent,
        .arg      = strdup(gn->arg ? gn->arg : ""),
        .generate = gn->generate,
    };

    if (!cfg_gn_n->desc || !cfg_gn_n->arg) {
        free(cfg_gn_n->desc);
        free(cfg_gn_n->arg);
        free(cfg_n);
        free(cfg_gn_n);
        return NM_CONFIG_PARSE__APPEND__RET_ALLOC_ERROR;
    }

    if (state->cfg_c)
        state->cfg_c->next = cfg_n;
    else
        state->cfg_s = cfg_n;

    state->cfg_c    = cfg_n;
    state->cfg_gn_c = cfg_gn_n;

    state->cfg_it_c     = NULL;
    state->cfg_it_act_s = NULL;
    state->cfg_it_act_c = NULL;
    state->cfg_ex_c     = NULL;

    return NM_CONFIG_PARSE__APPEND__RET_OK;
}

static nm_config_parse__append__ret_t nm_config_parse__append_experimental(nm_config_parse__state_t *restrict state, nm_config_experimental_t *const restrict ex) {
    nm_config_t              *cfg_n    = calloc(1, sizeof(nm_config_t));
    nm_config_experimental_t *cfg_ex_n = calloc(1, sizeof(nm_config_experimental_t));

    if (!cfg_n || !cfg_ex_n) {
        free(cfg_n);
        free(cfg_ex_n);
        return NM_CONFIG_PARSE__APPEND__RET_ALLOC_ERROR;
    }

    *cfg_n = (nm_config_t){
        .type      = NM_CONFIG_TYPE_EXPERIMENTAL,
        .generated = false,
        .value     = { .experimental = cfg_ex_n },
        .next      = NULL,
    };

    *cfg_ex_n = (nm_config_experimental_t){
        .key = strdup(ex->key ? ex->key : ""),
        .val = strdup(ex->val ? ex->val : ""),
    };

    if (!cfg_ex_n->key || !cfg_ex_n->val) {
        free(cfg_ex_n->key);
        free(cfg_ex_n->val);
        free(cfg_n);
        free(cfg_ex_n);
        return NM_CONFIG_PARSE__APPEND__RET_ALLOC_ERROR;
    }

    if (state->cfg_c)
        state->cfg_c->next = cfg_n;
    else
        state->cfg_s = cfg_n;

    state->cfg_c    = cfg_n;
    state->cfg_ex_c = cfg_ex_n;

    state->cfg_it_c     = NULL;
    state->cfg_it_act_s = NULL;
    state->cfg_it_act_c = NULL;
    state->cfg_gn_c     = NULL;

    return NM_CONFIG_PARSE__APPEND__RET_OK;
}

bool nm_config_generate(nm_config_t *cfg, bool force_update) {
    bool changed = false;

    NM_LOG("config: running generators");
    for (nm_config_t *cur = cfg; cur; cur = cur->next) {
        if (cur->type == NM_CONFIG_TYPE_GENERATOR) {
            NM_LOG("config: running generator %s:%s", cur->value.generator->desc, cur->value.generator->arg);

            if (force_update)
                cur->value.generator->time = (struct timespec){0, 0};

            size_t sz;
            nm_menu_item_t **items = nm_generator_do(cur->value.generator, &sz);
            if (!items) {
                NM_LOG("config: ... no new items generated");
                if (force_update)
                    NM_LOG("config: ... possible bug: no items were generated even with force_update");
                continue;
            }

            NM_LOG("config: ... %zu items generated, removing previously generated items and replacing with new ones", sz);

            changed = true;

            // remove all generated items immediately after the generator
            for (nm_config_t *t_prev = cur, *t_cur = cur->next; t_cur && t_cur->generated; t_cur = t_cur->next) {
                t_prev->next = t_cur->next; // skip the generated item
                t_cur->next = NULL; // so we only free that item
                nm_config_free(t_cur);
                t_cur = t_prev; // continue with the new current item
            }

            // add the new ones
            for (ssize_t i = sz-1; i >= 0; i--) {
                nm_config_t *tmp = calloc(1, sizeof(nm_config_t));
                tmp->type = NM_CONFIG_TYPE_MENU_ITEM;
                tmp->value.menu_item = items[i];
                tmp->generated = true;
                tmp->next = cur->next;
                cur->next = tmp;
            }
            free(items);
        }
    }

    NM_LOG("config: generated items");
    for (nm_config_t *cur = cfg; cur; cur = cur->next) {
        if (cur->generated) {
            switch (cur->type) {
            case NM_CONFIG_TYPE_MENU_ITEM:
                NM_LOG("cfg(NM_CONFIG_TYPE_MENU_ITEM) : %d:%s",
                    cur->value.menu_item->loc,
                    cur->value.menu_item->lbl);
                for (nm_menu_action_t *cur_act = cur->value.menu_item->action; cur_act; cur_act = cur_act->next)
                    NM_LOG("...cfg(NM_CONFIG_TYPE_MENU_ITEM) (%s%s%s) : %p:%s",
                        cur_act->on_success ? "on_success" : "",
                        (cur_act->on_success && cur_act->on_failure) ? ", " : "",
                        cur_act->on_failure ? "on_failure" : "",
                        cur_act->act,
                        cur_act->arg);
                break;
            case NM_CONFIG_TYPE_GENERATOR:
                NM_LOG("cfg(NM_CONFIG_TYPE_GENERATOR) : %d:%s(%p):%s",
                    cur->value.generator->loc,
                    cur->value.generator->desc,
                    cur->value.generator->generate,
                    cur->value.generator->arg);
                break;
            case NM_CONFIG_TYPE_EXPERIMENTAL:
                NM_LOG("cfg(NM_CONFIG_TYPE_EXPERIMENTAL) : %s:%s",
                    cur->value.experimental->key,
                    cur->value.experimental->val);
                break;
            }
        }
    }

    return changed;
}

nm_menu_item_t **nm_config_get_menu(nm_config_t *cfg, size_t *n_out) {
    *n_out = 0;
    for (nm_config_t *cur = cfg; cur; cur = cur->next)
        if (cur->type == NM_CONFIG_TYPE_MENU_ITEM)
            (*n_out)++;

    nm_menu_item_t **it = calloc(*n_out, sizeof(nm_menu_item_t*));
    if (!it)
        return NULL;

    nm_menu_item_t **tmp = it;
    for (nm_config_t *cur = cfg; cur; cur = cur->next)
        if (cur->type == NM_CONFIG_TYPE_MENU_ITEM)
           *(tmp++) = cur->value.menu_item;

    return it;
}

const char *nm_config_experimental(nm_config_t *cfg, const char *key) {
    if (key)
        for (nm_config_t *cur = cfg; cur; cur = cur->next)
            if (cur->type == NM_CONFIG_TYPE_EXPERIMENTAL)
                if (!strcmp(cur->value.experimental->key, key))
                    return cur->value.experimental->val;
    return NULL;
}

void nm_config_free(nm_config_t *cfg) {
    while (cfg) {
        nm_config_t *n = cfg->next;

        switch (cfg->type) {
        case NM_CONFIG_TYPE_MENU_ITEM:
            free(cfg->value.menu_item->lbl);
            if (cfg->value.menu_item->action) {
                nm_menu_action_t *cur = cfg->value.menu_item->action;
                nm_menu_action_t *tmp;
                while (cur) {
                    tmp = cur;
                    cur = cur->next;
                    free(tmp->arg);
                    free(tmp);
                }
            }
            free(cfg->value.menu_item);
            break;
        case NM_CONFIG_TYPE_GENERATOR:
            free(cfg->value.generator->arg);
            free(cfg->value.generator->desc);
            free(cfg->value.generator);
            break;
        case NM_CONFIG_TYPE_EXPERIMENTAL:
            free(cfg->value.experimental->key);
            free(cfg->value.experimental->val);
            free(cfg->value.experimental);
            break;
        }
        free(cfg);

        cfg = n;
    }
}

// note: not thread safe
static nm_config_file_t  *nm_global_menu_config_files = NULL; // updated in-place by nm_global_config_update
static      nm_config_t  *nm_global_menu_config       = NULL; // updated by nm_global_config_update, replaced by nm_global_config_replace, NULL on error
static   nm_menu_item_t **nm_global_menu_config_items = NULL; // updated by nm_global_config_replace to an error message or the items from nm_global_menu_config
static           size_t   nm_global_menu_config_n     = 0;    // ^
static              int   nm_global_menu_config_rev   = -1;   // incremented by nm_global_config_update whenever the config items change for any reason
static             bool   nm_global_menu_config_lock  = false; // set by nm_global_config_lock

int nm_global_config_revision() {
    return nm_global_menu_config_rev;
}

void nm_global_config_lock(bool lock) {
    nm_global_menu_config_lock = lock;
}

bool nm_global_config_main_needed() {
    bool other = false;
    for (size_t i = 0; i < nm_global_menu_config_n; i++) {
        switch (nm_global_menu_config_items[i]->loc) {
        case NM_MENU_LOCATION(main):
            return true;
        case NM_MENU_LOCATION(reader):
        case NM_MENU_LOCATION(browser):
        case NM_MENU_LOCATION(library):
        case NM_MENU_LOCATION(selection):
        case NM_MENU_LOCATION(selection_search):
            other = true;
            break;
        default:
            break;
        }
    }
    return !other;
}

nm_menu_item_t **nm_global_config_items(size_t *n_out) {
    if (n_out)
        *n_out = nm_global_menu_config_n;
    return nm_global_menu_config_items;
}

const char *nm_global_config_experimental(const char *key) {
    return nm_config_experimental(nm_global_menu_config, key);
}

static void nm_global_config_replace(nm_config_t *cfg, const char *err) {
    // if there isn't a config, the items are from the last error, so they aren't
    // freed with it
    if (!nm_global_menu_config && nm_global_menu_config_items) {
        for (size_t i = 0; i < nm_global_menu_config_n; i++) {
            nm_menu_item_t *it = nm_global_menu_config_items[i];
            free(it->action->arg);
            free(it->action);
            free(it->lbl);
            free(it);
        }
    }

    if (nm_global_menu_config_n)
        nm_global_menu_config_n = 0;

    if (nm_global_menu_config_items) {
        free(nm_global_menu_config_items);
        nm_global_menu_config_items = NULL;
    }

    if (nm_global_menu_config) {
        nm_config_free(nm_global_menu_config);
        nm_global_menu_config = NULL;
    }

    if (err && cfg)
        nm_config_free(cfg);

    // this isn't strictly necessary, but we should always try to reparse it
    // every time just in case the error was temporary
    if (err && nm_global_menu_config_files) {
        nm_config_files_free(nm_global_menu_config_files);
        nm_global_menu_config_files = NULL;
    }

    if (err) {
        nm_global_menu_config_n        = 2;
        nm_global_menu_config_items    = calloc(nm_global_menu_config_n, sizeof(nm_menu_item_t*));
        nm_global_menu_config_items[0] = calloc(1, sizeof(nm_menu_item_t));
        nm_global_menu_config_items[0]->loc = NM_MENU_LOCATION(main);
        nm_global_menu_config_items[0]->lbl = strdup("Config Error");
        nm_global_menu_config_items[0]->action = calloc(1, sizeof(nm_menu_action_t));
        nm_global_menu_config_items[0]->action->arg = strdup(err);
        nm_global_menu_config_items[0]->action->act = NM_ACTION(dbg_msg);
        nm_global_menu_config_items[0]->action->on_failure = true;
        nm_global_menu_config_items[0]->action->on_success = true;
        nm_global_menu_config_items[1] = calloc(1, sizeof(nm_menu_item_t));
        nm_global_menu_config_items[1]->loc = NM_MENU_LOCATION(main);
        nm_global_menu_config_items[1]->lbl = strdup("Uninstall");
        nm_global_menu_config_items[1]->action = calloc(1, sizeof(nm_menu_action_t));
        nm_global_menu_config_items[1]->action->arg = strdup(err);
        nm_global_menu_config_items[1]->action->act = NM_ACTION(uninstall);
        nm_global_menu_config_items[1]->action->on_failure = true;
        nm_global_menu_config_items[1]->action->on_success = true;
        return;
    }

    nm_global_menu_config = cfg;
    nm_global_menu_config_items = nm_config_get_menu(cfg, &nm_global_menu_config_n);
    if (!nm_global_menu_config_items)
        NM_LOG("could not allocate memory");
}

int nm_global_config_update() {
    if (nm_global_menu_config_lock) {
        NM_LOG("global: config is in use, not updating");
        nm_err_set(NULL);
        return nm_global_menu_config_rev;
    }

    NM_LOG("global: scanning for config files");
    int state = nm_config_files_update(&nm_global_menu_config_files);
    if (state == -1) {
        const char *err = nm_err();
        NM_LOG("... error: %s", err);
        NM_LOG("global: freeing old config and replacing with error item");
        nm_global_config_replace(NULL, err);
        nm_global_menu_config_rev++;
        NM_ERR_RET(nm_global_menu_config_rev, "scan for config files: %s", err);
    }
    NM_LOG("global:%s changes detected", state == 0 ? "" : " no");

    if (state == 0) {
        NM_LOG("global: parsing new config");
        nm_config_t *cfg = nm_config_parse(nm_global_menu_config_files);
        if (!cfg) {
            const char *err = nm_err();
            NM_LOG("... error: %s", err);
            NM_LOG("global: freeing old config and replacing with error item");
            nm_global_config_replace(NULL, err);
            nm_global_menu_config_rev++;
            NM_ERR_RET(nm_global_menu_config_rev, "parse config files: %s", err);
        }

        NM_LOG("global: config updated, freeing old config and replacing with new one");
        nm_global_config_replace(cfg, NULL);
        nm_global_menu_config_rev++;
        NM_LOG("global: done swapping config");
    }

    NM_LOG("global: running generators");
    bool g_updated = nm_config_generate(nm_global_menu_config, false);
    NM_LOG("global:%s generators updated", g_updated ? "" : " no");

    if (g_updated) {
        NM_LOG("global: generators updated, freeing old items and replacing with new ones");

        if (nm_global_menu_config_n)
            nm_global_menu_config_n = 0;

        if (nm_global_menu_config_items) {
            free(nm_global_menu_config_items);
            nm_global_menu_config_items = NULL;
        }

        nm_global_menu_config_items = nm_config_get_menu(nm_global_menu_config, &nm_global_menu_config_n);
        if (!nm_global_menu_config_items) 
            NM_LOG("could not allocate memory");

        nm_global_menu_config_rev++;
        NM_LOG("done replacing items");
    }

    nm_err_set(NULL);
    return nm_global_menu_config_rev;
}
