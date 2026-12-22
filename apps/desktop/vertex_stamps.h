#pragma once

#include <QImage>
#include <QPainter>
#include <algorithm>
#include <array>
#include <vector>

namespace gams {
// Cache only the shape of an opaque, aliased handle. Each scanline has two
// border spans and one fill span. The three handle colours share the same mask.
class VertexStamps {
  public:
    static bool supports(qreal scale) {
        return scale==1.25 || scale==1.5 || scale==1.75 || scale==2.;
    }

    // Compose the union of the interiors above the union of the outlines.
    // Four changes per rectangle suffice even when thousands overlap.
    static bool drawSelection(QImage& layer, QPointF offset, const QList<QPointF>& points,
                              QRgb border, QRgb fill) {
        const int w = layer.width(), h = layer.height();
        const auto pixels = qint64(w)*h;
        if (points.size()<512 || pixels>points.size()*128 || pixels>4*1024*1024 ||
            layer.format()!=QImage::Format_ARGB32_Premultiplied) return false;
        const int stride = w+1;
        struct Count { int outer{}, inner{}; };
        std::vector<Count> sums(stride*(h+1));
        const auto scale = layer.devicePixelRatio();
        const int outer = qRound(4*scale), inner = qRound(3*scale);
        for (auto point : points) {
            const auto center = (point*scale+offset).toPoint();
            auto add = [&](int radius, int Count::*field) {
                const int l = std::max(0,center.x()-radius), r = std::min(w,center.x()+radius);
                const int t = std::max(0,center.y()-radius), b = std::min(h,center.y()+radius);
                if (l>=r || t>=b) return;
                ++(sums[t*stride+l].*field);
                --(sums[t*stride+r].*field);
                --(sums[b*stride+l].*field);
                ++(sums[b*stride+r].*field);
            };
            add(outer,&Count::outer);
            add(inner,&Count::inner);
        }
        for (int y=0;y<h;++y) {
            auto* row = sums.data()+y*stride;
            auto* out = reinterpret_cast<QRgb*>(layer.scanLine(y));
            Count total;
            for (int x=0;x<w;++x) {
                if (y) {
                    row[x].outer += row[x-stride].outer;
                    row[x].inner += row[x-stride].inner;
                }
                total.outer += row[x].outer;
                total.inner += row[x].inner;
                if (total.outer) out[x] = total.inner ? fill : border;
            }
        }
        return true;
    }

    // Device coordinates on a private premultiplied layer, with no active painter.
    bool draw(QImage& layer, QPointF center, QRgb border, QRgb fill) {
        const auto scale = layer.devicePixelRatio();
        if (!supports(scale) || layer.format()!=QImage::Format_ARGB32_Premultiplied) return false;
        Q_ASSERT(qAlpha(border)==255 && qAlpha(fill)==255);
        if (scale!=ratio) {
            ratio = scale;
            pad = int(4*ratio)+1;
            masks.assign(64*64,{});
        }
        if (!(center.x()>=pad && center.y()>=pad && center.x()<layer.width()-pad-1 &&
              center.y()<layer.height()-pad-1)) return false;
        // Qt quantizes these paths to a 1/64 device-pixel grid.
        const int x = qRound(center.x()*64), y = qRound(center.y()*64);
        auto& mask = masks[(y&63)*64+(x&63)];
        if (!mask.end) {
            Mask candidate;
            if (!prepare(candidate,x&63,y&63)) return false;
            mask = candidate;
        }
        auto* top = reinterpret_cast<QRgb*>(layer.scanLine(y/64-pad)) + x/64-pad;
        const auto pitch = layer.bytesPerLine()/sizeof(QRgb);
        // Fixed-size writes overlap only inside the validated spans. Write
        // the border first, then cover any extra border pixel with the fill.
        for (int i=mask.begin; i<mask.end; ++i) {
            auto* out = top+i*pitch;
            const auto& span = mask.rows[i];
            if (span.start==span.stop) {
                std::fill_n(out+span.left,8,border);
                std::fill_n(out+span.right-8,8,border);
            } else {
                std::fill_n(out+span.left,2,border);
                std::fill_n(out+span.right-2,2,border);
                std::fill_n(out+span.start,4,fill);
                if (span.stop-span.start>8) std::fill_n(out+span.start+4,4,fill);
                std::fill_n(out+span.stop-4,4,fill);
            }
        }
        return true;
    }

  private:
    struct Span { quint8 left{}, start{}, stop{}, right{}; };
    struct Mask {
        std::array<Span,19> rows{}; // 8 logical pixels at 200% plus rounding margin.
        int begin{19}, end{};
    };
    qreal ratio{};
    int pad{};
    std::vector<Mask> masks;

    bool prepare(Mask& mask, int sx, int sy) const {
        QImage tile(2*pad+1,2*pad+1,QImage::Format_ARGB32_Premultiplied);
        if (tile.isNull()) return false;
        tile.fill(Qt::transparent);
        tile.setDevicePixelRatio(ratio);
        QPainter marker(&tile);
        marker.setPen(Qt::black);
        marker.setBrush(Qt::white);
        const auto origin = QPointF(pad+sx/64.,pad+sy/64.)/ratio-QPointF(3.5,3.5);
        marker.drawRect(QRectF(origin,QSizeF(7,7)));
        marker.end();
        for (int row=0; row<tile.height(); ++row) {
            const auto* pixels = reinterpret_cast<const QRgb*>(tile.constScanLine(row));
            int i=0;
            while (i<tile.width() && !pixels[i]) ++i;
            if (i==tile.width()) continue;
            mask.begin = std::min(mask.begin,row);
            mask.end = row+1;
            auto& span = mask.rows[row];
            span.left = quint8(i);
            while (i<tile.width() && pixels[i]==qRgb(0,0,0)) ++i;
            span.start = quint8(i);
            while (i<tile.width() && pixels[i]==qRgb(255,255,255)) ++i;
            span.stop = quint8(i);
            while (i<tile.width() && pixels[i]==qRgb(0,0,0)) ++i;
            span.right = quint8(i);
            while (i<tile.width() && !pixels[i]) ++i;
            if (i!=tile.width()) return false;
        }
        // Reject any unfamiliar raster shape instead of assuming Qt's spans.
        for (int row=mask.begin; row<mask.end; ++row) {
            const auto& s = mask.rows[row];
            const int width = s.right-s.left, fill = s.stop-s.start;
            if (width<8 || width>16 || (fill && (fill<4 || fill>12 ||
                s.start-s.left>2 || s.right-s.stop>2))) return false;
        }
        return mask.end!=0;
    }
};
} // namespace gams
