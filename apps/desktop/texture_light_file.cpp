#include "texture_light_file.h"
#include "ui_language.h"
#include <QFile>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <algorithm>
#include <cmath>
#include <optional>

namespace gams {
namespace {
Result<QByteArray> contents(const QString& path) {
    QFile f(path);
    if (!f.exists())
        return QByteArray{};
    if (!f.open(QIODevice::ReadOnly))
        return Error{"rad.read", f.errorString(), path};
    constexpr int limit = 4 * 1024 * 1024;
    auto data = f.read(limit + 1);
    if (f.error() != QFileDevice::NoError)
        return Error{"rad.read", f.errorString(), path};
    if (data.size() > limit || data.contains('\0'))
        return Error{"rad.format", uiText("无法读取 RAD 文本文件。"), path};
    return data;
}
std::optional<TextureLight> decode(const QString& text) {
    const auto fields = text.simplified().split(' ');
    if (fields.size() != 1 && fields.size() != 3 && fields.size() != 4)
        return {};
    std::array<double, 4> v{};
    for (int i = 0; i < fields.size(); ++i) {
        bool ok;
        v[i] = fields[i].toDouble(&ok);
        if (!ok || !std::isfinite(v[i]) || v[i] < 0)
            return {};
    }
    if (fields.size() == 1)
        return TextureLight{Qt::white, v[0]};
    const double peak = std::max({255., v[0], v[1], v[2]});
    const double brightness = fields.size() == 4 ? v[3] * (peak / 255.) : peak;
    if (!std::isfinite(brightness))
        return {};
    return TextureLight{QColor::fromRgbF(v[0] / peak, v[1] / peak, v[2] / peak), brightness};
}
} // namespace

bool validTextureLightName(const QString& name) {
    return !name.isEmpty() && name.size() <= 15 && !name.contains("//") && !name.startsWith('#') &&
           !name.startsWith(';') && std::all_of(name.cbegin(), name.cend(), [](QChar c) {
               return c.unicode() > 32 && c.unicode() <= 126 && c != '"';
           });
}
QVector3D TextureLight::previewIntensity() const {
    return QVector3D(color.redF(), color.greenF(), color.blueF()) * float(std::min(brightness, 65535.) / 180.);
}

Result<TextureLightFile> TextureLightFile::open(const QString& path) {
    auto data = contents(path);
    if (!data)
        return data.error();
    TextureLightFile file;
    file.path = path;
    file.bytes = data.value();
    static const QRegularExpression line(R"(^[ \t]*([^ \t]+)[ \t]+([^/;#]*?)[ \t]*(?:(?://|[;#]).*)?$)");
    qsizetype pos = file.bytes.startsWith("\xef\xbb\xbf") ? 3 : 0;
    while (pos < file.bytes.size()) {
        auto end = file.bytes.indexOf('\n', pos);
        if (end < 0)
            end = file.bytes.size();
        auto view = QByteArrayView(file.bytes).sliced(pos, end - pos);
        if (view.endsWith('\r'))
            view = view.chopped(1);
        const auto match = line.match(QString::fromLatin1(view));
        const auto name = match.captured(1).toUpper();
        if (validTextureLightName(name)) {
            if (const auto light = decode(match.captured(2))) {
                file.lights.insert(name, *light);
                file.values[name].append({pos + match.capturedStart(2), pos + match.capturedEnd(2)});
            }
        }
        pos = end + 1;
    }
    return file;
}

Result<bool> TextureLightFile::save(const QMap<QString, TextureLight>& changes, std::optional<int> count) const {
    if (count && (*count < 0 || *count > maxTextureLightBounces))
        return Error{"rad.bounces", uiText("反射次数超出范围。"), path};
    if (changes.isEmpty() && !count)
        return true;
    QLockFile lock(path + ".gams.lock");
    if (!lock.tryLock())
        return Error{"rad.lock", uiText("RAD 文件正在使用或无法写入。"), path};
    const auto latest = contents(path);
    if (!latest)
        return latest.error();
    if (latest.value() != bytes)
        return Error{"rad.changed", uiText("RAD 文件已更改，请重新打开后再保存。"), path};
    MapReplacements edits;
    QByteArray appended;
    const QByteArray newline = bytes.contains("\r\n") ? "\r\n" : "\n";
    for (const auto& [texture, light] : changes.asKeyValueRange()) {
        if (!validTextureLightName(texture) || !light.color.isValid() || !std::isfinite(light.brightness) ||
            light.brightness < 0)
            return Error{"rad.value", uiText("纹理名、颜色或亮度无效。"), path};
        const auto key = texture.toUpper();
        const auto rgb = light.color;
        const auto numeric = QByteArray::number(rgb.red()) + ' ' + QByteArray::number(rgb.green()) + ' ' +
                             QByteArray::number(rgb.blue()) + ' ' +
                             QByteArray::number(light.brightness, 'g', 15);
        if (values.contains(key))
            for (const auto span : values.value(key))
                edits.insert(span.begin, {span, numeric});
        else
            appended += texture.toLatin1() + ' ' + numeric + newline;
    }
    auto updated = rewriteMapSpans(bytes, 0, edits);
    if (!updated)
        return updated.error();
    auto result = updated.value();
    if (!appended.isEmpty() && !result.isEmpty() && !result.endsWith('\n'))
        result += newline;
    result += appended;
    if (count && count != bounces()) {
        const qsizetype start = result.startsWith("\xef\xbb\xbf") ? 3 : 0;
        const auto header = radBouncePrefix.toByteArray() + QByteArray::number(*count);
        if (bounces()) {
            auto end = result.indexOf('\n', start);
            if (end < 0) end = result.size();
            if (end > start && result[end - 1] == '\r') --end;
            result.replace(start, end - start, header);
        } else {
            result.insert(start, header + newline);
        }
    }
    if (result == bytes) return true;
    if (result.size() > 4 * 1024 * 1024)
        return Error{"rad.format", uiText("无法读取 RAD 文本文件。"), path};
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(result) != result.size() || !f.commit())
        return Error{"rad.write", f.errorString(), path};
    return true;
}
} // namespace gams
