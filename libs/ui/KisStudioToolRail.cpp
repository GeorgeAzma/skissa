/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "widgets/KisPopupCloser.h"
#include "KisStudioToolRail.h"

#include <algorithm>
#include <functional>
#include <KisModernStyle.h>
#include "KisStudioTools.h"
#include "KisSuperellipse.h"

#include <KisSentenceCase.h>

#include "KisStudioBrushEditor.h"

#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDateTime>
#include <QDrag>
#include <QElapsedTimer>
#include <QDragEnterEvent>
#include <QFrame>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QKeyEvent>
#include <QValidator>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtMath>
#include <QWheelEvent>

#include <KoCanvasController.h>
#include <KoToolFactoryBase.h>
#include <KoToolManager.h>
#include <KoToolRegistry.h>
#include <KisResourceModel.h>
#include <kactioncollection.h>
#include <kis_action_registry.h>
#include <klocalizedstring.h>

#include "KisMainWindow.h"
#include "KisModernStyle.h"
#include "KisResourceServerProvider.h"
#include "KisStudioBrushPicker.h"
#include "KisStudioFind.h"
#include "KisStudioGlass.h"
#include "KisStudioBrushMemory.h"
#include "KisStudioItemCard.h"
#include "KisStudioMotion.h"
#include "KisTouchMode.h"
#include "KisView.h"
#include "kis_canvas2.h"
#include "kis_coordinates_converter.h"
#include "kis_image.h"
#include "KisViewManager.h"
#include "kis_paintop_box.h"
#include "canvas/kis_canvas_controller.h"
#include "kis_canvas_resource_provider.h"
#include "KisColorDrop.h"
#include "KisStudioTints.h"
#include "KisStudioPatternDrag.h"
#include "widgets/KisStudioColorField.h"
#include "widgets/KisStudioPopup.h"
#include <QSharedPointer>
#include <KoColorSpaceRegistry.h>
#include "KisSettingsRegistry.h"
#include "KisStudioItems.h"
#include "kis_config.h"
#include "kis_icon_utils.h"
#include "kis_paintop_preset.h"

namespace {

const QString brushToolId = QStringLiteral("KritaShape/KisToolBrush");
/// Not a variant of its own; the multibrush toggle in the top bar switches to it
const QString multiBrushToolId = QStringLiteral("KritaShape/KisToolMultiBrush");

bool isBrushTool(const QString &toolId)
{
    return toolId == brushToolId || toolId == multiBrushToolId;
}

const QString itemsKey = QStringLiteral("StudioRailItems");
const QString hiddenKey = QStringLiteral("StudioHiddenVariants");
const QString slotPrefix = QStringLiteral("slot:");
const QString toolPrefix = QStringLiteral("tool:");
const QString spacePrefix = QStringLiteral("space:");
/// A paint color pinned, as its sRGB hex ("color:#d9377b")
const QString colorPrefix = QStringLiteral("color:");

QColor pinnedColor(const QString &key)
{
    return QColor(key.mid(colorPrefix.size()));
}

/// A pinned color's button: a round drop of paint like the color chip's, with a faint edge so white and black show
QIcon swatchIcon(const QColor &color)
{
    QIcon icon;
    for (qreal ratio : {1.0, 1.5, 2.0}) {
        QPixmap pixmap(QSize(28, 28) * ratio);
        pixmap.setDevicePixelRatio(ratio);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(QPen(QColor(128, 128, 128, 120), 1));
        painter.setBrush(color);
        painter.drawEllipse(QRectF(3.5, 3.5, 21, 21));
        painter.end();
        icon.addPixmap(pixmap);
    }
    return icon;
}
const QString effectsItem = QStringLiteral("action:studio_effects");
/// A brush pinned to the rail, by Find's key for it
const QString brushPrefix = QStringLiteral("brush:");
const QString shapeToolId = QStringLiteral("KritaShape/KisToolSuperellipse");
/// The pinned brushes that take the size and opacity in use instead of keeping their own
/// Set once the effects button has been added to an existing rail, so removing it sticks
const QString effectsOfferedKey = QStringLiteral("StudioRailEffectsOffered");
/// The transform tool's Push (liquify), one tap away
const QString pushItem = QStringLiteral("action:KisToolTransformLiquify");
const QString pushOfferedKey = QStringLiteral("StudioRailPushOffered");
const QString blendSlotBackKey = QStringLiteral("StudioRailBlendSlotBack");

enum class BrushMode {
    None,
    Paint,
    Blend,
    Erase,
};

struct ToolSlot {
    QString id;
    QString title;
    QString icon;
    BrushMode brush;
    QStringList tools; ///< the variants; the first is the default
};

QVector<ToolSlot> toolSlots()
{
    return {
        {QStringLiteral("paint"), i18nc("@info:tooltip tool slot", "Paint"), QStringLiteral("studio_paint"), BrushMode::Paint,
         {brushToolId, QStringLiteral("KritaShape/KisToolDyna"), multiBrushToolId, QStringLiteral("KritaShape/KisToolSmartPatch")}},
        {QStringLiteral("blend"), i18nc("@info:tooltip tool slot", "Blend"), QStringLiteral("studio_blend"), BrushMode::Blend,
         {brushToolId}},
        {QStringLiteral("erase"), i18nc("@info:tooltip tool slot", "Erase"), QStringLiteral("studio_erase"), BrushMode::Erase,
         {brushToolId}},
        {QStringLiteral("select"), i18nc("@info:tooltip tool slot", "Select"), QStringLiteral("studio_select"), BrushMode::None,
         {QStringLiteral("KisToolSelectRectangular"), QStringLiteral("KisToolSelectElliptical"), QStringLiteral("KisToolSelectOutline"),
          // a lasso's clicked corners move, and its lines take new ones where dragged: no curve tool
          QStringLiteral("KisToolSelectContiguous"), QStringLiteral("KisToolSelectSimilar")}},
        {QStringLiteral("move"), i18nc("@info:tooltip tool slot", "Transform"), QStringLiteral("studio_move"), BrushMode::None,
         {QStringLiteral("KritaTransform/KisToolMove"), QStringLiteral("KisToolTransform"), QStringLiteral("KisToolCrop"),
          QStringLiteral("InteractionTool")}},
        {QStringLiteral("fill"), i18nc("@info:tooltip tool slot", "Fill"), QStringLiteral("studio_fill"), BrushMode::None,
         {QStringLiteral("KritaFill/KisToolFill"), QStringLiteral("KritaFill/KisToolGradient"),
          QStringLiteral("KritaShape/KisToolLazyBrush")}},
        {QStringLiteral("shape"), i18nc("@info:tooltip tool slot", "Shape"), QStringLiteral("studio_shape"), BrushMode::None,
         // Line draws straight and bends (Krita's line, polyline and polygon are Line and Shape's Sides); Bezier is the
         // precise vector path
         {QStringLiteral("KritaShape/KisToolSuperellipse"), QStringLiteral("KritaShape/KisToolCurveStroke"), QStringLiteral("KisToolPath"),
          QStringLiteral("PathTool"), QStringLiteral("KritaShape/KisToolKnife")}},
        {QStringLiteral("text"), i18nc("@info:tooltip tool slot", "Text"), QStringLiteral("studio_text"), BrushMode::None,
         {QStringLiteral("SvgTextTool")}},
        {QStringLiteral("guides"), i18nc("@info:tooltip tool slot", "Guides"), QStringLiteral("studio_guides"), BrushMode::None,
         {QStringLiteral("KisAssistantTool")}},
    };
}

/// A smudging brush, for Blend's first use
QString blendingBrush()
{
    KisPaintOpPresetResourceServer *server = KisResourceServerProvider::instance()->paintOpPresetServer();
    KisResourceModel *model = server ? server->resourceModel() : nullptr;
    for (int row = 0; model && row < model->rowCount(); row++) {
        const QString candidate = model->index(row, 0).data(Qt::UserRole + KisAbstractResourceModel::Name).toString();
        if (candidate.contains(QStringLiteral("blend"), Qt::CaseInsensitive)
            || candidate.contains(QStringLiteral("smudge"), Qt::CaseInsensitive)
            || candidate.contains(QStringLiteral("smear"), Qt::CaseInsensitive)) {
            return candidate;
        }
    }
    return QString();
}

QStringList defaultItems()
{
    return {slotPrefix + QStringLiteral("paint"), slotPrefix + QStringLiteral("blend"), slotPrefix + QStringLiteral("erase"),
            spacePrefix, pushItem,
            slotPrefix + QStringLiteral("select"), slotPrefix + QStringLiteral("move"), slotPrefix + QStringLiteral("fill"),
            slotPrefix + QStringLiteral("shape"), slotPrefix + QStringLiteral("text"), slotPrefix + QStringLiteral("guides"),
            effectsItem};
}

/// A widget on the rail that can be dragged along it or off it
class RailItem
{
public:
    virtual ~RailItem() = default;
    std::function<void()> onDrag;

protected:
    /// Pens wobble, so only a clear move counts as a drag
    static bool isDrag(QMouseEvent *event, const QPoint &pressPos)
    {
        return (event->buttons() & Qt::LeftButton)
            && (event->pos() - pressPos).manhattanLength() > KisModernStyle::dragDistance(event);
    }
};

/// A click runs it; a long press or right click shows its card
class RailButton : public QToolButton, public RailItem
{
public:
    explicit RailButton(QWidget *parent)
        : QToolButton(parent)
    {
        setAutoRaise(true);
        setCheckable(true);
        setFixedSize(40, 40);
        setIconSize(QSize(22, 22));
        setFocusPolicy(Qt::NoFocus);
    }

