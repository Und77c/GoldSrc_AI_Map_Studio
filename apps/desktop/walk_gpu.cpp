#include "walk_gpu.h"
#include "brush_backend.h"
#include "map_models.h"
#include <tuple>
#if defined(GAMS_VIEWPORT_LAB) && defined(Q_OS_WIN)
#include "brush_d3d11.h"
#endif
#include "editor_render.h"
#include "editor_sky.h"
#include "walk_lighting.h"
#include <QMatrix4x4>
#ifdef GAMS_VIEWPORT_LAB
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QOpenGLFramebufferObject>
#include <QOpenGLShaderProgram>
#endif
#include <cstddef>
#include <algorithm>
#include <map>
#include <vector>

namespace gams {
namespace {
#ifdef GAMS_VIEWPORT_LAB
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
uniform bool skyPass, hasSkyImages;
uniform vec2 skyViewport;
uniform vec3 skyForward, skyRight, skyUp;
uniform float skyPhase;
uniform sampler2D skyImage[6];
vec3 skyTexel(sampler2D face, vec2 uv) {
    ivec2 size = textureSize(face, 0);
    return texelFetch(face, clamp(ivec2(uv * size), ivec2(0), size-1), 0).rgb;
}
vec3 skyColor() {
    vec2 at = gl_FragCoord.xy;
    if (!hasSkyImages) {
        float h = clamp(0.5 - (at.y - 0.5 - skyViewport.y*0.5)/focalPixels + skyForward.z, 0.0, 1.0);
        float cloud = 0.5 + 0.5*sin(skyPhase + (at.x-0.5)*4.0/skyViewport.x);
        return floor(vec3(130,173,202) - vec3(76,73,30)*h + vec3(13,12,10)*cloud)/255.0;
    }
    vec2 d = (at - skyViewport*0.5)/focalPixels;
    vec3 ray = skyForward + d.x*skyRight - d.y*skyUp;
    vec3 a = abs(ray);
    if (a.x >= a.y && a.x >= a.z) {
        vec2 uv = 0.5 + 0.5*vec2(ray.x > 0.0 ? -ray.y : ray.y, -ray.z)/a.x;
        return ray.x > 0.0 ? skyTexel(skyImage[0], uv) : skyTexel(skyImage[1], uv);
    }
    if (a.y >= a.z) {
        vec2 uv = 0.5 + 0.5*vec2(ray.y > 0.0 ? ray.x : -ray.x, -ray.z)/a.y;
        return ray.y > 0.0 ? skyTexel(skyImage[2], uv) : skyTexel(skyImage[3], uv);
    }
    vec2 uv = 0.5 + 0.5*vec2(-ray.y, ray.z > 0.0 ? ray.x : -ray.x)/a.z;
    return ray.z > 0.0 ? skyTexel(skyImage[4], uv) : skyTexel(skyImage[5], uv);
}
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
    if (skyPass) rgb = skyColor();
    if (gridStep > 0.0 || uvGrid) {
        float footprint = max(0.01, 1.0 / (gl_FragCoord.w * focalPixels));
        if (gridStep > 0.0 && (onGridLine(gridCoord.x, gridStep, footprint) ||
                              onGridLine(gridCoord.y, gridStep, footprint)))
            rgb = vec3(82, 210, 220) / 255.0;
        vec2 texelWidth = max(vec2(.01), max(abs(dFdx(gridCoord.zw)), abs(dFdy(gridCoord.zw))));
        if (uvGrid && onGridLine(gridCoord.z, 16.0, texelWidth.x))
            rgb = vec3(245, 58, 44) / 255.0;
        if (uvGrid && onGridLine(gridCoord.w, 16.0, texelWidth.y))
            rgb = vec3(77, 238, 68) / 255.0;
    }
    if (modelTint < 0.0 && max(abs(diffuseCoord.x), abs(diffuseCoord.y)) > 0.92)
        rgb = vec3(255, 69, 69) / 255.0;
    result = vec4(rgb, 1);
    entityId = pickingColor;
})";
#endif
using Vertex = BrushGpuVertex;
using Batch = BrushGpuBatch;
struct LightTexture {
    unsigned id{};
    QVector<QVector3D> samples;
};
struct StaticBrushKey {
    QList<SceneBrush> brushes;
    QHash<QString, QImage> textures;
    RenderStyle style;
    int hiddenGroups;
    bool entityOpacity, dynamicSky, nativeSky, transparentToolTextures;
};
// Keep the existing streamed path for scenes that would require a large initial upload.
constexpr qsizetype staticBufferLimit = 16 * 1024 * 1024;
constexpr qsizetype textureCacheLimit = 128 * 1024 * 1024;
constexpr qsizetype rgba32fBytes = 4 * sizeof(float);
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
        if (textureBytes > textureCacheLimit) return false;
    }
    return bytes > 0;
}
} // namespace
struct WalkGpu::State {
    std::unique_ptr<BrushBackend> backend;
    QList<float> overlayDepth;
    bool vulkan{};
#ifdef GAMS_VIEWPORT_LAB
    QOpenGLContext context;
    QOpenGLContext* windowContext{};
    GLint destination{};
    QOffscreenSurface surface;
    QOpenGLContext* previous{};
    QSurface* previousSurface{};
    QOpenGLExtraFunctions* gl{};
    std::unique_ptr<QOpenGLShaderProgram> program;
    std::unique_ptr<QOpenGLFramebufferObject> target;
    GLuint vao{}, buffer{}, modelVao{}, modelBuffer{};
#endif
    unsigned white{};
    ModelGpuFrame models;
    using ModelKey = std::tuple<const mdl::Model*, int, int, int, bool>;
    using BatchRange = std::pair<int, int>;
    std::map<ModelKey, BatchRange> modelBatches;
    struct ResidentPose {
        std::weak_ptr<const mdl::Model> mesh;
        BatchRange batches;
    };
    std::map<ModelKey, ResidentPose> residentPoses;
    size_t residentVertices{}, residentBatches{};
    float modelFarClip{};
    QString device;
    bool attempted{}, ready{}, filter{}, nativeSky{};
#ifdef GAMS_VIEWPORT_LAB
    int lensUniform{}, maskUniform{}, gridStepUniform{}, uvGridUniform{}, focalPixelsUniform{};
#endif
    struct DiffuseTexture {
        unsigned id{};
        qsizetype bytes{};
    };
    QHash<qint64, DiffuseTexture> textures;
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
#ifdef GAMS_VIEWPORT_LAB
    void restore() {
        if (windowContext) {
            gl->glBindFramebuffer(GL_FRAMEBUFFER, GLuint(destination));
            gl->glDisable(GL_CLIP_DISTANCE0);
            gl->glDisable(GL_CULL_FACE);
            gl->glDisable(GL_DEPTH_TEST);
            gl->glBindVertexArray(0);
            return;
        }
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
#endif
    void releaseTexture(unsigned id) {
        if (backend) { backend->releaseTexture(id); return; }
#ifdef GAMS_VIEWPORT_LAB
        gl->glDeleteTextures(1, &id);
#endif
    }
    unsigned colorTexture(const QImage& rgba) {
#ifdef GAMS_VIEWPORT_LAB
        if (!backend) return texture(GL_RGBA8, rgba.width(), rgba.height(), GL_RGBA, GL_UNSIGNED_BYTE, rgba.constBits(), filter, true);
#endif
        return backend->colorTexture(rgba);
    }
    unsigned diffuseTexture(const QImage& image) {
        auto& entry = textures[image.cacheKey()];
        if (!entry.id) {
            const auto rgba = image.convertToFormat(QImage::Format_RGBA8888);
            entry = {colorTexture(rgba), rgba.sizeInBytes()};
            if (backend && entry.id) entry.bytes += backend->mipBytes(entry.id);
            if (!entry.id) ready = false;
            cacheBytes += entry.bytes;
        }
        return entry.id;
    }
    unsigned lightTexture(const WalkLightmap& lighting) {
#ifdef GAMS_VIEWPORT_LAB
        if (!backend) {
            static_assert(sizeof(QVector3D) == 3 * sizeof(float));
            return texture(GL_RGB32F, lighting.width, lighting.height, GL_RGB, GL_FLOAT,
                           lighting.colors.constData(), true, false);
        }
#endif
        return backend->lightTexture(lighting);
    }
    void clearGeometry() {
        clearModelGeometry();
        staticKey.reset();
        staticBatches.clear();
        staticBytes = 0;
    }
    void trimVulkanCache() {
        // Read last frame's actual draws before begin() resets the transient batches.
        QSet<unsigned> active;
        for (const auto& batch : pass == BrushPass::Stream ? batches : staticBatches) {
            active.insert(batch.diffuse);
            active.insert(batch.light);
        }
        for (const auto& draw : models.draws)
            for (int i = draw.firstBatch; i < draw.endBatch; ++i)
                active.insert(models.batches[i].diffuse);
        for (const auto& overlay : models.overlays)
            active.insert(overlay.batch.diffuse);

        // Cached batches contain texture IDs. Rebuild them after any eviction.
        clearGeometry();
        for (bool allowActive : {false, true}) {
            auto evict = [&](unsigned id, qsizetype bytes) {
                if (cacheBytes <= textureCacheLimit || (!allowActive && active.contains(id))) return false;
                releaseTexture(id);
                cacheBytes -= bytes;
                return true;
            };
            textures.removeIf([&](auto it) { return evict(it.value().id, it.value().bytes); });
            std::erase_if(lights, [&](const auto& item) {
                return evict(item.second.id, item.second.samples.size() * rgba32fBytes);
            });
            if (cacheBytes <= textureCacheLimit) break;
        }
    }
    void clearCache() {
        clearGeometry();
        for (const auto& entry : textures)
            releaseTexture(entry.id);
        for (auto& item : lights)
            releaseTexture(item.second.id);
        textures.clear();
        lights.clear();
        cacheBytes = 0;
    }
    void clearModelGeometry() {
        residentPoses.clear();
        residentVertices = residentBatches = models.uploadedVertices = 0;
        models.vertices.clear();
        models.batches.clear();
    }
#ifdef GAMS_VIEWPORT_LAB
    bool init() {
        gl = (windowContext ? windowContext : &context)->extraFunctions();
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
        if (windowContext ? QOpenGLContext::currentContext() != windowContext : !context.makeCurrent(&surface))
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
#endif
};
WalkGpu::WalkGpu(BrushApi api) : state(std::make_unique<State>()) {
    state->vulkan = api == BrushApi::Vulkan;
    if (state->vulkan) state->backend = makeVulkanBrushBackend();
#if defined(GAMS_VIEWPORT_LAB) && defined(Q_OS_WIN)
    if (api == BrushApi::Direct3D11) state->backend = std::make_unique<BrushD3d11>();
#endif
}
#ifdef GAMS_VIEWPORT_LAB
WalkGpu::WalkGpu(BrushApi api, QOpenGLContext* windowContext) : WalkGpu(api) {
    state->windowContext = windowContext;
}
#endif
WalkGpu::~WalkGpu() = default;
std::shared_ptr<VulkanRayDevice> WalkGpu::rayDevice() {
    return state->backend ? state->backend->rayDevice() : nullptr;
}
bool WalkGpu::hasWindowTarget() const {
#ifdef GAMS_VIEWPORT_LAB
    return state->windowContext && !state->backend;
#else
    return false;
#endif
}
QString WalkGpu::device() const { return state->device; }
bool WalkGpu::isVulkan() const { return state->vulkan; }
QList<float>& WalkGpu::overlayDepth() { return state->overlayDepth; }
BrushTextureStats WalkGpu::textureStats() const {
    return state->backend ? state->backend->textureStats() : BrushTextureStats{};
}
qsizetype WalkGpu::lastReadbackBytes() const {
    return state->backend ? state->backend->lastReadbackBytes() : 0;
}
qsizetype WalkGpu::staticBufferBytes() const { return state->staticBytes; }
const QList<qsizetype>& WalkGpu::compositedBrushes() const { return state->compositedBrushes; }
bool WalkGpu::begin(QSize size, float focal, bool filter, bool masked, int gridStep, bool uvGrid) {
    auto& s = *state;
    if (s.attempted && !s.ready)
        return false;
    const bool first = !s.attempted;
    s.nativeSky = false;
    if (s.vulkan && s.filter == filter && s.cacheBytes > textureCacheLimit)
        s.trimVulkanCache();
    if (std::any_of(s.residentPoses.begin(), s.residentPoses.end(),
                    [](const auto& entry) { return entry.second.mesh.expired(); }))
        s.clearModelGeometry();
    s.models.batches.resize(s.residentBatches);
    s.models.vertices.resize(s.residentVertices);
    s.models.draws.clear();
    s.models.overlays.clear();
    s.modelBatches.clear();
    s.vertices.clear();
    s.batches.clear();
    s.pass = BrushPass::Stream;
    s.checkedStatic = false;
    s.attempted = true;
    if (s.backend) {
        if (s.filter != filter || s.cacheBytes > textureCacheLimit) s.clearCache();
        s.filter = filter;
        s.ready = s.backend->begin(size, focal, filter, masked, gridStep, uvGrid);
        if (s.ready && first) s.device = s.backend->deviceName();
        return s.ready;
    }
#ifdef GAMS_VIEWPORT_LAB
    if (first && !s.windowContext) {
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
    if (s.windowContext) {
        if (s.previous != s.windowContext) return false;
        s.windowContext->functions()->glGetIntegerv(GL_FRAMEBUFFER_BINDING, &s.destination);
    } else if (!s.context.makeCurrent(&s.surface)) return false;
    if (first && !s.init()) {
        s.restore();
        return false;
    }
    if (s.filter != filter || s.cacheBytes > textureCacheLimit)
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
    s.gl->glDisable(GL_SCISSOR_TEST);
    s.gl->glDisable(GL_BLEND);
    s.gl->glDisable(GL_STENCIL_TEST);
    s.gl->glDepthMask(GL_TRUE);
    s.gl->glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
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
#else
    return false;
#endif
}
WalkGpu::BrushPass WalkGpu::prepareStaticBrushes(const BrushScene& scene, const EditorCamera& camera,
                                                 const QHash<QString, QImage>& textures, RenderStyle style,
                                                 int hiddenGroups) {
    auto& s = *state;
    s.checkedStatic = true;
    const auto& key = s.staticKey;
    if (!key || !key->brushes.isSharedWith(scene.brushes) || !key->textures.isSharedWith(textures) ||
        key->style != style || key->hiddenGroups != hiddenGroups || key->entityOpacity != camera.entityOpacity ||
        key->dynamicSky != camera.dynamicSky || key->nativeSky != s.nativeSky || key->transparentToolTextures != camera.transparentToolTextures) {
        s.staticKey.emplace(StaticBrushKey{scene.brushes, textures, style, hiddenGroups, camera.entityOpacity,
                                           camera.dynamicSky, s.nativeSky, camera.transparentToolTextures});
        s.fitsStatic = fitsStaticPass(*s.staticKey);
        s.compositedBrushes.clear();
        if (s.fitsStatic && (camera.dynamicSky || camera.entityOpacity || camera.transparentToolTextures)) {
            for (qsizetype i = 0; i < scene.brushes.size(); ++i) {
                const auto& solid = scene.brushes[i];
                const bool compositedFace = std::any_of(solid.faces.begin(), solid.faces.end(), [&](const auto& face) {
                    return (!s.nativeSky && camera.dynamicSky && face.texture.compare("SKY", Qt::CaseInsensitive) == 0) ||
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
    if (s.backend) {
        s.backend->setWorld(view, camera.farClip);
        return s.pass;
    }
#ifdef GAMS_VIEWPORT_LAB
    s.program->setUniformValue("viewMatrix", view);
    s.program->setUniformValue("farClip", camera.farClip);
    s.program->setUniformValue("worldSpace", GLint(true));
    s.gl->glEnable(GL_CLIP_DISTANCE0);
    s.gl->glEnable(GL_CULL_FACE);
#endif
    return s.pass;
}
bool WalkGpu::configureSky(const EditorCamera& camera, QSize pixels) {
    auto& s = *state;
    if (s.backend) {
        if (!camera.sky || !camera.sky->available())
            s.nativeSky = s.backend->setProceduralSky(pixels, camera.forward().z(), float(camera.skySeconds * .35 + camera.yaw * .025));
        return s.nativeSky;
    }
#ifdef GAMS_VIEWPORT_LAB
    if (!s.windowContext) return false;
    s.nativeSky = true;
    s.program->setUniformValue("skyViewport", QVector2D(pixels.width(), pixels.height()));
    s.program->setUniformValue("skyForward", camera.forward());
    s.program->setUniformValue("skyRight", camera.right());
    s.program->setUniformValue("skyUp", QVector3D::crossProduct(camera.right(), camera.forward()));
    s.program->setUniformValue("skyPhase", float(camera.skySeconds*.35 + camera.yaw*.025));
    const bool textured = camera.sky && camera.sky->available();
    s.program->setUniformValue("hasSkyImages", GLint(textured));
    if (!textured) return true;
    GLint units[6]{2,3,4,5,6,7};
    s.program->setUniformValueArray("skyImage", units, 6);
    for (int i = 0; i < 6; ++i) {
        s.gl->glActiveTexture(GL_TEXTURE0 + units[i]);
        const auto texture = s.diffuseTexture(camera.sky->images()[i]);
        s.gl->glBindTexture(GL_TEXTURE_2D, texture);
    }
    s.gl->glActiveTexture(GL_TEXTURE0);
#else
    Q_UNUSED(camera);
    Q_UNUSED(pixels);
#endif
    return s.nativeSky;
}
void WalkGpu::face(const QList<WalkViewVertex>& poly, FaceKey key, const QImage* image, QRgb flat, float shade,
                   const WalkLightmap* lighting, bool selected, bool sky, QRect blendBounds, int alpha) {
    auto& s = *state;
    unsigned diffuse = s.white, light = s.white;
    if (image && image->isNull())
        image = nullptr;
    if (image) {
        diffuse = s.diffuseTexture(*image);
        flat = qRgb(255, 255, 255);
    }
    if (lighting) {
        auto& entry = s.lights[key];
        if (!entry.id || entry.samples.constData() != lighting->colors.constData()) {
            if (!entry.id || !s.backend || !s.backend->updateLightTexture(entry.id, *lighting)) {
                if (entry.id) s.releaseTexture(entry.id);
                entry.id = s.lightTexture(*lighting);
                if (!entry.id) s.ready = false;
            }
            const qsizetype bytesPerSample = s.backend ? rgba32fBytes : sizeof(QVector3D);
            s.cacheBytes += (lighting->colors.size() - entry.samples.size()) * bytesPerSample;
            entry.samples = lighting->colors;
        }
        light = entry.id;
        shade = 1;
    }
    const bool overlay = !blendBounds.isEmpty();
    auto& vertices = overlay ? s.models.vertices : s.vertices;
    const int start = int(vertices.size());
    const float offset = s.filter ? .5f : 0.f;
    auto append = [&](const WalkViewVertex& p) {
        vertices.push_back(
            {p.view.x(), p.view.y(), p.view.z(), image ? float(p.uv.x() + offset) / image->width() : 0,
             image ? float(p.uv.y() + offset) / image->height() : 0,
             lighting ? float((p.plane.x() - lighting->u0) * lighting->us + .5) / lighting->width :
                        (overlay ? float(alpha) : 0.f),
             lighting ? float((p.plane.y() - lighting->v0) * lighting->vs + .5) / lighting->height : 0,
             qRed(flat) * shade / 255.f, qGreen(flat) * shade / 255.f, qBlue(flat) * shade / 255.f,
             selected ? 2.f / 3.f : 0.f, float(p.plane.x()), float(p.plane.y()), float(p.uv.x()), float(p.uv.y())});
    };
    for (int i = 2; i < poly.size(); ++i) {
        append(poly[0]);
        append(poly[i - 1]);
        append(poly[i]);
    }
    const int count = int(vertices.size()) - start;
    if (overlay) {
        s.models.overlays.push_back({{diffuse, 0, start, count}, blendBounds});
        return;
    }
    if (!s.batches.empty() && s.batches.back().diffuse == diffuse && s.batches.back().light == light && s.batches.back().sky == sky)
        s.batches.back().count += count;
    else
        s.batches.push_back({diffuse, light, start, count, sky});
}
void WalkGpu::marker(const ScenePoint& point, const EditorCamera& camera, const QMatrix4x4& view, bool selected) {
    auto& frame = state->models;
    const auto eye = camera.eye - point.position;
    const bool teleport = point.isTeleportDestination();
    const auto& colors = teleport ? teleportMarkerColors : pointMarkerColors;
    constexpr QPoint corners[]{{-1,-1},{1,-1},{1,1},{-1,1}};
    const int first = int(frame.vertices.size());
    auto vertex = [&](QVector3D pos, QPoint uv, QRgb color) {
        frame.vertices.push_back({pos.x(), pos.y(), pos.z(), float(uv.x()), float(uv.y()),
                                  0, 0, qRed(color)/255.f, qGreen(color)/255.f, qBlue(color)/255.f, 0, 0, 0, 0, 0});
    };
    for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(eye[axis]) <= pointCubeHalfSize) continue;
        for (int i : {0,1,2,0,2,3}) {
            auto pos = point.position;
            pos[axis] += std::copysign(pointCubeHalfSize, eye[axis]);
            pos[(axis+1)%3] += corners[i].x()*pointCubeHalfSize;
            pos[(axis+2)%3] += corners[i].y()*pointCubeHalfSize;
            vertex(pos, corners[i], colors[axis]);
        }
    }
    if (teleport && !point.forward.isNull())
        for (auto pos : teleportArrowTriangles(point, camera)) vertex(pos, {}, entityDirectionColor);
    if (first == int(frame.vertices.size())) return;
    const int batch = int(frame.batches.size());
    frame.batches.push_back({state->white,state->white,first,int(frame.vertices.size())-first});
    const quint32 id = quint32(point.entity)+1;
    frame.draws.push_back({view,{qRed(id)/255.f,qGreen(id)/255.f,qBlue(id)/255.f,qAlpha(id)/255.f},
                           selected ? -1.f : 0.f,batch,batch+1});
    state->modelFarClip = camera.farClip;
}
void WalkGpu::model(const MapModel& model, const EditorCamera& camera, const QMatrix4x4& view,
                    RenderStyle style, int entity, bool selected) {
    auto& s = *state;
    auto& frame = s.models;
    const auto key = std::make_tuple(model.mesh.get(), model.sequence, model.body, model.skin, style == RenderStyle::Flat);
    const auto& sequences = model.mesh->sequences;
    const bool fixedPose = camera.modelSeconds == 0 || model.sequence < 0 || model.sequence >= sequences.size() ||
                           sequences[model.sequence].frames <= 1;
    auto [entry, inserted] = s.modelBatches.try_emplace(key);
    const auto resident = fixedPose ? s.residentPoses.find(key) : s.residentPoses.end();
    if (inserted && resident != s.residentPoses.end()) {
        entry->second = resident->second.batches;
    } else if (inserted) {
        const int firstBatch = int(frame.batches.size());
        const size_t firstVertex = frame.vertices.size();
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
        // Keep only a contiguous prefix. Animated poses and markers use the transient tail.
        if (fixedPose && firstVertex == s.residentVertices && size_t(firstBatch) == s.residentBatches &&
            frame.vertices.size() > firstVertex &&
            frame.vertices.size() * sizeof(Vertex) + frame.batches.size() * sizeof(Batch) <= staticBufferLimit) {
            s.residentPoses.emplace(key, State::ResidentPose{model.mesh, entry->second});
            s.residentVertices = frame.vertices.size();
            s.residentBatches = frame.batches.size();
        }
    }
    const auto [first, end] = entry->second;
    const quint32 id = quint32(entity) + 1;
    const QVector4D picking(qRed(id)/255.f, qGreen(id)/255.f, qBlue(id)/255.f, qAlpha(id)/255.f);
    frame.draws.push_back({view * model.transform, picking, selected ? 2.f/3.f : 0.f, first, end});
    s.modelFarClip = camera.farClip;
}
bool WalkGpu::resolve(QImage& image, QList<float>& depth, QImage* pointIds, bool keepOnGpu,
                      const BrushScene* stationarySelection) {
    auto& s = *state;
    if (s.backend) {
        const auto& batches = s.pass == BrushPass::Reuse ? s.staticBatches : s.batches;
        // Keep the original batches and their texture IDs together. Reuse still
        // goes through prepareStaticBrushes and its full material/scene key.
        const bool preserve = s.vulkan && stationarySelection && s.pass == BrushPass::Stream &&
            s.staticBytes && s.staticKey && s.staticKey->brushes.isSharedWith(stationarySelection->brushes) &&
            s.vertices.size() <= staticBufferLimit / sizeof(Vertex);
        const auto mode = preserve ? BrushPass::StreamSelection : s.pass;
        s.ready = s.ready && s.backend->render(s.vertices, batches, mode, s.models, s.modelFarClip, image, depth, pointIds);
        if (s.ready) s.models.uploadedVertices = s.residentVertices;
        if (!preserve || !s.ready) s.finishUpload(s.ready ? qsizetype(s.vertices.size() * sizeof(Vertex)) : 0);
        return s.ready;
    }
#ifdef GAMS_VIEWPORT_LAB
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
    bool skyPass = false;
    s.program->setUniformValue("skyPass", GLint(false));
    auto drawBatch = [&](const Batch& batch) {
        if (skyPass != batch.sky) {
            skyPass = batch.sky;
            s.program->setUniformValue("skyPass", GLint(skyPass));
        }
        s.gl->glActiveTexture(GL_TEXTURE0);
        s.gl->glBindTexture(GL_TEXTURE_2D, batch.diffuse);
        s.gl->glActiveTexture(GL_TEXTURE1);
        s.gl->glBindTexture(GL_TEXTURE_2D, batch.light);
        s.gl->glDrawArrays(GL_TRIANGLES, batch.first, batch.count);
    };
    for (const auto& batch : batches) drawBatch(batch);
    const auto size = s.target->size();
    const int w = size.width(), h = size.height();
    if (!s.models.draws.empty()) {
        if (pointIds || keepOnGpu) {
            if (s.target->textures().size() == 1)
                s.target->addColorAttachment(size, GL_RGBA8);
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
        if (pointIds || keepOnGpu) {
            if (pointIds) {
                s.gl->glReadBuffer(GL_COLOR_ATTACHMENT1);
                s.gl->glReadPixels(0, 0, w, h, GL_BGRA, GL_UNSIGNED_BYTE, pointIds->bits());
            }
            s.gl->glReadBuffer(GL_COLOR_ATTACHMENT0);
            const GLenum color = GL_COLOR_ATTACHMENT0;
            s.gl->glDrawBuffers(1, &color);
        }
    }
    if (!keepOnGpu) {
        auto* pixels = image.bits();
        s.gl->glPixelStorei(GL_PACK_ROW_LENGTH, GLint(image.bytesPerLine() / sizeof(QRgb)));
        s.gl->glReadPixels(0, 0, w, h, GL_BGRA, GL_UNSIGNED_BYTE, pixels);
        s.gl->glPixelStorei(GL_PACK_ROW_LENGTH, 0);
        s.gl->glReadPixels(0, 0, w, h, GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
    }
    const bool ok = s.gl->glGetError() == GL_NO_ERROR && s.ready;
    s.ready = ok;
    s.restore();
    return ok;
#else
    Q_UNUSED(keepOnGpu);
    return false;
#endif
}
#ifdef GAMS_VIEWPORT_LAB
std::optional<int> WalkGpu::pointAt(QPoint pixel) {
    auto& s = *state;
    if (!s.windowContext || QOpenGLContext::currentContext() != s.windowContext || !s.target ||
        !QRect(QPoint(), s.target->size()).contains(pixel)) return {};
    if (s.models.draws.empty()) return -1;
    GLint previous{};
    s.gl->glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previous);
    s.gl->glBindFramebuffer(GL_READ_FRAMEBUFFER, s.target->handle());
    s.gl->glReadBuffer(GL_COLOR_ATTACHMENT1);
    quint32 id{};
    s.gl->glReadPixels(pixel.x(), pixel.y(), 1, 1, GL_BGRA, GL_UNSIGNED_BYTE, &id);
    s.gl->glReadBuffer(GL_COLOR_ATTACHMENT0);
    s.gl->glBindFramebuffer(GL_READ_FRAMEBUFFER, previous);
    if (s.gl->glGetError() != GL_NO_ERROR) return {};
    return int(id) - 1;
}
void WalkGpu::present(unsigned framebuffer, QSize pixels) {
    auto& s = *state;
    const auto size = s.target->size();
    s.gl->glDisable(GL_SCISSOR_TEST);
    s.gl->glBindFramebuffer(GL_READ_FRAMEBUFFER, s.target->handle());
    s.gl->glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
    s.gl->glBlitFramebuffer(0, 0, size.width(), size.height(), 0, pixels.height(), pixels.width(), 0,
                            GL_COLOR_BUFFER_BIT, GL_LINEAR);
    s.gl->glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
}
#endif
} // namespace gams
