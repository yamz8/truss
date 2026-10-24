#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "ganttpainter.h"
#include "msproject.h"
#include "pdfexport.h"
#include "project.h"
#include "theme.h"
#include "translator.h"

namespace {
const QDate monday(2026, 1, 5);

Task task(int uid, int duration, QList<Link> links = {}, int level = 0) {
    Task t;
    t.uid = uid;
    t.name = QString("Task %1").arg(uid);
    t.duration = duration;
    t.links = links;
    t.level = level;
    return t;
}

// Status date before the start, so nothing is pushed by "now".
Project project(QList<Task> tasks) {
    Project p = Project::blank(monday);
    p.statusDate = monday.addDays(-7);
    p.tasks = tasks;
    p.normalize();
    return p;
}

void write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(contents);
}
}

class TrussTests : public QObject {
    Q_OBJECT

private slots:
    void calendarCountsWorkingDays() {
        const Calendar cal(monday, 0x1f);
        QCOMPARE(cal.index(monday), 0);
        QCOMPARE(cal.index(QDate(2026, 1, 9)), 4);
        QCOMPARE(cal.index(QDate(2026, 1, 10)), 5);
        QCOMPARE(cal.index(QDate(2026, 1, 12)), 5);
        QCOMPARE(cal.date(5), QDate(2026, 1, 12));
        QCOMPARE(cal.index(QDate(2026, 1, 2)), -1);
        QCOMPARE(cal.date(-1), QDate(2026, 1, 2));
        QCOMPARE(cal.nextWorkday(QDate(2026, 1, 4)), monday);
        for (int i = -40; i < 80; ++i)
            QCOMPARE(cal.index(cal.date(i)), i);

        const Calendar sixDays(monday, 0x3f);
        QCOMPARE(sixDays.date(5), QDate(2026, 1, 10));
        QCOMPARE(sixDays.index(QDate(2026, 1, 12)), 6);
    }

    void finishToStartWithLag() {
        const Project p = project({task(1, 3), task(2, 2, {{1, LinkType::FS, 2}})});
        const Schedule s = p.schedule();
        QCOMPARE(s.rows[0].start, monday);
        QCOMPARE(s.rows[0].finish, QDate(2026, 1, 7));
        QCOMPARE(s.rows[1].start, QDate(2026, 1, 12));
        QCOMPARE(s.rows[1].finish, QDate(2026, 1, 13));
    }

    void everyLinkType() {
        const Project p = project({task(1, 5), task(2, 3, {{1, LinkType::SS, 1}}), task(3, 2, {{1, LinkType::FF}}),
                                   task(4, 1, {{1, LinkType::SF, 2}})});
        const Schedule s = p.schedule();
        QCOMPARE(s.rows[1].start, QDate(2026, 1, 6));
        QCOMPARE(s.rows[2].start, QDate(2026, 1, 8));
        QCOMPARE(s.rows[2].finish, QDate(2026, 1, 9));
        QCOMPARE(s.rows[3].start, QDate(2026, 1, 6));
    }

    void criticalPathAndFloat() {
        const Project p = project({task(1, 5), task(2, 2, {{1}}), task(3, 1, {{1}}), task(4, 1, {{2}, {3}})});
        const Schedule s = p.schedule();
        QVERIFY(s.rows[0].critical);
        QVERIFY(s.rows[1].critical);
        QVERIFY(!s.rows[2].critical);
        QCOMPARE(s.rows[2].totalFloat, 1);
        QVERIFY(s.rows[3].critical);
        QCOMPARE(s.criticalCount, 3);
        QCOMPARE(s.finish, QDate(2026, 1, 14));
    }

    void milestoneSitsAtItsPredecessorsFinish() {
        const Project p = project({task(1, 3), task(2, 0, {{1}})});
        const Schedule s = p.schedule();
        QVERIFY(s.rows[1].atFinish);
        QCOMPARE(s.rows[1].start, QDate(2026, 1, 7));
        QCOMPARE(s.rows[1].finish, QDate(2026, 1, 7));
    }

