#include "model3d/model_view.h"

#include "hwio/core/error.h"
#include "model3d/gltf_model.h"
#include "model3d/model3d_log.h"
#include "model3d/orbit_camera.h"
#include "model3d/view_scene.h"
#include "model3d/view_spec.h"
#include "system_preferences.h"

#include <QByteArray>
#include <QColor>
#include <QEvent>
#include <QEventPoint>
#include <QFile>
#include <QFocusEvent>
#include <QGuiApplication>
#include <QIODevice>
#include <QImage>
#include <QKeyEvent>
#include <QLineF>
#include <QLoggingCategory>
#include <QMatrix4x4>
#include <QMetaObject>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QObject>
#include <QPointF>
#include <QQuickItem>
#include <QQuickRhiItem>
#include <QQuickWindow>
#include <QRectF>
#include <QSGRendererInterface>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QStringLiteral>
#include <QStyleHints>
#include <QTouchEvent>
#include <QVariantMap>
#include <QVector3D>
#include <QWheelEvent>
#include <QtContainerFwd>
#include <QtCore/qnamespace.h>
#include <QtCore/qtmetamacros.h>
#include <QtTypes>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <memory>
#include <optional>
#include <rhi/qrhi.h>
#include <rhi/qshader.h>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace hwio::gui::model3d {

namespace {

constexpr int stepAnimationMs = 250; // plan 0074: moving to the next step's pose
constexpr int animationTickMs = 16;  // ~60 Hz while the camera animates
constexpr float dragDegreesPerPx = 0.5F;
constexpr float keyRotateDegrees = 10.0F;
constexpr float zoomStep = 0.9F;          // one wheel notch or one + key: 10 % closer
constexpr double minPinchSpacingPx = 1.0; // two touch points closer than this do not zoom
constexpr float minGestureFactor = 0.1F;  // one touchpad gesture step: at most 10 times farther
constexpr int maxSlotChars = 64;
constexpr int msaaSamples = 4; // MSAA 4x (plan 0074)

const QString assetPrefix = QStringLiteral(":/qt/qml/HardwarioMonitor/assets/");
const QString shaderPrefix = QStringLiteral(":/hwio/shaders/");

// Uniform blocks of model.vert / model.frag (std140; every member a vec4 or a mat4).
constexpr std::size_t frameUniformFloats = 16 + 4 + 4 + 4; // mvp, eye, lightDir, params
constexpr std::size_t rangeUniformFloats = 4 + 4 + 4;      // baseColor, highlight, flags
constexpr quint32 frameUniformBytes = frameUniformFloats * sizeof(float);
constexpr quint32 rangeUniformBytes = rangeUniformFloats * sizeof(float);

// Lighting (one headlight-like Blinn-Phong light above the eye, plus ambient).
constexpr float ambientLight = 0.38F;
constexpr float ambientDark = 0.32F;
constexpr float specularStrength = 0.22F;
constexpr float shininess = 32.0F;

[[nodiscard]] bool validSlot(const QString& slot) {
    if (slot.isEmpty() || slot.size() > maxSlotChars) {
        return false;
    }
    return std::ranges::all_of(slot, [](QChar c) {
        return (c >= QLatin1Char('a') && c <= QLatin1Char('z')) ||
               (c >= QLatin1Char('0') && c <= QLatin1Char('9')) || c == QLatin1Char('-');
    });
}

// Reads a resource file, at most `limit` + 1 bytes (the parsers reject anything over `limit`).
[[nodiscard]] std::optional<QByteArray> readResource(const QString& path, std::size_t limit) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }
    return file.read(static_cast<qint64>(limit) + 1);
}

[[nodiscard]] std::span<const std::byte> bytesOf(const QByteArray& data) {
    return std::as_bytes(std::span(data.constData(), static_cast<std::size_t>(data.size())));
}

[[nodiscard]] QString errorText(const hwio::Error& error) {
    return QString::fromStdString(error.messageEn + " (" + error.detail + ")");
}

[[nodiscard]] bool hardwareGraphicsApi(QSGRendererInterface::GraphicsApi api) {
    switch (api) {
    case QSGRendererInterface::OpenGL:
    case QSGRendererInterface::Vulkan:
    case QSGRendererInterface::Metal:
    case QSGRendererInterface::Direct3D11:
    case QSGRendererInterface::Direct3D12:
        return true;
    default:
        return false;
    }
}

// sRGB colour (QColor) as stored in the uniform block: the shader linearizes it.
[[nodiscard]] std::array<float, 4> rgba(const QColor& color) {
    return {color.redF(), color.greenF(), color.blueF(), color.alphaF()};
}

// An invalid QShader when the resource is missing or not a .qsb file.
[[nodiscard]] QShader loadShader(const QString& name) {
    QFile file(shaderPrefix + name);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QShader::fromSerialized(file.readAll());
}

// See RenderTestHooks: written by a test on the GUI thread, read only while the GUI thread is the
// caller or blocked by Qt Quick (createRenderer(), renderState()).
RenderTestHooks& renderTestHooks() {
    static RenderTestHooks hooks;
    return hooks;
}

