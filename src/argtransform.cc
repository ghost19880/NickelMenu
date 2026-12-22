#include <QRegularExpression>
#include <QRegularExpressionMatch>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <cstring>

#include "argtransform.h"
#include "util.h"

char *_nm_selmenu_argtransform(void *data, const char *arg) {
    nm_selmenu_argtransform_data_t *d = (nm_selmenu_argtransform_data_t*)(data);

    QString src = QString::fromUtf8(arg), res;
    QRegularExpression re = QRegularExpression("\\{([1-5])\\|([aAfnsSuwx]*)\\|([\"$%]*)\\}");

    for (QStringRef x = src.midRef(0); x.length() > 0;) {
        QRegularExpressionMatch m = re.match(x.toString());

        if (!m.hasMatch()) {
            res += x;
            x = x.mid(x.length());
            continue;
        }

        QString tmp;

        for (int k = 0; k < m.capturedLength(1); k++) {
            switch (m.capturedRef(1).at(k).toLatin1()) {
            case '1': tmp = d->selection; break;
            default:
                if (!d->extra) {
                    nm_err_set("argtransform: %s is not supported here", qPrintable(m.capturedRef(0).toString()));
                    return NULL;
                }
                if (!d->extra(m.capturedRef(1).at(k).toLatin1(), &tmp))
                    return NULL; // the error is passed on
                break;
            }
        }

        for (int k = 0; k < m.capturedLength(2); k++) {
            switch (m.capturedRef(2).at(k).toLatin1()) {
            case 'a': tmp = tmp.toLower(); break;
            case 'A': tmp = tmp.toUpper(); break;
            case 'f': tmp = tmp.split(QRegularExpression("\\s")).first(); break;
            case 'n': tmp = tmp.remove(QRegularExpression("[^0-9a-zA-Z]")); break;
            case 's': tmp = tmp.trimmed(); break;
            case 'S': tmp = tmp.simplified(); break;
            case 'x': if (tmp.length() == 0) { nm_err_set("argtransform: empty substitution result for %s", qPrintable(m.capturedRef(0).toString())); return NULL; }; break;
            case 'w': tmp = tmp.remove(QRegularExpression("\\s")); break;
            case 'u': tmp = tmp.replace(QRegularExpression("\\s"), "_"); break;
            }
        }

        for (int k = 0; k < m.capturedLength(3); k++) {
            switch (m.capturedRef(3).at(k).toLatin1()) {
            case '"':
                tmp = tmp
                    .replace("\\", "\\\\") // must be first, or it will escape the other escapes
                    .replace("\"", "\\\"")
                    .replace("\n", "\\n")
                    .replace("\b", "\\b")
                    .replace("\t", "\\t")
                    .replace("\f", "\\f")
                    .replace("\r", "\\r");
                break;
            case '$':
                tmp = tmp.replace("'", "'\"'\"'");
                break;
            case '%':
                tmp = QUrl::toPercentEncoding(tmp);
                break;
            }
        }

        res += x.left(m.capturedStart());
        res += tmp;
        x = x.mid(m.capturedEnd());
    }

    char *x = strdup(res.toUtf8().data());
    if (!x)
        nm_err_set("argtransform: could not allocate memory: %m");
    return x;
}
