/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISFILTERSTOP_H
#define KISFILTERSTOP_H

#include <atomic>
#include <exception>

#include "kritaui_export.h"

/// Ends an effect's work midway once its settings have changed, so that the next preview needn't wait for it
namespace KisFilterStop
{

/// Thrown out of the effect by check(), caught by whoever set the flag
struct KRITAUI_EXPORT Stopped : public std::exception {
    ~Stopped() override;
};

/// While it lives, this thread's effect stops when \p flag is set; none: it runs to its end
class KRITAUI_EXPORT Scope
{
public:
    explicit Scope(const std::atomic<bool> *flag);
    ~Scope();
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;

private:
    const std::atomic<bool> *m_before;
};

/// This thread's flag, to hand on to threads an effect starts
KRITAUI_EXPORT const std::atomic<bool> *flag();

/// Called about once a row by an effect's long loops
KRITAUI_EXPORT void check();

} // namespace KisFilterStop

#endif
