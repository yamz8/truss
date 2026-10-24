#include "backend.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLocale>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>

#include "msproject.h"
#include "pdfexport.h"

namespace {
const int undoLimit = 200;

int linkCount(const Project &project) {
    int count = 0;
    for (const auto &task : project.tasks)
        count += task.links.size();
    return count;
}

QString withSuffix(const QString &path, const QString &suffix) {
    return QFileInfo(path).suffix().compare(suffix, Qt::CaseInsensitive) == 0 ? path : path + "." + suffix;
}
}

Backend::Backend(FilePicker *picker, QObject *parent) : QObject(parent), m_picker(picker) {
    m_project = Project::blank(weekStart(QDate::currentDate()));
    m_lookaheadStart = weekStart(m_project.effectiveStatusDate());
    recompute();
    if (m_picker) {
        connect(m_picker, &FilePicker::openSelected, this, [this](const QUrl &url) { openPath(url.toLocalFile()); });
        connect(m_picker, &FilePicker::saveSelected, this, [this](FilePicker::Kind kind, const QUrl &url) {
            const QString path = url.toLocalFile();
            if (kind == FilePicker::Kind::Schedule)
                saveAs(withSuffix(path, "truss"));
            else
                exportTo(withSuffix(path, kind == FilePicker::Kind::Pdf ? "pdf" : "xml"));
        });
        connect(m_picker, &FilePicker::failed, this, [this](const QString &message) { showMessage(message, true); });
    }
}

QList<int> Backend::visibleRows() const {
    if (m_lookahead)
        return m_project.lookaheadRows(m_schedule, m_lookaheadStart);
    QList<int> rows;
    for (int i = 0; i < m_project.tasks.size(); ++i)
        rows << i;
    return rows;
}

QString Backend::fileName() const {
    const QString path = m_path.isEmpty() ? m_sourcePath : m_path;
    return path.isEmpty() ? QString() : QFileInfo(path).fileName();
}

void Backend::setSelectedUid(int uid) {
    if (m_project.indexOf(uid) < 0)
        uid = -1;
    if (uid == m_selectedUid)
        return;
    m_selectedUid = uid;
    emit selectionChanged();
}

void Backend::setLookahead(bool on) {
    if (on == m_lookahead)
        return;
    m_lookahead = on;
    if (on && !m_lookaheadStart.isValid())
        m_lookaheadStart = weekStart(m_project.effectiveStatusDate());
    emit viewChanged();
}

int Backend::lookaheadCount() const {
    int count = 0;
    for (int row : m_project.lookaheadRows(m_schedule, m_lookaheadStart))
        count += !m_project.isSummary(row);
    return count;
}

void Backend::showMessage(const QString &text, bool error) {
    m_message = text;
    m_messageIsError = error;
    emit messageChanged();
}

bool Backend::fail(const QString &message) {
    showMessage(message, true);
    return false;
}

QString Backend::formatDate(const QDate &date) const {
    return date.isValid() ? QLocale().toString(date, QLocale::ShortFormat) : QString();
}

// Dates typed in the inspector may be ISO (2026-10-26) or written the way
// the language writes them; two-digit years land in this century.
QDate Backend::parse(const QString &text, bool *ok) const {
    const QString trimmed = text.trimmed();
    *ok = true;
    if (trimmed.isEmpty())
        return {};
    QDate date = QDate::fromString(trimmed, Qt::ISODate);
    if (!date.isValid())
        date = QLocale().toDate(trimmed, QLocale::ShortFormat, 2000);
    if (!date.isValid())
        date = QLocale().toDate(trimmed, QLocale::LongFormat, 2000);
    *ok = date.isValid();
    return date;
}

bool Backend::isValidDate(const QString &text) const {
    bool ok = false;
    parse(text, &ok);
    return ok;
}

Task *Backend::editable(int uid, bool leafOnly) {
    const int row = m_project.indexOf(uid);
    if (row < 0) {
        fail(tr("That task no longer exists."));
        return nullptr;
    }
    if (leafOnly && m_project.isSummary(row)) {
        fail(tr("A summary takes its dates from the tasks under it."));
        return nullptr;
    }
    return &m_project.tasks[row];
}

void Backend::recompute() {
    m_schedule = m_project.schedule();
    if (m_selectedUid >= 0 && m_project.indexOf(m_selectedUid) < 0) {
        m_selectedUid = -1;
        emit selectionChanged();
    }
    ++m_revision;
    emit changed();
    emit viewChanged();
}

