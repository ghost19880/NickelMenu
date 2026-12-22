#ifndef NM_ARGTRANSFORM_H
#define NM_ARGTRANSFORM_H

#include <QString>

typedef struct {
    QString const& selection;
    // extra gets the value for the other substitutions (2-5). It is only called
    // if one is used. On error, it should set nm_err and return false.
    bool (*extra)(char c, QString *out);
} nm_selmenu_argtransform_data_t;

// _nm_selmenu_argtransform applies the substitutions for the selection menu to
// arg. The data must be a nm_selmenu_argtransform_data_t. It returns a malloc'd
// string, or NULL with nm_err set on error.
char *_nm_selmenu_argtransform(void *data, const char *arg);

#endif
