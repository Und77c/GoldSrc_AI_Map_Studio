#include "zhlt_texture_help.h"
#include "ui_language.h"
#include <QFileInfo>
#include <QHash>

namespace gams {
QString zhltTextureHelp(const QString& wadPath, const QString& texture) {
    const auto pack = QFileInfo(wadPath).fileName().toLower();
    if (pack != "zhlt.wad" && pack != "sdhlt.wad") return {};
    static const QHash<QString, const char*> descriptions{
        {"!CUR_0", "水流沿 +X 方向推动玩家（俯视图向右）。"},
        {"!CUR_90", "水流沿 +Y 方向推动玩家（俯视图向上）。"},
        {"!CUR_180", "水流沿 -X 方向推动玩家（俯视图向左）。"},
        {"!CUR_270", "水流沿 -Y 方向推动玩家（俯视图向下）。"},
        {"!CUR_UP", "水流向上（+Z）推动玩家，让玩家浮向水面。"},
        {"!CUR_DWN", "水流向下（-Z）推动玩家，让玩家沉向水底。"},
        {"AAATRIGGER", "贴在触发实体上，方便看清触发范围。触发效果由实体类型决定。"},
        {"BEVEL", "让这一面的碰撞边界贴着原来的平面，可用于修正斜边处卡住玩家的问题。"},
        {"BEVELHINT", "和 SOLIDHINT 一样隐藏该面并保留实体体积，同时让这一面的碰撞边界不向外扩张。"},
        {"BLACK_HIDDEN", "隐藏这个面，但保留它的光照贴图。可放在模型下方，让模型采到该处的光照。"},
        {"BOUNDINGBOX", "用一个六面都贴此纹理的方块指定笔刷实体的包围盒。"},
        {"CLIP", "做一道看不见的挡板，阻挡玩家和使用碰撞壳的怪物。常用来封住栏杆间隙。"},
        {"CLIPBEVEL", "用于隐形碰撞刷。只让贴着它的这一面保持原位，调整玩家靠近这条边时的碰撞。"},
        {"CLIPBEVELBRUSH", "用于隐形碰撞刷，让整个刷子的每个碰撞面都保持原位。"},
        {"CLIPHULL1", "只为碰撞壳 1 生成挡板，通常用来阻挡站立的玩家。"},
        {"CLIPHULL2", "只为碰撞壳 2 生成挡板，通常用来阻挡大型怪物。"},
        {"CLIPHULL3", "只为碰撞壳 3 生成挡板，通常用来阻挡蹲下的玩家。"},
        {"CONTENTEMPTY", "把整个刷子的内部标为空间，玩家可以穿过。"},
        {"CONTENTWATER", "把世界刷的内部标为水域，让玩家进入后可以游泳。水面的外观由可见面的纹理决定。"},
        {"HINT", "沿这个面分割可见性区域，帮助 VIS 判断哪些区域互相可见。同一刷子的其余面贴 SKIP。"},
        {"NOCLIP", "隐藏所贴的面，并取消整个刷子的玩家和怪物碰撞壳。其他可见面仍可用来做装饰。"},
        {"NULL", "编译时去掉这个面的画面，实体刷仍保留碰撞。适合贴在玩家看不到的背面。"},
        {"ORIGIN", "给小刷子的所有面贴上它，再将小刷子并入笔刷实体。小刷子的中心就是实体原点，例如旋转门的铰链。"},
        {"SKIP", "用于 HINT 刷的其余面。编译器忽略这些面，只沿 HINT 面分割。"},
        {"SKY", "让这个面显示地图设置的天空盒，常用来封住室外区域的顶部。"},
        {"SOLIDHINT", "保留刷子的实心体积，让编译器忽略这个分割面。可减少复杂地形上多余的面切割。"},
        {"SPLITFACE", "用这个刷子切分与它相交的表面。编译后刷子本身不可见。"},
    };
    const auto description = descriptions.value(texture.toUpper(), nullptr);
    return description ? uiText(description) : QString{};
}
}