void Backend::push(const Project &before) {
    m_undo << State{before, m_stateId};
    while (m_undo.size() > undoLimit)
        m_undo.removeFirst();
    m_redo.clear();
    m_stateId = m_nextStateId++;
}

// Callers copy the project into `before` first, then edit; looking a task up
// afterwards detaches the copy, so `before` stays as it was.
void Backend::commit(const Project &before) {
    if (!m_gesture)
        push(before);
    if (m_messageIsError)
        showMessage(QString());
    recompute();
}

void Backend::beginGesture() {
    m_gesture = true;
    m_gestureBefore = m_project;
}

void Backend::endGesture() {
    if (!m_gesture)
        return;
    m_gesture = false;
    if (m_gestureBefore.toJson() != m_project.toJson()) {
        push(m_gestureBefore);
        recompute();
    }
}

QVariantMap Backend::task(int uid) const {
    const int row = m_project.indexOf(uid);
    if (row < 0)
        return {};
    const Task &task = m_project.tasks[row];
    const Scheduled &s = m_schedule.rows[row];
    const bool summary = m_project.isSummary(row);
    QVariantList links;
    for (const auto &link : task.links) {
        const int p = m_project.indexOf(link.predecessor);
        links << QVariantMap{{"uid", link.predecessor}, {"row", p + 1}, {"name", p < 0 ? QString() : m_project.tasks[p].name},
                             {"type", linkTypeName(link.type)}, {"lag", link.lag}};
    }
    QVariantMap map{{"uid", uid},
                    {"row", row + 1},
                    {"name", task.name},
                    {"level", task.level},
                    {"summary", summary},
                    {"milestone", !summary && task.duration == 0},
                    {"duration", summary ? s.ef - s.es : task.duration},
                    {"constraint", formatDate(task.constraint)},
                    {"percent", s.percent},
                    {"actualStart", formatDate(task.actualStart)},
                    {"actualFinish", formatDate(task.actualFinish)},
                    {"start", formatDate(s.start)},
                    {"finish", formatDate(s.finish)},
                    {"totalFloat", s.totalFloat},
                    {"critical", s.critical},
                    {"done", s.done},
                    {"started", task.actualStart.isValid()},
                    {"baselineStart", formatDate(task.baselineStart)},
                    {"baselineFinish", formatDate(task.baselineFinish)},
                    {"notes", task.notes},
                    {"links", links}};
    if (task.baselineFinish.isValid()) {
        const Calendar cal = m_project.calendar();
        map["variance"] = cal.index(s.finish.addDays(1)) - cal.index(task.baselineFinish.addDays(1));
    }
    return map;
}

QVariantList Backend::predecessorChoices(int uid) const {
    const int row = m_project.indexOf(uid);
    QVariantList choices;
    if (row < 0 || m_project.isSummary(row))
        return choices;
    const auto &links = m_project.tasks[row].links;
    for (int i = 0; i < m_project.tasks.size(); ++i) {
        const Task &other = m_project.tasks[i];
        if (i == row || m_project.isSummary(i) ||
            std::any_of(links.begin(), links.end(), [&](const Link &l) { return l.predecessor == other.uid; }) ||
            m_project.wouldCycle(other.uid, uid))
            continue;
        choices << QVariantMap{{"uid", other.uid},
                               {"label", QString("%1 · %2").arg(QLocale().toString(i + 1),
                                                                other.name.isEmpty() ? tr("Untitled") : other.name)}};
    }
    return choices;
}

void Backend::selectNext(int step) {
    const auto rows = visibleRows();
    if (rows.isEmpty())
        return;
    const int at = rows.indexOf(m_project.indexOf(m_selectedUid));
    const int next = at < 0 ? (step > 0 ? 0 : rows.size() - 1) : std::clamp(at + step, 0, int(rows.size()) - 1);
    setSelectedUid(m_project.tasks[rows[next]].uid);
}

