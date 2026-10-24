#pragma once

#include <QStringList>

#include "project.h"

// Commands that need no display, so agents and scripts can check, read,
// convert, and print schedules. Each takes --json, exits 0 or 1, and puts
// errors on stderr.
bool isCliCommand(const QString &word);
int runCli(const QStringList &arguments);
QString cliSummary();

// A made-up house build with some progress recorded, for trying the app.
Project exampleProject(const QDate &today);
