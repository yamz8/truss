#include "project.h"

#include <QCoreApplication>
#include <QHash>
#include <QJsonArray>
#include <QSet>
#include <algorithm>

namespace {
int floorDiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

QString dateText(const QDate &date) { return date.isValid() ? date.toString(Qt::ISODate) : QString(); }
QDate dateFrom(const QJsonValue &value) { return QDate::fromString(value.toString(), Qt::ISODate); }
}

QString linkTypeName(LinkType type) {
    switch (type) {
    case LinkType::SS: return "SS";
    case LinkType::FF: return "FF";
    case LinkType::SF: return "SF";
    case LinkType::FS: break;
    }
    return "FS";
}

LinkType linkTypeFromName(const QString &name, bool *ok) {
    const QString upper = name.trimmed().toUpper();
    if (ok)
        *ok = true;
    if (upper == "SS") return LinkType::SS;
    if (upper == "FF") return LinkType::FF;
    if (upper == "SF") return LinkType::SF;
    if (ok && upper != "FS")
        *ok = false;
    return LinkType::FS;
}

QDate weekStart(const QDate &date) { return date.addDays(1 - date.dayOfWeek()); }

Calendar::Calendar(const QDate &anchor, int workdays)
    : m_anchor(anchor.isValid() ? anchor : QDate(2000, 1, 3)), m_workdays(workdays & 0x7f ? workdays & 0x7f : 0x1f) {
    m_perWeek = 0;
    for (int bit = 0; bit < 7; ++bit)
        m_perWeek += (m_workdays >> bit) & 1;
    // m_prefix[k] counts the working days among the first k days of any week
    // that starts on the anchor's weekday.
    for (int k = 0; k < 7; ++k)
        m_prefix[k + 1] = m_prefix[k] + ((m_workdays >> ((m_anchor.dayOfWeek() - 1 + k) % 7)) & 1);
}

bool Calendar::isWorkday(const QDate &date) const { return (m_workdays >> (date.dayOfWeek() - 1)) & 1; }

int Calendar::index(const QDate &date) const {
    const int days = int(m_anchor.daysTo(date));
    const int weeks = floorDiv(days, 7);
    return weeks * m_perWeek + m_prefix[days - weeks * 7];
}

QDate Calendar::date(int index) const {
    const int weeks = floorDiv(index, m_perWeek);
    int remaining = index - weeks * m_perWeek;
    QDate day = m_anchor.addDays(qint64(weeks) * 7);
    while (true) {
        if (isWorkday(day) && remaining-- == 0)
            return day;
        day = day.addDays(1);
    }
}

Project Project::blank(const QDate &start) {
    Project project;
    project.start = start;
    return project;
}

int Project::indexOf(int uid) const {
    for (int i = 0; i < tasks.size(); ++i)
        if (tasks[i].uid == uid)
            return i;
    return -1;
}

const Task *Project::find(int uid) const {
    const int row = indexOf(uid);
    return row < 0 ? nullptr : &tasks[row];
}

Task *Project::find(int uid) {
    const int row = indexOf(uid);
    return row < 0 ? nullptr : &tasks[row];
}

bool Project::isSummary(int row) const {
    return row >= 0 && row + 1 < tasks.size() && tasks[row + 1].level > tasks[row].level;
}

int Project::blockEnd(int row) const {
    int end = row;
    while (end + 1 < tasks.size() && tasks[end + 1].level > tasks[row].level)
        ++end;
    return end;
}

QList<int> Project::leavesUnder(int row) const {
    QList<int> leaves;
    for (int i = row + 1, end = blockEnd(row); i <= end; ++i)
        if (!isSummary(i))
            leaves << i;
    return leaves;
}

bool Project::hasBaseline() const {
    return std::any_of(tasks.begin(), tasks.end(), [](const Task &task) { return task.baselineFinish.isValid(); });
}

QDate Project::effectiveStatusDate() const { return statusDate.isValid() ? statusDate : QDate::currentDate(); }

bool Project::wouldCycle(int predecessorUid, int successorUid) const {
    if (predecessorUid == successorUid)
        return true;
    // A new link pred -> succ closes a loop if pred already follows succ.
    QHash<int, QList<int>> successors;
    for (const auto &task : tasks)
        for (const auto &link : task.links)
            successors[link.predecessor] << task.uid;
    QList<int> stack{successorUid};
    QSet<int> seen;
    while (!stack.isEmpty()) {
        const int uid = stack.takeLast();
        if (uid == predecessorUid)
            return true;
        if (seen.contains(uid))
            continue;
        seen.insert(uid);
        stack << successors.value(uid);
    }
    return false;
}