int Backend::addTask(int row, const QString &startIso, bool milestone) {
    bool ok = false;
    const QDate start = parse(startIso, &ok);
    const Project before = m_project;
    row = std::clamp(row, 0, int(m_project.tasks.size()));
    Task task;
    task.uid = m_project.nextUid++;
    task.name = milestone ? tr("New milestone") : tr("New task");
    task.duration = milestone ? 0 : 5;
    if (row > 0)
        task.level = m_project.isSummary(row - 1) ? m_project.tasks[row - 1].level + 1 : m_project.tasks[row - 1].level;
    // Placed where the pointer was; a date at or before the project start
    // needs no constraint to land there.
    if (ok && start.isValid() && m_project.calendar().index(start) > 0)
        task.constraint = m_project.calendar().nextWorkday(start);
    m_project.tasks.insert(row, task);
    m_project.normalize();
    m_selectedUid = task.uid;
    emit selectionChanged();
    commit(before);
    return task.uid;
}

bool Backend::deleteTask(int uid) {
    const Project before = m_project;
    const int row = m_project.indexOf(uid);
    if (row < 0)
        return fail(tr("That task no longer exists."));
    const int end = m_project.blockEnd(row);
    const QString name = m_project.tasks[row].name;
    QList<int> removed;
    for (int i = row; i <= end; ++i)
        removed << m_project.tasks[i].uid;
    m_project.tasks.remove(row, end - row + 1);
    for (auto &task : m_project.tasks)
        task.links.removeIf([&](const Link &l) { return removed.contains(l.predecessor); });
    m_project.normalize();
    if (!m_project.tasks.isEmpty())
        m_selectedUid = m_project.tasks[std::min(row, int(m_project.tasks.size()) - 1)].uid;
    else
        m_selectedUid = -1;
    emit selectionChanged();
    commit(before);
    showMessage(removed.size() == 1 ? tr("Deleted “%1”").arg(name) : tr("Deleted %n tasks", "", removed.size()));
    return true;
}

bool Backend::setName(int uid, const QString &name) {
    const Project before = m_project;
    Task *task = editable(uid);
    if (!task)
        return false;
    if (task->name == name.trimmed())
        return true;
    task->name = name.trimmed();
    commit(before);
    return true;
}

bool Backend::setDuration(int uid, int days) {
    const Project before = m_project;
    Task *task = editable(uid, true);
    if (!task)
        return false;
    if (task->actualFinish.isValid())
        return fail(tr("This task is finished; clear its actual finish to change the duration."));
    days = std::clamp(days, 0, 9999);
    if (task->duration == days)
        return true;
    task->duration = days;
    commit(before);
    return true;
}

bool Backend::nudgeDuration(int uid, int days) {
    const Task *task = m_project.find(uid);
    return task ? setDuration(uid, std::max(0, task->duration + days)) : fail(tr("Select a task first."));
}

bool Backend::setConstraint(int uid, const QString &iso) {
    bool ok = false;
    const QDate date = parse(iso, &ok);
    if (!ok)
        return fail(tr("“%1” is not a date.").arg(iso));
    const Project before = m_project;
    Task *task = editable(uid, true);
    if (!task)
        return false;
    if (task->constraint == date)
        return true;
    task->constraint = date;
    commit(before);
    return true;
}

bool Backend::shiftTask(int uid, int workdays) {
    const Project before = m_project;
    Task *task = editable(uid, true);
    if (!task)
        return false;
    const int row = m_project.indexOf(uid);
    const int es = m_schedule.rows[row].es;
    const Calendar cal = m_project.calendar();
    if (task->actualStart.isValid()) {
        task->actualStart = cal.date(cal.index(task->actualStart) + workdays);
        if (task->actualFinish.isValid())
            task->actualFinish = cal.date(cal.index(task->actualFinish) + workdays);
    } else {
        task->constraint = cal.date(std::max(0, es + workdays));
    }
    commit(before);
    if (m_schedule.rows[row].es == es)
        showMessage(workdays < 0 && es > 0 ? tr("Held in place by its predecessors.") : tr("Already at the project start."));
    return true;
}

void Backend::dragStart(int uid, const QDate &start) {
    const Project before = m_project;
    Task *task = editable(uid, true);
    if (!task)
        return;
    const Calendar cal = m_project.calendar();
    const int row = m_project.indexOf(uid);
    const int delta = cal.index(start) - m_schedule.rows[row].es;
    if (delta == 0)
        return;
    if (task->actualStart.isValid()) {
        task->actualStart = cal.date(cal.index(task->actualStart) + delta);
        if (task->actualFinish.isValid())
            task->actualFinish = cal.date(cal.index(task->actualFinish) + delta);
    } else {
        task->constraint = cal.nextWorkday(start);
    }
    commit(before);
}

