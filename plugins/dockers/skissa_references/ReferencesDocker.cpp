/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QCursor>
#include <QFile>
#include <cmath>
#include <QDir>
#include <QDockWidget>
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QImageReader>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QRegularExpression>
#include <functional>
#include <QTimer>
#include <QToolTip>
#include <QUrl>
#include <QUuid>
#include <QVariantAnimation>
#include <QVBoxLayout>

#include <KConfigGroup>
#include <KSharedConfig>
#include <KoColor.h>
#include <KoColorSpaceRegistry.h>
#include <KoDockFactoryBase.h>
#include <KoDockRegistry.h>
#include <KoFileDialog.h>
#include <klocalizedstring.h>
#include <kpluginfactory.h>

#include <KisMainWindow.h>
#include <KisModernStyle.h>
#include <KisPart.h>
#include <KisProfile.h>
#include <KisViewManager.h>
#include <kis_canvas_resource_provider.h>
#include <kis_config.h>

namespace
{
const QString listKey = QStringLiteral("StudioReferences");
const QString currentKey = QStringLiteral("StudioReferenceCurrent");
const QString onOverviewKey = QStringLiteral("StudioReferenceOnOverview");
constexpr int tabSize = 28;
/// How many references panels there can be: the first, and those made by dragging a picture out
constexpr int panelCount = 4;

/// The \p number th references panel's id (from 1)
QString panelId(int number)
{
    return number == 1 ? QStringLiteral("ReferencesDocker") : QStringLiteral("ReferencesDocker%1").arg(number);
}

QColor withAlpha(QColor color, qreal alpha)
{
    color.setAlphaF(alpha);
    return color;
}

/// What the Studio asks while it carries a panel over this one: where among the tabs it would go (global, empty for
/// nowhere), and to take it in as tabs
class TabDrop : public QObject
{
    Q_OBJECT
public:
    std::function<QRect(const QString &, const QPoint &)> slotOf;
    std::function<bool(const QString &, const QPoint &)> takeFrom;

    TabDrop(QObject *parent)
        : QObject(parent)
    {
        setObjectName(QStringLiteral("studioTabs"));
    }

    Q_INVOKABLE QRect slot(const QString &panel, const QPoint &globalPos) { return slotOf(panel, globalPos); }
    Q_INVOKABLE bool take(const QString &panel, const QPoint &globalPos) { return takeFrom(panel, globalPos); }
};

/// The pictures to look at: the one shown fills the panel, pans and zooms in it; the tabs of little pictures float over
/// its corner while the pointer is in the panel
class ReferencesView : public QWidget
{
public:
    /// Told after the pictures change: whether there are any now
    std::function<void(bool)> changed;

    /// The \p number th panel's pictures (from 1), each panel's kept apart
    ReferencesView(QWidget *parent, int number)
        : QWidget(parent)
        , m_number(number)
        , m_listKey(number == 1 ? listKey : listKey + QString::number(number))
        , m_currentKey(number == 1 ? currentKey : currentKey + QString::number(number))
    {
        m_fade.setEasingCurve(KisModernStyle::motionCurve());
        m_fade.setDuration(KisModernStyle::exitDuration);
        m_fade.setStartValue(1.0);
        m_fade.setEndValue(0.0);
        QObject::connect(&m_fade, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
            m_tabs = value.toReal();
            update();
            if (m_layer) m_layer->update();
        });
        setMouseTracking(true);
        setAcceptDrops(true);
        setFocusPolicy(Qt::ClickFocus);
        setMinimumSize(160, 120);
        setObjectName(QStringLiteral("SkissaReferencesView"));
        // over the overview, which is a widget of its own, the tabs are drawn by a layer above it
        m_layer = new TabsLayer(this, [this](QPainter &painter) { paintTabs(painter); });
        m_layer->hide();
        auto *drop = new TabDrop(this);
        drop->slotOf = [this](const QString &panel, const QPoint &globalPos) { return dropSlot(panel, globalPos); };
        drop->takeFrom = [this](const QString &panel, const QPoint &globalPos) { return takeIn(panel, globalPos); };
        // the tabs show while a panel is carried over them, and fade once it is carried away
        m_offerEnd.setSingleShot(true);
        m_offerEnd.setInterval(KisModernStyle::enterDuration);
        QObject::connect(&m_offerEnd, &QTimer::timeout, this, [this]() {
            if (!rect().contains(mapFromGlobal(QCursor::pos()))) m_fade.start();
        });
        const KConfigGroup group = KSharedConfig::openConfig()->group(QString());
        Q_FOREACH (const QString &path, group.readEntry(m_listKey, QStringList())) {
            if (QFileInfo::exists(path)) m_paths << path;
        }
        m_current = qBound(0, group.readEntry(m_currentKey, 0), qMax(0, m_paths.size() - 1));
        m_onOverview = group.readEntry(onOverviewKey, true);
        load();
    }

