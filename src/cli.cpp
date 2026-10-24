#include "cli.h"

#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <algorithm>
#include <cstdio>

#include "msproject.h"
#include "pdfexport.h"

namespace {
void print(FILE *stream, const QString &text) { fprintf(stream, "%s\n", qPrintable(text)); }
void print(const QJsonObject &object) { fprintf(stdout, "%s", QJsonDocument(object).toJson().constData()); }
int fail(const QString &message) {
    print(stderr, message);
    return 1;
}
QString iso(const QDate &date) { return date.isValid() ? date.toString(Qt::ISODate) : QString(); }

bool loadProject(const QString &path, Project *project, QStringList *warnings, QString *error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = path + ": " + file.errorString();
        return false;
    }
    const QByteArray data = file.readAll();
    if (MsProject::looksLike(data)) {
        if (!MsProject::read(data, project, warnings, error)) {
            *error = path + ": " + *error;
            return false;
        }
        if (project->name.isEmpty())
            project->name = QFileInfo(path).completeBaseName();
        return true;
    }
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        *error = path + ": neither a truss schedule nor Microsoft Project XML"
                 + (parseError.error != QJsonParseError::NoError ? " (" + parseError.errorString() + ")" : QString());
        return false;
    }
    if (!Project::fromJson(document.object(), project, error)) {
        *error = path + ": " + *error;
        return false;
    }
    return true;
}

struct Command {
    QCommandLineParser parser;
    Command(const QString &name, const QString &description, bool schedule = true) {
        parser.setApplicationDescription(description);
        parser.addHelpOption();
        parser.addPositionalArgument(name, description, name);
        if (schedule)
            parser.addPositionalArgument("schedule", "A .truss schedule or Microsoft Project XML", "<schedule>");
    }
    void json() { parser.addOption({"json", "Print the result as JSON"}); }
    void from() {
        parser.addOption({"from", "First day of the look-ahead, YYYY-MM-DD (default: the Monday of the status date's week)",
                          "date"});
    }
    bool isJson() const { return parser.isSet("json"); }
    QString argument(int index) const { return parser.positionalArguments().value(index); }
    bool load(Project &project, QStringList *warnings = nullptr) const {
        if (argument(1).isEmpty()) {
            print(stderr, "Name a schedule.");
            return false;
        }
        QString error;
        QStringList ignored;
        if (!loadProject(argument(1), &project, warnings ? warnings : &ignored, &error)) {
            print(stderr, error);
            return false;
        }
        return true;
    }
    bool lookaheadStart(const Project &project, QDate *start) const {
        if (!parser.isSet("from")) {
            *start = weekStart(project.effectiveStatusDate());
            return true;
        }
        *start = QDate::fromString(parser.value("from"), Qt::ISODate);
        if (!start->isValid()) {
            print(stderr, "--from takes a date as YYYY-MM-DD.");
            return false;
        }
        return true;
    }
};

QJsonObject taskJson(const Project &project, const Schedule &schedule, int row) {
    const Task &task = project.tasks[row];
    const Scheduled &s = schedule.rows[row];
    QJsonArray links;
    for (const auto &link : task.links) {
        QJsonObject l{{"uid", link.predecessor}, {"type", linkTypeName(link.type)}};
        if (link.lag)
            l["lag"] = link.lag;
        links << l;
    }
    QJsonObject object{{"row", row + 1},
                       {"uid", task.uid},
                       {"name", task.name},
                       {"level", task.level},
                       {"summary", s.summary},
                       {"milestone", !s.summary && task.duration == 0},
                       {"start", iso(s.start)},
                       {"finish", iso(s.finish)},
                       {"duration", s.ef - s.es},
                       {"percent", s.percent},
                       {"done", s.done}};
    if (!s.summary) {
        object["totalFloat"] = s.totalFloat;
        object["critical"] = s.critical;
        object["predecessors"] = links;
    }
    if (task.constraint.isValid())
        object["startNoEarlierThan"] = iso(task.constraint);
    if (task.actualStart.isValid())
        object["actualStart"] = iso(task.actualStart);
    if (task.actualFinish.isValid())
        object["actualFinish"] = iso(task.actualFinish);
    if (task.baselineFinish.isValid()) {
        const Calendar cal = project.calendar();
        object["baselineStart"] = iso(task.baselineStart);
        object["baselineFinish"] = iso(task.baselineFinish);
        object["finishVariance"] = cal.index(s.finish.addDays(1)) - cal.index(task.baselineFinish.addDays(1));
    }
    return object;
}

