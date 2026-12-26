/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisSkissaUpdater.h"

#include <QAction>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QCursor>
#include <QDir>
#include <QDirIterator>
#include <QSet>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QProcess>
#include <QSharedPointer>
#include <QTimer>
#include <QToolTip>
#include <QVersionNumber>
#include <QtConcurrent>

#include <atomic>

#include <kactioncollection.h>
#include <klocalizedstring.h>

#include "KisMainWindow.h"
#include "KisPart.h"
#include "KisProfile.h"
#include "KisSettingsRegistry.h"
#include "KisStudioItemCard.h"
#include "KisViewManager.h"
#include "kis_icon_utils.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace
{

constexpr int firstLook = 5 * 1000;
constexpr int lookEvery = 4 * 60 * 60 * 1000;
constexpr int retryAfter = 5 * 60 * 1000;
/// Written by the release script: "Skissa <version>", then every file of the release
const QString fileList = QStringLiteral("skissa-files.txt");

/// In a download of only what changed: "<sha256> <path>" for each file the version it is made for already has
const QString keptList = QStringLiteral("skissa-kept.txt");

QString installFolder()
{
    return QFileInfo(QCoreApplication::applicationDirPath() + QStringLiteral("/..")).canonicalFilePath();
}

QString readyFolder()
{
    return installFolder() + QStringLiteral(".update");
}

QString unpackFolder()
{
    return installFolder() + QStringLiteral(".unpacking");
}

/**
 * The install an update replaced, once this version has run a while: a whole release (600 MB) kept for nothing.
 * Only when every file in it is the release's own; one holding files of the user's waits for the next update,
 * which keeps those aside.
 */
void removeReplacedInstall()
{
    const QString old = installFolder() + QStringLiteral(".old");
    QFile list(old + QStringLiteral("/skissa-files.txt"));
    if (!list.open(QIODevice::ReadOnly | QIODevice::Text)) return;
    QSet<QString> listed;
    while (!list.atEnd()) listed.insert(QString::fromUtf8(list.readLine()).trimmed().toLower());
    list.close();
    QDirIterator files(old, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const QString relative = QDir(old).relativeFilePath(files.next()).toLower();
        if (relative != QLatin1String("skissa-files.txt") && !listed.contains(relative)) return;
    }
    QDir(old).removeRecursively();
}

QByteArray sha256Of(const QString &path)
{
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file)) return QByteArray();
    return hash.result().toHex();
}

/**
 * Completes \p folder, unpacked from a download of only what changed, with the files this install already has. A second
 * name for the same file where the disk can, so it costs no room and Windows doesn't scan it again. False when a file
 * here isn't the release's any more.
 */
bool takeKept(const QString &folder)
{
    QFile list(folder + QLatin1Char('/') + keptList);
    if (!list.exists()) return true;
    if (!list.open(QIODevice::ReadOnly)) return false;
    while (!list.atEnd()) {
        const QByteArray line = list.readLine().trimmed();
        const int space = line.indexOf(' ');
        if (space < 0) continue;
        const QString path = QString::fromUtf8(line.mid(space + 1));
        const QString here = installFolder() + QLatin1Char('/') + path;
        const QString there = folder + QLatin1Char('/') + path;
        if (path.contains(QLatin1String("..")) || sha256Of(here) != line.left(space)) return false;
        if (!QDir().mkpath(QFileInfo(there).path())) return false;
#ifdef Q_OS_WIN
        if (CreateHardLinkW(reinterpret_cast<const wchar_t *>(QDir::toNativeSeparators(there).utf16()),
                            reinterpret_cast<const wchar_t *>(QDir::toNativeSeparators(here).utf16()), nullptr)) {
            continue;
        }
#endif
        if (!QFile::copy(here, there)) return false;
    }
    list.close();
    return list.remove();
}

/// Set as the app quits, which waits for readProgramFiles()
std::atomic<bool> stopReading {false};

