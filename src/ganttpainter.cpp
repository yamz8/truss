#include "ganttpainter.h"

#include <QCoreApplication>
#include <QFontMetricsF>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <cmath>

namespace {
enum ColumnId { Id, Name, Duration, Start, Finish, Float, Variance };

QString tr(const char *text) { return QCoreApplication::translate("Gantt", text); }

QList<ColumnId> columnIds(bool lookahead, bool baseline) {
    if (lookahead)
        return {Id, Name, Start, Finish, Float};
    QList<ColumnId> ids{Id, Name, Duration, Start, Finish, Float};
    if (baseline)
        ids << Variance;
    return ids;
}

QString dateCell(const QDate &date) { return date.isValid() ? QLocale().toString(date, QLocale::ShortFormat) : QString(); }

QString signedNumber(int value) {
    return value > 0 ? "+" + QLocale().toString(value) : QLocale().toString(value);
}
}

GanttColors GanttColors::screen(const QColor &accent) {
    GanttColors c;
    c.background = QColor("#0e0e10");
    c.headerBackground = QColor("#16161a");
    c.grid = QColor("#24242a");
    c.weekend = QColor("#18181d");
    c.stripe = QColor("#111114");
    c.text = QColor("#e8e8ea");
    c.mutedText = QColor("#8b8b94");
    c.bar = QColor("#8b95a3");
    c.critical = QColor("#f05d5e");
    c.progress = QColor(0, 0, 0, 120);
    c.baseline = QColor("#55555e");
    c.summary = QColor("#d0d0d4");
    c.link = QColor("#62626b");
    c.criticalLink = QColor("#c0484a");
    c.statusLine = accent;
    c.selection = QColor(255, 255, 255, 16);
    c.accent = accent;
    return c;
}

GanttColors GanttColors::print() {
    GanttColors c;
    c.background = Qt::white;
    c.headerBackground = QColor("#f1f1f1");
    c.grid = QColor("#dcdcdc");
    c.weekend = QColor("#f5f5f5");
    c.stripe = QColor("#fbfbfb");
    c.text = QColor("#111111");
    c.mutedText = QColor("#666666");
    c.bar = QColor("#8f9aa8");
    c.critical = QColor("#d6403f");
    c.progress = QColor(0, 0, 0, 140);
    c.baseline = QColor("#b8b8b8");
    c.summary = QColor("#222222");
    c.link = QColor("#8a8a8a");
    c.criticalLink = QColor("#c43c3c");
    c.statusLine = QColor("#e0900a");
    c.selection = Qt::transparent;
    c.accent = QColor("#e0900a");
    return c;
}

GanttPainter::GanttPainter(const Project &project, const Schedule &schedule, const GanttOptions &options,
                           const QSizeF &size)
    : m_project(project), m_schedule(schedule), m_options(options), m_size(size) {
    m_listRowOf = QList<int>(project.tasks.size(), -1);
    for (int i = 0; i < options.rows.size(); ++i)
        if (options.rows[i] >= 0 && options.rows[i] < m_listRowOf.size())
            m_listRowOf[options.rows[i]] = i;
}

QList<GanttPainter::Column> GanttPainter::columns() const {
    const QFontMetricsF fm(m_options.font);
    const double pad = 14;
    const double date = std::ceil(fm.horizontalAdvance(dateCell(QDate(2026, 12, 28))) + pad);
    QList<Column> list;
    double fixed = 0;
    for (ColumnId id : columnIds(m_options.lookahead, m_project.hasBaseline())) {
        Column column{QString(), 0, Qt::AlignLeft};
        switch (id) {
        case Id: column = {"#", std::ceil(fm.horizontalAdvance("0000") + pad), Qt::AlignRight}; break;
        case Name: column = {tr("Task"), 0, Qt::AlignLeft}; break;
        case Duration: column = {tr("Duration"), 0, Qt::AlignRight}; break;
        case Start: column = {tr("Start"), date, Qt::AlignLeft}; break;
        case Finish: column = {tr("Finish"), date, Qt::AlignLeft}; break;
        case Float: column = {tr("Float"), 0, Qt::AlignRight}; break;
        case Variance: column = {tr("Variance"), 0, Qt::AlignRight}; break;
        }
        if (id == Duration || id == Float || id == Variance) {
            QFont header = m_options.font;
            header.setPixelSize(std::max(8, m_options.font.pixelSize() - 1));
            header.setWeight(QFont::DemiBold);
            column.width = std::ceil(std::max(QFontMetricsF(header).horizontalAdvance(column.title),
                                              fm.horizontalAdvance("+000d")) + pad);
        }
        fixed += column.width;
        list << column;
    }
    for (auto &column : list)
        if (column.width == 0)
            column.width = std::max(80.0, m_options.tableWidth - fixed);
    return list;
}

