#pragma once
#include "core/project/result.h"
#include <QMap>
#include <QStringList>
#include <array>
#include <optional>

namespace gams {
struct FgdOption {
    QString value, label;
    bool checked{};
};
struct FgdField {
    QString key, type, label, origin;
    std::optional<QString> defaultValue;
    QList<FgdOption> options;
    bool ambiguous{};
    bool reconciled{}; // Multiple declarations resolved by a bundled FGD rule.
    QString sourceFile; // Declaration before inheritance or caption translation.
    QString helpText; // Optional description after the default value.
    QString hint(const QString& value) const;
    QString description(bool chinese = false) const;
};
struct FgdBounds {
    std::array<float, 3> low, high;
};
struct FgdVisual {
    QString path, directory, helper;
};
struct FgdClass {
    QString kind, name, description;
    QString sourceFile; // File declaring this class, empty for in-memory text.
    QStringList bases;
    QMap<QString, FgdField> fields;
    std::optional<FgdBounds> bounds;
    std::optional<FgdVisual> visual;
    std::optional<std::array<int,3>> color;
};
class FgdCatalog {
  public:
    static Result<FgdCatalog> read(const QString& path);
    static Result<FgdCatalog> readFiles(const QStringList& paths, const QMap<QString, QString>& captionFiles = {});
    static Result<FgdCatalog> parse(const QString& text);
    const QMap<QString, FgdClass>& classes() const { return classes_; }
    const QStringList& diagnostics() const { return diagnostics_; }
    const FgdField* field(const QString& classname, const QString& key) const;

  private:
    friend class FgdReader;
    QMap<QString, FgdClass> classes_;
    QStringList diagnostics_;
};
} // namespace gams