QString taskLine(const Project &project, const Schedule &schedule, int row) {
    const Task &task = project.tasks[row];
    const Scheduled &s = schedule.rows[row];
    return QString("%1 %2  %3  %4  %5  %6%7")
        .arg(row + 1, 4)
        .arg(s.critical ? "*" : " ")
        .arg(iso(s.start), iso(s.finish))
        .arg(QString("%1d").arg(s.ef - s.es), 5)
        .arg(s.summary || s.done ? QString("     ") : QString("%1d").arg(s.totalFloat, 4))
        .arg(QString(task.level * 2, ' ') + (task.name.isEmpty() ? "(untitled)" : task.name));
}

QJsonObject summaryJson(const Project &project, const Schedule &schedule) {
    return {{"name", project.name},
            {"start", iso(project.start)},
            {"finish", iso(schedule.finish)},
            {"statusDate", iso(project.effectiveStatusDate())},
            {"tasks", int(project.tasks.size())},
            {"critical", schedule.criticalCount},
            {"baseline", project.hasBaseline()}};
}

int check(const QStringList &arguments) {
    Command command("check", "Report problems in a schedule: loops, missing logic, and odd progress.");
    command.json();
    command.parser.process(arguments);
    Project project;
    QStringList notes;
    if (!command.load(project, &notes))
        return 1;
    const Schedule schedule = project.schedule();
    struct Problem { int row; bool error; QString message; };
    QList<Problem> problems;
    for (const auto &note : notes)
        problems << Problem{0, false, note};
    if (!schedule.error.isEmpty())
        problems << Problem{0, true, schedule.error};

    QSet<int> predecessors;
    for (const auto &task : project.tasks)
        for (const auto &link : task.links)
            predecessors.insert(link.predecessor);
    const QDate status = project.effectiveStatusDate();
    int firstLeaf = -1;
    for (int i = 0; i < project.tasks.size(); ++i) {
        if (project.isSummary(i))
            continue;
        if (firstLeaf < 0)
            firstLeaf = i;
        const Task &task = project.tasks[i];
        const Scheduled &s = schedule.rows[i];
        if (task.name.trimmed().isEmpty())
            problems << Problem{i + 1, false, "Has no name"};
        if (i != firstLeaf && task.links.isEmpty() && !task.constraint.isValid() && !task.actualStart.isValid())
            problems << Problem{i + 1, false, "Has no predecessor, so it starts with the project"};
        if (!predecessors.contains(task.uid) && s.finish < schedule.finish && !s.done)
            problems << Problem{i + 1, false, "Has no successor, so a delay here won't show at the finish"};
        if (task.actualStart.isValid() && task.actualStart > status)
            problems << Problem{i + 1, false, "Actual start is after the status date"};
        if (task.actualFinish.isValid() && task.actualFinish > status)
            problems << Problem{i + 1, false, "Actual finish is after the status date"};
        if (!s.done && !task.actualStart.isValid() && task.baselineStart.isValid() && task.baselineStart <= status)
            problems << Problem{i + 1, false, "Was planned to start by the status date but hasn't"};
    }

    const int errors = int(std::count_if(problems.begin(), problems.end(), [](const Problem &p) { return p.error; }));
    if (command.isJson()) {
        QJsonArray list;
        for (const auto &problem : problems)
            list << QJsonObject{{"row", problem.row ? QJsonValue(problem.row) : QJsonValue()},
                                {"severity", problem.error ? "error" : "warning"},
                                {"message", problem.message}};
        QJsonObject result = summaryJson(project, schedule);
        result["ok"] = errors == 0;
        result["problems"] = list;
        print(result);
        return errors ? 1 : 0;
    }
    for (const auto &problem : problems)
        print(problem.error ? stderr : stdout,
              QString("%1:%2%3: %4")
                  .arg(command.argument(1), problem.row ? QString("row %1 ").arg(problem.row) : QString(),
                       problem.error ? "error" : "warning", problem.message));
    print(stdout, QString("%1 tasks, finishes %2, %3 critical, %4 errors, %5 warnings")
                      .arg(project.tasks.size())
                      .arg(iso(schedule.finish))
                      .arg(schedule.criticalCount)
                      .arg(errors)
                      .arg(problems.size() - errors));
    return errors ? 1 : 0;
}