    std::function<void(bool touch)> onCard;
    std::function<void(int steps)> onWheel;
    bool hasVariants {false};
    /// The color the artist gave it, filling its tile; invalid: none
    QColor tint;
    /// a pinned brush changed and not saved, as brush lists mark it
    std::function<bool()> tweaked;
    QPointer<QAction> shortcutAction;
    /// The number key for its place on the rail, shown when it has no key of its own
    std::function<QAction *()> placeAction;

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) {
            m_dragged = false;
            m_pressPos = event->pos();
        }
        QToolButton::mousePressEvent(event);
    }

    // a right click, or a long press via KisTouchMode
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        event->accept();
        const bool touch = QDateTime::currentMSecsSinceEpoch() - qApp->property("longPressAt").toLongLong() < 1000;
        if (onCard) onCard(touch);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!m_dragged && isDrag(event, m_pressPos)) {
            m_dragged = true;
            setDown(false);
            if (onDrag) onDrag();
            return;
        }
        QToolButton::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (m_dragged) {
            m_dragged = false;
            setDown(false);
            event->accept();
            return;
        }
        QToolButton::mouseReleaseEvent(event);
    }

    void wheelEvent(QWheelEvent *event) override
    {
        if (onWheel) {
            if (const int steps = KisModernStyle::wheelSteps(event, this)) onWheel(-steps);
            event->accept();
            return;
        }
        QToolButton::wheelEvent(event);
    }

    void paintEvent(QPaintEvent *event) override
    {
        if (tint.isValid()) {
            // under the icon and the lit state: a tile of the color, light enough that the icon reads on it
            QPainter under(this);
            under.setRenderHint(QPainter::Antialiasing, true);
            QColor fill = tint;
            fill.setAlphaF(isChecked() ? 0.75 : 0.5);
            under.fillPath(KisModernStyle::squircle(QRectF(rect()).adjusted(2, 2, -2, -2), KisModernStyle::tileRadius), fill);
        }
        QToolButton::paintEvent(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        if (tint.isValid() && iconSize().width() >= 28) {
            // a picture (a pinned brush or pattern) covers the tile: its color as a band along its bottom too
            const QRectF picture(QPointF(rect().center()) - QPointF(iconSize().width(), iconSize().height()) / 2 + QPointF(0.5, 0.5), QSizeF(iconSize()));
            KisStudioTints::paintStripe(&painter, picture, KisModernStyle::cornerRadius + 1, tint);
        }
        if (tweaked && tweaked()) {
            painter.setPen(QPen(palette().color(QPalette::Base), 1.5));
            painter.setBrush(palette().color(QPalette::Highlight));
            painter.drawEllipse(QPointF(width() - 7, 7), 3.5, 3.5);
        }
        if (hasVariants) {
            QColor mark = palette().color(QPalette::ButtonText);
            mark.setAlphaF(isChecked() ? 0.8 : 0.4);
            painter.setPen(Qt::NoPen);
            painter.setBrush(mark);
            const QPointF corner(width() - 5, 5);
            painter.drawPolygon(QPolygonF() << corner << corner - QPointF(5, 0) << corner + QPointF(0, 5));
        }
        QAction *keyed = shortcutAction && !shortcutAction->shortcut().isEmpty() ? shortcutAction.data() : (placeAction ? placeAction() : nullptr);
        if (keyed && !keyed->shortcut().isEmpty()) {
            KisStudioShortcuts::paintBadge(painter, rect(), KisStudioShortcuts::cornerBadgeText(keyed->shortcut()), palette());
        }
    }

private:
    QPoint m_pressPos;
    bool m_dragged {false};
};

/// A gap between groups of tools; clicking it names the group below
class SpaceItem : public QWidget, public RailItem
{
public:
    SpaceItem(const QString &name, bool flat, QWidget *parent)
        : QWidget(parent), m_name(name), m_flat(flat)
    {
        setRestingSize();
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::PointingHandCursor);
        setToolTip(name.isEmpty() ? i18nc("@info:tooltip a gap between groups of tools", "Gap\nDouble-click: name\nDrag off: remove")
                                  : name);
    }

    std::function<void(const QString &name)> onRename;

    QFont nameFont() const
    {
        QFont font = this->font();
        font.setPointSizeF(font.pointSizeF() * 0.66);
        font.setWeight(QFont::DemiBold);
        font.setCapitalization(QFont::AllUppercase);
        font.setLetterSpacing(QFont::PercentageSpacing, 104);
        return font;
    }

    /// Whether \p name fits in full; names are never elided
    bool fits(const QString &name) const
    {
        return QFontMetricsF(nameFont()).horizontalAdvance(name.toUpper()) <= width() - 4;
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        QColor ink = palette().color(QPalette::WindowText);
        if (m_editor) {
            QColor field = ink;
            field.setAlphaF(0.1);
            painter.setPen(Qt::NoPen);
            painter.setBrush(field);
            painter.drawPath(KisModernStyle::squircle(QRectF(rect()).adjusted(1, 1, -1, -1), 5));
            return;
        }
        if (m_name.isEmpty()) {
            ink.setAlphaF(underMouse() ? 0.4 : 0.14);
            painter.setPen(QPen(ink, 1));
            // across the rail, whichever way it lies
            if (m_flat) painter.drawLine(QPointF(width() / 2.0, 10), QPointF(width() / 2.0, height() - 10));
            else painter.drawLine(QPointF(10, height() / 2.0), QPointF(width() - 10, height() / 2.0));
            return;
        }
        ink.setAlphaF(underMouse() ? 0.85 : 0.5);
        // a stored name too long to fit: tighten the font, then show as many letters as fit
        QFont font = nameFont();
        QString shown = m_name;
        if (!fits(shown)) {
            font.setLetterSpacing(QFont::PercentageSpacing, 96);
            font.setPointSizeF(font.pointSizeF() * 0.9);
            while (shown.size() > 1 && QFontMetricsF(font).horizontalAdvance(shown.toUpper()) > width() - 4) {
                shown.chop(1);
            }
        }
        painter.setFont(font);
        painter.setPen(ink);
        painter.drawText(rect(), Qt::AlignCenter, shown.trimmed());
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        m_pressPos = event->pos();
        m_dragged = false;
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!m_dragged && isDrag(event, m_pressPos)) {
            m_dragged = true;
            if (onDrag) onDrag();
        }
    }

    void mouseReleaseEvent(QMouseEvent *) override
    {
        m_dragged = false;
    }

    // typing is a double click away, as everywhere
    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton || m_editor) return;
        m_dragged = false;
        startEditing();
    }

private:
    /// Edits the name in place: Return or clicking away keeps it, Escape cancels
    /// As tall as a gap or a name needs across a standing rail; along a lying one, as wide as its name
    void setRestingSize()
    {
        if (!m_flat) {
            setFixedSize(40, m_name.isEmpty() ? 14 : 20);
            return;
        }
        const int named = qCeil(QFontMetricsF(nameFont()).horizontalAdvance(m_name.toUpper())) + 10;
        setFixedSize(m_name.isEmpty() ? 14 : qMax(40, named), 40);
    }

    void startEditing()
    {
        if (m_flat) setFixedSize(qMax(width(), 64), 40);
        else setFixedHeight(20);
        m_editor = new QLineEdit(this);
        m_editor->setFrame(false);
        m_editor->setFont(nameFont());
        m_editor->setAlignment(Qt::AlignCenter);
        m_editor->setAttribute(Qt::WA_TranslucentBackground);
        m_editor->setAutoFillBackground(false);
        QPalette palette = m_editor->palette();
        palette.setColor(QPalette::Base, Qt::transparent);
        m_editor->setPalette(palette);
        m_editor->setTextMargins(0, 0, 0, 0);
        m_editor->setContentsMargins(0, 0, 0, 0);
        m_editor->setGeometry(rect());
        m_editor->setMaxLength(16);
        m_editor->setValidator(new FitValidator(this, m_editor));
        m_editor->setText(fits(m_name) ? m_name : QString());
        m_editor->installEventFilter(this);
        QObject::connect(m_editor, &QLineEdit::editingFinished, this, [this]() { finishEditing(true); });
        m_editor->show();
        m_editor->selectAll();
        m_editor->setFocus(Qt::MouseFocusReason);
        update();
    }

    void finishEditing(bool keep)
    {
        if (!m_editor) return;
        QLineEdit *editor = m_editor;
        m_editor = nullptr;
        const QString name = editor->text().trimmed();
        editor->removeEventFilter(this);
        // the keys go back to the painter, not to whatever Qt picks next
        if (editor->hasFocus()) KisStudioTools::focusCanvas(this);
        editor->hide();
        editor->deleteLater();
        if (!keep || name == m_name) {
            setRestingSize();
            update();
            return;
        }
        // this rebuilds the rail, deleting this item too
        if (onRename) onRename(name);
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_editor && event->type() == QEvent::KeyPress
            && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
            finishEditing(false);
            return true;
        }
        return QWidget::eventFilter(watched, event);
    }

    /// Accepts only names that fit on the rail
    class FitValidator : public QValidator
    {
    public:
        FitValidator(const SpaceItem *item, QObject *parent) : QValidator(parent), m_item(item) {}
        State validate(QString &input, int &) const override
        {
            return m_item->fits(input) ? Acceptable : Invalid;
        }

    private:
        const SpaceItem *m_item;
    };

    QString m_name;
    bool m_flat {false};
    QPointer<QLineEdit> m_editor;
    QPoint m_pressPos;
    bool m_dragged {false};
};

/**
 * The "+" below the panel, which adds anything Find knows. It floats outside
 * the panel so that showing it never shifts the panel's contents.
 */
class PlusButton : public QToolButton
{
public:
    std::function<void()> left;

    explicit PlusButton(QWidget *parent) : QToolButton(parent)
    {
        setFixedSize(30, 30);
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::PointingHandCursor);
        setToolTip(i18nc("@info:tooltip", "Add"));
    }

protected:
    void leaveEvent(QEvent *event) override
    {
        QToolButton::leaveEvent(event);
        if (left) left();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF round = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const QPainterPath shape = KisStudioGlass::paint(painter, this, round, round.width() / 2);
        QColor border = palette().color(QPalette::WindowText);
        border.setAlphaF(0.12);
        KisStudioGlass::paintBorder(painter, this, shape, border);
        QColor ink = palette().color(QPalette::ButtonText);
        ink.setAlphaF(underMouse() ? 0.9 : 0.55);
        QPen pen(ink, 1.6);
        pen.setCapStyle(Qt::RoundCap);
        painter.setPen(pen);
        const QPointF c = QRectF(rect()).center();
        painter.drawLine(c - QPointF(6, 0), c + QPointF(6, 0));
        painter.drawLine(c - QPointF(0, 6), c + QPointF(0, 6));
    }
};

/// A brush's picture as a rounded tile
QIcon pinnedIcon(const QIcon &picture, int side)
{
    const qreal ratio = qApp->devicePixelRatio();
    QPixmap tile(QSize(side, side) * ratio);
    tile.setDevicePixelRatio(ratio);
    tile.fill(Qt::transparent);
    QPainter painter(&tile);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.setClipPath(KisModernStyle::squircle(QRectF(0, 0, side, side), KisModernStyle::cornerRadius + 1));
    picture.paint(&painter, QRect(0, 0, side, side));
    return QIcon(tile);
}

/// Held longer than this, a tool's key picks the tool only while held
constexpr int springHoldMs = 350;

