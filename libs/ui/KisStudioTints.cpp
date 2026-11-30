/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "KisStudioTints.h"

#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QWidgetAction>

#include <KisModernStyle.h>
#include <kis_config.h>
#include <klocalizedstring.h>

#include "KisSettingsRegistry.h"

namespace
{
const QString key = QStringLiteral("StudioItemTints");

QJsonObject saved()
{
    return QJsonDocument::fromJson(KisConfig(true).readEntry<QString>(key, QString()).toUtf8()).object();
}

/// Read once and again only after a change: lists paint every row with it
QHash<QString, QColor> &cache()
{
    static QHash<QString, QColor> colors;
    static bool read = false;
    if (!read) {
        read = true;
        const QJsonObject object = saved();
        for (auto it = object.begin(); it != object.end(); ++it) {
            const QColor color(it.value().toString());
            if (color.isValid()) colors.insert(it.key(), color);
        }
        QObject::connect(KisSettingsRegistry::instance(), &KisSettingsRegistry::valueChanged, [](const QString &id) {
            if (id != key) return;
            read = false;
            colors.clear();
        });
    }
    return colors;
}

/// The offered colors and "none" (and a full picker), one click each
class TintRow : public QWidget
{
public:
    TintRow(const QString &item, std::function<void()> more, QMenu *menu)
        : QWidget(menu)
        , m_item(item)
        , m_more(std::move(more))
        , m_menu(menu)
    {
        setMouseTracking(true);
        const int count = KisStudioTints::offered().size() + 1 + (m_more ? 1 : 0);
        setFixedSize(count * cell + 2 * KisModernStyle::space2, cell + KisModernStyle::space1 * 2);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QColor ink = palette().color(QPalette::Text);
        const QColor now = KisStudioTints::of(m_item);
        const QVector<QColor> colors = KisStudioTints::offered();
        for (int i = 0; i < slotCount(); i++) {
            const QRectF r = slotRect(i).adjusted(4, 4, -4, -4);
            const QPainterPath shape = KisModernStyle::squircle(r, KisModernStyle::cornerRadius);
            if (i < colors.size()) {
                painter.fillPath(shape, colors[i]);
                if (now.isValid() && now.name() == colors[i].name()) {
                    painter.setPen(QPen(ink, 2));
                    painter.drawPath(KisModernStyle::squircle(r.adjusted(-2.5, -2.5, 2.5, 2.5), KisModernStyle::cornerRadius + 2.5));
                }
            } else if (i == colors.size()) {
                // none: an empty tile, struck through
                QColor line = ink;
                line.setAlphaF(0.5);
                painter.setPen(QPen(line, 1.5));
                painter.drawPath(shape);
                painter.drawLine(r.bottomLeft() + QPointF(3, -3), r.topRight() + QPointF(-3, 3));
            } else {
                // any other color
                QColor line = ink;
                line.setAlphaF(0.7);
                painter.setPen(QPen(line, 1.6, Qt::SolidLine, Qt::RoundCap));
                const QPointF c = r.center();
                painter.drawLine(c - QPointF(5, 0), c + QPointF(5, 0));
                painter.drawLine(c - QPointF(0, 5), c + QPointF(0, 5));
            }
            if (i == m_hover) {
                QColor over = ink;
                over.setAlphaF(0.25);
                painter.setPen(QPen(over, 1));
                painter.setBrush(Qt::NoBrush);
                painter.drawPath(KisModernStyle::squircle(r.adjusted(-1.5, -1.5, 1.5, 1.5), KisModernStyle::cornerRadius + 1.5));
            }
        }
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const int at = slotAt(event->pos());
        if (at != m_hover) {
            m_hover = at;
            update();
        }
    }

    void leaveEvent(QEvent *) override
    {
        m_hover = -1;
        update();
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        const int at = slotAt(event->pos());
        if (at < 0) return;
        const QVector<QColor> colors = KisStudioTints::offered();
        const QString item = m_item;
        std::function<void()> more = m_more;
        if (m_menu) m_menu->close();
        if (at < colors.size()) KisStudioTints::set(item, colors[at]);
        else if (at == colors.size()) KisStudioTints::set(item, QColor());
        else if (more) more();
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        event->accept();
    }

private:
    static constexpr int cell = 30;

    int slotCount() const
    {
        return KisStudioTints::offered().size() + 1 + (m_more ? 1 : 0);
    }
    QRectF slotRect(int i) const
    {
        return QRectF(KisModernStyle::space2 + i * cell, KisModernStyle::space1, cell, cell);
    }
    int slotAt(const QPoint &pos) const
    {
        for (int i = 0; i < slotCount(); i++) {
            if (slotRect(i).contains(pos)) return i;
        }
        return -1;
    }

    QString m_item;
    std::function<void()> m_more;
    QPointer<QMenu> m_menu;
    int m_hover {-1};
};
}

QString KisStudioTints::settingId()
{
    return key;
}

QColor KisStudioTints::of(const QString &item)
{
    return cache().value(item);
}

void KisStudioTints::set(const QString &item, const QColor &color)
{
    QJsonObject object = saved();
    if (color.isValid()) object.insert(item, color.name());
    else object.remove(item);
    KisSettingsRegistry::instance()->setValue(key, QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact)));
}

QVector<QColor> KisStudioTints::offered()
{
    // clear, mid-light colors at even steps of hue, so each reads apart from the next and under black or white ink
    return {QColor("#e5534b"), QColor("#ee9a3a"), QColor("#e8c547"), QColor("#5fbf6a"),
            QColor("#3fb4b0"), QColor("#4f8fe8"), QColor("#9a6ee6"), QColor("#e06aa9")};
}

void KisStudioTints::addRow(QMenu *menu, const QString &item, int position, std::function<void()> more)
{
    auto *action = new QWidgetAction(menu);
    action->setDefaultWidget(new TintRow(item, std::move(more), menu));
    QAction *first = menu->actions().value(position);
    menu->insertAction(first, action);
    if (first) menu->insertSeparator(first);
}

void KisStudioTints::paintStripe(QPainter *painter, const QRectF &tile, qreal radius, const QColor &color)
{
    if (!color.isValid()) return;
    painter->save();
    painter->setClipPath(KisModernStyle::squircle(tile, radius));
    const qreal thickness = qBound<qreal>(3, tile.height() * 0.08, 5);
    painter->fillRect(QRectF(tile.left(), tile.bottom() - thickness, tile.width(), thickness), color);
    painter->restore();
}