    void loopsAreFound() {
        Project p = project({task(1, 1), task(2, 1, {{1}})});
        QVERIFY(p.wouldCycle(2, 1));
        QVERIFY(!p.wouldCycle(1, 2));
        p.tasks[0].links << Link{2};
        QVERIFY(!p.schedule().error.isEmpty());
    }

    void summariesRollUpAndLoseTheirLinks() {
        Project p = project({task(1, 9, {}, 0), task(2, 2, {}, 1), task(3, 3, {{2}}, 1), task(4, 1, {{1}})});
        QVERIFY(p.isSummary(0));
        QVERIFY(p.tasks[3].links.isEmpty());
        p.tasks[1].percent = 100;
        p.tasks[1].actualStart = monday;
        p.tasks[1].actualFinish = QDate(2026, 1, 6);
        const Schedule s = p.schedule();
        QVERIFY(s.rows[0].summary);
        QCOMPARE(s.rows[0].start, monday);
        QCOMPARE(s.rows[0].finish, QDate(2026, 1, 9));
        QCOMPARE(s.rows[0].percent, 40);
    }

    void actualsOverrideTheLogic() {
        Project p = project({task(1, 3), task(2, 1, {{1}})});
        p.tasks[0].actualStart = QDate(2026, 1, 7);
        p.tasks[0].actualFinish = QDate(2026, 1, 12);
        const Schedule s = p.schedule();
        QCOMPARE(s.rows[0].start, QDate(2026, 1, 7));
        QCOMPARE(s.rows[0].finish, QDate(2026, 1, 12));
        QVERIFY(s.rows[0].done);
        QCOMPARE(s.rows[1].start, QDate(2026, 1, 13));
    }

    void unfinishedWorkMovesPastTheStatusDate() {
        Project p = project({task(1, 10), task(2, 2)});
        p.statusDate = QDate(2026, 1, 16);
        p.tasks[0].actualStart = monday;
        p.tasks[0].percent = 30;
        const Schedule s = p.schedule();
        QCOMPARE(s.rows[0].finish, QDate(2026, 1, 27));
        QCOMPARE(s.rows[1].start, QDate(2026, 1, 19));
    }

    void lookaheadKeepsSummariesForContext() {
        Project p = project({task(1, 0, {}, 0), task(2, 2, {}, 1), task(3, 4, {{2}}, 1), task(4, 3)});
        p.tasks[3].constraint = QDate(2026, 3, 2);
        const QList<int> rows = p.lookaheadRows(p.schedule(), monday);
        QCOMPARE(rows, (QList<int>{0, 1, 2}));
    }

    void jsonRoundTrips() {
        Project p = project({task(1, 0, {}, 0), task(2, 4, {}, 1), task(3, 0, {{2, LinkType::FF, -1}}, 1)});
        p.name = "Clinic";
        p.workdays = 0x3f;
        p.tasks[1].constraint = QDate(2026, 1, 8);
        p.tasks[1].percent = 25;
        p.tasks[1].actualStart = QDate(2026, 1, 8);
        p.tasks[1].notes = "Pour at 7";
        p.setBaseline(p.schedule());
        Project back;
        QString error;
        QVERIFY2(Project::fromJson(p.toJson(), &back, &error), qPrintable(error));
        QCOMPARE(back.toJson(), p.toJson());

        QJsonObject bad = p.toJson();
        bad["format"] = "other";
        QVERIFY(!Project::fromJson(bad, &back, &error));
    }