// Render thread: owns every QRhi resource of one ModelView (plan 0074 "Threads").
class ModelRenderer final : public QQuickRhiItemRenderer {
public:
    explicit ModelRenderer(const RenderTestHooks& hooks) : m_hooks(hooks) {}
    ~ModelRenderer() override = default;
    ModelRenderer(const ModelRenderer&) = delete;
    ModelRenderer& operator=(const ModelRenderer&) = delete;
    ModelRenderer(ModelRenderer&&) = delete;
    ModelRenderer& operator=(ModelRenderer&&) = delete;

protected:
    void initialize(QRhiCommandBuffer* cb) override;
    void synchronize(QQuickRhiItem* item) override;
    void render(QRhiCommandBuffer* cb) override;

private:
    void releaseAll();
    void releaseMesh();
    [[nodiscard]] bool createBase();
    [[nodiscard]] bool createPipeline();
    [[nodiscard]] bool createMesh();
    void uploadMesh(QRhiResourceUpdateBatch* updates);
    void writeRangeUniforms(QRhiResourceUpdateBatch* updates);
    void writeFrameUniforms(QRhiResourceUpdateBatch* updates);
    void writeHighlightFrame(QRhiResourceUpdateBatch* updates);
    void drawHighlightFrame(QRhiCommandBuffer* cb);
    // The renderer cannot draw anything with this QRhi (base resources, pipeline).
    void setPermanentError(const QString& detail);
    // The current model cannot be drawn.
    void setModelError(const QString& detail);

    // State copied in synchronize().
    std::optional<Model> m_model;
    std::uint64_t m_modelGeneration = 0;
    RenderState m_state;
    RenderTestHooks m_hooks;
    bool m_meshDirty = false;         // createMesh() needed (synchronize())
    bool m_meshUploadPending = false; // uploadMesh() needed (render())
    bool m_rangesDirty = false;
    bool m_frameDirty = false;

    // Errors: everything that can fail runs in initialize() and synchronize(), which Qt Quick calls
    // one after the other while the GUI thread is blocked, and the end of synchronize() hands the
    // error to the item. The item remembers it for its next slots (HWioModelView::m_renderError).
    QString m_permanentError; // until the QRhi changes
    QString m_modelError;     // until the model changes
    bool m_errorReported = false;

    // QRhi resources (all from m_rhi).
    QRhi* m_rhi = nullptr; // not owned: Qt Quick's QRhi of the window
    int m_sampleCount = 1;
    QRhiTexture::Format m_textureFormat = QRhiTexture::RGBA8;
    std::unique_ptr<QRhiBuffer> m_frameUniforms;
    std::unique_ptr<QRhiTexture> m_whiteTexture;
    std::unique_ptr<QRhiSampler> m_sampler;
    std::unique_ptr<QRhiGraphicsPipeline> m_pipeline;
    std::unique_ptr<QRhiShaderResourceBindings> m_layoutBindings; // the pipeline's layout
    bool m_whiteUploaded = false;
    QShader m_vertexShader; // invalid until loaded
    QShader m_fragmentShader;
    // Mesh of m_model.
    std::unique_ptr<QRhiBuffer> m_vertices;
    std::unique_ptr<QRhiBuffer> m_indices;
    std::unique_ptr<QRhiBuffer> m_rangeUniforms; // Model::ranges, then the highlight frame
    quint32 m_rangeStride = 0;
    // The highlight frame (view_scene.h), highlightFrameVertices vertices.
    std::unique_ptr<QRhiBuffer> m_frameVertices;
    std::vector<std::unique_ptr<QRhiTexture>> m_textures;
    // [0]: the white texture, [1 + i]: m_textures[i].
    std::vector<std::unique_ptr<QRhiShaderResourceBindings>> m_bindings;
};

void ModelRenderer::setPermanentError(const QString& detail) {
    m_permanentError = detail;
    m_errorReported = false;
}

void ModelRenderer::setModelError(const QString& detail) {
    m_modelError = detail;
    m_errorReported = false;
}

void ModelRenderer::releaseMesh() {
    m_bindings.clear();
    m_textures.clear();
    m_rangeUniforms.reset();
    m_indices.reset();
    m_vertices.reset();
    m_rangeStride = 0;
    m_meshUploadPending = false;
}

void ModelRenderer::releaseAll() {
    releaseMesh();
    m_pipeline.reset();
    m_layoutBindings.reset();
    m_frameVertices.reset();
    m_sampler.reset();
    m_whiteTexture.reset();
    m_frameUniforms.reset();
    m_whiteUploaded = false;
}

bool ModelRenderer::createBase() {
    if (!m_vertexShader.isValid() || !m_fragmentShader.isValid()) {
        m_vertexShader = loadShader(QStringLiteral("model.vert.qsb"));
        m_fragmentShader = loadShader(QStringLiteral("model.frag.qsb"));
        if (!m_vertexShader.isValid() || !m_fragmentShader.isValid()) {
            setPermanentError(QStringLiteral("the model shaders are missing or invalid"));
            return false;
        }
    }
    if (!m_rhi->isFeatureSupported(QRhi::ElementIndexUint)) {
        setPermanentError(QStringLiteral("the graphics driver has no 32-bit index support"));
        return false;
    }
    m_frameUniforms.reset(
        m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, frameUniformBytes));
    m_whiteTexture.reset(m_rhi->newTexture(QRhiTexture::RGBA8, QSize(1, 1)));
    m_frameVertices.reset(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer,
                                           highlightFrameVertices * sizeof(Vertex)));
    m_sampler.reset(m_rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None,
                                      QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge));
    // The layout bindings: the range uniforms are bound with a dynamic offset of one range.
    m_layoutBindings.reset(m_rhi->newShaderResourceBindings());
    if (!m_frameUniforms->create() || !m_whiteTexture->create() || !m_sampler->create() ||
        !m_frameVertices->create()) {
        setPermanentError(QStringLiteral("cannot create the base graphics resources"));
        return false;
    }
    // A placeholder range buffer for the layout (one range).
    m_layoutBindings->setBindings(
        {QRhiShaderResourceBinding::uniformBuffer(
             0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage,
             m_frameUniforms.get()),
         QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(
             1, QRhiShaderResourceBinding::FragmentStage, m_frameUniforms.get(), rangeUniformBytes),
         QRhiShaderResourceBinding::sampledTexture(2, QRhiShaderResourceBinding::FragmentStage,
                                                   m_whiteTexture.get(), m_sampler.get())});
    if (!m_layoutBindings->create() || m_hooks.failBase) {
        setPermanentError(QStringLiteral("cannot create the shader resource bindings"));
        return false;
    }
    m_whiteUploaded = false;
    m_frameDirty = true;
    return true;
}

