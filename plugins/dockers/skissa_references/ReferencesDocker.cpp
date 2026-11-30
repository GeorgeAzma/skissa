/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <QApplication>
#include <QClipboard>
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
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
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

namespace
{
const QString listKey = QStringLiteral("StudioReferences");
const QString currentKey = QStringLiteral("StudioReferenceCurrent");
constexpr int tabSize = 28;

QColor withAlpha(QColor color, qreal alpha)
{
    color.setAlphaF(alpha);
    return color;
}

/// The pictures to look at: the one shown fills the panel, pans and zooms in it; the tabs of little pictures float over
/// its corner while the pointer is in the panel
class ReferencesView : public QWidget
{
public:
    explicit ReferencesView(QWidget *parent)
        : QWidget(parent)
    {
        m_fade.setEasingCurve(KisModernStyle::motionCurve());
        m_fade.setDuration(KisModernStyle::exitDuration);
        m_fade.setStartValue(1.0);
        m_fade.setEndValue(0.0);
        QObject::connect(&m_fade, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
            m_tabs = value.toReal();
            update();
        });
        setMouseTracking(true);
        setAcceptDrops(true);
        setFocusPolicy(Qt::ClickFocus);
        setMinimumSize(160, 120);
        const KConfigGroup group = KSharedConfig::openConfig()->group(QString());
        Q_FOREACH (const QString &path, group.readEntry(listKey, QStringList())) {
            if (QFileInfo::exists(path)) m_paths << path;
        }
        m_current = qBound(0, group.readEntry(currentKey, 0), qMax(0, m_paths.size() - 1));
        load();
    }

protected:
    QRect tabRect(int index) const
    {
        return QRect(KisModernStyle::space2 + index * (tabSize + KisModernStyle::space1), KisModernStyle::space2, tabSize, tabSize);
    }

    /// Whether the tabs show: always with nothing to look at, else while the pointer is in the panel
    bool tabsShown() const { return !m_paths.isEmpty() && (m_image.isNull() || m_tabs > 0); }

