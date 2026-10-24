#pragma once

#include <QObject>
#include <QUrl>

// Open and save dialogs, behind an interface so tests can stand in a fake.
// The pattern follows Omacut (MIT, David Heinemeier Hansson).
class FilePicker : public QObject {
    Q_OBJECT

public:
    enum class Kind { Schedule, MsProject, Pdf };

    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    virtual ~FilePicker() = default;

    // Opens a truss schedule or Microsoft Project XML.
    virtual void openSchedule() = 0;
    virtual void saveFile(Kind kind, const QUrl &suggestedUrl) = 0;

signals:
    void openSelected(const QUrl &url);
    void saveSelected(FilePicker::Kind kind, const QUrl &url);
    void failed(const QString &message);
};
