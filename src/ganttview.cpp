#include "ganttview.h"

#include <QCursor>
#include <QGuiApplication>
#include <QPainter>
#include <cmath>

#include "backend.h"

namespace {
const double minDayWidth = 1.5;
const double maxDayWidth = 80;
}

GanttView::GanttView(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);
    setAntialiasing(true);
    setFlag(ItemIsFocusScope, false);
    setActiveFocusOnTab(true);
}

void GanttView::setBackend(Backend *backend) {
    if (m_backend == backend)
        return;
    if (m_backend)
        disconnect(m_backend, nullptr, this, nullptr);
    m_backend = backend;
    if (m_backend) {
        connect(m_backend, &Backend::changed, this, [this] { clamp(); update(); });
        connect(m_backend, &Backend::viewChanged, this, [this] { clamp(); update(); });
        connect(m_backend, &Backend::selectionChanged, this, [this] {
            revealVertically(m_backend->selectedUid());
            update();
        });
        connect(m_backend, &Backend::opened, this, [this] {
            m_scrollY = 0;
            scrollToDay(m_backend->schedule().start.addDays(-3), 0);
        });
        scrollToDay(m_backend->project().tasks.isEmpty() ? m_backend->project().effectiveStatusDate().addDays(-7)
                                                         : m_backend->schedule().start.addDays(-3), 0);
    }
    emit backendChanged();
    update();
}

void GanttView::setAccent(const QColor &accent) {
    if (accent == m_accent)
        return;
    m_accent = accent;
    emit styleChanged();
    update();
}

void GanttView::setRadius(int radius) {
    if (radius == m_radius)
        return;
    m_radius = radius;
    emit styleChanged();
    update();
}

void GanttView::setDayWidth(double width) {
    width = std::clamp(width, minDayWidth, maxDayWidth);
    if (qFuzzyCompare(width, m_dayWidth))
        return;
    m_dayWidth = width;
    clamp();
    emit viewChanged();
    update();
}

GanttOptions GanttView::options() const {
    GanttOptions o;
    o.font = QGuiApplication::font();
    o.font.setPixelSize(13);
    o.rowHeight = 30;
    o.headerHeight = 46;
    o.tableWidth = tableWidth();
    o.radius = m_radius;
    o.colors = GanttColors::screen(m_accent);
    o.hoverUid = m_hoverUid;
    o.scrollY = m_scrollY;
    if (!m_backend) {
        o.from = QDate::currentDate();
        return o;
    }
    o.rows = m_backend->visibleRows();
    o.selectedUid = m_backend->selectedUid();
    if (m_backend->lookahead()) {
        o.lookahead = true;
        o.from = m_backend->lookaheadStart();
        o.days = 21;
        o.dayWidth = chartWidth() / 21;
    } else {
        o.from = m_backend->project().start;
        o.dayWidth = m_dayWidth;
        o.scrollX = m_scrollDays * m_dayWidth;
    }
    return o;
}

GanttPainter GanttView::painter(const GanttOptions &options) const {
    return GanttPainter(m_backend->project(), m_backend->schedule(), options, size());
}

void GanttView::paint(QPainter *p) {
    if (!m_backend)
        return;
    const GanttOptions o = options();
    const GanttPainter gantt = painter(o);
    gantt.paint(p);

    if (m_mode == Mode::Link && m_dragging) {
        const int from = o.rows.indexOf(m_backend->project().indexOf(m_dragUid));
        const int target = gantt.listRowAt(m_linkPosition.y());
        if (target >= 0 && target != from) {
            p->fillRect(QRectF(0, gantt.rowTop(target), width(), o.rowHeight), QColor(255, 255, 255, 18));
        }
        if (from >= 0) {
            p->setRenderHint(QPainter::Antialiasing);
            p->setPen(QPen(m_accent, 1.5, Qt::DashLine));
            p->drawLine(gantt.linkKnob(from), m_linkPosition);
        }
    }
}

void GanttView::clamp() {
    if (!m_backend)
        return;
    const GanttOptions o = options();
    const double content = o.rows.size() * o.rowHeight;
    m_scrollY = std::clamp(m_scrollY, 0.0, std::max(0.0, content - (height() - o.headerHeight) + o.rowHeight));

    const Project &project = m_backend->project();
    const Schedule &schedule = m_backend->schedule();
    const QDate status = project.effectiveStatusDate();
    const double low = project.start.daysTo(std::min(schedule.start, status)) - 30;
    const double high = std::max(low, project.start.daysTo(std::max(schedule.finish, status)) + 60 - chartWidth() / m_dayWidth);
    m_scrollDays = std::clamp(m_scrollDays, low, high);
}

void GanttView::scrollToDay(const QDate &date, double fraction) {
    if (!m_backend || !date.isValid())
        return;
    m_scrollDays = m_backend->project().start.daysTo(date) - fraction * chartWidth() / m_dayWidth;
    clamp();
    update();
}

