#pragma once

#include <QImage>
#include <QPointF>
#include <algorithm>
#include <cmath>

namespace gams {
// Restricted to opaque, aliased strokes on a private ARGB layer.
// Inputs are in device pixels. Return false for cases needing Qt's clipper or
// rounding rules. No painter may be active on the layer while writing to it.
class WireRaster {
  public:
    WireRaster(QImage& layer, QRgb color)
        : pixels(reinterpret_cast<QRgb*>(layer.bits())), pitch(layer.bytesPerLine()/sizeof(QRgb)),
          width(layer.width()), height(layer.height()), ink(color) {
        Q_ASSERT(layer.format()==QImage::Format_ARGB32_Premultiplied && qAlpha(color)==255);
        Q_ASSERT(width<=32767 && height<=32767);
    }

    bool line(QPointF a, QPointF b) const {
        if (!inside(a) || !inside(b)) return false;
        // Fixed-point DDA for a one-device-pixel cosmetic pen. Use the same
        // 1/64-pixel endpoint grid and signed 16-bit fractional slope as Qt.
        int u = int(a.x()*64), v = int(a.y()*64);
        int end = int(b.x()*64), other = int(b.y()*64);
        const bool steep = std::abs(other-v)>std::abs(end-u);
        if (steep) {
            std::swap(u,v);
            std::swap(end,other);
        }
        if (u>end) {
            std::swap(u,end);
            std::swap(v,other);
        }
        if (end==u) return false;
        const qint64 step = qint64(other-v)*65536/(end-u);
        // Positive slopes sample half a pixel later. An odd slope leaves
        // half a fixed-point unit after rounding the square cap.
        const int phase = (step>0 ? 32 : 0) - u%64;
        qint64 minor = qint64(v)*1024 + ((step*phase + 32*(step&1)) >> 6);
        const int last = end/64;
        // Both ends are inset two pixels and |step| <= one pixel. Even
        // the first and last samples stay inside the allocated scanlines.
        if (steep) {
            for (int i=u/64;i<=last;++i,minor+=step) pixels[i*pitch+(minor>>16)] = ink;
        } else {
            for (int i=u/64;i<=last;++i,minor+=step) pixels[(minor>>16)*pitch+i] = ink;
        }
        return true;
    }

    // A 7-unit square with a one-pixel outline occupies 8x8 device pixels.
    // Leave clipped squares to Qt so it can round each clipped edge.
    bool handle(QPointF center, QRgb fill) const {
        const auto origin = center-QPointF(3.5,3.5);
        if (!(origin.x()>=1 && origin.y()>=1 && origin.x()<width-8 && origin.y()<height-8)) return false;
        auto* row = pixels + int(origin.y())*pitch + int(origin.x());
        std::fill_n(row,8,ink);
        for (int y=1;y<7;++y) {
            row += pitch;
            row[0] = row[7] = ink;
            std::fill_n(row+1,6,fill);
        }
        std::fill_n(row+pitch,8,ink);
        return true;
    }

    bool vertex(QPointF p) const {
        if (!inside(p)) return false;
        // The cosmetic vertex pen leaves a 4 x 4 square. Defer positions
        // near the half-pixel rounding boundary to the raster paint engine.
        const int x = int(p.x()+.5), y = int(p.y()+.5);
        if (std::abs(p.x()-x)>=.46875 || std::abs(p.y()-y)>=.46875) return false;
        for (int row=y-2;row<y+2;++row) std::fill_n(pixels+row*pitch+x-2,4,ink);
        return true;
    }

  private:
    bool inside(QPointF p) const {
        return p.x()>=2 && p.y()>=2 && p.x()<width-2 && p.y()<height-2;
    }
    QRgb* pixels;
    qsizetype pitch;
    int width, height;
    QRgb ink;
};
} // namespace gams
