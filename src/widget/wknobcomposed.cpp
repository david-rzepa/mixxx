#include "widget/wknobcomposed.h"

#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QStandardPaths>
#include <QStyleOption>
#include <QStylePainter>
#include <QTimer>
#include <QToolTip>
#include <QTransform>
#include <QtConcurrent/QtConcurrentRun>
#include <cstring>

#include "control/controlobject.h"
#include "mixer/playerinfo.h"
#include "moc_wknobcomposed.cpp"
#include "track/track.h"
#include "util/transientpeakgain.h"
#include "widget/wskincolor.h"

WKnobComposed::WKnobComposed(QWidget* pParent)
        : WWidget(pParent),
          m_defaultAngle(std::nullopt),
          m_dCurrentAngle(140.0),
          m_dMinAngle(-230.0),
          m_dMaxAngle(50.0),
          m_dKnobCenterXOffset(0),
          m_dKnobCenterYOffset(0),
          m_dArcRadius(0),
          m_dArcThickness(0),
          m_dArcBgThickness(0),
          m_arcUnipolar(true),
          m_arcReversed(false),
          m_arcPenCap(Qt::FlatCap) {
}

void WKnobComposed::setup(const QDomNode& node, const SkinContext& context) {
    clear();
    if (context.selectString(node, "PeakAnalysisControl") == "pregain") {
        m_peakAnalysisGroup = context.selectString(node, "PeakAnalysisGroup");
    }

    double scaleFactor = context.getScaleFactor();

    // Set background pixmap if available
    QDomElement backPathElement = context.selectElement(node, "BackPath");
    if (!backPathElement.isNull()) {
        setPixmapBackground(
                context.getPixmapSource(backPathElement),
                context.selectScaleMode(backPathElement, Paintable::DrawMode::Stretch),
                scaleFactor);
    }

    // Set knob pixmap if available
    QDomElement knobNode = context.selectElement(node, "Knob");
    if (!knobNode.isNull()) {
        setPixmapKnob(
                context.getPixmapSource(knobNode),
                context.selectScaleMode(knobNode, Paintable::DrawMode::Stretch),
                scaleFactor);
    }

    context.hasNodeSelectDouble(node, "MinAngle", &m_dMinAngle);
    context.hasNodeSelectDouble(node, "MaxAngle", &m_dMaxAngle);
    context.hasNodeSelectDouble(node, "KnobCenterXOffset", &m_dKnobCenterXOffset);
    context.hasNodeSelectDouble(node, "KnobCenterYOffset", &m_dKnobCenterYOffset);
    context.hasNodeSelectDouble(node, "ArcRadius", &m_dArcRadius);

    if (m_dArcRadius > 0.0) {
        context.hasNodeSelectDouble(node, "ArcThickness", &m_dArcThickness);
        context.hasNodeSelectDouble(node, "ArcBgThickness", &m_dArcBgThickness);
        if (m_dArcThickness > 0.0) {
            m_dArcThickness *= scaleFactor;
            m_arcColor = WSkinColor::getCorrectColor(context.selectColor(node, "ArcColor"));
        }
        if (m_dArcBgThickness > 0.0) {
            m_dArcBgThickness *= scaleFactor;
            m_arcBgColor = WSkinColor::getCorrectColor(context.selectColor(node, "ArcBgColor"));
        }
        if (context.selectBool(node, "ArcRoundCaps", false)) {
            m_arcPenCap = Qt::RoundCap;
        }
        m_arcUnipolar = context.selectBool(node, "ArcUnipolar", true);
        m_arcReversed = context.selectBool(node, "ArcReversed", false);
    }

    m_dKnobCenterXOffset *= scaleFactor;
    m_dKnobCenterYOffset *= scaleFactor;

    setFocusPolicy(Qt::NoFocus);
}

void WKnobComposed::clear() {
    m_pPixmapBack.reset();
    m_pKnob.reset();
}

void WKnobComposed::setPixmapBackground(const PixmapSource& source,
        Paintable::DrawMode mode,
        double scaleFactor) {
    m_pPixmapBack = WPixmapStore::getPaintable(source, mode, scaleFactor);
    if (!m_pPixmapBack || m_pPixmapBack->isNull()) {
        qDebug() << metaObject()->className()
                 << "Error loading background pixmap:" << source.getPath();
    }
}

