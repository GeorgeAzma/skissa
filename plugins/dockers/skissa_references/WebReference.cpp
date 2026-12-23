/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "WebReference.h"

#include <QFileInfo>

bool WebReference::isPage(const QString &path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    return suffix == QLatin1String("html") || suffix == QLatin1String("htm");
}

#ifdef HAVE_WEBVIEW2

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QMouseEvent>
#include <QTimer>
#include <QUrl>
#include <QWheelEvent>
#include <QWindow>

#include <KisProfile.h>
#include <KisUsageLogger.h>

#include <atomic>

#include <windows.h>
// the compiler's headers define this one twice, as BYTE and as boolean
#define ____FIReference_1_boolean_INTERFACE_DEFINED__
#include <d3d11.h>
#include <dispatcherqueue.h>
#include <roapi.h>
#include <winstring.h>
#include <windows.graphics.capture.h>
#include <windows.ui.composition.h>
#include <wrl/client.h>

#include <WebView2.h>

using Microsoft::WRL::ComPtr;
namespace Capture = ABI::Windows::Graphics::Capture;
namespace Composition = ABI::Windows::UI::Composition;
namespace Direct3D = ABI::Windows::Graphics::DirectX::Direct3D11;

namespace
{
/// The name the page's folder answers to. A page read as a file could not load its own modules or data; names ending
/// in .example are never looked up
const QString pageHost = QStringLiteral("reference.example");

// not in the compiler's headers
const IID IID_DxgiAccess = {0xa9b3d012, 0x3df2, 0x4ee3, {0xb8, 0xd1, 0x86, 0x95, 0xf4, 0x57, 0xd3, 0xc1}};
struct DxgiAccess : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetInterface(REFIID iid, void **object) = 0;
};
const IID IID_CaptureSession5 = {0x67c0ea62, 0x1f85, 0x5061, {0x92, 0x5a, 0x23, 0x9b, 0xe0, 0xac, 0x09, 0xcb}};
struct CaptureSession5 : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_MinUpdateInterval(INT64 *value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_MinUpdateInterval(INT64 value) = 0;
};