/**
 * Reads every program file in \p folder once. Windows' virus scan checks a program file the first time it is
 * opened, which held the update's first start up for 10–40 s; read now, the scans are over by the restart.
 * Renaming the folder in the swap keeps them done.
 */
void readProgramFiles(const QString &folder)
{
    QDirIterator files(folder, {QStringLiteral("*.dll"), QStringLiteral("*.exe"), QStringLiteral("*.pyd")}, QDir::Files,
                       QDirIterator::Subdirectories);
    QByteArray buffer(1 << 20, Qt::Uninitialized);
    while (files.hasNext() && !stopReading) {
        QFile file(files.next());
        if (!file.open(QIODevice::ReadOnly)) continue;
        while (!stopReading && file.read(buffer.data(), buffer.size()) > 0) {
        }
    }
}

/// The version a release's folder holds, empty when it isn't one
QString versionIn(const QString &folder)
{
    QFile list(folder + QLatin1Char('/') + fileList);
    if (!list.open(QIODevice::ReadOnly)) return QString();
    const QString first = QString::fromUtf8(list.readLine()).trimmed();
    return first.startsWith(QLatin1String("Skissa ")) ? first.mid(7) : QString();
}

/// Whether every file a release lists is in its folder
bool isComplete(const QString &folder)
{
    QFile list(folder + QLatin1Char('/') + fileList);
    if (!list.open(QIODevice::ReadOnly)) return false;
    list.readLine();
    while (!list.atEnd()) {
        const QString file = QString::fromUtf8(list.readLine()).trimmed();
        if (!file.isEmpty() && !QFileInfo::exists(folder + QLatin1Char('/') + file)) return false;
    }
    return true;
}

bool isNewer(const QString &version, const QString &than)
{
    return QVersionNumber::compare(QVersionNumber::fromString(version), QVersionNumber::fromString(than)) > 0;
}

