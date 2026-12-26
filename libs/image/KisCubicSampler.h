/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef KISCUBICSAMPLER_H
#define KISCUBICSAMPLER_H

#include <cstring>
#include <vector>

#include <KoColorSpace.h>
#include <KoMixColorsOp.h>

#include "KisResampling.h"

/**
 * A point between pixels, read with a cubic (Catmull-Rom) over the 4 x 4 pixels around it and kept within the four it
 * lies between: sharper than bilinear, with no halos beside lines.
 */
class KisCubicSampler
{
public:
    explicit KisCubicSampler(const KoColorSpace *colorSpace)
        : m_mixOp(colorSpace->mixColorsOp())
        , m_clamp(colorSpace)
        , m_pixelSize(int(colorSpace->pixelSize()))
        , m_low(size_t(m_pixelSize))
        , m_high(size_t(m_pixelSize))
    {
    }

    /**
     * Writes the point (\p fx, \p fy) of the way from pixel (0, 0) to pixel (1, 1) to \p dst. \p pixelAt gives the pixel
     * at a column and row from -1 to 2; what it returns stays valid until this is done.
     */
    template<class PixelAt>
    inline void sample(qreal fx, qreal fy, PixelAt pixelAt, quint8 *dst)
    {
        const quint8 *pixels[16];
        pixels[5] = pixelAt(0, 0);
        pixels[6] = pixelAt(1, 0);
        pixels[9] = pixelAt(0, 1);
        pixels[10] = pixelAt(1, 1);
        // flat here: most of a drawing
        if (!memcmp(pixels[5], pixels[6], m_pixelSize) && !memcmp(pixels[5], pixels[9], m_pixelSize)
            && !memcmp(pixels[5], pixels[10], m_pixelSize)) {
            memcpy(dst, pixels[5], m_pixelSize);
            return;
        }

        qreal across[4], down[4];
        weigh(fx, across);
        weigh(fy, down);
        qint16 weights[16];
        int sum = 0;
        for (int y = 0; y < 4; y++) {
            for (int x = 0; x < 4; x++) {
                const int i = y * 4 + x;
                if (x == 0 || x == 3 || y == 0 || y == 3) pixels[i] = pixelAt(x - 1, y - 1);
                weights[i] = qint16(qRound(across[x] * down[y] * 1024));
                sum += weights[i];
            }
        }

        // the range of the four pixels it lies between
        memcpy(m_low.data(), pixels[5], m_pixelSize);
        memcpy(m_high.data(), pixels[5], m_pixelSize);
        for (int i : {6, 9, 10}) m_clamp.widen(m_low.data(), m_high.data(), pixels[i]);
        m_mixOp->mixColors(pixels, weights, 16, dst, sum);
        m_clamp(dst, m_low.data(), m_high.data());
    }

private:
    static inline void weigh(qreal t, qreal *weights)
    {
        const qreal t2 = t * t;
        const qreal t3 = t2 * t;
        weights[0] = 0.5 * (-t3 + 2 * t2 - t);
        weights[1] = 0.5 * (3 * t3 - 5 * t2 + 2);
        weights[2] = 0.5 * (-3 * t3 + 4 * t2 + t);
        weights[3] = 0.5 * (t3 - t2);
    }

    const KoMixColorsOp *m_mixOp;
    KisResampling::ClampBetween m_clamp;
    int m_pixelSize;
    std::vector<quint8> m_low, m_high;
};

#endif // KISCUBICSAMPLER_H