int scheduleCommand(const QStringList &arguments, bool lookahead) {
    Command command(lookahead ? "lookahead" : "schedule",
                    lookahead ? "List the work in a three-week look-ahead window."
                              : "List every task with its computed dates, float, and the critical path (*).");
    command.json();
    if (lookahead)
        command.from();
    else
        command.parser.addOption({"critical", "Only the critical path"});
    command.parser.process(arguments);
    Project project;
    if (!command.load(project))
        return 1;
    const Schedule schedule = project.schedule();
    QDate from;
    if (lookahead && !command.lookaheadStart(project, &from))
        return 1;
    QList<int> rows;
    if (lookahead)
        rows = project.lookaheadRows(schedule, from);
    else
        for (int i = 0; i < project.tasks.size(); ++i)
            if (!command.parser.isSet("critical") || schedule.rows[i].critical)
                rows << i;
    if (command.isJson()) {
        QJsonArray list;
        for (int row : rows)
            list << taskJson(project, schedule, row);
        QJsonObject result = summaryJson(project, schedule);
        if (lookahead) {
            result["from"] = iso(from);
            result["to"] = iso(from.addDays(20));
        }
        if (!schedule.error.isEmpty())
            result["error"] = schedule.error;
        result["rows"] = list;
        print(result);
        return schedule.error.isEmpty() ? 0 : 1;
    }
    if (lookahead)
        print(stdout, QString("Look-ahead %1 to %2").arg(iso(from), iso(from.addDays(20))));
    print(stdout, "   #    Start       Finish        Dur  Float  Task");
    for (int row : rows)
        print(stdout, taskLine(project, schedule, row));
    print(stdout, QString("Finishes %1, %2 critical (*)").arg(iso(schedule.finish)).arg(schedule.criticalCount));
    if (!schedule.error.isEmpty())
        return fail(schedule.error);
    return 0;
}

int exportCommand(const QStringList &arguments) {
    Command command("export", "Write a schedule as PDF, Microsoft Project XML, or truss, chosen by the extension.");
    command.parser.addPositionalArgument("output", "File ending in .pdf, .xml, or .truss", "<output>");
    command.parser.addOption({"lookahead", "PDF only: print the three-week look-ahead instead of the whole schedule"});
    command.from();
    command.json();
    command.parser.process(arguments);
    const QString output = command.argument(2);
    const QString format = QFileInfo(output).suffix().toLower();
    if (format != "pdf" && format != "xml" && format != "truss")
        return fail("Name an output file ending in .pdf, .xml, or .truss.");
    Project project;
    QStringList warnings;
    if (!command.load(project, &warnings))
        return 1;
    for (const auto &warning : warnings)
        print(stderr, "warning: " + warning);
    const Schedule schedule = project.schedule();
    QDate from;
    if (!command.lookaheadStart(project, &from))
        return 1;
    QDir().mkpath(QFileInfo(output).absolutePath());
    QString error;
    if (format == "pdf") {
        if (!PdfExport::write(project, schedule, output, command.parser.isSet("lookahead"), from, &error))
            return fail(output + ": " + error);
    } else {
        QSaveFile file(output);
        const QByteArray data = format == "xml" ? MsProject::write(project, schedule)
                                                : QJsonDocument(project.toJson()).toJson(QJsonDocument::Indented);
        if (!file.open(QIODevice::WriteOnly) || file.write(data) < 0 || !file.commit())
            return fail(output + ": " + file.errorString());
    }
    if (command.isJson())
        print({{"output", QFileInfo(output).absoluteFilePath()}, {"format", format}, {"tasks", int(project.tasks.size())}});
    else
        print(stdout, "Wrote " + output);
    return 0;
}

