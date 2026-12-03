using System.Globalization;
using System.Numerics;
using System.Text;
using System.Text.RegularExpressions;

// Convert editor brush geometry. Shader-space UVs use a nominal 128-pixel tile until a WAD is chosen.
internal static class QuakeText {
    const int Tile = 128, Steps = 4;
    const string Number = @"[+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?";
    static readonly Regex FaceTail = new(@"^(?<face>\s*\([^()\r\n]+\)\s*\([^()\r\n]+\)\s*\([^()\r\n]+\)\s*\S+" +
                                         @"\s+(?:(?:\[[^\]\r\n]+\]\s*){2}|(?:" +
                                             Number + @"\s+){2})(?:" + Number + @"\s+){2}" + Number +
                                             @")\s+[-+]?\d+\s+[-+]?\d+\s+" + Number + @"\s*(?://.*)?$",
                                         RegexOptions.CultureInvariant);
    static readonly Regex Start = new(@"(?m)^[ \t]*\{[ \t\r\n]*(?<kind>patchDef2|brushDef)[ \t\r\n]*\{");
    static readonly Regex Tokens = new(@"\G(?:\s+|//[^\n]*|/\*[\s\S]*?\*/|(?<token>[{}()]|[^\s{}()]+))");
    sealed class Reader(string text, int offset) {
        public int Position = offset;
        public string Next() {
            while (true) {
                var m = Tokens.Match(text, Position);
                if (!m.Success)
                    throw new InvalidDataException("Quake III 固体或曲面意外结束。");
                Position += m.Length;
                if (m.Groups["token"].Success)
                    return m.Groups["token"].Value;
            }
        }
        public void Need(string token) {
            if (Next() != token)
                throw new InvalidDataException("Quake III 结构缺少 " + token);
        }
        public float Num() {
            if (!float.TryParse(Next(), CultureInfo.InvariantCulture, out var n) || !float.IsFinite(n))
                throw new InvalidDataException("Quake III 坐标无效。");
            return n;
        }
        public Vector3 Vec() => new(Num(), Num(), Num());
        public Vector3 Triple() {
            Need("(");
            var p = Vec();
            Need(")");
            return p;
        }
    }
    static string Point(Vector3 p) => FormattableString.Invariant($"( {p.X:R} {p.Y:R} {p.Z:R} )");
    static string Axis(Vector3 a,
                       float shift) => FormattableString.Invariant($"[ {a.X:R} {a.Y:R} {a.Z:R} {shift:R} ]");
    static string Mapping(string shader, Vector3 u, float us, Vector3 v,
                          float vs) => $"{shader} {Axis(u,us)} {Axis(v,vs)} 0 1 1";
    static void Brush(Reader r, StringBuilder b) {
        b.AppendLine("{");
        for (var token = r.Next(); token != "}"; token = r.Next()) {
            if (token != "(")
                throw new InvalidDataException("brushDef 面缺少平面点。");
            var a = r.Vec();
            r.Need(")");
            var c = r.Triple();
            var d = r.Triple();
            r.Need("(");
            var m = r.Triple();
            var n = r.Triple();
            r.Need(")");
            var shader = r.Next();
            // The three optional surface flags follow the material.
            int saved = r.Position;
            var next = r.Next();
            r.Position = saved;
            if (next != "(" && next != "}") {
                r.Num();
                r.Num();
                r.Num();
            }
            var normal = Vector3.Normalize(Vector3.Cross(a - c, d - c));
            var az = MathF.Atan2(normal.Y, normal.X);
            var horiz = new Vector3(-MathF.Sin(az), MathF.Cos(az), 0);
            var down = Vector3.Cross(horiz, normal);
            b.AppendLine($"{Point(a)} {Point(c)} {Point(d)} " +
                         Mapping(shader, (m.X * horiz + m.Y * down) * Tile, m.Z * Tile,
                                 (n.X * horiz + n.Y * down) * Tile, n.Z * Tile));
        }
        b.AppendLine("}");
        r.Need("}");
    }
    record struct Sample(Vector3 P, Vector2 UV);
    static void Prism(StringBuilder b, Sample a, Sample c, Sample d, string texture) {
        var e = c.P - a.P;
        var f = d.P - a.P;
        var n = Vector3.Cross(e, f);
        var denom = n.LengthSquared();
        if (denom < 1e-9f)
            return;
        var normal = Vector3.Normalize(n);
        var du = (c.UV - a.UV) * Tile;
        var dv = (d.UV - a.UV) * Tile;
        Vector3 Gradient(float x, float y) => (Vector3.Cross(f, n) * x + Vector3.Cross(n, e) * y) / denom;
        var u = Gradient(du.X, dv.X);
        var v = Gradient(du.Y, dv.Y);
        var mapping =
            Mapping(texture, u, a.UV.X * Tile - Vector3.Dot(u, a.P), v, a.UV.Y * Tile - Vector3.Dot(v, a.P));
        var center = (a.P + c.P + d.P) / 3 - normal * .5f;
        void Side(Vector3 x, Vector3 y, Vector3 z, string material) {
            if (Vector3.Dot(Vector3.Cross(y - x, z - x), center - x) < 0)
                (y, z) = (z, y);
            b.AppendLine($"{Point(x)} {Point(y)} {Point(z)} {material}");
        }
        const string back = "NULL 0 0 0 1 1";
        b.AppendLine("{");
        Side(a.P, c.P, d.P, mapping);
        Side(a.P - normal, c.P - normal, d.P - normal, back);
        Side(a.P, c.P, c.P - normal, back);
        Side(c.P, d.P, d.P - normal, back);
        Side(d.P, a.P, a.P - normal, back);
        b.AppendLine("}");
    }
    static void Patch(Reader r, StringBuilder b, ref int triangles) {
        var texture = r.Next();
        r.Need("(");
        int Dimension() {
            float v = r.Num();
            if (v < 3 || v > 129 || v != (int)v || (int)v % 2 == 0)
                throw new InvalidDataException("曲面网格尺寸无效。");
            return (int)v;
        }
        int w = Dimension(), h = Dimension();
        r.Num();
        r.Num();
        r.Num();
        r.Need(")");
        triangles += ((w - 1) / 2) * ((h - 1) / 2) * Steps * Steps * 2;
        if (triangles > 32768)
            throw new InvalidDataException("曲面细分超过导入上限（32768 个三角形）。");
        var points = new Sample[w, h];
        r.Need("(");
        for (int x = 0; x < w; x++) {
            r.Need("(");
            for (int y = 0; y < h; y++) {
                r.Need("(");
                points[x, y] = new(r.Vec(), new(r.Num(), r.Num()));
                r.Need(")");
            }
            r.Need(")");
        }
        r.Need(")");
        r.Need("}");
        r.Need("}");
        for (int x = 0; x < w - 2; x += 2)
            for (int y = 0; y < h - 2; y += 2) {
                Sample Eval(float s, float t) {
                    var p = Vector3.Zero;
                    var uv = Vector2.Zero;
                    static float Weight(int i, float v) => i == 0   ? (1 - v) * (1 - v)
                                                           : i == 1 ? 2 * v * (1 - v)
                                                                    : v * v;
                    for (int i = 0; i < 3; i++)
                        for (int j = 0; j < 3; j++) {
                            var k = Weight(i, s) * Weight(j, t);
                            p += points[x + i, y + j].P * k;
                            uv += points[x + i, y + j].UV * k;
                        }
                    return new(p, uv);
                }
                for (int i = 0; i < Steps; i++)
                    for (int j = 0; j < Steps; j++) {
                        float s = (float)i / Steps, t = (float)j / Steps, k = 1f / Steps;
                        var a = Eval(s, t);
                        var c = Eval(s + k, t);
                        var d = Eval(s + k, t + k);
                        var e = Eval(s, t + k);
                        Prism(b, a, c, d, texture);
                        Prism(b, a, d, e, texture);
                    }
            }
    }
    public static string Convert(string text) {
        var b = new StringBuilder();
        int pos = 0, triangles = 0;
        for (var m = Start.Match(text); m.Success; m = Start.Match(text, pos)) {
            b.Append(text, pos, m.Index - pos);
            var r = new Reader(text, m.Index + m.Length);
            if (m.Groups["kind"].Value == "brushDef")
                Brush(r, b);
            else
                Patch(r, b, ref triangles);
            pos = r.Position;
        }
        b.Append(text, pos, text.Length - pos);
        var result = new StringBuilder();
        using var reader = new StringReader(b.ToString());
        while (reader.ReadLine() is {} line)
            result.AppendLine(FaceTail.Replace(line, "${face}"));
        return result.ToString();
    }
}
