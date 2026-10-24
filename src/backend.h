#pragma once

#include <QDate>
#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include "filepicker.h"
#include "project.h"

// The open schedule: every edit, undo and redo, the computed dates, and the
// files it comes from and goes to. QML reads it as `backend`; GanttView
// paints straight from project() and schedule().
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(QString projectName READ projectName NOTIFY changed)
    Q_PROPERTY(QString fileName READ fileName NOTIFY changed)
    Q_PROPERTY(bool dirty READ dirty NOTIFY changed)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)
    Q_PROPERTY(int taskCount READ taskCount NOTIFY changed)
    Q_PROPERTY(int criticalCount READ criticalCount NOTIFY changed)
    Q_PROPERTY(bool hasBaseline READ hasBaseline NOTIFY changed)
    Q_PROPERTY(QString scheduleError READ scheduleError NOTIFY changed)
    Q_PROPERTY(QDate finishDate READ finishDate NOTIFY changed)
    Q_PROPERTY(QDate startDate READ startDate NOTIFY changed)
    Q_PROPERTY(QDate statusDate READ statusDate NOTIFY changed)
    Q_PROPERTY(bool workSaturdays READ workSaturdays NOTIFY changed)
    Q_PROPERTY(int selectedUid READ selectedUid WRITE setSelectedUid NOTIFY selectionChanged)
    Q_PROPERTY(bool lookahead READ lookahead WRITE setLookahead NOTIFY viewChanged)
    Q_PROPERTY(QDate lookaheadStart READ lookaheadStart NOTIFY viewChanged)
    Q_PROPERTY(int lookaheadCount READ lookaheadCount NOTIFY viewChanged)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    Q_PROPERTY(bool messageIsError READ messageIsError NOTIFY messageChanged)