/// Watches the whole application's events through \c filter
class EventWatcher : public QObject
{
public:
    using QObject::QObject;
    std::function<bool(QEvent *)> filter;

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        return filter && filter(event);
    }
};

/// A key that types: no tool key means anything while text is being written
bool typingInto(QWidget *widget)
{
    return qobject_cast<QLineEdit *>(widget) || widget->inherits("QTextEdit") || widget->inherits("QPlainTextEdit")
        || widget->inherits("QAbstractSpinBox") || widget->inherits("QQuickWidget");
}

} // namespace

struct KisStudioToolRail::Private
{
    KisMainWindow *mainWindow {nullptr};
    QVBoxLayout *layout {nullptr};
    QVBoxLayout *itemsLayout {nullptr};
    /// Lying along the top or bottom of the canvas, its tools in a row
    bool flat {false};
    bool missing {false};
    QFrame *indicator {nullptr};
    QPointer<PlusButton> plus;             ///< a child of the canvas area, below the panel
    QTimer *plusHide {nullptr};            ///< delays hiding so the pointer can cross from the panel to the "+"
    bool hovered {false};
    int hoverGap {-1};                     ///< where a press held in the hovered gap inserts a gap, or -1
    QTimer *gapHold {nullptr};             ///< a press between two items, until it counts as held
    int heldGap {-1};
    QPoint heldAt;                         ///< where that press was, global
    int heldReach {0};                     ///< how far it may wobble and still be held

    QHash<QString, ToolSlot> slots;        ///< the built-in slots available in this build, by id
    QHash<QString, QString> currentTool;   ///< slot id -> its current variant
    QSet<QString> hidden;                  ///< variants hidden from their slot's card

    QStringList items;                     ///< the rail's items, in order
    QVector<QWidget *> widgets;            ///< the widgets showing the items
    QVector<int> widgetItem;               ///< for every widget, its index in items
    QHash<QString, QPointer<QAction>> ownActions; ///< hold the shortcuts of items that have no action

    QString activeSlot;
    /// A key held to use a tool for a while: the key, the slot it was pressed in, since when
    int springKey {0};
    QString springFrom;
    QElapsedTimer springHeld;
    /// The rail's number keys, and the one whose press went to the rail, not the canvas
    QVector<QPointer<QAction>> railKeys;
    int eatenKey {0};
    QString brushSlot;                     ///< Paint, Blend or a pinned brush, whichever the current brush belongs to
    bool loadingPreset {false};
    /// Whether the eraser is in use, as chosen (the Erase slot, its key), not as the brush in use says
    bool erasing {false};
    /// setErasing() is turning the eraser switch itself
    bool swappingEraser {false};
    KisStudioToolRail *q {nullptr};

    QAction *eraseAction() const
    {
        return mainWindow->actionCollection()->action(QStringLiteral("erase_action"));
    }

    KisCanvasResourceProvider *resources() const
    {
        return mainWindow->viewManager() ? mainWindow->viewManager()->canvasResourceProvider() : nullptr;
    }

    QString slotWithMode(BrushMode mode) const
    {
        for (auto it = slots.constBegin(); it != slots.constEnd(); ++it) {
            if (it->brush == mode) return it.key();
        }
        return QString();
    }

    QStringList visibleVariants(const QString &slotId) const
    {
        QStringList visible;
        Q_FOREACH (const QString &tool, slots.value(slotId).tools) {
            if (!hidden.contains(tool) && tool != multiBrushToolId) visible << tool;
        }
        if (visible.isEmpty() && !slots.value(slotId).tools.isEmpty()) {
            visible << slots.value(slotId).tools.first();
        }
        return visible;
    }

    QAction *toolAction(const QString &toolId) const
    {
        return mainWindow->actionCollection()->action(toolId);
    }

    /// An action that holds an item's shortcut, saved like any other
    QAction *ownAction(const QString &key, const QString &name, const QString &title, std::function<void()> run,
                       const QKeySequence &defaultKey = QKeySequence())
    {
        QPointer<QAction> &own = ownActions[key];
        if (!own) {
            own = new QAction(title, mainWindow);
            own->setObjectName(name);
            own->setShortcutContext(Qt::WindowShortcut);
            own->setShortcut(defaultKey);
            own->setProperty("defaultShortcuts", QVariant::fromValue(defaultKey.isEmpty() ? QList<QKeySequence>() : QList<QKeySequence>{defaultKey}));
            KisStudioShortcuts::restore(own);
            // a default key someone already gave a command of their own stays theirs: two on one key and neither works
            if (!defaultKey.isEmpty() && own->shortcut() == defaultKey
                && !KisStudioShortcuts::savedShortcutsHave(own->objectName())) {
                Q_FOREACH (QAction *other, KisStudioShortcuts::allActions(mainWindow)) {
                    if (other != own && other->shortcuts().contains(defaultKey) && KisStudioShortcuts::toolsOf(other).isEmpty()) {
                        own->setShortcut(QKeySequence());
                        break;
                    }
                }
            }
            mainWindow->addAction(own);
            QObject::connect(own, &QAction::triggered, mainWindow, std::move(run));
        }
        return own;
    }

    /**
     * The action behind a slot's shortcut: the eraser toggle (E) for Erase, the brush tool (B) for Paint,
     * and for the rest an action of the slot's own, which goes back to the tool it was left on.
     */
    QAction *slotAction(const QString &slotId)
    {
        const BrushMode mode = slots.value(slotId).brush;
        if (mode == BrushMode::Erase) {
            return eraseAction();
        }
        if (mode == BrushMode::Paint) {
            return toolAction(currentTool.value(slotId));
        }
        return ownAction(slotPrefix + slotId, QStringLiteral("studio_slot_") + slotId, slots.value(slotId).title,
                         [this, slotId]() { q->activateSlot(slotId); }, QKeySequence());
    }

    /// The action whose shortcut a button shows and the card edits
    QAction *shortcutActionFor(const QString &key)
    {
        if (key.startsWith(slotPrefix)) {
            return slotAction(key.mid(slotPrefix.size()));
        }
        KisStudioFind::Item item;
        if (key.startsWith(brushPrefix)) {
            if (mainWindow->studioFind()) mainWindow->studioFind()->item(key, &item);
            return ownAction(key, QStringLiteral("studio_item_") + key, item.title.isEmpty() ? key : item.title,
                             [this, key]() { q->activatePin(key); });
        }
        if (mainWindow->studioFind() && mainWindow->studioFind()->item(key, &item) && item.action) {
            return item.action;
        }
        // items with no action of their own: brushes, blend modes and the like
        return ownAction(key, QStringLiteral("studio_item_") + key, item.title.isEmpty() ? key : item.title, [this, key]() {
            if (mainWindow->studioFind()) mainWindow->studioFind()->run(key);
        });
    }

    RailButton *buttonAt(int widget) const
    {
        return dynamic_cast<RailButton *>(widgets.value(widget));
    }
};

bool KisStudioToolRail::isOwnController(KisMainWindow *mainWindow, KoCanvasController *controller)
{
    KisView *active = mainWindow->activeView();
    if (!controller || !active) return true;
    return static_cast<KoCanvasController *>(active->canvasController()) == controller;
}

QString KisStudioToolRail::toolName(KoToolFactoryBase *factory)
{
    // the name painters know it by
    if (factory->id() == QLatin1String("KisToolSelectOutline")) return i18nc("the freehand selection tool", "Lasso");
    // the action's text is a short name, the tooltip may be a sentence
    QString name;
    if (KisActionRegistry::instance()->hasAction(factory->id())) {
        name = KisActionRegistry::instance()->getActionProperty(factory->id(), QStringLiteral("text"));
    }
    if (name.isEmpty()) {
        name = factory->toolTip();
    }
    name.remove(QLatin1Char('&'));
    if (name.endsWith(QStringLiteral(" Tool"))) {
        name.chop(5);
    }
    return KisSentenceCase::of(name);
}

