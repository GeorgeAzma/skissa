/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisClipStudioKeys.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QVariant>

#include <functional>

namespace
{

/// Its commands, what they are here and the keys it comes with
struct Command {
    const char *there;
    const char *here;
    const char *keys;
};
const Command commandList[] = {
    {"undo", "edit_undo", "Ctrl+Z"},
    {"redo", "edit_redo", "Ctrl+Y; Ctrl+Shift+Z"},
    {"cut", "edit_cut", "Ctrl+X; F2"},
    {"copy", "edit_copy", "Ctrl+C; F3"},
    {"paste", "edit_paste", "Ctrl+V; F4"},
    {"clear", "clear", "Del; Backspace; Ctrl+Del; Ctrl+Backspace"},
    {"editpaint", "fill_selection_foreground_color", "Alt+Del; Alt+Backspace"},
    {"filterhsv", "krita_filter_hsvadjustment", "Ctrl+U"},
    {"filterinvert", "krita_filter_invert", "Ctrl+I"},
    {"transformstretch", "KisToolTransform", "Ctrl+T"},
    {"transformfree", "KisToolTransform", "Ctrl+Shift+T"},
    {"layernew", "add_new_paint_layer", "Ctrl+Shift+N"},
    {"layerfoldernewandinsert", "create_quick_group", "Ctrl+G"},
    {"layercancelfolder", "quick_ungroup", "Ctrl+Shift+G"},
    {"layerchangebelowclip", "create_quick_clipping_group", "Ctrl+Alt+G"},
    {"layermergelowerlayer", "merge_layer", "Ctrl+E"},
    {"layermergeselectedlayer", "merge_layer", "Alt+Shift+E"},
    {"layerselectupperlayer", "activateNextLayer", "Alt+]"},
    {"layerselectlowerlayer", "activatePreviousLayer", "Alt+["},
    {"selectall", "select_all", "Ctrl+A"},
    {"selectdeselect", "deselect", "Ctrl+D"},
    {"selectreselect", "reselect", "Ctrl+Shift+D"},
    {"selectinvert", "invert_selection", "Ctrl+Shift+I; Shift+F7"},
    {"viewreversehorz", "mirror_canvas", ""},
    {"viewrotateleft", "rotate_canvas_left", "-"},
    {"viewrotateright", "rotate_canvas_right", "^"},
    {"viewzoomin", "view_zoom_in", "Ctrl++"},
    {"viewzoomout", "view_zoom_out", "Ctrl+-"},
    {"viewpixelsize", "zoom_to_100pct", "Ctrl+Alt+0"},
    {"viewwholesize", "studio_fit_view", "Ctrl+0"},
    {"viewreset", "reset_canvas_rotation", "Ctrl+@"},
    {"viewrulerbar", "view_ruler", "Ctrl+R"},
    {"viewsnapgrid", "view_snap_to_grid", "Ctrl+3"},
    {"toolopacityminus", "decrease_opacity", "Ctrl+["},
    {"toolopacityplus", "increase_opacity", "Ctrl+]"},
    {"toolbrushflowminus", "decrease_flow", "Ctrl+Shift+O"},
    {"toolbrushflowplus", "increase_flow", "Ctrl+Shift+P"},
    {"toolsizeprevious", "decrease_brush_size", "["},
    {"toolsizenext", "increase_brush_size", "]"},
    {"subtoolprevioussubtool", "previous_favorite_preset", ","},
    {"subtoolnextsubtool", "next_favorite_preset", "."},
    {"applicationchangecurrentcolor", "toggle_fg_bg", "X"},
    {"applicationchangecolortransparent", "erase_action", "C"},
    {"filenew", "file_new", "Ctrl+N"},
    {"fileopen", "file_open", "Ctrl+O"},
    {"fileclose", "file_close", "Ctrl+W"},
    {"filesave", "file_save", "Ctrl+S"},
    {"filesaveas", "file_save_as", "Ctrl+Shift+S; Alt+Shift+S"},
};

/// Its tools by the number each has in any language, what they are here and their letter. Tools of one letter take
/// turns there; here the first of them has it
struct Tool {
    int there;
    const char *here;
    char key;
};
constexpr int rotateTool = 203;
constexpr int pickLayerTool = 211;
const Tool toolList[] = {
    {20, "KritaShape/KisToolBrush", 'P'},   {21, "KritaShape/KisToolBrush", 'P'},
    {22, "KritaShape/KisToolBrush", 'B'},   {23, "KritaShape/KisToolBrush", 'B'},
    {25, "erase_action", 'E'},              {26, "studio_slot_blend", 'J'},
    {30, "KritaFill/KisToolFill", 'G'},     {31, "KritaFill/KisToolGradient", 'G'},
    {14, "KisToolSelectOutline", 'M'},      {231, "KisToolSelectOutline", 0},
    {15, "KisToolSelectContiguous", 'W'},   {16, "KritaSelected/KisToolColorSampler", 'I'},
    {38, "KritaTransform/KisToolMove", 'K'}, {210, "InteractionTool", 'O'},
    {32, "KritaShape/KisToolLine", 'U'},    {35, "SvgTextTool", 'T'},
    {37, "PathTool", 'Y'},                  {202, "PanTool", 'H'},
    {200, "ZoomTool", 'Z'},                 {27, "KisToolTransform", 'J'},
    {rotateTool, "", 'R'},                  {pickLayerTool, "", 'D'},
};

/// The folder of the newest version's settings
QString folder()
{
#ifdef Q_OS_MACOS
    const QString all = QDir::homePath() + QStringLiteral("/Library/CELSYS");
#else
    const QString all = qEnvironmentVariable("APPDATA") + QStringLiteral("/CELSYSUserData/CELSYS");
#endif
    const QStringList versions = QDir(all).entryList({QStringLiteral("CLIPStudioPaintVer*")}, QDir::Dirs, QDir::Name | QDir::Reversed);
    return versions.isEmpty() ? QString() : all + QLatin1Char('/') + versions.first();
}

/// Runs \p query on a copy of \p file, so the program's own is never opened; false if there was nothing to read
bool query(const QString &file, const QString &query, const std::function<void(const QSqlQuery &)> &row)
{
    QTemporaryDir temporary;
    const QString copy = temporary.filePath(QStringLiteral("copy.sqlite"));
    if (!temporary.isValid() || !QFile::copy(file, copy)) return false;
    const QString connection = QStringLiteral("skissa-clip-studio");
    bool any = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        db.setDatabaseName(copy);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        if (db.open()) {
            QSqlQuery q(db);
            q.exec(query);
            while (q.next()) {
                row(q);
                any = true;
            }
        }
    }
    QSqlDatabase::removeDatabase(connection);
    return any;
}