void Backend::dragFinish(int uid, const QDate &finish) {
    const Project before = m_project;
    Task *task = editable(uid, true);
    if (!task)
        return;
    const Calendar cal = m_project.calendar();
    const Scheduled &s = m_schedule.rows[m_project.indexOf(uid)];
    const int days = std::max(1, cal.index(finish.addDays(1)) - s.es);
    if (task->actualFinish.isValid()) {
        const QDate date = cal.date(s.es + days - 1);
        if (date == task->actualFinish)
            return;
        task->actualFinish = date;
    } else {
        if (days == task->duration)
            return;
        task->duration = days;
    }
    commit(before);
}

bool Backend::setPercent(int uid, int percent) {
    const Project before = m_project;
    Task *task = editable(uid, true);
    if (!task)
        return false;
    percent = std::clamp(percent, 0, 100);
    const Scheduled s = m_schedule.rows[m_project.indexOf(uid)];
    // As Project does: progress implies the work started, 100% that it
    // finished, and 0% that it hasn't begun.
    task->percent = percent;
    if (percent == 0) {
        task->actualStart = {};
        task->actualFinish = {};
    } else {
        if (!task->actualStart.isValid())
            task->actualStart = s.start;
        if (percent == 100 && !task->actualFinish.isValid())
            task->actualFinish = s.finish;
        if (percent < 100)
            task->actualFinish = {};
    }
    commit(before);
    return true;
}

bool Backend::setActualStart(int uid, const QString &iso) {
    bool ok = false;
    const QDate date = parse(iso, &ok);
    if (!ok)
        return fail(tr("“%1” is not a date.").arg(iso));
    const Project before = m_project;
    Task *task = editable(uid, true);
    if (!task)
        return false;
    if (date.isValid() && task->actualFinish.isValid() && date > task->actualFinish)
        return fail(tr("The actual start can't be after the actual finish."));
    if (!date.isValid() && task->actualFinish.isValid())
        return fail(tr("Clear the actual finish first."));
    if (task->actualStart == date)
        return true;
    task->actualStart = date;
    if (!date.isValid())
        task->percent = 0;
    commit(before);
    return true;
}

bool Backend::setActualFinish(int uid, const QString &iso) {
    bool ok = false;
    const QDate date = parse(iso, &ok);
    if (!ok)
        return fail(tr("“%1” is not a date.").arg(iso));
    const Project before = m_project;
    Task *task = editable(uid, true);
    if (!task)
        return false;
    if (task->actualFinish == date)
        return true;
    const Scheduled s = m_schedule.rows[m_project.indexOf(uid)];
    if (date.isValid()) {
        if (!task->actualStart.isValid())
            task->actualStart = std::min(s.start, date);
        if (date < task->actualStart)
            return fail(tr("The actual finish can't be before the actual start."));
        task->percent = 100;
    } else if (task->percent == 100) {
        task->percent = 0;
    }
    task->actualFinish = date;
    commit(before);
    return true;
}

bool Backend::markStarted(int uid) {
    const Project before = m_project;
    Task *task = editable(uid, true);
    if (!task)
        return false;
    if (task->actualFinish.isValid())
        return fail(tr("This task is already finished."));
    const Scheduled s = m_schedule.rows[m_project.indexOf(uid)];
    if (task->actualStart.isValid()) {
        task->actualStart = {};
        task->percent = 0;
    } else {
        task->actualStart = std::min(s.start, m_project.effectiveStatusDate());
    }
    commit(before);
    return true;
}

bool Backend::toggleComplete(int uid) {
    const Project before = m_project;
    Task *task = editable(uid, true);
    if (!task)
        return false;
    const Scheduled s = m_schedule.rows[m_project.indexOf(uid)];
    if (s.done) {
        task->actualFinish = {};
        task->percent = 0;
    } else {
        const QDate status = m_project.effectiveStatusDate();
        if (!task->actualStart.isValid())
            task->actualStart = std::min(s.start, status);
        task->actualFinish = std::max(task->actualStart, std::min(s.finish, status));
        task->percent = 100;
    }
    commit(before);
    return true;
}

bool Backend::setNotes(int uid, const QString &notes) {
    const Project before = m_project;
    Task *task = editable(uid);
    if (!task)
        return false;
    if (task->notes == notes)
        return true;
    task->notes = notes;
    commit(before);
    return true;
}