    bool hasPictures() const { return !m_paths.isEmpty(); }

    /// Every picture of the references panel \p from, as tabs at \p at or after the others
    bool takeAll(QDockWidget *from, int at = -1)
    {
        auto *view = from ? static_cast<ReferencesView *>(from->findChild<QWidget *>(QStringLiteral("SkissaReferencesView"))) : nullptr;
        if (!view || view == this) return false;
        QStringList paths;
        while (view->hasPictures()) paths << view->take(0);
        add(paths, at);
        return true;
    }

protected:
    QRect tabRect(int index) const
    {
        return QRect(KisModernStyle::space2 + index * (tabSize + KisModernStyle::space1), KisModernStyle::space2, tabSize, tabSize);
    }

    /// Tabs before the pictures: the overview's, while the Studio has put it here
    int first() const { return m_overview ? 1 : 0; }
    int plusTab() const { return first() + m_paths.size(); }
    bool onOverview() const { return m_overview && m_onOverview; }

    /// Whether the tabs show: always with nothing to look at, else while the pointer is in the panel
    bool tabsShown() const
    {
        if (m_paths.isEmpty() && !m_overview) return false;
        return onOverview() ? m_tabs > 0 : (m_image.isNull() || m_tabs > 0);
    }

    /// The tab at \p pos (the overview's first, then the pictures, then the +), or -1
    int tabAt(const QPoint &pos) const
    {
        if (!tabsShown()) return -1;
        for (int i = 0; i <= plusTab(); i++) {
            if (tabRect(i).contains(pos)) return i;
        }
        return -1;
    }

    QRectF pictureArea() const
    {
        return QRectF(rect());
    }