    void msProjectRoundTrips() {
        Project p = project({task(1, 0, {}, 0), task(2, 4, {}, 1), task(3, 3, {{2, LinkType::SS, 2}}, 1),
                             task(4, 0, {{3, LinkType::FS}})});
        p.name = "Clinic";
        p.tasks[1].actualStart = monday;
        p.tasks[1].percent = 50;
        p.setBaseline(p.schedule());
        const Schedule before = p.schedule();

        Project back;
        QStringList warnings;
        QString error;
        QVERIFY2(MsProject::read(MsProject::write(p, before), &back, &warnings, &error), qPrintable(error));
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("; ")));
        QCOMPARE(back.name, QString("Clinic"));
        QCOMPARE(back.tasks.size(), 4);
        QCOMPARE(back.tasks[2].links.first().type, LinkType::SS);
        QCOMPARE(back.tasks[2].links.first().lag, 2);
        QCOMPARE(back.tasks[1].baselineFinish, p.tasks[1].baselineFinish);
        const Schedule after = back.schedule();
        for (int i = 0; i < 4; ++i) {
            QCOMPARE(after.rows[i].start, before.rows[i].start);
            QCOMPARE(after.rows[i].finish, before.rows[i].finish);
        }
    }

    void msProjectSummaryLinksMoveToSubtasks() {
        const QByteArray xml = "<?xml version=\"1.0\"?>\n"
"<Project xmlns=\"http://schemas.microsoft.com/project\">\n"
"  <Title>Imported</Title><StartDate>2026-01-05T08:00:00</StartDate><MinutesPerDay>480</MinutesPerDay>\n"
"  <Tasks>\n"
"    <Task><UID>0</UID><OutlineLevel>0</OutlineLevel><Name>Imported</Name></Task>\n"
"    <Task><UID>1</UID><Name>Phase</Name><OutlineLevel>1</OutlineLevel><Summary>1</Summary></Task>\n"
"    <Task><UID>2</UID><Name>A</Name><OutlineLevel>2</OutlineLevel><Duration>PT16H0M0S</Duration></Task>\n"
"    <Task><UID>3</UID><Name>B</Name><OutlineLevel>2</OutlineLevel><Duration>PT8H0M0S</Duration></Task>\n"
"    <Task><UID>4</UID><Name>C</Name><OutlineLevel>1</OutlineLevel><Duration>PT8H0M0S</Duration>\n"
"      <PredecessorLink><PredecessorUID>1</PredecessorUID><Type>1</Type><LinkLag>9600</LinkLag><LagFormat>7</LagFormat></PredecessorLink>\n"
"    </Task>\n"
"  </Tasks>\n"
"</Project>";
        QVERIFY(MsProject::looksLike(xml));
        Project p;
        QStringList warnings;
        QString error;
        QVERIFY2(MsProject::read(xml, &p, &warnings, &error), qPrintable(error));
        QCOMPARE(p.tasks.size(), 4);
        QVERIFY(p.isSummary(0));
        QCOMPARE(p.tasks[3].links.size(), 2);
        QCOMPARE(p.tasks[3].links[0].lag, 2);
        QCOMPARE(warnings.size(), 1);
        QCOMPARE(p.tasks[1].duration, 2);
    }

    void backendUndoesAndRedoes() {
        Backend backend;
        QVERIFY(!backend.dirty());
        const int uid = backend.addTask(0, QString(), false);
        QVERIFY(backend.dirty());
        QVERIFY(backend.setName(uid, "Pour slab"));
        QCOMPARE(backend.project().tasks[0].name, QString("Pour slab"));
        backend.undo();
        QCOMPARE(backend.project().tasks[0].name, QString("New task"));
        backend.redo();
        QCOMPARE(backend.project().tasks[0].name, QString("Pour slab"));
        backend.undo();
        backend.undo();
        QCOMPARE(backend.taskCount(), 0);
        QVERIFY(!backend.dirty());
    }

    void backendRefusesLoops() {
        Backend backend;
        const int a = backend.addTask(0, QString(), false);
        const int b = backend.addTask(1, QString(), false);
        QVERIFY(backend.addLink(a, b));
        QVERIFY(!backend.addLink(b, a));
        QVERIFY(backend.messageIsError());
        QVERIFY(!backend.addLink(a, b));
    }

    void backendDragIsOneUndoStep() {
        Backend backend;
        const int uid = backend.addTask(0, QString(), false);
        const QDate start = backend.schedule().rows[0].start;
        backend.beginGesture();
        backend.dragStart(uid, start.addDays(7));
        backend.dragStart(uid, start.addDays(14));
        backend.endGesture();
        QCOMPARE(backend.schedule().rows[0].start, backend.project().calendar().nextWorkday(start.addDays(14)));
        backend.undo();
        QVERIFY(!backend.project().tasks[0].constraint.isValid());
        QCOMPARE(backend.taskCount(), 1);
    }

    void backendProgressImpliesActuals() {
        Backend backend;
        const int uid = backend.addTask(0, QString(), false);
        QVERIFY(backend.setPercent(uid, 50));
        QVERIFY(backend.project().tasks[0].actualStart.isValid());
        QVERIFY(!backend.project().tasks[0].actualFinish.isValid());
        QVERIFY(backend.setPercent(uid, 100));
        QVERIFY(backend.project().tasks[0].actualFinish.isValid());
        QVERIFY(backend.setPercent(uid, 0));
        QVERIFY(!backend.project().tasks[0].actualStart.isValid());
        QVERIFY(!backend.project().tasks[0].actualFinish.isValid());
    }

    void backendIndentsAndMovesBlocks() {
        Backend backend;
        const int a = backend.addTask(0, QString(), false);
        const int b = backend.addTask(1, QString(), false);
        const int c = backend.addTask(2, QString(), false);
        QVERIFY(backend.indent(b));
        QVERIFY(backend.isSummary(a));
        QVERIFY(backend.moveTask(c, -1));
        QCOMPARE(backend.rowOf(c), 0);
        QCOMPARE(backend.rowOf(a), 1);
        QCOMPARE(backend.rowOf(b), 2);
        QVERIFY(backend.outdent(b));
        QVERIFY(!backend.isSummary(a));
        QVERIFY(backend.deleteTask(c));
        QCOMPARE(backend.taskCount(), 2);
    }

    void backendSavesAndReopens() {
        QTemporaryDir dir;
        Backend backend;
        backend.setProjectName("Clinic");
        const int a = backend.addTask(0, QString(), false);
        const int b = backend.addTask(1, QString(), true);
        backend.addLink(a, b);
        const QString path = dir.filePath("clinic.truss");
        QVERIFY(backend.saveAs(path));
        QVERIFY(!backend.dirty());
        QVERIFY(backend.save());

        Backend reopened;
        QVERIFY(reopened.openPath(path));
        QCOMPARE(reopened.project().toJson(), backend.project().toJson());
        QCOMPARE(reopened.fileName(), QString("clinic.truss"));
        QVERIFY(!reopened.dirty());
    }

    void backendNeverSavesOverAnImport() {
        QTemporaryDir dir;
        Backend backend;
        backend.addTask(0, QString(), false);
        const QString xml = dir.filePath("plan.xml");
        QVERIFY(backend.exportTo(xml));
        Backend imported;
        QVERIFY(imported.openPath(xml));
        QCOMPARE(imported.taskCount(), 1);
        QCOMPARE(imported.fileName(), QString("plan.xml"));
        QVERIFY(!imported.save());
    }

    void pdfExportWritesAPdf() {
        QTemporaryDir dir;
        Project p = project({task(1, 0, {}, 0), task(2, 4, {}, 1), task(3, 3, {{2}}, 1)});
        for (bool lookahead : {false, true}) {
            const QString path = dir.filePath(lookahead ? "look.pdf" : "all.pdf");
            QString error;
            QVERIFY2(PdfExport::write(p, p.schedule(), path, lookahead, monday, &error), qPrintable(error));
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            QVERIFY(file.read(4) == "%PDF");
        }
    }

    void painterHitTestsWhatItPaints() {
        const Project p = project({task(1, 3), task(2, 2, {{1}})});
        const Schedule s = p.schedule();
        GanttOptions o;
        o.rows = {0, 1};
        o.from = monday;
        o.dayWidth = 20;
        o.tableWidth = 300;
        o.rowHeight = 30;
        o.headerHeight = 40;
        const GanttPainter gantt(p, s, o, QSizeF(1000, 400));
        QCOMPARE(gantt.barRect(0).left(), 300.0);
        QCOMPARE(gantt.barRect(0).right(), 360.0);
        QCOMPARE(gantt.barRect(1).left(), 360.0);
        QCOMPARE(gantt.dateAt(345), QDate(2026, 1, 7));
        QCOMPARE(gantt.listRowAt(40 + 45), 1);
        QCOMPARE(gantt.listRowAt(20), -1);
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QString("black"));
    }

    void themeReadsAccent() {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("theme");
        write(dir.path() + "/theme/colors.toml", "accent = \"#112233\"\n");
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#112233"));
        QCOMPARE(theme.accentForeground(), QString("white"));
    }

    void themeFollowsHyprlandRounding() {
        QTemporaryDir dir;
        const QString response = dir.filePath("response.json"), command = dir.filePath("hyprctl");
        write(command, "#!/bin/sh\ncat '" + response.toUtf8() + "'\n");
        QVERIFY(QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        write(response, "{\"int\":0}");
        Theme theme(dir.path(), nullptr, command);
        QCOMPARE(theme.radius(), 0);
        write(response, "{\"int\":6}");
        QTRY_COMPARE(theme.radius(), 6);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        write(dir.path() + "/language", "pt-BR\n");
        write(dir.path() + "/pt.json", "{\"Save\": \"Guardar\", \"Open\": \"Abrir\"}");
        write(dir.path() + "/pt-BR.json", "{\"Save\": \"Salvar\"}");
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        write(dir.path() + "/language", "ru\n");
        write(dir.path() + "/en.json", "{\"%n tasks\": {\"one\": \"%n task\", \"other\": \"%n tasks\"}}");
        write(dir.path() + "/ru.json", "{\"%n tasks\": {\"one\": \"%n задача\", \"few\": \"%n задачи\", \"many\": \"%n задач\", \"other\": \"%n задачи\"}}");
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n tasks", nullptr, 21), QString("%n задача"));
        QCOMPARE(translator.translate("Main", "%n tasks", nullptr, 22), QString("%n задачи"));
        QCOMPARE(translator.translate("Main", "%n tasks", nullptr, 25), QString("%n задач"));
        QCOMPARE(Translator::pluralCategory("ar", 11), QString("many"));
        QCOMPARE(Translator::pluralCategory("ja", 1), QString("other"));
    }

    // Every catalog shipped in the binary is valid JSON and keeps the
    // placeholders of the English it translates.
    void catalogsKeepPlaceholders() {
        const QRegularExpression placeholder("%(\\d|n)");
        for (const auto &name : QDir(":/i18n").entryList({"*.json"})) {
            QFile file(":/i18n/" + name);
            QVERIFY(file.open(QIODevice::ReadOnly));
            QJsonParseError error;
            const QJsonObject catalog = QJsonDocument::fromJson(file.readAll(), &error).object();
            QVERIFY2(error.error == QJsonParseError::NoError, qPrintable(name + ": " + error.errorString()));
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                QStringList want;
                for (const auto &m : placeholder.globalMatch(it.key()))
                    want << m.captured(0);
                want.sort();
                QStringList forms;
                if (it.value().isObject())
                    for (const auto &form : it.value().toObject())
                        forms << form.toString();
                else
                    forms << it.value().toString();
                for (const auto &form : forms) {
                    QStringList have;
                    for (const auto &m : placeholder.globalMatch(form))
                        have << m.captured(0);
                    have.sort();
                    QVERIFY2(have == want, qPrintable(name + ": " + it.key()));
                }
            }
        }
    }
};

QTEST_MAIN(TrussTests)
#include "truss_tests.moc"