bool Backend::indent(int uid) {
    const Project before = m_project;
    const int row = m_project.indexOf(uid);
    if (row < 0)
        return fail(tr("Select a task first."));
    if (row == 0 || m_project.tasks[row].level > m_project.tasks[row - 1].level)
        return false;
    const int end = m_project.blockEnd(row);
    for (int i = row; i <= end; ++i)
        ++m_project.tasks[i].level;
    const int links = linkCount(m_project);
    m_project.normalize();
    commit(before);
    if (linkCount(m_project) < links)
        showMessage(tr("“%1” is now a summary, so its links were removed.").arg(m_project.tasks[row - 1].name));
    return true;
}

bool Backend::outdent(int uid) {
    const Project before = m_project;
    const int row = m_project.indexOf(uid);
    if (row < 0)
        return fail(tr("Select a task first."));
    if (m_project.tasks[row].level == 0)
        return false;
    const int end = m_project.blockEnd(row);
    for (int i = row; i <= end; ++i)
        --m_project.tasks[i].level;
    const int links = linkCount(m_project);
    m_project.normalize();
    commit(before);
    if (linkCount(m_project) < links)
        showMessage(tr("“%1” is now a summary, so its links were removed.").arg(m_project.tasks[row].name));
    return true;
}

bool Backend::moveTask(int uid, int direction) {
    const int row = m_project.indexOf(uid);
    if (row < 0)
        return fail(tr("Select a task first."));
    const int level = m_project.tasks[row].level;
    const int end = m_project.blockEnd(row);
    int from, split, to;
    if (direction < 0) {
        int p = row - 1;
        while (p >= 0 && m_project.tasks[p].level > level)
            --p;
        if (p < 0 || m_project.tasks[p].level != level)
            return false;
        from = p, split = row, to = end;
    } else {
        if (end + 1 >= m_project.tasks.size() || m_project.tasks[end + 1].level != level)
            return false;
        from = row, split = end + 1, to = m_project.blockEnd(end + 1);
    }
    const Project before = m_project;
    std::rotate(m_project.tasks.begin() + from, m_project.tasks.begin() + split, m_project.tasks.begin() + to + 1);
    commit(before);
    return true;
}

bool Backend::addLink(int predecessorUid, int successorUid, const QString &type, int lag) {
    bool ok = true;
    const LinkType linkType = linkTypeFromName(type, &ok);
    if (!ok)
        return fail(tr("Unknown link type %1.").arg(type));
    const int p = m_project.indexOf(predecessorUid), s = m_project.indexOf(successorUid);
    if (p < 0 || s < 0)
        return fail(tr("That task no longer exists."));
    if (m_project.isSummary(p) || m_project.isSummary(s))
        return fail(tr("Link the tasks under a summary, not the summary itself."));
    if (p == s)
        return fail(tr("A task can't depend on itself."));
    auto &links = m_project.tasks[s].links;
    if (std::any_of(links.cbegin(), links.cend(), [&](const Link &l) { return l.predecessor == predecessorUid; }))
        return fail(tr("Those tasks are already linked."));
    if (m_project.wouldCycle(predecessorUid, successorUid))
        return fail(tr("That link would make a loop."));
    const Project before = m_project;
    m_project.tasks[s].links << Link{predecessorUid, linkType, lag};
    commit(before);
    return true;
}

bool Backend::linkToPrevious(int uid) {
    const int row = m_project.indexOf(uid);
    if (row < 0)
        return fail(tr("Select a task first."));
    for (int p = row - 1; p >= 0; --p)
        if (!m_project.isSummary(p))
            return addLink(m_project.tasks[p].uid, uid);
    return fail(tr("There is no task above to link to."));
}

bool Backend::removeLink(int successorUid, int predecessorUid) {
    const Project before = m_project;
    Task *task = editable(successorUid);
    if (!task)
        return false;
    if (!task->links.removeIf([&](const Link &l) { return l.predecessor == predecessorUid; }))
        return false;
    commit(before);
    return true;
}

bool Backend::removeLinks(int uid) {
    const Project before = m_project;
    Task *task = editable(uid);
    if (!task)
        return false;
    if (task->links.isEmpty())
        return fail(tr("This task has no predecessors."));
    task->links.clear();
    commit(before);
    return true;
}