void Project::normalize() {
    QSet<int> uids;
    int highest = 0;
    for (auto &task : tasks) {
        if (task.uid <= 0 || uids.contains(task.uid))
            task.uid = 0;
        else
            uids.insert(task.uid);
        highest = std::max(highest, task.uid);
    }
    nextUid = std::max(nextUid, highest + 1);
    for (auto &task : tasks)
        if (task.uid == 0) {
            task.uid = nextUid++;
            uids.insert(task.uid);
        }

    for (int i = 0; i < tasks.size(); ++i) {
        const int above = i == 0 ? -1 : tasks[i - 1].level;
        tasks[i].level = std::clamp(tasks[i].level, 0, above + 1);
        tasks[i].duration = std::max(0, tasks[i].duration);
        tasks[i].percent = std::clamp(tasks[i].percent, 0, 100);
    }

    for (int i = 0; i < tasks.size(); ++i) {
        auto &task = tasks[i];
        if (isSummary(i)) {
            task.links.clear();
            continue;
        }
        QSet<int> seen;
        QList<Link> kept;
        for (const auto &link : task.links) {
            const int row = indexOf(link.predecessor);
            if (row < 0 || row == i || isSummary(row) || seen.contains(link.predecessor))
                continue;
            seen.insert(link.predecessor);
            kept << link;
        }
        task.links = kept;
    }
}