    /// The tab at \p pos, the + after the pictures (m_paths.size()), or -1
    int tabAt(const QPoint &pos) const
    {
        if (!tabsShown()) return -1;
        for (int i = 0; i <= m_paths.size(); i++) {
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
        if (m_paths.isEmpty()) {
            // nothing to look at yet: the whole panel is the place to put pictures, a click or a drop
            const QColor ink = palette().color(QPalette::Text);
            const QRectF area = QRectF(rect()).adjusted(1, 1, -1, -1);
            const bool lit = m_dropping || underMouse();
            painter.setPen(QPen(withAlpha(ink, lit ? 0.35 : 0.18), 1.5, Qt::DashLine, Qt::RoundCap));
            painter.setBrush(withAlpha(ink, m_dropping ? 0.10 : lit ? 0.06 : 0.03));
            painter.drawPath(KisModernStyle::squircle(area, KisModernStyle::cardRadius));
            const QPointF c = area.center();
            const qreal arm = qMin<qreal>(14, qMin(area.width(), area.height()) / 6);
            painter.setPen(QPen(withAlpha(ink, lit ? 0.8 : 0.5), 2, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(c - QPointF(arm, 0), c + QPointF(arm, 0));
            painter.drawLine(c - QPointF(0, arm), c + QPointF(0, arm));
            return;
        }
        if (!m_image.isNull()) {
            painter.save();
            painter.setClipRect(pictureArea());
            painter.setTransform(toPanel());
            painter.drawImage(QPointF(0, 0), m_image);
            painter.restore();
        }
        if (!tabsShown()) return;
        painter.setOpacity(m_image.isNull() ? 1.0 : m_tabs);
        const QColor ink = palette().color(QPalette::Text);
        // over the picture: each tab on a little of the panel's own color, so the + and the ring read on any image
        const QColor back = withAlpha(palette().color(QPalette::Window), m_image.isNull() ? 0.0 : 0.85);
        for (int i = 0; i <= m_paths.size(); i++) {
            const QRectF r = QRectF(tabRect(i)).adjusted(0.5, 0.5, -0.5, -0.5);
            const QPainterPath shape = KisModernStyle::squircle(r, KisModernStyle::cornerRadius);
            painter.setPen(Qt::NoPen);
            painter.setBrush(back);
            painter.drawPath(KisModernStyle::squircle(r.adjusted(-2, -2, 2, 2), KisModernStyle::cornerRadius + 2));
            painter.setBrush(withAlpha(ink, i == m_hoverTab ? 0.14 : 0.06));
            painter.drawPath(shape);
            if (i == m_paths.size()) {
                painter.setPen(QPen(withAlpha(ink, 0.6), 1.5, Qt::SolidLine, Qt::RoundCap));
                painter.drawLine(r.center() - QPointF(5, 0), r.center() + QPointF(5, 0));
                painter.drawLine(r.center() - QPointF(0, 5), r.center() + QPointF(0, 5));
                continue;
            }
            const QImage thumb = m_thumbs.value(m_paths[i]);
            if (!thumb.isNull()) {
                painter.save();
                painter.setClipPath(shape);
                const qreal scale = qMax(r.width() / thumb.width(), r.height() / thumb.height());
                const QSizeF drawn = QSizeF(thumb.size()) * scale;
                painter.drawImage(QRectF(r.center() - QPointF(drawn.width(), drawn.height()) / 2, drawn), thumb);
                painter.restore();
            }
            if (i == m_current) {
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
            if (m_paths.isEmpty()) {
                QToolTip::showText(help->globalPos(), i18nc("@info:tooltip add a reference picture", "Add"), this, rect());
            } else if (at >= 0 && at < m_paths.size()) {
                QToolTip::showText(help->globalPos(), QFileInfo(m_paths[at]).completeBaseName(), this, tabRect(at));
            } else if (at == m_paths.size()) {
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
        return QWidget::event(event);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (m_paths.isEmpty()) {
            if (event->button() == Qt::LeftButton) addFromFiles();
            return;
        }
        const int tab = tabAt(event->pos());
        if (tab >= 0) {
            if (event->button() == Qt::RightButton && tab < m_paths.size()) {
                QMenu menu(this);
                QAction *remove = menu.addAction(i18nc("@action:inmenu a reference picture", "Remove"));
                if (menu.exec(event->globalPos()) == remove) removeAt(tab);
            } else if (event->button() == Qt::LeftButton) {
                if (tab == m_paths.size()) addFromFiles();
                else show(tab);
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
        if (event->mimeData()->hasUrls() || event->mimeData()->hasImage()) {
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

private:
    void save()
    {
        KConfigGroup group = KSharedConfig::openConfig()->group(QString());
        group.writeEntry(listKey, m_paths);
        group.writeEntry(currentKey, m_current);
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
        save();
        load();
    }

    void removeAt(int index)
    {
        const QString path = m_paths.takeAt(index);
        m_thumbs.remove(path);
        // pictures kept only here (pasted or dropped as data) go with their tab
        if (QFileInfo(path).absolutePath() == QDir(folder()).absolutePath()) QFile::remove(path);
        m_current = qBound(0, m_current >= index ? m_current - 1 : m_current, qMax(0, m_paths.size() - 1));
        save();
        load();
    }

    void add(const QStringList &paths)
    {
        if (paths.isEmpty()) return;
        for (const QString &path : paths) {
            if (!m_paths.contains(path)) m_paths << path;
        }
        m_current = m_paths.indexOf(paths.last());
        save();
        load();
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
        add(paths);
        return !paths.isEmpty();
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

    QStringList m_paths;
    QHash<QString, QImage> m_thumbs;
    int m_current {0};
    QImage m_image;
    qreal m_zoom {1};
    QPointF m_offset;
    int m_hoverTab {-1};
    qreal m_tabs {0}; ///< how much the tabs show over the picture
    bool m_dropping {false}; ///< pictures are dragged over it
    QVariantAnimation m_fade;
    bool m_pressed {false};
    bool m_panning {false};
    QPoint m_pressAt;
    QPoint m_lastAt;
};

class ReferencesDock : public QDockWidget
{
public:
    ReferencesDock()
        : QDockWidget(i18nc("@title:window pictures to look at while drawing", "References"))
    {
        auto *page = new QWidget(this);
        auto *layout = new QVBoxLayout(page);
        layout->setContentsMargins(KisModernStyle::space2, KisModernStyle::space2, KisModernStyle::space2, KisModernStyle::space2);
        layout->addWidget(new ReferencesView(page));
        setWidget(page);
    }
};

class ReferencesDockFactory : public KoDockFactoryBase
{
public:
    QString id() const override
    {
        return QStringLiteral("ReferencesDocker");
    }

    QDockWidget *createDockWidget() override
    {
        auto *dock = new ReferencesDock();
        dock->setObjectName(id());
        return dock;
    }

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
        KoDockRegistry::instance()->add(new ReferencesDockFactory());
    }
};

K_PLUGIN_FACTORY_WITH_JSON(SkissaReferencesPluginFactory, "krita_skissareferences.json", registerPlugin<SkissaReferencesPlugin>();)

#include "ReferencesDocker.moc"
