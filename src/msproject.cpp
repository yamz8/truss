#include "msproject.h"

#include <QDomDocument>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QXmlStreamWriter>
#include <algorithm>
#include <cmath>

namespace {
const int minutesPerDay = 480;

QString startTime(const QDate &date) { return date.toString(Qt::ISODate) + "T08:00:00"; }
QString finishTime(const QDate &date) { return date.toString(Qt::ISODate) + "T17:00:00"; }
QString duration(int days) { return QString("PT%1H0M0S").arg(days * minutesPerDay / 60); }

int typeCode(LinkType type) {
    switch (type) {
    case LinkType::FF: return 0;
    case LinkType::SF: return 2;
    case LinkType::SS: return 3;
    case LinkType::FS: break;
    }
    return 1;
}

LinkType typeFromCode(int code) {
    switch (code) {
    case 0: return LinkType::FF;
    case 2: return LinkType::SF;
    case 3: return LinkType::SS;
    }
    return LinkType::FS;
}

QString text(const QDomElement &parent, const QString &name) {
    return parent.firstChildElement(name).text().trimmed();
}

QDate date(const QDomElement &parent, const QString &name) {
    const QString value = text(parent, name);
    return QDate::fromString(value.left(10), Qt::ISODate);
}

// MSPDI durations are ISO 8601 spans in working time: PT40H0M0S is five
// eight-hour days.
double minutes(const QString &span) {
    static const QRegularExpression re(R"(^-?P(?:(\d+(?:\.\d+)?)D)?(?:T(?:(\d+(?:\.\d+)?)H)?(?:(\d+(?:\.\d+)?)M)?(?:(\d+(?:\.\d+)?)S)?)?$)");
    const auto match = re.match(span);
    if (!match.hasMatch())
        return 0;
    return match.captured(1).toDouble() * 24 * 60 + match.captured(2).toDouble() * 60 + match.captured(3).toDouble() +
           match.captured(4).toDouble() / 60;
}
}

bool MsProject::looksLike(const QByteArray &data) {
    const QByteArray head = data.left(4096);
    return head.contains("<Project") && head.contains("schemas.microsoft.com/project");
}