    /// Image pixels to the panel's: the picture fitted, then zoomed and moved by hand
    QTransform toPanel() const
    {
        const QRectF area = pictureArea();
        if (m_image.isNull() || area.isEmpty()) return QTransform();
        const qreal fit = qMin(area.width() / m_image.width(), area.height() / m_image.height());
        const qreal scale = fit * m_zoom;
        const QPointF origin = area.center() + m_offset - QPointF(m_image.width(), m_image.height()) * scale / 2;
        return QTransform::fromScale(scale, scale) * QTransform::fromTranslate(origin.x(), origin.y());
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        if (m_paths.isEmpty() && !m_overview) {
            // nothing to look at yet: the whole panel is the place to put pictures, a click or a drop
            const QColor ink = palette().color(QPalette::Text);
            const QRectF area = QRectF(rect()).adjusted(1, 1, -1, -1);
            const bool lit = m_dropping || m_fetching > 0 || underMouse();
            painter.setPen(Qt::NoPen);
            painter.setBrush(withAlpha(ink, m_dropping ? 0.12 : lit ? 0.06 : 0));
            painter.drawPath(KisModernStyle::squircle(area, KisModernStyle::cardRadius));
            const QPointF c = area.center();
            const qreal arm = qMin<qreal>(14, qMin(area.width(), area.height()) / 6);
            painter.setPen(QPen(withAlpha(ink, lit ? 0.8 : 0.35), 2, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(c - QPointF(arm, 0), c + QPointF(arm, 0));
            painter.drawLine(c - QPointF(0, arm), c + QPointF(0, arm));
            return;
        }
        if (onOverview()) return;
        if (!m_image.isNull()) {
            painter.save();
            painter.setClipRect(pictureArea());
            painter.setTransform(toPanel());
            painter.drawImage(QPointF(0, 0), m_image);
            painter.restore();
        }
        paintTabs(painter);
    }

    void paintTabs(QPainter &painter)
    {
        if (!tabsShown()) return;
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        const bool bare = m_image.isNull() && !onOverview();
        painter.setOpacity(bare ? 1.0 : m_tabs);
        const QColor ink = palette().color(QPalette::Text);
        // over the picture: each tab on a little of the panel's own color, so the + and the ring read on any image
        const QColor back = withAlpha(palette().color(QPalette::Window), bare ? 0.0 : 0.85);
        for (int i = 0; i <= plusTab(); i++) {
            const QRectF r = QRectF(tabRect(i)).adjusted(0.5, 0.5, -0.5, -0.5);
            const QPainterPath shape = KisModernStyle::squircle(r, KisModernStyle::cornerRadius);
            painter.setPen(Qt::NoPen);
            painter.setBrush(back);
            painter.drawPath(KisModernStyle::squircle(r.adjusted(-2, -2, 2, 2), KisModernStyle::cornerRadius + 2));
            painter.setBrush(withAlpha(ink, i == m_hoverTab ? 0.14 : 0.06));
            painter.drawPath(shape);
            if (i < first()) {
                // the overview: the whole image with the view's frame in it
                painter.setPen(QPen(withAlpha(ink, 0.7), 1.3));
                painter.setBrush(Qt::NoBrush);
                painter.drawPath(KisModernStyle::squircle(r.adjusted(5, 7, -5, -7), 2));
                painter.setPen(QPen(withAlpha(ink, 0.9), 1.6));
                painter.drawRect(QRectF(r.center() - QPointF(1, 3), QSizeF(6, 5)));
                if (onOverview()) {
                    painter.setPen(QPen(ink, 1.5));
                    painter.drawPath(KisModernStyle::squircle(r.adjusted(-1, -1, 1, 1), KisModernStyle::cornerRadius + 1));
                }
                continue;
            }
            if (i == plusTab()) {
                painter.setPen(QPen(withAlpha(ink, 0.6), 1.5, Qt::SolidLine, Qt::RoundCap));
                painter.drawLine(r.center() - QPointF(5, 0), r.center() + QPointF(5, 0));
                painter.drawLine(r.center() - QPointF(0, 5), r.center() + QPointF(0, 5));
                continue;
            }
            const QImage thumb = m_thumbs.value(m_paths[i - first()]);
            if (!thumb.isNull()) {
                painter.save();
                painter.setClipPath(shape);
                const qreal scale = qMax(r.width() / thumb.width(), r.height() / thumb.height());
                const QSizeF drawn = QSizeF(thumb.size()) * scale;
                painter.drawImage(QRectF(r.center() - QPointF(drawn.width(), drawn.height()) / 2, drawn), thumb);
                painter.restore();
            }
            if (!onOverview() && i - first() == m_current) {
                painter.setPen(QPen(ink, 1.5));
                painter.setBrush(Qt::NoBrush);
                painter.drawPath(KisModernStyle::squircle(r.adjusted(-1, -1, 1, 1), KisModernStyle::cornerRadius + 1));
            }
        }
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip) {
            auto *help = static_cast<QHelpEvent *>(event);
            const int at = tabAt(help->pos());
            if (m_paths.isEmpty() && !m_overview) {
                QToolTip::showText(help->globalPos(), i18nc("@info:tooltip add a reference picture", "Add"), this, rect());
            } else if (at >= 0 && at < first()) {
                QToolTip::showText(help->globalPos(), i18nc("@info:tooltip the whole image, a tab that can be dragged out", "Overview\nDrag out: a panel of its own"), this, tabRect(at));
            } else if (at >= first() && at < plusTab()) {
                QToolTip::showText(help->globalPos(), QFileInfo(m_paths[at - first()]).completeBaseName(), this, tabRect(at));
            } else if (at == plusTab()) {
                QToolTip::showText(help->globalPos(), i18nc("@info:tooltip add a reference picture", "Add"), this, tabRect(at));
            } else {
                QToolTip::hideText();
            }
            return true;
        }
        // Ctrl+V here pastes a reference, not a layer
        if (event->type() == QEvent::ShortcutOverride && static_cast<QKeyEvent *>(event)->matches(QKeySequence::Paste)) {
            event->accept();
            return true;
        }
        if (event->type() == QEvent::Enter) {
            // what the pointer brings appears at once; only leaving fades
            m_fade.stop();
            m_tabs = 1;
            update();
        }
        if (event->type() == QEvent::Leave) {
            m_hoverTab = -1;
            m_fade.start();
        }
        if (event->type() == QEvent::DynamicPropertyChange
            && static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == "studioOverview") {
            takeOverview(property("studioOverview").value<QWidget *>());
        }
        if (event->type() == QEvent::Resize) place();
        return QWidget::event(event);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (m_paths.isEmpty() && !m_overview) {
            if (event->button() == Qt::LeftButton) addFromFiles();
            return;
        }
        const int tab = tabAt(event->pos());
        if (tab >= 0) {
            if (event->button() == Qt::RightButton && tab >= first() && tab < plusTab()) {
                QMenu menu(this);
                QAction *remove = menu.addAction(i18nc("@action:inmenu a reference picture", "Remove"));
                if (menu.exec(event->globalPos()) == remove) removeAt(tab - first());
            } else if (event->button() == Qt::LeftButton) {
                m_pressedTab = tab;
                if (tab == plusTab()) addFromFiles();
                else if (tab < first()) showOverview();
                else show(tab - first());
            }
            return;
        }
        if (event->button() == Qt::RightButton) {
            // right-click resets: the whole picture again
            m_zoom = 1;
            m_offset = QPointF();
            update();
            return;
        }
        if (event->button() != Qt::LeftButton) return;
        m_pressAt = event->pos();
        m_lastAt = event->pos();
        m_panning = false;
        m_pressed = true;
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        // a move inside shows them too: an Enter can be missed (the pointer was already here when it appeared)
        if (m_tabs < 1) {
            m_fade.stop();
            m_tabs = 1;
            update();
        }
        const int hover = tabAt(event->pos());
        if (hover != m_hoverTab) {
            m_hoverTab = hover;
            update();
            m_layer->update();
        }
        // the overview's tab dragged out of the panel: the overview in a panel of its own
        if (m_pressedTab >= 0 && m_pressedTab < first() && !rect().adjusted(-8, -8, 8, 8).contains(event->pos())) {
            m_pressedTab = -1;
            if (QObject *out = property("studioOverviewOut").value<QObject *>()) QMetaObject::invokeMethod(out, "trigger", Qt::QueuedConnection);
            return;
        }
        // a picture's tab dragged out: it goes into a panel of its own, which lands where it is let go
        if (m_pressedTab >= first() && m_pressedTab < plusTab() && !m_carrying && !rect().adjusted(-8, -8, 8, 8).contains(event->pos())) {
            m_carrying = true;
            m_carryTo = panelForCarry();
            setCursor(Qt::ClosedHandCursor);
        }
        if (m_carrying) {
            if (QDockWidget *to = m_carryTo) movePanel(to, QStringLiteral("studioPanelDrag"), event->globalPos());
            return;
        }
        if (!m_pressed) return;
        if (!m_panning && (event->pos() - m_pressAt).manhattanLength() < KisModernStyle::dragDistance(event)) return;
        m_panning = true;
        m_offset += event->pos() - m_lastAt;
        m_lastAt = event->pos();
        update();
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (m_carrying) {
            m_carrying = false;
            unsetCursor();
            const int index = m_pressedTab - first();
            m_pressedTab = -1;
            QDockWidget *to = m_carryTo;
            if (!to || index < 0 || index >= m_paths.size()) return;
            if (to != ownPanel()) {
                auto *view = static_cast<ReferencesView *>(to->findChild<QWidget *>(QStringLiteral("SkissaReferencesView")));
                if (!view) return;
                view->add({take(index)});
            }
            movePanel(to, QStringLiteral("studioPanelDrop"), event->globalPos());
            return;
        }
        m_pressedTab = -1;
        if (!m_pressed || event->button() != Qt::LeftButton) return;
        m_pressed = false;
        // a click takes the color there
        if (!m_panning) sample(event->pos());
    }

    void wheelEvent(QWheelEvent *event) override
    {
        const int steps = KisModernStyle::wheelSteps(event, this);
        if (!steps || m_image.isNull()) return;
        // about the pointer: what is under it stays under it
        const QPointF at = event->position();
        const QPointF image = toPanel().inverted().map(at);
        m_zoom = qBound(0.5, m_zoom * std::pow(1.2, steps), 64.0);
        const QPointF moved = toPanel().map(image);
        m_offset += at - moved;
        update();
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->matches(QKeySequence::Paste)) {
            addFromData(QApplication::clipboard()->mimeData());
            return;
        }
        QWidget::keyPressEvent(event);
    }

