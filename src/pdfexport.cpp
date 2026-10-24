#include "pdfexport.h"

#include <QCoreApplication>
#include <QFontMetricsF>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QSaveFile>
#include <cmath>
#include <functional>

#include "ganttpainter.h"

namespace {
QString tr(const char *text) { return QCoreApplication::translate("Pdf", text); }

void legend(QPainter *painter, const GanttColors &c, double x, double y, const QFont &font) {
    painter->setFont(font);
    const QFontMetricsF fm(font);
    auto item = [&](const QString &text, const std::function<void(const QRectF &)> &swatch) {
        swatch(QRectF(x, y - 5, 22, 10));
        painter->setPen(c.mutedText);
        painter->drawText(QPointF(x + 28, y + fm.ascent() / 2 - 1), text);
        x += 28 + fm.horizontalAdvance(text) + 22;
    };
    painter->setPen(Qt::NoPen);
    item(tr("Task"), [&](const QRectF &r) { painter->setPen(Qt::NoPen); painter->setBrush(c.bar); painter->drawRect(r); });
    item(tr("Critical"), [&](const QRectF &r) { painter->setPen(Qt::NoPen); painter->setBrush(c.critical); painter->drawRect(r); });
    item(tr("Progress"), [&](const QRectF &r) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(c.bar);
        painter->drawRect(r);
        painter->setBrush(c.progress);
        painter->drawRect(QRectF(r.left(), r.top() + 3.2, r.width() * 0.6, 3.6));
    });
    item(tr("Baseline"), [&](const QRectF &r) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(c.baseline);
        painter->drawRect(QRectF(r.left(), r.center().y() - 1.5, r.width(), 3));
    });
    item(tr("Milestone"), [&](const QRectF &r) {
        const QPointF m = r.center();
        QPolygonF diamond;
        diamond << QPointF(m.x(), m.y() - 5) << QPointF(m.x() + 5, m.y()) << QPointF(m.x(), m.y() + 5) << QPointF(m.x() - 5, m.y());
        painter->setPen(Qt::NoPen);
        painter->setBrush(c.summary);
        painter->drawPolygon(diamond);
    });
    item(tr("Status date"), [&](const QRectF &r) {
        painter->setPen(QPen(c.statusLine, 1.5, Qt::DashLine));
        painter->drawLine(QPointF(r.center().x(), r.top() - 2), QPointF(r.center().x(), r.bottom() + 2));
    });
}
}