int example(const QStringList &arguments) {
    Command command("example", "Write a made-up house build, with a baseline and some progress, to try truss with.", false);
    command.parser.addPositionalArgument("output", "The .truss file to create", "<output>");
    command.json();
    command.parser.process(arguments);
    const QString output = command.argument(1);
    if (output.isEmpty())
        return fail("Name the .truss file to create.");
    if (QFileInfo::exists(output))
        return fail(output + " already exists.");
    const Project project = exampleProject(QDate::currentDate());
    QDir().mkpath(QFileInfo(output).absolutePath());
    QSaveFile file(output);
    if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(project.toJson()).toJson(QJsonDocument::Indented)) < 0 ||
        !file.commit())
        return fail(output + ": " + file.errorString());
    if (command.isJson())
        print({{"output", QFileInfo(output).absoluteFilePath()}, {"tasks", int(project.tasks.size())}});
    else
        print(stdout, "Created " + output);
    return 0;
}

// As Hype does: one shared copy, linked into Claude Code, found directly by Codex.
int skill(const QStringList &arguments) {
    Command command("skill", "Print the agent skill, or install it for your coding agents with: skill install.", false);
    command.parser.addPositionalArgument("install", "Copy to ~/.agents/skills/truss and link into ~/.claude/skills", "[install]");
    command.parser.process(arguments);
    QFile bundled(":/skill.md");
    if (!bundled.open(QIODevice::ReadOnly))
        return 1;
    const QByteArray text = bundled.readAll();
    if (command.argument(1).isEmpty()) {
        fputs(text.constData(), stdout);
        return 0;
    }
    if (command.argument(1) != "install")
        return fail("Use truss skill to print the skill, or truss skill install.");
    const QDir home = QDir::home();
    const QString directory = home.filePath(".agents/skills/truss");
    QSaveFile file(directory + "/SKILL.md");
    if (!QDir().mkpath(directory) || !file.open(QIODevice::WriteOnly) || file.write(text) < 0 || !file.commit())
        return fail("Could not write " + file.fileName());
    print(stdout, "Installed " + file.fileName());
    if (!home.exists(".claude"))
        return 0;
    const QString link = home.filePath(".claude/skills/truss");
    const QFileInfo existing(link);
    if (existing.isSymLink())
        QFile::remove(link);
    else if (existing.exists())
        return fail(link + " exists and is not a link; leaving it alone.");
    if (!home.mkpath(".claude/skills") || !QFile::link("../../.agents/skills/truss", link))
        return fail("Could not link " + link);
    print(stdout, "Linked " + link);
    return 0;
}

int help(const QStringList &arguments) {
    const QString topic = arguments.value(2);
    if (isCliCommand(topic) && topic != "help")
        return runCli({arguments[0], topic, "--help"});
    print(stdout, "Usage: truss <command> [options]\n\n" + cliSummary());
    return 0;
}
}

QString cliSummary() {
    return "Window:\n"
           "  open [schedule]                 Open the scheduler, on a schedule if given\n\n"
           "Commands that need no display (truss help <command> for options):\n"
           "  check <schedule>                Report loops, missing logic, and odd progress\n"
           "  schedule <schedule>             List tasks with dates, float, and the critical path\n"
           "  lookahead <schedule>            List the work in a three-week window\n"
           "  export <schedule> <output>      Write PDF, Microsoft Project XML, or .truss\n"
           "  example <output>                Write a sample schedule to try\n"
           "  skill [install]                 Print the skill for coding agents, or install it\n\n"
           "A schedule is a .truss file or Microsoft Project XML (MSPDI).";
}

bool isCliCommand(const QString &word) {
    return QStringList{"check", "schedule", "lookahead", "export", "example", "skill", "help", "--help", "-h"}.contains(word);
}

int runCli(const QStringList &arguments) {
    const QString command = arguments.value(1);
    return command == "check"       ? check(arguments)
           : command == "schedule"  ? scheduleCommand(arguments, false)
           : command == "lookahead" ? scheduleCommand(arguments, true)
           : command == "export"    ? exportCommand(arguments)
           : command == "example"   ? example(arguments)
           : command == "skill"     ? skill(arguments)
                                    : help(arguments);
}

