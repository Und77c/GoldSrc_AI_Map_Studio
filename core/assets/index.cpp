#include "index.h"
#include "sky_face.h"
#include "core/bsp_core/bsp.h"
#include "core/map_core/source.h"
#include "core/mdl_core/model.h"
#include "core/spr_core/sprite.h"
#include "core/wad_core/archive.h"
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>
#include <QtEndian>
namespace gams::assets {
namespace {
QString normalized(QString s) { return QDir::cleanPath(s.replace('\\', '/')).toCaseFolded(); }
bool safe(QString s) {
    s.replace('\\', '/');
    return !s.isEmpty() && !s.startsWith('/') && !s.contains(':') && !s.split('/').contains("..") &&
           !s.contains(QChar(0));
}
QString kind(const QString& p) { return QFileInfo(p).suffix().toUpper(); }
QString leaf(QString p) { return p.replace('\\', '/').section('/', -1); }
QString entityModelProblem(const mdl::Model& model) {
    if (model.parts.isEmpty() && !model.textures.isEmpty())
        return QStringLiteral("这是纯贴图 MDL，请将实体的 model 指向主模型，并把 T.mdl 留在主模型旁边。");
    if (!model.missingCompanions.isEmpty())
        return QStringLiteral("主模型同目录缺少配套文件：") + model.missingCompanions.join(", ");
    return {};
}
bool assetField(const FgdCatalog& fgd, const QString& cls, const QString& key) {
    if (key.compare("model", Qt::CaseInsensitive) == 0)
        return true;
    if ((cls == "env_beam" || cls == "env_laser") && key == "texture")
        return true;
    if (cls == "env_shooter" && key == "shootmodel")
        return true;
    auto field = fgd.field(cls, key);
    return field && !field->ambiguous && (field->type == "studio" || field->type == "sprite");
}
QString soundReference(const FgdCatalog& fgd, const QString& cls, const QString& key, QString value) {
    if (!value.endsWith(".wav", Qt::CaseInsensitive)) return {};
    const auto field = fgd.field(cls, key);
    static const QStringList soundKeys{"noise", "noise1", "noise2", "noise3", "noise4", "sound"};
    if (!(cls.compare("ambient_generic", Qt::CaseInsensitive) == 0 && key.compare("message", Qt::CaseInsensitive) == 0) &&
        !soundKeys.contains(key, Qt::CaseInsensitive) && !(field && !field->ambiguous && field->type == "sound")) return {};
    value.replace('\\', '/');
    if (value.startsWith('*')) value.remove(0, 1); // Streaming sound marker.
    return value.startsWith("sound/", Qt::CaseInsensitive) ? value.mid(6) : value;
}
Result<bool> validateWave(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return Error{"asset.wav", file.errorString(), path};
    const Error invalid{"asset.wav", "WAV 的 RIFF/WAVE 文件头、音频格式或采样数据无效。", path};
    const auto header = file.read(12);
    if (header.size() != 12 || !header.startsWith("RIFF") || header.mid(8) != "WAVE") return invalid;
    const qint64 end = 8LL + qFromLittleEndian<quint32>(header.constData() + 4);
    if (end > file.size() || end < 12) return invalid;
    bool format = false, samples = false;
    quint16 frameBytes = 0;
    // Skip unknown RIFF chunks and their even-byte padding without loading audio into memory.
    while (file.pos() < end) {
        if (end - file.pos() < 8) return invalid;
        const auto chunk = file.read(8);
        if (chunk.size() != 8) return invalid;
        const auto length = qFromLittleEndian<quint32>(chunk.constData() + 4);
        const qint64 next = file.pos() + length + (length & 1u);
        if (next > end) return invalid;
        if (chunk.startsWith("fmt ")) {
            if (format || length < 16) return invalid;
            const auto fmt = file.read(qMin<quint32>(length, 18));
            if (fmt.size() != qMin<quint32>(length, 18) || length == 17) return invalid;
            const auto tag = qFromLittleEndian<quint16>(fmt.constData());
            const auto channels = qFromLittleEndian<quint16>(fmt.constData() + 2);
            const auto rate = qFromLittleEndian<quint32>(fmt.constData() + 4);
            const auto align = qFromLittleEndian<quint16>(fmt.constData() + 12);
            if (!tag || !channels || !rate || !align) return invalid;
            if (length >= 18 && 18u + qFromLittleEndian<quint16>(fmt.constData() + 16) > length) return invalid;
            if (tag == 1 || tag == 3) {
                const auto bits = qFromLittleEndian<quint16>(fmt.constData() + 14);
                const auto byteRate = qFromLittleEndian<quint32>(fmt.constData() + 8);
                if (!bits || channels * ((bits + 7u) / 8u) != align ||
                    quint64(rate) * align != byteRate) return invalid;
                frameBytes = align;
            }
            format = true;
        } else if (chunk.startsWith("data")) {
            if (!format || !length || (frameBytes && length % frameBytes)) return invalid;
            samples = true;
        }
        if (!file.seek(next)) return invalid;
    }
    if (!format || !samples) return invalid;
    return true;
}

QString resourceFile(const QString& root, const QString& name) {
    const QDir directory(root);
    const QFileInfo file(directory.filePath(name));
    if (!file.isFile() || !safe(QDir(directory.canonicalPath()).relativeFilePath(file.canonicalFilePath()))) return {};
    return file.absoluteFilePath();
}

Result<QStringList> resolveSky(const QString& name, const QStringList& roots) {
    static const QRegularExpression valid("^[a-zA-Z0-9_-]{1,64}$");
    if (!valid.match(name).hasMatch()) return Error{"asset.path", "无效的天空名称：" + name, "worldspawn.skyname"};
    QStringList faces;
    for (const auto suffix : {"rt", "lf", "bk", "ft", "up", "dn"})
        faces << "gfx/env/" + name + suffix + ".tga";
    auto missing = faces;
    for (const auto& root : roots) {
        QStringList paths, absent;
        for (const auto& face : faces) {
            const auto path = resourceFile(root, face);
            if (path.isEmpty()) absent << face;
            else paths << path;
        }
        if (absent.isEmpty()) {
            for (const auto& path : paths) {
                const auto decoded = validatePlacement(path);
                if (!decoded) return decoded.error();
            }
            return paths;
        }
        if (absent.size() < missing.size()) missing = absent;
    }
    return Error{"asset.missing", "需要同一资源目录中的六面天空贴图，缺少：" + missing.join(", "), "worldspawn.skyname"};
}
struct Builder {
    const FgdCatalog& fgd;
    explicit Builder(const FgdCatalog& catalog) : fgd(catalog) {}
    QHash<int, QString> entityProblems;
    Index out;
    QHash<QString, int> byPath, byRef;
    QHash<QString, QList<int>> logical;
    QHash<QString, QList<Candidate>> textures;
    QSet<int> expanded;
    QList<int> wads;
    qint64 budget = 2LL * 1024 * 1024 * 1024;
    int entriesSeen = 0;
    bool configuredWads = false;
    int file(const QString& path, const QString& name) {
        QFileInfo info(path);
        QString full = info.canonicalFilePath();
        if (full.isEmpty())
            full = info.absoluteFilePath();
        if (byPath.contains(full))
            return byPath[full];
        if (out.files.size() >= 50000)
            throw QString("Asset file limit exceeded");
        File asset{full, name, kind(name), {}, {}, info.size()};
        QFile f(full);
        if (!info.isFile() || !f.open(QIODevice::ReadOnly))
            asset.issue = "Unreadable file";
        else {
            if (asset.bytes > budget)
                throw QString("Asset scan exceeds 2 GiB");
            budget -= asset.bytes;
            QCryptographicHash hash(QCryptographicHash::Sha256);
            if (hash.addData(&f) && f.pos() == asset.bytes && f.size() == asset.bytes)
                asset.hash = QString::fromLatin1(hash.result().toHex());
            else
                asset.issue = "File changed or read failed";
        }
        int id = int(out.files.size());
        byPath[full] = id;
        out.files << asset;
        return id;
    }
    void listRoots(const Project& p) {
        QStringList dirs = p.assetRoots.isEmpty() ? QStringList{p.root} : p.assetRoots;
        for (const auto& root : dirs) {
            QFileInfo base(root);
            QString absolute = base.canonicalFilePath();
            if (!base.isDir() || absolute.isEmpty()) {
                out.warnings << "Missing search root: " + root;
                continue;
            }
            if (out.roots.contains(absolute))
                continue;
            out.roots << absolute;
            QStringList todo{absolute};
            QDir start(absolute);
            while (!todo.isEmpty()) {
                QDir d(todo.takeLast());
                QDirIterator it(d.path(), QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks);
                while (it.hasNext()) {
                    it.next();
                    if (++entriesSeen > 500000)
                        throw QString("Directory scan limit exceeded");
                    auto fi = it.fileInfo();
                    if (fi.isDir()) {
                        if (fi.fileName() != "build_qa" && fi.fileName() != "build_release" && !fi.isJunction())
                            todo << fi.absoluteFilePath();
                        continue;
                    }
                    auto t = kind(fi.fileName());
                    if (t != "MDL" && t != "SPR" && t != "WAD" && t != "WAV")
                        continue;
                    auto rel = start.relativeFilePath(fi.absoluteFilePath());
                    auto id = file(fi.absoluteFilePath(), rel);
                    auto& matches = logical[normalized(rel)];
                    if (!matches.contains(id))
                        matches << id;
                }
            }
        }
    }
    Candidate candidate(int id) {
        const auto& f = out.files[id];
        return {id, -1, f.hash, f.issue};
    }
    void add(const QString& stage, const QString& type, const QString& name, const QString& site,
             const QList<Candidate>& hits = {}, QString state = {}) {
        if (out.uses >= 300000)
            throw QString("Reference location limit exceeded");
        QString key = stage + QChar(0) + type + QChar(0) + normalized(name) + QChar(0) + state;
        // Sidecar identically named in different directories is a separate dependency.
        if (type == "Companion" && !hits.isEmpty())
            key += QString::number(hits.first().file);
        if (!byRef.contains(key)) {
            if (state.isEmpty()) {
                if (hits.isEmpty())
                    state = "Missing";
                else if (!hits.first().problem.isEmpty())
                    state = "Invalid";
                else {
                    state = "Resolved";
                    for (auto c : hits)
                        if (c.hash != hits.first().hash) {
                            state = "Conflict";
                            break;
                        }
                }
            }
            byRef[key] = int(out.references.size());
            out.references.append({stage, type, name, state, {}, hits});
        }
        out.references[byRef[key]].sites << site;
        ++out.uses;
    }
    void wad(int id) {
        if (wads.contains(id))
            return;
        wads << id;
        auto& f = out.files[id];
        auto a = wad::Archive::open(f.path);
        if (!a) {
            f.issue = a.error().message;
            out.warnings << f.path + " · " + f.issue;
            return;
        }
        if (a.value().sha256() != f.hash.toLatin1())
            throw QString("WAD changed during scan");
        const auto& entries = a.value().entries();
        for (int i = 0; i < entries.size(); ++i) {
            auto& e = entries[i];
            if (e.type != 0x43)
                continue;
            if (e.rangeValid) {
                budget -= e.diskSize;
                if (budget < 0)
                    throw QString("WAD member hash budget exceeded");
            }
            textures[normalized(e.name)].append(
                {id, i, QString::fromLatin1(a.value().entryHash(i)), e.problem});
        }
    }
    QList<Candidate> lookup(QString name) {
        QList<Candidate> hits;
        if (safe(name))
            for (int id : logical.value(normalized(name)))
                hits << candidate(id);
        return hits;
    }
    void soundRef(const QString& stage, const QString& cls, const QString& key, QString value,
                  const QString& site) {
        const auto soundName = soundReference(fgd, cls, key, value);
        if (soundName.isEmpty()) return;
        auto hits = lookup("sound/" + soundName);
        if (hits.isEmpty())
            hits = lookup(soundName);
        add(stage, "WAV", soundName, site, hits, safe(soundName) ? QString() : "Invalid");
    }
    void modelRef(QString stage, QString value, QString site, int modelCount = -1) {
        if (value.startsWith('*')) {
            static const QRegularExpression pattern("^\\*[0-9]+$");
            bool ok = false;
            int id = value.mid(1).toInt(&ok);
            add(stage, "Brush model", value, site, {},
                ok && pattern.match(value).hasMatch() && id >= 0 && (modelCount < 0 || id < modelCount)
                    ? "Internal"
                    : "Invalid");
            return;
        }
        auto t = kind(value);
        if (t != "MDL" && t != "SPR") {
            add(stage, "Model field", value, site, {}, "Unknown");
            return;
        }
        auto hits = lookup(value);
        if (!hits.isEmpty()) {
            const int id = hits.first().file;
            if (!expanded.contains(id)) {
                expanded.insert(id);
                auto f = out.files[id];
                if (t == "MDL") {
                    auto m = mdl::open(f.path);
                    if (!m)
                        out.files[id].issue = QFileInfo(m.error().location).fileName() + " · " + m.error().message;
                    else {
                        entityProblems.insert(id, entityModelProblem(m.value()));
                        if (m.value().sha256 != f.hash)
                            throw QString("MDL changed during scan");
                        for (const auto& name : m.value().companionNames) {
                            const auto sub = QFileInfo(f.path).dir().filePath(name);
                            QList<Candidate> candidates;
                            if (QFileInfo(sub).isFile() && !QFileInfo(sub).isSymLink() &&
                                !QFileInfo(sub).isJunction())
                                candidates << candidate(file(sub, name));
                            QString rel = QDir::cleanPath(QFileInfo(QDir::fromNativeSeparators(value)).path() +
                                                          "/" + name);
                            add("MDL", "Companion", rel, f.path + " → " + name, candidates);
                        }
                    }
                } else {
                    auto s = spr::open(f.path);
                    if (!s)
                        out.files[id].issue = s.error().message;
                    else if (s.value().sha256 != f.hash)
                        throw QString("SPR changed during scan");
                }
            }
            hits[0] = candidate(id);
            if (!entityProblems.value(id).isEmpty()) hits[0].problem = entityProblems.value(id);
        }
        add(stage, t, value, site, hits, safe(value) ? QString() : "Invalid");
    }
    void inputs(const Project& p) {
        configuredWads = !p.wads.isEmpty();
        for (auto path : p.wads) {
            if (!QFileInfo(path).isFile()) {
                add("Compile", "WAD", path, "project.wads", {}, "Missing");
                continue;
            }
            int id = file(path, leaf(path));
            wad(id);
            add("Compile", "WAD", path, "project.wads", {candidate(id)});
        }
        if (!p.rad.isEmpty()) {
            QList<Candidate> hits;
            if (QFileInfo(p.rad).isFile())
                hits << candidate(file(p.rad, leaf(p.rad)));
            add("Compile", "RAD", p.rad, "project.rad", hits);
        }
    }
    void declaredWads(const QString& stage, const QString& value, const QString& site) {
        for (const auto& declared : value.split(';', Qt::SkipEmptyParts)) {
            QList<Candidate> hits;
            auto name = leaf(declared.trimmed());
            for (int id : wads)
                if (leaf(out.files[id].path).compare(name, Qt::CaseInsensitive) == 0)
                    hits << candidate(id);
            if (hits.isEmpty()) {
                auto relative = declared.trimmed();
                auto match = lookup(safe(relative) ? relative : name);
                for (auto c : match) {
                    if (!configuredWads && hits.isEmpty())
                        wad(c.file);
                    hits << candidate(c.file);
                }
                if (configuredWads && !hits.isEmpty()) {
                    add(stage, "Declared WAD", declared, site, hits, "Unconfigured");
                    continue;
                }
            }
            add(stage, "Declared WAD", declared, site, hits);
        }
    }
    void map(const MapDocument& doc) {
        out.mapHash = doc.sha256();
        int i = 0;
        for (const auto& e : doc.entities()) {
            QString classname;
            for (const auto& field : e.pairs)
                if (doc.view(field.key) == "classname") {
                    classname = QString::fromLatin1(doc.view(field.value));
                    break;
                }
            int j = 0;
            for (const auto& field : e.pairs) {
                auto key = QString::fromLatin1(doc.view(field.key)),
                     value = QString::fromLatin1(doc.view(field.value));
                auto site = QString("entity %1 (%2) · pair %3 · byte %4")
                                .arg(i)
                                .arg(classname)
                                .arg(j++)
                                .arg(field.value.begin);
                if (assetField(fgd, classname, key) && !value.isEmpty())
                    modelRef("MAP", value, site);
                soundRef("MAP",classname,key,value,site);
                if (classname == "worldspawn" && key == "wad")
                    declaredWads("MAP", value, site);
            }
            ++i;
        }
        for (int entity = 0; entity < doc.entities().size(); ++entity) {
            int brush = 0;
            for (const auto& b : doc.entities()[entity].brushes) {
                int face = 0;
                for (const auto& f : b.faces) {
                    auto name = QString::fromLatin1(doc.view(f.texture));
                    add("MAP", "Texture", name,
                        QString("entity %1 · brush %2 · face %3 · byte %4")
                            .arg(entity)
                            .arg(brush)
                            .arg(face++)
                            .arg(f.texture.begin),
                        textures.value(normalized(name)));
                }
                ++brush;
            }
        }
        if (!doc.diagnostics().isEmpty())
            out.warnings << "MAP contains opaque or damaged regions; only parsed locations indexed";
    }
    void bsp(const Bsp& b) {
        out.bspHash = b.sha256;
        for (int i = 0; i < b.entityRecords.size(); ++i) {
            const auto& e = b.entityRecords[i];
            int j = 0;
            for (auto f : e.fields) {
                soundRef("BSP",e.classname,f.key,f.value,QString("entity %1 · pair %2").arg(i).arg(j));
                if (e.classname == "worldspawn" && f.key == "wad")
                    declaredWads("BSP", f.value, QString("entity %1 · pair %2").arg(i).arg(j));
                if (assetField(fgd, e.classname, f.key) && !f.value.isEmpty())
                    modelRef("BSP", f.value, QString("entity %1 (%2) · pair %3").arg(i).arg(e.classname).arg(j),
                             int(b.lumps[14].count));
                ++j;
            }
        }
        QSet<int> used;
        auto slot = [&](int s, QString site) {
            int tex = b.textureBySlot.value(s, -1);
            if (tex < 0) {
                const bool empty = s >= 0 && s < b.textureBySlot.size();
                add("BSP", "Texture slot", QString::number(s), site, {}, empty ? "Empty slot" : "Invalid");
                return;
            }
            const auto& t = b.textures[tex];
            add("BSP", "Texture", t.name, site,
                t.embedded ? QList<Candidate>{} : textures.value(normalized(t.name)),
                t.embedded ? "Embedded" : QString());
        };
        for (int i = 0; i < b.faceTextureSlots.size(); ++i) {
            int s = b.faceTextureSlots[i];
            used.insert(s);
            slot(s, QString("face %1 · texture slot %2").arg(i).arg(s));
        }
        for (int s = 0; s < b.textureBySlot.size(); ++s)
            if (!used.contains(s))
                slot(s, QString("texture slot %1 (unused)").arg(s));
    }
    Index finish() {
        QSet<int> ids;
        QSet<QString> hashes;
        for (const auto& r : out.references) {
            if (r.status == "Missing" || r.status == "Invalid" || r.status == "Unknown" ||
                r.status == "Empty slot")
                ++out.unresolved;
            if (r.candidates.isEmpty() || r.status == "Unconfigured" ||
                (r.stage == "BSP" && r.type == "Declared WAD"))
                continue;
            int id = r.candidates.first().file;
            const auto& f = out.files[id];
            if (!f.hash.isEmpty() && !ids.contains(id)) {
                ids.insert(id);
                out.selectedBytes += f.bytes;
                if (!hashes.contains(f.hash)) {
                    hashes.insert(f.hash);
                    out.contentBytes += f.bytes;
                }
            }
        }
        out.selectedFiles = int(ids.size());
        out.uniqueContents = int(hashes.size());
        return std::move(out);
    }
};
} // namespace
Result<bool> validatePlacement(const QString& path, QStringList* companions) {
    const auto type = kind(path);
    if (type == "WAV") return validateWave(path);
    if (type == "TGA" && readSkyFace(path).isNull())
        return Error{"asset.sky", "无效或不支持的天空 TGA 贴图：" + QFileInfo(path).fileName(), path};
    if (type == "MDL") {
        const auto model = mdl::open(path);
        if (!model) return model.error();
        const auto problem = entityModelProblem(model.value());
        if (!problem.isEmpty()) return Error{"asset.model", problem, path};
        if (companions) *companions = model.value().companionNames;
    } else if (type == "SPR") {
        const auto sprite = spr::open(path);
        if (!sprite) return sprite.error();
    } else if (type == "WAD") {
        const auto archive = wad::Archive::open(path);
        if (!archive) return archive.error();
        for (const auto& entry : archive.value().entries())
            if (!entry.rangeValid || (entry.type == 0x43 && !entry.previewable()))
                return Error{"asset.wad", entry.name + " · " + entry.problem, path};
    }
    return true;
}
Result<QStringList> mapSkyFiles(const MapDocument& map, const QStringList& roots) {
    for (const auto& entity : map.entities()) {
        QByteArrayView classname, sky;
        for (const auto& pair : entity.pairs) {
            if (map.view(pair.key) == "classname") classname = map.view(pair.value);
            else if (map.view(pair.key) == "skyname") sky = map.view(pair.value);
        }
        if (classname == "worldspawn" && !sky.isEmpty()) return resolveSky(QString::fromLatin1(sky), roots);
    }
    return QStringList{};
}

QList<Error> checkEntityResources(const MapDocument& map, const QStringList& roots, const FgdCatalog& fgd,
                                  QList<PackageResource>* package, const QStringList& priorReferences,
                                  const QString& pendingModelDirectory) {
    QList<Error> errors;
    QSet<QString> checked;
    QHash<QString, QString> selected;
    auto collect = [&](const QString& path, const QString& gamePath, const QString& location) {
        const auto id = gamePath.toCaseFolded();
        if (selected.contains(id)) {
            if (QFileInfo(selected.value(id)) != QFileInfo(path))
                errors.append(Error{"asset.conflict", "打包路径对应多个文件：" + gamePath, location});
            return;
        }
        const auto hash = hashFile(path);
        if (!hash) {
            errors.append(Error{"asset.invalid", "无法读取资源：" + gamePath, location});
            return;
        }
        selected.insert(id, path);
        package->append({path, gamePath, hash.value()});
    };
    const auto sky = mapSkyFiles(map, roots);
    if (!sky) errors.append(sky.error());
    else if (package)
        for (const auto& face : sky.value())
            collect(face, "gfx/env/" + QFileInfo(face).fileName(), "worldspawn.skyname");
    auto checkFile = [&](const QString& name, bool isSound, const QString& location) {
        const auto id = name.toCaseFolded();
        if (checked.contains(id)) return;
        checked.insert(id);
        QString resolved;
        QStringList candidates{name};
        if (isSound) candidates.append(name.mid(6)); // Also support a direct sound search directory.
        for (const auto& candidate : candidates) {
            for (const auto& root : roots) {
                resolved = resourceFile(root, candidate);
                if (!resolved.isEmpty()) break;
            }
            if (!resolved.isEmpty()) break;
        }
        if (resolved.isEmpty()) {
            if (!pendingModelDirectory.isEmpty() && name.startsWith(pendingModelDirectory, Qt::CaseInsensitive) &&
                name.endsWith(".mdl", Qt::CaseInsensitive)) return;
            errors.append(Error{"asset.missing", "在资源搜索目录中找不到 " + name, location});
            return;
        }
        QStringList companions;
        const auto valid = validatePlacement(resolved, &companions);
        if (!valid) {
            errors.append(Error{"asset.invalid", name + " · " + QFileInfo(valid.error().location).fileName() +
                                " · " + valid.error().message, location});
            return;
        }
        if (package) {
            collect(resolved, name, location);
            for (const auto& companion : companions) {
                const auto sibling = QFileInfo(resolved).dir().filePath(companion);
                const auto gamePath = QDir::cleanPath(QFileInfo(name).path() + "/" + companion);
                collect(sibling, gamePath, location);
            }
        }
    };
    for (qsizetype row = 0; row < map.entities().size(); ++row) {
        const auto& entity = map.entities()[row];
        QString cls;
        for (const auto& pair : entity.pairs)
            if (map.view(pair.key) == "classname") { cls = QString::fromLatin1(map.view(pair.value)); break; }
        for (const auto& pair : entity.pairs) {
            const QString key = QString::fromLatin1(map.view(pair.key));
            const auto raw = map.view(pair.value);
            QString value = raw.isValidUtf8() ? QString::fromUtf8(raw) : QString::fromLocal8Bit(raw);
            value.replace('\\', '/');
            const auto sound = soundReference(fgd, cls, key, value);
            if (sound.isEmpty() && (!assetField(fgd, cls, key) || (kind(value) != "MDL" && kind(value) != "SPR"))) continue;
            const auto reference = sound.isEmpty() ? value : sound;
            const auto location = QString("实体 %1 (%2).%3").arg(row).arg(cls, key);
            if (!safe(reference)) {
                errors.append(Error{"asset.path", "资源需要使用搜索目录内的相对路径：" + reference, location});
                continue;
            }
            const auto name = QDir::cleanPath(sound.isEmpty() ? value : "sound/" + sound);
            checkFile(name, !sound.isEmpty(), location);
        }
    }
    for (const auto& path : priorReferences)
        checkFile(path, kind(path) == "WAV", "续编快照");
    // A file can be both an explicit entity reference and a dependency of another model.
    if (package)
        for (auto& file : *package)
            file.modelCompanion = kind(file.gamePath) == "MDL" && !checked.contains(file.gamePath.toCaseFolded());
    return errors;
}
Result<Index> scan(const Project& p, const std::optional<MapDocument>& doc, QString buildId,
                   const FgdCatalog& fgd) {
    try {
        Builder b(fgd);
        b.out.mapPath = p.map;
        b.out.bspPath = p.bsp;
        b.out.buildId = std::move(buildId);
        b.listRoots(p);
        b.inputs(p);
        if (doc)
            b.map(*doc);
        else if (!p.map.isEmpty()) {
            auto m = MapDocument::read(p.map);
            if (m)
                b.map(m.value());
            else
                b.out.warnings << p.map + " · " + m.error().message;
        }
        if (!p.bsp.isEmpty()) {
            auto r = readBsp(p.bsp);
            if (r)
                b.bsp(r.value());
            else
                b.out.warnings << p.bsp + " · " + r.error().message;
        }
        return b.finish();
    } catch (const QString& msg) {
        return Error{"asset.index", msg, p.root};
    }
}
QJsonObject Index::json() const {
    QJsonArray disk, refs;
    for (auto& f : files)
        disk.append(QJsonObject{{"path", f.path},
                                {"name", f.logical},
                                {"type", f.type},
                                {"sha256", f.hash},
                                {"bytes", f.bytes},
                                {"issue", f.issue}});
    for (auto& r : references) {
        QJsonArray hits;
        for (auto& c : r.candidates)
            hits.append(
                QJsonObject{{"file", c.file}, {"member", c.member}, {"sha256", c.hash}, {"issue", c.problem}});
        refs.append(QJsonObject{{"stage", r.stage},
                                {"type", r.type},
                                {"name", r.name},
                                {"normalized_name", normalized(r.name)},
                                {"status", r.status},
                                {"locations", QJsonArray::fromStringList(r.sites)},
                                {"candidates", hits}});
    }
    return {{"schema", 1},
            {"runtime_coverage", "static references only; plugin and scripted loads unknown"},
            {"roots", QJsonArray::fromStringList(roots)},
            {"map", mapPath},
            {"map_sha256", mapHash},
            {"bsp", bspPath},
            {"bsp_sha256", bspHash},
            {"build_id", buildId},
            {"files", disk},
            {"references", refs},
            {"reference_count", uses},
            {"selected_files", selectedFiles},
            {"unique_contents", uniqueContents},
            {"disk_bytes", selectedBytes},
            {"unique_bytes", contentBytes},
            {"unresolved", unresolved},
            {"warnings", QJsonArray::fromStringList(warnings)}};
}
} // namespace gams::assets
