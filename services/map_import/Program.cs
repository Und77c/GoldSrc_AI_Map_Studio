using System.Globalization;
using System.Text;
using System.Text.RegularExpressions;
using Sledge.Formats.Map.Formats;
using Sledge.Formats.Map.Objects;

CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
Console.OutputEncoding = new UTF8Encoding(false);
try {
    if (args.Length != 2) throw new InvalidDataException("需要输入地图和输出 MAP 路径。");
    using var input = File.OpenRead(args[0]);
    if (input.Length is 0 or > 134217728) throw new InvalidDataException("输入文件为空或超过 128 MiB。");
    var extension = System.IO.Path.GetExtension(args[0]).ToLowerInvariant();
    if (extension == ".map") {
        using var reader = new StreamReader(input, Encoding.Latin1, detectEncodingFromByteOrderMarks: false);
        var converted = QuakeText.Convert(reader.ReadToEnd());
        using var output = new FileStream(args[1], FileMode.CreateNew, FileAccess.Write);
        output.Write(Encoding.Latin1.GetBytes(converted));
        return 0;
    }
    IMapFormat format = extension switch {
        ".jmf" => new JackhammerJmfFormat(),
        ".rmf" => new WorldcraftRmfFormat(),
        ".vmf" => new HammerVmfFormat(),
        _ => throw new InvalidDataException("未知地图格式。")
    };
    if (extension == ".vmf") {
        using var reader = new StreamReader(input, Encoding.UTF8, true, 4096, true);
        var text = reader.ReadToEnd();
        ValidateVmf(text);
        input.Position = 0;
    }
    var map = format.Read(input);
    var objects = new Stack<MapObject>();
    objects.Push(map.Worldspawn);
    int solids = 0, entities = 0;
    while (objects.TryPop(out var obj)) {
        if (obj is Entity) entities++;
        if (obj is Solid solid) {
            if (solid.Meshes.Count != 0) throw new InvalidDataException("工程含曲面网格，无法无损转换为 GoldSrc 固体。");
            if (solid.Faces.Count < 4) throw new InvalidDataException("存在不足四个面的固体。");
            solids++;
        }
        foreach (var child in obj.Children) objects.Push(child);
    }
    if (map.Paths.Count > 0) throw new InvalidDataException("工程含编辑器路径对象。请先展开为路径实体后导入。");
    map.Worldspawn.Properties.Remove("mapversion"); // The Worldcraft writer emits its own version field.
    using (var output = new FileStream(args[1], FileMode.CreateNew, FileAccess.Write)) {
        new QuakeMapFormat().Write(output, map, "Worldcraft");
    }
    Console.WriteLine($"已导入 {entities} 个实体（含世界实体）、{solids} 个固体。");
    return 0;
} catch (Exception ex) {
    Console.Error.WriteLine("地图导入失败：" + ex.GetBaseException().Message);
    return 1;
}

static void ValidateVmf(string text)
{
    // Only VMF block names followed by an opening brace count. Comments and quoted values may contain braces.
    const string tokens = @"//[^\r\n]*|""(?:\\.|[^""\\])*""|[{}]|[^\s{}""]+";
    string previous = "";
    bool hasWorld = false;
    int depth = 0;
    foreach (Match token in Regex.Matches(text, tokens, RegexOptions.CultureInvariant)) {
        var value = token.Value;
        if (value.StartsWith("//", StringComparison.Ordinal)) continue;
        if (value == "{") {
            if (previous.Equals("dispinfo", StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("此 VMF 包含位移地形；请在源编辑器中将地形转换为固体后再导入。");
            if (depth == 0 && previous.Equals("world", StringComparison.OrdinalIgnoreCase)) hasWorld = true;
            ++depth;
        } else if (value == "}") {
            --depth;
            if (depth < 0) throw new InvalidDataException("VMF 的花括号不匹配。");
        }
        previous = value.Trim('"');
    }
    if (depth != 0 || !hasWorld) throw new InvalidDataException("VMF 缺少完整的 world 块。");
}