/// Waits for the app to end, then swaps the folders; run by PowerShell from the profile folder
const char applyScript[] = R"ps(param([int]$Id, [string]$Install, [switch]$Relaunch)
# a folder this script is in can't be renamed
Set-Location -LiteralPath $PSScriptRoot
$update = "$Install.update"
$old = "$Install.old"
$log = Join-Path $PSScriptRoot 'update.log'
function Note($text) { Add-Content -LiteralPath $log -Value ('{0:yyyy-MM-dd HH:mm:ss} {1}' -f (Get-Date), $text) }
function Move-Folder($from, $to, $tries = 60) {
    for ($i = 0; $i -lt $tries; $i++) {
        try { [IO.Directory]::Move($from, $to); return $true } catch { Start-Sleep -Milliseconds 500 }
    }
    $false
}
# what is in $from into $to, all of it or none
function Move-Contents($from, $to) {
    New-Item -ItemType Directory -Force -Path $to | Out-Null
    $moved = @()
    foreach ($item in Get-ChildItem -LiteralPath $from -Force) {
        if (-not (Move-Folder $item.FullName (Join-Path $to $item.Name))) {
            foreach ($name in $moved) { Move-Folder (Join-Path $to $name) (Join-Path $from $name) | Out-Null }
            return $false
        }
        $moved += $item.Name
    }
    $true
}
# files in a release's folder that the release didn't bring: the user's
function Strays($folder) {
    $listed = @{}
    Get-Content -LiteralPath (Join-Path $folder 'skissa-files.txt') | ForEach-Object { $listed[$_.ToLower()] = $true }
    Get-ChildItem -LiteralPath $folder -Recurse -File -Force | Where-Object {
        $relative = $_.FullName.Substring($folder.Length + 1).Replace('\', '/').ToLower()
        $relative -ne 'skissa-files.txt' -and -not $listed[$relative]
    }
}

# the program, if asked; after a swap that failed, as it is, without trying the swap again as it starts
function Start-Skissa([switch]$AsItIs) {
    if (-not $Relaunch) { return }
    if ($AsItIs) { $env:SKISSA_NO_SWAP = '1' }
    # a release from before the program was renamed has only krita.exe
    $program = Join-Path $Install 'bin\skissa.exe'
    if (-not (Test-Path -LiteralPath $program)) { $program = Join-Path $Install 'bin\krita.exe' }
    Start-Process -FilePath $program -WorkingDirectory $PSScriptRoot -WindowStyle Normal
}

# one swap at a time: one started while another runs waits for it, then finds only the program to start
$lock = New-Object Threading.Mutex($false, 'Local\SkissaUpdate')
try { [void]$lock.WaitOne(180000) } catch [Threading.AbandonedMutexException] { }
Wait-Process -Id $Id -Timeout 60 -ErrorAction SilentlyContinue
if (-not (Test-Path -LiteralPath (Join-Path $update 'skissa-files.txt'))) { Start-Skissa; exit }

# the version before last goes, unless something of the user's is in it
if (Test-Path -LiteralPath $old) {
    $list = Join-Path $old 'skissa-files.txt'
    if (-not (Test-Path -LiteralPath $list)) {
        # not a release: kept whole, aside, unless nothing is left in it
        if (Get-ChildItem -LiteralPath $old -Force) { Move-Folder $old ($old + '-' + (Get-Date -Format 'yyyyMMdd-HHmmss')) | Out-Null }
        else { Remove-Item -LiteralPath $old -Force -ErrorAction SilentlyContinue }
    } elseif (-not [bool](Strays $old)) {
        Remove-Item -LiteralPath $old -Recurse -Force -ErrorAction SilentlyContinue
    } else {
        # only the user's files stay aside, not a whole install for each update
        Get-Content -LiteralPath $list | Select-Object -Skip 1 | ForEach-Object {
            Remove-Item -LiteralPath (Join-Path $old $_) -Force -ErrorAction SilentlyContinue
        }
        Remove-Item -LiteralPath $list -Force -ErrorAction SilentlyContinue
        Get-ChildItem -LiteralPath $old -Recurse -Directory -Force | Sort-Object { $_.FullName.Length } -Descending |
            Where-Object { -not (Get-ChildItem -LiteralPath $_.FullName -Force) } | Remove-Item -Force -ErrorAction SilentlyContinue
        Move-Folder $old ($old + '-' + (Get-Date -Format 'yyyyMMdd-HHmmss')) | Out-Null
    }
}
# the folder itself, or what is in it while something holds the folder open (a window or a service working there)
$whole = Move-Folder $Install $old 20
if (-not $whole -and -not (Move-Contents $Install $old)) { Note "$Install is in use"; Start-Skissa -AsItIs; exit }
$placed = if ($whole) { Move-Folder $update $Install } else { Move-Contents $update $Install }
if (-not $placed) {
    if ($whole) { Move-Folder $old $Install | Out-Null } else { Move-Contents $old $Install | Out-Null }
    Note "$update couldn't take its place"
    Start-Skissa -AsItIs
    exit
}
if (-not $whole) { Remove-Item -LiteralPath $update -Force -ErrorAction SilentlyContinue }
# what the user kept in the program's folder comes along
if (Test-Path -LiteralPath (Join-Path $old 'skissa-files.txt')) {
    foreach ($file in Strays $old) {
        $target = Join-Path $Install $file.FullName.Substring($old.Length + 1)
        if (-not (Test-Path -LiteralPath $target)) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            Move-Item -LiteralPath $file.FullName -Destination $target
        }
    }
}
Note "$Install updated"
Start-Skissa
)ps";