bool ModelRenderer::createPipeline() {
    m_pipeline.reset(m_rhi->newGraphicsPipeline());
    m_pipeline->setShaderStages(
        {{QRhiShaderStage::Vertex, m_vertexShader}, {QRhiShaderStage::Fragment, m_fragmentShader}});
    QRhiVertexInputLayout layout;
    layout.setBindings({QRhiVertexInputBinding(sizeof(Vertex))});
    layout.setAttributes(
        {QRhiVertexInputAttribute(0, 0, QRhiVertexInputAttribute::Float3,
                                  offsetof(Vertex, position)),
         QRhiVertexInputAttribute(0, 1, QRhiVertexInputAttribute::Float3, offsetof(Vertex, normal)),
         QRhiVertexInputAttribute(0, 2, QRhiVertexInputAttribute::Float2, offsetof(Vertex, uv))});
    m_pipeline->setVertexInputLayout(layout);
    m_pipeline->setTopology(QRhiGraphicsPipeline::Triangles);
    m_pipeline->setCullMode(QRhiGraphicsPipeline::None); // double-sided and CAD-exported faces
    m_pipeline->setDepthTest(true);
    m_pipeline->setDepthWrite(true);
    m_pipeline->setSampleCount(m_sampleCount);
    m_pipeline->setShaderResourceBindings(m_layoutBindings.get());
    m_pipeline->setRenderPassDescriptor(renderTarget()->renderPassDescriptor());
    if (!m_pipeline->create() || m_hooks.failPipeline) {
        setPermanentError(QStringLiteral("cannot create the graphics pipeline"));
        return false;
    }
    return true;
}

// Called before every synchronize() (qquickrhiitem.cpp, Qt 6.8), not only when something changed.
void ModelRenderer::initialize(QRhiCommandBuffer* /*cb*/) {
    if (m_rhi != rhi()) {
        releaseAll();
        m_rhi = rhi();
        m_permanentError.clear();
        m_modelError.clear();
        m_meshDirty = m_model.has_value();
        if (!createBase()) {
            releaseAll();
        }
    }
    if (!m_permanentError.isEmpty()) {
        return; // nothing to build a pipeline on
    }
    if (m_sampleCount != renderTarget()->sampleCount()) {
        m_sampleCount = renderTarget()->sampleCount();
        m_pipeline.reset();
    }
    const QRhiTexture* finalTexture = m_sampleCount > 1 ? resolveTexture() : colorTexture();
    if (finalTexture != nullptr && m_textureFormat != finalTexture->format()) {
        m_textureFormat = finalTexture->format();
        m_pipeline.reset();
    }
    if (!m_pipeline && !createPipeline()) {
        releaseAll();
    }
}

void ModelRenderer::synchronize(QQuickRhiItem* item) {
    auto* view = qobject_cast<HWioModelView*>(item);
    if (view == nullptr) {
        return;
    }
    RenderState state = view->renderState();
    if (state.modelGeneration != m_modelGeneration) {
        // The only copy of the mesh: when a new model was loaded (plan 0074 "Threads").
        m_model = view->model();
        m_modelGeneration = state.modelGeneration;
        m_modelError.clear();
        m_meshDirty = true;
        m_rangesDirty = true;
    }
    if (state.rangeHighlighted != m_state.rangeHighlighted ||
        state.highlightColor != m_state.highlightColor) {
        m_rangesDirty = true;
    }
    if (state.frame != m_state.frame) {
        m_frameDirty = true;
    }
    m_hooks = state.testHooks;
    m_state = std::move(state);
    if (m_meshDirty && m_pipeline) {
        m_meshDirty = false;
        if (!createMesh()) {
            releaseMesh();
        }
    }
    const bool permanent = !m_permanentError.isEmpty();
    if (!m_errorReported && (permanent || !m_modelError.isEmpty())) {
        m_errorReported = true;
        view->reportRenderError(RenderError{.detail = permanent ? m_permanentError : m_modelError,
                                            .permanent = permanent,
                                            .modelGeneration = m_modelGeneration});
    }
}