QByteArray MsProject::write(const Project &project, const Schedule &schedule) {
    QByteArray data;
    QXmlStreamWriter xml(&data);
    xml.setAutoFormatting(true);
    xml.setAutoFormattingIndent(2);
    xml.writeStartDocument("1.0", true);
    xml.writeStartElement("Project");
    xml.writeAttribute("xmlns", "http://schemas.microsoft.com/project");

    int perWeek = 0;
    for (int bit = 0; bit < 7; ++bit)
        perWeek += (project.workdays >> bit) & 1;
    const QString name = project.name.isEmpty() ? QStringLiteral("Schedule") : project.name;

    // Elements follow the MSPDI schema's sequence; Project itself rejects
    // files where they come out of order.
    xml.writeTextElement("SaveVersion", "14");
    xml.writeTextElement("Name", name + ".xml");
    xml.writeTextElement("Title", name);
    xml.writeTextElement("ScheduleFromStart", "1");
    xml.writeTextElement("StartDate", startTime(project.start));
    xml.writeTextElement("FinishDate", finishTime(schedule.finish));
    xml.writeTextElement("CalendarUID", "1");
    xml.writeTextElement("DefaultStartTime", "08:00:00");
    xml.writeTextElement("DefaultFinishTime", "17:00:00");
    xml.writeTextElement("MinutesPerDay", QString::number(minutesPerDay));
    xml.writeTextElement("MinutesPerWeek", QString::number(minutesPerDay * perWeek));
    xml.writeTextElement("DaysPerMonth", QString::number(perWeek * 4));
    xml.writeTextElement("DurationFormat", "7");
    xml.writeTextElement("CurrentDate", startTime(QDate::currentDate()));
    if (project.statusDate.isValid())
        xml.writeTextElement("StatusDate", finishTime(project.statusDate));

    xml.writeStartElement("Calendars");
    xml.writeStartElement("Calendar");
    xml.writeTextElement("UID", "1");
    xml.writeTextElement("Name", "Standard");
    xml.writeTextElement("IsBaseCalendar", "1");
    xml.writeTextElement("BaseCalendarUID", "-1");
    xml.writeStartElement("WeekDays");
    for (int dayType = 1; dayType <= 7; ++dayType) {
        const bool working = (project.workdays >> ((dayType + 5) % 7)) & 1;
        xml.writeStartElement("WeekDay");
        xml.writeTextElement("DayType", QString::number(dayType));
        xml.writeTextElement("DayWorking", working ? "1" : "0");
        if (working) {
            xml.writeStartElement("WorkingTimes");
            for (const auto &[from, to] : {std::pair{"08:00:00", "12:00:00"}, std::pair{"13:00:00", "17:00:00"}}) {
                xml.writeStartElement("WorkingTime");
                xml.writeTextElement("FromTime", from);
                xml.writeTextElement("ToTime", to);
                xml.writeEndElement();
            }
            xml.writeEndElement();
        }
        xml.writeEndElement();
    }
    xml.writeEndElement();
    xml.writeEndElement();
    xml.writeEndElement();

    xml.writeStartElement("Tasks");
    xml.writeStartElement("Task");
    xml.writeTextElement("UID", "0");
    xml.writeTextElement("ID", "0");
    xml.writeTextElement("Name", name);
    xml.writeTextElement("OutlineNumber", "0");
    xml.writeTextElement("OutlineLevel", "0");
    xml.writeTextElement("Start", startTime(schedule.start));
    xml.writeTextElement("Finish", finishTime(schedule.finish));
    xml.writeTextElement("Summary", "1");
    xml.writeEndElement();

    const Calendar cal = project.calendar();
    QList<int> outline;
    for (int i = 0; i < project.tasks.size(); ++i) {
        const Task &task = project.tasks[i];
        const Scheduled &s = schedule.rows.value(i);
        outline.resize(task.level + 1);
        ++outline[task.level];
        QStringList number;
        for (int n : outline)
            number << QString::number(n);
        const bool summary = project.isSummary(i);
        const bool milestone = !summary && task.duration == 0;
        const int days = std::max(0, s.ef - s.es);

        xml.writeStartElement("Task");
        xml.writeTextElement("UID", QString::number(task.uid));
        xml.writeTextElement("ID", QString::number(i + 1));
        xml.writeTextElement("Name", task.name);
        xml.writeTextElement("Type", "1");
        xml.writeTextElement("IsNull", "0");
        xml.writeTextElement("OutlineNumber", number.join('.'));
        xml.writeTextElement("OutlineLevel", QString::number(task.level + 1));
        xml.writeTextElement("Priority", "500");
        xml.writeTextElement("Start", milestone && s.atFinish ? finishTime(s.start) : startTime(s.start));
        xml.writeTextElement("Finish", milestone && !s.atFinish ? startTime(s.finish) : finishTime(s.finish));
        xml.writeTextElement("Duration", duration(days));
        xml.writeTextElement("DurationFormat", "7");
        xml.writeTextElement("Milestone", milestone ? "1" : "0");
        xml.writeTextElement("Summary", summary ? "1" : "0");
        xml.writeTextElement("Critical", s.critical ? "1" : "0");
        xml.writeTextElement("PercentComplete", QString::number(s.percent));
        if (task.actualStart.isValid())
            xml.writeTextElement("ActualStart", startTime(task.actualStart));
        if (task.actualFinish.isValid())
            xml.writeTextElement("ActualFinish", finishTime(task.actualFinish));
        if (task.constraint.isValid() && !summary) {
            xml.writeTextElement("ConstraintType", "4");
            xml.writeTextElement("CalendarUID", "-1");
            xml.writeTextElement("ConstraintDate", startTime(cal.nextWorkday(task.constraint)));
        } else {
            xml.writeTextElement("ConstraintType", "0");
            xml.writeTextElement("CalendarUID", "-1");
        }
        if (!task.notes.isEmpty())
            xml.writeTextElement("Notes", task.notes);
        for (const auto &link : task.links) {
            xml.writeStartElement("PredecessorLink");
            xml.writeTextElement("PredecessorUID", QString::number(link.predecessor));
            xml.writeTextElement("Type", QString::number(typeCode(link.type)));
            xml.writeTextElement("CrossProject", "0");
            xml.writeTextElement("LinkLag", QString::number(link.lag * minutesPerDay * 10));
            xml.writeTextElement("LagFormat", "7");
            xml.writeEndElement();
        }
        if (task.baselineFinish.isValid() && task.baselineStart.isValid()) {
            const int baselineDays = milestone ? 0 : cal.index(task.baselineFinish.addDays(1)) - cal.index(task.baselineStart);
            xml.writeStartElement("Baseline");
            xml.writeTextElement("Number", "0");
            xml.writeTextElement("Start", startTime(task.baselineStart));
            xml.writeTextElement("Finish", finishTime(task.baselineFinish));
            xml.writeTextElement("Duration", duration(std::max(0, baselineDays)));
            xml.writeTextElement("DurationFormat", "7");
            xml.writeEndElement();
        }
        xml.writeEndElement();
    }
    xml.writeEndElement();
    xml.writeEndElement();
    xml.writeEndDocument();
    return data;
}

