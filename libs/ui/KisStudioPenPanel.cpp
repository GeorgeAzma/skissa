/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioPenPanel.h"

#include <QApplication>
#include <QDrag>
#include <QDragEnterEvent>
#include <QElapsedTimer>
#include <QHBoxLayout>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QTabletEvent>
#include <QToolTip>

#include <KSharedConfig>
#include <KConfigGroup>
#include <KoCanvasResourcesIds.h>
#include <KoColorSpaceRegistry.h>
#include <klocalizedstring.h>

#include "KisColorDrop.h"
#include "KisMainWindow.h"
#include "KisModernStyle.h"
#include "KisSettingsRegistry.h"
#include "KisStudioBrushPicker.h"
#include "KisStudioFind.h"
#include "KisStudioGradientDrag.h"
#include "KisStudioItemCard.h"
#include "KisViewManager.h"
#include "canvas/kis_canvas2.h"
#include "kis_canvas_resource_provider.h"
#include "kis_icon_utils.h"
#include "widgets/KisStudioPopup.h"

namespace
{
const QString itemsKey = QStringLiteral("StudioPenPanelItems");
constexpr int tile = 40;
constexpr int columns = 5;

QStringList savedItems()
{
    const KConfigGroup group = KSharedConfig::openConfig()->group(QString());
    if (group.hasKey(itemsKey)) return group.readEntry(itemsKey, QStringList());
    // a first panel: the brushes kept first, the eraser and undo and redo, which a pen can't reach otherwise
    QStringList items;
    Q_FOREACH (const QString &brush, KisStudioBrushPicker::yourBrushes().mid(0, 7)) items << QStringLiteral("brush:") + brush;
    items << QStringLiteral("slot:erase") << QStringLiteral("action:edit_undo") << QStringLiteral("action:edit_redo");
    return items;
}

KoAbstractGradientSP gradientOf(const QString &key)
{
    QMimeData data;
    data.setData(QStringLiteral("application/x-skissa-gradient"), key.mid(9).toUtf8());
    return KisStudioGradientDrag::gradientOf(&data);
}

/// The tiles, drawn and handled in one widget
class Tiles : public QWidget
{
public:
    Tiles(KisMainWindow *mainWindow, KisStudioPopup *popup)
        : QWidget(popup)
        , m_mainWindow(mainWindow)
        , m_popup(popup)
    {
        setMouseTracking(true);
        setAcceptDrops(true);
        setAttribute(Qt::WA_Hover);
        reload();
        connect(KisSettingsRegistry::instance(), &KisSettingsRegistry::valueChanged, this, [this](const QString &id) {
            if (id == itemsKey) reload();
        });
    }

    /// When the panel opened, so the copy Windows makes of the opening pen press isn't taken as a press here
    QElapsedTimer opened;

    void reload()
    {
        m_items = savedItems();
        m_pictures.clear();
        const int count = m_items.size() + 1;
        const int rows = (count + columns - 1) / columns;
        const int across = qMin(count, columns);
        setFixedSize(across * tile + (across - 1) * KisModernStyle::space1, rows * tile + (rows - 1) * KisModernStyle::space1);
        if (m_popup && m_popup->isVisible()) m_popup->adjustSize();
        update();
    }

protected:
    QRect rectOf(int index) const
    {
        return QRect((index % columns) * (tile + KisModernStyle::space1), (index / columns) * (tile + KisModernStyle::space1), tile, tile);
    }

    /// The tile at \p pos, the + after the items (m_items.size()), or -1
    int tileAt(const QPoint &pos) const
    {
        for (int i = 0; i <= m_items.size(); i++) {
            if (rectOf(i).contains(pos)) return i;
        }
        return -1;
    }

    QImage pictureOf(const QString &key)
    {
        if (m_pictures.contains(key)) return m_pictures.value(key);
        QImage picture;
        if (key.startsWith(QLatin1String("brush:"))) {
            picture = KisStudioBrushPicker::strokePicture(key.mid(6));
        } else if (key.startsWith(QLatin1String("gradient:"))) {
            if (KoAbstractGradientSP gradient = gradientOf(key)) picture = gradient->generatePreview(tile * 2, tile * 2);
        }
        m_pictures.insert(key, picture);
        return picture;
    }