void WKnobComposed::setPixmapKnob(const PixmapSource& source,
        Paintable::DrawMode mode,
        double scaleFactor) {
    m_pKnob = WPixmapStore::getPaintable(source, mode, scaleFactor);
    if (!m_pKnob || m_pKnob->isNull()) {
        qDebug() << metaObject()->className()
                 << "Error loading knob pixmap:" << source.getPath();
    }
}

void WKnobComposed::onConnectedControlChanged(double dParameter, double) {
    // dParameter is in the range [0, 1].
    double angle = std::lerp(m_dMinAngle, m_dMaxAngle, dParameter);

    // TODO(rryan): What's a good epsilon? Should it be dependent on the min/max
    // angle range? Right now it's just 1/100th of a degree.
    if (fabs(angle - m_dCurrentAngle) > 0.01) {
        // paintEvent updates m_dCurrentAngle
        update();
    }
}

void WKnobComposed::setDefaultAngleFromParameterOrReset(std::optional<double> parameter) {
    // TODO(xxx) Use m_defaultAngle->value() as soon as
    // AppleClang 10.13+ is used.
    if (!parameter.has_value() || *parameter < 0 || *parameter > 1) {
        m_defaultAngle = std::nullopt;
    } else {
        m_defaultAngle = std::lerp(m_dMinAngle, m_dMaxAngle, *parameter);
    }
}

void WKnobComposed::resizeEvent(QResizeEvent*) {
    // In order to always draw the arcs undistorted we set up
    // a quadratic target rectangle regardless of the widget's
    // width-to-height ratio.
    qreal centerX = width() / 2.0 + m_dKnobCenterXOffset;
    qreal centerY = height() / 2.0 + m_dKnobCenterYOffset;
    QPointF topLeft = QPointF((centerX - m_dArcRadius), (centerY - m_dArcRadius));
    QPointF bottomRight = QPointF((centerX + m_dArcRadius), (centerY + m_dArcRadius));
    m_rect = QRectF(topLeft, bottomRight);
}

void WKnobComposed::paintEvent(QPaintEvent*) {
    QStyleOption option;
    option.initFrom(this);
    QStylePainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawPrimitive(QStyle::PE_Widget, option);

    if (m_pPixmapBack) {
        m_pPixmapBack->draw(rect(), &p, m_pPixmapBack->rect());
    }

    if ((m_pKnob && !m_pKnob->isNull()) || m_dArcRadius > 0.1) {
        // We update m_dCurrentAngle since onConnectedControlChanged uses it for
        // no-op detection.
        m_dCurrentAngle = std::lerp(m_dMinAngle, m_dMaxAngle, getControlParameterDisplay());
    }

    if (m_dArcRadius > 0.1) {
        drawArc(&p);
    }

    QTransform transform;
    if (m_pKnob && !m_pKnob->isNull()) {
        qreal tx = m_dKnobCenterXOffset + width() / 2.0;
        qreal ty = m_dKnobCenterYOffset + height() / 2.0;
        transform.translate(-tx, -ty);
        p.translate(tx, ty);

        p.rotate(m_dCurrentAngle);

        // Need to convert from QRect to a QRectF to avoid losing precision.
        QRectF targetRect = rect();
        m_pKnob->drawCentered(transform.mapRect(targetRect), &p, m_pKnob->rect());
    }
}