bool PdfExport::write(const Project &project, const Schedule &schedule, const QString &path, bool lookahead,
                      const QDate &lookaheadStart, QString *error) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = file.errorString();
        return false;
    }
    const QLocale locale;
    const bool imperial = locale.measurementSystem() == QLocale::ImperialUSSystem;
    QPdfWriter writer(&file);
    writer.setResolution(96);
    writer.setPageLayout(QPageLayout(QPageSize(imperial ? QPageSize::Tabloid : QPageSize::A3), QPageLayout::Landscape,
                                     QMarginsF(0, 0, 0, 0)));
    const QString name = project.name.isEmpty() ? tr("Schedule") : project.name;
    writer.setTitle(name);
    writer.setCreator("truss");

    QPainter painter;
    if (!painter.begin(&writer)) {
        if (error)
            *error = tr("Could not start the PDF");
        file.cancelWriting();
        return false;
    }

    const GanttColors colors = GanttColors::print();
    const double width = writer.width(), height = writer.height();
    const double margin = 40, titleHeight = 62, footerHeight = 26;
    const QRectF body(margin, margin + titleHeight, width - 2 * margin, height - 2 * margin - titleHeight - footerHeight);

    GanttOptions options;
    options.font.setPixelSize(11);
    options.rowHeight = 20;
    options.headerHeight = 34;
    options.colors = colors;
    options.lookahead = lookahead;
    options.tableWidth = std::min(body.width() * 0.4, 560.0);
    if (lookahead) {
        options.rows = project.lookaheadRows(schedule, lookaheadStart);
        options.from = lookaheadStart;
        options.days = 21;
    } else {
        for (int i = 0; i < project.tasks.size(); ++i)
            options.rows << i;
        options.from = schedule.start.addDays(-2);
        options.days = int(options.from.daysTo(std::max(schedule.finish, schedule.start).addDays(3))) + 1;
    }
    options.dayWidth = (body.width() - options.tableWidth) / options.days;

    const int perPage = std::max(1, int((body.height() - options.headerHeight) / options.rowHeight));
    const int pages = std::max(1, int(std::ceil(double(options.rows.size()) / perPage)));
    const QString subtitle =
        lookahead ? tr("3-week look-ahead · %1 – %2")
                        .arg(locale.toString(lookaheadStart, QLocale::LongFormat),
                             locale.toString(lookaheadStart.addDays(20), QLocale::LongFormat))
                  : tr("Schedule · %1 – %2")
                        .arg(locale.toString(schedule.start, QLocale::LongFormat),
                             locale.toString(schedule.finish, QLocale::LongFormat));

    QFont title = options.font;
    title.setPixelSize(20);
    title.setWeight(QFont::DemiBold);
    QFont small = options.font;
    small.setPixelSize(10);

    for (int page = 0; page < pages; ++page) {
        if (page > 0)
            writer.newPage();
        painter.setPen(colors.text);
        painter.setFont(title);
        painter.drawText(QRectF(margin, margin, body.width() * 0.6, 28), Qt::AlignLeft | Qt::AlignVCenter, name);
        painter.setFont(options.font);
        painter.setPen(colors.mutedText);
        painter.drawText(QRectF(margin, margin + 30, body.width() * 0.6, 20), Qt::AlignLeft | Qt::AlignVCenter, subtitle);
        const QString status = tr("Status date %1").arg(locale.toString(project.effectiveStatusDate(), QLocale::ShortFormat));
        const QString printed = tr("Printed %1").arg(locale.toString(QDate::currentDate(), QLocale::ShortFormat));
        painter.drawText(QRectF(margin + body.width() * 0.6, margin, body.width() * 0.4, 28), Qt::AlignRight | Qt::AlignVCenter, status);
        painter.drawText(QRectF(margin + body.width() * 0.6, margin + 30, body.width() * 0.4, 20), Qt::AlignRight | Qt::AlignVCenter,
                         tr("%1 critical · finishes %2")
                             .arg(locale.toString(schedule.criticalCount),
                                  locale.toString(schedule.finish, QLocale::ShortFormat)));

        const int rowsHere = std::min(perPage, int(options.rows.size()) - page * perPage);
        GanttOptions paged = options;
        paged.scrollY = page * perPage * options.rowHeight;
        const QSizeF size(body.width(), options.headerHeight + std::max(1, rowsHere) * options.rowHeight);
        painter.save();
        painter.translate(body.topLeft());
        painter.setClipRect(QRectF(QPointF(0, 0), size));
        GanttPainter(project, schedule, paged, size).paint(&painter);
        painter.setClipping(false);
        painter.setPen(QPen(colors.grid, 1));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(QRectF(QPointF(0.5, 0.5), size - QSizeF(1, 1)));
        if (options.rows.isEmpty()) {
            painter.setPen(colors.mutedText);
            painter.drawText(QRectF(0, options.headerHeight, size.width(), options.rowHeight), Qt::AlignCenter,
                             lookahead ? tr("Nothing scheduled in these three weeks") : tr("No tasks"));
        }
        painter.restore();

        const double footer = height - margin - footerHeight / 2;
        legend(&painter, colors, margin, footer, small);
        painter.setFont(small);
        painter.setPen(colors.mutedText);
        painter.drawText(QRectF(margin, footer - 10, body.width(), 20), Qt::AlignRight | Qt::AlignVCenter,
                         tr("Page %1 of %2").arg(page + 1).arg(pages));
    }

    painter.end();
    if (!file.commit()) {
        if (error)
            *error = file.errorString();
        return false;
    }
    return true;
}