QString GanttView::centerDate() const {
    if (!m_backend)
        return {};
    return painter(options()).dateAt(tableWidth() + chartWidth() / 2).toString(Qt::ISODate);
}

void GanttView::zoom(double factor) {
    if (!m_backend || m_backend->lookahead())
        return;
    const double centerDays = m_scrollDays + chartWidth() / 2 / m_dayWidth;
    setDayWidth(m_dayWidth * factor);
    m_scrollDays = centerDays - chartWidth() / 2 / m_dayWidth;
    clamp();
    update();
}

void GanttView::fit() {
    if (!m_backend || m_backend->lookahead())
        return;
    const Schedule &schedule = m_backend->schedule();
    const double days = std::max<qint64>(14, schedule.start.daysTo(schedule.finish) + 8);
    setDayWidth(chartWidth() / days);
    scrollToDay(schedule.start.addDays(-3), 0);
}

void GanttView::scrollToStatusDate() {
    if (m_backend && !m_backend->lookahead())
        scrollToDay(m_backend->project().effectiveStatusDate(), 0.3);
}

void GanttView::revealVertically(int uid) {
    if (!m_backend || uid < 0)
        return;
    const GanttOptions o = options();
    const int listRow = o.rows.indexOf(m_backend->project().indexOf(uid));
    if (listRow < 0)
        return;
    const double top = listRow * o.rowHeight, visible = height() - o.headerHeight;
    if (top < m_scrollY)
        m_scrollY = top;
    else if (top + o.rowHeight > m_scrollY + visible)
        m_scrollY = top + o.rowHeight - visible;
    clamp();
}

void GanttView::reveal(int uid) {
    revealVertically(uid);
    if (!m_backend || m_backend->lookahead() || uid < 0)
        return;
    const int row = m_backend->project().indexOf(uid);
    if (row < 0)
        return;
    const Scheduled &s = m_backend->schedule().rows[row];
    const double left = m_backend->project().start.daysTo(s.start);
    const double right = m_backend->project().start.daysTo(s.finish) + 1;
    const double visible = chartWidth() / m_dayWidth;
    if (left < m_scrollDays || right > m_scrollDays + visible)
        m_scrollDays = left - std::max(2.0, visible * 0.2);
    clamp();
    update();
}

void GanttView::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) {
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    clamp();
    update();
}

void GanttView::updatePointer(const QPointF &position) {
    if (!m_backend)
        return;
    const GanttOptions o = options();
    const GanttPainter gantt = painter(o);
    const int listRow = gantt.listRowAt(position.y());
    const int row = listRow >= 0 ? o.rows[listRow] : (position.y() >= o.headerHeight ? int(m_backend->project().tasks.size()) : -1);
    const QString date = position.x() >= tableWidth() ? gantt.dateAt(position.x()).toString(Qt::ISODate) : QString();
    const int hover = listRow >= 0 && position.x() >= tableWidth() ? m_backend->project().tasks[o.rows[listRow]].uid : -1;
    if (hover != m_hoverUid) {
        m_hoverUid = hover;
        update();
    }
    if (!m_pointerInside || row != m_pointerRow || date != m_pointerDate) {
        m_pointerInside = true;
        m_pointerRow = row;
        m_pointerDate = date;
        emit pointerChanged();
    }

    Qt::CursorShape shape = Qt::ArrowCursor;
    if (std::abs(position.x() - tableWidth()) <= 4) {
        shape = Qt::SplitHCursor;
    } else if (listRow >= 0 && position.x() > tableWidth()) {
        const int taskRow = o.rows[listRow];
        const bool leaf = !m_backend->project().isSummary(taskRow);
        const QRectF bar = gantt.barRect(listRow);
        const QPointF knob = gantt.linkKnob(listRow);
        if (leaf && QLineF(position, knob).length() <= 7)
            shape = Qt::CrossCursor;
        else if (leaf && bar.adjusted(-3, -4, 3, 4).contains(position))
            shape = m_backend->project().tasks[taskRow].duration > 0 && position.x() >= bar.right() - 6
                        ? Qt::SizeHorCursor : Qt::OpenHandCursor;
    }
    setCursor(QCursor(shape));
}

void GanttView::hoverMoveEvent(QHoverEvent *event) { updatePointer(event->position()); }

void GanttView::hoverLeaveEvent(QHoverEvent *) {
    m_pointerInside = false;
    m_hoverUid = -1;
    emit pointerChanged();
    update();
}