void WKnobComposed::drawArc(QPainter* pPainter) {
    if (!m_rect.isValid()) {
        return;
    }

    // draw background arc
    if (m_dArcBgThickness > 0.0) {
        QPen arcBgPen = QPen(m_arcBgColor);
        arcBgPen.setWidthF(m_dArcBgThickness);
        arcBgPen.setCapStyle(m_arcPenCap);
        pPainter->setPen(arcBgPen);
        pPainter->drawArc(m_rect,
                static_cast<int>((90 - m_dMinAngle) * 16),
                static_cast<int>((m_dMinAngle - m_dMaxAngle) * 16));
    }

    // draw foreground arc
    QPen arcPen = QPen(m_arcColor);
    arcPen.setWidthF(m_dArcThickness);
    arcPen.setCapStyle(m_arcPenCap);

    pPainter->setPen(arcPen);
    if (m_defaultAngle.has_value()) {
        // draw arc from default angle to current angle
        pPainter->drawArc(m_rect,
                // TODO(xxx) Use m_defaultAngle->value() as soon as
                // AppleClang 10.13+ is used.
                static_cast<int>((90 - *m_defaultAngle) * 16),
                static_cast<int>((m_dCurrentAngle - *m_defaultAngle) * -16));
    } else if (m_arcUnipolar) {
        if (m_arcReversed) {
            // draw arc from maxAngle to current position
            pPainter->drawArc(m_rect,
                    static_cast<int>((90 - m_dCurrentAngle) * 16),
                    static_cast<int>((m_dMaxAngle - m_dCurrentAngle) * -16));
        } else {
            // draw arc from minAngle to current position
            pPainter->drawArc(m_rect,
                    static_cast<int>((90 - m_dMinAngle) * 16),
                    static_cast<int>((m_dCurrentAngle - m_dMinAngle) * -16));
        }
    } else {
        // draw arc from center to current position
        pPainter->drawArc(m_rect, 90 * 16, static_cast<int>(m_dCurrentAngle * -16));
    }
}

void WKnobComposed::mouseMoveEvent(QMouseEvent* e) {
    m_handler.mouseMoveEvent(this, e);
}

