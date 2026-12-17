
#include "waveform/widgets/allshader/waveformwidget.h"

#include <QApplication>
#include <QOpenGLWindow>
#include <QWheelEvent>
#include <QMutex>
#include <QThreadPool>
#include <QRunnable>
#include <chrono>

#include "control/controlobject.h"
#include "rendergraph/geometrynode.h"
#include "rendergraph/material/rgbmaterial.h"
#include "rendergraph/vertexupdaters/rgbvertexupdater.h"
#include "track/track.h"
#include "track/beats.h"

#include "rendergraph/engine.h"
#include "rendergraph/opacitynode.h"
#include "waveform/renderers/allshader/waveformrenderbackground.h"
#include "waveform/renderers/allshader/waveformrenderbeat.h"
#include "waveform/renderers/allshader/waveformrendererendoftrack.h"
#include "waveform/renderers/allshader/waveformrendererfiltered.h"
#include "waveform/renderers/allshader/waveformrendererhsv.h"
#include "waveform/renderers/allshader/waveformrendererpreroll.h"
#include "waveform/renderers/allshader/waveformrendererrgb.h"
#include "waveform/renderers/allshader/waveformrenderersimple.h"
#include "waveform/renderers/allshader/waveformrendererslipmode.h"
#include "waveform/renderers/allshader/waveformrendererstem.h"
#include "waveform/renderers/allshader/waveformrenderertextured.h"
#include "waveform/renderers/allshader/waveformrendermark.h"
#include "waveform/renderers/allshader/waveformrendermarkrange.h"
#include "waveform/rawwaveformdecode.h"
#include "waveform/rawwaveformpixel.h"
#include "waveform/waveformwidgetfactory.h"
#include "waveform/widgets/allshader/moc_waveformwidget.cpp"


namespace {
using mixxx::RawWaveformData;
struct RawWaveformState {
    QMutex mutex;
    std::shared_ptr<const RawWaveformData> ready;
    std::shared_ptr<const RawWaveformData> previous;
    bool loading{false};
    std::chrono::steady_clock::time_point retryAfter{};
};

class RawWaveformNode final : public rendergraph::GeometryNode {
  public:
    RawWaveformNode(WaveformWidgetRenderer* renderer, rendergraph::OpacityNode* normal)
            : m_renderer(renderer), m_normal(normal), m_state(std::make_shared<RawWaveformState>()) {
        initForRectangles<rendergraph::RGBMaterial>(0);
        setUsePreprocess(true);
    }