/// Runs PowerShell with \p arguments, hidden and on its own after this process ends
bool powerShell(const QStringList &arguments)
{
    QProcess process;
    process.setProgram(qEnvironmentVariable("SystemRoot", QStringLiteral("C:\\Windows"))
                       + QStringLiteral("\\System32\\WindowsPowerShell\\v1.0\\powershell.exe"));
    process.setArguments(arguments);
    // not in the program's folder, which the update renames: Skissa started from a shortcut works in its bin folder
    process.setWorkingDirectory(KisProfile::configFolder());
#ifdef Q_OS_WIN
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
        args->flags |= CREATE_NO_WINDOW;
    });
#endif
    return process.startDetached();
}

/// Hands the swap to a script that waits for this process to end, and starts the new version after if \p relaunch
bool applyUpdate(bool relaunch)
{
    const QString script = KisProfile::configFolder() + QStringLiteral("/update.ps1");
    QFile file(script);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(applyScript) < 0) return false;
    file.close();
    QStringList arguments {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
                           QStringLiteral("-WindowStyle"), QStringLiteral("Hidden"), QStringLiteral("-File"), QDir::toNativeSeparators(script),
                           QStringLiteral("-Id"), QString::number(QCoreApplication::applicationPid()),
                           QStringLiteral("-Install"), QDir::toNativeSeparators(installFolder())};
    if (relaunch) arguments << QStringLiteral("-Relaunch");
    return powerShell(arguments);
}

class Updater : public QObject
{
public:
    enum State { Idle, Looking, Downloading, Unpacking, Ready };

    static Updater *instance()
    {
        static Updater *updater = new Updater();
        return updater;
    }

    State state {Idle};
    QString found; ///< the version being fetched or ready
    bool relaunch {false};
    QVector<QPointer<QAction>> readyActions;
    QVector<QPointer<QAction>> checkActions;
    qint64 received {0};
    qint64 total {0};
    int shownPercent {-1};
    /// The user asked for this check, so the download's progress is shown to them
    bool telling {false};
    /// The user asked while a check of its own was already on its way
    bool askedWhileLooking {false};
    /// The version whose download couldn't be unpacked
    QString unpackFailed;
    /// The version whose download of only what changed didn't fit this install: all of it is fetched
    QString changesFailed;

    void start()
    {
        if (!KisSkissaUpdater::canUpdate()) return;
        QTimer::singleShot(firstLook, this, [this]() { look(false); });
        auto *timer = new QTimer(this);
        connect(timer, &QTimer::timeout, this, [this]() { look(false); });
        timer->start(lookEvery);
    }

    /// Asks the homepage for its latest release; \p asked tells the user how it went
    void look(bool asked)
    {
        if (state == Looking || state == Downloading || state == Unpacking) {
            if (asked && state == Downloading) {
                // from now on the message follows the download
                telling = true;
                shownPercent = -1;
                progress();
            } else if (asked && state == Looking) {
                // the check on its way tells how it went
                askedWhileLooking = true;
            } else if (asked) {
                tell(i18nc("@action, %1 a version", "Getting Skissa %1 ready…", found));
            }
            return;
        }
        if (!asked && !KisSettingsRegistry::instance()->value(QStringLiteral("StudioUpdates")).toBool()) return;

        QString feed = qEnvironmentVariable("KRITA_DEV_UPDATES");
        if (!feed.isEmpty()) {
            lookAt(QUrl(feed), QUrl(), asked);
            return;
        }
        // the latest release's own description first: GitHub allows its API only 60 asks an hour from one address
        lookAt(QUrl(KisProfile::homepage() + QStringLiteral("/releases/latest/download/skissa-latest.json")),
               QUrl(KisProfile::homepage().replace(QLatin1String("https://github.com/"), QLatin1String("https://api.github.com/repos/"))
                    + QStringLiteral("/releases/latest")),
               asked);
    }