template<typename Function>
Function systemFunction(const wchar_t *library, const char *name)
{
    HMODULE module = LoadLibraryExW(library, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return module ? reinterpret_cast<Function>(reinterpret_cast<void *>(GetProcAddress(module, name))) : nullptr;
}

/// A function as the COM object Windows calls back
template<typename Interface, typename... Args>
class Callback final : public Interface
{
public:
    Callback(REFIID iid, std::function<HRESULT(Args...)> call)
        : m_iid(iid)
        , m_call(std::move(call))
    {
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **object) override
    {
        if (!object) return E_POINTER;
        if (iid == m_iid || iid == IID_IUnknown || iid == IID_IAgileObject) {
            *object = static_cast<Interface *>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_count; }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG left = --m_count;
        if (!left) delete this;
        return left;
    }
    HRESULT STDMETHODCALLTYPE Invoke(Args... args) override { return m_call(args...); }

private:
    std::atomic<ULONG> m_count {0};
    const IID m_iid;
    std::function<HRESULT(Args...)> m_call;
};

/// Held while it is handed over: who takes it may let go of it once before keeping it
template<typename Object, typename... Args>
ComPtr<Object> made(Args &&...args)
{
    return ComPtr<Object>(new Object(std::forward<Args>(args)...));
}

LPWSTR copied(const QString &text)
{
    const size_t bytes = (size_t(text.size()) + 1) * sizeof(wchar_t);
    auto *copy = static_cast<LPWSTR>(CoTaskMemAlloc(bytes));
    if (copy) memcpy(copy, text.utf16(), bytes);
    return copy;
}

LPCWSTR wide(const QString &text)
{
    return reinterpret_cast<LPCWSTR>(text.utf16());
}

/// How the web view runs: without the network, and telling Microsoft nothing
class Options final : public ICoreWebView2EnvironmentOptions, public ICoreWebView2EnvironmentOptions3
{
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void **object) override
    {
        if (!object) return E_POINTER;
        *object = nullptr;
        if (iid == IID_IUnknown || iid == IID_ICoreWebView2EnvironmentOptions) *object = static_cast<ICoreWebView2EnvironmentOptions *>(this);
        else if (iid == IID_ICoreWebView2EnvironmentOptions3) *object = static_cast<ICoreWebView2EnvironmentOptions3 *>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_count; }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG left = --m_count;
        if (!left) delete this;
        return left;
    }

    HRESULT STDMETHODCALLTYPE get_AdditionalBrowserArguments(LPWSTR *value) override
    {
        // every name and address but the page's own leads nowhere
        *value = copied(QStringLiteral("--host-resolver-rules=\"MAP * ~NOTFOUND , EXCLUDE %1\" --no-proxy-server "
                                       "--force-webrtc-ip-handling-policy=disable_non_proxied_udp --disable-background-networking "
                                       "--disable-component-update --disable-sync --disable-domain-reliability --no-pings "
                                       "--disable-features=msSmartScreenProtection,msEdgeSidebarV2,Translate").arg(pageHost));
        return *value ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE put_AdditionalBrowserArguments(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE get_Language(LPWSTR *value) override
    {
        *value = nullptr;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_Language(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE get_TargetCompatibleBrowserVersion(LPWSTR *value) override
    {
        // the oldest with all that is used here
        *value = copied(QStringLiteral("100.0.1185.36"));
        return *value ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE put_TargetCompatibleBrowserVersion(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE get_AllowSingleSignOnUsingOSPrimaryAccount(BOOL *allow) override
    {
        *allow = FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_AllowSingleSignOnUsingOSPrimaryAccount(BOOL) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE get_IsCustomCrashReportingEnabled(BOOL *value) override
    {
        // "custom": its crashes aren't sent to Microsoft
        *value = TRUE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_IsCustomCrashReportingEnabled(BOOL) override { return S_OK; }

private:
    std::atomic<ULONG> m_count {0};
};

/// What the pages share, made with the first one and kept
struct Shared {
    ComPtr<ICoreWebView2Environment3> environment;
    ComPtr<ABI::Windows::System::IDispatcherQueueController> queue;
    ComPtr<Composition::ICompositor> compositor;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<Direct3D::IDirect3DDevice> winrtDevice;
};

Shared &shared()
{
    // not destroyed as the program ends: Windows' side may be gone by then
    static auto *s = new Shared;
    return *s;
}

HMODULE loader()
{
    static HMODULE module = []() {
        const QString path = QDir::toNativeSeparators(QCoreApplication::applicationDirPath() + QStringLiteral("/WebView2Loader.dll"));
        return LoadLibraryExW(wide(path), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    }();
    return module;
}

HRESULT factory(const wchar_t *name, REFIID iid, void **object)
{
    static auto getFactory = systemFunction<decltype(&RoGetActivationFactory)>(L"combase.dll", "RoGetActivationFactory");
    static auto makeString = systemFunction<decltype(&WindowsCreateString)>(L"combase.dll", "WindowsCreateString");
    static auto freeString = systemFunction<decltype(&WindowsDeleteString)>(L"combase.dll", "WindowsDeleteString");
    if (!getFactory || !makeString || !freeString) return E_NOTIMPL;
    HSTRING text = nullptr;
    HRESULT result = makeString(name, UINT32(wcslen(name)), &text);
    if (SUCCEEDED(result)) result = getFactory(text, iid, object);
    freeString(text);
    return result;
}

/// The device frames are read back through, and the compositor pages draw into
bool prepareGraphics()
{
    Shared &s = shared();
    if (s.device && FAILED(s.device->GetDeviceRemovedReason())) {
        s.winrtDevice.Reset();
        s.context.Reset();
        s.device.Reset();
    }
    if (!s.device) {
        static auto createDevice = systemFunction<PFN_D3D11_CREATE_DEVICE>(L"d3d11.dll", "D3D11CreateDevice");
        static auto wrapDevice = systemFunction<HRESULT(WINAPI *)(IDXGIDevice *, IInspectable **)>(L"d3d11.dll", "CreateDirect3D11DeviceFromDXGIDevice");
        if (!createDevice || !wrapDevice) return false;
        for (const D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
            if (SUCCEEDED(createDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &s.device,
                                       nullptr, &s.context))) {
                break;
            }
        }
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IInspectable> wrapped;
        if (!s.device || FAILED(s.device->QueryInterface(IID_PPV_ARGS(&dxgi))) || FAILED(wrapDevice(dxgi.Get(), &wrapped))
            || FAILED(wrapped->QueryInterface(IID_PPV_ARGS(&s.winrtDevice)))) {
            s.device.Reset();
            s.context.Reset();
            return false;
        }
    }
    if (!s.compositor) {
        if (!s.queue) {
            // fails when the thread has one already, which does as well
            static auto createQueue = systemFunction<decltype(&CreateDispatcherQueueController)>(L"coremessaging.dll", "CreateDispatcherQueueController");
            if (!createQueue) return false;
            createQueue({sizeof(DispatcherQueueOptions), DQTYPE_THREAD_CURRENT, DQTAT_COM_NONE}, &s.queue);
        }
        ComPtr<IActivationFactory> compositors;
        ComPtr<IInspectable> instance;
        if (FAILED(factory(L"Windows.UI.Composition.Compositor", IID_PPV_ARGS(&compositors))) || FAILED(compositors->ActivateInstance(&instance))
            || FAILED(instance->QueryInterface(IID_PPV_ARGS(&s.compositor)))) {
            return false;
        }
    }
    return true;
}

Qt::CursorShape cursorOf(UINT32 id)
{
    switch (id) {
    case 32513: return Qt::IBeamCursor;
    case 32514: return Qt::WaitCursor;
    case 32515: return Qt::CrossCursor;
    case 32642: return Qt::SizeFDiagCursor;
    case 32643: return Qt::SizeBDiagCursor;
    case 32644: return Qt::SizeHorCursor;
    case 32645: return Qt::SizeVerCursor;
    case 32646: return Qt::SizeAllCursor;
    case 32648: return Qt::ForbiddenCursor;
    case 32649: return Qt::PointingHandCursor;
    default: return Qt::ArrowCursor;
    }
}
} // namespace

struct WebReference::Private {
    QString path;
    QPointer<QWidget> host;
    WebReference *q {nullptr};
    QRect area;
    bool shown {false};
    bool starting {false};
    bool gone {false};

    ComPtr<ICoreWebView2CompositionController> composition;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> view;
    ComPtr<Composition::IVisual> root;
    ComPtr<Capture::IDirect3D11CaptureFramePool> pool;
    ComPtr<Capture::IGraphicsCaptureSession> session;
    ComPtr<ID3D11Texture2D> copy;
    /// A frame copied, its pixels not yet read
    bool copying {false};
    QTimer *reading {nullptr};
    QSize size;
    HWND parent {nullptr};
    QImage frame;
    Qt::CursorShape cursor {Qt::ArrowCursor};

    qreal scale() const { return host ? host->devicePixelRatioF() : 1.0; }

    HWND window() const
    {
        QWindow *handle = host ? host->window()->windowHandle() : nullptr;
        return handle ? reinterpret_cast<HWND>(handle->winId()) : nullptr;
    }

    QSize pixels() const
    {
        return (QSizeF(area.size()) * scale()).toSize().expandedTo(QSize(16, 16));
    }

    void log(const char *what, HRESULT result)
    {
        KisUsageLogger::log(QStringLiteral("Web reference: %1 (%2)").arg(QLatin1String(what), QString::number(quint32(result), 16)));
    }

    /// Lets go of everything
    void close()
    {
        gone = true;
        if (reading) reading->stop();
        if (session) {
            ComPtr<ABI::Windows::Foundation::IClosable> closable;
            if (SUCCEEDED(session->QueryInterface(IID_PPV_ARGS(&closable)))) closable->Close();
        }
        if (pool) {
            ComPtr<ABI::Windows::Foundation::IClosable> closable;
            if (SUCCEEDED(pool->QueryInterface(IID_PPV_ARGS(&closable)))) closable->Close();
        }
        session.Reset();
        pool.Reset();
        copy.Reset();
        view.Reset();
        composition.Reset();
        if (controller) controller->Close();
        controller.Reset();
        root.Reset();
    }

    void fail(const char *what, HRESULT result)
    {
        if (gone) return;
        log(what, result);
        gone = true;
        // out of Windows' call first: what made it goes, and the page may be deleted by who hears of it
        QTimer::singleShot(0, q, [this]() {
            close();
            // a copy: who hears of it clears it
            if (const std::function<void()> tell = q->failed) tell();
        });
    }

    /// Gives the keyboard back to the window, unless \p always is unset and something on the page is being typed in or chosen
    static void releaseKeys(std::shared_ptr<Private> d, bool always);
    static void start(std::shared_ptr<Private> d);
    static void makeController(std::shared_ptr<Private> d);
    static void ready(std::shared_ptr<Private> d);
    bool capture(std::shared_ptr<Private> d);
    void layout();
    void frameArrived();
    void read();
};

bool WebReference::available()
{
    static const bool found = []() {
        if (!loader()) return false;
        using Version = HRESULT(STDAPICALLTYPE *)(PCWSTR, LPWSTR *);
        auto version = reinterpret_cast<Version>(reinterpret_cast<void *>(GetProcAddress(loader(), "GetAvailableCoreWebView2BrowserVersionString")));
        LPWSTR text = nullptr;
        const bool there = version && SUCCEEDED(version(nullptr, &text)) && text;
        CoTaskMemFree(text);
        return there;
    }();
    return found;
}

WebReference::WebReference(const QString &path, QWidget *host)
    : QObject(host)
    , d(std::make_shared<Private>())
{
    d->path = path;
    d->host = host;
    d->q = this;
    d->reading = new QTimer(this);
    d->reading->setSingleShot(true);
    d->reading->setInterval(1);
    connect(d->reading, &QTimer::timeout, this, [this]() { d->read(); });
    qApp->installEventFilter(this);
}

WebReference::~WebReference()
{
    d->q = nullptr;
    d->reading = nullptr;
    d->close();
}

bool WebReference::eventFilter(QObject *watched, QEvent *event)
{
    // a press anywhere else ends typing on the page
    if ((event->type() == QEvent::MouseButtonPress || event->type() == QEvent::TabletPress) && d->controller && watched->isWidgetType()
        && watched != d->host) {
        Private::releaseKeys(d, true);
    }
    return false;
}

QImage WebReference::frame() const
{
    return d->frame;
}

Qt::CursorShape WebReference::cursor() const
{
    return d->cursor;
}

void WebReference::place(const QRect &area)
{
    d->area = area;
    d->layout();
    if (d->shown && !d->controller) Private::start(d);
}

void WebReference::setShown(bool shown)
{
    if (d->shown == shown) return;
    d->shown = shown;
    if (d->controller) d->controller->put_IsVisible(shown);
    d->layout();
    if (shown && !d->controller) Private::start(d);
}

void WebReference::Private::start(std::shared_ptr<Private> d)
{
    if (d->starting || d->gone || d->area.isEmpty() || !d->window()) return;
    d->starting = true;
    if (!available() || !prepareGraphics()) {
        d->fail("no web view or graphics", E_NOTIMPL);
        return;
    }
    if (shared().environment) {
        makeController(d);
        return;
    }
    using Create = HRESULT(STDAPICALLTYPE *)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions *, ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *);
    auto create = reinterpret_cast<Create>(reinterpret_cast<void *>(GetProcAddress(loader(), "CreateCoreWebView2EnvironmentWithOptions")));
    const QString folder = QDir::toNativeSeparators(KisProfile::tempFolder() + QStringLiteral("/web"));
    QDir().mkpath(folder);
    using Done = Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, HRESULT, ICoreWebView2Environment *>;
    const ComPtr<Options> options = made<Options>();
    const ComPtr<Done> done = made<Done>(IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, [d](HRESULT result, ICoreWebView2Environment *environment) {
        if (d->gone) return S_OK;
        if (SUCCEEDED(result) && environment && !shared().environment) {
            result = environment->QueryInterface(IID_ICoreWebView2Environment3, reinterpret_cast<void **>(shared().environment.GetAddressOf()));
        }
        if (FAILED(result) || !shared().environment) d->fail("no environment", result);
        else makeController(d);
        return S_OK;
    });
    const HRESULT result = create ? create(nullptr, wide(folder), options.Get(), done.Get()) : E_NOTIMPL;
    if (FAILED(result)) d->fail("environment refused", result);
}

void WebReference::Private::makeController(std::shared_ptr<Private> d)
{
    d->parent = d->window();
    using Done = Callback<ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler, HRESULT, ICoreWebView2CompositionController *>;
    const ComPtr<Done> done = made<Done>(IID_ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler, [d](HRESULT result, ICoreWebView2CompositionController *composition) {
        if (SUCCEEDED(result) && composition) {
            composition->QueryInterface(IID_ICoreWebView2Controller, reinterpret_cast<void **>(d->controller.ReleaseAndGetAddressOf()));
            d->composition = composition;
        }
        if (d->gone) {
            // taken away while it was made
            d->close();
            return S_OK;
        }
        if (!d->controller) d->fail("no view", result);
        else ready(d);
        return S_OK;
    });
    const HRESULT result = d->parent ? shared().environment->CreateCoreWebView2CompositionController(d->parent, done.Get()) : E_HANDLE;
    if (FAILED(result)) {
        // the browser ended since: the next page starts another
        shared().environment.Reset();
        d->fail("view refused", result);
    }
}

void WebReference::Private::ready(std::shared_ptr<Private> d)
{
    if (FAILED(d->controller->get_CoreWebView2(&d->view)) || !d->view || !d->capture(d)) {
        d->fail("no picture of the page", E_FAIL);
        return;
    }
    ICoreWebView2 *view = d->view.Get();
    EventRegistrationToken token;

    ComPtr<ICoreWebView2Settings> settings;
    if (SUCCEEDED(view->get_Settings(&settings))) {
        settings->put_AreDevToolsEnabled(FALSE);
        settings->put_AreDefaultContextMenusEnabled(FALSE);
        settings->put_AreDefaultScriptDialogsEnabled(FALSE);
        settings->put_AreHostObjectsAllowed(FALSE);
        settings->put_IsStatusBarEnabled(FALSE);
        settings->put_IsWebMessageEnabled(FALSE);
        settings->put_IsBuiltInErrorPageEnabled(FALSE);
        ComPtr<ICoreWebView2Settings8> more;
        if (SUCCEEDED(settings->QueryInterface(IID_ICoreWebView2Settings8, reinterpret_cast<void **>(more.GetAddressOf())))) {
            more->put_AreBrowserAcceleratorKeysEnabled(FALSE);
            more->put_IsPasswordAutosaveEnabled(FALSE);
            more->put_IsGeneralAutofillEnabled(FALSE);
            more->put_IsSwipeNavigationEnabled(FALSE);
            // it would ask Microsoft about each page
            more->put_IsReputationCheckingRequired(FALSE);
        }
    }

    const QFileInfo file(d->path);
    const QString address = QStringLiteral("https://") + pageHost + QLatin1Char('/') + QString::fromLatin1(QUrl::toPercentEncoding(file.fileName()));
    ComPtr<ICoreWebView2_4> folders;
    HRESULT result = view->QueryInterface(IID_ICoreWebView2_4, reinterpret_cast<void **>(folders.GetAddressOf()));
    if (SUCCEEDED(result)) {
        result = folders->SetVirtualHostNameToFolderMapping(wide(pageHost), wide(QDir::toNativeSeparators(file.absolutePath())),
                                                            COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY_CORS);
        using Download = Callback<ICoreWebView2DownloadStartingEventHandler, ICoreWebView2 *, ICoreWebView2DownloadStartingEventArgs *>;
        folders->add_DownloadStarting(made<Download>(IID_ICoreWebView2DownloadStartingEventHandler, [](ICoreWebView2 *, ICoreWebView2DownloadStartingEventArgs *args) {
            return args->put_Cancel(TRUE);
        }).Get(), &token);
    }
    if (FAILED(result)) {
        d->fail("no folder for the page", result);
        return;
    }

    // it stays the page it is: only its own address, with what comes after a #
    using Navigation = Callback<ICoreWebView2NavigationStartingEventHandler, ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *>;
    view->add_NavigationStarting(made<Navigation>(IID_ICoreWebView2NavigationStartingEventHandler, [address](ICoreWebView2 *, ICoreWebView2NavigationStartingEventArgs *args) {
        LPWSTR text = nullptr;
        args->get_Uri(&text);
        const QString to = QString::fromWCharArray(text ? text : L"");
        CoTaskMemFree(text);
        const bool same = QUrl(to).adjusted(QUrl::RemoveFragment | QUrl::RemoveQuery) == QUrl(address);
        return same ? S_OK : args->put_Cancel(TRUE);
    }).Get(), &token);
    using Popup = Callback<ICoreWebView2NewWindowRequestedEventHandler, ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *>;
    view->add_NewWindowRequested(made<Popup>(IID_ICoreWebView2NewWindowRequestedEventHandler, [](ICoreWebView2 *, ICoreWebView2NewWindowRequestedEventArgs *args) {
        return args->put_Handled(TRUE);
    }).Get(), &token);
    using Permission = Callback<ICoreWebView2PermissionRequestedEventHandler, ICoreWebView2 *, ICoreWebView2PermissionRequestedEventArgs *>;
    view->add_PermissionRequested(made<Permission>(IID_ICoreWebView2PermissionRequestedEventHandler, [](ICoreWebView2 *, ICoreWebView2PermissionRequestedEventArgs *args) {
        return args->put_State(COREWEBVIEW2_PERMISSION_STATE_DENY);
    }).Get(), &token);

    using Failure = Callback<ICoreWebView2ProcessFailedEventHandler, ICoreWebView2 *, ICoreWebView2ProcessFailedEventArgs *>;
    view->add_ProcessFailed(made<Failure>(IID_ICoreWebView2ProcessFailedEventHandler, [d](ICoreWebView2 *, ICoreWebView2ProcessFailedEventArgs *args) {
        COREWEBVIEW2_PROCESS_FAILED_KIND kind = COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED;
        args->get_ProcessFailedKind(&kind);
        if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED) shared().environment.Reset();
        // the others start again by themselves
        else if (kind != COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED) return S_OK;
        d->fail("the page's process ended", HRESULT(kind));
        return S_OK;
    }).Get(), &token);

    using Cursor = Callback<ICoreWebView2CursorChangedEventHandler, ICoreWebView2CompositionController *, IUnknown *>;
    d->composition->add_CursorChanged(made<Cursor>(IID_ICoreWebView2CursorChangedEventHandler, [d](ICoreWebView2CompositionController *composition, IUnknown *) {
        UINT32 id = 0;
        if (!d->q || d->gone || FAILED(composition->get_SystemCursorId(&id))) return S_OK;
        d->cursor = cursorOf(id);
        if (d->q->cursorChanged) d->q->cursorChanged();
        return S_OK;
    }).Get(), &token);

    result = view->Navigate(wide(address));
    if (FAILED(result)) d->fail("page refused", result);
}

void WebReference::Private::releaseKeys(std::shared_ptr<Private> d, bool always)
{
    auto release = [](const std::shared_ptr<Private> &d) {
        // only from the page: a field of the program's own may have the keys by now
        const HWND window = d->parent;
        const HWND focus = GetFocus();
        if (window && focus && focus != window && GetActiveWindow() == window && IsChild(window, focus)) SetFocus(window);
    };
    if (always || !d->view) {
        release(d);
        return;
    }
    using Done = Callback<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>;
    d->view->ExecuteScript(L"(() => { let e = document.activeElement; while (e && e.shadowRoot && e.shadowRoot.activeElement) e = e.shadowRoot.activeElement;"
                           L" return !!e && (e.isContentEditable || /^(TEXTAREA|SELECT|IFRAME)$/.test(e.tagName) || (e.tagName === 'INPUT'"
                           L" && !/^(range|checkbox|radio|button|submit|reset|image|file|color)$/.test(e.type))); })()",
                           made<Done>(IID_ICoreWebView2ExecuteScriptCompletedHandler, [d, release](HRESULT, LPCWSTR result) {
        if (!d->gone && (!result || wcscmp(result, L"true") != 0)) release(d);
        return S_OK;
    }).Get());
}

bool WebReference::Private::capture(std::shared_ptr<Private> d)
{
    Shared &s = shared();
    ComPtr<Composition::IContainerVisual> container;
    ComPtr<Capture::IGraphicsCaptureItemStatics> items;
    ComPtr<Capture::IDirect3D11CaptureFramePoolStatics> pools;
    ComPtr<Capture::IGraphicsCaptureItem> item;
    if (FAILED(s.compositor->CreateContainerVisual(&container)) || FAILED(container->QueryInterface(IID_PPV_ARGS(&root)))) return false;
    layout();
    composition->put_RootVisualTarget(container.Get());
    if (FAILED(factory(L"Windows.Graphics.Capture.GraphicsCaptureItem", IID_PPV_ARGS(&items)))
        || FAILED(factory(L"Windows.Graphics.Capture.Direct3D11CaptureFramePool", IID_PPV_ARGS(&pools)))
        || FAILED(items->CreateFromVisual(root.Get(), &item))
        || FAILED(pools->Create(s.winrtDevice.Get(), ABI::Windows::Graphics::DirectX::DirectXPixelFormat_B8G8R8A8UIntNormalized, 2,
                                {size.width(), size.height()}, &pool))
        || FAILED(pool->CreateCaptureSession(item.Get(), &session))) {
        return false;
    }
    using Arrived = ABI::Windows::Foundation::ITypedEventHandler<Capture::Direct3D11CaptureFramePool *, IInspectable *>;
    using Handler = Callback<Arrived, Capture::IDirect3D11CaptureFramePool *, IInspectable *>;
    EventRegistrationToken token;
    pool->add_FrameArrived(made<Handler>(__uuidof(Arrived), [weak = std::weak_ptr<Private>(d)](Capture::IDirect3D11CaptureFramePool *, IInspectable *) {
        if (auto d = weak.lock()) d->frameArrived();
        return S_OK;
    }).Get(), &token);
    // the pointer is drawn by the window; as many frames as the screen shows, not 60
    ComPtr<Capture::IGraphicsCaptureSession2> cursor;
    if (SUCCEEDED(session->QueryInterface(IID_PPV_ARGS(&cursor)))) cursor->put_IsCursorCaptureEnabled(false);
    ComPtr<CaptureSession5> rate;
    if (SUCCEEDED(session->QueryInterface(IID_CaptureSession5, reinterpret_cast<void **>(rate.GetAddressOf())))) rate->put_MinUpdateInterval(10000);
    return SUCCEEDED(session->StartCapture());
}

void WebReference::Private::layout()
{
    if (!controller || gone || area.isEmpty()) return;
    const HWND now = window();
    if (now && now != parent) {
        parent = now;
        controller->put_ParentWindow(now);
    }
    // where it is in the window places the lists a page opens; the pixels and the pointer are the page's own
    const QPoint corner = host ? (QPointF(host->mapTo(host->window(), area.topLeft())) * scale()).toPoint() : QPoint();
    const QSize wanted = pixels();
    ComPtr<ICoreWebView2Controller3> sized;
    if (SUCCEEDED(controller->QueryInterface(IID_ICoreWebView2Controller3, reinterpret_cast<void **>(sized.GetAddressOf())))) {
        sized->put_ShouldDetectMonitorScaleChanges(FALSE);
        sized->put_RasterizationScale(scale() * (host ? host->logicalDpiX() / 96.0 : 1.0));
    }
    controller->put_Bounds({corner.x(), corner.y(), corner.x() + wanted.width(), corner.y() + wanted.height()});
    controller->put_IsVisible(shown);
    if (root) root->put_Size({float(wanted.width()), float(wanted.height())});
    if (size == wanted) return;
    size = wanted;
    if (pool) {
        pool->Recreate(shared().winrtDevice.Get(), ABI::Windows::Graphics::DirectX::DirectXPixelFormat_B8G8R8A8UIntNormalized, 2,
                       {size.width(), size.height()});
    }
}

void WebReference::Private::frameArrived()
{
    if (gone || !pool) return;
    // only the newest counts
    ComPtr<Capture::IDirect3D11CaptureFrame> newest;
    while (true) {
        ComPtr<Capture::IDirect3D11CaptureFrame> next;
        if (FAILED(pool->TryGetNextFrame(&next)) || !next) break;
        newest = next;
    }
    ComPtr<Direct3D::IDirect3DSurface> surface;
    ComPtr<DxgiAccess> access;
    ComPtr<ID3D11Texture2D> texture;
    if (!newest || FAILED(newest->get_Surface(&surface))
        || FAILED(surface->QueryInterface(IID_DxgiAccess, reinterpret_cast<void **>(access.GetAddressOf())))
        || FAILED(access->GetInterface(IID_PPV_ARGS(&texture)))) {
        return;
    }
    D3D11_TEXTURE2D_DESC wanted;
    texture->GetDesc(&wanted);
    D3D11_TEXTURE2D_DESC have = {};
    if (copy) copy->GetDesc(&have);
    if (have.Width != wanted.Width || have.Height != wanted.Height) {
        wanted.Usage = D3D11_USAGE_STAGING;
        wanted.BindFlags = 0;
        wanted.MiscFlags = 0;
        wanted.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        copy.Reset();
        if (FAILED(shared().device->CreateTexture2D(&wanted, nullptr, &copy))) return;
    }
    shared().context->CopyResource(copy.Get(), texture.Get());
    shared().context->Flush();
    copying = true;
    read();
}

void WebReference::Private::read()
{
    if (gone || !copying || !copy) return;
    D3D11_MAPPED_SUBRESOURCE pixels;
    const HRESULT result = shared().context->Map(copy.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &pixels);
    if (result == DXGI_ERROR_WAS_STILL_DRAWING) {
        // the window doesn't wait for the graphics card
        reading->start();
        return;
    }
    copying = false;
    if (FAILED(result)) {
        fail("frames can't be read", result);
        return;
    }
    D3D11_TEXTURE2D_DESC desc;
    copy->GetDesc(&desc);
    if (frame.size() != QSize(int(desc.Width), int(desc.Height)) || !frame.isDetached()) {
        frame = QImage(int(desc.Width), int(desc.Height), QImage::Format_ARGB32_Premultiplied);
    }
    if (!frame.isNull()) {
        for (int y = 0; y < frame.height(); y++) {
            memcpy(frame.scanLine(y), static_cast<const uchar *>(pixels.pData) + size_t(y) * pixels.RowPitch, size_t(frame.width()) * 4);
        }
    }
    shared().context->Unmap(copy.Get(), 0);
    if (q && q->painted) q->painted();
}

void WebReference::mouse(QMouseEvent *event)
{
    if (!d->composition) return;
    const QPointF at = (event->localPos() - QPointF(d->area.topLeft())) * d->scale();
    const bool twice = event->type() == QEvent::MouseButtonDblClick;
    const bool down = twice || event->type() == QEvent::MouseButtonPress;
    COREWEBVIEW2_MOUSE_EVENT_KIND kind = COREWEBVIEW2_MOUSE_EVENT_KIND_MOVE;
    if (event->type() != QEvent::MouseMove) {
        switch (event->button()) {
        case Qt::LeftButton:
            kind = twice ? COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_DOUBLE_CLICK
                : down   ? COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_DOWN
                         : COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_UP;
            break;
        case Qt::RightButton:
            kind = twice ? COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_DOUBLE_CLICK
                : down   ? COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_DOWN
                         : COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_UP;
            break;
        case Qt::MiddleButton:
            kind = twice ? COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_DOUBLE_CLICK
                : down   ? COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_DOWN
                         : COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_UP;
            break;
        default:
            return;
        }
    }
    int keys = COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_NONE;
    if (event->buttons() & Qt::LeftButton) keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_LEFT_BUTTON;
    if (event->buttons() & Qt::RightButton) keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_RIGHT_BUTTON;
    if (event->buttons() & Qt::MiddleButton) keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_MIDDLE_BUTTON;
    if (event->modifiers() & Qt::ShiftModifier) keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_SHIFT;
    if (event->modifiers() & Qt::ControlModifier) keys |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_CONTROL;
    d->composition->SendMouseInput(kind, COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS(keys), 0, {qRound(at.x()), qRound(at.y())});
    // a press takes the keyboard to the page, and with it the program's shortcuts
    if (event->type() == QEvent::MouseButtonRelease) Private::releaseKeys(d, false);
}

void WebReference::wheel(QWheelEvent *event)
{
    if (!d->composition) return;
    const QPointF at = (event->position() - QPointF(d->area.topLeft())) * d->scale();
    const int keys = event->modifiers() & Qt::ControlModifier ? COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_CONTROL : COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_NONE;
    const QPoint turn = event->angleDelta();
    const POINT point = {qRound(at.x()), qRound(at.y())};
    if (turn.y()) d->composition->SendMouseInput(COREWEBVIEW2_MOUSE_EVENT_KIND_WHEEL, COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS(keys), UINT32(turn.y()), point);
    if (turn.x()) d->composition->SendMouseInput(COREWEBVIEW2_MOUSE_EVENT_KIND_HORIZONTAL_WHEEL, COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS(keys), UINT32(-turn.x()), point);
}

void WebReference::leave()
{
    if (d->composition) d->composition->SendMouseInput(COREWEBVIEW2_MOUSE_EVENT_KIND_LEAVE, COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_NONE, 0, {0, 0});
}

#else // no web view to build against: pages are refused

struct WebReference::Private {
};

bool WebReference::available()
{
    return false;
}

WebReference::WebReference(const QString &, QWidget *host)
    : QObject(host)
{
}

WebReference::~WebReference() = default;
bool WebReference::eventFilter(QObject *, QEvent *) { return false; }
void WebReference::place(const QRect &) { }
void WebReference::setShown(bool) { }
QImage WebReference::frame() const { return QImage(); }
void WebReference::mouse(QMouseEvent *) { }
void WebReference::wheel(QWheelEvent *) { }
void WebReference::leave() { }
Qt::CursorShape WebReference::cursor() const { return Qt::ArrowCursor; }

#endif
