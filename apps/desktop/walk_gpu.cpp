#include "walk_gpu.h"
#include "brush_gpu_data.h"
#include "map_models.h"
#include <tuple>
#ifdef Q_OS_WIN
#include "brush_d3d11.h"
#endif
#include "editor_render.h"
#include "walk_lighting.h"
#include <QMatrix4x4>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QOpenGLFramebufferObject>
#include <QOpenGLShaderProgram>
#include <cstddef>
#include <algorithm>
#include <map>
#include <vector>

namespace gams {
namespace {
constexpr auto vertexSource = R"(#version 330 core
layout(location=0) in vec3 position;
layout(location=1) in vec2 uv;
layout(location=2) in vec2 lightUv;
layout(location=3) in vec4 base;
layout(location=4) in vec4 gridPosition;
uniform vec2 lens;
uniform bool worldSpace;
uniform mat4 viewMatrix;
uniform float farClip;
out vec2 diffuseCoord;
out vec2 lightCoord;
out vec4 color;
out vec4 gridCoord;
void main() {
    vec3 view = worldSpace ? (viewMatrix * vec4(position, 1)).xyz : position;
    gl_Position = vec4(view.xy * lens, 2.0 - view.z, view.z);
    gl_ClipDistance[0] = farClip > 0.0 ? farClip - view.z : 1.0;
    diffuseCoord = uv;
    lightCoord = lightUv;
    color = base;
    gridCoord = gridPosition;
})";
constexpr auto fragmentSource = R"(#version 330 core
in vec2 diffuseCoord;
in vec2 lightCoord;
in vec4 color;
in vec4 gridCoord;
uniform sampler2D diffuse;
uniform sampler2D lightmap;
uniform bool masked;
uniform float gridStep;
uniform bool uvGrid;
uniform float focalPixels;
uniform float modelTint;
uniform vec4 pickingColor;
layout(location=0) out vec4 result;
layout(location=1) out vec4 entityId;
bool onGridLine(float coordinate, float spacing, float footprint) {
    float distanceToLine = abs(coordinate - spacing * round(coordinate / spacing));
    return footprint < spacing * 0.42 && distanceToLine <= min(spacing * 0.22, footprint * 0.7);
}
void main() {
    vec4 sampleColor = texture(diffuse, diffuseCoord);
    if (masked && sampleColor.a < 0.5) discard;
    vec3 rgb = clamp(sampleColor.rgb * color.rgb * texture(lightmap, lightCoord).rgb, 0.0, 1.0);
    rgb = mix(rgb, vec3(1,0,0), max(color.a, modelTint));
    if (gridStep > 0.0 || uvGrid) {
        float footprint = max(0.01, 1.0 / (gl_FragCoord.w * focalPixels));
        if (gridStep > 0.0 && (onGridLine(gridCoord.x, gridStep, footprint) ||
                              onGridLine(gridCoord.y, gridStep, footprint)))
            rgb = vec3(82, 210, 220) / 255.0;
        if (uvGrid && onGridLine(gridCoord.z, 16.0, footprint))
            rgb = vec3(245, 58, 44) / 255.0;
        if (uvGrid && onGridLine(gridCoord.w, 16.0, footprint))
            rgb = vec3(77, 238, 68) / 255.0;
    }
    result = vec4(rgb, 1);
    entityId = pickingColor;
})";
using Vertex = BrushGpuVertex;
using Batch = BrushGpuBatch;
struct LightTexture {
    GLuint id{};
    QVector<QVector3D> samples;
};
struct StaticBrushKey {
    QList<SceneBrush> brushes;
    QHash<QString, QImage> textures;
    RenderStyle style;
    int hiddenGroups;
    bool entityOpacity, dynamicSky, transparentToolTextures;
};
// Keep the existing streamed path for scenes that would require a large initial upload.
constexpr qsizetype staticBufferLimit = 16 * 1024 * 1024;
bool fitsStaticPass(const StaticBrushKey& key) {
    qsizetype bytes = 0;
    for (const auto& solid : key.brushes) {
        if (solid.displayGroups & key.hiddenGroups) continue;
        for (const auto& face : solid.faces) {
            if (face.texture.startsWith('+')) return false;
            bytes += qMax<qsizetype>(0, face.vertices.size() - 2) * 3 * sizeof(Vertex);
            if (bytes > staticBufferLimit) return false;
        }
    }
    qsizetype textureBytes = 0;
    for (const auto& image : key.textures) {
        textureBytes += qsizetype(image.width()) * image.height() * 4;
        if (textureBytes > 128 * 1024 * 1024) return false;
    }
    return bytes > 0;
}
} // namespace
struct WalkGpu::State {
    BrushApi api{BrushApi::OpenGL};
#ifdef Q_OS_WIN
    std::unique_ptr<BrushD3d11> d3d;
#endif
    QOpenGLContext context;
    QOffscreenSurface surface;
    QOpenGLContext* previous{};
    QSurface* previousSurface{};
    QOpenGLExtraFunctions* gl{};
    std::unique_ptr<QOpenGLShaderProgram> program;
    std::unique_ptr<QOpenGLFramebufferObject> target;
    GLuint vao{}, buffer{}, modelVao{}, modelBuffer{}, white{};
    ModelGpuFrame models;
    std::map<std::tuple<const mdl::Model*, int, int, int>, std::pair<int, int>> modelBatches;
    float modelFarClip{};
    QString device;
    bool attempted{}, ready{}, filter{};
    int lensUniform{}, maskUniform{}, gridStepUniform{}, uvGridUniform{}, focalPixelsUniform{};
    QHash<qint64, GLuint> textures;
    std::map<FaceKey, LightTexture> lights;
    qsizetype cacheBytes{};
    std::vector<Vertex> vertices;
    std::vector<Batch> batches;
    std::vector<Batch> staticBatches;
    std::optional<StaticBrushKey> staticKey;
    QList<qsizetype> compositedBrushes;
    BrushPass pass{BrushPass::Stream};
    bool fitsStatic{}, checkedStatic{};
    qsizetype staticBytes{};