void GanttView::mousePressEvent(QMouseEvent *event) {
    forceActiveFocus(Qt::MouseFocusReason);
    if (!m_backend)
        return;
    const QPointF pos = event->position();
    const GanttOptions o = options();
    const GanttPainter gantt = painter(o);
    m_pressPosition = pos;
    m_linkPosition = pos;
    m_pressScrollDays = m_scrollDays;
    m_pressScrollY = m_scrollY;
    m_pressTableWidth = tableWidth();
    m_dragging = false;
    m_dragUid = -1;
    m_mode = Mode::Pan;

    if (std::abs(pos.x() - tableWidth()) <= 4) {
        m_mode = Mode::Table;
        return;
    }
    if (pos.y() < o.headerHeight)
        return;
    const int listRow = gantt.listRowAt(pos.y());
    if (listRow < 0) {
        m_backend->setSelectedUid(-1);
        return;
    }
    const int row = o.rows[listRow];
    const Task &task = m_backend->project().tasks[row];
    m_backend->setSelectedUid(task.uid);
    if (pos.x() < tableWidth()) {
        m_mode = Mode::None;
        return;
    }
    if (m_backend->project().isSummary(row))
        return;
    m_dragUid = task.uid;
    m_pressStart = m_backend->schedule().rows[row].start;
    const QRectF bar = gantt.barRect(listRow);
    if (QLineF(pos, gantt.linkKnob(listRow)).length() <= 7)
        m_mode = Mode::Link;
    else if (bar.adjusted(-3, -4, 3, 4).contains(pos))
        m_mode = task.duration > 0 && pos.x() >= bar.right() - 6 ? Mode::Resize : Mode::Move;
    if (m_mode == Mode::Move)
        setCursor(QCursor(Qt::ClosedHandCursor));
}

void GanttView::mouseMoveEvent(QMouseEvent *event) {
    if (!m_backend)
        return;
    const QPointF pos = event->position();
    if (!m_dragging) {
        if ((pos - m_pressPosition).manhattanLength() < 4)
            return;
        m_dragging = true;
        if (m_mode == Mode::Move || m_mode == Mode::Resize)
            m_backend->beginGesture();
    }
    const GanttOptions o = options();
    switch (m_mode) {
    case Mode::Pan:
        if (!m_backend->lookahead())
            m_scrollDays = m_pressScrollDays - (pos.x() - m_pressPosition.x()) / m_dayWidth;
        m_scrollY = m_pressScrollY - (pos.y() - m_pressPosition.y());
        clamp();
        update();
        break;
    case Mode::Table:
        m_tableWidth = std::clamp(m_pressTableWidth + pos.x() - m_pressPosition.x(), 260.0, std::max(260.0, width() - 220));
        clamp();
        update();
        break;
    case Mode::Move: {
        const int days = int(std::lround((pos.x() - m_pressPosition.x()) / o.dayWidth));
        m_backend->dragStart(m_dragUid, m_pressStart.addDays(days));
        break;
    }
    case Mode::Resize:
        m_backend->dragFinish(m_dragUid, painter(o).dateAt(pos.x() - o.dayWidth / 2));
        break;
    case Mode::Link:
        m_linkPosition = pos;
        update();
        break;
    case Mode::None:
        break;
    }
}

void GanttView::mouseReleaseEvent(QMouseEvent *event) {
    if (!m_backend)
        return;
    if (m_dragging && (m_mode == Mode::Move || m_mode == Mode::Resize))
        m_backend->endGesture();
    if (m_dragging && m_mode == Mode::Link) {
        const GanttOptions o = options();
        const int target = painter(o).listRowAt(event->position().y());
        if (target >= 0) {
            const int uid = m_backend->project().tasks[o.rows[target]].uid;
            if (uid != m_dragUid && m_backend->addLink(m_dragUid, uid))
                m_backend->setSelectedUid(uid);
        }
    }
    m_mode = Mode::None;
    m_dragging = false;
    updatePointer(event->position());
    update();
}

void GanttView::mouseDoubleClickEvent(QMouseEvent *event) {
    if (!m_backend)
        return;
    const GanttOptions o = options();
    const int listRow = painter(o).listRowAt(event->position().y());
    if (listRow >= 0) {
        m_backend->setSelectedUid(m_backend->project().tasks[o.rows[listRow]].uid);
        emit editRequested();
    }
}

void GanttView::wheelEvent(QWheelEvent *event) {
    if (!m_backend)
        return;
    const QPoint pixels = event->pixelDelta();
    const QPoint angle = event->angleDelta();
    const double dy = !pixels.isNull() ? pixels.y() : angle.y() / 120.0 * 90;
    const double dx = !pixels.isNull() ? pixels.x() : angle.x() / 120.0 * 90;
    if (event->modifiers() & Qt::ControlModifier) {
        if (m_backend->lookahead())
            return;
        // Zoom around the day under the pointer.
        const double anchor = m_scrollDays + (event->position().x() - tableWidth()) / m_dayWidth;
        setDayWidth(m_dayWidth * std::pow(1.0018, angle.y()));
        m_scrollDays = anchor - (event->position().x() - tableWidth()) / m_dayWidth;
    } else if ((event->modifiers() & Qt::ShiftModifier) || std::abs(dx) > std::abs(dy)) {
        if (!m_backend->lookahead())
            m_scrollDays -= (std::abs(dx) > std::abs(dy) ? dx : dy) / m_dayWidth;
    } else {
        m_scrollY -= dy;
    }
    clamp();
    update();
    updatePointer(event->position());
    event->accept();
}