    /// Reads the release described at \p feed, or else at \p fallback
    void lookAt(const QUrl &feed, const QUrl &fallback, bool asked)
    {
        QNetworkRequest request{feed};
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        // a stalled connection fails instead of keeping the updater busy for the rest of the session
        request.setTransferTimeout(60000);
        request.setRawHeader("Accept", "application/vnd.github+json");
        request.setRawHeader("User-Agent", "Skissa/" + KisSkissaUpdater::version().toUtf8());
        const State before = state;
        state = Looking;
        QNetworkReply *reply = network.get(request);
        connect(reply, &QNetworkReply::finished, this, [this, reply, askedAtStart = asked, before, fallback]() {
            reply->deleteLater();
            state = before;
            const bool asked = askedAtStart || askedWhileLooking;
            askedWhileLooking = false;
            const QJsonObject release = reply->error() == QNetworkReply::NoError ? QJsonDocument::fromJson(reply->readAll()).object() : QJsonObject();
            QString latest = release.value(QStringLiteral("tag_name")).toString();
            if (latest.isEmpty()) {
                if (!fallback.isEmpty()) {
                    lookAt(fallback, QUrl(), asked);
                } else if (asked) {
                    tell(i18nc("@info", "Couldn't reach GitHub"));
                }
                return;
            }
            if (latest.startsWith(QLatin1Char('v'))) latest.remove(0, 1);
            if (state == Ready && !isNewer(latest, found)) {
                if (asked) tell(readyText());
                return;
            }
            if (!isNewer(latest, KisSkissaUpdater::version())) {
                if (asked) tell(i18nc("@info", "Skissa is up to date"));
                return;
            }
            // a version that couldn't be unpacked here (no room, a folder that can't be written) isn't fetched
            // again at every look this session; asked for, it is tried again
            if (!asked && latest == unpackFailed) return;
            const QJsonArray assets = release.value(QStringLiteral("assets")).toArray();
            const QString changes = QStringLiteral("Skissa-%1-changes-from-%2.zip").arg(latest, KisSkissaUpdater::version());
            const bool some = latest != changesFailed && std::any_of(assets.begin(), assets.end(), [&changes](const QJsonValue &value) {
                return value.toObject().value(QStringLiteral("name")).toString() == changes;
            });
            Q_FOREACH (const QJsonValue &value, assets) {
                const QJsonObject asset = value.toObject();
                const QString name = asset.value(QStringLiteral("name")).toString();
                const QString digest = asset.value(QStringLiteral("digest")).toString();
                // only a download with GitHub's checksum to check it against
                if (!(some ? name == changes : name.endsWith(QLatin1String("-windows-x64.zip"))) || !digest.startsWith(QLatin1String("sha256:"))) continue;
                fetch(latest, name, QUrl(asset.value(QStringLiteral("browser_download_url")).toString()),
                      asset.value(QStringLiteral("size")).toVariant().toLongLong(), digest, asked);
                return;
            }
            if (asked) tell(i18nc("@info, %1 a version", "Skissa %1 has no download for Windows", latest));
        });
    }

private:
    QNetworkAccessManager network;
    QFile download;

    Updater()
        : QObject(qApp)
    {
        connect(qApp, &QCoreApplication::aboutToQuit, this, &Updater::quitting);
        if (!KisSkissaUpdater::canUpdate()) return;
        // having started and run for two minutes, this version stands: the one it replaced goes
        QTimer::singleShot(120000, this, []() { QtConcurrent::run(removeReplacedInstall); });
        // an update unpacked in an earlier run, unless this version has caught up with it
        const QString ready = versionIn(readyFolder());
        if (!ready.isEmpty() && isNewer(ready, KisSkissaUpdater::version())) {
            state = Ready;
            found = ready;
            if (QFileInfo::exists(unpackFolder())) QtConcurrent::run([]() { QDir(unpackFolder()).removeRecursively(); });
        } else {
            // what an earlier run left, removed while the window comes up
            QtConcurrent::run([]() {
                if (QFileInfo::exists(readyFolder())) QDir(readyFolder()).removeRecursively();
                if (QFileInfo::exists(unpackFolder())) QDir(unpackFolder()).removeRecursively();
            });
        }
    }