bool ModelRenderer::createMesh() {
    releaseMesh();
    if (!m_model || m_model->ranges.empty()) {
        return true;
    }
    const Model& model = *m_model;
    const auto vertexBytes = static_cast<quint32>(model.vertices.size() * sizeof(Vertex));
    const auto indexBytes = static_cast<quint32>(model.indices.size() * sizeof(std::uint32_t));
    m_vertices.reset(
        m_rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, vertexBytes));
    m_indices.reset(m_rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::IndexBuffer, indexBytes));
    m_rangeStride = static_cast<quint32>(m_rhi->ubufAligned(rangeUniformBytes));
    m_rangeUniforms.reset(
        m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                         m_rangeStride * static_cast<quint32>(model.ranges.size() + 1)));
    if (!m_vertices->create() || !m_indices->create() || !m_rangeUniforms->create() ||
        m_hooks.failMesh) {
        setModelError(QStringLiteral("cannot create the model buffers"));
        return false;
    }

    const int maxSide = m_hooks.maxTextureSide > 0 ? m_hooks.maxTextureSide
                                                   : m_rhi->resourceLimit(QRhi::TextureSizeMax);
    for (const QImage& image : model.textures) {
        if (image.width() > maxSide || image.height() > maxSide) {
            setModelError(
                QStringLiteral("a model texture of %1 x %2 px is over the driver's limit %3")
                    .arg(image.width())
                    .arg(image.height())
                    .arg(maxSide));
            return false;
        }
        std::unique_ptr<QRhiTexture> texture(m_rhi->newTexture(QRhiTexture::RGBA8, image.size()));
        if (!texture->create()) {
            setModelError(QStringLiteral("cannot create a model texture"));
            return false;
        }
        m_textures.push_back(std::move(texture));
    }

    const auto stages =
        QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage;
    auto makeBindings = [&](QRhiTexture* texture) -> bool {
        std::unique_ptr<QRhiShaderResourceBindings> bindings(m_rhi->newShaderResourceBindings());
        bindings->setBindings(
            {QRhiShaderResourceBinding::uniformBuffer(0, stages, m_frameUniforms.get()),
             QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(
                 1, QRhiShaderResourceBinding::FragmentStage, m_rangeUniforms.get(),
                 rangeUniformBytes),
             QRhiShaderResourceBinding::sampledTexture(2, QRhiShaderResourceBinding::FragmentStage,
                                                       texture, m_sampler.get())});
        if (!bindings->create()) {
            return false;
        }
        m_bindings.push_back(std::move(bindings));
        return true;
    };
    if (!makeBindings(m_whiteTexture.get())) {
        setModelError(QStringLiteral("cannot create the shader resource bindings"));
        return false;
    }
    for (const auto& texture : m_textures) {
        if (!makeBindings(texture.get())) {
            setModelError(QStringLiteral("cannot create the shader resource bindings"));
            return false;
        }
    }
    m_rangesDirty = true;
    m_meshUploadPending = true;
    return true;
}

// Uploads the mesh that createMesh() made room for; nothing here can fail.
void ModelRenderer::uploadMesh(QRhiResourceUpdateBatch* updates) {
    if (!m_model || !m_vertices) {
        return;
    }
    updates->uploadStaticBuffer(m_vertices.get(), m_model->vertices.data());
    updates->uploadStaticBuffer(m_indices.get(), m_model->indices.data());
    for (std::size_t i = 0; i < m_textures.size(); ++i) {
        updates->uploadTexture(m_textures[i].get(), m_model->textures.at(i));
    }
    m_meshUploadPending = false;
}

void ModelRenderer::writeRangeUniforms(QRhiResourceUpdateBatch* updates) {
    if (!m_model || !m_rangeUniforms) {
        return;
    }
    const Model& model = *m_model;
    const std::array<float, 4> highlight = rgba(m_state.highlightColor);
    // One block per range, then the highlight frame's (untextured, always highlighted).
    std::vector<float> data(static_cast<std::size_t>(m_rangeStride / sizeof(float)) *
                            (model.ranges.size() + 1));
    for (std::size_t i = 0; i < model.ranges.size(); ++i) {
        const Material& material = model.materials.at(model.ranges[i].material);
        const bool highlighted = i < m_state.rangeHighlighted.size() && m_state.rangeHighlighted[i];
        const std::array<float, rangeUniformFloats> block{material.baseColor[0],
                                                          material.baseColor[1],
                                                          material.baseColor[2],
                                                          material.baseColor[3],
                                                          highlight[0],
                                                          highlight[1],
                                                          highlight[2],
                                                          highlighted ? 1.0F : 0.0F,
                                                          material.texture ? 1.0F : 0.0F,
                                                          0.0F,
                                                          0.0F,
                                                          0.0F};
        std::ranges::copy(
            block, data.begin() + static_cast<std::ptrdiff_t>(i * (m_rangeStride / sizeof(float))));
    }
    const std::array<float, rangeUniformFloats> frameBlock{
        1.0F,         1.0F, 1.0F, 1.0F, highlight[0], highlight[1],
        highlight[2], 1.0F, 0.0F, 0.0F, 0.0F,         0.0F};
    std::ranges::copy(frameBlock,
                      data.begin() + static_cast<std::ptrdiff_t>(model.ranges.size() *
                                                                 (m_rangeStride / sizeof(float))));
    updates->updateDynamicBuffer(m_rangeUniforms.get(), 0,
                                 static_cast<quint32>(data.size() * sizeof(float)), data.data());
    m_rangesDirty = false;
}