bool Backend::setLinkType(int successorUid, int predecessorUid, const QString &type) {
    bool ok = true;
    const LinkType linkType = linkTypeFromName(type, &ok);
    if (!ok)
        return fail(tr("Unknown link type %1.").arg(type));
    const Project before = m_project;
    Task *task = editable(successorUid);
    if (!task)
        return false;
    for (auto &link : task->links)
        if (link.predecessor == predecessorUid && link.type != linkType) {
            link.type = linkType;
            commit(before);
            return true;
        }
    return false;
}

bool Backend::setLinkLag(int successorUid, int predecessorUid, int lag) {
    const Project before = m_project;
    Task *task = editable(successorUid);
    if (!task)
        return false;
    for (auto &link : task->links)
        if (link.predecessor == predecessorUid && link.lag != lag) {
            link.lag = std::clamp(lag, -999, 999);
            commit(before);
            return true;
        }
    return false;
}

bool Backend::setBaseline() {
    if (m_project.tasks.isEmpty())
        return fail(tr("Add tasks before setting a baseline."));
    const Project before = m_project;
    m_project.setBaseline(m_schedule);
    commit(before);
    showMessage(tr("Baseline set for %n tasks", "", m_project.tasks.size()));
    return true;
}

bool Backend::clearBaseline() {
    if (!m_project.hasBaseline())
        return false;
    const Project before = m_project;
    for (auto &task : m_project.tasks)
        task.baselineStart = task.baselineFinish = {};
    commit(before);
    showMessage(tr("Baseline cleared"));
    return true;
}

bool Backend::setProjectName(const QString &name) {
    if (m_project.name == name.trimmed())
        return true;
    const Project before = m_project;
    m_project.name = name.trimmed();
    commit(before);
    return true;
}

bool Backend::setProjectStart(const QString &iso) {
    bool ok = false;
    const QDate date = parse(iso, &ok);
    if (!ok || !date.isValid())
        return fail(tr("“%1” is not a date.").arg(iso));
    if (date == m_project.start)
        return true;
    const Project before = m_project;
    m_project.start = date;
    commit(before);
    return true;
}

bool Backend::setStatusDate(const QString &iso) {
    bool ok = false;
    const QDate date = parse(iso, &ok);
    if (!ok)
        return fail(tr("“%1” is not a date.").arg(iso));
    if (date == m_project.statusDate)
        return true;
    const Project before = m_project;
    m_project.statusDate = date;
    commit(before);
    return true;
}

bool Backend::setWorkSaturdays(bool on) {
    if (on == workSaturdays())
        return true;
    const Project before = m_project;
    m_project.workdays = on ? m_project.workdays | (1 << 5) : m_project.workdays & ~(1 << 5);
    commit(before);
    return true;
}

void Backend::undo() {
    if (m_undo.isEmpty())
        return;
    m_redo << State{m_project, m_stateId};
    const State state = m_undo.takeLast();
    m_project = state.project;
    m_stateId = state.id;
    recompute();
}

void Backend::redo() {
    if (m_redo.isEmpty())
        return;
    m_undo << State{m_project, m_stateId};
    const State state = m_redo.takeLast();
    m_project = state.project;
    m_stateId = state.id;
    recompute();
}

void Backend::shiftLookahead(int weeks) {
    m_lookaheadStart = m_lookaheadStart.addDays(7 * weeks);
    emit viewChanged();
}

void Backend::lookaheadToStatusWeek() {
    m_lookaheadStart = weekStart(m_project.effectiveStatusDate());
    emit viewChanged();
}

QString Backend::lookaheadRange() const {
    return tr("%1 – %2").arg(formatDate(m_lookaheadStart), formatDate(m_lookaheadStart.addDays(20)));
}

void Backend::load(const Project &project, const QString &path, bool ownFile) {
    m_project = project;
    m_path = ownFile ? path : QString();
    m_sourcePath = path;
    m_undo.clear();
    m_redo.clear();
    m_stateId = m_nextStateId++;
    m_savedStateId = m_stateId;
    m_selectedUid = -1;
    m_lookaheadStart = weekStart(m_project.effectiveStatusDate());
    emit selectionChanged();
    recompute();
    emit opened();
}

void Backend::newProject() {
    load(Project::blank(weekStart(QDate::currentDate())), QString(), false);
    showMessage(QString());
}