KisStudioToolRail::KisStudioToolRail(KisMainWindow *mainWindow, QWidget *parent)
    : QWidget(parent)
    , d(new Private)
{
    d->mainWindow = mainWindow;
    // the window gives its actions the new theme's icons after the palette changes: what the rail took from them,
    // and from Find, is taken again then
    connect(mainWindow, &KisMainWindow::themeChanged, this, [this]() { QTimer::singleShot(0, this, &KisStudioToolRail::rebuild); });
    setAcceptDrops(true);
    setMouseTracking(true);
    KisPopupCloser::markDragSource(this);

    d->layout = new QVBoxLayout(this);
    d->layout->setContentsMargins(KisModernStyle::space1, KisModernStyle::space1, KisModernStyle::space1, KisModernStyle::space1);
    d->layout->setSpacing(KisModernStyle::space1);
    d->itemsLayout = new QVBoxLayout();
    d->itemsLayout->setContentsMargins(0, 0, 0, 0);
    // leave room to click between two items, which adds a gap
    d->itemsLayout->setSpacing(KisModernStyle::space1);
    d->layout->addLayout(d->itemsLayout);

    d->plus = new PlusButton(this);
    d->plus->hide();
    d->plusHide = new QTimer(this);
    d->plusHide->setSingleShot(true);
    d->plusHide->setInterval(300);
    connect(d->plusHide, &QTimer::timeout, this, &KisStudioToolRail::updatePlus);
    connect(KisTouchMode::instance(), &KisTouchMode::changed, this, &KisStudioToolRail::updatePlus);
    d->plus->left = [this]() { d->plusHide->start(); };
    d->gapHold = new QTimer(this);
    d->gapHold->setSingleShot(true);
    connect(d->gapHold, &QTimer::timeout, this, [this]() {
        // still held where it was pressed: not let go, nor the rail dragged away
        if (KisModernStyle::pointerHeld() && (QCursor::pos() - d->heldAt).manhattanLength() <= d->heldReach) {
            insertGap(d->heldGap);
        }
    });
    // the number keys pick the rail's buttons in order, whatever they hold
    for (int n = 1; n <= 9; n++) {
        const QString name = QStringLiteral("studio_rail_%1").arg(n);
        QAction *action = mainWindow->actionCollection()->action(name);
        if (!action) {
            action = new QAction(i18nc("@action a button on the tools rail, by its place", "Tool %1", n), mainWindow);
            action->setObjectName(name);
            action->setShortcut(QKeySequence(Qt::Key_0 + n));
            KisStudioShortcuts::restore(action);
            mainWindow->actionCollection()->addAction(name, action);
            mainWindow->addAction(action);
        }
        d->railKeys << action;
        connect(action, &QAction::triggered, this, [this, n]() { pickButton(n); });
    }

    // A tool's key held picks it only while held: let go, the tool before comes back. A tap switches as before.
    // The rail's number keys go before the canvas's own (1 to 6 zoom and turn it in Krita).
    auto *springs = new EventWatcher(this);
    springs->filter = [this](QEvent *event) {
        if (event->type() != QEvent::ShortcutOverride && event->type() != QEvent::KeyRelease) return false;
        auto *key = static_cast<QKeyEvent *>(event);
        const bool plain = !(key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier));
        if (event->type() == QEvent::ShortcutOverride) {
            // held, the key repeats: the tool is picked once
            if (key->isAutoRepeat()) {
                const bool ours = key->key() == d->springKey && isVisible() && (d->activeSlot != d->springFrom || key->key() == d->eatenKey);
                if (ours) key->accept();
                return ours;
            }
            QWidget *focus = QApplication::focusWidget();
            if (!isVisible() || (focus && typingInto(focus))) return false;
            if (plain) {
                d->springKey = key->key();
                d->springFrom = d->activeSlot;
                d->springHeld.start();
            }
            const QKeySequence pressed(int(key->modifiers() & ~Qt::KeypadModifier) | key->key());
            for (const QPointer<QAction> &action : qAsConst(d->railKeys)) {
                if (!action || action->shortcut() != pressed) continue;
                key->accept();
                d->eatenKey = key->key();
                action->trigger();
                return true;
            }
            return false;
        }
        if (key->isAutoRepeat()) return key->key() == d->eatenKey;
        const bool eaten = key->key() == d->eatenKey;
        if (eaten) d->eatenKey = 0;
        if (key->key() != d->springKey) return eaten;
        d->springKey = 0;
        const QString back = d->springFrom;
        if (d->springHeld.elapsed() < springHoldMs || back.isEmpty() || back == d->activeSlot) return eaten;
        if (back.startsWith(brushPrefix)) activatePin(back);
        else activateSlot(back);
        return eaten;
    };
    qApp->installEventFilter(springs);

    connect(d->plus, &QToolButton::clicked, this, [this]() {
        if (KisStudioFind *find = d->mainWindow->studioFind()) {
            find->pick(i18nc("@info:placeholder", "Add to the tools"), [this](const QString &key) { addItem(key); });
        }
    });

    d->indicator = new QFrame(this);
    d->indicator->setAutoFillBackground(true);
    d->indicator->setBackgroundRole(QPalette::Highlight);
    d->indicator->hide();

    KisConfig cfg(true);
    Q_FOREACH (const ToolSlot &slot, toolSlots()) {
        // keep only the variants available in this build
        ToolSlot available = slot;
        available.tools.clear();
        Q_FOREACH (const QString &tool, slot.tools) {
            if (KoToolRegistry::instance()->value(tool)) {
                available.tools << tool;
            }
        }
        if (available.tools.isEmpty()) {
            continue;
        }
        d->slots.insert(slot.id, available);
        const QString remembered = cfg.readEntry<QString>(QStringLiteral("StudioToolSlot_") + slot.id, available.tools.first());
        d->currentTool.insert(slot.id, available.tools.contains(remembered) && remembered != multiBrushToolId ? remembered : available.tools.first());
    }

    const QStringList hidden = cfg.readEntry<QStringList>(hiddenKey, QStringList());
    d->hidden = QSet<QString>(hidden.begin(), hidden.end());
    d->items = cfg.readEntry<QStringList>(itemsKey, defaultItems());
    // the blending brush a first start used to pin goes back to being the Blend slot, once
    if (!cfg.readEntry<bool>(blendSlotBackKey, false)) {
        KisConfig writable(false);
        const QString pinned = brushPrefix + blendingBrush();
        const int at = d->items.indexOf(pinned);
        if (at >= 0 && !d->items.contains(slotPrefix + QStringLiteral("blend"))) {
            d->items[at] = slotPrefix + QStringLiteral("blend");
            writable.writeEntry(itemsKey, d->items);
        }
        writable.writeEntry(blendSlotBackKey, true);
    }
    // add the effects button only once, so removing it sticks
    if (!cfg.readEntry<bool>(effectsOfferedKey, false)) {
        KisConfig writable(false);
        if (!d->items.contains(effectsItem)) {
            d->items << effectsItem;
            writable.writeEntry(itemsKey, d->items);
        }
        writable.writeEntry(effectsOfferedKey, true);
    }
    // and Push first among the tools, once
    if (!cfg.readEntry<bool>(pushOfferedKey, false)) {
        KisConfig writable(false);
        if (!d->items.contains(pushItem)) {
            int at = 0;
            while (at < d->items.size() && !d->items[at].startsWith(spacePrefix)) at++;
            d->items.insert(at < d->items.size() ? at + 1 : 0, pushItem);
            writable.writeEntry(itemsKey, d->items);
        }
        writable.writeEntry(pushOfferedKey, true);
    }
    d->q = this;
    // every slot's key works, on the rail or not (T for Transform, F for Fill: their tools lost their own)
    for (auto it = d->slots.constBegin(); it != d->slots.constEnd(); ++it) d->slotAction(it.key());

    // the shape tool's look lights the shape pinned with it
    connect(KisSuperellipse::Watch::instance(), &KisSuperellipse::Watch::changed, this, &KisStudioToolRail::updateActiveSlot);

    // an undo or redo of the rail's items
    connect(KisSettingsRegistry::instance(), &KisSettingsRegistry::valueChanged, this, [this](const QString &id) {
        // colors given or taken back
        if (id == KisStudioTints::settingId()) {
            rebuild();
            updateActiveSlot();
            return;
        }
        if (id != itemsKey) return;
        const QStringList items = KisConfig(true).readEntry<QStringList>(itemsKey, defaultItems());
        if (items == d->items) return;
        d->items = items;
        rebuild();
        updateActiveSlot();
    });

    if (KoToolManager *tools = KisStudioTools::manager(d->mainWindow)) {
        connect(tools, &KoToolManager::changedTool, this, [this](KoCanvasController *controller) {
            if (isOwnController(d->mainWindow, controller)) updateActiveSlot();
        });
    }
    if (QAction *erase = d->eraseAction()) {
        d->erasing = erase->isChecked();
        connect(erase, &QAction::toggled, this, &KisStudioToolRail::updateActiveSlot);
        // its key: into or out of erasing, with each side's brush
        connect(erase, &QAction::triggered, this, [this](bool on) { setErasing(on); });
        // a brush picked brings its own erasing with it (Krita's): the eraser keeps erasing, Paint keeps painting
        QPointer<QAction> action = erase;
        connect(erase, &QAction::toggled, this, [this, action](bool on) {
            if (d->swappingEraser || on == d->erasing) return;
            QTimer::singleShot(0, this, [this, action]() {
                if (action && action->isChecked() != d->erasing) action->setChecked(d->erasing);
            });
        });
    }
    // the brush tool's key (B) while erasing: the brush tool is in use already, so it is back to painting
    if (QAction *brush = d->toolAction(brushToolId)) {
        connect(brush, &QAction::triggered, this, [this]() {
            if (!d->erasing) return;
            QAction *erase = d->eraseAction();
            if (erase && erase->isChecked()) erase->setChecked(false);
            setErasing(false);
        });
    }
    if (KisCanvasResourceProvider *resources = d->resources()) {
        connect(resources, &KisCanvasResourceProvider::sigPaintOpPresetChanged, this, &KisStudioToolRail::rememberPreset);
    }

    // the current brush decides between Paint and Blend, see rememberPreset()
    d->brushSlot = d->slotWithMode(BrushMode::Paint);
    rebuild();
    rememberPreset();
    updateActiveSlot();
}

KisStudioToolRail::~KisStudioToolRail()
{
    // not a child of the rail, see updatePlus()
    delete d->plus;
}

void KisStudioToolRail::addBottomWidget(QWidget *widget)
{
    widget->setParent(this);
    d->layout->addWidget(widget, 0, Qt::AlignCenter);
}

void KisStudioToolRail::setFlat(bool flat)
{
    if (d->flat == flat) return;
    d->flat = flat;
    const QBoxLayout::Direction direction = flat ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom;
    d->layout->setDirection(direction);
    d->itemsLayout->setDirection(direction);
    rebuild();
    // its new size at once (Qt shows new buttons only later): the rail being dragged places itself by it
    for (QWidget *widget : qAsConst(d->widgets)) widget->show();
    d->layout->activate();
    adjustSize();
    updatePlus();
}

bool KisStudioToolRail::isFlat() const
{
    return d->flat;
}

void KisStudioToolRail::refresh()
{
    rebuild();
    updateActiveSlot();
}

bool KisStudioToolRail::hasMissingItems() const
{
    return d->missing;
}

void KisStudioToolRail::addItem(const QString &key)
{
    QString item = key;
    // a tool of a slot that isn't on the rail comes back as that slot, with its variants, the tool picked in it
    if (key.startsWith(toolPrefix)) {
        const QString toolId = key.mid(toolPrefix.size());
        Q_FOREACH (const ToolSlot &slot, toolSlots()) {
            if (!d->slots.value(slot.id).tools.contains(toolId)) continue;
            if (!d->items.contains(slotPrefix + slot.id) && d->slots.value(slot.id).tools.size() > 1) {
                item = slotPrefix + slot.id;
                d->currentTool.insert(slot.id, toolId);
            }
            break;
        }
    }
    if (!d->items.contains(item)) {
        setItems(d->items + QStringList{item});
    }
}

void KisStudioToolRail::bringBack(const QString &toolId)
{
    bool reachable = d->items.contains(toolPrefix + toolId);
    bool inSlot = false;
    for (auto it = d->slots.constBegin(); it != d->slots.constEnd(); ++it) {
        if (!it->tools.contains(toolId)) continue;
        inSlot = true;
        reachable = reachable || d->items.contains(slotPrefix + it.key());
    }
    if (!inSlot) return;
    if (d->hidden.remove(toolId)) {
        KisSettingsRegistry::writeLater(hiddenKey, QStringList(d->hidden.values()));
        if (reachable) {
            rebuild();
            updateActiveSlot();
        }
    }
    if (!reachable) addItem(toolPrefix + toolId);
}

QVector<KisStudioToolRail::SlotEntry> KisStudioToolRail::slotEntries() const
{
    QVector<SlotEntry> entries;
    Q_FOREACH (const ToolSlot &slot, toolSlots()) {
        if (d->slots.contains(slot.id)) entries.append({slot.id, slot.title, KisIconUtils::loadIcon(slot.icon)});
    }
    return entries;
}