    void finishUpload(qsizetype bytes) {
        if (pass == BrushPass::Reuse) return;
        staticBytes = 0;
        staticBatches.clear();
        if (pass == BrushPass::Upload && bytes > 0) {
            staticBytes = bytes;
            staticBatches.swap(batches);
            std::vector<Vertex>().swap(vertices);
        } else if (!checkedStatic) staticKey.reset();
    }
    void restore() {
        context.doneCurrent();
        if (previous && previousSurface)
            previous->makeCurrent(previousSurface);
        previous = nullptr;
        previousSurface = nullptr;
    }
    GLuint texture(GLint format, int w, int h, GLenum channels, GLenum type, const void* data, bool linear,
                   bool repeat) {
        GLuint id{};
        gl->glGenTextures(1, &id);
        gl->glBindTexture(GL_TEXTURE_2D, id);
        for (auto param : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER})
            gl->glTexParameteri(GL_TEXTURE_2D, param, linear ? GL_LINEAR : GL_NEAREST);
        for (auto param : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T})
            gl->glTexParameteri(GL_TEXTURE_2D, param, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
        gl->glTexImage2D(GL_TEXTURE_2D, 0, format, w, h, 0, channels, type, data);
        return id;
    }
    void releaseTexture(GLuint id) {
#ifdef Q_OS_WIN
        if (d3d) { d3d->releaseTexture(id); return; }
#endif
        gl->glDeleteTextures(1, &id);
    }
    GLuint colorTexture(const QImage& rgba) {
#ifdef Q_OS_WIN
        if (d3d) return d3d->colorTexture(rgba);
#endif
        return texture(GL_RGBA8, rgba.width(), rgba.height(), GL_RGBA, GL_UNSIGNED_BYTE, rgba.constBits(), filter, true);
    }
    GLuint diffuseTexture(const QImage& image) {
        auto& id = textures[image.cacheKey()];
        if (!id) {
            const auto rgba = image.convertToFormat(QImage::Format_RGBA8888);
            id = colorTexture(rgba);
            if (!id) ready = false;
            cacheBytes += rgba.sizeInBytes();
        }
        return id;
    }
    GLuint lightTexture(const WalkLightmap& lighting) {
#ifdef Q_OS_WIN
        if (d3d) return d3d->lightTexture(lighting);
#endif
        static_assert(sizeof(QVector3D) == 3 * sizeof(float));
        return texture(GL_RGB32F, lighting.width, lighting.height, GL_RGB, GL_FLOAT,
                       lighting.colors.constData(), true, false);
    }
    void clearCache() {
        staticKey.reset();
        staticBatches.clear();
        staticBytes = 0;
        for (auto id : textures)
            releaseTexture(id);
        for (auto& item : lights)
            releaseTexture(item.second.id);
        textures.clear();
        lights.clear();
        cacheBytes = 0;
    }
    bool init() {
        gl = context.extraFunctions();
        gl->initializeOpenGLFunctions();
        program = std::make_unique<QOpenGLShaderProgram>();
        if (!program->addShaderFromSourceCode(QOpenGLShader::Vertex, vertexSource) ||
            !program->addShaderFromSourceCode(QOpenGLShader::Fragment, fragmentSource) || !program->link() ||
            !program->bind())
            return false;
        device = QStringLiteral("OpenGL · ") + QString::fromLatin1(reinterpret_cast<const char*>(gl->glGetString(GL_RENDERER)));
        auto createVertexBuffer = [&](GLuint& array, GLuint& storage) {
            gl->glGenVertexArrays(1, &array);
            gl->glBindVertexArray(array);
            gl->glGenBuffers(1, &storage);
            gl->glBindBuffer(GL_ARRAY_BUFFER, storage);
            const int counts[]{3, 2, 2, 4, 4};
            const size_t offsets[]{0, offsetof(Vertex, u), offsetof(Vertex, s), offsetof(Vertex, r),
                                   offsetof(Vertex, planeX)};
            for (int i = 0; i < 5; ++i) {
                gl->glEnableVertexAttribArray(i);
                gl->glVertexAttribPointer(i, counts[i], GL_FLOAT, GL_FALSE, sizeof(Vertex),
                                          reinterpret_cast<const void*>(offsets[i]));
            }
        };
        createVertexBuffer(vao, buffer);
        createVertexBuffer(modelVao, modelBuffer);
        program->setUniformValue("diffuse", 0);
        program->setUniformValue("lightmap", 1);
        lensUniform = program->uniformLocation("lens");
        maskUniform = program->uniformLocation("masked");
        gridStepUniform = program->uniformLocation("gridStep");
        uvGridUniform = program->uniformLocation("uvGrid");
        focalPixelsUniform = program->uniformLocation("focalPixels");
        const unsigned char pixel[]{255, 255, 255, 255};
        white = texture(GL_RGBA8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel, false, false);
        return gl->glGetError() == GL_NO_ERROR;
    }
    ~State() {
        if (!gl)
            return;
        previous = QOpenGLContext::currentContext();
        previousSurface = previous ? previous->surface() : nullptr;
        if (!context.makeCurrent(&surface))
            return;
        clearCache();
        gl->glDeleteTextures(1, &white);
        gl->glDeleteBuffers(1, &modelBuffer);
        gl->glDeleteVertexArrays(1, &modelVao);
        gl->glDeleteBuffers(1, &buffer);
        gl->glDeleteVertexArrays(1, &vao);
        target.reset();
        program.reset();
        restore();
    }
};
WalkGpu::WalkGpu(BrushApi api) : state(std::make_unique<State>()) {
    state->api = api;
#ifdef Q_OS_WIN
    if (api == BrushApi::Direct3D11) state->d3d = std::make_unique<BrushD3d11>();
#endif
}
WalkGpu::~WalkGpu() = default;
QString WalkGpu::device() const { return state->device; }
qsizetype WalkGpu::staticBufferBytes() const { return state->staticBytes; }
const QList<qsizetype>& WalkGpu::compositedBrushes() const { return state->compositedBrushes; }
bool WalkGpu::begin(QSize size, float focal, bool filter, bool masked, int gridStep, bool uvGrid) {
    auto& s = *state;
    if (s.attempted && !s.ready)
        return false;
    const bool first = !s.attempted;
    s.models.batches.clear();
    s.models.vertices.clear();
    s.models.draws.clear();
    s.modelBatches.clear();
    s.vertices.clear();
    s.batches.clear();
    s.pass = BrushPass::Stream;
    s.checkedStatic = false;
    if (s.api == BrushApi::Direct3D11) {
        s.attempted = true;
#ifdef Q_OS_WIN
        if (s.filter != filter || s.cacheBytes > 128 * 1024 * 1024) s.clearCache();
        s.filter = filter;
        s.ready = s.d3d->begin(size, focal, filter, masked, gridStep, uvGrid);
        if (s.ready && first) s.device = s.d3d->deviceName();
#endif
        return s.ready;
    }
    if (first) {
        s.attempted = true;
        QSurfaceFormat format;
        format.setRenderableType(QSurfaceFormat::OpenGL);
        format.setVersion(3, 3);
        format.setProfile(QSurfaceFormat::CoreProfile);
        s.context.setFormat(format);
        if (!s.context.create() || s.context.isOpenGLES() || s.context.format().version() < qMakePair(3, 3))
            return false;
        s.surface.setFormat(s.context.format());
        s.surface.create();
    }
    s.previous = QOpenGLContext::currentContext();
    s.previousSurface = s.previous ? s.previous->surface() : nullptr;
    if (!s.context.makeCurrent(&s.surface))
        return false;
    if (first && !s.init()) {
        s.restore();
        return false;
    }
    if (s.filter != filter || s.cacheBytes > 128 * 1024 * 1024)
        s.clearCache();
    s.filter = filter;
    if (!s.target || s.target->size() != size)
        s.target = std::make_unique<QOpenGLFramebufferObject>(size, QOpenGLFramebufferObject::Depth);
    if (!s.target->isValid() || !s.target->bind() || !s.program->bind()) {
        s.ready = false;
        s.restore();
        return false;
    }
    s.ready = true;
    // Draw the top scanline at GL row zero so both readbacks match the editor's row order.
    s.program->setUniformValue(s.lensUniform, 2 * focal, -2 * focal * size.width() / size.height());
    s.program->setUniformValue(s.maskUniform, GLint(masked));
    s.program->setUniformValue(s.gridStepUniform, float(gridStep));
    s.program->setUniformValue(s.uvGridUniform, GLint(uvGrid));
    s.program->setUniformValue(s.focalPixelsUniform, size.width() * focal);
    s.program->setUniformValue("modelTint", 0.f);
    s.gl->glDisable(GL_DITHER);
    s.gl->glViewport(0, 0, size.width(), size.height());
    s.gl->glEnable(GL_DEPTH_TEST);
    s.gl->glDepthFunc(GL_GREATER);
    s.gl->glClearDepthf(0);
    s.gl->glClearColor(28 / 255.f, 34 / 255.f, 41 / 255.f, 1);
    s.gl->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    s.program->setUniformValue("worldSpace", GLint(false));
    s.gl->glDisable(GL_CLIP_DISTANCE0);
    s.gl->glDisable(GL_CULL_FACE);
    return true;
}
WalkGpu::BrushPass WalkGpu::prepareStaticBrushes(const BrushScene& scene, const EditorCamera& camera,
                                                 const QHash<QString, QImage>& textures, RenderStyle style,
                                                 int hiddenGroups) {
    auto& s = *state;
    s.checkedStatic = true;
    const auto& key = s.staticKey;
    if (!key || !key->brushes.isSharedWith(scene.brushes) || !key->textures.isSharedWith(textures) ||
        key->style != style || key->hiddenGroups != hiddenGroups || key->entityOpacity != camera.entityOpacity ||
        key->dynamicSky != camera.dynamicSky || key->transparentToolTextures != camera.transparentToolTextures) {
        s.staticKey.emplace(StaticBrushKey{scene.brushes, textures, style, hiddenGroups, camera.entityOpacity,
                                           camera.dynamicSky, camera.transparentToolTextures});
        s.fitsStatic = fitsStaticPass(*s.staticKey);
        s.compositedBrushes.clear();
        if (s.fitsStatic && (camera.dynamicSky || camera.entityOpacity || camera.transparentToolTextures)) {
            for (qsizetype i = 0; i < scene.brushes.size(); ++i) {
                const auto& solid = scene.brushes[i];
                const bool compositedFace = std::any_of(solid.faces.begin(), solid.faces.end(), [&](const auto& face) {
                    return (camera.dynamicSky && face.texture.compare("SKY", Qt::CaseInsensitive) == 0) ||
                           (camera.transparentToolTextures && textureDisplayGroup(face.texture.toUpper()));
                });
                if (compositedFace || (camera.entityOpacity && solid.renderMode &&
                            (solid.renderAmount < 255 || solid.hasAnimatedOpacity())))
                    s.compositedBrushes.append(i);
            }
        }
        s.staticBytes = 0;
    }
    if (!s.fitsStatic) return BrushPass::Stream;
    const auto right = camera.right(), forward = camera.forward(), up = QVector3D::crossProduct(right, forward);
    QMatrix4x4 view;
    auto row = [&](QVector3D axis) { return QVector4D(axis, -QVector3D::dotProduct(axis, camera.eye)); };
    view.setRow(0, row(right));
    view.setRow(1, row(up));
    view.setRow(2, row(forward));
    s.pass = s.staticBytes ? BrushPass::Reuse : BrushPass::Upload;
#ifdef Q_OS_WIN
    if (s.d3d) {
        s.d3d->setWorld(view, camera.farClip);
        return s.pass;
    }
#endif
    s.program->setUniformValue("viewMatrix", view);
    s.program->setUniformValue("farClip", camera.farClip);
    s.program->setUniformValue("worldSpace", GLint(true));
    s.gl->glEnable(GL_CLIP_DISTANCE0);
    s.gl->glEnable(GL_CULL_FACE);
    return s.pass;
}
void WalkGpu::face(const QList<WalkViewVertex>& poly, FaceKey key, const QImage* image, QRgb flat, float shade,
                   const WalkLightmap* lighting, bool selected) {
    auto& s = *state;
    GLuint diffuse = s.white, light = s.white;
    if (image && image->isNull())
        image = nullptr;
    if (image) {
        diffuse = s.diffuseTexture(*image);
        flat = qRgb(255, 255, 255);
    }
    if (lighting) {
        auto& entry = s.lights[key];
        if (!entry.id || entry.samples.constData() != lighting->colors.constData()) {
            if (entry.id)
                s.releaseTexture(entry.id);
            const qsizetype bytesPerSample = s.api == BrushApi::Direct3D11 ? 16 : sizeof(QVector3D);
            s.cacheBytes += (lighting->colors.size() - entry.samples.size()) * bytesPerSample;
            entry.samples = lighting->colors;
            entry.id = s.lightTexture(*lighting);
            if (!entry.id) s.ready = false;
        }
        light = entry.id;
        shade = 1;
    }
    const int start = int(s.vertices.size());
    const float offset = s.filter ? .5f : 0.f;
    auto append = [&](const WalkViewVertex& p) {
        s.vertices.push_back(
            {p.view.x(), p.view.y(), p.view.z(), image ? float(p.uv.x() + offset) / image->width() : 0,
             image ? float(p.uv.y() + offset) / image->height() : 0,
             lighting ? float((p.plane.x() - lighting->u0) * lighting->us + .5) / lighting->width : 0,
             lighting ? float((p.plane.y() - lighting->v0) * lighting->vs + .5) / lighting->height : 0,
             qRed(flat) * shade / 255.f, qGreen(flat) * shade / 255.f, qBlue(flat) * shade / 255.f,
             selected ? 2.f / 3.f : 0.f, float(p.plane.x()), float(p.plane.y()), float(p.uv.x()), float(p.uv.y())});
    };
    for (int i = 2; i < poly.size(); ++i) {
        append(poly[0]);
        append(poly[i - 1]);
        append(poly[i]);
    }
    const int count = int(s.vertices.size()) - start;
    if (!s.batches.empty() && s.batches.back().diffuse == diffuse && s.batches.back().light == light)
        s.batches.back().count += count;
    else
        s.batches.push_back({diffuse, light, start, count});
}
void WalkGpu::model(const MapModel& model, const EditorCamera& camera, const QMatrix4x4& view,
                    RenderStyle style, int entity, bool selected) {
    auto& s = *state;
    auto& frame = s.models;
    const auto key = std::make_tuple(model.mesh.get(), model.sequence, model.body, model.skin);
    auto [entry, inserted] = s.modelBatches.try_emplace(key);
    if (inserted) {
        const int firstBatch = int(frame.batches.size());
        MapModel local;
        local.mesh = model.mesh;
        local.sequence = model.sequence;
        local.body = model.body;
        local.skin = model.skin;
        local.faces(camera.modelSeconds, [&](const auto& points, const mdl::Triangle& triangle, const QImage* image) {
            const bool textured = style != RenderStyle::Flat && image && !image->isNull();
            const auto diffuse = textured ? s.diffuseTexture(*image) : s.white;
            if (int(frame.batches.size()) == firstBatch || frame.batches.back().diffuse != diffuse)
                frame.batches.push_back({diffuse, s.white, int(frame.vertices.size()), 0});
            const float offset = s.filter ? .5f : 0.f;
            for (int i = 0; i < 3; ++i) {
                const auto& v = points[i];
                const auto& uv = triangle.corners[i];
                frame.vertices.push_back({v.x(), v.y(), v.z(),
                    textured ? (uv.s + offset) / image->width() : 0.f,
                    textured ? (uv.t + offset) / image->height() : 0.f, 0, 0,
                    textured ? 1.f : 160/255.f, textured ? 1.f : 178/255.f, textured ? 1.f : 182/255.f});
            }
            frame.batches.back().count += 3;
        });
        entry->second = {firstBatch, int(frame.batches.size())};
    }
    const auto [first, end] = entry->second;
    const quint32 id = quint32(entity) + 1;
    const QVector4D picking(qRed(id)/255.f, qGreen(id)/255.f, qBlue(id)/255.f, qAlpha(id)/255.f);
    frame.draws.push_back({view * model.transform, picking, selected ? 2.f/3.f : 0.f, first, end});
    s.modelFarClip = camera.farClip;
}
bool WalkGpu::resolve(QImage& image, QList<float>& depth, QImage* pointIds) {
    auto& s = *state;
#ifdef Q_OS_WIN
    if (s.d3d) {
        const auto& batches = s.pass == BrushPass::Reuse ? s.staticBatches : s.batches;
        s.ready = s.ready && s.d3d->render(s.vertices, batches, s.pass, s.models, s.modelFarClip, image, depth, pointIds);
        s.finishUpload(s.ready ? qsizetype(s.vertices.size() * sizeof(Vertex)) : 0);
        return s.ready;
    }
#endif
    s.gl->glBindVertexArray(s.vao);
    s.gl->glBindBuffer(GL_ARRAY_BUFFER, s.buffer);
    if (s.pass != BrushPass::Reuse) {
        const auto bytes = s.vertices.size() * sizeof(Vertex);
        s.gl->glBufferData(GL_ARRAY_BUFFER, bytes, s.vertices.data(),
                           s.pass == BrushPass::Upload ? GL_STATIC_DRAW : GL_STREAM_DRAW);
        GLint allocated = 0;
        if (s.pass == BrushPass::Upload)
            s.gl->glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &allocated);
        s.finishUpload(allocated);
    }
    const auto& batches = s.pass == BrushPass::Stream ? s.batches : s.staticBatches;
    auto drawBatch = [&](const Batch& batch) {
        s.gl->glActiveTexture(GL_TEXTURE0);
        s.gl->glBindTexture(GL_TEXTURE_2D, batch.diffuse);
        s.gl->glActiveTexture(GL_TEXTURE1);
        s.gl->glBindTexture(GL_TEXTURE_2D, batch.light);
        s.gl->glDrawArrays(GL_TRIANGLES, batch.first, batch.count);
    };
    for (const auto& batch : batches) drawBatch(batch);
    const int w = image.width(), h = image.height();
    if (!s.models.draws.empty()) {
        if (pointIds) {
            if (s.target->textures().size() == 1)
                s.target->addColorAttachment(image.size(), GL_RGBA8);
            s.target->bind();
            const GLenum outputs[]{GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
            s.gl->glDrawBuffers(2, outputs);
            const GLfloat zero[4]{};
            s.gl->glClearBufferfv(GL_COLOR, 1, zero);
        }
        s.gl->glBindVertexArray(s.modelVao);
        s.gl->glBindBuffer(GL_ARRAY_BUFFER, s.modelBuffer);
        s.gl->glBufferData(GL_ARRAY_BUFFER, s.models.vertices.size() * sizeof(Vertex), s.models.vertices.data(), GL_STREAM_DRAW);
        s.gl->glDisable(GL_CULL_FACE);
        s.gl->glEnable(GL_CLIP_DISTANCE0);
        s.program->setUniformValue("worldSpace", GLint(true));
        s.program->setUniformValue("farClip", s.modelFarClip);
        s.program->setUniformValue(s.gridStepUniform, 0.f);
        s.program->setUniformValue(s.uvGridUniform, GLint(false));
        for (const auto& draw : s.models.draws) {
            s.program->setUniformValue("viewMatrix", draw.view);
            s.program->setUniformValue("modelTint", draw.selectionTint);
            s.program->setUniformValue("pickingColor", draw.pickingColor);
            for (int i = draw.firstBatch; i < draw.endBatch; ++i) drawBatch(s.models.batches[i]);
        }
        if (pointIds) {
            s.gl->glReadBuffer(GL_COLOR_ATTACHMENT1);
            s.gl->glReadPixels(0, 0, w, h, GL_BGRA, GL_UNSIGNED_BYTE, pointIds->bits());
            s.gl->glReadBuffer(GL_COLOR_ATTACHMENT0);
            const GLenum color = GL_COLOR_ATTACHMENT0;
            s.gl->glDrawBuffers(1, &color);
        }
    }
    auto* pixels = image.bits();
    s.gl->glPixelStorei(GL_PACK_ROW_LENGTH, GLint(image.bytesPerLine() / sizeof(QRgb)));
    s.gl->glReadPixels(0, 0, w, h, GL_BGRA, GL_UNSIGNED_BYTE, pixels);
    s.gl->glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    s.gl->glReadPixels(0, 0, w, h, GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
    const bool ok = s.gl->glGetError() == GL_NO_ERROR && s.ready;
    s.ready = ok;
    s.restore();
    return ok;
}
} // namespace gams