void WKnobComposed::mousePressEvent(QMouseEvent* e) {
    if (m_peakGainRamp) {
        m_peakGainRamp->stop();
        m_peakGainRamp->deleteLater();
        m_peakGainRamp = nullptr;
    }
    if (e->button() != Qt::RightButton || m_peakAnalysisGroup.isEmpty()) {
        m_handler.mousePressEvent(this, e);
        return;
    }
    m_peakMenuActive = true;
    const auto track = PlayerInfo::instance().getTrackInfo(m_peakAnalysisGroup);
    QMenu menu(this);
    auto* analyze = menu.addAction(tr("Set gain for 0.1 ms peak clipping"));
    analyze->setEnabled(static_cast<bool>(track));
    auto* reset = menu.addAction(tr("Reset gain"));
    const auto selected = menu.exec(e->globalPosition().toPoint());
    if (selected == reset) {
        resetControlParameter();
        return;
    }
    if (selected != analyze || !track) {
        return;
    }
    const QString decoder = QStandardPaths::findExecutable("ffmpeg");
    if (decoder.isEmpty()) {
        QMessageBox::warning(this, tr("Peak analysis"), tr("FFmpeg is required to analyze this track."));
        return;
    }
    const QString group = m_peakAnalysisGroup;
    const QString location = track->getLocation();
    const double initialGain = ControlObject::get(ConfigKey(group, "pregain"));
    auto* watcher = new QFutureWatcher<double>(this);
    connect(watcher, &QFutureWatcher<double>::finished, this, [this, watcher, track, group, initialGain] {
        const double result = watcher->result();
        watcher->deleteLater();
        if (PlayerInfo::instance().getTrackInfo(group) != track ||
                ControlObject::get(ConfigKey(group, "pregain")) != initialGain) {
            QMessageBox::information(this, tr("Peak analysis"), tr("The track or gain changed during analysis, so the result was not applied."));
            return;
        }
        if (!(result > 0.0)) {
            QMessageBox::warning(this, tr("Peak analysis"), tr("Could not analyze this track."));
            return;
        }
        double correction = 1.0;
        if (ControlObject::toBool(ConfigKey("[ReplayGain]", "ReplayGainEnabled")) &&
                !ControlObject::toBool(ConfigKey(group, "passthrough"))) {
            const double replayGain = ControlObject::get(ConfigKey(group, "replaygain"));
            correction = replayGain == 0.0
                    ? ControlObject::get(ConfigKey("[ReplayGain]", "DefaultBoost"))
                    : replayGain * ControlObject::get(ConfigKey("[ReplayGain]", "ReplayGainBoost"));
            correction = std::clamp(correction, 0.0, 10.0);
        }
        if (!(correction > 0.0)) {
            QMessageBox::warning(this, tr("Peak analysis"), tr("ReplayGain prevents applying this gain."));
            return;
        }
        const double requested = result / correction;
        const double bounded = std::clamp(requested, std::pow(10.0, -12.0 / 20.0), std::pow(10.0, 12.0 / 20.0));
        if (m_peakGainRamp) {
            m_peakGainRamp->stop();
            m_peakGainRamp->deleteLater();
        }
        auto* timer = new QTimer(this);
        m_peakGainRamp = timer;
        timer->setInterval(20);
        auto elapsed = std::make_shared<QElapsedTimer>();
        elapsed->start();
        connect(timer, &QTimer::timeout, this, [this, timer, elapsed, track, group, initialGain, bounded, lastGain = initialGain]() mutable {
            const ConfigKey key(group, "pregain");
            const double current = ControlObject::get(key);
            if (PlayerInfo::instance().getTrackInfo(group) != track ||
                    std::abs(current - lastGain) > 1e-6 * std::max(1.0, std::abs(lastGain))) {
                timer->stop();
                timer->deleteLater();
                return;
            }
            const double progress = std::clamp(elapsed->elapsed() / 5000.0, 0.0, 1.0);
            const double gain = initialGain > 0.0
                    ? std::exp(std::lerp(std::log(initialGain), std::log(bounded), progress))
                    : std::lerp(initialGain, bounded, progress);
            ControlObject::set(key, gain);
            lastGain = ControlObject::get(key);
            if (progress >= 1.0) {
                timer->stop();
                timer->deleteLater();
            }
        });
        timer->start();
        QToolTip::showText(mapToGlobal(rect().center()), requested == bounded ? tr("Adjusting gain over 5 seconds.") : tr("Adjusting gain over 5 seconds to the nearest knob limit."), this);
    });
    QToolTip::showText(e->globalPosition().toPoint(), tr("Analyzing track peaks…"), this);
    watcher->setFuture(QtConcurrent::run([decoder, location] {
        QProcess process;
        process.setProgram(decoder);
        process.setArguments({"-v", "error", "-i", location, "-f", "f32le", "-ac", "2", "-ar", "48000", "-"});
        process.setStandardErrorFile(QProcess::nullDevice());
        process.start();
        if (!process.waitForStarted()) {
            return 0.0;
        }
        TransientPeakGain analysis(4);
        QByteArray pending;
        const auto consume = [&] {
            pending.append(process.readAllStandardOutput());
            const qsizetype usable = pending.size() - pending.size() % 8;
            if (usable == 0) {
                return;
            }
            const char* data = pending.data();
            for (qsizetype offset = 0; offset < usable; offset += 8) {
                float left, right;
                std::memcpy(&left, data + offset, 4);
                std::memcpy(&right, data + offset + 4, 4);
                analysis.add(left, right);
            }
            pending.remove(0, usable);
        };
        while (process.state() != QProcess::NotRunning) {
            process.waitForReadyRead(1000);
            consume();
        }
        consume();
        return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0 && pending.isEmpty()
                ? analysis.gain()
                : 0.0;
    }));
}

void WKnobComposed::mouseDoubleClickEvent(QMouseEvent* e) {
    m_handler.mouseDoubleClickEvent(this, e);
}

void WKnobComposed::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() == Qt::RightButton && m_peakMenuActive) {
        m_peakMenuActive = false;
        return;
    }
    m_handler.mouseReleaseEvent(this, e);
}

void WKnobComposed::wheelEvent(QWheelEvent* e) {
    if (m_peakGainRamp) {
        m_peakGainRamp->stop();
        m_peakGainRamp->deleteLater();
        m_peakGainRamp = nullptr;
    }
    m_handler.wheelEvent(this, e);
}

void WKnobComposed::leaveEvent(QEvent* e) {
    m_handler.leaveEvent(this, e);
}

void WKnobComposed::inputActivity() {
    update();
}
