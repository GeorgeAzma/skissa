/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma
 *
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "KisStudioKritaCheck.h"

#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <KisImageBarrierLock.h>
#include <KisLanczos.h>
#include <KisModernStyle.h>
#include <KoCompositeOpRegistry.h>
#include <compositeops/KoCompositeOpGlow.h>
#include <compositeops/KoCompositeOpOklch.h>
#include <compositeops/KoLinearBlend.h>
#include <filter/kis_filter.h>
#include <filter/kis_filter_configuration.h>
#include <filter/kis_filter_registry.h>
#include <klocalizedstring.h>

#include "KisMainWindow.h"
#include "KisStudioEffectBrush.h"
#include "KisViewManager.h"
#include "commands/kis_node_compositeop_command.h"
#include "kis_filter_mask.h"
#include "kis_image.h"
#include "kis_layer.h"
#include "kis_layer_utils.h"
#include "kis_node.h"
#include "kis_node_filter_interface.h"
#include "kis_paint_device.h"
#include "kis_paint_layer.h"
#include "kis_processing_applicator.h"
#include "widgets/KisStudioPopup.h"

namespace
{
const QString skissaEffectPrefix = QStringLiteral("skissa_");
constexpr int rowPicture = 32;
constexpr int bigPicture = 240;

QString modeName(const QString &id)
{
    const QString name = KoCompositeOpRegistry::instance().getKoID(id).name();
    return name.isEmpty() ? id : name;
}

/// The node's Skissa effect, if it has one
KisFilterConfigurationSP skissaEffectOf(KisNodeSP node)
{
    auto *filtered = dynamic_cast<KisNodeFilterInterface *>(node.data());
    KisFilterConfigurationSP config = filtered ? filtered->filter() : KisFilterConfigurationSP();
    return config && config->name().startsWith(skissaEffectPrefix) ? config : KisFilterConfigurationSP();
}

QString effectName(KisFilterConfigurationSP config)
{
    KisFilterSP filter = KisFilterRegistry::instance()->value(config->name());
    QString name = filter ? filter->name() : config->name();
    name.remove(QStringLiteral("...")).remove(QChar(0x2026));
    return name.trimmed();
}

/// Krita's nearest mode to an OKLCH one
QString nearestOf(const QString &oklch)
{
    if (oklch == KoOklch::opId(KoOklch::Hue)) return COMPOSITE_HUE;
    if (oklch == KoOklch::opId(KoOklch::Chroma)) return COMPOSITE_SATURATION;
    if (oklch == KoOklch::opId(KoOklch::Color)) return COMPOSITE_COLOR;
    return COMPOSITE_LUMINIZE;
}

QString becomes(const QString &here, const QString &there)
{
    return i18nc("what a layer has in Skissa → what it has in Krita", "%1 → %2", here, there);
}

/// Inside a layer Krita leaves out, so it goes with it
bool insideLost(KisNodeSP node)
{
    for (KisNodeSP up = node->parent(); up; up = up->parent()) {
        if (skissaEffectOf(up)) return true;
    }
    return false;
}

QImage pictureOf(KisImage *image, int longest)
{
    const QRect area = image->bounds();
    const QSize twice = area.size().scaled(2 * longest, 2 * longest, Qt::KeepAspectRatio).boundedTo(area.size());
    if (twice.isEmpty()) return QImage();
    const QImage sampled = image->projection()->createThumbnailUncached(twice.width(), twice.height(), area);
    return KisLanczos::scaled(sampled, longest, longest, Qt::KeepAspectRatio);
}

/// The image as Krita draws it; its own picture while the pointer is over it
class Picture : public QLabel
{
public:
    using QLabel::QLabel;
    QPixmap own;
    QPixmap krita;

    void showKrita()
    {
        setPixmap(underMouse() || krita.isNull() ? own : krita);
    }

protected:
    void enterEvent(QEvent *) override
    {
        setPixmap(own);
    }
    void leaveEvent(QEvent *) override
    {
        if (!krita.isNull()) setPixmap(krita);
    }
};

void applyMode(KisImageSP image, const QVector<KisStudioKritaCheck::Issue> &issues)
{
    KisProcessingApplicator applicator(image, nullptr, KisProcessingApplicator::NONE, KisImageSignalVector(),
                                       kundo2_i18n("Krita's blend mode"));
    for (const KisStudioKritaCheck::Issue &issue : issues) {
        if (issue.node && !issue.fixMode.isEmpty()) {
            applicator.applyCommand(new KisNodeCompositeOpCommand(issue.node, issue.fixMode), KisStrokeJobData::SEQUENTIAL,
                                    KisStrokeJobData::EXCLUSIVE);
        }
    }
    applicator.end();
}

void fix(KisImageSP image, const QVector<KisStudioKritaCheck::Issue> &issues)
{
    QVector<KisStudioKritaCheck::Issue> modes;
    for (const KisStudioKritaCheck::Issue &issue : issues) {
        if (issue.fixName.isEmpty() || !issue.node) continue;
        if (issue.fixMode.isEmpty()) {
            KisStudioEffectBrush::bake(image, issue.node);
        } else {
            modes << issue;
        }
    }
    if (!modes.isEmpty()) applyMode(image, modes);
}
} // namespace