    QString readyText() const
    {
        return i18nc("@info, %1 a version", "Restart Skissa to update to %1", found);
    }

    void tell(const QString &text)
    {
        KisMainWindow *window = KisPart::instance()->currentMainwindow();
        if (window && window->activeView()) {
            window->viewManager()->showFloatingMessage(text, QIcon());
        } else {
            QToolTip::showText(QCursor::pos(), text);
        }
    }

    /// Back to how things were: an update ready from before stays ready
    void failed()
    {
        if (telling) tell(i18nc("@info", "Couldn't download the update"));
        settled();
        found = versionIn(readyFolder());
        state = found.isEmpty() ? Idle : Ready;
    }

    /// How far the download is, on Update Skissa and, once asked for, as the message over the canvas
    void progress()
    {
        const int percent = total > 0 ? int(received * 100 / total) : 0;
        if (percent == shownPercent) return;
        shownPercent = percent;
        const QString text = i18nc("@action, %1 a version, %2 a percentage", "Downloading Skissa %1 · %2%", found, percent);
        showBusy(text, percent / 100.0);
        // the start page shows it as a bar, not as a tip under the pointer
        KisMainWindow *window = KisPart::instance()->currentMainwindow();
        if (telling && window && window->activeView()) tell(text);
    }

    /// Update Skissa as \p text, and \p progress (0 to 1, below 0 while it can't be told) for what shows it as a bar
    void showBusy(const QString &text, qreal progress)
    {
        Q_FOREACH (QPointer<QAction> action, checkActions) {
            if (!action) continue;
            action->setProperty("skissaBusy", true);
            action->setProperty("skissaProgress", progress);
            action->setProperty("skissaVersion", found);
            action->setText(text);
        }
    }

    /// Update Skissa says so again once the download is over, either way
    void settled()
    {
        telling = false;
        shownPercent = -1;
        Q_FOREACH (QPointer<QAction> action, checkActions) {
            if (!action) continue;
            action->setProperty("skissaBusy", false);
            action->setProperty("skissaProgress", QVariant());
            action->setText(i18nc("@action", "Update Skissa"));
        }
    }

    /// Downloads \p name, carrying on from what an earlier run fetched of it, and checks it against \p digest once whole
    void fetch(const QString &version, const QString &name, const QUrl &url, qint64 size, const QString &digest, bool asked)
    {
        const QString folder = KisProfile::configFolder() + QStringLiteral("/updates");
        QDir().mkpath(folder);
        // what earlier runs left of other versions goes
        Q_FOREACH (const QFileInfo &file, QDir(folder).entryInfoList(QDir::Files)) {
            if (file.fileName() != name) QFile::remove(file.absoluteFilePath());
        }
        download.setFileName(folder + QLatin1Char('/') + name);
        qint64 have = download.exists() ? download.size() : 0;
        if (have > size) {
            QFile::remove(download.fileName());
            have = 0;
        }
        if (!download.open(have > 0 ? (QIODevice::WriteOnly | QIODevice::Append) : (QIODevice::WriteOnly | QIODevice::Truncate))) {
            if (asked) tell(i18nc("@info", "Couldn't download the update"));
            return;
        }
        state = Downloading;
        found = version;
        total = size;
        received = have;
        telling = asked;
        shownPercent = -1;
        progress();
        if (have == size) {
            download.close();
            verify(digest);
            return;
        }

        QNetworkRequest request(url);
        request.setTransferTimeout(60000);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        request.setRawHeader("User-Agent", "Skissa/" + KisSkissaUpdater::version().toUtf8());
        if (have > 0) request.setRawHeader("Range", "bytes=" + QByteArray::number(have) + '-');
        QNetworkReply *reply = network.get(request);
        auto started = QSharedPointer<bool>::create(false);
        auto take = [this, reply, have, started]() {
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (status != 200 && status != 206) {
                // an error page isn't part of the file
                reply->readAll();
                return;
            }
            if (!*started) {
                *started = true;
                // a server that can't carry on sends all of it again
                if (have > 0 && status != 206) {
                    download.resize(0);
                    received = 0;
                }
            }
            const QByteArray data = reply->readAll();
            download.write(data);
            received += data.size();
            progress();
        };
        connect(reply, &QNetworkReply::readyRead, this, take);
        connect(reply, &QNetworkReply::finished, this, [this, reply, take, size, digest]() {
            reply->deleteLater();
            take();
            const bool written = download.error() == QFileDevice::NoError && download.size() == size;
            download.close();
            if (reply->error() != QNetworkReply::NoError || !written) {
                // what came stays, to carry on from once the connection may be back
                failed();
                QTimer::singleShot(retryAfter, this, [this]() { look(false); });
                return;
            }
            verify(digest);
        });
    }