void ModelRenderer::writeFrameUniforms(QRhiResourceUpdateBatch* updates) {
    const QSize size = renderTarget()->pixelSize();
    const float aspect = size.height() > 0
                             ? static_cast<float>(size.width()) / static_cast<float>(size.height())
                             : 1.0F;
    const CameraPose& pose = m_state.pose;
    const QMatrix4x4 mvp =
        m_rhi->clipSpaceCorrMatrix() * projectionMatrix(pose, aspect) * viewMatrix(pose);
    const QVector3D eye = eyePosition(pose);
    // The light comes from above the eye, so the side the user looks at is always lit.
    const QVector3D light =
        ((eye - pose.target).normalized() + QVector3D(0.0F, 0.8F, 0.0F)).normalized();
    std::array<float, frameUniformFloats> block{};
    std::memcpy(block.data(), mvp.constData(), 16 * sizeof(float));
    const std::array<float, 12> rest{eye.x(),
                                     eye.y(),
                                     eye.z(),
                                     1.0F,
                                     light.x(),
                                     light.y(),
                                     light.z(),
                                     0.0F,
                                     m_state.dark ? ambientDark : ambientLight,
                                     specularStrength,
                                     shininess,
                                     0.0F};
    std::ranges::copy(rest, std::span(block).subspan(16).begin());
    updates->updateDynamicBuffer(m_frameUniforms.get(), 0, frameUniformBytes, block.data());
}

void ModelRenderer::render(QRhiCommandBuffer* cb) {
    if (m_rhi == nullptr) {
        return; // never initialized
    }
    QRhiResourceUpdateBatch* updates = m_rhi->nextResourceUpdateBatch();
    // An error released the pipeline or the mesh (initialize(), synchronize()).
    const bool ready = m_pipeline != nullptr;
    if (ready && !m_whiteUploaded) {
        QImage white(1, 1, QImage::Format_RGBA8888);
        white.fill(Qt::white);
        updates->uploadTexture(m_whiteTexture.get(), white);
        m_whiteUploaded = true;
    }
    if (ready && m_meshUploadPending) {
        uploadMesh(updates);
    }
    const bool draw = ready && m_vertices != nullptr && m_model;
    if (draw) {
        if (m_rangesDirty) {
            writeRangeUniforms(updates);
        }
        writeFrameUniforms(updates);
        writeHighlightFrame(updates);
    }
    // Transparent: the item behind (Theme.surface) shows through (alphaBlending).
    cb->beginPass(renderTarget(), QColor(0, 0, 0, 0), {1.0F, 0}, updates);
    if (draw && m_model) {
        const QSize size = renderTarget()->pixelSize();
        cb->setGraphicsPipeline(m_pipeline.get());
        cb->setViewport(QRhiViewport(0.0F, 0.0F, static_cast<float>(size.width()),
                                     static_cast<float>(size.height())));
        const QRhiCommandBuffer::VertexInput vertexInput(m_vertices.get(), 0);
        cb->setVertexInput(0, 1, &vertexInput, m_indices.get(), 0, QRhiCommandBuffer::IndexUInt32);
        const Model& model = *m_model;
        for (std::size_t i = 0; i < model.ranges.size(); ++i) {
            if (i < m_state.rangeVisible.size() && !m_state.rangeVisible[i]) {
                continue; // the cable of another header (view_scene.h)
            }
            const DrawRange& range = model.ranges[i];
            const std::optional<std::size_t> texture = model.materials.at(range.material).texture;
            const std::size_t binding =
                texture && *texture + 1 < m_bindings.size() ? *texture + 1 : 0;
            const QRhiCommandBuffer::DynamicOffset offset(1,
                                                          static_cast<quint32>(i) * m_rangeStride);
            cb->setShaderResources(m_bindings.at(binding).get(), 1, &offset);
            cb->drawIndexed(range.indexCount, 1, range.firstIndex);
        }
        drawHighlightFrame(cb);
    }
    cb->endPass();
}

void ModelRenderer::writeHighlightFrame(QRhiResourceUpdateBatch* updates) {
    if (m_frameDirty && m_state.frame.size() == highlightFrameVertices) {
        updates->updateDynamicBuffer(m_frameVertices.get(), 0,
                                     static_cast<quint32>(highlightFrameVertices * sizeof(Vertex)),
                                     m_state.frame.data());
        m_frameDirty = false;
    }
}

void ModelRenderer::drawHighlightFrame(QRhiCommandBuffer* cb) {
    if (!m_model || m_state.frame.size() != highlightFrameVertices || m_frameDirty) {
        return;
    }
    // Untextured (binding 0), the range uniform block after the model's ranges.
    const QRhiCommandBuffer::VertexInput frameInput(m_frameVertices.get(), 0);
    cb->setVertexInput(0, 1, &frameInput);
    const QRhiCommandBuffer::DynamicOffset offset(1, static_cast<quint32>(m_model->ranges.size()) *
                                                         m_rangeStride);
    cb->setShaderResources(m_bindings.at(0).get(), 1, &offset);
    cb->draw(static_cast<quint32>(highlightFrameVertices));
}

} // namespace

void setRenderTestHooks(const RenderTestHooks& hooks) { renderTestHooks() = hooks; }

namespace {

[[nodiscard]] bool usableGraphicsApi(QSGRendererInterface::GraphicsApi api) {
    return hardwareGraphicsApi(api) ||
           (api == QSGRendererInterface::Null && renderTestHooks().acceptNullApi);
}

} // namespace