    void dragEnterEvent(QDragEnterEvent *event) override
    {
        const QMimeData *data = event->mimeData();
        if (data->hasUrls() || data->hasImage() || data->hasHtml() || data->text().trimmed().startsWith(QLatin1String("http"))) {
            event->acceptProposedAction();
            m_dropping = true;
            update();
        }
    }

    void dragLeaveEvent(QDragLeaveEvent *) override
    {
        m_dropping = false;
        update();
    }

    void dropEvent(QDropEvent *event) override
    {
        m_dropping = false;
        if (addFromData(event->mimeData())) event->acceptProposedAction();
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        // the overview has the pointer while it shows: its tabs are still this panel's
        auto *on = qobject_cast<QWidget *>(watched);
        if (!on || !m_overview || !onOverview() || !(on == m_overview || m_overview->isAncestorOf(on))) return false;
        switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseMove:
        case QEvent::MouseButtonRelease: {
            auto *mouse = static_cast<QMouseEvent *>(event);
            const QPoint pos = mapFromGlobal(mouse->globalPos());
            QMouseEvent mapped(mouse->type(), pos, mouse->globalPos(), mouse->button(), mouse->buttons(), mouse->modifiers());
            if (event->type() == QEvent::MouseButtonPress) {
                if (tabAt(pos) < 0) return false;
                mousePressEvent(&mapped);
                return true;
            }
            const bool ours = m_pressedTab >= 0;
            if (event->type() == QEvent::MouseMove) mouseMoveEvent(&mapped);
            else if (ours) mouseReleaseEvent(&mapped);
            return ours;
        }
        default:
            return false;
        }
    }