    /// The whole download against GitHub's checksum, off the window's thread, then unpacked
    void verify(const QString &digest)
    {
        state = Unpacking;
        showBusy(i18nc("@action, %1 a version", "Getting Skissa %1 ready…", found), -1);
        const QString path = download.fileName();
        auto *done = new QFutureWatcher<QByteArray>(this);
        connect(done, &QFutureWatcher<QByteArray>::finished, this, [this, done, digest, path]() {
            done->deleteLater();
            if (digest.mid(7).toLatin1().toLower() != done->result()) {
                QFile::remove(path);
                failed();
                return;
            }
            unpack();
        });
        done->setFuture(QtConcurrent::run([path]() { return sha256Of(path); }));
    }

    /// Unpacked with Windows' own tar, beside the program's folder, so the swap is only renames
    void unpack()
    {
        state = Unpacking;
        QDir(unpackFolder()).removeRecursively();
        if (!QDir().mkpath(unpackFolder())) {
            QFile::remove(download.fileName());
            unpackFailed = found;
            failed();
            return;
        }
        auto *tar = new QProcess(this);
        const QString program = qEnvironmentVariable("SystemRoot", QStringLiteral("C:\\Windows")) + QStringLiteral("\\System32\\tar.exe");
        connect(tar, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [this, tar](int code, QProcess::ExitStatus status) {
            tar->deleteLater();
            QFile::remove(download.fileName());
            // thousands of files checked, moved and removed: off the window's thread
            const bool unpackedWell = code == 0 && status == QProcess::NormalExit;
            const QString version = found;
            auto *done = new QFutureWatcher<bool>(this);
            connect(done, &QFutureWatcher<bool>::finished, this, [this, done]() {
                done->deleteLater();
                if (!done->result()) {
                    if (download.fileName().contains(QLatin1String("-changes-from-"))) {
                        // the whole release instead, at once
                        const bool asked = telling;
                        changesFailed = found;
                        telling = false;
                        failed();
                        look(asked);
                        return;
                    }
                    unpackFailed = found;
                    failed();
                    return;
                }
                state = Ready;
                QtConcurrent::run([]() { readProgramFiles(readyFolder()); });
                if (telling) tell(readyText());
                settled();
                Q_FOREACH (QPointer<QAction> action, readyActions) {
                    if (action) action->setVisible(true);
                }
            });
            done->setFuture(QtConcurrent::run([unpackedWell, version]() {
                const QStringList inside = QDir(unpackFolder()).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
                const QString unpacked = inside.size() == 1 ? unpackFolder() + QLatin1Char('/') + inside.first() : QString();
                QDir(readyFolder()).removeRecursively();
                const bool ready = unpackedWell && !unpacked.isEmpty() && versionIn(unpacked) == version && takeKept(unpacked) && isComplete(unpacked)
                    && QDir().rename(unpacked, readyFolder());
                QDir(unpackFolder()).removeRecursively();
                return ready;
            }));
        });
        connect(tar, &QProcess::errorOccurred, this, [this, tar](QProcess::ProcessError error) {
            if (error != QProcess::FailedToStart) return;
            tar->deleteLater();
            QFile::remove(download.fileName());
            unpackFailed = found;
            failed();
        });
        tar->start(program, {QStringLiteral("-xf"), download.fileName(), QStringLiteral("-C"), unpackFolder()});
    }

