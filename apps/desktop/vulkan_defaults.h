#pragma once
#include <QSettings>
namespace gams {
// Apply once to the old compatibility profile. A later explicit opt-out
// (including reselecting compatibility) must survive the next launch.
inline void upgradeVulkanDefaults(QSettings& prefs) {
    const auto version="editor/render/vulkanWalkDefaults";
    if (prefs.value(version,false).toBool()) return;
    if (prefs.value("editor/render/preset",-1).toInt()==0) {
        for (const auto* key : {"editor/render/largeCache", "editor/render/spatialCulling",
                                "editor/render/batchTextures", "editor/render/directPresent",
                                "editor/render/nativePixels", "extensions/staticBrushCache"}) {
            if (prefs.contains(key)) prefs.setValue(QString("previousWalkProfile/")+key,prefs.value(key));
            prefs.setValue(key,true);
        }
        prefs.setValue("previousWalkProfile/editor/render/preset",0);
        prefs.setValue("editor/render/preset",2);
    }
    prefs.setValue(version,true);
}
} // namespace gams