double GanttPainter::xOf(const QDate &date) const {
    return m_options.tableWidth + m_options.from.daysTo(date) * m_options.dayWidth - m_options.scrollX;
}

QDate GanttPainter::dateAt(double x) const {
    return m_options.from.addDays(qint64(std::floor((x - m_options.tableWidth + m_options.scrollX) / m_options.dayWidth)));
}

double GanttPainter::rowTop(int listRow) const {
    return m_options.headerHeight + listRow * m_options.rowHeight - m_options.scrollY;
}

int GanttPainter::listRowAt(double y) const {
    if (y < m_options.headerHeight)
        return -1;
    const int row = int(std::floor((y - m_options.headerHeight + m_options.scrollY) / m_options.rowHeight));
    return row >= 0 && row < m_options.rows.size() ? row : -1;
}

QRectF GanttPainter::barRect(int listRow) const {
    const int row = m_options.rows.value(listRow, -1);
    if (row < 0 || row >= m_schedule.rows.size())
        return {};
    const Scheduled &s = m_schedule.rows[row];
    const double top = rowTop(listRow), h = m_options.rowHeight;
    const bool baseline = m_project.hasBaseline();
    if (s.summary)
        return QRectF(QPointF(xOf(s.start), top + h * 0.32), QPointF(xOf(s.finish) + m_options.dayWidth, top + h * 0.52));
    if (s.ef == s.es) {
        const double size = h * 0.5;
        const double x = s.atFinish ? xOf(s.finish) + m_options.dayWidth : xOf(s.start);
        const double cy = top + h * (baseline ? 0.4 : 0.5);
        return QRectF(x - size / 2, cy - size / 2, size, size);
    }
    return QRectF(QPointF(xOf(s.start), top + h * (baseline ? 0.18 : 0.25)),
                  QPointF(xOf(s.finish) + m_options.dayWidth, top + h * (baseline ? 0.6 : 0.75)));
}

QPointF GanttPainter::linkKnob(int listRow) const {
    const QRectF bar = barRect(listRow);
    return QPointF(bar.right() + 9, bar.center().y());
}

double GanttPainter::barPoint(int listRow, bool finish) const {
    const QRectF bar = barRect(listRow);
    const int row = m_options.rows.value(listRow, -1);
    if (row >= 0 && m_schedule.rows[row].ef == m_schedule.rows[row].es && !m_schedule.rows[row].summary)
        return bar.center().x();
    return finish ? bar.right() : bar.left();
}

QString GanttPainter::cell(int column, int listRow) const {
    const int row = m_options.rows[listRow];
    const Task &task = m_project.tasks[row];
    const Scheduled &s = m_schedule.rows[row];
    switch (columnIds(m_options.lookahead, m_project.hasBaseline()).value(column)) {
    case Id: return QLocale().toString(row + 1);
    case Name: return task.name;
    case Duration: return tr("%1d").arg(QLocale().toString(std::max(0, s.ef - s.es)));
    case Start: return dateCell(s.start);
    case Finish: return dateCell(s.finish);
    case Float: return s.summary || s.done ? QString() : tr("%1d").arg(QLocale().toString(s.totalFloat));
    case Variance: {
        if (!task.baselineFinish.isValid())
            return {};
        const Calendar cal = m_project.calendar();
        return signedNumber(cal.index(s.finish.addDays(1)) - cal.index(task.baselineFinish.addDays(1)));
    }
    }
    return {};
}