private:
    class TabsLayer : public QWidget
    {
    public:
        TabsLayer(QWidget *parent, std::function<void(QPainter &)> paint)
            : QWidget(parent)
            , m_paint(std::move(paint))
        {
            setAttribute(Qt::WA_TransparentForMouseEvents);
        }

    protected:
        void paintEvent(QPaintEvent *) override
        {
            QPainter painter(this);
            m_paint(painter);
        }

    private:
        std::function<void(QPainter &)> m_paint;
    };

    void takeOverview(QWidget *overview)
    {
        if (overview == m_overview) return;
        if (m_overview) {
            m_overview->removeEventFilter(this);
            Q_FOREACH (QWidget *inside, m_overview->findChildren<QWidget *>()) inside->removeEventFilter(this);
        }
        m_overview = overview;
        if (m_overview) {
            m_overview->setParent(this);
            // the pointer is on whatever is innermost there (the picture, the time-lapse's buttons)
            m_overview->installEventFilter(this);
            Q_FOREACH (QWidget *inside, m_overview->findChildren<QWidget *>()) inside->installEventFilter(this);
            // with no pictures there is nothing else to show
            if (m_paths.isEmpty()) m_onOverview = true;
        }
        place();
        update();
    }

    void place()
    {
        if (!m_layer) return;
        const bool shown = onOverview();
        if (m_overview) {
            m_overview->setGeometry(rect());
            m_overview->setVisible(shown);
        }
        m_layer->setGeometry(rect());
        m_layer->setVisible(shown);
        if (shown) {
            m_overview->raise();
            m_layer->raise();
        }
        m_layer->update();
    }

    void showOverview()
    {
        m_onOverview = true;
        save();
        place();
        update();
    }

    void save()
    {
        KConfigGroup group = KSharedConfig::openConfig()->group(QString());
        group.writeEntry(m_listKey, m_paths);
        group.writeEntry(m_currentKey, m_current);
        if (m_number == 1) group.writeEntry(onOverviewKey, m_onOverview);
        if (changed) changed(!m_paths.isEmpty());
    }

    void load()
    {
        m_image = QImage();
        m_zoom = 1;
        m_offset = QPointF();
        for (const QString &path : m_paths) {
            if (m_thumbs.contains(path)) continue;
            QImageReader reader(path);
            reader.setAutoTransform(true);
            const QSize size = reader.size();
            if (size.isValid()) reader.setScaledSize(size.scaled(QSize(tabSize * 3, tabSize * 3), Qt::KeepAspectRatioByExpanding));
            m_thumbs.insert(path, reader.read());
        }
        if (m_current >= 0 && m_current < m_paths.size()) {
            QImageReader reader(m_paths[m_current]);
            reader.setAutoTransform(true);
            m_image = reader.read().convertToFormat(QImage::Format_ARGB32_Premultiplied);
        }
        update();
    }

    void show(int index)
    {
        m_current = index;
        m_onOverview = false;
        save();
        load();
        place();
    }

    /// The picture at \p index out of this panel, its file kept
    QString take(int index)
    {
        const QString path = m_paths.takeAt(index);
        m_thumbs.remove(path);
        m_current = qBound(0, m_current >= index ? m_current - 1 : m_current, qMax(0, m_paths.size() - 1));
        // with nothing left but the overview, the overview shows
        if (m_paths.isEmpty() && m_overview) m_onOverview = true;
        save();
        load();
        place();
        return path;
    }

    void removeAt(int index)
    {
        const QString path = take(index);
        // pictures kept only here (pasted or dropped as data) go with their tab
        if (QFileInfo(path).absolutePath() == QDir(folder()).absolutePath()) QFile::remove(path);
    }

    /// Where tabs carried in from \p panel would go at \p local: their place among the tabs, or -1 off the tabs or
    /// for a panel whose contents can't be tabs here (the overview only joins the first panel, which stays a panel)
    int dropIndex(const QString &panel, const QPoint &local) const
    {
        QDockWidget *own = ownPanel();
        if (!own || panel == own->objectName()) return -1;
        const bool overview = panel == QLatin1String("OverviewDocker");
        if (overview ? (m_number != 1 || m_overview || !property("studioOverviewIn").value<QObject *>())
                     : !panel.startsWith(QLatin1String("ReferencesDocker")) || panel == panelId(1)) {
            return -1;
        }
        if (!QRect(0, 0, width(), tabRect(0).bottom() + KisModernStyle::space3).contains(local)) return -1;
        if (overview) return 0;
        int at = first();
        while (at < plusTab() && local.x() > tabRect(at).center().x()) at++;
        return at;
    }

    QRect dropSlot(const QString &panel, const QPoint &globalPos)
    {
        const int at = dropIndex(panel, mapFromGlobal(globalPos));
        if (at < 0) return {};
        m_fade.stop();
        m_tabs = 1;
        m_hoverTab = -1;
        update();
        if (m_layer) m_layer->update();
        m_offerEnd.start();
        // a bar in the gap before the tab it goes ahead of
        const QRect tab = tabRect(at);
        return QRect(mapToGlobal(QPoint(tab.left() - KisModernStyle::space1 / 2 - 2, tab.top())), QSize(3, tab.height()));
    }

    /// Takes in \p panel's contents as tabs where it is dropped: the overview, or all of a further panel's pictures
    bool takeIn(const QString &panel, const QPoint &globalPos)
    {
        const int at = dropIndex(panel, mapFromGlobal(globalPos));
        if (at < 0) return false;
        if (panel == QLatin1String("OverviewDocker")) {
            m_onOverview = true;
            if (auto *in = qobject_cast<QAction *>(property("studioOverviewIn").value<QObject *>())) in->trigger();
            return true;
        }
        QDockWidget *own = ownPanel();
        KisMainWindow *window = own ? qobject_cast<KisMainWindow *>(own->window()) : nullptr;
        QDockWidget *from = window ? window->dockWidget(panel) : nullptr;
        return takeAll(from, at - first());
    }

    QDockWidget *ownPanel() const
    {
        for (QWidget *up = parentWidget(); up; up = up->parentWidget()) {
            if (auto *dock = qobject_cast<QDockWidget *>(up)) return dock;
        }
        return nullptr;
    }

    /// Where a picture dragged out goes: this panel itself when the picture is all it holds (and it is not the first),
    /// else a further references panel with nothing in it, closed ones first
    QDockWidget *panelForCarry() const
    {
        QDockWidget *own = ownPanel();
        if (own && m_number > 1 && m_paths.size() == 1) return own;
        KisMainWindow *window = nullptr;
        for (QWidget *up = parentWidget(); up && !window; up = up->parentWidget()) window = qobject_cast<KisMainWindow *>(up);
        if (!window) return nullptr;
        QDockWidget *shownEmpty = nullptr;
        for (int number = 2; number <= panelCount; number++) {
            QDockWidget *dock = window->dockWidget(panelId(number));
            if (!dock || dock == own) continue;
            auto *view = static_cast<ReferencesView *>(dock->findChild<QWidget *>(QStringLiteral("SkissaReferencesView")));
            if (!view || !view->m_paths.isEmpty()) continue;
            if (dock->isHidden()) return dock;
            if (!shownEmpty) shownEmpty = dock;
        }
        return shownEmpty;
    }

    /// Moves \p dock as its title bar would (the Studio's panels), to \p globalPos
    static void movePanel(QDockWidget *dock, const QString &how, const QPoint &globalPos)
    {
        QAction *action = dock->findChild<QAction *>(how, Qt::FindDirectChildrenOnly);
        if (!action) {
            // Krita's own layout: the panel just opens
            if (how == QLatin1String("studioPanelDrop")) dock->show();
            return;
        }
        action->setData(globalPos);
        action->trigger();
    }

    /// Adds \p paths at \p at (a picture already here moves there), or at the end
    void add(const QStringList &paths, int at = -1)
    {
        if (paths.isEmpty()) return;
        for (const QString &path : paths) {
            if (at < 0) {
                if (!m_paths.contains(path)) m_paths << path;
                continue;
            }
            const int was = m_paths.indexOf(path);
            if (was >= 0) {
                m_paths.removeAt(was);
                if (was < at) at--;
            }
            at = qBound(0, at, int(m_paths.size()));
            m_paths.insert(at++, path);
        }
        m_current = m_paths.indexOf(paths.last());
        m_onOverview = false;
        save();
        load();
        place();
    }

    static QString folder()
    {
        return KisProfile::configFolder() + QStringLiteral("/references");
    }

    bool addFromData(const QMimeData *data)
    {
        if (!data) return false;
        QStringList paths;
        if (data->hasUrls()) {
            Q_FOREACH (const QUrl &url, data->urls()) {
                if (url.isLocalFile() && !QImageReader::imageFormat(url.toLocalFile()).isEmpty()) paths << url.toLocalFile();
            }
        }
        if (paths.isEmpty() && data->hasImage()) {
            // a picture without a file: kept here
            const QImage image = qvariant_cast<QImage>(data->imageData());
            QDir().mkpath(folder());
            const QString path = folder() + QLatin1Char('/') + QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral(".png");
            if (!image.isNull() && image.save(path)) paths << path;
        }
        if (paths.isEmpty()) {
            // from a browser: the picture's own address in the dropped HTML, else the links
            QList<QUrl> web;
            if (data->hasHtml()) {
                static const QRegularExpression img(QStringLiteral("<img[^>]*\\ssrc\\s*=\\s*[\"']([^\"']+)[\"']"),
                                                    QRegularExpression::CaseInsensitiveOption);
                const QRegularExpressionMatch match = img.match(data->html());
                if (match.hasMatch()) web << QUrl(match.captured(1).replace(QStringLiteral("&amp;"), QStringLiteral("&")));
            }
            if (web.isEmpty()) {
                Q_FOREACH (const QUrl &url, data->urls()) {
                    if (!url.isLocalFile()) web << url;
                }
            }
            if (web.isEmpty() && data->hasText()) {
                const QUrl url(data->text().trimmed());
                if (url.scheme().startsWith(QLatin1String("http")) || url.scheme() == QLatin1String("data")) web << url;
            }
            for (const QUrl &url : web) fetch(url, 1);
            return !web.isEmpty();
        }
        add(paths);
        return !paths.isEmpty();
    }

    /// Saves the picture's bytes into the references folder; false when they aren't a picture
    bool keep(const QByteArray &bytes)
    {
        QBuffer buffer;
        buffer.setData(bytes);
        if (!buffer.open(QIODevice::ReadOnly)) return false;
        const QByteArray format = QImageReader::imageFormat(&buffer);
        if (format.isEmpty() || QImage::fromData(bytes).isNull()) return false;
        QDir().mkpath(folder());
        const QString path = folder() + QLatin1Char('/') + QUuid::createUuid().toString(QUuid::WithoutBraces) + QLatin1Char('.')
            + QString::fromLatin1(format);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) return false;
        file.close();
        add({path});
        return true;
    }

    /// Fetches a picture from the web; a page is followed once to the picture it shares (og:image)
    void fetch(const QUrl &url, int followPages)
    {
        if (url.scheme() == QLatin1String("data")) {
            const QString text = url.toString(QUrl::FullyEncoded);
            const int comma = text.indexOf(QLatin1Char(','));
            if (comma > 0 && text.left(comma).endsWith(QLatin1String(";base64"))) {
                keep(QByteArray::fromBase64(text.mid(comma + 1).toLatin1()));
            }
            return;
        }
        if (!url.isValid() || !url.scheme().startsWith(QLatin1String("http"))) return;
        if (!m_net) m_net = new QNetworkAccessManager(this);
        QNetworkRequest request(url);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        // a site that stops answering doesn't leave the panel waiting for ever
        request.setTransferTimeout(30000);
        request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Mozilla/5.0"));
        QNetworkReply *reply = m_net->get(request);
        m_fetching++;
        update();
        QPointer<ReferencesView> self(this);
        connect(reply, &QNetworkReply::finished, this, [self, reply, followPages]() {
            reply->deleteLater();
            if (!self) return;
            self->m_fetching--;
            self->update();
            if (reply->error() != QNetworkReply::NoError) return;
            const QByteArray bytes = reply->readAll();
            if (self->keep(bytes) || followPages <= 0) return;
            static const QRegularExpression shared(
                QStringLiteral("<meta[^>]*(?:property|name)\\s*=\\s*[\"'](?:og:image|twitter:image)[\"'][^>]*content\\s*=\\s*[\"']([^\"']+)[\"']"),
                QRegularExpression::CaseInsensitiveOption);
            const QRegularExpressionMatch match = shared.match(QString::fromUtf8(bytes));
            // in a page's source an address has its & written out; a signed one fails with it left in
            if (match.hasMatch()) self->fetch(reply->url().resolved(QUrl(match.captured(1).replace(QLatin1String("&amp;"), QLatin1String("&")))), followPages - 1);
        });
    }

    void addFromFiles()
    {
        KoFileDialog dialog(this, KoFileDialog::OpenFiles, QStringLiteral("SkissaReferences"));
        dialog.setCaption(i18nc("@title:window", "Add references"));
        dialog.setMimeTypeFilters({QStringLiteral("image/png"), QStringLiteral("image/jpeg"), QStringLiteral("image/webp"),
                                   QStringLiteral("image/bmp"), QStringLiteral("image/gif"), QStringLiteral("image/tiff")});
        add(dialog.filenames());
    }

    void sample(const QPoint &pos)
    {
        if (m_image.isNull()) return;
        const QPoint pixel = toPanel().inverted().map(QPointF(pos)).toPoint();
        if (!m_image.rect().contains(pixel)) return;
        const QColor color = m_image.pixelColor(pixel);
        if (color.alpha() == 0) return;
        KisMainWindow *window = KisPart::instance()->currentMainwindow();
        KisViewManager *view = window ? window->viewManager() : nullptr;
        if (view && view->canvasResourceProvider()) {
            QColor opaque = color;
            opaque.setAlpha(255);
            view->canvasResourceProvider()->setFGColor(KoColor(opaque, KoColorSpaceRegistry::instance()->rgb8()));
        }
    }

    const int m_number;
    const QString m_listKey;
    const QString m_currentKey;
    bool m_carrying {false}; ///< a picture's tab is being dragged out
    QPointer<QDockWidget> m_carryTo;
    QStringList m_paths;
    QPointer<QWidget> m_overview; ///< the overview's page, while the Studio has put it here as the first tab
    TabsLayer *m_layer {nullptr};
    bool m_onOverview {true};
    int m_pressedTab {-1};
    QHash<QString, QImage> m_thumbs;
    int m_current {0};
    QImage m_image;
    qreal m_zoom {1};
    QPointF m_offset;
    int m_hoverTab {-1};
    qreal m_tabs {0}; ///< how much the tabs show over the picture
    bool m_dropping {false}; ///< pictures are dragged over it
    QNetworkAccessManager *m_net {nullptr};
    int m_fetching {0}; ///< pictures on their way from the web
    QVariantAnimation m_fade;
    QTimer m_offerEnd;
    bool m_pressed {false};
    bool m_panning {false};
    QPoint m_pressAt;
    QPoint m_lastAt;
};

