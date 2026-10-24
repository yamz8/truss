#pragma once

#include <QColor>
#include <QFont>
#include <QList>
#include <QRectF>

#include "project.h"

class QPainter;

struct GanttColors {
    QColor background, headerBackground, grid, weekend, stripe, text, mutedText;
    QColor bar, critical, progress, baseline, summary, link, criticalLink, statusLine, selection, accent;

    static GanttColors screen(const QColor &accent);
    static GanttColors print();
};

// What to draw and where: the rows to show (indices into the project's
// tasks), the visible stretch of calendar, and how big everything is.
struct GanttOptions {
    QList<int> rows;
    QDate from;
    int days = 60;
    double dayWidth = 24;
    double rowHeight = 28;
    double headerHeight = 44;
    double tableWidth = 560;
    double scrollX = 0;
    double scrollY = 0;
    bool lookahead = false;
    int selectedUid = -1;
    int hoverUid = -1;
    int radius = 0;
    QFont font;
    GanttColors colors;
};

// Lays out and paints the table and the chart. The window and the PDF export
// both draw through it, so a printed schedule looks like the one on screen,
// and the window hit-tests against the same geometry it paints.
class GanttPainter {
public:
    GanttPainter(const Project &project, const Schedule &schedule, const GanttOptions &options, const QSizeF &size);

    void paint(QPainter *painter) const;

    struct Column {
        QString title;
        double width;
        Qt::Alignment alignment;
    };
    QList<Column> columns() const;
    double chartLeft() const { return m_options.tableWidth; }
    double xOf(const QDate &date) const;
    QDate dateAt(double x) const;
    double rowTop(int listRow) const;
    int listRowAt(double y) const;
    // The bar's rectangle; a milestone's is the square its diamond sits in.
    QRectF barRect(int listRow) const;
    QPointF linkKnob(int listRow) const;
    double barPoint(int listRow, bool finish) const;

private:
    void paintTimescale(QPainter *painter) const;
    void paintGrid(QPainter *painter) const;
    void paintLinks(QPainter *painter) const;
    void paintBars(QPainter *painter) const;
    void paintTable(QPainter *painter) const;
    QString cell(int column, int row) const;

    const Project &m_project;
    const Schedule &m_schedule;
    GanttOptions m_options;
    QSizeF m_size;
    QList<int> m_listRowOf;
};