void GanttPainter::paint(QPainter *painter) const {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setRenderHint(QPainter::TextAntialiasing);
    painter->setFont(m_options.font);
    painter->fillRect(QRectF(QPointF(0, 0), m_size), m_options.colors.background);

    const QRectF chartBody(chartLeft(), m_options.headerHeight, m_size.width() - chartLeft(),
                           m_size.height() - m_options.headerHeight);
    painter->save();
    painter->setClipRect(chartBody);
    paintGrid(painter);
    paintLinks(painter);
    paintBars(painter);
    painter->restore();

    painter->save();
    painter->setClipRect(QRectF(0, m_options.headerHeight, chartLeft(), m_size.height() - m_options.headerHeight));
    paintTable(painter);
    painter->restore();

    paintTimescale(painter);

    painter->setPen(QPen(m_options.colors.grid, 1));
    painter->drawLine(QPointF(chartLeft() - 0.5, 0), QPointF(chartLeft() - 0.5, m_size.height()));
    painter->drawLine(QPointF(0, m_options.headerHeight - 0.5), QPointF(m_size.width(), m_options.headerHeight - 0.5));
    painter->restore();
}

void GanttPainter::paintGrid(QPainter *painter) const {
    const auto &c = m_options.colors;
    const double dw = m_options.dayWidth;
    const QDate first = dateAt(chartLeft()), last = dateAt(m_size.width());
    const Calendar cal = m_project.calendar();

    const int firstRow = std::max(0, listRowAt(m_options.headerHeight));
    for (int r = firstRow; r < m_options.rows.size() && rowTop(r) < m_size.height(); ++r) {
        const QRectF line(chartLeft(), rowTop(r), m_size.width() - chartLeft(), m_options.rowHeight);
        if (r % 2)
            painter->fillRect(line, c.stripe);
    }

    if (dw >= 3)
        for (QDate d = first; d <= last; d = d.addDays(1))
            if (!cal.isWorkday(d))
                painter->fillRect(QRectF(xOf(d), m_options.headerHeight, dw, m_size.height()), c.weekend);

    painter->setPen(QPen(c.grid, 1));
    for (QDate d = first; d <= last; d = d.addDays(1)) {
        const bool line = m_options.lookahead || dw >= 40 ? true : dw >= 4 ? d.dayOfWeek() == 1 : d.day() == 1;
        if (line) {
            const double x = std::round(xOf(d)) + 0.5;
            painter->drawLine(QPointF(x, m_options.headerHeight), QPointF(x, m_size.height()));
        }
    }

    for (int r = firstRow; r < m_options.rows.size() && rowTop(r) < m_size.height(); ++r)
        if (m_project.tasks[m_options.rows[r]].uid == m_options.selectedUid)
            painter->fillRect(QRectF(chartLeft(), rowTop(r), m_size.width() - chartLeft(), m_options.rowHeight), c.selection);

    const QDate status = m_project.effectiveStatusDate();
    const double x = std::round(xOf(status) + dw / 2) + 0.5;
    QPen pen(c.statusLine, 1.5, Qt::DashLine);
    painter->setPen(pen);
    painter->drawLine(QPointF(x, m_options.headerHeight), QPointF(x, m_size.height()));
}

void GanttPainter::paintLinks(QPainter *painter) const {
    const auto &c = m_options.colors;
    const double h = m_options.rowHeight;
    for (int ls = 0; ls < m_options.rows.size(); ++ls) {
        const int row = m_options.rows[ls];
        const Task &task = m_project.tasks[row];
        for (const auto &link : task.links) {
            const int p = m_project.indexOf(link.predecessor);
            const int lp = p < 0 ? -1 : m_listRowOf.value(p, -1);
            if (lp < 0)
                continue;
            const double top = std::min(rowTop(lp), rowTop(ls)), bottom = std::max(rowTop(lp), rowTop(ls)) + h;
            if (bottom < m_options.headerHeight || top > m_size.height())
                continue;
            const bool fromFinish = link.type == LinkType::FS || link.type == LinkType::FF;
            const bool toFinish = link.type == LinkType::FF || link.type == LinkType::SF;
            const double xs = barPoint(lp, fromFinish), ys = barRect(lp).center().y();
            const double xt = barPoint(ls, toFinish), yt = barRect(ls).center().y();
            const double ex = fromFinish ? xs + 6 : xs - 6;
            const double nx = toFinish ? xt + 6 : xt - 6;

            QPainterPath path(QPointF(xs, ys));
            bool direct = true;
            double vx = ex;
            switch (link.type) {
            case LinkType::FS: direct = nx >= ex; vx = ex; break;
            case LinkType::SS: vx = std::min(ex, nx); break;
            case LinkType::FF: vx = std::max(ex, nx); break;
            case LinkType::SF: direct = nx <= ex; vx = ex; break;
            }
            if (direct) {
                path.lineTo(vx, ys);
                path.lineTo(vx, yt);
            } else {
                // Back around: drop to the gap between the rows, run across,
                // and come into the target from the side it points at.
                const double ymid = rowTop(ls) + (yt > ys ? 0 : h);
                path.lineTo(ex, ys);
                path.lineTo(ex, ymid);
                path.lineTo(nx, ymid);
                path.lineTo(nx, yt);
            }
            path.lineTo(xt, yt);

            const bool critical = m_schedule.rows[row].critical && m_schedule.rows[p].critical;
            const QColor color = critical ? c.criticalLink : c.link;
            painter->setPen(QPen(color, 1.2));
            painter->setBrush(Qt::NoBrush);
            painter->drawPath(path);
            const double dir = toFinish ? -1 : 1;
            QPolygonF head;
            head << QPointF(xt, yt) << QPointF(xt - dir * 5, yt - 3.5) << QPointF(xt - dir * 5, yt + 3.5);
            painter->setPen(Qt::NoPen);
            painter->setBrush(color);
            painter->drawPolygon(head);
        }
    }
}

