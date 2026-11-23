// Reproducible viewport-navigation stress test, independent of Editor docks,
// asset indexing and the production Qt settings profile.
#pragma once
#include "qt_editor_viewport.hpp"
#include "../render/shared/occlusion/visibility_pass.hpp"
#include <QApplication>
#include <QElapsedTimer>
#include <QCoreApplication>
#include <QPixmap>
#include <array>
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace northstarcpp::editor {
struct ViewportStressReport {
    std::size_t actor_count=0,component_count=0;
    double median_ms=0.,sample_max_ms=0.; // QWidget::grab wall time
    double paint_p50_ms=0.,paint_p95_ms=0.,paint_p99_ms=0.;
    std::size_t paint_samples=0;
};
inline ViewportStressReport runViewportNavigationStress() {
    // Unit-level conservative culling contract: edge-crossing spheres must
    // remain visible, while a known-size actor far outside the FOV may drop.
    render::VisibilityView view{};
    view.vertical_fov_radians=2.85f;
    view.aspect=16.f/9.f;
    view.near_clip=0.f;
    render::VisibilityPass pass(view);
    if(!pass.visible({0.f,0.f,1.f,2.f}) ||
       !pass.visible({150.f,0.f,5.f,200.f}) ||
       pass.visible({10000.f,0.f,10.f,1.f}))
        throw std::runtime_error("Viewport conservative culling contract failed");
    Scene dense;
    dense.version=3;
    dense.name="14k actor camera-navigation benchmark";
    constexpr std::size_t actorCount=14000;
    dense.objects.reserve(actorCount);
    dense.components.reserve(actorCount);
    for(std::size_t i=0;i<actorCount;++i) {
        SceneObject object;
        object.node.id=i+1u;
        object.position={float(int(i%200u)-100)*1.4f,
                         float(int((i/200u)%5u))*.4f,
                         float(i/200u)*3.3f};
        object.size=1.1f;
        object.color=(i%5u==0u)?0x6b94beu:0x628d76u;
        dense.objects.push_back(std::move(object));
        dense.components.push_back({
            i+1u,"com.northstar.qa.unhandled-component",1,"opaque"});
    }
    QtEditorViewport viewport;
    viewport.setObjectName("largeSceneNavigationStress");
    viewport.resize(960,540);
    viewport.setScene(&dense);
    auto pose=viewport.camera().pose;
    pose.position={0.f,14.f,-54.f};
    pose.yaw=0.f;
    pose.pitch=-.06f;
    viewport.setCameraPose(pose);
    viewport.show();
    QCoreApplication::processEvents();
    if(viewport.grab().isNull())
        throw std::runtime_error("Dense scene failed to render proxy");
    viewport.resetProxyPaintProfile();
    std::array<qint64,5> samples{};
    for(std::size_t iteration=0;iteration<samples.size();++iteration) {
        pose.yaw=.12f*float(iteration);
        viewport.setCameraPose(pose);
        QElapsedTimer elapsed;
        elapsed.start();
        auto frame=viewport.grab();
        samples[iteration]=elapsed.nsecsElapsed();
        if(frame.isNull())throw std::runtime_error("Dense navigation lost the frame");
    }
    const auto paint=viewport.proxyPaintQuantiles();
    viewport.hide();
    std::sort(samples.begin(),samples.end());
    ViewportStressReport report{
        dense.objects.size(),dense.components.size(),
        double(samples[2])/1.e6,double(samples.back())/1.e6,
        paint.p50_ms,paint.p95_ms,paint.p99_ms,paint.samples};
    if(paint.samples<5 || !std::isfinite(report.paint_p95_ms) ||
       !std::isfinite(report.median_ms) ||
       !std::isfinite(report.sample_max_ms))
        throw std::runtime_error("Viewport stress timing is invalid");
    return report;
}
} // namespace northstarcpp::editor