QVector<KisStudioKritaCheck::Issue> KisStudioKritaCheck::issuesOf(KisImageSP image)
{
    QVector<Issue> issues;
    if (!image || !image->root()) return issues;
    KisLayerUtils::recursiveApplyNodes(image->root(), [&issues, &image](KisNodeSP node) {
        if (node == image->root() || insideLost(node)) return;
        Issue issue;
        issue.node = node;
        if (KisFilterConfigurationSP effect = skissaEffectOf(node)) {
            issue.lost = true;
            issue.what = becomes(effectName(effect), i18nc("an effect Krita doesn't have becomes", "none"));
            // only a paint layer's own pixels can take the effect in
            const bool bakes = dynamic_cast<KisFilterMask *>(node.data()) && qobject_cast<KisPaintLayer *>(node->parent().data())
                && node->parent()->paintDevice();
            issue.level = bakes ? Level::Warning : Level::Error;
            if (bakes) issue.fixName = i18nc("@action:button the effect into the layer's pixels", "Apply");
            issues << issue;
            return;
        }
        if (!qobject_cast<KisLayer *>(node.data())) return;
        const QString id = node->compositeOpId();
        const QString plain = KoLinearBlend::plainOf(id);
        if (plain.startsWith(QStringLiteral("skissa_oklch_")) || plain == KoGlow::dodgeId()) {
            issue.level = Level::Warning;
            issue.kritaMode = COMPOSITE_OVER;
            issue.fixMode = plain == KoGlow::dodgeId() ? COMPOSITE_DODGE : nearestOf(plain);
        } else if (KoLinearBlend::isLinear(id)) {
            issue.level = Level::Warning;
            issue.kritaMode = plain;
            issue.fixMode = plain;
        } else if (id == COMPOSITE_LUMINOSITY_SAI) {
            issue.level = Level::Info;
            issue.what = becomes(modeName(id), i18nc("Krita's name of Add (glow)", "Luminosity/Shine (SAI)"));
            issues << issue;
            return;
        } else {
            return;
        }
        // a linear mode reads as its plain twin, mixed in gamma
        issue.what = becomes(modeName(id), modeName(issue.kritaMode));
        issue.fixName = modeName(issue.fixMode);
        issues << issue;
    });
    return issues;
}

