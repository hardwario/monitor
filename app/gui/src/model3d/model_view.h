#pragma once

// ModelView - the wizard 3D model of an illustration slot (plan/features/0074 phase 2, S3;
// ADR-0496, ADR-0497, ADR-0498, ADR-0502). A QQuickRhiItem that draws the slot's device model
// (glTF, gltf_model.h) with the graphics API Qt Quick already uses (Vulkan, Metal, Direct3D 11/12,
// OpenGL), lit with one Blinn-Phong light plus ambient, MSAA 4x, the view file's nodes and a frame
// on the board around them in `highlightColor`, the cables of other headers hidden (view_scene.h:
// the rules of the fallback pictures).
//
// QML API (element ModelView):
//   slot            illustration slot; loads
//   :/qt/qml/HardwarioMonitor/assets/wizard/<slot>.view.json
//                   and the model it names, :/qt/qml/HardwarioMonitor/assets/models/<device>.glb.
//                   A new slot of the same device keeps the model and animates the camera to the
//                   slot's pose (250 ms; none with reduced motion, system_preferences.h).
//   dark            dark theme (the light set-up; the background is transparent: the item behind
//                   shows through)
//   highlightColor  colour of the highlighted nodes (Theme.accent)
//   labelPositions  [{id, x, y, visible}] - the view file's label anchors projected into the item
//                   (pixels, origin top left), visible when in front, facing the camera and inside
//   drawable        true while the slot's model is loaded, the window's graphics API is a hardware
//   one
//                   and nothing failed; known synchronously (failed() comes queued), so a caller
//                   can keep showing the slot's picture until it is true without a blank frame (S4)
//   failed()        the model cannot be shown here: Qt Quick has no hardware graphics API
//                   (software, OpenVG, null backend), the view or model file is missing or invalid,
//                   or a shader or pipeline could not be created. Emitted queued, at most once per
//                   slot; the caller shows the slot's picture instead (plan 0074 "Fallback").
//   resetView()     back to the slot's camera pose (double-click does the same)
// Input: drag rotates (pitch limited), the wheel zooms, arrow keys rotate and + / - zoom when the
// item has focus (orbit_camera.h limits).
//
// Threads (plan 0074 "Threads"): the view and model files are parsed on the GUI thread when `slot`
// changes (<= 3 MiB, a few ms); the camera and the label positions are computed on the GUI thread
// (orbit_camera.h), so the renderer writes nothing back except an error flag. The renderer
// (QQuickRhiItemRenderer, render thread) owns every QRhi resource and copies the mesh (only when
// it changed), the camera and the colours by value in synchronize(), while Qt Quick blocks the
// GUI thread. A render-thread error is recorded by the renderer and handed over in the next
// synchronize(), which queues failed() to the GUI thread.
//
// Limits: one model per item (the models' own limits are in gltf_model.h and view_spec.h); the
// view file is read up to maxViewFileBytes + 1 and the model up to maxFileBytes + 1 bytes.

#include "model3d/gltf_model.h"
#include "model3d/orbit_camera.h"
#include "model3d/view_spec.h"

#include <QColor>
#include <QElapsedTimer>
#include <QObject>
#include <QQuickItem>
#include <QQuickRhiItem>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QtQmlIntegration>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

class QKeyEvent;
class QMouseEvent;
class QQuickRhiItemRenderer;
class QWheelEvent;

namespace hwio::gui::model3d {

// What the renderer copies in synchronize() (GUI thread blocked).
struct RenderState {
    CameraPose pose;
    QColor highlightColor;
    bool dark = false;
    std::uint64_t modelGeneration = 0;  // changes with every newly loaded model
    std::vector<bool> rangeHighlighted; // per Model::ranges entry
    std::vector<bool> rangeVisible;     // per Model::ranges entry (view_scene.h)
    std::vector<Vertex> frame;          // the highlight frame, a triangle list (view_scene.h)
};

class HWioModelView : public QQuickRhiItem {
    Q_OBJECT
    QML_NAMED_ELEMENT(ModelView)
    Q_PROPERTY(QString slot READ slot WRITE setSlot NOTIFY slotChanged FINAL)
    Q_PROPERTY(bool dark READ dark WRITE setDark NOTIFY darkChanged FINAL)
    Q_PROPERTY(QColor highlightColor READ highlightColor WRITE setHighlightColor NOTIFY
                   highlightColorChanged FINAL)
    Q_PROPERTY(QVariantList labelPositions READ labelPositions NOTIFY labelPositionsChanged FINAL)
    Q_PROPERTY(bool drawable READ drawable NOTIFY drawableChanged FINAL)

public:
    explicit HWioModelView(QQuickItem* parent = nullptr);
    ~HWioModelView() override;
    HWioModelView(const HWioModelView&) = delete;
    HWioModelView& operator=(const HWioModelView&) = delete;
    HWioModelView(HWioModelView&&) = delete;
    HWioModelView& operator=(HWioModelView&&) = delete;

    [[nodiscard]] QString slot() const { return m_slot; }
    void setSlot(const QString& slot);
    [[nodiscard]] bool dark() const { return m_dark; }
    void setDark(bool dark);
    [[nodiscard]] QColor highlightColor() const { return m_highlightColor; }
    void setHighlightColor(const QColor& color);
    [[nodiscard]] QVariantList labelPositions() const { return m_labelPositions; }
    [[nodiscard]] bool drawable() const { return m_drawable; }

    Q_INVOKABLE void resetView();

    // Renderer side (render thread, GUI thread blocked in synchronize()).
    [[nodiscard]] RenderState renderState() const;
    // The loaded model; nullopt before a slot is loaded or after a load error.
    [[nodiscard]] const std::optional<Model>& model() const { return m_model; }
    // A render-thread error (shader, pipeline, resources): logged and failed() queued.
    void reportRenderError(const QString& detail);

Q_SIGNALS:
    void slotChanged();
    void darkChanged();
    void highlightColorChanged();
    void labelPositionsChanged();
    void drawableChanged();
    void failed();

protected:
    QQuickRhiItemRenderer* createRenderer() override;
    void itemChange(ItemChange change, const ItemChangeData& value) override;
    void geometryChange(const QRectF& newGeometry, const QRectF& oldGeometry) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    void load();
    void fail(const QString& detail);
    void checkGraphicsApi();
    void updateDrawable();
    void cameraChanged();
    void updateLabelPositions();
    void stepAnimation();

    QString m_slot;
    bool m_dark = false;
    QColor m_highlightColor{0x00, 0x7a, 0xcc};
    QVariantList m_labelPositions;

    std::optional<Model> m_model;
    std::string m_device; // device of m_model ("chester-m")
    std::uint64_t m_modelGeneration = 0;
    std::optional<ViewSpec> m_view;
    std::vector<bool> m_rangeHighlighted;
    std::vector<bool> m_rangeVisible;
    std::vector<Vertex> m_frame;
    OrbitCamera m_camera;
    bool m_failed = false; // failed() queued for the current slot
    bool m_drawable = false;

    QPointF m_dragLast;
    bool m_dragging = false;
    QTimer m_animationTimer; // a member (not parent-owned); ticks only while the camera animates
    QElapsedTimer m_animationClock;
};

} // namespace hwio::gui::model3d