    QString titleOf(const QString &key) const
    {
        if (key.startsWith(QLatin1String("brush:"))) return KisStudioBrushPicker::title(key.mid(6));
        if (key.startsWith(QLatin1String("color:"))) return key.mid(6);
        if (key.startsWith(QLatin1String("gradient:"))) {
            KoAbstractGradientSP gradient = gradientOf(key);
            return gradient ? gradient->name() : QString();
        }
        KisStudioFind::Item item;
        KisStudioFind *find = m_mainWindow->studioFind();
        return find && find->item(key, &item) ? item.title : QString();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        const QColor ink = palette().color(QPalette::Text);
        auto withAlpha = [](QColor color, qreal alpha) {
            color.setAlphaF(alpha);
            return color;
        };
        for (int i = 0; i <= m_items.size(); i++) {
            if (i == m_dragged && m_dragging) continue;
            const QRectF r = QRectF(rectOf(i)).adjusted(0.5, 0.5, -0.5, -0.5);
            const QPainterPath shape = KisModernStyle::squircle(r, KisModernStyle::tileRadius);
            painter.setPen(Qt::NoPen);
            painter.setBrush(withAlpha(ink, i == m_hover ? 0.14 : 0.06));
            painter.drawPath(shape);
            if (i == m_items.size()) {
                // add: a plus
                painter.setPen(QPen(withAlpha(ink, 0.6), 1.5, Qt::SolidLine, Qt::RoundCap));
                painter.drawLine(r.center() - QPointF(6, 0), r.center() + QPointF(6, 0));
                painter.drawLine(r.center() - QPointF(0, 6), r.center() + QPointF(0, 6));
                continue;
            }
            const QString &key = m_items[i];
            if (key.startsWith(QLatin1String("color:"))) {
                // a drop of paint
                painter.setPen(QPen(withAlpha(ink, 0.25), 1));
                painter.setBrush(QColor(key.mid(6)));
                painter.drawEllipse(r.center(), tile * 0.3, tile * 0.3);
                continue;
            }
            const QImage picture = pictureOf(key);
            if (!picture.isNull()) {
                painter.save();
                painter.setClipPath(shape);
                const qreal scale = qMax(r.width() / picture.width(), r.height() / picture.height());
                const QSizeF drawn = QSizeF(picture.size()) * scale;
                painter.drawImage(QRectF(r.center() - QPointF(drawn.width(), drawn.height()) / 2, drawn), picture);
                painter.restore();
                continue;
            }
            KisStudioFind::Item item;
            KisStudioFind *find = m_mainWindow->studioFind();
            if (find && find->item(key, &item)) {
                item.icon.paint(&painter, QRect(rectOf(i).center() - QPoint(11, 11), QSize(22, 22)));
            }
        }
        if (m_dragging && m_dragged >= 0 && m_dragged < m_items.size()) {
            // the tile lifted, under the pointer
            painter.setOpacity(0.85);
            const QRectF r(m_dragAt - QPointF(tile / 2.0, tile / 2.0), QSizeF(tile, tile));
            painter.setPen(Qt::NoPen);
            painter.setBrush(withAlpha(ink, 0.2));
            painter.drawPath(KisModernStyle::squircle(r, KisModernStyle::tileRadius));
        }
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip) {
            auto *help = static_cast<QHelpEvent *>(event);
            const int at = tileAt(help->pos());
            const QString text = at == m_items.size() ? i18nc("@info:tooltip the pen panel's last tile", "Add")
                                 : at >= 0          ? titleOf(m_items[at])
                                                    : QString();
            if (text.isEmpty()) QToolTip::hideText();
            else QToolTip::showText(help->globalPos(), text, this, rectOf(at));
            return true;
        }
        if (event->type() == QEvent::HoverLeave) {
            m_hover = -1;
            update();
        }
        return QWidget::event(event);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        // the copy of the pen press that opened the panel lands here
        if (event->button() == Qt::RightButton && opened.isValid() && opened.elapsed() < QApplication::doubleClickInterval()) {
            event->accept();
            return;
        }
        const int at = tileAt(event->pos());
        if (event->button() == Qt::RightButton) {
            if (at >= 0 && at < m_items.size()) menuFor(at, event->globalPos());
            event->accept();
            return;
        }
        if (event->button() != Qt::LeftButton) return;
        m_dragged = at;
        m_pressAt = event->pos();
        m_dragging = false;
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const int hover = tileAt(event->pos());
        if (hover != m_hover) {
            m_hover = hover;
            update();
        }
        if (m_dragged < 0 || m_dragged >= m_items.size() || !(event->buttons() & Qt::LeftButton)) return;
        if (!m_dragging && (event->pos() - m_pressAt).manhattanLength() < KisModernStyle::dragDistance(event)) return;
        m_dragging = true;
        m_dragAt = event->pos();
        update();
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton || m_dragged < 0) return;
        const int from = m_dragged;
        m_dragged = -1;
        if (!m_dragging) {
            if (from == m_items.size()) add();
            else if (from == tileAt(event->pos())) use(m_items[from]);
            return;
        }
        m_dragging = false;
        QStringList items = m_items;
        // dragged off the panel it goes; onto another tile it takes that place
        if (!rect().adjusted(-tile / 2, -tile / 2, tile / 2, tile / 2).contains(event->pos())) {
            items.removeAt(from);
        } else {
            const int to = tileAt(event->pos());
            if (to >= 0 && to != from) items.move(from, qMin(to, items.size() - 1));
        }
        save(items);
        update();
    }

    void dragEnterEvent(QDragEnterEvent *event) override
    {
        const QMimeData *data = event->mimeData();
        if (KisColorDrop::carriesColor(data) || KisStudioGradientDrag::carries(data)
            || data->hasFormat(KisStudioShortcuts::itemMimeType())) {
            event->acceptProposedAction();
        }
    }

    void dropEvent(QDropEvent *event) override
    {
        const QMimeData *data = event->mimeData();
        QString key;
        KoColor color;
        if (data->hasFormat(KisStudioShortcuts::itemMimeType())) {
            key = QString::fromUtf8(data->data(KisStudioShortcuts::itemMimeType()));
        } else if (KoAbstractGradientSP gradient = KisStudioGradientDrag::gradientOf(data)) {
            key = QStringLiteral("gradient:") + KisStudioGradientDrag::xmlOf(gradient);
        } else if (KisColorDrop::colorOf(data, &color)) {
            key = QStringLiteral("color:") + color.toQColor().name(QColor::HexArgb);
        }
        if (key.isEmpty()) return;
        QStringList items = m_items;
        items.removeAll(key);
        const int at = tileAt(event->pos());
        items.insert(at >= 0 ? qMin(at, items.size()) : items.size(), key);
        save(items);
        event->acceptProposedAction();
    }