Schedule Project::schedule() const {
    Schedule result;
    const int count = tasks.size();
    result.rows.resize(count);
    const Calendar cal = calendar();

    QHash<int, int> rowOf;
    for (int i = 0; i < count; ++i)
        rowOf.insert(tasks[i].uid, i);

    // Only working rows take part in the network; summaries roll up after.
    QList<QList<QPair<int, Link>>> successors(count);
    QList<int> indegree(count, 0);
    QList<bool> leaf(count, false);
    for (int i = 0; i < count; ++i)
        leaf[i] = !isSummary(i);
    for (int i = 0; i < count; ++i) {
        if (!leaf[i])
            continue;
        for (const auto &link : tasks[i].links) {
            const int p = rowOf.value(link.predecessor, -1);
            if (p < 0 || p == i || !leaf[p])
                continue;
            successors[p] << qMakePair(i, link);
            ++indegree[i];
        }
    }

    QList<int> order;
    QList<int> ready;
    for (int i = 0; i < count; ++i)
        if (leaf[i] && indegree[i] == 0)
            ready << i;
    while (!ready.isEmpty()) {
        const int row = ready.takeFirst();
        order << row;
        for (const auto &edge : successors[row])
            if (--indegree[edge.first] == 0)
                ready << edge.first;
    }
    // Rows left over sit on a loop. They still get dates, so the chart shows
    // them, but the schedule says what is wrong.
    QStringList looped;
    for (int i = 0; i < count; ++i)
        if (leaf[i] && indegree[i] > 0) {
            order << i;
            looped << QString::number(i + 1);
        }
    if (!looped.isEmpty())
        result.error = QCoreApplication::translate("Project", "Dependency loop through rows %1").arg(looped.join(", "));

    // Progress is recorded through the end of the status date, so remaining
    // work picks up on the next working day.
    const int statusIndex = cal.index(effectiveStatusDate().addDays(1));
    QList<int> duration(count, 0);
    for (int row : order) {
        const Task &task = tasks[row];
        Scheduled &s = result.rows[row];
        int dur = task.duration;
        int es = 0;
        bool fromFinish = false;
        auto push = [&](int bound, bool finishDriven) {
            if (bound > es) {
                es = bound;
                fromFinish = finishDriven;
            } else if (bound == es && finishDriven) {
                fromFinish = true;
            }
        };
        if (task.constraint.isValid())
            push(cal.index(task.constraint), false);
        for (const auto &link : task.links) {
            const int p = rowOf.value(link.predecessor, -1);
            if (p < 0 || p == row || !leaf[p])
                continue;
            const Scheduled &ps = result.rows[p];
            switch (link.type) {
            case LinkType::FS: push(ps.ef + link.lag, true); break;
            case LinkType::SS: push(ps.es + link.lag, false); break;
            case LinkType::FF: push(ps.ef + link.lag - dur, true); break;
            case LinkType::SF: push(ps.es + link.lag - dur, false); break;
            }
        }
        const QDate happened = task.actualFinish.isValid() ? task.actualFinish : task.actualStart;
        const bool reached = task.duration == 0 && happened.isValid();
        if (reached) {
            // A milestone that happened is a point in time.
            es = cal.index(happened);
            fromFinish = false;
        } else if (task.actualStart.isValid()) {
            // Recorded actuals override the logic: the work happened when it happened.
            es = cal.index(task.actualStart);
            fromFinish = false;
        } else if (!task.actualFinish.isValid() && task.percent < 100 && es < statusIndex) {
            // Work that hasn't started can't happen before the status date.
            es = statusIndex;
            fromFinish = false;
        }
        int ef = es + dur;
        if (reached) {
            ef = es;
        } else if (task.actualFinish.isValid()) {
            ef = cal.index(task.actualFinish.addDays(1));
            if (task.actualStart.isValid())
                dur = std::max(0, ef - es);
            else
                es = ef - dur;
        } else if (task.actualStart.isValid() && task.percent < 100) {
            // What's left of work in progress runs on from the status date.
            const int remaining = (dur * (100 - std::max(0, task.percent)) + 99) / 100;
            ef = std::max(ef, statusIndex + remaining);
            dur = ef - es;
        }
        duration[row] = dur;
        s.es = es;
        s.ef = ef;
        s.done = task.actualFinish.isValid() || task.percent >= 100;
        s.percent = s.done ? 100 : task.percent;
        s.atFinish = dur == 0 && fromFinish && es > 0;
        if (reached) {
            s.start = s.finish = happened;
        } else {
            s.start = task.actualStart.isValid() ? task.actualStart : cal.date(es);
            if (task.actualFinish.isValid())
                s.finish = task.actualFinish;
            else if (dur > 0)
                s.finish = cal.date(ef - 1);
            else
                s.finish = s.atFinish ? cal.date(es - 1) : s.start;
            if (dur == 0 && s.atFinish && !task.actualStart.isValid())
                s.start = s.finish;
        }
    }

    int end = 0;
    bool any = false;
    for (int row : order) {
        end = any ? std::max(end, result.rows[row].ef) : result.rows[row].ef;
        any = true;
    }

    for (int k = order.size() - 1; k >= 0; --k) {
        const int row = order[k];
        Scheduled &s = result.rows[row];
        const int dur = duration[row];
        int lf = end;
        for (const auto &edge : successors[row]) {
            const Scheduled &ss = result.rows[edge.first];
            const int lag = edge.second.lag;
            switch (edge.second.type) {
            case LinkType::FS: lf = std::min(lf, ss.ls - lag); break;
            case LinkType::SS: lf = std::min(lf, ss.ls - lag + dur); break;
            case LinkType::FF: lf = std::min(lf, ss.lf - lag); break;
            case LinkType::SF: lf = std::min(lf, ss.lf - lag + dur); break;
            }
        }
        s.lf = lf;
        s.ls = lf - dur;
        s.totalFloat = s.ls - s.es;
        s.critical = !s.done && s.totalFloat <= 0;
        result.criticalCount += s.critical;
    }

    for (int i = count - 1; i >= 0; --i) {
        if (leaf[i])
            continue;
        Scheduled &s = result.rows[i];
        s.summary = true;
        const auto leaves = leavesUnder(i);
        bool first = true;
        double weighted = 0, weight = 0;
        s.done = true;
        for (int l : leaves) {
            const Scheduled &c = result.rows[l];
            if (first) {
                s.es = c.es; s.ef = c.ef; s.ls = c.ls; s.lf = c.lf;
                s.start = c.start; s.finish = c.finish;
                first = false;
            }
            s.es = std::min(s.es, c.es);
            s.ef = std::max(s.ef, c.ef);
            s.ls = std::min(s.ls, c.ls);
            s.lf = std::max(s.lf, c.lf);
            s.start = std::min(s.start, c.start);
            s.finish = std::max(s.finish, c.finish);
            s.done = s.done && c.done;
            const double w = std::max(1, duration[l]);
            weighted += w * c.percent;
            weight += w;
        }
        s.percent = weight > 0 ? int(weighted / weight + 0.5) : 0;
        s.totalFloat = s.ls - s.es;
    }

    result.start = start;
    result.finish = start;
    bool firstRow = true;
    for (int row : order) {
        const Scheduled &s = result.rows[row];
        result.start = firstRow ? s.start : std::min(result.start, s.start);
        result.finish = firstRow ? s.finish : std::max(result.finish, s.finish);
        firstRow = false;
    }
    return result;
}

void Project::setBaseline(const Schedule &schedule) {
    for (int i = 0; i < tasks.size() && i < schedule.rows.size(); ++i) {
        tasks[i].baselineStart = schedule.rows[i].start;
        tasks[i].baselineFinish = schedule.rows[i].finish;
    }
}

