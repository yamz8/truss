#pragma once

#include <QByteArray>
#include <QStringList>

#include "project.h"

// Microsoft Project's XML interchange format (MSPDI), which Project, Primavera
// P6, Asta, and most construction schedulers read and write.
namespace MsProject {
bool looksLike(const QByteArray &data);
QByteArray write(const Project &project, const Schedule &schedule);
// Summary tasks keep their outline; links to or from them move to their
// subtasks, and each such change is listed in warnings.
bool read(const QByteArray &data, Project *project, QStringList *warnings, QString *error);
}