Project exampleProject(const QDate &today) {
    Project project;
    project.name = "Maple Street Duplex";
    // Three weeks in, so the look-ahead and progress have something to show.
    project.start = weekStart(today).addDays(-21);

    struct Row { int level; const char *name; int duration; QList<Link> links; };
    // Links name rows by position (1-based), which is also each row's uid.
    const QList<Row> rows = {
        {0, "Preconstruction", 0, {}},
        {1, "Permits approved", 0, {}},
        {1, "Mobilize site", 3, {{2}}},
        {0, "Sitework", 0, {}},
        {1, "Clear and grade", 4, {{3}}},
        {1, "Excavate footings", 3, {{5}}},
        {1, "Underground utilities", 5, {{6, LinkType::SS, 2}}},
        {0, "Foundation", 0, {}},
        {1, "Form and pour footings", 4, {{6}}},
        {1, "Foundation walls", 6, {{9}}},
        {1, "Waterproof and backfill", 3, {{10}}},
        {1, "Slab on grade", 3, {{11}, {7}}},
        {0, "Framing", 0, {}},
        {1, "Frame walls", 8, {{12}}},
        {1, "Roof trusses", 4, {{14}}},
        {1, "Sheathing and wrap", 4, {{15, LinkType::SS, 2}}},
        {1, "Framing inspection", 0, {{16}}},
        {0, "Rough-ins", 0, {}},
        {1, "Rough plumbing", 5, {{15}}},
        {1, "Rough electrical", 6, {{19, LinkType::SS, 1}}},
        {1, "HVAC rough-in", 5, {{19, LinkType::SS, 2}}},
        {1, "Rough-in inspection", 0, {{19}, {20}, {21}, {17}}},
        {0, "Envelope", 0, {}},
        {1, "Roofing", 5, {{16}}},
        {1, "Windows and doors", 4, {{16}}},
        {1, "Siding", 8, {{25}}},
        {0, "Interiors", 0, {}},
        {1, "Insulation", 3, {{22}}},
        {1, "Drywall", 10, {{28}}},
        {1, "Paint", 6, {{29}}},
        {1, "Cabinets and trim", 6, {{30, LinkType::SS, 3}}},
        {1, "Flooring", 5, {{30}}},
        {1, "Fixtures and finishes", 5, {{32}, {31}}},
        {0, "Closeout", 0, {}},
        {1, "Final inspection", 1, {{33}, {26}, {24}}},
        {1, "Punch list", 4, {{35}}},
        {1, "Substantial completion", 0, {{36}}},
    };
    for (int i = 0; i < rows.size(); ++i) {
        Task task;
        task.uid = i + 1;
        task.name = rows[i].name;
        task.level = rows[i].level;
        task.duration = rows[i].duration;
        task.links = rows[i].links;
        project.tasks << task;
    }
    project.tasks[1].notes = "Building permit and grading permit, both in hand.";
    project.tasks[8].notes = "Footing inspection the morning of the pour.";
    project.normalize();

    // The plan was made before work began, so baseline it as of then.
    project.statusDate = project.start.addDays(-1);
    project.setBaseline(project.schedule());
    project.statusDate = {};

    // Progress as of today: grading ran two days long, utilities and the
    // footings are under way.
    const Calendar cal = project.calendar();
    auto at = [&](int row) -> Task & { return project.tasks[row - 1]; };
    at(2).actualStart = at(2).actualFinish = project.start;
    at(2).percent = 100;
    at(3).actualStart = cal.date(0);
    at(3).actualFinish = cal.date(2);
    at(3).percent = 100;
    at(5).actualStart = cal.date(3);
    at(5).actualFinish = cal.date(8);
    at(5).percent = 100;
    at(6).actualStart = cal.date(9);
    at(6).actualFinish = cal.date(11);
    at(6).percent = 100;
    at(7).actualStart = cal.date(11);
    at(7).percent = 60;
    at(9).actualStart = cal.date(12);
    at(9).percent = 40;
    return project;
}