QList<int> Project::lookaheadRows(const Schedule &schedule, const QDate &from, int days) const {
    const QDate to = from.addDays(days - 1);
    QList<bool> keep(tasks.size(), false);
    for (int i = 0; i < tasks.size(); ++i) {
        if (isSummary(i) || i >= schedule.rows.size())
            continue;
        const Scheduled &s = schedule.rows[i];
        if (s.start > to || s.finish < from)
            continue;
        keep[i] = true;
        // Walk up to every summary that contains this row.
        int level = tasks[i].level;
        for (int j = i - 1; j >= 0 && level > 0; --j)
            if (tasks[j].level < level) {
                keep[j] = true;
                level = tasks[j].level;
            }
    }
    QList<int> rows;
    for (int i = 0; i < keep.size(); ++i)
        if (keep[i])
            rows << i;
    return rows;
}

QJsonObject Project::toJson() const {
    QJsonArray days;
    for (int bit = 0; bit < 7; ++bit)
        if ((workdays >> bit) & 1)
            days << bit + 1;
    QJsonArray list;
    for (const auto &task : tasks) {
        QJsonObject object{{"uid", task.uid}, {"name", task.name}, {"duration", task.duration}};
        if (task.level)
            object["level"] = task.level;
        if (task.constraint.isValid())
            object["startNoEarlierThan"] = dateText(task.constraint);
        if (task.percent)
            object["percent"] = task.percent;
        if (task.actualStart.isValid())
            object["actualStart"] = dateText(task.actualStart);
        if (task.actualFinish.isValid())
            object["actualFinish"] = dateText(task.actualFinish);
        if (task.baselineStart.isValid())
            object["baselineStart"] = dateText(task.baselineStart);
        if (task.baselineFinish.isValid())
            object["baselineFinish"] = dateText(task.baselineFinish);
        if (!task.notes.isEmpty())
            object["notes"] = task.notes;
        if (!task.links.isEmpty()) {
            QJsonArray links;
            for (const auto &link : task.links) {
                QJsonObject l{{"predecessor", link.predecessor}, {"type", linkTypeName(link.type)}};
                if (link.lag)
                    l["lag"] = link.lag;
                links << l;
            }
            object["predecessors"] = links;
        }
        list << object;
    }
    QJsonObject object{{"format", "truss"}, {"version", 1}, {"name", name}, {"start", dateText(start)},
                       {"workdays", days}, {"tasks", list}};
    if (statusDate.isValid())
        object["statusDate"] = dateText(statusDate);
    return object;
}

bool Project::fromJson(const QJsonObject &object, Project *project, QString *error) {
    auto fail = [&](const QString &message) {
        if (error)
            *error = message;
        return false;
    };
    if (object.value("format").toString() != "truss")
        return fail("Not a truss schedule");
    if (object.value("version").toInt(1) > 1)
        return fail("Made by a newer version of truss");
    Project result;
    result.name = object.value("name").toString();
    result.start = dateFrom(object.value("start"));
    if (!result.start.isValid())
        return fail("The schedule has no valid start date");
    result.statusDate = dateFrom(object.value("statusDate"));
    if (object.contains("workdays")) {
        result.workdays = 0;
        for (const auto &day : object.value("workdays").toArray())
            if (day.toInt() >= 1 && day.toInt() <= 7)
                result.workdays |= 1 << (day.toInt() - 1);
        if (!result.workdays)
            return fail("The schedule has no working days");
    }
    for (const auto &value : object.value("tasks").toArray()) {
        const QJsonObject t = value.toObject();
        Task task;
        task.uid = t.value("uid").toInt();
        task.name = t.value("name").toString();
        task.level = t.value("level").toInt();
        task.duration = t.value("duration").toInt(1);
        task.constraint = dateFrom(t.value("startNoEarlierThan"));
        task.percent = t.value("percent").toInt();
        task.actualStart = dateFrom(t.value("actualStart"));
        task.actualFinish = dateFrom(t.value("actualFinish"));
        task.baselineStart = dateFrom(t.value("baselineStart"));
        task.baselineFinish = dateFrom(t.value("baselineFinish"));
        task.notes = t.value("notes").toString();
        for (const auto &l : t.value("predecessors").toArray()) {
            const QJsonObject o = l.toObject();
            bool ok = true;
            Link link{o.value("predecessor").toInt(), linkTypeFromName(o.value("type").toString("FS"), &ok),
                      o.value("lag").toInt()};
            if (!ok)
                return fail(QString("Task %1 has an unknown link type %2").arg(task.uid).arg(o.value("type").toString()));
            task.links << link;
        }
        result.tasks << task;
    }
    result.normalize();
    *project = result;
    return true;
}
