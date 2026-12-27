/*
 * SPDX-FileCopyrightText: 2025 Wolthera van Hovell tot Westerflier <griffinvalley@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisQQuickWidget.h"


#include <QQmlEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickItem>
#include <QQmlFileSelector>
#include <QFileSelector>

#include <KLocalizedContext>

#include <KoResourcePaths.h>
#include <KisSurfaceColorSpaceWrapper.h>
#include <kis_config_notifier.h>

KisQQuickWidget::KisQQuickWidget(QWidget *parent): QQuickWidget(parent)
{
#if !defined(Q_OS_MACOS)
    QSurfaceFormat format;

    {
        /**
         * Our version of Qt has a special handling of the color
         * space passed to the surface of the QQuickWidget. It will
         * allow it to render correctly on a Rec2020PQ window.
         */
        format.setRedBufferSize(8);
        format.setGreenBufferSize(8);
        format.setBlueBufferSize(8);
        format.setAlphaBufferSize(8);
        format.setColorSpace(KisSurfaceColorSpaceWrapper::makeSRGBColorSpace());
    }

    setFormat(format);
#endif

    engine()->rootContext()->setContextProperty("mainWindow", parent);
    // not glass until it is made so (see event())
    engine()->rootContext()->setContextProperty("studioGlass", false);
    engine()->rootContext()->setContextObject(new KLocalizedContext(parent));

    // Clear color is the 'default background color', which, in qwidget context is the window bg.
    setClearColor(palette().window().color());
    connect(KisConfigNotifier::instance(), SIGNAL(signalColorThemeChanged(QString)), this, SLOT(updatePaletteFromConfig()));

    // Default to fusion style unless the user forces another style
    const QString fusion = "Fusion";
    if (qEnvironmentVariableIsEmpty("QT_QUICK_CONTROLS_STYLE") && QQuickStyle::name() != fusion) {
         QQuickStyle::setStyle(fusion);
    }

    engine()->addImportPath(KoResourcePaths::getApplicationRoot() + "/lib/qml/");
    engine()->addImportPath(KoResourcePaths::getApplicationRoot() + "/lib64/qml/");

    // where the Windows builds have them, which Qt itself looks for beside the program
    engine()->addImportPath(KoResourcePaths::getApplicationRoot() + "/qml/");

    engine()->addPluginPath(KoResourcePaths::getApplicationRoot() + "/lib/qml/");
    engine()->addPluginPath(KoResourcePaths::getApplicationRoot() + "/qml/");
    engine()->addPluginPath(KoResourcePaths::getApplicationRoot() + "/lib64/qml/");

    QQmlFileSelector* selector = new QQmlFileSelector(engine());
    QStringList extraSelectors;
    /*
     * This allows for Style specific components, which it'll load from
     * a "+StyleName" folder.
     */
    extraSelectors << QQuickStyle::name();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    extraSelectors << "qt6";
#elif QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    extraSelectors << "qt5";
#endif
    /**
     * WARNING: The following selector is *only* for KisQQuickWidget. Do not
     * copy it to other engines.
     */
    extraSelectors << "qquickwidget";

    selector->setExtraSelectors(extraSelectors);


    setResizeMode(QQuickWidget::SizeRootObjectToView);
}

KisQQuickWidget::~KisQQuickWidget()
{
    /// Prevent accessing destroyed objects in QML engine
    /// See:
    ///   * https://invent.kde.org/graphics/krita/-/commit/d8676f4e9cac1a8728e73fec3ff1df1763c713b7
    ///   * https://bugreports.qt.io/browse/QTBUG-81247
    setParent(nullptr);
}

void KisQQuickWidget::connectMinimumHeightToRootObject()
{
    if (rootObject()) {
        connect(rootObject(), SIGNAL(implicitHeightChanged()), this, SLOT(setMinimumHeightFromRoot()));
        setMinimumHeightFromRoot();
    }
}

void KisQQuickWidget::connectMinimumWidthToRootObject()
{
    if (rootObject()) {
        connect(rootObject(), SIGNAL(implicitWidthChanged()), this, SLOT(setMinimumWidthFromRoot()));
        setMinimumWidthFromRoot();
    }
}

void KisQQuickWidget::updatePaletteFromConfig()
{
    setClearColor(property(glassProperty).toBool() ? QColor(Qt::transparent) : palette().window().color());
}

const char *const KisQQuickWidget::glassProperty = "studioGlassQml";

bool KisQQuickWidget::event(QEvent *event)
{
    if (event->type() == QEvent::DynamicPropertyChange
        && static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == glassProperty) {
        const bool glass = property(glassProperty).toBool();
        /**
         * See-through, the glass under it showing where its QML draws
         * nothing: a QQuickWidget is only that drawn over the rest of the
         * window, not under it (where it would show through nothing)
         */
        setAttribute(Qt::WA_AlwaysStackOnTop, glass);
        updatePaletteFromConfig();
        engine()->rootContext()->setContextProperty("studioGlass", glass);
        update();
    }
    return QQuickWidget::event(event);
}

void KisQQuickWidget::setMinimumHeightFromRoot()
{
    if (rootObject()) {
        setMinimumHeight(rootObject()->implicitHeight());
    }
}

void KisQQuickWidget::setMinimumWidthFromRoot()
{
    if (rootObject()) {
        setMinimumWidth(rootObject()->implicitWidth());
    }
}