public:
    explicit Backend(FilePicker *picker = nullptr, QObject *parent = nullptr);

    const Project &project() const { return m_project; }
    const Schedule &schedule() const { return m_schedule; }
    QList<int> visibleRows() const;

    int revision() const { return m_revision; }
    QString projectName() const { return m_project.name; }
    QString fileName() const;
    QString path() const { return m_path; }
    bool dirty() const { return m_stateId != m_savedStateId; }
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    int taskCount() const { return m_project.tasks.size(); }
    int criticalCount() const { return m_schedule.criticalCount; }
    bool hasBaseline() const { return m_project.hasBaseline(); }
    QString scheduleError() const { return m_schedule.error; }
    QDate finishDate() const { return m_schedule.finish; }
    QDate startDate() const { return m_project.start; }
    QDate statusDate() const { return m_project.effectiveStatusDate(); }
    bool workSaturdays() const { return m_project.workdays & (1 << 5); }
    int selectedUid() const { return m_selectedUid; }
    void setSelectedUid(int uid);
    bool lookahead() const { return m_lookahead; }
    void setLookahead(bool on);
    QDate lookaheadStart() const { return m_lookaheadStart; }
    int lookaheadCount() const;
    QString message() const { return m_message; }
    bool messageIsError() const { return m_messageIsError; }

    // Reading
    Q_INVOKABLE QVariantMap task(int uid) const;
    Q_INVOKABLE QVariantList predecessorChoices(int uid) const;
    Q_INVOKABLE int rowOf(int uid) const { return m_project.indexOf(uid); }
    Q_INVOKABLE bool isSummary(int uid) const { return m_project.isSummary(m_project.indexOf(uid)); }
    Q_INVOKABLE QString formatDate(const QDate &date) const;
    Q_INVOKABLE bool isValidDate(const QString &text) const;
    Q_INVOKABLE QString finishText() const { return formatDate(m_schedule.finish); }
    Q_INVOKABLE QString startText() const { return formatDate(m_project.start); }
    Q_INVOKABLE QString statusText() const { return formatDate(m_project.statusDate); }
    Q_INVOKABLE QString todayText() const { return formatDate(QDate::currentDate()); }
    Q_INVOKABLE QString lookaheadRange() const;
    Q_INVOKABLE void lookaheadToStatusWeek();

    // Selection
    Q_INVOKABLE void selectNext(int step);

    // Editing; each is one undo step, and each says what went wrong.
    Q_INVOKABLE int addTask(int row, const QString &startIso, bool milestone);
    Q_INVOKABLE bool deleteTask(int uid);
    Q_INVOKABLE bool setName(int uid, const QString &name);
    Q_INVOKABLE bool setDuration(int uid, int days);
    Q_INVOKABLE bool nudgeDuration(int uid, int days);
    Q_INVOKABLE bool setConstraint(int uid, const QString &iso);
    Q_INVOKABLE bool shiftTask(int uid, int workdays);
    Q_INVOKABLE bool setPercent(int uid, int percent);
    Q_INVOKABLE bool setActualStart(int uid, const QString &iso);
    Q_INVOKABLE bool setActualFinish(int uid, const QString &iso);
    Q_INVOKABLE bool markStarted(int uid);
    Q_INVOKABLE bool toggleComplete(int uid);
    Q_INVOKABLE bool setNotes(int uid, const QString &notes);
    Q_INVOKABLE bool indent(int uid);
    Q_INVOKABLE bool outdent(int uid);
    Q_INVOKABLE bool moveTask(int uid, int direction);
    Q_INVOKABLE bool addLink(int predecessorUid, int successorUid, const QString &type = "FS", int lag = 0);
    Q_INVOKABLE bool linkToPrevious(int uid);
    Q_INVOKABLE bool removeLink(int successorUid, int predecessorUid);
    Q_INVOKABLE bool removeLinks(int uid);
    Q_INVOKABLE bool setLinkType(int successorUid, int predecessorUid, const QString &type);
    Q_INVOKABLE bool setLinkLag(int successorUid, int predecessorUid, int lag);
    Q_INVOKABLE bool setBaseline();
    Q_INVOKABLE bool clearBaseline();
    Q_INVOKABLE bool setProjectName(const QString &name);
    Q_INVOKABLE bool setProjectStart(const QString &iso);
    Q_INVOKABLE bool setStatusDate(const QString &iso);
    Q_INVOKABLE bool setWorkSaturdays(bool on);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void shiftLookahead(int weeks);

    // A drag in the chart is one undo step however far it moves.
    void beginGesture();
    void endGesture();
    void dragStart(int uid, const QDate &start);
    void dragFinish(int uid, const QDate &finish);

    // Files
    Q_INVOKABLE void newProject();
    Q_INVOKABLE bool openPath(const QString &path);
    // False when the schedule has no file of its own yet; ask for one.
    Q_INVOKABLE bool save();
    Q_INVOKABLE bool saveAs(const QString &path);
    Q_INVOKABLE bool exportTo(const QString &path);
    Q_INVOKABLE void requestOpen();
    Q_INVOKABLE void requestSaveAs();
    Q_INVOKABLE void requestExport(const QString &format);

    void showMessage(const QString &text, bool error = false);

signals:
    void changed();
    void selectionChanged();
    void viewChanged();
    void messageChanged();
    void saved();
    void opened();

private:
    struct State {
        Project project;
        int id;
    };

    void commit(const Project &before);
    void push(const Project &before);
    void recompute();
    bool fail(const QString &message);
    Task *editable(int uid, bool leafOnly = false);
    QDate parse(const QString &iso, bool *ok) const;
    QString suggestedPath(const QString &suffix) const;
    void load(const Project &project, const QString &path, bool ownFile);

    Project m_project;
    Schedule m_schedule;
    QList<State> m_undo, m_redo;
    int m_stateId = 0, m_savedStateId = 0, m_nextStateId = 1;
    int m_revision = 0;
    QString m_path;
    QString m_sourcePath;
    int m_selectedUid = -1;
    bool m_lookahead = false;
    QDate m_lookaheadStart;
    QString m_message;
    bool m_messageIsError = false;
    bool m_gesture = false;
    Project m_gestureBefore;
    FilePicker *m_picker = nullptr;
};
