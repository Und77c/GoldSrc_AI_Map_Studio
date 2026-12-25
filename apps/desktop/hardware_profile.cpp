#include "hardware_profile.h"
#include "walk_gpu.h"
#include "ui_language.h"
#include <QElapsedTimer>
#include <QScreen>
#include <QSettings>
#include <QSysInfo>
#include <QThread>
#include <algorithm>
#include <array>
#include <cmath>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace gams::hardware {
bool Report::valid() const {
    return !device.gpu.isEmpty() && device.local>0 && threads>0 && ram>0 &&
           frames==12 && medianMs>0 && p95Ms>=medianMs && std::isfinite(p95Ms);
}

Preset recommend(const Report& r) {
    if (!r.valid()) return Balanced;
    // A short offscreen test includes the cost of readback. Use it to
    // disqualify demanding presets, never to extrapolate full-screen FPS.
    const double target=1000./std::clamp(r.hz,60.,144.);
    if (r.threads<4 || r.ram<7500*MiB || r.device.local<1536*MiB ||
        r.p95Ms>target || cacheCap(r.device,-1)<128*MiB) return Performance;
    if (sizeof(void*)==8 && r.device.discrete && r.device.local>=6*1024*MiB &&
        r.device.available>=3*1024*MiB && r.device.hostAvailable>=4096*MiB &&
        r.ram>=15000*MiB && r.threads>=8 && r.p95Ms<=target*.4) return Quality;
    return Balanced;
}

bool firstRun(const QSettings& settings) {
    // Even an old, partially configured profile belongs to the user.
    return settings.allKeys().isEmpty();
}

bool initialize(QSettings& settings,const Report& r) {
    if (!r.valid() || !firstRun(settings)) return false;
    // Supersampling disables direct presentation. Offer it in F2 only.
    const auto suggested=recommend(r);
    const auto preset=std::min(suggested,Balanced);
    settings.setValue("editor/render/initialRecommendation",int(suggested));
    settings.setValue("editor/render/preset",int(preset));
    settings.setValue("editor/render/farClip",preset==Performance ? 8192 : 0);
    for (const auto key : {"largeCache","spatialCulling","batchTextures"})
        settings.setValue(QStringLiteral("editor/render/")+key,true);
    settings.setValue("editor/render/antialias",false);
    settings.setValue("editor/render/filter",false);
    return true;
}

qint64 cacheCap(const Device& d,qint64 previous) {
    // Per-renderer ceiling. Drop immediately, but require headroom before
    // growing again so a freed cache does not instantly refill itself.
    const auto low=[&](qint64 available,int threshold,int margin,qint64 tier) {
        if (available<0) return false;
        if (previous>=0 && previous<=tier*MiB) threshold+=margin;
        return available<threshold*MiB;
    };
    if (low(d.available,256,128,64) || low(d.hostAvailable,768,256,64)) return 64*MiB;
    if (low(d.available,768,256,128) || low(d.hostAvailable,1536,512,128)) return 128*MiB;
    if (sizeof(void*)<8 || !d.discrete || d.available<0 || d.hostAvailable<0) return 256*MiB;
    return std::clamp<qint64>(d.hostAvailable/4,256*MiB,2048*MiB);
}

Report measure(QScreen* screen) {
    QElapsedTimer timer;
    timer.start();
    Report r;
    r.threads=QThread::idealThreadCount();
    r.hz=screen ? screen->refreshRate() : 60.;
    if (!std::isfinite(r.hz) || r.hz<=0) r.hz=60.;
#ifdef Q_OS_WIN
    r.cpu=QSettings(R"(HKEY_LOCAL_MACHINE\HARDWARE\DESCRIPTION\System\CentralProcessor\0)",QSettings::NativeFormat)
        .value("ProcessorNameString").toString().simplified();
    MEMORYSTATUSEX memory{};
    memory.dwLength=sizeof(memory);
    if (GlobalMemoryStatusEx(&memory)) r.ram=qint64(memory.ullTotalPhys);
#endif
    if (r.cpu.isEmpty()) r.cpu=QSysInfo::currentCpuArchitecture();
    WalkGpu gpu(BrushApi::Vulkan);
    gpu.profile(true,true);
    const QSize size(640,360);
    QImage image(size,QImage::Format_RGB32);
    QList<float> depth(size.width()*size.height());
    QImage tile(32,32,QImage::Format_ARGB32);
    tile.fill(qRgb(32,128,224));
    std::array<double,12> times{};
    // 32 x 18 textured quads, two warm-ups, then twelve timed draws.
    // Use the production path, including completion and readback.
    for (int frame=-2;frame<int(times.size());++frame) {
        if (timer.elapsed()>1200) return r;
        const auto start=timer.nsecsElapsed();
        if (!gpu.begin(size,.5f,false,false) || !gpu.isVulkan()) return r;
        for (int y=0;y<18;++y) for (int x=0;x<32;++x) {
            const float a=x*20.f-320, b=180-y*20.f;
            const WalkViewVertex quad[]={
                {{a,b,320},{0,0}},{{a+20,b,320},{32,0}},
                {{a+20,b-20,320},{32,32}},{{a,b-20,320},{0,32}}};
            gpu.faceSpan(quad,{0,0,y*32+x},&tile,0,1,nullptr,SelectionTint::None,false,{},255,false);
        }
        if (!gpu.resolve(image,depth) || timer.elapsed()>1200 || qBlue(image.pixel(310,170))<200 ||
            qRed(image.pixel(310,170))>50) return r;
        if (frame>=0) times[frame]=(timer.nsecsElapsed()-start)/1.e6;
    }
    std::sort(times.begin(),times.end());
    r.device=gpu.hardwareDevice();
    r.medianMs=(times[5]+times[6])*.5;
    r.p95Ms=times.back();
    r.elapsedMs=timer.nsecsElapsed()/1.e6;
    r.frames=int(times.size());
    return r;
}

QString summary(const Report& r) {
    if (!r.valid()) return uiText("未完成 Vulkan 评估，保留当前设置。");
    const auto gib=[](qint64 n) {return QString::number(n/double(1024*MiB),'f',1);};
    return QStringLiteral("%1 · %2\nRAM %3 GiB · %4 Hz\n%5\n%6 %7 GiB · %8 %9\n640 × 360 · 12 %10 · %11 ms · P95 %12 ms")
        .arg(r.cpu,uiText("%1 个逻辑处理器").arg(r.threads),gib(r.ram),QString::number(r.hz,'f',1),
             r.device.gpu,uiText("本地显存堆"),gib(r.device.local),uiText("可用预算"),
             r.device.available<0 ? uiText("未知") : gib(r.device.available)+" GiB",
             uiText("帧"),QString::number(r.medianMs,'f',2),QString::number(r.p95Ms,'f',2));
}
} // namespace gams::hardware