HWioModelView::HWioModelView(QQuickItem* parent) : QQuickRhiItem(parent) {
    setSampleCount(msaaSamples);
    setAlphaBlending(true);
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptTouchEvents(true);
    setActiveFocusOnTab(true);
    m_animationTimer.setInterval(animationTickMs);
    connect(&m_animationTimer, &QTimer::timeout, this, &HWioModelView::stepAnimation);
}

HWioModelView::~HWioModelView() = default;

QQuickRhiItemRenderer* HWioModelView::createRenderer() {
    // Owned by QQuickRhiItem from here on (deleted on the render thread).
    return std::make_unique<ModelRenderer>(renderTestHooks())
        .release(); // NOLINT(cppcoreguidelines-owning-memory): owned by QQuickRhiItem
}

void HWioModelView::setSlot(const QString& slot) {
    if (slot == m_slot) {
        return;
    }
    m_slot = slot;
    m_failed = false;
    load();
    checkRenderError(); // the renderer reports an error once: it may already be known
    updateDrawable();
    Q_EMIT slotChanged();
}

void HWioModelView::setDark(bool dark) {
    if (dark == m_dark) {
        return;
    }
    m_dark = dark;
    update();
    Q_EMIT darkChanged();
}

void HWioModelView::setHighlightColor(const QColor& color) {
    if (color == m_highlightColor) {
        return;
    }
    m_highlightColor = color;
    update();
    Q_EMIT highlightColorChanged();
}

void HWioModelView::fail(const QString& detail) {
    qCWarning(lcModel3d).noquote() << "3D model of slot" << m_slot << "not shown:" << detail;
    if (m_failed) {
        return;
    }
    m_failed = true;
    updateDrawable();
    // Queued: a handler connected right after the item is created still receives it.
    QMetaObject::invokeMethod(this, &HWioModelView::failed, Qt::QueuedConnection);
}

void HWioModelView::reportRenderError(const RenderError& error) {
    // Called in synchronize() (render thread, GUI thread blocked): only queued work here. The call
    // is dropped when the item is destroyed first (it is the context object).
    QMetaObject::invokeMethod(
        this,
        [this, error] {
            m_renderError = error;
            checkRenderError();
        },
        Qt::QueuedConnection);
}

void HWioModelView::checkRenderError() {
    // The slot may have changed since the renderer reported the error: a permanent error concerns
    // every slot, a model error only the slots of that model.
    if (!m_renderError || m_failed || m_slot.isEmpty()) {
        return;
    }
    if (m_renderError->permanent || m_renderError->modelGeneration == m_modelGeneration) {
        fail(m_renderError->detail);
    }
}

void HWioModelView::checkGraphicsApi() {
    const QQuickWindow* quickWindow = window();
    // Without a slot there is nothing to fall back from; setSlot() checks again.
    if (m_slot.isEmpty() || quickWindow == nullptr || quickWindow->rendererInterface() == nullptr) {
        return;
    }
    const QSGRendererInterface::GraphicsApi api = quickWindow->rendererInterface()->graphicsApi();
    if (!usableGraphicsApi(api)) {
        fail(QStringLiteral(
                 "Qt Quick has no hardware graphics API (QSGRendererInterface::GraphicsApi %1)")
                 .arg(static_cast<int>(api)));
    }
}

void HWioModelView::updateDrawable() {
    const QQuickWindow* quickWindow = window();
    const bool drawable = !m_failed && m_view.has_value() && m_model.has_value() &&
                          quickWindow != nullptr && quickWindow->rendererInterface() != nullptr &&
                          usableGraphicsApi(quickWindow->rendererInterface()->graphicsApi());
    if (drawable != m_drawable) {
        m_drawable = drawable;
        Q_EMIT drawableChanged();
    }
}

void HWioModelView::load() {
    m_view.reset();
    m_rangeHighlighted.clear();
    m_rangeVisible.clear();
    m_frame.clear();
    if (m_slot.isEmpty()) {
        cameraChanged();
        return;
    }
    checkGraphicsApi();
    if (!validSlot(m_slot)) {
        fail(QStringLiteral("invalid slot name"));
        cameraChanged();
        return;
    }
    const std::optional<QByteArray> viewFile = readResource(
        assetPrefix + QStringLiteral("wizard/%1.view.json").arg(m_slot), maxViewFileBytes);
    if (!viewFile) {
        fail(QStringLiteral("no view file"));
        cameraChanged();
        return;
    }
    std::expected<ViewSpec, hwio::Error> view = parseViewSpec(bytesOf(*viewFile));
    if (!view) {
        fail(QStringLiteral("invalid view file: ") + errorText(view.error()));
        cameraChanged();
        return;
    }
    const bool sameDevice = m_model && m_device == view->device;
    if (!sameDevice) {
        m_model.reset();
        m_device.clear();
        ++m_modelGeneration;
        const QString device = QString::fromStdString(view->device);
        const std::optional<QByteArray> modelFile =
            readResource(assetPrefix + QStringLiteral("models/%1.glb").arg(device), maxFileBytes);
        if (!modelFile) {
            fail(QStringLiteral("no model file for device ") + device);
            cameraChanged();
            return;
        }
        std::expected<Model, hwio::Error> model = loadGltfModel(bytesOf(*modelFile));
        if (!model) {
            fail(QStringLiteral("invalid model file: ") + errorText(model.error()));
            cameraChanged();
            return;
        }
        m_model = std::move(*model);
        m_device = view->device;
        ++m_modelGeneration;
    }

    // Highlight, the highlight frame and the hidden cables: the rules of the pictures.
    ViewScene scene = viewScene(*m_model, view->highlight);
    for (const std::string& name : scene.unknownHighlights) {
        qCDebug(lcModel3d) << "slot" << m_slot << "highlights the unknown node"
                           << QString::fromStdString(name);
    }
    m_rangeHighlighted = std::move(scene.highlighted);
    m_rangeVisible = std::move(scene.visible);
    m_frame = std::move(scene.frame);

    const bool animate = sameDevice && isVisible() && !reducedMotionRequested();
    if (animate) {
        m_camera.animateTo(view->camera, stepAnimationMs);
        m_animationClock.start();
        m_animationTimer.start();
    } else {
        m_camera.setPose(view->camera);
    }
    m_view = std::move(*view);
    cameraChanged();
}