private:
    void save(const QStringList &items)
    {
        KisSettingsRegistry::writeItems(itemsKey, items);
        reload();
    }

    void add()
    {
        KisStudioFind *find = m_mainWindow->studioFind();
        if (!find) return;
        if (!m_popup->property("pinned").toBool()) m_popup->hide();
        QPointer<Tiles> self(this);
        find->pick(i18nc("@info:placeholder", "Add to the pen panel"), [self](const QString &key) {
            if (!self || key.isEmpty()) return;
            QStringList items = self->m_items;
            items.removeAll(key);
            items << key;
            self->save(items);
        });
    }

    void menuFor(int index, const QPoint &global)
    {
        QMenu menu(this);
        QAction *remove = menu.addAction(i18nc("@action:inmenu a tile of the pen panel", "Remove"));
        if (menu.exec(global) == remove) {
            QStringList items = m_items;
            items.removeAt(index);
            save(items);
        }
    }

    void use(const QString &key)
    {
        KisViewManager *view = m_mainWindow->viewManager();
        KisCanvasResourceProvider *resources = view ? view->canvasResourceProvider() : nullptr;
        if (!m_popup->property("pinned").toBool()) m_popup->hide();
        if (key.startsWith(QLatin1String("brush:"))) {
            if (view) KisStudioBrushPicker::use(view, key.mid(6));
        } else if (key.startsWith(QLatin1String("color:"))) {
            if (resources) resources->setFGColor(KoColor(QColor(key.mid(6)), KoColorSpaceRegistry::instance()->rgb8()));
        } else if (key.startsWith(QLatin1String("gradient:"))) {
            KoAbstractGradientSP gradient = gradientOf(key);
            if (resources && gradient) {
                resources->resourceManager()->setResource(KoCanvasResource::CurrentGradient, QVariant::fromValue(gradient));
            }
        } else if (KisStudioFind *find = m_mainWindow->studioFind()) {
            find->run(key);
        }
    }

    KisMainWindow *m_mainWindow {nullptr};
    KisStudioPopup *m_popup {nullptr};
    QStringList m_items;
    QHash<QString, QImage> m_pictures;
    int m_hover {-1};
    int m_dragged {-1};
    QPoint m_pressAt;
    QPoint m_dragAt;
    bool m_dragging {false};
};

