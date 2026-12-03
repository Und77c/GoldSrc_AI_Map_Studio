#include "map_tools.h"
#include <QApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <iostream>
#include <string>

namespace {
using Object = QJsonObject;
using Array = QJsonArray;

Object textField(const QString& description) {
    return {{"type", "string"}, {"minLength", 1}, {"description", description}};
}
Object tool(const QString& name, const QString& description, Object fields, const QString& required) {
    return {{"name", name}, {"description", description},
            {"inputSchema", Object{{"type","object"},{"properties",fields},{"required",Array{required}},
                                   {"additionalProperties",false}}},
            {"annotations",Object{{"readOnlyHint",true},{"openWorldHint",false}}}};
}
const Array& tools() {
    static const Object mapFields{{"path", textField("Absolute local path to a saved MAP, RMF, JMF, VMF or ENT.")},
                                  {"asset_root", textField("Optional absolute directory of a resource package or game assets.")}};
    static const Array catalog{
        tool("inspect_map", "Inspect geometry, missing resources and WAD warnings. Reads the original package.", mapFields, "path"),
        tool("benchmark_preview", "Time the GAMS textured CPU renderer at four angles and two resolutions. This measures editor frame cost.", mapFields, "path"),
        tool("read_tutorials", "Find relevant local GoldSrc tutorial passages. Combine with inspect_map and benchmark_preview when advising.", {{"question",textField("Map-making or performance question, in Chinese or English.")}}, "question")
    };
    return catalog;
}
Object rpcError(int code, const QString& message) {
    return {{"error", Object{{"code",code},{"message",message}}}};
}
Object call(const Object& params) {
    const auto name = params["name"].toString();
    for (const auto& entry : tools()) {
        const auto descriptor = entry.toObject();
        if (descriptor["name"] != name) continue;
        const auto args = params["arguments"].toObject();
        const auto schema = descriptor["inputSchema"].toObject();
        const auto fields = schema["properties"].toObject();
        if (!params["arguments"].isObject() || !args.contains(schema["required"].toArray().first().toString()))
            return rpcError(-32602, "Missing required tool argument");
        for (auto it = args.begin(); it != args.end(); ++it)
            if (!fields.contains(it.key()) || !it.value().isString() || it.value().toString().trimmed().isEmpty())
                return rpcError(-32602, "Invalid tool argument: " + it.key());
        const auto run = name == "read_tutorials"
            ? gams::Result<Object>(gams::mcp::readings(args["question"].toString()))
            : gams::mcp::analyze(args["path"].toString(), args["asset_root"].toString(), name == "benchmark_preview");
        const Object data = run ? run.value() : Object{{"code",run.error().code},{"message",run.error().message},{"location",run.error().location}};
        const auto json = QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact));
        return {{"result",Object{{"content",Array{Object{{"type","text"},{"text",json}}}},{"isError",!run}}}};
    }
    return rpcError(-32602, "Unknown tool");
}

Object handle(const Object& request, bool& initialized) {
    const auto method = request["method"].toString();
    if (method == "ping") return {{"result", Object{}}};
    if (method == "initialize") {
        auto version = request["params"].toObject()["protocolVersion"].toString();
        const QStringList supported{"2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"};
        if (!supported.contains(version)) version = supported.first();
        initialized = true;
        return {{"result",Object{{"protocolVersion",version},{"capabilities",Object{{"tools",Object{}}}},
                                {"serverInfo",Object{{"name","gams-map-studio"},{"version","1.0.1"}}}}}};
    }
    if (!initialized) return rpcError(-32002, "Initialize first");
    if (method == "tools/list") return {{"result",Object{{"tools",tools()}}}};
    if (method == "tools/call") return call(request["params"].toObject());
    return rpcError(-32601, "Method not found");
}
}

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM","offscreen");
    QApplication app(argc,argv);
    bool initialized = false;
    std::string line;
    while (std::getline(std::cin,line)) {
        QJsonParseError parse;
        auto doc = QJsonDocument::fromJson(QByteArray::fromStdString(line), &parse);
        const auto req = doc.object();
        Object response;
        QJsonValue id = QJsonValue::Null;
        if (parse.error != QJsonParseError::NoError) response = rpcError(-32700, "Invalid JSON");
        else if (req["jsonrpc"] != "2.0" || !req["method"].isString() ||
                 (req.contains("id") && !req["id"].isString() && !req["id"].isDouble()))
            response = rpcError(-32600, "Invalid request");
        else {
            if (!req.contains("id")) continue;
            id = req["id"];
            response = handle(req, initialized);
        }
        response["jsonrpc"] = "2.0";
        response["id"] = id;
        std::cout << QJsonDocument(response).toJson(QJsonDocument::Compact).constData() << std::endl;
    }
}