void GanttPainter::paintBars(QPainter *painter) const {
    const auto &c = m_options.colors;
    const double h = m_options.rowHeight;
    const double corner = std::min(3, m_options.radius);
    QFont label = m_options.font;
    label.setPixelSize(std::max(8, m_options.font.pixelSize() - 1));
    const QFontMetricsF labelMetrics(label);

    const int firstRow = std::max(0, listRowAt(m_options.headerHeight));
    for (int r = firstRow; r < m_options.rows.size() && rowTop(r) < m_size.height(); ++r) {
        const int row = m_options.rows[r];
        const Task &task = m_project.tasks[row];
        const Scheduled &s = m_schedule.rows[row];
        const QRectF bar = barRect(r);
        const bool selected = task.uid == m_options.selectedUid;
        const bool hovered = task.uid == m_options.hoverUid;

        if (task.baselineStart.isValid() && task.baselineFinish.isValid() && !s.summary) {
            const double top = rowTop(r) + h * 0.68;
            if (s.ef == s.es) {
                const double x = xOf(task.baselineFinish) + (s.atFinish ? m_options.dayWidth : 0);
                const double size = h * 0.22;
                QPolygonF diamond;
                diamond << QPointF(x, top) << QPointF(x + size / 2, top + size / 2) << QPointF(x, top + size)
                        << QPointF(x - size / 2, top + size / 2);
                painter->setPen(Qt::NoPen);
                painter->setBrush(c.baseline);
                painter->drawPolygon(diamond);
            } else {
                const QRectF base(QPointF(xOf(task.baselineStart), top),
                                  QPointF(xOf(task.baselineFinish) + m_options.dayWidth, top + h * 0.14));
                painter->setPen(Qt::NoPen);
                painter->setBrush(c.baseline);
                painter->drawRoundedRect(base, std::min(corner, 1.5), std::min(corner, 1.5));
            }
        }

        if (s.summary) {
            QPainterPath path;
            const double cap = std::min(bar.height() * 1.4, bar.width() / 2);
            path.moveTo(bar.left(), bar.top());
            path.lineTo(bar.right(), bar.top());
            path.lineTo(bar.right(), bar.bottom() + bar.height() * 0.8);
            path.lineTo(bar.right() - cap, bar.bottom());
            path.lineTo(bar.left() + cap, bar.bottom());
            path.lineTo(bar.left(), bar.bottom() + bar.height() * 0.8);
            path.closeSubpath();
            painter->setPen(Qt::NoPen);
            painter->setBrush(c.summary);
            painter->drawPath(path);
        } else if (s.ef == s.es) {
            QPolygonF diamond;
            diamond << QPointF(bar.center().x(), bar.top()) << QPointF(bar.right(), bar.center().y())
                    << QPointF(bar.center().x(), bar.bottom()) << QPointF(bar.left(), bar.center().y());
            painter->setPen(selected ? QPen(c.accent, 2) : hovered ? QPen(c.text, 1) : Qt::NoPen);
            painter->setBrush(s.critical ? c.critical : c.summary);
            painter->drawPolygon(diamond);
        } else {
            painter->setPen(Qt::NoPen);
            painter->setBrush(s.critical ? c.critical : c.bar);
            painter->drawRoundedRect(bar, corner, corner);
            if (s.percent > 0) {
                const QRectF done(bar.left(), bar.top() + bar.height() * 0.32, bar.width() * s.percent / 100.0,
                                  bar.height() * 0.36);
                painter->setBrush(c.progress);
                painter->drawRect(done);
            }
            if (selected || hovered) {
                painter->setPen(selected ? QPen(c.accent, 2) : QPen(c.text, 1));
                painter->setBrush(Qt::NoBrush);
                painter->drawRoundedRect(bar.adjusted(-1, -1, 1, 1), corner + 1, corner + 1);
            }
        }

        if (!task.name.isEmpty()) {
            painter->setFont(label);
            painter->setPen(c.mutedText);
            const double x = bar.right() + (selected || hovered ? 20 : 6);
            const QRectF text(x, rowTop(r), labelMetrics.horizontalAdvance(task.name) + 4, h);
            painter->drawText(text, Qt::AlignLeft | Qt::AlignVCenter, task.name);
            painter->setFont(m_options.font);
        }

        if ((selected || hovered) && !s.summary) {
            const QPointF knob = linkKnob(r);
            painter->setPen(QPen(c.accent, 1.5));
            painter->setBrush(c.background);
            painter->drawEllipse(knob, 4, 4);
        }
    }
}