class ReferencesDock : public QDockWidget
{
public:
    explicit ReferencesDock(int number)
        : QDockWidget(i18nc("@title:window pictures to look at while drawing", "References"))
        , m_number(number)
    {
        auto *page = new QWidget(this);
        auto *layout = new QVBoxLayout(page);
        layout->setContentsMargins(KisModernStyle::space2, KisModernStyle::space2, KisModernStyle::space2, KisModernStyle::space2);
        auto *view = new ReferencesView(page, number);
        layout->addWidget(view);
        setWidget(page);
        if (number > 1) {
            // the panel list and Find know one References; a further one comes from dragging a picture out of it
            setProperty("studioSpare", true);
            // Krita's own layout has no other way back to one that holds pictures
            view->changed = [this](bool any) { toggleViewAction()->setVisible(any); };
            view->changed(view->hasPictures());
        }
    }

protected:
    void showEvent(QShowEvent *event) override
    {
        QDockWidget::showEvent(event);
        // deferred: the panels may still be on their way to their places
        if (m_number == 1) QTimer::singleShot(0, this, [this]() { takeBack(); });
    }

private:
    /// Pictures of further panels that no button leads to any more come back here as tabs
    void takeBack()
    {
        auto *window = qobject_cast<KisMainWindow *>(this->window());
        auto *view = static_cast<ReferencesView *>(findChild<QWidget *>(QStringLiteral("SkissaReferencesView")));
        if (!window || !view || !KisConfig(true).readEntry("StudioLayoutActive", true)) return;
        const QStringList buttons = KisConfig(true).readEntry<QStringList>("StudioLayoutPanels", QStringList());
        for (int number = 2; number <= panelCount; number++) {
            QDockWidget *dock = window->dockWidget(panelId(number));
            if (dock && dock->isHidden() && !buttons.contains(panelId(number))) view->takeAll(dock);
        }
    }

    const int m_number;
};

class ReferencesDockFactory : public KoDockFactoryBase
{
public:
    explicit ReferencesDockFactory(int number)
        : m_number(number)
    {
    }

    QString id() const override
    {
        return panelId(m_number);
    }

    QDockWidget *createDockWidget() override
    {
        auto *dock = new ReferencesDock(m_number);
        dock->setObjectName(id());
        return dock;
    }

private:
    const int m_number;

    DockPosition defaultDockPosition() const override
    {
        return DockMinimized;
    }
};
} // namespace

class SkissaReferencesPlugin : public QObject
{
    Q_OBJECT
public:
    SkissaReferencesPlugin(QObject *parent, const QVariantList &)
        : QObject(parent)
    {
        for (int number = 1; number <= panelCount; number++) KoDockRegistry::instance()->add(new ReferencesDockFactory(number));
    }
};

K_PLUGIN_FACTORY_WITH_JSON(SkissaReferencesPluginFactory, "krita_skissareferences.json", registerPlugin<SkissaReferencesPlugin>();)

#include "ReferencesDocker.moc"