void KisStudioKritaCheck::show(KisViewManager *viewManager, const QPoint &at)
{
    KisImageSP image = viewManager ? viewManager->image() : nullptr;
    KisMainWindow *window = viewManager ? viewManager->mainWindow() : nullptr;
    if (!image || !window || !viewManager->blockUntilOperationsFinished(image)) return;
    QPointer<KisViewManager> view = viewManager;
    const QVector<Issue> issues = issuesOf(image);

    auto *popup = new KisStudioPopup(window);
    popup->setAttribute(Qt::WA_DeleteOnClose);
    auto *layout = new QVBoxLayout(popup);
    popup->fitLayout(layout, KisModernStyle::space3);
    layout->setSpacing(KisModernStyle::space2);
    const qreal dpr = popup->devicePixelRatioF();

    auto *title = new QLabel(issues.isEmpty() ? i18nc("@title the image opens the same in Krita", "Same in Krita")
                                              : i18nc("@title how the image opens in Krita", "Opens in Krita"),
                             popup);
    QFont bold = title->font();
    bold.setBold(true);
    title->setFont(bold);
    layout->addWidget(title);

    auto *picture = new Picture(popup);
    picture->setAlignment(Qt::AlignCenter);
    QImage own = pictureOf(image.data(), qRound(bigPicture * dpr));
    own.setDevicePixelRatio(dpr);
    picture->own = QPixmap::fromImage(own);
    picture->setPixmap(picture->own);
    layout->addWidget(picture);

    // reopened where it was, with what is left
    auto again = [view, popup]() {
        const QPoint place = popup->pos() + QPoint(popup->shadowMargin(), popup->shadowMargin());
        popup->close();
        QTimer::singleShot(0, [view, place]() {
            if (view) KisStudioKritaCheck::show(view, place);
        });
    };

    auto *list = new QWidget(popup);
    auto *rows = new QVBoxLayout(list);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(KisModernStyle::space1);
    const QColor quiet = KisModernStyle::secondaryInk(popup->palette().color(QPalette::WindowText));
    int fixable = 0;
    for (Level level : {Level::Error, Level::Warning, Level::Info}) {
        bool headed = false;
        for (const Issue &issue : issues) {
            if (issue.level != level) continue;
            if (!headed) {
                headed = true;
                const QString heading = level == Level::Error ? i18nc("@title layers Krita leaves out", "Lost")
                    : level == Level::Warning                ? i18nc("@title layers Krita shows otherwise", "Different")
                                                             : i18nc("@title layers Krita names otherwise", "Other name");
                auto *head = new QLabel(heading, list);
                head->setFont(bold);
                if (rows->count()) rows->addSpacing(KisModernStyle::space2);
                rows->addWidget(head);
            }
            auto *line = new QHBoxLayout();
            line->setSpacing(KisModernStyle::space2);
            auto *thumb = new QLabel(list);
            QImage small = KisNodeSP(issue.node)->createThumbnail(qRound(rowPicture * dpr), qRound(rowPicture * dpr), Qt::KeepAspectRatio);
            small.setDevicePixelRatio(dpr);
            thumb->setPixmap(QPixmap::fromImage(small));
            thumb->setFixedSize(rowPicture, rowPicture);
            thumb->setAlignment(Qt::AlignCenter);
            line->addWidget(thumb);
            auto *words = new QVBoxLayout();
            words->setSpacing(0);
            words->addWidget(new QLabel(issue.node->name(), list));
            auto *what = new QLabel(issue.what, list);
            QPalette ink = what->palette();
            ink.setColor(QPalette::WindowText, quiet);
            what->setPalette(ink);
            words->addWidget(what);
            line->addLayout(words, 1);
            if (!issue.fixName.isEmpty()) {
                ++fixable;
                auto *button = new QPushButton(issue.fixName, list);
                const KisImageWSP weak = image;
                QObject::connect(button, &QPushButton::clicked, popup, [weak, issue, again]() {
                    KisImageSP target = weak.toStrongRef();
                    if (!target) return;
                    fix(target, {issue});
                    again();
                });
                line->addWidget(button);
            }
            rows->addLayout(line);
        }
    }
    if (!issues.isEmpty()) {
        auto *scroll = new QScrollArea(popup);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setWidget(list);
        scroll->viewport()->setAutoFillBackground(false);
        list->setAutoFillBackground(false);
        scroll->setMinimumWidth(list->sizeHint().width() + scroll->verticalScrollBar()->sizeHint().width());
        scroll->setMinimumHeight(qMin(list->sizeHint().height(), 360));
        layout->addWidget(scroll, 1);
    } else {
        delete list;
    }
    if (fixable > 1) {
        auto *all = new QPushButton(i18nc("@action:button make every layer open the same in Krita", "Fix all"), popup);
        const KisImageWSP weak = image;
        QObject::connect(all, &QPushButton::clicked, popup, [weak, issues, again]() {
            KisImageSP target = weak.toStrongRef();
            if (!target) return;
            fix(target, issues);
            again();
        });
        layout->addWidget(all, 0, Qt::AlignRight);
    }

    popup->adjustSize();
    if (at.isNull()) {
        popup->popupAt(window->geometry().center() - QPoint(popup->width() / 2, popup->height() / 2));
    } else {
        popup->popupAt(at);
    }

    // Krita's picture: a copy with each fallback, drawn off the window's thread
    bool differs = false;
    for (const Issue &issue : issues) differs = differs || issue.lost || !issue.kritaMode.isEmpty();
    if (!differs) return;
    KisImageSP copy;
    {
        KisImageReadOnlyBarrierLock lock(image);
        copy = image->clone(true);
    }
    if (!copy) return;
    for (const Issue &issue : issues) {
        KisNodeSP twin = KisLayerUtils::findNodeByUuid(copy->root(), issue.node->uuid());
        if (!twin) continue;
        if (issue.lost) twin->setVisible(false);
        else if (!issue.kritaMode.isEmpty()) twin->setCompositeOpId(issue.kritaMode);
    }
    const int longest = qRound(bigPicture * dpr);
    auto *watcher = new QFutureWatcher<QImage>(qApp);
    QPointer<Picture> shown = picture;
    // the copy is let go here, on the window's thread, whenever the popup went
    QObject::connect(watcher, &QFutureWatcherBase::finished, qApp, [watcher, shown, copy, dpr]() mutable {
        QImage krita = watcher->result();
        watcher->deleteLater();
        copy = nullptr;
        if (!shown || krita.isNull()) return;
        krita.setDevicePixelRatio(dpr);
        shown->krita = QPixmap::fromImage(krita);
        shown->showKrita();
    });
    // the worker holds no reference, so the copy is never let go on its thread
    KisImage *drawn = copy.data();
    watcher->setFuture(QtConcurrent::run([drawn, longest]() -> QImage {
        try {
            drawn->initialRefreshGraph();
            return pictureOf(drawn, longest);
        } catch (const std::exception &) {
            return QImage();
        }
    }));
}