bool MsProject::read(const QByteArray &data, Project *project, QStringList *warnings, QString *error) {
    QDomDocument document;
    const auto parsed = document.setContent(data);
    if (!parsed) {
        if (error)
            *error = QString("Not valid XML (line %1: %2)").arg(parsed.errorLine).arg(parsed.errorMessage);
        return false;
    }
    const QDomElement root = document.documentElement();
    if (root.tagName() != "Project") {
        if (error)
            *error = "Not a Microsoft Project XML file";
        return false;
    }

    const double dayMinutes = text(root, "MinutesPerDay").toDouble() > 0 ? text(root, "MinutesPerDay").toDouble() : 480;
    Project result;
    result.name = text(root, "Title");
    if (result.name.isEmpty())
        result.name = text(root, "Name").remove(QRegularExpression(R"(\.(xml|mpp)$)", QRegularExpression::CaseInsensitiveOption));
    result.start = date(root, "StartDate");
    result.statusDate = date(root, "StatusDate");

    const QString calendarUid = text(root, "CalendarUID");
    for (auto c = root.firstChildElement("Calendars").firstChildElement("Calendar"); !c.isNull();
         c = c.nextSiblingElement("Calendar")) {
        if (text(c, "UID") != calendarUid)
            continue;
        int mask = 0x1f;
        for (auto d = c.firstChildElement("WeekDays").firstChildElement("WeekDay"); !d.isNull();
             d = d.nextSiblingElement("WeekDay")) {
            const int dayType = text(d, "DayType").toInt();
            if (dayType < 1 || dayType > 7)
                continue;
            const int bit = 1 << ((dayType + 5) % 7);
            mask = text(d, "DayWorking") == "1" ? mask | bit : mask & ~bit;
        }
        if (mask)
            result.workdays = mask;
    }

    struct Edge { int predecessor, successor; Link link; };
    QList<Edge> edges;
    QSet<int> uids;
    bool percentLag = false;
    for (auto t = root.firstChildElement("Tasks").firstChildElement("Task"); !t.isNull();
         t = t.nextSiblingElement("Task")) {
        const int uid = text(t, "UID").toInt();
        const int outline = text(t, "OutlineLevel").isEmpty() ? 1 : text(t, "OutlineLevel").toInt();
        if (uid <= 0 || outline <= 0 || text(t, "IsNull") == "1" || uids.contains(uid))
            continue;
        uids.insert(uid);
        Task task;
        task.uid = uid;
        task.name = text(t, "Name");
        task.level = outline - 1;
        task.duration = int(std::lround(minutes(text(t, "Duration")) / dayMinutes));
        if (text(t, "Milestone") == "1" && task.duration > 0 && text(t, "Summary") != "1")
            task.duration = 0;
        task.percent = text(t, "PercentComplete").toInt();
        task.actualStart = date(t, "ActualStart");
        task.actualFinish = date(t, "ActualFinish");
        task.notes = text(t, "Notes");
        const int constraint = text(t, "ConstraintType").toInt();
        if (constraint == 2 || constraint == 4)
            task.constraint = date(t, "ConstraintDate");
        else if (constraint == 3 || constraint == 6 || text(t, "Manual") == "1")
            task.constraint = date(t, "Start");
        for (auto b = t.firstChildElement("Baseline"); !b.isNull(); b = b.nextSiblingElement("Baseline"))
            if (text(b, "Number").toInt() == 0) {
                task.baselineStart = date(b, "Start");
                task.baselineFinish = date(b, "Finish");
            }
        bool hasPredecessor = false;
        for (auto l = t.firstChildElement("PredecessorLink"); !l.isNull(); l = l.nextSiblingElement("PredecessorLink")) {
            const int format = text(l, "LagFormat").toInt();
            int lag = int(std::lround(text(l, "LinkLag").toDouble() / 10.0 / dayMinutes));
            if (format == 19 || format == 20 || format == 51 || format == 52) {
                lag = 0;
                percentLag = true;
            }
            edges << Edge{text(l, "PredecessorUID").toInt(), uid,
                          Link{text(l, "PredecessorUID").toInt(), typeFromCode(text(l, "Type").isEmpty() ? 1 : text(l, "Type").toInt()), lag}};
            hasPredecessor = true;
        }
        // Without links, Project keeps a task where it was put (by hand or by
        // leveling); hold it there so the imported dates match.
        const QDate start = date(t, "Start");
        if (!hasPredecessor && !task.constraint.isValid() && start.isValid() && result.start.isValid() &&
            start > result.start && text(t, "Summary") != "1")
            task.constraint = start;
        result.tasks << task;
    }

    if (!result.start.isValid()) {
        for (const auto &task : result.tasks)
            if (task.constraint.isValid() && (!result.start.isValid() || task.constraint < result.start))
                result.start = task.constraint;
        if (!result.start.isValid())
            result.start = QDate::currentDate();
    }

    // Levels first, so summaries are known before links are placed.
    result.normalize();
    QHash<int, int> rowOf;
    for (int i = 0; i < result.tasks.size(); ++i)
        rowOf.insert(result.tasks[i].uid, i);
    auto expand = [&](int uid) {
        const int row = rowOf.value(uid, -1);
        if (row < 0)
            return QList<int>{};
        if (!result.isSummary(row))
            return QList<int>{uid};
        QList<int> leaves;
        for (int leaf : result.leavesUnder(row))
            leaves << result.tasks[leaf].uid;
        return leaves;
    };
    int moved = 0;
    for (const auto &edge : edges) {
        const auto predecessors = expand(edge.predecessor);
        const auto successors = expand(edge.successor);
        if (predecessors.size() != 1 || predecessors.first() != edge.predecessor || successors.size() != 1 ||
            successors.first() != edge.successor)
            ++moved;
        for (int s : successors)
            for (int p : predecessors) {
                Task *task = result.find(s);
                if (!task || p == s)
                    continue;
                if (std::any_of(task->links.begin(), task->links.end(), [&](const Link &l) { return l.predecessor == p; }))
                    continue;
                Link link = edge.link;
                link.predecessor = p;
                task->links << link;
            }
    }
    // Keep only links that don't close a loop, in file order.
    for (auto &task : result.tasks) {
        const auto links = task.links;
        task.links.clear();
        for (const auto &link : links)
            if (!result.wouldCycle(link.predecessor, task.uid))
                task.links << link;
            else if (warnings)
                *warnings << QString("Dropped a link from %1 to %2 that made a loop").arg(link.predecessor).arg(task.uid);
    }
    result.normalize();

    if (warnings) {
        if (moved)
            *warnings << QString("%1 links on summary tasks were moved to their subtasks").arg(moved);
        if (percentLag)
            *warnings << "Lags given as a percentage were set to zero";
    }
    *project = result;
    return true;
}