void HWioModelView::resetView() {
    if (m_view) {
        m_camera.setPose(m_view->camera);
        cameraChanged();
    }
}

void HWioModelView::stepAnimation() {
    const auto elapsed = static_cast<int>(m_animationClock.restart());
    static_cast<void>(m_camera.advance(elapsed));
    cameraChanged();
}

void HWioModelView::cameraChanged() {
    if (!m_camera.animating()) {
        m_animationTimer.stop();
    }
    updateLabelPositions();
    update();
}

void HWioModelView::updateLabelPositions() {
    QVariantList positions;
    if (m_view) {
        const QSizeF viewport = size();
        positions.reserve(static_cast<qsizetype>(m_view->labels.size()));
        for (const LabelAnchor& label : m_view->labels) {
            const AnchorProjection projection =
                viewport.isEmpty()
                    ? AnchorProjection{}
                    : projectAnchor(m_camera.pose(), viewport, label.point, label.normal);
            positions.append(QVariantMap{{QStringLiteral("id"), QString::fromStdString(label.id)},
                                         {QStringLiteral("x"), projection.position.x()},
                                         {QStringLiteral("y"), projection.position.y()},
                                         {QStringLiteral("visible"), projection.visible()}});
        }
    }
    if (positions != m_labelPositions) {
        m_labelPositions = std::move(positions);
        Q_EMIT labelPositionsChanged();
    }
}

RenderState HWioModelView::renderState() const {
    return RenderState{.pose = m_camera.pose(),
                       .highlightColor = m_highlightColor,
                       .dark = m_dark,
                       .modelGeneration = m_modelGeneration,
                       .rangeHighlighted = m_rangeHighlighted,
                       .rangeVisible = m_rangeVisible,
                       .frame = m_frame,
                       .testHooks = renderTestHooks()};
}

void HWioModelView::itemChange(ItemChange change, const ItemChangeData& value) {
    QQuickRhiItem::itemChange(change, value);
    if (change == ItemSceneChange) {
        m_renderError.reset(); // another window: another renderer
    }
    if (change == ItemSceneChange && window() != nullptr) {
        // Plan 0074 "Backend check": only the hardware graphics APIs draw the model.
        checkGraphicsApi();
        updateDrawable();
    }
}

void HWioModelView::geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) {
    QQuickRhiItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size()) {
        updateLabelPositions();
    }
}

void HWioModelView::dragBy(const QPointF& delta) {
    // Dragging right turns the model to the right (the camera to the left), down tilts its top
    // towards the user.
    m_camera.rotate(static_cast<float>(-delta.x()) * dragDegreesPerPx,
                    static_cast<float>(delta.y()) * dragDegreesPerPx);
    cameraChanged();
}

void HWioModelView::pressed() {
    forceActiveFocus(Qt::MouseFocusReason);
    m_userFocus = true;
}

void HWioModelView::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !m_view) {
        event->ignore();
        return;
    }
    m_dragging = true;
    m_dragLast = event->position();
    setKeepMouseGrab(true); // a Flickable around the item must not take the drag over
    pressed();
    event->accept();
}

void HWioModelView::mouseMoveEvent(QMouseEvent* event) {
    if (!m_dragging) {
        event->ignore();
        return;
    }
    const QPointF delta = event->position() - m_dragLast;
    m_dragLast = event->position();
    dragBy(delta);
    event->accept();
}

void HWioModelView::mouseReleaseEvent(QMouseEvent* event) {
    endMouseDrag();
    event->accept();
}

void HWioModelView::mouseUngrabEvent() { endMouseDrag(); }

void HWioModelView::endMouseDrag() {
    m_dragging = false;
    setKeepMouseGrab(false);
}

void HWioModelView::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        event->ignore();
        return;
    }
    resetView();
    event->accept();
}