void GanttPainter::paintTable(QPainter *painter) const {
    const auto &c = m_options.colors;
    const auto cols = columns();
    const auto ids = columnIds(m_options.lookahead, m_project.hasBaseline());
    QFont bold = m_options.font;
    bold.setWeight(QFont::DemiBold);
    const QFontMetricsF fm(m_options.font);

    const int firstRow = std::max(0, listRowAt(m_options.headerHeight));
    for (int r = firstRow; r < m_options.rows.size() && rowTop(r) < m_size.height(); ++r) {
        const int row = m_options.rows[r];
        const Task &task = m_project.tasks[row];
        const Scheduled &s = m_schedule.rows[row];
        const QRectF line(0, rowTop(r), chartLeft(), m_options.rowHeight);
        if (r % 2)
            painter->fillRect(line, c.stripe);
        if (task.uid == m_options.selectedUid) {
            painter->fillRect(line, c.selection);
            painter->fillRect(QRectF(0, line.top(), 3, line.height()), c.accent);
        }

        double x = 0;
        for (int col = 0; col < cols.size(); ++col) {
            const auto &column = cols[col];
            QRectF box(x + 7, line.top(), column.width - 14, line.height());
            QColor color = c.text;
            painter->setFont(s.summary ? bold : m_options.font);
            if (ids[col] == Id)
                color = c.mutedText;
            if (ids[col] == Name)
                box.setLeft(box.left() + task.level * 14);
            if (ids[col] == Float && s.critical)
                color = c.critical;
            const QString text = cell(col, r);
            if (ids[col] == Variance && text.startsWith('+'))
                color = c.critical;
            if (ids[col] == Name && text.isEmpty()) {
                painter->setPen(c.mutedText);
                painter->drawText(box, Qt::AlignLeft | Qt::AlignVCenter, tr("Untitled"));
            } else {
                painter->setPen(color);
                const QFontMetricsF metrics(painter->font());
                painter->drawText(box, column.alignment | Qt::AlignVCenter,
                                  metrics.elidedText(text, Qt::ElideRight, box.width()));
            }
            x += column.width;
        }
        painter->setPen(QPen(c.grid, 1));
        painter->drawLine(QPointF(0, line.bottom() - 0.5), QPointF(chartLeft(), line.bottom() - 0.5));
    }
}

