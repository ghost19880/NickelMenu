// Tests for the selection menu substitutions.
#include <QString>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "argtransform.h"
#include "util.h"

static int failed = 0;

static bool extra(char c, QString *out) {
    if (c == '5') {
        nm_err_set("no book");
        return false;
    }
    *out = c == '2' ? QStringLiteral("Ch. 1") : c == '3' ? QStringLiteral("It's a Book") : QStringLiteral("An Author");
    return true;
}

static void check(const char *arg, const char *selection, const char *expected) {
    QString s = QString::fromUtf8(selection);
    nm_selmenu_argtransform_data_t data = {s, extra};
    char *res = _nm_selmenu_argtransform(&data, arg);
    if (!res != !expected || (res && strcmp(res, expected))) {
        fprintf(stderr, "failed: '%s' with '%s': expected '%s', got '%s'\n", arg, selection, expected ? expected : "(error)", res ? res : "(error)");
        failed++;
    }
    if (!res && !nm_err()) {
        fprintf(stderr, "failed: '%s': no error set\n", arg);
        failed++;
    }
    free(res);
}

int main() {
    check("no substitutions", "x", "no substitutions");
    check("<{1||}> {1|A|}", "aB", "<aB> AB");
    check("{1|a|}", "\xc3\x89T\xc3\x89", "\xc3\xa9t\xc3\xa9");
    check("{1|f|}", "one two", "one");
    check("{1|n|}", "a-b c1", "abc1");
    check("{1|s|}", "  a  b ", "a  b");
    check("{1|S|}", "  a  b ", "a b");
    check("{1|u|}", "a b c", "a_b_c");
    check("{1|u|}", "", "");
    check("{1|w|}", "a b c", "abc");
    check("{1|x|}", "a b", "a b");
    check("{1|x|}", "", nullptr);
    check("{1|sx|}", "  ", nullptr);
    check("{1||\"}", "a\"b\\c\nd", "a\\\"b\\\\c\\nd");
    check("'{1||$}'", "it's", "'it'\"'\"'s'");
    check("{1||%}", "a b&c", "a%20b%26c");
    check("{1|S|%}+{3|S|%}", "a b", "a%20b+It%27s%20a%20Book");
    check("{2||}/{3||$}/{4|a|}", "x", "Ch. 1/It'\"'\"'s a Book/an author");
    check("{5||}", "x", nullptr);
    check("{6||}", "x", "{6||}");
    {
        QString s = QStringLiteral("x");
        nm_selmenu_argtransform_data_t data = {s, nullptr};
        if (_nm_selmenu_argtransform(&data, "{3||}") || !nm_err()) {
            fprintf(stderr, "failed: extra substitution without a function should fail\n");
            failed++;
        }
    }
    check("{1||}", "{1||}", "{1||}"); // the result must not be substituted again
    printf("argtransform: %s (%d failed)\n", failed ? "FAIL" : "ok", failed);
    return !!failed;
}
