/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisFilterStop.h"

namespace
{
thread_local const std::atomic<bool> *current = nullptr;
}

namespace KisFilterStop
{

Stopped::~Stopped() = default;

Scope::Scope(const std::atomic<bool> *flag)
    : m_before(current)
{
    current = flag;
}

Scope::~Scope()
{
    current = m_before;
}

const std::atomic<bool> *flag()
{
    return current;
}

void check()
{
    if (current && current->load(std::memory_order_relaxed)) throw Stopped();
}

} // namespace KisFilterStop