bool Backend::openPath(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(tr("Could not open %1: %2").arg(QFileInfo(path).fileName(), file.errorString()));
    const QByteArray data = file.readAll();
    Project project;
    QString error;
    if (MsProject::looksLike(data)) {
        QStringList warnings;
        if (!MsProject::read(data, &project, &warnings, &error))
            return fail(tr("Could not open %1: %2").arg(QFileInfo(path).fileName(), error));
        if (project.name.isEmpty())
            project.name = QFileInfo(path).completeBaseName();
        load(project, path, false);
        showMessage(warnings.isEmpty() ? tr("Imported %n tasks from Microsoft Project", "", project.tasks.size())
                                       : tr("Imported with notes: %1").arg(warnings.join("; ")));
        return true;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return fail(tr("Could not open %1: it is neither a truss schedule nor Microsoft Project XML.")
                        .arg(QFileInfo(path).fileName()));
    if (!Project::fromJson(document.object(), &project, &error))
        return fail(tr("Could not open %1: %2").arg(QFileInfo(path).fileName(), error));
    load(project, QFileInfo(path).absoluteFilePath(), true);
    showMessage(tr("Opened %1").arg(QFileInfo(path).fileName()));
    return true;
}

bool Backend::save() {
    if (m_path.isEmpty())
        return false;
    return saveAs(m_path);
}

bool Backend::saveAs(const QString &path) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(QJsonDocument(m_project.toJson()).toJson(QJsonDocument::Indented)) < 0 || !file.commit())
        return fail(tr("Could not save %1: %2").arg(QFileInfo(path).fileName(), file.errorString()));
    m_path = QFileInfo(path).absoluteFilePath();
    m_sourcePath = m_path;
    m_savedStateId = m_stateId;
    emit changed();
    showMessage(tr("Saved %1").arg(QFileInfo(path).fileName()));
    emit saved();
    return true;
}

bool Backend::exportTo(const QString &path) {
    const QString suffix = QFileInfo(path).suffix().toLower();
    QString error;
    if (suffix == "pdf") {
        if (!PdfExport::write(m_project, m_schedule, path, m_lookahead, m_lookaheadStart, &error))
            return fail(tr("Could not export %1: %2").arg(QFileInfo(path).fileName(), error));
    } else if (suffix == "xml") {
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(MsProject::write(m_project, m_schedule)) < 0 || !file.commit())
            return fail(tr("Could not export %1: %2").arg(QFileInfo(path).fileName(), file.errorString()));
    } else {
        return fail(tr("Export to a .pdf or .xml file."));
    }
    showMessage(tr("Exported %1").arg(QFileInfo(path).fileName()));
    return true;
}

QString Backend::suggestedPath(const QString &suffix) const {
    const QString source = m_path.isEmpty() ? m_sourcePath : m_path;
    QString folder = source.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                                      : QFileInfo(source).absolutePath();
    if (folder.isEmpty() || !QDir(folder).exists())
        folder = QDir::homePath();
    QString base = !source.isEmpty() ? QFileInfo(source).completeBaseName() : m_project.name.trimmed();
    base.replace(QRegularExpression(R"([/\\:*?"<>|]+)"), "-");
    if (base.isEmpty())
        base = "schedule";
    return QDir(folder).filePath(base + suffix);
}

void Backend::requestOpen() {
    if (!m_picker) {
        fail(tr("No file chooser is available."));
        return;
    }
    m_picker->openSchedule();
}

void Backend::requestSaveAs() {
    if (!m_picker) {
        fail(tr("No file chooser is available."));
        return;
    }
    m_picker->saveFile(FilePicker::Kind::Schedule, QUrl::fromLocalFile(suggestedPath(".truss")));
}

void Backend::requestExport(const QString &format) {
    if (!m_picker) {
        fail(tr("No file chooser is available."));
        return;
    }
    if (format == "pdf") {
        const QString suffix = m_lookahead ? "-lookahead-" + m_lookaheadStart.toString(Qt::ISODate) + ".pdf" : ".pdf";
        m_picker->saveFile(FilePicker::Kind::Pdf, QUrl::fromLocalFile(suggestedPath(suffix)));
    } else {
        m_picker->saveFile(FilePicker::Kind::MsProject, QUrl::fromLocalFile(suggestedPath(".xml")));
    }
}
