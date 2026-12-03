#include "pattern_dialog.h"
#include "ui_language.h"
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFontComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>

namespace gams {
namespace {
QPixmap renderPattern(const QList<PrimitiveSolid>& solids, int axis) {
    QPixmap image(432,300);
    image.fill(QColor("#1b242c"));
    QPainter p(&image);
    p.setPen(QColor("#283640"));
    for (int x=0; x<image.width(); x+=20) p.drawLine(x,0,x,image.height());
    for (int y=0; y<image.height(); y+=20) p.drawLine(0,y,image.width(),y);
    if (solids.isEmpty()) return image;
    const int h = axis == 0 ? 1 : 0, v = axis == 2 ? 1 : 2;
    QPainterPath front;
    front.setFillRule(Qt::WindingFill);
    for (const auto& solid : solids) {
        QPolygonF polygon;
        for (const auto& vertex : solid.first()) polygon.append({vertex[h], -vertex[v]});
        front.addPolygon(polygon);
        front.closeSubpath();
    }
    front = front.simplified();
    const auto& solid = solids.first();
    const double depth = solid.last().first()[axis] - solid.first().first()[axis];
    const QPointF offset(.48*depth, -.38*depth);
    const QRectF bounds = front.boundingRect().united(front.boundingRect().translated(offset));
    const double scale = std::min((image.width()-48)/bounds.width(), (image.height()-48)/bounds.height());
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(image.width()*.5,image.height()*.5);
    p.scale(scale,scale);
    p.translate(-bounds.center());
    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#49808b"));
    p.drawPath(front.translated(offset));
    for (const auto& loop : front.toSubpathPolygons())
        for (int i=1; i<loop.size(); ++i)
            p.drawPolygon(QPolygonF{loop[i-1],loop[i],loop[i]+offset,loop[i-1]+offset});
    p.setBrush(QColor("#a6dfe1"));
    QPen outline(QColor("#d4f4ef"));
    outline.setCosmetic(true);
    p.setPen(outline);
    p.drawPath(front);
    return image;
}
}

std::optional<PatternDesign> choosePattern(QWidget* parent, PatternDesign design) {
    QDialog dialog(parent);
    dialog.setObjectName("patternDialog");
    dialog.setWindowTitle(uiText("从文字或图案生成"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* body = new QHBoxLayout;
    layout->addLayout(body);
    auto* form = new QFormLayout;
    body->addLayout(form);
    auto* preview = new QLabel;
    preview->setAlignment(Qt::AlignCenter);
    body->addWidget(preview);
    QComboBox source;
    source.setObjectName("patternSource");
    source.addItems({uiText("文字"),uiText("黑白 PNG")});
    form->addRow(uiText("来源"),&source);
    QLineEdit text(QStringLiteral("回"));
    text.setObjectName("patternText");
    text.setMaxLength(64);
    form->addRow(uiText("文字"),&text);
    QFontComboBox font;
    font.setFontFilters(QFontComboBox::ScalableFonts);
    font.setCurrentFont(dialog.font());
    form->addRow(uiText("字体"),&font);
    auto* fileRow = new QWidget;
    auto* files = new QHBoxLayout(fileRow);
    files->setContentsMargins(0,0,0,0);
    QLineEdit file;
    file.setObjectName("patternFile");
    file.setPlaceholderText(uiText("PNG 文件路径"));
    QPushButton browse(uiText("浏览…"));
    files->addWidget(&file);
    files->addWidget(&browse);
    form->addRow("PNG",fileRow);
    QComboBox mode;
    mode.setObjectName("patternMode");
    mode.addItems({uiText("填满图案"),uiText("沿轮廓成墙")});
    form->addRow(uiText("生成方式"),&mode);
    QSpinBox height, depth, width;
    height.setObjectName("patternHeight");
    depth.setObjectName("patternDepth");
    width.setObjectName("patternWallWidth");
    for (auto* spin : {&height,&depth,&width}) spin->setRange(1,8192);
    height.setValue(128);
    depth.setValue(qRound(design.depth));
    width.setValue(8);
    form->addRow(uiText("图案高度"),&height);
    form->addRow(uiText("挤出厚度"),&depth);
    form->addRow(uiText("墙宽"),&width);
    QSlider precision(Qt::Horizontal);
    precision.setObjectName("patternPrecision");
    precision.setRange(16,192);
    precision.setValue(80);
    form->addRow(uiText("轮廓精度"),&precision);
    QLabel status;
    status.setObjectName("patternStatus");
    status.setWordWrap(true);
    layout->addWidget(&status);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto* ok = buttons.button(QDialogButtonBox::Ok);
    ok->setText(uiText("生成"));
    ok->setDefault(true);
    buttons.button(QDialogButtonBox::Cancel)->setText(uiText("取消"));
    layout->addWidget(&buttons);
    QString loadedPath;
    QImage bitmap;
    auto refresh = [&] {
        const bool fromFile = source.currentIndex() == 1;
        form->setRowVisible(&text,!fromFile);
        form->setRowVisible(&font,!fromFile);
        form->setRowVisible(fileRow,fromFile);
        form->setRowVisible(&width,mode.currentIndex()==1);
        design.height = height.value();
        design.depth = depth.value();
        design.wallWidth = mode.currentIndex() == 1 ? width.value() : 0;
        design.path = {};
        if (fromFile) {
            if (file.text() != loadedPath) {
                loadedPath = file.text();
                bitmap = {};
                QImageReader reader(loadedPath,"png");
                const auto size = reader.size();
                if (size.isValid() && qint64(size.width())*size.height() <= 32*1024*1024) {
                    if (size.width()>256 || size.height()>256)
                        reader.setScaledSize(size.scaled(256,256,Qt::KeepAspectRatio));
                    bitmap = reader.read();
                }
            }
            design.path = bitmapPattern(bitmap,precision.value());
        } else {
            auto face = font.currentFont();
            face.setPixelSize(precision.value());
            design.path.addText(0,0,face,text.text());
        }
        const auto mesh = patternGeometry(design);
        ok->setEnabled(bool(mesh));
        preview->setPixmap(renderPattern(mesh ? mesh.value() : QList<PrimitiveSolid>{},design.axis));
        if (mesh) status.setText(uiText("预计 %1 块笔刷").arg(mesh.value().size()));
        else if (fromFile && !file.text().isEmpty() && bitmap.isNull())
            status.setText(uiText("无法读取 PNG，请选择有效的 PNG 图片（最多 3200 万像素）。"));
        else status.setText(uiText(mesh.error().message.toUtf8().constData()));
    };
    QObject::connect(&browse,&QPushButton::clicked,&dialog,[&] {
        const auto path = QFileDialog::getOpenFileName(&dialog,uiText("选择黑白图案"),file.text(),"PNG (*.png)");
        if (!path.isEmpty()) file.setText(path);
    });
    QObject::connect(&source,&QComboBox::currentIndexChanged,&dialog,refresh);
    QObject::connect(&mode,&QComboBox::currentIndexChanged,&dialog,refresh);
    QObject::connect(&text,&QLineEdit::textChanged,&dialog,refresh);
    QObject::connect(&file,&QLineEdit::textChanged,&dialog,refresh);
    QObject::connect(&font,&QFontComboBox::currentFontChanged,&dialog,refresh);
    for (auto* spin : {&height,&depth,&width}) QObject::connect(spin,&QSpinBox::valueChanged,&dialog,refresh);
    QObject::connect(&precision,&QSlider::valueChanged,&dialog,refresh);
    QObject::connect(&buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    QObject::connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    refresh();
    text.selectAll();
    text.setFocus();
    if (dialog.exec() == QDialog::Accepted && ok->isEnabled()) return design;
    return {};
}
} // namespace gams