void KisStudioToolRail::pickSlot(const QString &slotId)
{
    if (!d->slots.contains(slotId)) return;
    const QString toolId = d->currentTool.value(slotId);
    if (d->hidden.remove(toolId)) KisSettingsRegistry::writeLater(hiddenKey, QStringList(d->hidden.values()));
    if (!d->items.contains(slotPrefix + slotId)) {
        setItems(d->items + QStringList{slotPrefix + slotId});
    } else {
        rebuild();
    }
    activateTool(slotId, toolId);
}

bool KisStudioToolRail::hasItem(const QString &key) const
{
    return d->items.contains(key);
}

void KisStudioToolRail::removeItem(const QString &key)
{
    QStringList items = d->items;
    items.removeAll(key);
    setItems(items);
}

void KisStudioItems::pinColors(const QVector<QColor> &colors)
{
    constexpr int most = 12;
    QStringList items;
    int place = -1;
    for (const QString &item : KisConfig(true).readEntry<QStringList>(itemsKey, defaultItems())) {
        if (!item.startsWith(colorPrefix)) items << item;
        else if (place < 0) place = items.size();
    }
    if (place < 0) place = items.size();
    const int count = qMin(int(colors.size()), most);
    for (int i = 0; i < count; i++) {
        const QString item = colorPrefix + colors[i * colors.size() / count].name();
        if (!items.contains(item)) items.insert(place++, item);
    }
    KisSettingsRegistry::writeItems(itemsKey, items);
}

void KisStudioToolRail::setItems(const QStringList &items)
{
    // gaps may repeat; every other item appears only once
    QStringList unique;
    Q_FOREACH (const QString &item, items) {
        if (item.startsWith(spacePrefix) || !unique.contains(item)) unique << item;
    }
    d->items = unique;
    KisSettingsRegistry::writeItems(itemsKey, d->items);
    rebuild();
    updateActiveSlot();
}

void KisStudioToolRail::updatePlus()
{
    if (!d->plus) {
        return;
    }
    // place it below the panel, in the area the panel floats over
    QWidget *panel = parentWidget();
    QWidget *area = panel ? panel->parentWidget() : nullptr;
    if (area && d->plus->parentWidget() != area) {
        d->plus->setParent(area);
    }
    // show it while the panel or the "+" is hovered, and always when the rail is empty or in touch mode (no hover)
    const bool show = area && isVisible() && (d->widgets.isEmpty() || d->hovered || d->plus->underMouse() || KisTouchMode::isActive());
    if (show) {
        if (d->flat) d->plus->move(panel->geometry().right() + 6, panel->geometry().center().y() - d->plus->height() / 2);
        else d->plus->move(panel->geometry().center().x() - d->plus->width() / 2, panel->geometry().bottom() + 6);
        d->plus->raise();
        KisStudioMotion::showFaded(d->plus);
    } else if (!isVisible()) {
        d->plus->hide();
    } else {
        KisStudioMotion::hideFaded(d->plus);
    }
}

void KisStudioToolRail::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updatePlus();
}

void KisStudioToolRail::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (parentWidget()) parentWidget()->installEventFilter(this);
    updatePlus();
}

void KisStudioToolRail::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    updatePlus();
}

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
void KisStudioToolRail::enterEvent(QEnterEvent *event)
#else
void KisStudioToolRail::enterEvent(QEvent *event)
#endif
{
    d->hovered = true;
    d->plusHide->stop();
    updatePlus();
    QWidget::enterEvent(event);
}

void KisStudioToolRail::leaveEvent(QEvent *event)
{
    d->hovered = false;
    clearGap();
    // delayed, so the pointer can reach the "+"
    d->plusHide->start();
    QWidget::leaveEvent(event);
}

void KisStudioToolRail::clearGap()
{
    d->hoverGap = -1;
    d->indicator->hide();
    unsetCursor();
    setToolTip(QString());
}

bool KisStudioToolRail::eventFilter(QObject *watched, QEvent *event)
{
    // moving from a gap onto an item sends the rail no move or leave event
    if (event->type() == QEvent::Enter && d->hoverGap >= 0) {
        clearGap();
    }
    // the panel holding the rail was moved or resized: the "+" below it follows
    if (watched == parentWidget() && (event->type() == QEvent::Move || event->type() == QEvent::Resize)) {
        updatePlus();
    }
    return QWidget::eventFilter(watched, event);
}

int KisStudioToolRail::gapAt(const QPoint &pos) const
{
    // returns the index of the item after the gap, along the rail
    const int y = d->flat ? pos.x() : pos.y();
    for (int w = 1; w < d->widgets.size(); w++) {
        const QRect before = d->widgets[w - 1]->geometry();
        const QRect after = d->widgets[w]->geometry();
        const int top = d->flat ? before.right() : before.bottom();
        const int bottom = d->flat ? after.left() : after.top();
        if (y > top - 1 && y < bottom + 1) {
            return d->widgetItem[w];
        }
    }
    return -1;
}

void KisStudioToolRail::showIndicator(int itemIndex, int thickness)
{
    auto end = [this](const QRect &r) { return d->flat ? r.right() : r.bottom(); };
    auto start = [this](const QRect &r) { return d->flat ? r.left() : r.top(); };
    int y = d->widgets.isEmpty() ? 6 : end(d->widgets.last()->geometry()) + 2;
    for (int w = 0; w < d->widgets.size(); w++) {
        if (d->widgetItem[w] >= itemIndex) {
            y = start(d->widgets[w]->geometry()) - 3;
            break;
        }
    }
    if (d->flat) d->indicator->setGeometry(y - thickness / 2, 8, thickness, height() - 16);
    else d->indicator->setGeometry(8, y - thickness / 2, width() - 16, thickness);
    d->indicator->show();
    d->indicator->raise();
}

void KisStudioToolRail::mouseMoveEvent(QMouseEvent *event)
{
    // a press held between two items inserts a gap there
    const int gap = gapAt(event->pos());
    if (gap >= 0) {
        d->hoverGap = gap;
        showIndicator(gap, 1);
        setToolTip(i18nc("@info:tooltip a press held between two tools", "Hold: add gap"));
    } else {
        clearGap();
    }
    QWidget::mouseMoveEvent(event);
}

void KisStudioToolRail::mousePressEvent(QMouseEvent *event)
{
    // a plain press there still grabs the rail (it goes on to the rail's panel); only one held still adds a gap
    if (event->button() == Qt::LeftButton && d->hoverGap >= 0) {
        d->heldGap = d->hoverGap;
        d->heldAt = event->globalPos();
        d->heldReach = KisModernStyle::dragDistance(event);
        d->gapHold->start(KisModernStyle::holdInterval());
    }
    QWidget::mousePressEvent(event);
}

void KisStudioToolRail::insertGap(int index)
{
    if (index < 0 || index > d->items.size()) return;
    QStringList items = d->items;
    items.insert(index, spacePrefix);
    clearGap();
    setItems(items);
}

void KisStudioToolRail::startDrag(int index, const QPixmap &pixmap)
{
    const QString dragged = d->items.value(index);
    // owned by the application: the rail can be rebuilt while it runs, which deletes its buttons
    auto *drag = new QDrag(qApp);
    auto *mime = new QMimeData();
    mime->setData(KisStudioShortcuts::itemMimeType(), dragged.toUtf8());
    // the index too, to tell several gaps apart
    mime->setData(QStringLiteral("application/x-krita-studio-rail-index"), QByteArray::number(index));
    // a pinned color is paint too: dropped on the image it fills, as a swatch does
    const bool color = dragged.startsWith(colorPrefix);
    if (color) mime->setColorData(pinnedColor(dragged));
    drag->setMimeData(mime);
    if (!pixmap.isNull()) {
        drag->setPixmap(pixmap);
    }
    // dropping it off the rail removes it, unless the drag was cancelled with Esc (or a color was dropped as paint)
    if (color) drag->setHotSpot(QPoint(pixmap.width(), pixmap.height()) / (2 * pixmap.devicePixelRatio()));
    const Qt::DropAction done = drag->exec(color ? Qt::MoveAction | Qt::CopyAction : Qt::MoveAction, Qt::MoveAction);
    drag->deleteLater();
    // a color stays only where it was put to use, the picture (it filled there) or the rail (it moved); dropped
    // anywhere else, a panel taking colors among them, it goes
    bool goes = done == Qt::IgnoreAction;
    if (color && !KisModernStyle::pointerHeld()) {
        const QPoint at = QCursor::pos();
        // on the picture itself: the canvas widget spans the window, under the panels and around the image
        bool onPicture = false;
        KisView *view = d->mainWindow->activeView();
        KisCanvas2 *canvas = view ? view->canvasBase() : nullptr;
        QWidget *canvasWidget = canvas ? canvas->canvasWidget() : nullptr;
        QWidget *under = QApplication::widgetAt(at);
        if (canvasWidget && canvasWidget->isVisible() && under && (under == canvasWidget || canvasWidget->isAncestorOf(under))) {
            const QPointF pixel = canvas->coordinatesConverter()->widgetToImage(QPointF(canvasWidget->mapFromGlobal(at)));
            onPicture = canvas->image() && QRectF(canvas->image()->bounds()).contains(pixel);
        }
        const bool onRail = rect().contains(mapFromGlobal(at));
        goes = !onPicture && !onRail;
    }
    if (goes && !KisModernStyle::pointerHeld()) {
        QStringList items = d->items;
        if (index < items.size() && items[index] == dragged) {
            items.removeAt(index);
        }
        QTimer::singleShot(0, this, [this, items]() { setItems(items); });
    }
}

void KisStudioToolRail::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    // icons are drawn for the theme they were loaded in: a new theme loads them again
    if ((event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange) && !m_rebuildingForTheme) {
        m_rebuildingForTheme = true;
        QTimer::singleShot(0, this, [this]() {
            m_rebuildingForTheme = false;
            rebuild();
        });
    }
}