void GanttPainter::paintTimescale(QPainter *painter) const {
    const auto &c = m_options.colors;
    const double half = m_options.headerHeight / 2;
    const double dw = m_options.dayWidth;
    painter->fillRect(QRectF(0, 0, m_size.width(), m_options.headerHeight), c.headerBackground);

    QFont small = m_options.font;
    small.setPixelSize(std::max(8, m_options.font.pixelSize() - 1));
    QFont strong = small;
    strong.setWeight(QFont::DemiBold);
    const QFontMetricsF fm(small);

    // The table's column titles.
    painter->save();
    painter->setClipRect(QRectF(0, 0, chartLeft(), m_options.headerHeight));
    painter->setFont(strong);
    painter->setPen(c.mutedText);
    double x = 0;
    for (const auto &column : columns()) {
        painter->drawText(QRectF(x + 7, 0, column.width - 14, m_options.headerHeight), column.alignment | Qt::AlignBottom,
                          QFontMetricsF(strong).elidedText(column.title, Qt::ElideRight, column.width - 14));
        x += column.width;
    }
    painter->restore();

    painter->save();
    painter->setClipRect(QRectF(chartLeft(), 0, m_size.width() - chartLeft(), m_options.headerHeight));
    const QDate first = dateAt(chartLeft()), last = dateAt(m_size.width());
    const QLocale locale;
    const QDate status = m_project.effectiveStatusDate();

    auto band = [&](double top, const QDate &from, const QDate &to, const QString &text, bool bold) {
        const double left = xOf(from), right = xOf(to.addDays(1));
        painter->setPen(QPen(c.grid, 1));
        painter->drawLine(QPointF(std::round(left) + 0.5, top), QPointF(std::round(left) + 0.5, top + half));
        painter->setFont(bold ? strong : small);
        painter->setPen(bold ? c.text : c.mutedText);
        // Short labels (day numbers) sit centered in their cell, or not at all.
        const double needed = QFontMetricsF(painter->font()).horizontalAdvance(text);
        if (needed + 4 >= right - left - 10 && right - left < 60) {
            if (needed + 2 <= right - left)
                painter->drawText(QRectF(left, top, right - left, half), Qt::AlignCenter, text);
            return;
        }
        // Keep a long band's label in view while its start scrolls off.
        const double l = std::max(left, chartLeft()) + 5;
        const double r = right - 4;
        if (r - l > 12)
            painter->drawText(QRectF(l, top, r - l, half), Qt::AlignLeft | Qt::AlignVCenter,
                              QFontMetricsF(painter->font()).elidedText(text, Qt::ElideRight, r - l));
    };

    // Top band: weeks in the look-ahead, months or years otherwise.
    if (m_options.lookahead) {
        for (QDate d = weekStart(first); d <= last; d = d.addDays(7))
            band(0, d, d.addDays(6), tr("Week of %1").arg(locale.toString(d, QLocale::ShortFormat)), true);
    } else if (dw * 30 >= 48) {
        for (QDate d(first.year(), first.month(), 1); d <= last; d = d.addMonths(1)) {
            const bool wide = dw * d.daysInMonth() >= fm.horizontalAdvance("September 2026") + 16;
            const QString name = locale.standaloneMonthName(d.month(), wide ? QLocale::LongFormat : QLocale::ShortFormat);
            band(0, d, d.addDays(d.daysInMonth() - 1), name + " " + QString::number(d.year()), true);
        }
    } else {
        for (QDate d(first.year(), 1, 1); d <= last; d = d.addYears(1))
            band(0, d, d.addDays(d.daysInYear() - 1), QString::number(d.year()), true);
    }

    // Bottom band: days when they fit, then week starts, then months.
    if (dw >= 16) {
        for (QDate d = first; d <= last; d = d.addDays(1)) {
            QString text = locale.toString(d.day());
            if (dw >= 34)
                text = locale.standaloneDayName(d.dayOfWeek(), QLocale::NarrowFormat) + " " + text;
            band(half, d, d, text, d == status);
        }
    } else if (dw * 7 >= fm.horizontalAdvance("00") + 12) {
        for (QDate d = weekStart(first); d <= last; d = d.addDays(7))
            band(half, d, d.addDays(6), locale.toString(d.day()), false);
    } else {
        for (QDate d(first.year(), first.month(), 1); d <= last; d = d.addMonths(1))
            band(half, d, d.addDays(d.daysInMonth() - 1), locale.standaloneMonthName(d.month(), QLocale::NarrowFormat), false);
    }
    painter->setPen(QPen(c.grid, 1));
    painter->drawLine(QPointF(chartLeft(), half - 0.5), QPointF(m_size.width(), half - 0.5));
    painter->restore();
}