/// A key as it is written there, with the modifiers (1 Alt, 2 Shift, 4 Ctrl), as one here; empty if there is none
QString keyText(const QString &key, int modifiers)
{
    static const QHash<QString, QString> named = {
        {QStringLiteral("DELETE"), QStringLiteral("Del")},
        {QStringLiteral("BACKSPACE"), QStringLiteral("Backspace")},
        {QStringLiteral("NUM+"), QStringLiteral("+")},
        {QStringLiteral("NUM-"), QStringLiteral("-")},
    };
    const QString name = named.value(key, key);
    const QString text = (modifiers & 4 ? QStringLiteral("Ctrl+") : QString()) + (modifiers & 1 ? QStringLiteral("Alt+") : QString())
        + (modifiers & 2 ? QStringLiteral("Shift+") : QString()) + name;
    const QKeySequence sequence = QKeySequence::fromString(text, QKeySequence::PortableText);
    if (sequence.isEmpty() || (sequence[0] & ~int(Qt::KeyboardModifierMask)) == Qt::Key_unknown) return QString();
    return sequence.toString(QKeySequence::PortableText);
}

} // namespace

KisClipStudioKeys KisClipStudioKeys::read()
{
    const QString own = folder();
    QHash<QString, QStringList> commandKeys;
    const bool ownCommands = !own.isEmpty()
        && query(own + QStringLiteral("/Shortcut/default.khc"),
                 QStringLiteral("SELECT menucommand, shortcut, modifier FROM shortcutmenu WHERE shortcut IS NOT NULL"), [&](const QSqlQuery &q) {
                     const QString key = keyText(q.value(1).toString(), q.value(2).toInt());
                     if (!key.isEmpty()) commandKeys[q.value(0).toString()] << key;
                 });
    QHash<int, int> toolKeys;
    const bool ownTools = !own.isEmpty()
        && query(own + QStringLiteral("/Tool/EditImageTool.todb"),
                 QStringLiteral("SELECT NodeDefaultIdentifier, NodeShortCutKey FROM Node WHERE NodeShortCutKey > 0"), [&](const QSqlQuery &q) {
                     // letters from A as 1; the rest aren't known
                     const int key = q.value(1).toInt();
                     if (key <= 26 && !toolKeys.contains(q.value(0).toInt())) toolKeys.insert(q.value(0).toInt(), 'A' + key - 1);
                 });

    KisClipStudioKeys keys;
    QStringList order;
    QHash<QString, QStringList> given;
    QSet<QString> taken;
    auto give = [&](const QString &command, const QString &key) {
        if (taken.contains(key)) return;
        taken << key;
        if (!given.contains(command)) order << command;
        given[command] << key;
    };
    for (const Command &command : commandList) {
        const QStringList there = ownCommands ? commandKeys.value(QLatin1String(command.there))
                                              : QString::fromLatin1(command.keys).split(QStringLiteral("; "), Qt::SkipEmptyParts);
        for (const QString &key : there) give(QLatin1String(command.here), key);
    }
    for (const Tool &tool : toolList) {
        const int key = ownTools ? toolKeys.value(tool.there) : tool.key;
        if (!key || taken.contains(QChar(key))) continue;
        if (tool.there == rotateTool) keys.rotate = Qt::Key(key);
        else if (tool.there == pickLayerTool) keys.pickLayer = Qt::Key(key);
        else give(QLatin1String(tool.here), QChar(key));
    }
    // its keys for a Japanese keyboard, where these are on others
    const QHash<QString, QStringList> beside = {{QStringLiteral("rotate_canvas_right"), {QStringLiteral("=")}},
                                                {QStringLiteral("view_zoom_in"), {QStringLiteral("Ctrl++"), QStringLiteral("Ctrl+=")}}};
    for (auto it = beside.constBegin(); it != beside.constEnd(); ++it) {
        if (!given.contains(it.key())) continue;
        for (const QString &key : it.value()) give(it.key(), key);
    }
    for (const QString &command : qAsConst(order)) keys.commands << qMakePair(command, given.value(command).join(QStringLiteral("; ")));
    return keys;
}