    bool apply() { return applyUpdate(relaunch); }

    void quitting()
    {
        stopReading = true;
        // the settings on disk before anything starts that reads them
        KisSettingsRegistry::instance()->flush();
        if (state == Ready && apply()) return;
        if (!relaunch) return;
#ifdef Q_OS_WIN
        // started once this one has ended: a second one starting while this one still runs would hand itself over to it
        QString program = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
        program.replace(QLatin1Char('\''), QStringLiteral("''"));
        const QString command = QStringLiteral("Wait-Process -Id %1 -Timeout 60 -ErrorAction SilentlyContinue; Start-Process -FilePath '%2' -WorkingDirectory (Split-Path -Parent '%2') -WindowStyle Normal")
                                    .arg(QCoreApplication::applicationPid())
                                    .arg(program);
        if (powerShell({QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-WindowStyle"), QStringLiteral("Hidden"),
                        QStringLiteral("-Command"), command})) {
            return;
        }
#endif
        QProcess::startDetached(QCoreApplication::applicationFilePath(), QStringList());
    }
};

} // namespace

bool KisSkissaUpdater::startWaitingUpdate()
{
    // a start in the moments between quitting and the swap (or after a swap the folder held up) would run the old
    // version and hold its folder: the swap goes first, then the new version starts
    if (!canUpdate() || qEnvironmentVariableIsSet("SKISSA_NO_SWAP")) return false;
    const QString waiting = versionIn(readyFolder());
    return !waiting.isEmpty() && isNewer(waiting, version()) && applyUpdate(true);
}

QString KisSkissaUpdater::version()
{
    return QStringLiteral(SKISSA_VERSION);
}

bool KisSkissaUpdater::canUpdate()
{
#ifdef Q_OS_WIN
    static const bool released = QFileInfo::exists(installFolder() + QLatin1Char('/') + fileList);
    return released;
#else
    return false;
#endif
}

void KisSkissaUpdater::addActions(KisMainWindow *window)
{
    Updater *updater = Updater::instance();
    static bool started = false;
    if (!started) {
        started = true;
        updater->start();
    }

    auto add = [window](const QString &name, const QString &text, std::function<void()> run) {
        QAction *action = window->actionCollection()->action(name);
        if (action) return action;
        action = new QAction(KisIconUtils::loadIcon(QStringLiteral("studio_refresh")), text, window);
        action->setObjectName(name);
        KisStudioShortcuts::restore(action);
        window->actionCollection()->addAction(name, action);
        window->addAction(action);
        QObject::connect(action, &QAction::triggered, window, run);
        return action;
    };
    QAction *check = add(QStringLiteral("skissa_check_updates"), i18nc("@action", "Update Skissa"), [updater]() {
        updater->look(true);
    });
    check->setVisible(canUpdate());
    updater->checkActions << check;
    QAction *ready = add(QStringLiteral("skissa_restart_to_update"), i18nc("@action", "Restart to update"), []() {
        restart();
    });
    ready->setVisible(updater->state == Updater::Ready);
    updater->readyActions << ready;
}

void KisSkissaUpdater::restart()
{
    Q_FOREACH (QPointer<KisMainWindow> window, KisPart::instance()->mainWindows()) {
        if (window && !window->close()) return; // the user cancelled at an unsaved image
    }
    Updater::instance()->relaunch = true;
    QTimer::singleShot(0, qApp, &QCoreApplication::quit);
}
