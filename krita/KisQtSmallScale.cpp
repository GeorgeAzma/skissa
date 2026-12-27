/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "KisQtSmallScale.h"

#include <QVector>
#include <QtGlobal>

#include <cstring>

#include <windows.h>

bool KisQtSmallScale::allow()
{
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0) && defined(Q_PROCESSOR_X86_64)
    static bool done = false;
    if (done) return true;
    const auto *base = reinterpret_cast<const uchar *>(GetModuleHandleW(L"Qt5Gui.dll"));
    if (!base) return false;
    const auto *headers = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + reinterpret_cast<const IMAGE_DOS_HEADER *>(base)->e_lfanew);
    const uchar *const end = base + headers->OptionalHeader.SizeOfImage;
    const IMAGE_SECTION_HEADER *section = IMAGE_FIRST_SECTION(headers);
    const uchar *code = nullptr;
    quint32 length = 0;
    for (int i = 0; i < headers->FileHeader.NumberOfSections; i++, section++) {
        if (std::memcmp(section->Name, ".text", 6) != 0) continue;
        code = base + section->VirtualAddress;
        length = section->Misc.VirtualSize;
    }
    if (!code) return false;

    // Both follow the ratio read from its scaled value, mulsd xmmN, [rip + a] where a holds 1 / 65536:
    // maxsd xmmN, [1.0], the limit itself; and in QPainter::begin(), ucomisd xmmN, [1.0] and a jump past setting the
    // painter's scale unless it is above 1
    constexpr int size = 8;
    auto operand = [base, end](const uchar *instruction) {
        qint32 offset;
        std::memcpy(&offset, instruction + 4, sizeof(offset));
        const uchar *at = instruction + size + offset;
        double value = 0;
        if (at >= base && at + sizeof(value) <= end) std::memcpy(&value, at, sizeof(value));
        return value;
    };
    QVector<uchar *> limits;
    QVector<uchar *> skips;
    for (const uchar *at = code; at + 2 * size + 2 <= code + length; at++) {
        const uchar *next = at + size;
        if (at[0] != 0xF2 || at[1] != 0x0F || at[2] != 0x59 || (at[3] & 0xC7) != 0x05) continue;
        if (next[3] != at[3] || operand(at) != 1.0 / 65536 || operand(next) != 1.0) continue;
        if (next[0] == 0xF2 && next[1] == 0x0F && next[2] == 0x5F) limits.append(const_cast<uchar *>(next));
        const uchar *jump = next + size;
        if (next[0] == 0x66 && next[1] == 0x0F && next[2] == 0x2E && jump[0] == 0x76) skips.append(const_cast<uchar *>(jump));
    }
    if (limits.isEmpty() || skips.isEmpty()) return false;

    auto clear = [](uchar *at, const uchar *nothing, SIZE_T length) {
        DWORD before = 0;
        if (!VirtualProtect(at, length, PAGE_EXECUTE_READWRITE, &before)) return false;
        std::memcpy(at, nothing, length);
        VirtualProtect(at, length, before, &before);
        FlushInstructionCache(GetCurrentProcess(), at, length);
        return true;
    };
    // nops of eight bytes and of two
    static const uchar eight[] = {0x0F, 0x1F, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00};
    static const uchar two[] = {0x66, 0x90};
    for (uchar *limit : limits) {
        if (!clear(limit, eight, sizeof(eight))) return false;
    }
    for (uchar *skip : skips) {
        if (!clear(skip, two, sizeof(two))) return false;
    }
    done = true;
    return true;
#else
    return false;
#endif
}
