/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KOCOMPOSITEOPLINEAR_H
#define KOCOMPOSITEOPLINEAR_H

#include <QVector>
#include <algorithm>

#include "KoCompositeOpInLinear.h"
#include "KoLinearBlend.h"
#include "compositeops/KoCompositeOpGlow.h"

/// One of KoLinearBlend::modes() worked out in linear light, whatever the image's encoding
class KoCompositeOpLinear : public KoCompositeOpInLinear
{
public:
    KoCompositeOpLinear(const KoColorSpace *cs, const QString &mode)
        : KoCompositeOpInLinear(cs, KoLinearBlend::linearOf(mode), KoCompositeOp::categoryMix())
        , m_mode(KoLinearBlend::modes().indexOf(mode))
    {
    }

    static QVector<KoCompositeOp *> all(const KoColorSpace *cs)
    {
        QVector<KoCompositeOp *> ops;
        Q_FOREACH (const QString &mode, KoLinearBlend::modes()) ops << new KoCompositeOpLinear(cs, mode);
        return ops;
    }

    using KoCompositeOp::composite;

    void composite(const KoCompositeOp::ParameterInfo &params) const override
    {
        auto pixel = [this](const float *s, float *d, float amount, bool alphaLocked) {
            const float sa = std::clamp(s[3] * amount, 0.0f, 1.0f);
            if (sa <= 0) return false;
            const float da = std::clamp(d[3], 0.0f, 1.0f);
            const float covered = alphaLocked ? da : da + sa - da * sa;
            if (covered <= 0) return false;
            for (int c = 0; c < 3; c++) {
                float under = std::max(d[c], 0.0f);
                const float paint = std::max(s[c], 0.0f);
                if (m_mode == Glow) {
                    // light added by the paint's coverage, as the SAI blend
                    const float lit = std::min(1.0f, under + paint * sa);
                    d[c] = alphaLocked ? lit : (da * lit + (1 - da) * sa * paint) / covered;
                    continue;
                }
                if (m_mode == GlowDodge) {
                    float alpha = da;
                    KoGlow::cfGlowDodge<float>(paint, sa, under, alpha);
                    d[c] = under;
                    continue;
                }
                const float blended = blend(paint, under);
                d[c] = alphaLocked ? under + (blended - under) * sa
                                   : ((1 - sa) * da * under + (1 - da) * sa * paint + sa * da * blended) / covered;
            }
            d[3] = covered;
            return true;
        };
        compositeRows(params, pixel);
    }

private:
    enum Mode { Multiply, Screen, Add, Overlay, Glow, GlowDodge };

    float blend(float paint, float under) const
    {
        switch (m_mode) {
        case Multiply:
            return paint * under;
        case Screen:
            return paint + under - paint * under;
        case Add:
            return paint + under;
        case Overlay:
            return under <= 0.5f ? 2 * paint * under : 1 - 2 * (1 - paint) * (1 - under);
        default:
            return paint;
        }
    }

    int m_mode;
};

#endif // KOCOMPOSITEOPLINEAR_H
