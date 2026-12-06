/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KOLINEARBLEND_H
#define KOLINEARBLEND_H

#include <QStringList>

#include "KoCompositeOpRegistry.h"
#include "compositeops/KoCompositeOpGlow.h"

namespace KoLinearBlend
{
inline QString prefix()
{
    return QStringLiteral("skissa_linear_");
}

/// The modes that light and pigment mix truly in linear light: each has a linear twin
inline const QStringList &modes()
{
    static const QStringList ids{COMPOSITE_MULT, COMPOSITE_SCREEN, COMPOSITE_ADD, COMPOSITE_OVERLAY, COMPOSITE_LUMINOSITY_SAI, KoGlow::dodgeId()};
    return ids;
}

inline bool isLinear(const QString &id)
{
    return id.startsWith(prefix());
}

/// The mode itself, linear or not; files keep this id, so other programs read the plain mode
inline QString plainOf(const QString &id)
{
    return isLinear(id) ? id.mid(prefix().size()) : id;
}

inline bool hasLinear(const QString &id)
{
    return modes().contains(plainOf(id));
}

inline QString linearOf(const QString &id)
{
    return hasLinear(id) ? prefix() + plainOf(id) : id;
}

/// Each linear twin in its mode's category, so a layer's mode box can hold it; pickers leave them out and offer a switch
template<class Map>
void addTo(Map &map)
{
    const Map plain = map;
    for (auto it = plain.constBegin(); it != plain.constEnd(); ++it) {
        if (!modes().contains(it.value().id())) continue;
        map.insert(it.key(), KoID(linearOf(it.value().id()), i18nc("Blending mode in linear light, e.g. Multiply (linear)", "%1 (linear)", it.value().name())));
    }
}
} // namespace KoLinearBlend

#endif // KOLINEARBLEND_H
