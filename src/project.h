#pragma once

#include <QDate>
#include <QJsonObject>
#include <QList>
#include <QString>

// A dependency on another task, stored on the successor. Lag is in working
// days and may be negative (a lead).
enum class LinkType { FS, SS, FF, SF };

struct Link {
    int predecessor = 0;
    LinkType type = LinkType::FS;
    int lag = 0;
};

QString linkTypeName(LinkType type);
LinkType linkTypeFromName(const QString &name, bool *ok = nullptr);

// One row of the schedule. A task with a duration of zero is a milestone; a
// task followed by deeper-indented rows is a summary, and its dates roll up
// from them instead of being scheduled.
struct Task {
    int uid = 0;
    QString name;
    int level = 0;
    int duration = 1;
    QDate constraint;
    int percent = 0;
    QDate actualStart;
    QDate actualFinish;
    QDate baselineStart;
    QDate baselineFinish;
    QString notes;
    QList<Link> links;
};

// Working days as a weekly pattern, counted from an anchor date, so turning
// a date into a working-day index and back is constant time either way.
class Calendar {
public:
    Calendar(const QDate &anchor, int workdays);

    bool isWorkday(const QDate &date) const;
    // Working days in [anchor, date), negative before the anchor. A date that
    // isn't a working day gets the index of the next working day.
    int index(const QDate &date) const;
    // The working day with this index.
    QDate date(int index) const;
    QDate nextWorkday(const QDate &date) const { return this->date(index(date)); }

private:
    QDate m_anchor;
    int m_workdays;
    int m_perWeek;
    int m_prefix[8] = {};
};

// The computed dates of one row. Indices are working days from the project
// start; finishes are exclusive, so a one-day task has ef == es + 1.
struct Scheduled {
    int es = 0, ef = 0, ls = 0, lf = 0;
    QDate start, finish;
    int totalFloat = 0;
    bool critical = false;
    bool summary = false;
    bool done = false;
    int percent = 0;
    // A milestone pushed by a finish (FS or FF) sits at the end of the day
    // its predecessor finishes, the way the trades read it.
    bool atFinish = false;
};

struct Schedule {
    QList<Scheduled> rows;
    QDate start, finish;
    int criticalCount = 0;
    QString error;
};

struct Project {
    QString name;
    QDate start;
    QDate statusDate;
    int workdays = 0x1f; // Bit 0 is Monday, bit 6 Sunday.
    int nextUid = 1;
    QList<Task> tasks;

    static Project blank(const QDate &start);

    int indexOf(int uid) const;
    const Task *find(int uid) const;
    Task *find(int uid);
    bool isSummary(int row) const;
    // The last row of the row's block: itself and everything indented under it.
    int blockEnd(int row) const;
    QList<int> leavesUnder(int row) const;
    bool hasBaseline() const;

    Calendar calendar() const { return Calendar(start, workdays); }
    QDate effectiveStatusDate() const;
    bool wouldCycle(int predecessorUid, int successorUid) const;
    // Drops links that point at missing rows, at summaries, or at themselves,
    // and keeps every level at most one deeper than the row above it.
    void normalize();

    Schedule schedule() const;
    void setBaseline(const Schedule &schedule);
    // Rows to show in a look-ahead window: work that touches it, plus the
    // summaries above that work so it stays in context.
    QList<int> lookaheadRows(const Schedule &schedule, const QDate &from, int days = 21) const;

    QJsonObject toJson() const;
    static bool fromJson(const QJsonObject &object, Project *project, QString *error);
};

QDate weekStart(const QDate &date);
