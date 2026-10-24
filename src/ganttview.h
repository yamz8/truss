#pragma once

#include <QColor>
#include <QPointer>
#include <QQuickPaintedItem>

#include "backend.h"
#include "ganttpainter.h"

// The table and chart in the window, painted by GanttPainter. Drag a bar to
// move it, its right edge to change the duration, and the dot after it onto
// another task to link the two; drag empty space to pan.
class GanttView : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(Backend *source READ backend WRITE setBackend NOTIFY backendChanged)
    Q_PROPERTY(QColor accent READ accent WRITE setAccent NOTIFY styleChanged)
    Q_PROPERTY(int radius READ radius WRITE setRadius NOTIFY styleChanged)
    Q_PROPERTY(double dayWidth READ dayWidth WRITE setDayWidth NOTIFY viewChanged)
    Q_PROPERTY(bool pointerInside READ pointerInside NOTIFY pointerChanged)
    Q_PROPERTY(int pointerRow READ pointerRow NOTIFY pointerChanged)
    Q_PROPERTY(QString pointerDate READ pointerDate NOTIFY pointerChanged)

public:
    explicit GanttView(QQuickItem *parent = nullptr);

    Backend *backend() const { return m_backend; }
    void setBackend(Backend *backend);
    QColor accent() const { return m_accent; }
    void setAccent(const QColor &accent);
    int radius() const { return m_radius; }
    void setRadius(int radius);
    double dayWidth() const { return m_dayWidth; }
    void setDayWidth(double width);
    bool pointerInside() const { return m_pointerInside; }
    int pointerRow() const { return m_pointerRow; }
    QString pointerDate() const { return m_pointerDate; }

    // Where a new task goes when the pointer isn't over the chart: the
    // middle of what's visible.
    Q_INVOKABLE QString centerDate() const;
    Q_INVOKABLE void zoom(double factor);
    Q_INVOKABLE void fit();
    Q_INVOKABLE void scrollToStatusDate();
    Q_INVOKABLE void reveal(int uid);

    void paint(QPainter *painter) override;

signals:
    void backendChanged();
    void styleChanged();
    void viewChanged();
    void pointerChanged();
    void editRequested();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
    enum class Mode { None, Pan, Move, Resize, Link, Table };

    GanttOptions options() const;
    GanttPainter painter(const GanttOptions &options) const;
    // The table keeps the width it was dragged to, within what the window allows.
    double tableWidth() const { return std::clamp(m_tableWidth, 260.0, std::max(260.0, width() - 220)); }
    double chartWidth() const { return std::max(1.0, width() - tableWidth()); }
    void clamp();
    void scrollToDay(const QDate &date, double fraction);
    void updatePointer(const QPointF &position);
    void revealVertically(int uid);

    QPointer<Backend> m_backend;
    QColor m_accent = QColor("#FFD60A");
    int m_radius = 0;
    double m_dayWidth = 22;
    double m_tableWidth = 560;
    double m_scrollDays = -3;
    double m_scrollY = 0;
    int m_hoverUid = -1;

    Mode m_mode = Mode::None;
    bool m_dragging = false;
    QPointF m_pressPosition, m_linkPosition;
    double m_pressScrollDays = 0, m_pressScrollY = 0, m_pressTableWidth = 0;
    int m_dragUid = -1;
    QDate m_pressStart;

    bool m_pointerInside = false;
    int m_pointerRow = -1;
    QString m_pointerDate;
};