    void preprocess() override {
        const auto track = m_renderer->getTrackInfo();
        const int width = m_renderer->getLength();
        if (!m_renderer->isDetailedBeatView() || !track || width <= 0 ||
                !track->getSampleRate().isValid()) {
            clear();
            return;
        }
        const auto beats = track->getBeats();
        if (!beats || !beats->firstBeat().isValid()) {
            clear();
            return;
        }
        const auto start = static_cast<SINT>(std::floor(
                m_renderer->getFirstDisplayedPosition() * m_renderer->getTrackSamples() / 2.0));
        const auto end = static_cast<SINT>(std::ceil(
                m_renderer->getLastDisplayedPosition() * m_renderer->getTrackSamples() / 2.0));
        const int rate = track->getSampleRate().value();
        if (end <= start || end - start > rate * 10) {
            clear();
            return;
        }
        std::shared_ptr<const RawWaveformData> data;
        bool schedule = false;
        SINT requestedStart = start;
        {
            QMutexLocker lock(&m_state->mutex);
            const auto covers = [&](const std::shared_ptr<const RawWaveformData>& candidate) {
                return candidate && candidate->track == track &&
                        mixxx::rawWaveformWindowCovered(candidate->start,
                                static_cast<SINT>(candidate->samples.size() / 2),
                                candidate->sourceEnd, start, end);
            };
            if (covers(m_state->ready)) {
                data = m_state->ready;
            } else if (covers(m_state->previous)) {
                data = m_state->previous;
            }
            const bool nearEnd = data && data == m_state->ready &&
                    mixxx::rawWaveformNeedsPrefetch(data->start,
                            static_cast<SINT>(data->samples.size() / 2),
                            data->sourceEnd, end, rate);
            if ((!data || nearEnd) && !m_state->loading &&
                    std::chrono::steady_clock::now() >= m_state->retryAfter) {
                m_state->loading = true;
                schedule = true;
                if (nearEnd) {
                    requestedStart = end;
                }
            }
        }
        if (schedule) {
            auto state = m_state;
            const SINT chunkStart = std::max<SINT>(0, requestedStart - rate);
            const SINT chunkLength = std::max<SINT>(rate * 12, end - chunkStart + rate);
            QThreadPool::globalInstance()->start(QRunnable::create([state, track, chunkStart, chunkLength]() {
                auto result = std::make_shared<RawWaveformData>(
                        mixxx::decodeRawWaveform(track, chunkStart, chunkLength));
                QMutexLocker lock(&state->mutex);
                if (qEnvironmentVariableIsSet("MIXXX_RAW_WAVEFORM_DEBUG")) {
                    qInfo() << "Raw waveform decoded frames:" << result->samples.size() / 2;
                }
                if (result->samples.empty()) {
                    state->retryAfter = std::chrono::steady_clock::now() + std::chrono::seconds(2);
                } else {
                    state->retryAfter = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
                }
                if (!result->samples.empty()) {
                    state->previous = std::move(state->ready);
                    state->ready = std::move(result);
                }
                state->loading = false;
            }), -1);
        }
        if (!data) {
            clear();
            return;
        }
        m_normal->setOpacity(0.f);
        const int pixels = std::max(1, static_cast<int>(width * m_renderer->getDevicePixelRatio()));
        const float breadth = static_cast<float>(m_renderer->getBreadth());
        const float center = breadth * 0.5f;
        const float pixelWidth = static_cast<float>(width) / pixels;
        const float gain = static_cast<float>(m_renderer->getGain());
        const auto waveform = track->getWaveform();
        const int waveformCompletion = waveform ? waveform->getCompletion() : 0;
        if (m_lastData == data && m_lastStart == start && m_lastEnd == end &&
                m_lastPixels == pixels && m_lastBreadth == breadth && m_lastGain == gain &&
                m_lastOrientation == m_renderer->getOrientation() &&
                m_lastWaveform == waveform && m_lastWaveformCompletion == waveformCompletion) {
            return;
        }
        m_lastData = data;
        m_lastStart = start;
        m_lastEnd = end;
        m_lastPixels = pixels;
        m_lastBreadth = breadth;
        m_lastGain = gain;
        m_lastOrientation = m_renderer->getOrientation();
        m_lastWaveform = waveform;
        m_lastWaveformCompletion = waveformCompletion;
        if (qEnvironmentVariableIsSet("MIXXX_RAW_WAVEFORM_DEBUG")) {
            qInfo() << "Raw waveform rendered frames:" << start << end << "pixels:" << pixels;
        }
        geometry().allocate(pixels * 6);
        geometry().setDrawingMode(rendergraph::Geometry::DrawingMode::Triangles);
        rendergraph::RGBVertexUpdater vertices{
                geometry().vertexDataAs<rendergraph::Geometry::RGBColoredPoint2D>()};
        const bool horizontal = m_renderer->getOrientation() == Qt::Horizontal;
        const auto* colors = m_renderer->getWaveformSignalColors();
        const QColor lowColor = colors->getRgbLowColor();
        const QColor midColor = colors->getRgbMidColor();
        const QColor highColor = colors->getRgbHighColor();
        const double ratio = waveform ? waveform->getAudioVisualRatio() : 0.0;
        for (int x = 0; x < pixels; ++x) {
            const auto range = mixxx::rawWaveformPixel(
                    data->samples, data->start, start, end, x, pixels);
            QVector3D color{0.7f, 0.85f, 1.f};
            if (waveform && ratio > 0.0) {
                const double frame = start + (static_cast<double>(x) + 0.5) *
                        (end - start) / pixels;
                const auto visualIndex = static_cast<SINT>(std::floor(frame / ratio)) * 2;
                const int available = std::min(waveform->getDataSize(), waveformCompletion);
                if (visualIndex >= 0 && visualIndex + 1 < available) {
                    const auto& left = waveform->get(static_cast<int>(visualIndex)).filtered;
                    const auto& right = waveform->get(static_cast<int>(visualIndex + 1)).filtered;
                    const float low = std::max(left.low, right.low);
                    const float mid = std::max(left.mid, right.mid);
                    const float high = std::max(left.high, right.high);
                    QVector3D mixed{
                            static_cast<float>(low * lowColor.redF() + mid * midColor.redF() + high * highColor.redF()),
                            static_cast<float>(low * lowColor.greenF() + mid * midColor.greenF() + high * highColor.greenF()),
                            static_cast<float>(low * lowColor.blueF() + mid * midColor.blueF() + high * highColor.blueF())};
                    const float maximum = std::max({mixed.x(), mixed.y(), mixed.z()});
                    if (maximum > 0.f) {
                        color = mixed / maximum;
                    }
                }
            }
            const float x0 = x * pixelWidth;
            const float y0 = range
                    ? center - std::clamp((*range)[1] * gain, -1.f, 1.f) * center
                    : center;
            const float y1 = range
                    ? center - std::clamp((*range)[0] * gain, -1.f, 1.f) * center
                    : center;
            const float bottom = range ? std::max(y0 + 0.5f, y1) : y0;
            if (horizontal) {
                vertices.addRectangle({x0, y0}, {x0 + pixelWidth, bottom}, color);
            } else {
                vertices.addRectangle({y0, x0}, {bottom, x0 + pixelWidth}, color);
            }
        }
        markDirtyGeometry();
        markDirtyMaterial();
    }
  private:
    void clear() {
        m_normal->setOpacity(1.f);
        m_lastData.reset();
        m_lastWaveform.reset();
        if (geometry().vertexCount()) {
            geometry().allocate(0);
            markDirtyGeometry();
        }
    }
    WaveformWidgetRenderer* m_renderer;
    rendergraph::OpacityNode* m_normal;
    std::shared_ptr<RawWaveformState> m_state;
    std::shared_ptr<const RawWaveformData> m_lastData;
    ConstWaveformPointer m_lastWaveform;
    int m_lastWaveformCompletion{};
    SINT m_lastStart{};
    SINT m_lastEnd{};
    int m_lastPixels{};
    float m_lastBreadth{};
    float m_lastGain{};
    Qt::Orientation m_lastOrientation{Qt::Horizontal};
};
} // namespace