/// The panel's window: its edge moves it, and moved it stays (pinned) until a right click on the edge
class Panel : public KisStudioPopup
{
public:
    explicit Panel(KisMainWindow *mainWindow)
        : KisStudioPopup(mainWindow)
    {
        auto *layout = new QHBoxLayout(this);
        tiles = new Tiles(mainWindow, this);
        layout->addWidget(tiles);
        fitLayout(layout, KisModernStyle::space2);
    }

    Tiles *tiles {nullptr};

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::RightButton) {
            // let go: it closes, and opens at the pointer again next time
            setPinned(false);
            setProperty("pinned", false);
            hide();
            return;
        }
        m_grab = event->globalPos() - pos();
        m_moving = event->button() == Qt::LeftButton;
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!m_moving) return;
        if (!property("pinned").toBool()) {
            setPinned(true);
            setProperty("pinned", true);
        }
        move(event->globalPos() - m_grab);
    }

    void mouseReleaseEvent(QMouseEvent *) override
    {
        m_moving = false;
    }

private:
    QPoint m_grab;
    bool m_moving {false};
};
} // namespace

struct KisStudioPenPanel::Private {
    KisMainWindow *mainWindow {nullptr};
    QPointer<Panel> panel;
    /// The button of a pen press taken here: Windows sends a mouse press of its own after it, swallowed with its release
    Qt::MouseButton penPress {Qt::NoButton};
    QElapsedTimer penPressed;
    Qt::MouseButton eatRelease {Qt::NoButton};
};

KisStudioPenPanel::KisStudioPenPanel(KisMainWindow *mainWindow)
    : QObject(mainWindow)
    , d(new Private)
{
    d->mainWindow = mainWindow;
    qApp->installEventFilter(this);
}

KisStudioPenPanel::~KisStudioPenPanel()
{
    delete d->panel;
    delete d;
}

bool KisStudioPenPanel::eventFilter(QObject *watched, QEvent *event)
{
    const QEvent::Type type = event->type();
    if (type != QEvent::MouseButtonPress && type != QEvent::MouseButtonRelease && type != QEvent::TabletPress
        && type != QEvent::MouseButtonDblClick) {
        return false;
    }
    if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick || type == QEvent::MouseButtonRelease) {
        const Qt::MouseButton button = static_cast<QMouseEvent *>(event)->button();
        if (type != QEvent::MouseButtonRelease && button == d->penPress) {
            d->penPress = Qt::NoButton;
            if (d->penPressed.elapsed() < QApplication::doubleClickInterval()) {
                d->eatRelease = button;
                return true;
            }
        }
        if (type == QEvent::MouseButtonRelease && button == d->eatRelease) {
            d->eatRelease = Qt::NoButton;
            return true;
        }
        if (type == QEvent::MouseButtonRelease) return false;
    }

    KisViewManager *view = d->mainWindow->viewManager();
    KisCanvas2 *canvas = view ? view->canvasBase() : nullptr;
    QWidget *canvasWidget = canvas ? canvas->canvasWidget() : nullptr;
    if (!canvasWidget || watched != canvasWidget) return false;

    QPoint global;
    Qt::MouseButton button;
    Qt::MouseButtons buttons;
    Qt::KeyboardModifiers modifiers;
    if (type == QEvent::TabletPress) {
        auto *tablet = static_cast<QTabletEvent *>(event);
        global = tablet->globalPos();
        button = tablet->button();
        buttons = tablet->buttons();
        modifiers = tablet->modifiers();
    } else {
        auto *mouse = static_cast<QMouseEvent *>(event);
        global = mouse->globalPos();
        button = mouse->button();
        buttons = mouse->buttons();
        modifiers = mouse->modifiers();
    }
    // a right press with a painting tool, not while another button is down (painting)
    if (button != Qt::RightButton || buttons != Qt::RightButton || modifiers != Qt::NoModifier || !KisStudioBrushPicker::paintToolActive()) {
        return false;
    }
    if (!d->panel) d->panel = new Panel(d->mainWindow);
    Panel *panel = d->panel;
    if (type == QEvent::TabletPress) {
        d->penPress = button;
        d->penPressed.start();
    } else {
        d->eatRelease = button;
    }
    // pinned, it stays where it was put
    if (panel->property("pinned").toBool() && panel->isVisible()) return true;
    panel->tiles->reload();
    panel->tiles->opened.start();
    panel->adjustSize();
    panel->popupAt(global - QPoint(panel->width() / 2, panel->height() / 2), canvasWidget);
    return true;
}