void HWioModelView::touchEvent(QTouchEvent* event) {
    if (event->type() == QEvent::TouchCancel) {
        endTouch();
        event->accept();
        return;
    }
    if (!m_view) {
        event->ignore();
        return;
    }
    // The first two points still down.
    std::array<TouchPoint, 2> now;
    std::size_t count = 0;
    for (const QEventPoint& point : event->points()) {
        if (point.state() != QEventPoint::State::Released && count < now.size()) {
            now.at(count++) = TouchPoint{.id = point.id(), .position = point.position()};
        }
    }
    if (m_touchCount == 0 && count > 0) {
        m_touchStart = now[0].position;
        m_touchTap = true;
        m_touchPinched = false;
        setKeepTouchGrab(true); // a Flickable around the item must not take the drag over
        pressed();
    }
    // Movement counts only between two events with the same fingers: one that comes or goes must
    // not make the model jump.
    const bool sameFingers = count == m_touchCount && now[0].id == m_touch[0].id &&
                             (count < 2 || now[1].id == m_touch[1].id);
    if (count == 2) {
        m_touchTap = false;
        m_touchPinched = true;
        if (sameFingers) {
            pinchBy(QLineF(m_touch[0].position, m_touch[1].position).length(),
                    QLineF(now[0].position, now[1].position).length());
        }
    } else if (count == 1 && sameFingers && !m_touchPinched) {
        // After a pinch the finger that is lifted last does not turn the model.
        dragBy(now[0].position - m_touch[0].position);
        if (QLineF(m_touchStart, now[0].position).length() >=
            QGuiApplication::styleHints()->startDragDistance()) {
            m_touchTap = false;
        }
    }
    if (count == 0) {
        const bool tap = m_touchTap && m_touchCount > 0;
        endTouch();
        if (tap) {
            tapped();
        }
    } else {
        m_touch = now;
        m_touchCount = count;
    }
    event->accept();
}

void HWioModelView::pinchBy(double spacingBefore, double spacingAfter) {
    if (spacingBefore >= minPinchSpacingPx && spacingAfter >= minPinchSpacingPx) {
        m_camera.zoom(static_cast<float>(spacingBefore / spacingAfter));
        cameraChanged();
    }
}

void HWioModelView::touchUngrabEvent() { endTouch(); }

void HWioModelView::endTouch() {
    m_touchCount = 0;
    m_touchTap = false;
    setKeepTouchGrab(false);
}

// A double tap is a double click: Qt Quick synthesizes no mouse events for an item that takes
// touch.
void HWioModelView::tapped() {
    const QStyleHints* hints = QGuiApplication::styleHints();
    const bool second =
        m_lastTap.isValid() && m_lastTap.elapsed() <= hints->mouseDoubleClickInterval() &&
        QLineF(m_lastTapPosition, m_touchStart).length() <= hints->touchDoubleTapDistance();
    if (second) {
        m_lastTap.invalidate();
        resetView();
        return;
    }
    m_lastTap.start();
    m_lastTapPosition = m_touchStart;
}

bool HWioModelView::event(QEvent* event) {
    const auto* gesture = event->type() == QEvent::NativeGesture
                              ? dynamic_cast<QNativeGestureEvent*>(event)
                              : nullptr;
    if (gesture != nullptr && m_view) {
        switch (gesture->gestureType()) {
        case Qt::ZoomNativeGesture:
            // value(): the change of the scale since the previous event.
            m_camera.zoom(1.0F /
                          std::max(minGestureFactor, 1.0F + static_cast<float>(gesture->value())));
            cameraChanged();
            event->accept();
            return true;
        case Qt::BeginNativeGesture:
        case Qt::EndNativeGesture:
            event->accept();
            return true;
        default:
            break;
        }
    }
    return QQuickRhiItem::event(event);
}

void HWioModelView::focusInEvent(QFocusEvent* event) {
    QQuickRhiItem::focusInEvent(event);
    switch (event->reason()) {
    case Qt::MouseFocusReason:
    case Qt::TabFocusReason:
    case Qt::BacktabFocusReason:
        m_userFocus = true;
        break;
    case Qt::ActiveWindowFocusReason:
    case Qt::PopupFocusReason:
        break; // the focus comes back: as it was before
    default:
        m_userFocus = false; // moved here by the program
        break;
    }
}

void HWioModelView::focusOutEvent(QFocusEvent* event) {
    QQuickRhiItem::focusOutEvent(event);
    if (event->reason() != Qt::ActiveWindowFocusReason && event->reason() != Qt::PopupFocusReason) {
        m_userFocus = false;
    }
}

void HWioModelView::wheelEvent(QWheelEvent* event) {
    const int delta = event->angleDelta().y();
    const bool ctrl = event->modifiers().testFlag(Qt::ControlModifier);
    const float distance = m_camera.pose().distance;
    const bool atLimit = delta > 0 ? distance <= minDistance : distance >= maxDistance;
    // ADR-0504: otherwise the page around the model scrolls.
    const bool zooms = ctrl || (hasActiveFocus() && m_userFocus && !atLimit);
    if (delta == 0 || !m_view || !zooms) {
        event->ignore();
        return;
    }
    m_camera.zoom(std::pow(zoomStep, static_cast<float>(delta) / 120.0F));
    cameraChanged();
    event->accept();
}

void HWioModelView::keyPressEvent(QKeyEvent* event) {
    if (!m_view) {
        event->ignore();
        return;
    }
    switch (event->key()) {
    case Qt::Key_Left:
        m_camera.rotate(keyRotateDegrees, 0.0F);
        break;
    case Qt::Key_Right:
        m_camera.rotate(-keyRotateDegrees, 0.0F);
        break;
    case Qt::Key_Up:
        m_camera.rotate(0.0F, keyRotateDegrees);
        break;
    case Qt::Key_Down:
        m_camera.rotate(0.0F, -keyRotateDegrees);
        break;
    case Qt::Key_Plus:
    case Qt::Key_Equal:
        m_camera.zoom(zoomStep);
        break;
    case Qt::Key_Minus:
        m_camera.zoom(1.0F / zoomStep);
        break;
    default:
        event->ignore();
        return;
    }
    m_userFocus = true;
    cameraChanged();
    event->accept();
}

} // namespace hwio::gui::model3d
