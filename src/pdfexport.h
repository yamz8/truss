#pragma once

#include <QDate>
#include <QString>

#include "project.h"

namespace PdfExport {
// Prints the whole schedule, or the three weeks from lookaheadStart, on as
// many landscape pages as the rows need: Tabloid where Letter is the norm,
// A3 elsewhere. Writes beside the target and renames, so a failed export
// never leaves half a file.
bool write(const Project &project, const Schedule &schedule, const QString &path, bool lookahead,
           const QDate &lookaheadStart, QString *error);
}