void KisStudioToolRail::rebuild()
{
    while (QLayoutItem *item = d->itemsLayout->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
    d->widgets.clear();
    d->widgetItem.clear();

    // drop the shortcut actions of items no longer on the rail; a slot's stays, its key working off the rail too
    for (auto it = d->ownActions.begin(); it != d->ownActions.end();) {
        const bool used = d->items.contains(it.key()) || it.key().startsWith(slotPrefix);
        if (!used && it.value()) {
            it.value()->deleteLater();
        }
        it = used ? std::next(it) : d->ownActions.erase(it);
    }

    KisStudioFind *find = d->mainWindow->studioFind();
    d->missing = false;
    for (int i = 0; i < d->items.size(); i++) {
        const QString key = d->items[i];
        const int index = i;

        if (key.startsWith(spacePrefix)) {
            auto *space = new SpaceItem(key.mid(spacePrefix.size()), d->flat, this);
            space->onRename = [this, index](const QString &name) {
                QStringList items = d->items;
                if (index < items.size()) items[index] = spacePrefix + name;
                QTimer::singleShot(0, this, [this, items]() { setItems(items); });
            };
            space->onDrag = [this, index]() { startDrag(index, QPixmap()); };
            space->installEventFilter(this);
            d->itemsLayout->addWidget(space, 0, Qt::AlignCenter);
            d->widgets << space;
            d->widgetItem << i;
            continue;
        }

        QIcon icon;
        QString title;
        bool variants = false;
        if (key.startsWith(slotPrefix)) {
            const QString slotId = key.mid(slotPrefix.size());
            if (!d->slots.contains(slotId)) {
                d->missing = true;
                continue;
            }
            icon = KisIconUtils::loadIcon(d->slots[slotId].icon);
            title = d->slots[slotId].title;
            variants = d->visibleVariants(slotId).size() > 1;
        } else if (key.startsWith(colorPrefix)) {
            const QColor color = pinnedColor(key);
            if (!color.isValid()) {
                d->missing = true;
                continue;
            }
            icon = swatchIcon(color);
            title = color.name().toUpper();
        } else {
            KisStudioFind::Item item;
            if (!find || !find->item(key, &item)) {
                d->missing = true;
                continue;
            }
            icon = item.icon.isNull() ? KisIconUtils::loadIcon(QStringLiteral("studio_more")) : item.icon;
            title = item.title;
        }
        // pictures of their own (a brush stroke, a pattern, a gradient) show larger
        const bool pinned = key.startsWith(brushPrefix) || key.startsWith(QLatin1String("pattern:")) || key.startsWith(QLatin1String("gradient:"));
        if (pinned) {
            icon = pinnedIcon(icon, 28);
        }

        auto *button = new RailButton(this);
        button->tint = KisStudioTints::of(key);
        if (key.startsWith(brushPrefix)) {
            const QString name = key.mid(brushPrefix.size());
            button->tweaked = [name]() {
                KisPaintOpPresetResourceServer *server = KisResourceServerProvider::instance()->paintOpPresetServer();
                KisPaintOpPresetSP preset = server ? server->resource(QString(), QString(), name) : KisPaintOpPresetSP();
                return preset && preset->isDirty();
            };
        }
        if (pinned || key.startsWith(colorPrefix)) {
            button->setIconSize(QSize(28, 28));
        }
        // a color, pattern or gradient is picked, not a place to be in: it never stays lit
        if (key.startsWith(colorPrefix) || key.startsWith(QLatin1String("pattern:")) || key.startsWith(QLatin1String("gradient:"))) button->setCheckable(false);
        button->setIcon(icon);
        button->setAccessibleName(title);
        button->hasVariants = variants;
        button->shortcutAction = d->shortcutActionFor(key);
        if (key.startsWith(QLatin1String("action:")) && button->shortcutAction) {
            // a command whose picture tells its state (record and pause) changes on the rail with it
            QPointer<QAction> action = button->shortcutAction;
            connect(action, &QAction::changed, button, [button, action]() {
                if (action && !action->icon().isNull()) button->setIcon(action->icon());
            });
        }
        const int place = int(std::count_if(d->widgets.begin(), d->widgets.end(), [](QWidget *w) { return dynamic_cast<RailButton *>(w); })) + 1;
        button->placeAction = [this, place]() { return place <= d->railKeys.size() ? d->railKeys[place - 1].data() : nullptr; };
        button->onCard = [this, index](bool touch) { showCard(index, touch); };
        button->onDrag = [this, index, icon]() { startDrag(index, icon.pixmap(32, 32)); };
        connect(button, &QToolButton::clicked, this, [this, index]() { runItem(index); });
        if (variants) {
            // scrolling steps through the variants
            const QString slotId = key.mid(slotPrefix.size());
            button->onWheel = [this, slotId](int steps) {
                const QStringList visible = d->visibleVariants(slotId);
                const int at = qMax(0, visible.indexOf(d->currentTool.value(slotId)));
                const int next = ((at + steps) % visible.size() + visible.size()) % visible.size();
                activateTool(slotId, visible[next]);
            };
        }
        button->installEventFilter(this);
        d->itemsLayout->addWidget(button, 0, Qt::AlignCenter);
        d->widgets << button;
        d->widgetItem << i;
    }
    // a number key shows the picture of the button it picks (on the Keys page and in Find)
    int place = 0;
    for (QWidget *widget : qAsConst(d->widgets)) {
        auto *button = dynamic_cast<RailButton *>(widget);
        if (!button || place >= d->railKeys.size()) continue;
        if (QAction *key = d->railKeys[place++]) key->setIcon(button->icon());
    }
    for (; place < d->railKeys.size(); place++) {
        if (QAction *key = d->railKeys[place]) key->setIcon(QIcon());
    }
    updatePlus();
}

void KisStudioToolRail::pickButton(int n)
{
    int seen = 0;
    for (int w = 0; w < d->widgets.size(); w++) {
        auto *button = dynamic_cast<RailButton *>(d->widgets[w]);
        if (!button || ++seen != n) continue;
        // already in use: a key held or pressed again changes nothing (a click would open its settings)
        if (!button->isChecked()) runItem(d->widgetItem[w]);
        return;
    }
}

void KisStudioToolRail::runItem(int index)
{
    const QString key = d->items.value(index);
    if (key.startsWith(slotPrefix)) {
        const QString slotId = key.mid(slotPrefix.size());
        const BrushMode brush = d->slots.value(slotId).brush;
        if (slotId == d->activeSlot && brush != BrushMode::None) {
            // clicking the active brush slot again opens the brush's settings
            const int widgetIndex = d->widgetItem.indexOf(index);
            KisStudioBrushEditor::toggle(d->mainWindow, widgetIndex >= 0 ? d->widgets[widgetIndex] : nullptr, Qt::RightEdge);
            updateActiveSlot();
        } else if (slotId == d->activeSlot && d->visibleVariants(slotId).size() > 1) {
            // clicking another active slot again shows its variants
            showCard(index);
            updateActiveSlot();
        } else {
            activateSlot(slotId);
        }
        return;
    }
    if (key.startsWith(brushPrefix)) {
        if (key == d->activeSlot) {
            const int widgetIndex = d->widgetItem.indexOf(index);
            KisStudioBrushEditor::toggle(d->mainWindow, widgetIndex >= 0 ? d->widgets[widgetIndex] : nullptr, Qt::RightEdge);
            updateActiveSlot();
        } else {
            activatePin(key);
        }
        return;
    }
    if (key.startsWith(colorPrefix)) {
        KisCanvasResourceProvider *resources = d->resources();
        if (resources) resources->setFGColor(KoColor(pinnedColor(key), KoColorSpaceRegistry::instance()->rgb8()));
        return;
    }
    if (key.startsWith(toolPrefix)) {
        KisStudioTools::switchTo(key.mid(toolPrefix.size()));
    } else if (KisStudioFind *find = d->mainWindow->studioFind()) {
        find->run(key);
    }
    updateActiveSlot();
}

void KisStudioToolRail::showCard(int index, bool touch)
{
    const int widgetIndex = d->widgetItem.indexOf(index);
    if (widgetIndex < 0) {
        return;
    }
    QWidget *anchor = d->widgets[widgetIndex];
    const QString key = d->items.value(index);
    KisStudioItemCard *card = nullptr;

    // a pinned color: its picker, the pin taking the color chosen (dragged off the rail, it goes)
    if (key.startsWith(colorPrefix)) {
        // the rail's own child, so remaking its buttons leaves it (and its open picker) alone
        auto *field = new KisStudioColorField(this);
        field->setGeometry(QRect(mapFromGlobal(anchor->mapToGlobal(QPoint())), anchor->size()));
        field->hide();
        field->setColor(pinnedColor(key));
        // the pin takes the color once the picker rests: one step, not one for every move of a drag
        auto pinned = QSharedPointer<QString>::create(key);
        auto *settle = new QTimer(field);
        settle->setSingleShot(true);
        settle->setInterval(250);
        connect(field, &KisStudioColorField::colorChanged, settle, qOverload<>(&QTimer::start));
        auto take = [this, field, pinned]() {
            const QString next = colorPrefix + field->color().name();
            const int at = d->items.indexOf(*pinned);
            if (at < 0 || next == *pinned) return;
            QStringList items = d->items;
            items[at] = next;
            *pinned = next;
            setItems(items);
        };
        connect(settle, &QTimer::timeout, this, take);
        field->openPicker();
        // the picker closed: what it last showed is taken, and the field goes
        if (auto *popup = field->findChild<KisStudioPopup *>()) {
            connect(popup, &QObject::destroyed, this, [field, settle, take]() {
                if (settle->isActive()) take();
                field->deleteLater();
            });
        }
        return;
    }

    if (key.startsWith(slotPrefix)) {
        const QString slotId = key.mid(slotPrefix.size());
        const ToolSlot slot = d->slots.value(slotId);
        card = new KisStudioItemCard(d->mainWindow, KisIconUtils::loadIcon(slot.icon), slot.title, d->slotAction(slotId));
        const QStringList variants = d->visibleVariants(slotId);
        if (variants.size() > 1) {
            QVector<KisStudioItemCard::Choice> choices;
            Q_FOREACH (const QString &toolId, variants) {
                KoToolFactoryBase *factory = KoToolRegistry::instance()->value(toolId);
                if (!factory) continue;
                KisStudioItemCard::Choice choice;
                choice.key = toolPrefix + toolId;
                choice.icon = KisIconUtils::loadIcon(factory->iconName());
                choice.title = toolName(factory);
                choice.action = d->toolAction(toolId);
                choice.current = toolId == d->currentTool.value(slotId);
                choice.pick = [this, slotId, toolId]() { activateTool(slotId, toolId); };
                choice.hide = [this, toolId]() {
                    d->hidden.insert(toolId);
                    KisSettingsRegistry::writeLater(hiddenKey, QStringList(d->hidden.values()));
                    QTimer::singleShot(0, this, [this]() {
                        rebuild();
                        updateActiveSlot();
                    });
                };
                choices << choice;
            }
            card->setChoices(choices);
        }
        QStringList hiddenHere;
        Q_FOREACH (const QString &toolId, slot.tools) {
            if (d->hidden.contains(toolId)) hiddenHere << toolId;
        }
        if (!hiddenHere.isEmpty()) {
            card->addCommand({KisIconUtils::loadIcon(QStringLiteral("visible")),
                              i18nc("@info:tooltip", "%1 more", hiddenHere.size()),
                              [this, hiddenHere]() {
                                  Q_FOREACH (const QString &toolId, hiddenHere) d->hidden.remove(toolId);
                                  KisSettingsRegistry::writeLater(hiddenKey, QStringList(d->hidden.values()));
                                  rebuild();
                                  updateActiveSlot();
                              }});
        }
    } else {
        KisStudioFind::Item item;
        if (d->mainWindow->studioFind()) d->mainWindow->studioFind()->item(key, &item);
        card = new KisStudioItemCard(d->mainWindow, key.startsWith(brushPrefix) ? pinnedIcon(item.icon, 28) : item.icon, item.title,
                                     d->shortcutActionFor(key));
        // a brush changed since it was saved goes back
        KisPaintOpPresetResourceServer *server = KisResourceServerProvider::instance()->paintOpPresetServer();
        const KisPaintOpPresetSP brush = key.startsWith(brushPrefix) && server ? server->resource(QString(), QString(), key.mid(brushPrefix.size())) : nullptr;
        if (KisStudioBrushMemory::isChanged(brush)) {
            card->addHeaderCommand({KisIconUtils::loadIcon(QStringLiteral("studio_reload")), i18nc("@action drop the brush's unsaved changes", "Back to the saved brush"),
                                    [window = d->mainWindow, brush]() { KisStudioBrushMemory::reset(window, brush); }});
        }
    }

    // a color of its own, to know it at a glance (a color dropped on it does the same); + picks any other
    {
        const QColor tint = KisStudioTints::of(key);
        QPointer<KisStudioItemCard> closing = card;
        card->addRow(KisStudioTints::makeRow(card, key, [closing]() { if (closing) closing->close(); },
                                             [this, key, anchor = QPointer<QWidget>(anchor), tint]() { if (anchor) pickTint(key, anchor, tint); }));
    }
    // as holding between two buttons, for touch where the gap is hard to hit
    if (touch) {
        card->addCommand({KisIconUtils::loadIcon(QStringLiteral("list-add")),
                          i18nc("@info:tooltip", "Add gap above"),
                          [this, index]() {
                              QStringList items = d->items;
                              items.insert(qBound(0, index, items.size()), spacePrefix);
                              QTimer::singleShot(0, this, [this, items]() { setItems(items); });
                          }});
    }
    card->addHeaderCommand({KisIconUtils::loadIcon(QStringLiteral("edit-delete")),
                      i18nc("@info:tooltip", "Remove"),
                      [this, index, key]() {
                          QStringList items = d->items;
                          if (index < items.size() && items[index] == key) items.removeAt(index);
                          QTimer::singleShot(0, this, [this, items]() { setItems(items); });
                      }});
    // repaint the shortcut badges, which the card may have changed
    connect(card, &QObject::destroyed, this, [this]() {
        Q_FOREACH (QWidget *widget, d->widgets) widget->update();
    });
    card->popupBeside(anchor);
}

void KisStudioToolRail::pickTint(const QString &key, QWidget *anchor, const QColor &now)
{
    // the rail's own child, so remaking its buttons leaves the open picker alone
    auto *field = new KisStudioColorField(this);
    field->setGeometry(QRect(mapFromGlobal(anchor->mapToGlobal(QPoint())), anchor->size()));
    field->hide();
    const QColor start = now.isValid() ? now : QColor(120, 170, 255);
    field->setColor(start);
    // taken once the picker rests: one step, not one for every move of a drag
    auto *settle = new QTimer(field);
    settle->setSingleShot(true);
    settle->setInterval(250);
    // only a color picked counts: opening the picker gives nothing
    auto take = [field, key, start]() {
        if (field->color().name() != start.name()) KisStudioTints::set(key, field->color());
    };
    connect(settle, &QTimer::timeout, this, take);
    field->openPicker();
    connect(field, &KisStudioColorField::colorChanged, settle, qOverload<>(&QTimer::start));
    if (auto *popup = field->findChild<KisStudioPopup *>()) {
        connect(popup, &QObject::destroyed, this, [field, settle, take]() {
            if (settle->isActive()) take();
            field->deleteLater();
        });
    }
}

int KisStudioToolRail::tintTargetAt(const QPoint &pos) const
{
    // the middle of a button, not the gap between two (where a color is pinned as an item of its own)
    for (int w = 0; w < d->widgets.size(); w++) {
        auto *button = dynamic_cast<RailButton *>(d->widgets[w]);
        if (!button) continue;
        const QRect inner = button->geometry().adjusted(6, 8, -6, -8);
        const QString key = d->items.value(d->widgetItem[w]);
        if (inner.contains(pos) && !key.startsWith(colorPrefix)) return d->widgetItem[w];
    }
    return -1;
}

void KisStudioToolRail::showRestoreCard(const QPoint &globalPos)
{
    auto *card = new KisStudioItemCard(d->mainWindow, KisIconUtils::loadIcon(QStringLiteral("studio_more")),
                                       i18nc("@title tools rail", "Tools"), nullptr);
    QVector<KisStudioItemCard::Choice> choices;
    Q_FOREACH (const ToolSlot &slot, toolSlots()) {
        if (!d->slots.contains(slot.id) || d->items.contains(slotPrefix + slot.id)) continue;
        KisStudioItemCard::Choice choice;
        choice.key = slotPrefix + slot.id;
        choice.icon = KisIconUtils::loadIcon(slot.icon);
        choice.title = slot.title;
        choice.pick = [this, id = slot.id]() { setItems(d->items + QStringList{slotPrefix + id}); };
        choices << choice;
    }
    if (!choices.isEmpty()) {
        card->setChoices(choices);
    }
    card->addCommand({KisIconUtils::loadIcon(QStringLiteral("view-refresh")),
                      i18nc("@info:tooltip", "Reset tools"),
                      [this]() {
                          d->hidden.clear();
                          KisSettingsRegistry::writeLater(hiddenKey, QStringList());
                          setItems(defaultItems());
                      }});
    // an invisible anchor at the click
    auto *anchor = new QWidget(this);
    anchor->setGeometry(QRect(mapFromGlobal(globalPos), QSize(1, 1)));
    card->popupBeside(anchor);
    anchor->deleteLater();
}

void KisStudioToolRail::contextMenuEvent(QContextMenuEvent *event)
{
    // a long press between two items (by Krita's long press, which takes the press itself) adds a gap
    const bool longPress = QDateTime::currentMSecsSinceEpoch() - qApp->property("longPressAt").toLongLong() < 1000;
    const int gap = gapAt(event->pos());
    if (longPress && gap >= 0) {
        insertGap(gap);
        return;
    }
    showRestoreCard(event->globalPos());
}

int KisStudioToolRail::dropIndex(const QPoint &pos) const
{
    for (int w = 0; w < d->widgets.size(); w++) {
        const QPoint middle = d->widgets[w]->geometry().center();
        if (d->flat ? pos.x() < middle.x() : pos.y() < middle.y()) {
            return d->widgetItem[w];
        }
    }
    return d->items.size();
}

void KisStudioToolRail::dragEnterEvent(QDragEnterEvent *event)
{
    // an item, or a color (a swatch, the color chip) or pattern pinned as one
    if (event->mimeData()->hasFormat(KisStudioShortcuts::itemMimeType()) || KisColorDrop::carriesColor(event->mimeData())
        || KisStudioPatternDrag::carries(event->mimeData())) {
        event->acceptProposedAction();
    }
}

void KisStudioToolRail::dragMoveEvent(QDragMoveEvent *event)
{
    const bool pattern = KisStudioPatternDrag::carries(event->mimeData());
    if (!event->mimeData()->hasFormat(KisStudioShortcuts::itemMimeType()) && !KisColorDrop::carriesColor(event->mimeData()) && !pattern) {
        return;
    }
    event->acceptProposedAction();
    // a color over a button colors it; between buttons it is pinned
    if (!pattern && !event->mimeData()->hasFormat(KisStudioShortcuts::itemMimeType()) && tintTargetAt(event->pos()) >= 0) {
        d->indicator->hide();
        return;
    }
    showIndicator(dropIndex(event->pos()), 2);
}

void KisStudioToolRail::dragLeaveEvent(QDragLeaveEvent *)
{
    d->indicator->hide();
}

void KisStudioToolRail::dropEvent(QDropEvent *event)
{
    d->indicator->hide();
    QString key = QString::fromUtf8(event->mimeData()->data(KisStudioShortcuts::itemMimeType()));
    if (key.isEmpty()) {
        if (KoPatternSP pattern = KisStudioPatternDrag::patternOf(event->mimeData())) key = QStringLiteral("pattern:") + pattern->name();
    }
    KoColor dropped;
    if (key.isEmpty() && KisColorDrop::colorOf(event->mimeData(), &dropped)) {
        const int target = tintTargetAt(event->pos());
        if (target >= 0) {
            event->setDropAction(Qt::CopyAction);
            event->accept();
            const QString item = d->items.value(target);
            const QColor color = dropped.toQColor();
            QTimer::singleShot(0, this, [item, color]() { KisStudioTints::set(item, color); });
            return;
        }
        key = colorPrefix + dropped.toQColor().name();
    }
    if (key.isEmpty()) {
        return;
    }
    int to = dropIndex(event->pos());
    QStringList items = d->items;
    // a move along the rail, or the same item dropped from elsewhere
    int from = -1;
    if (event->source() && event->mimeData()->hasFormat(QStringLiteral("application/x-krita-studio-rail-index"))) {
        from = event->mimeData()->data(QStringLiteral("application/x-krita-studio-rail-index")).toInt();
        if (items.value(from) != key) from = -1;
    }
    if (from < 0 && !key.startsWith(spacePrefix)) {
        from = items.indexOf(key);
    }
    if (from >= 0) {
        items.removeAt(from);
        if (to > from) to--;
    }
    items.insert(qBound(0, to, items.size()), key);
    event->setDropAction(from >= 0 ? Qt::MoveAction : Qt::CopyAction);
    event->accept();
    // deferred: the dragged widget is still in use by its drag
    QTimer::singleShot(0, this, [this, items]() { setItems(items); });
}

void KisStudioToolRail::activateSlot(const QString &slotId)
{
    activateTool(slotId, d->currentTool.value(slotId));
}

void KisStudioToolRail::activateTool(const QString &slotId, const QString &toolId)
{
    if (toolId.isEmpty()) {
        return;
    }
    const ToolSlot s = d->slots.value(slotId);
    d->currentTool[slotId] = toolId;
    KisSettingsRegistry::writeLater(QStringLiteral("StudioToolSlot_") + slotId, toolId);

    QAction *erase = d->eraseAction();
    if (s.brush == BrushMode::Erase) {
        KisStudioTools::switchTo(toolId);
        if (erase && !erase->isChecked()) {
            erase->setChecked(true);
        }
        setErasing(true);
    } else if (s.brush == BrushMode::Paint || s.brush == BrushMode::Blend) {
        // the pen's brush back first, so the slot left remembers its own and not the eraser's
        if (d->erasing) {
            if (erase && erase->isChecked()) erase->setChecked(false);
            setErasing(false);
        }
        const bool switchingBrush = d->brushSlot != slotId;
        KisCanvasResourceProvider *resources = d->resources();
        if (switchingBrush && resources && resources->currentPreset() && d->slots.contains(d->brushSlot)) {
            // the slot being left remembers its brush
            KisSettingsRegistry::writeLater(QStringLiteral("StudioBrushPreset_") + d->brushSlot, resources->currentPreset()->name());
        }
        d->brushSlot = slotId;
        if (erase && erase->isChecked()) {
            erase->setChecked(false);
        }
        KisStudioTools::switchTo(toolId);
        if (switchingBrush) {
            loadPresetForSlot(slotId);
        }
    } else {
        KisStudioTools::switchTo(toolId);
    }
    updateActiveSlot();
}

bool KisStudioToolRail::isInUse(const QString &key) const
{
    const QString toolId = KisStudioTools::activeToolId();
    if (key.startsWith(toolPrefix)) return key.mid(toolPrefix.size()) == toolId;
    if (!key.startsWith(slotPrefix)) return false;
    const QString id = key.mid(slotPrefix.size());
    const ToolSlot slot = d->slots.value(id);
    if (slot.brush == BrushMode::None || !isBrushTool(toolId)) return slot.tools.contains(toolId);
    QAction *erase = d->eraseAction();
    const bool erasing = erase && erase->isChecked();
    return slot.brush == BrushMode::Erase ? erasing : !erasing && d->brushSlot == id;
}

void KisStudioToolRail::updateActiveSlot()
{
    const QString toolId = KisStudioTools::activeToolId();
    QAction *erase = d->eraseAction();
    const bool erasing = erase && erase->isChecked();

    // a pinned brush taken off the rail leaves its brush to Paint
    if (d->brushSlot.startsWith(brushPrefix) && !d->items.contains(d->brushSlot)) {
        d->brushSlot = d->slotWithMode(BrushMode::Paint);
    }
    QString active;
    if (isBrushTool(toolId)) {
        active = erasing ? d->slotWithMode(BrushMode::Erase) : d->brushSlot;
    } else {
        // a shape pinned with the look the shape tool draws now is lit in place of its slot
        if (toolId == shapeToolId) {
            const KisSuperellipse::Look now = KisSuperellipse::current();
            Q_FOREACH (const QString &key, d->items) {
                KisSuperellipse::Look look;
                if (KisSuperellipse::lookOf(key, &look) && look == now) {
                    active = key;
                    break;
                }
            }
        }
        // prefer a non-brush slot on the rail that has the tool, then fall back to Paint
        Q_FOREACH (const QString &key, d->items) {
            if (!active.isEmpty()) break;
            const QString id = key.mid(slotPrefix.size());
            if (key.startsWith(slotPrefix) && d->slots.contains(id) && d->slots[id].brush == BrushMode::None
                && d->slots[id].tools.contains(toolId)) {
                active = id;
                break;
            }
        }
        if (active.isEmpty()) {
            const QString paint = d->slotWithMode(BrushMode::Paint);
            if (!paint.isEmpty() && d->slots[paint].tools.contains(toolId)) {
                active = paint;
            }
        }
    }
    // the multibrush is a toggle on the brush, not a variant to return to
    if (!active.isEmpty() && toolId != multiBrushToolId && d->slots.value(active).tools.contains(toolId)) {
        d->currentTool[active] = toolId;
    }
    d->activeSlot = active;

    for (int w = 0; w < d->widgets.size(); w++) {
        RailButton *button = d->buttonAt(w);
        if (!button) continue;
        const QString key = d->items.value(d->widgetItem[w]);
        if (key.startsWith(slotPrefix)) {
            const QString id = key.mid(slotPrefix.size());
            button->setChecked(id == active);
            button->shortcutAction = d->slotAction(id);
            QString tip = d->slots.value(id).title;
            if (d->visibleVariants(id).size() > 1) {
                // "Guides · Guides" says nothing more
                KoToolFactoryBase *factory = KoToolRegistry::instance()->value(d->currentTool.value(id));
                if (factory && toolName(factory).compare(tip, Qt::CaseInsensitive) != 0) {
                    tip = QStringLiteral("%1 · %2").arg(tip, toolName(factory));
                }
            }
            button->setToolTip(tip);
        } else if (key.startsWith(colorPrefix)) {
            button->setToolTip(button->accessibleName()
                               + i18nc("@info:tooltip a color pinned to the tools, after its name", "\nDrag onto the image: fill\nRight-click: change it"));
        } else if (key.startsWith(brushPrefix) || KisSuperellipse::lookOf(key, nullptr)) {
            button->setChecked(key == active);
            button->setToolTip(button->accessibleName());
        } else {
            button->setChecked(key == toolPrefix + toolId && !d->items.contains(slotPrefix + active));
            button->setToolTip(button->accessibleName());
        }
        button->update();
    }
    Q_EMIT toolInUseChanged();
}

void KisStudioToolRail::rememberPreset()
{
    KisCanvasResourceProvider *resources = d->resources();
    if (d->loadingPreset || !resources || !resources->currentPreset()) {
        return;
    }
    const QString name = resources->currentPreset()->name();
    KisStudioBrushPicker::recordUse(name);

    // a pinned brush lights its own button, and Paint keeps the brush it had
    if (d->items.contains(brushPrefix + name)) {
        if (d->brushSlot != brushPrefix + name) {
            d->brushSlot = brushPrefix + name;
            updateActiveSlot();
        }
        return;
    }
    if (d->brushSlot.startsWith(brushPrefix)) {
        d->brushSlot = d->slotWithMode(BrushMode::Paint);
        updateActiveSlot();
    }

    // a brush remembered by a slot selects that slot, so the highlight matches the brush (e.g. after a restart)
    KisConfig cfg(true);
    for (auto it = d->slots.constBegin(); it != d->slots.constEnd(); ++it) {
        if ((it->brush == BrushMode::Paint || it->brush == BrushMode::Blend)
            && cfg.readEntry<QString>(QStringLiteral("StudioBrushPreset_") + it.key()) == name) {
            if (d->brushSlot != it.key()) {
                d->brushSlot = it.key();
                updateActiveSlot();
            }
            return;
        }
    }

    QAction *erase = d->eraseAction();
    if (!isBrushTool(KisStudioTools::activeToolId()) || (erase && erase->isChecked()) || d->brushSlot.isEmpty()) {
        return;
    }
    // a brush picked in Paint or Blend becomes that slot's brush
    KisSettingsRegistry::writeLater(QStringLiteral("StudioBrushPreset_") + d->brushSlot, name);
}

void KisStudioToolRail::setErasing(bool on)
{
    // the eraser is a switch on the brush in hand: no brush of its own
    KisCanvasResourceProvider *resources = d->resources();
    d->erasing = on;
    if (!resources || d->swappingEraser) return;
    d->swappingEraser = true;
    if (resources->eraserMode() != on) resources->setEraserMode(on);
    d->swappingEraser = false;
    updateActiveSlot();
}

void KisStudioToolRail::activatePin(const QString &key)
{
    KisCanvasResourceProvider *resources = d->resources();
    KisPaintOpPresetResourceServer *server = KisResourceServerProvider::instance()->paintOpPresetServer();
    const QString name = key.mid(brushPrefix.size());
    KisPaintOpPresetSP preset = server ? server->resource(QString(), QString(), name) : KisPaintOpPresetSP();
    if (!resources || !preset) {
        return;
    }
    QAction *erase = d->eraseAction();
    if (d->erasing) {
        if (erase && erase->isChecked()) erase->setChecked(false);
        setErasing(false);
    } else if (erase && erase->isChecked()) {
        erase->setChecked(false);
    }
    d->brushSlot = key;
    KisStudioTools::switchTo(brushToolId);
    if (!resources->currentPreset() || resources->currentPreset()->name() != name) {
        d->loadingPreset = true;
        if (KisPaintopBox *box = d->mainWindow->viewManager() ? d->mainWindow->viewManager()->paintOpBox() : nullptr) {
            box->resourceSelected(preset);
        } else {
            resources->setPaintOpPreset(preset);
        }
        d->loadingPreset = false;
    }
    updateActiveSlot();
}

void KisStudioToolRail::loadPresetForSlot(const QString &slotId)
{
    KisCanvasResourceProvider *resources = d->resources();
    KisPaintOpPresetResourceServer *server = KisResourceServerProvider::instance()->paintOpPresetServer();
    if (!resources || !server) {
        return;
    }

    QString name = KisConfig(true).readEntry<QString>(QStringLiteral("StudioBrushPreset_") + slotId);
    if (name.isEmpty() && d->slots.value(slotId).brush == BrushMode::Blend) {
        name = blendingBrush();
    }
    if (name.isEmpty() || (resources->currentPreset() && resources->currentPreset()->name() == name)) {
        return;
    }

    KisPaintOpPresetSP preset = server->resource(QString(), QString(), name);
    if (preset) {
        d->loadingPreset = true;
        // through the paintop box, which switches the editors to the brush's engine
        if (KisPaintopBox *box = d->mainWindow->viewManager() ? d->mainWindow->viewManager()->paintOpBox() : nullptr) {
            box->resourceSelected(preset);
        } else {
            resources->setPaintOpPreset(preset);
        }
        d->loadingPreset = false;
        KisSettingsRegistry::writeLater(QStringLiteral("StudioBrushPreset_") + slotId, name);
    }
}