namespace allshader {

WaveformWidget::WaveformWidget(QWidget* parent,
        WaveformWidgetType::Type type,
        const QString& group,
        ::WaveformRendererSignalBase::Options options)
        : WGLWidget(parent),
          WaveformWidgetAbstract(group),
          m_type(type),
          m_pWaveformRenderMarkSlip(nullptr),
          m_pWaveformRendererSignal(nullptr) {
    auto pTopNode = std::make_unique<rendergraph::Node>();
    auto pOpacityNode = std::make_unique<rendergraph::OpacityNode>();

    pTopNode->appendChildNode(addRendererNode<WaveformRenderBackground>());
    auto pEndOfTrackRenderer = addRendererNode<WaveformRendererEndOfTrack>();
    pEndOfTrackRenderer->setEndOfTrackWarningTime(
            WaveformWidgetFactory::instance()->getEndOfTrackWarningTime());
    pOpacityNode->appendChildNode(std::move(pEndOfTrackRenderer));
    pOpacityNode->appendChildNode(addRendererNode<WaveformRendererPreroll>());
    m_pWaveformRenderMarkRange = pOpacityNode->appendChildNode(
            addRendererNode<WaveformRenderMarkRange>());

#ifdef __STEM__
    // The following two renderers work in tandem: if the rendered waveform is
    // for a stem track, WaveformRendererSignalBase will skip rendering and let
    // WaveformRendererStem do the rendering, and vice-versa.
    pOpacityNode->appendChildNode(addRendererNode<WaveformRendererStem>());
#endif
    std::unique_ptr<WaveformRendererSignalBase> pWaveformRendererSignal = addWaveformSignalRenderer(
            type, options, ::WaveformRendererAbstract::Play);
    m_pWaveformRendererSignal = pWaveformRendererSignal.get();
    if (pWaveformRendererSignal) {
        auto* pNode = dynamic_cast<rendergraph::BaseNode*>(pWaveformRendererSignal.release());
        DEBUG_ASSERT(pNode);
        auto normalSignal = std::make_unique<rendergraph::OpacityNode>();
        normalSignal->appendChildNode(std::unique_ptr<rendergraph::BaseNode>(pNode));
        auto* normalSignalPtr = pOpacityNode->appendChildNode(std::move(normalSignal));
        pOpacityNode->appendChildNode(std::make_unique<RawWaveformNode>(this, normalSignalPtr));
    }
    pOpacityNode->appendChildNode(addRendererNode<WaveformRenderBeat>());
    m_pWaveformRenderMark = pOpacityNode->appendChildNode(addRendererNode<WaveformRenderMark>());

    // if the added signal renderer supports slip, we add it again, now for
    // slip, together with the other slip renderers
    if (m_pWaveformRendererSignal && m_pWaveformRendererSignal->supportsSlip()) {
        // The following renderer will add an overlay waveform if a slip is in progress
        pOpacityNode->appendChildNode(addRendererNode<WaveformRendererSlipMode>());
        pOpacityNode->appendChildNode(
                addRendererNode<WaveformRendererPreroll>(
                        ::WaveformRendererAbstract::Slip));
#ifdef __STEM__
        pOpacityNode->appendChildNode(
                addRendererNode<WaveformRendererStem>(
                        ::WaveformRendererAbstract::Slip));
#endif
        std::unique_ptr<WaveformRendererSignalBase> pSlipNode = addWaveformSignalRenderer(
                type, options, ::WaveformRendererAbstract::Slip);
        auto* pNode = dynamic_cast<rendergraph::BaseNode*>(pSlipNode.release());
        DEBUG_ASSERT(pNode);
        pOpacityNode->appendChildNode(std::unique_ptr<rendergraph::BaseNode>(pNode));
        pOpacityNode->appendChildNode(
                addRendererNode<WaveformRenderBeat>(
                        ::WaveformRendererAbstract::Slip));
        m_pWaveformRenderMarkSlip = pOpacityNode->appendChildNode(
                addRendererNode<WaveformRenderMark>(
                        ::WaveformRendererAbstract::Slip));
    }

    m_initSuccess = init();

    m_pOpacityNode = pTopNode->appendChildNode(std::move(pOpacityNode));

    m_pEngine = std::make_unique<rendergraph::Engine>(std::move(pTopNode));
}

WaveformWidget::~WaveformWidget() {
    makeCurrentIfNeeded();
    m_rendererStack.clear();
    // destruction of nodes needs to happen within the opengl context
    m_pEngine.reset();
    doneCurrent();
}

std::unique_ptr<WaveformRendererSignalBase>
WaveformWidget::addWaveformSignalRenderer(WaveformWidgetType::Type type,
        ::WaveformRendererSignalBase::Options options,
        ::WaveformRendererAbstract::PositionSource positionSource) {
#ifndef QT_OPENGL_ES_2
    if (options & ::WaveformRendererSignalBase::Option::HighDetail) {
        switch (type) {
        case ::WaveformWidgetType::RGB:
        case ::WaveformWidgetType::Filtered:
        case ::WaveformWidgetType::Stacked:
            return addWaveformSignalRenderer<WaveformRendererTextured>(
                    type, positionSource, options);
        default:
            break;
        }
    }
#endif

    switch (type) {
    case ::WaveformWidgetType::Simple:
        return addWaveformSignalRenderer<WaveformRendererSimple>(options);
    case ::WaveformWidgetType::RGB:
        return addWaveformSignalRenderer<WaveformRendererRGB>(positionSource, options);
    case ::WaveformWidgetType::HSV:
        return addWaveformSignalRenderer<WaveformRendererHSV>(options);
    case ::WaveformWidgetType::Filtered:
        return addWaveformSignalRenderer<WaveformRendererFiltered>(false, options);
    case ::WaveformWidgetType::Stacked:
        return addWaveformSignalRenderer<WaveformRendererFiltered>(
                true, options); // true for RGB Stacked
    default:
        break;
    }
    return nullptr;
}

mixxx::Duration WaveformWidget::render() {
    makeCurrentIfNeeded();
    paintGL();
    doneCurrent();
    // In the legacy widgets, this is used to "return timer for painter setup"
    // which is not relevant here. Also note that the return value is not used
    // at all, so it might be better to remove it everywhere. In the meantime.
    // we need to return something for API compatibility.
    return mixxx::Duration();
}

void WaveformWidget::paintGL() {
    // opacity of 0.f effectively skips the subtree rendering
    m_pOpacityNode->setOpacity(shouldOnlyDrawBackground() ? 0.f : 1.f);

    m_pWaveformRenderMark->update();
    m_pWaveformRenderMarkRange->update();
    if (m_pWaveformRenderMarkSlip) {
        m_pWaveformRenderMarkSlip->update();
    }

    m_pEngine->preprocess();
    m_pEngine->render();
}

void WaveformWidget::castToQWidget() {
    m_pWidget = this;
}

void WaveformWidget::initializeGL() {
}

void WaveformWidget::resizeRenderer(int width, int height, qreal devicePixelRatio) {
    // This is called before the widget is resized.
    // We need to make sure that the texture fits to the resized image to not see a
    // visual glitch of the old no longer fitting image

    // NOTE: this is needed since we allocation buffer on resize
    // and the Gl Context should be properly set
    makeCurrentIfNeeded();
    WaveformWidgetRenderer::resizeRenderer(width, height, devicePixelRatio);
    onPreRender();

    if (isContextValid()) { // During startup the context is not yet valid
        // clear old no longer fitting texture (ignores glVieport)
        glClearColor(0, 0, 0, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);

        // Paint immediately the new waveform
        // Disabled, because this shows a shifted version for unknown reasons
        // m_pEngine->resize(width, height);
        // paintGL();

        swapBuffers();
        glFlush();
    }
    doneCurrent();
}

void WaveformWidget::resizeGL(int w, int h) {
    // w and h are in pixels of the OpenGL window's framebuffer, so they must be
    // converted with the device pixel ratio of that window. It can differ from
    // the one of this widget, e.g. with fractional scaling on Wayland.
    const qreal framebufferDevicePixelRatio = getOpenGLWindow()
            ? getOpenGLWindow()->devicePixelRatio()
            : devicePixelRatioF();
    w = static_cast<int>(std::lround(static_cast<qreal>(w) / framebufferDevicePixelRatio));
    h = static_cast<int>(std::lround(static_cast<qreal>(h) / framebufferDevicePixelRatio));

    // Many allshader components relies on WaveformWidgetRenderer::getWidth and
    // WaveformWidgetRenderer::getHeight to update their rendering stack, so we
    // must resize the renderer first, before updating the rendergraph
    WaveformWidgetRenderer::resizeRenderer(
            w, h, static_cast<float>(framebufferDevicePixelRatio));
    m_pEngine->resize(w, h);
}

void WaveformWidget::paintEvent(QPaintEvent*) {
}

void WaveformWidget::wheelEvent(QWheelEvent* pEvent) {
    QApplication::sendEvent(parentWidget(), pEvent);
    pEvent->accept();
}

void WaveformWidget::leaveEvent(QEvent* pEvent) {
    QApplication::sendEvent(parentWidget(), pEvent);
    pEvent->accept();
}

/* static */
WaveformWidgetVars WaveformWidget::vars() {
    WaveformWidgetVars result;
    result.m_useGL = true;
    result.m_useGLES = true;
    result.m_useGLSL = true;
    result.m_category = WaveformWidgetCategory::AllShader;
    return result;
}

} // namespace allshader
