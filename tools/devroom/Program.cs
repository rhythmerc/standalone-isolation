// Makes the dev room, a level of its own, out of pieces of the levels of the player's own copy (docs/DEV_ROOM.md).
//   build <staging folder, with DATA/ENV/PRODUCTION/...> <room.txt> <name of the level>
using System; using System.Collections.Generic; using System.Diagnostics; using System.Globalization; using System.IO; using System.Linq; using System.Numerics;
using CathodeLib; using CATHODE; using CATHODE.Scripting; using CATHODE.Scripting.Internal;
CultureInfo.DefaultThreadCurrentCulture = CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
var lines = File.ReadAllLines(args[1]);
Directory.SetCurrentDirectory(args[0]);
var clock = Stopwatch.StartNew(); void Say(string s) => Console.WriteLine($"room: {clock.Elapsed.TotalSeconds,5:0.0} s: {s}");
var common = new Global("NONE");
common.Textures = new Textures("DATA/ENV/GLOBAL/WORLD/GLOBAL_TEXTURES.ALL.PAK"); common.Animations = new Animation(new PAK2("DATA/GLOBAL/ANIMATION.PAK"), false);
Level Open(string level) => new Level("DATA/ENV/PRODUCTION/" + level.ToUpper(), common);
var to = "DATA/ENV/PRODUCTION/" + args[2]; if (Directory.Exists(to)) Directory.Delete(to, true);
var room = Level.MakeNewLevelFrom(to, Open("frontend")); var root = room.Commands.EntryPoints[0];
Say("an empty level");

// ---- pieces of the game's levels: of one level after another, as each takes a gigabyte while it is open ----
string[] Words(string line) => line.Split('#')[0].Split((char[])null, StringSplitOptions.RemoveEmptyEntries);
bool IsPiece(string[] w) => w.Length > 6 && w[0] is not ("node" or "link" or "zone" or "label" or "tag");
int Which(string[] w) => w.Length > 7 && w[7].StartsWith("as:") ? int.Parse(w[7].Substring(3)) : -1;
var pieces = new Dictionary<(string, string), Composite>();
var setups = new Dictionary<(string, string, int), (List<Parameter>, List<(ShortGuid[], List<Parameter>)>)>(); // (what an "as:" has set there, and inside it)
List<Parameter> Copies(IEnumerable<Parameter> of) => of.Select(p => new Parameter(p.name, (ParameterData)p.content.Clone())).ToList();
void Bring(string level, List<string[]> wanted) {
    var l = Open(level); var porter = new CompositePorter(l, room) { OverwriteComposites = false, Recurse = true };
    foreach (var e in l.Commands.EntryPoints.Skip(1)) if (e != null) porter.DoNotDescendInto.Add(e.shortGUID); // (each level has these: what is carried from one to the next, and the pause menu)
    foreach (var w in wanted) {
        if (!pieces.ContainsKey((level, w[6]))) {
            var c = l.Commands.Entries.FirstOrDefault(x => x != null && ("\\" + x.name).EndsWith("\\" + w[6], StringComparison.OrdinalIgnoreCase)) ?? throw new Exception($"{level} has no {w[6]}");
            if (room.Commands.GetComposite(c.shortGUID) == null) porter.Port(c);
            pieces[(level, w[6])] = room.Commands.GetComposite(c.shortGUID);
        }
        int which = Which(w); if (which < 0 || setups.ContainsKey((level, w[6], which))) continue;
        var id = pieces[(level, w[6])].shortGUID;
        var (at, is_) = l.Commands.Entries.Where(c => c != null).SelectMany(c => c.functions.Where(e => e.function == id).Select(e => (c, e))).ElementAt(which);
        setups[(level, w[6], which)] = (Copies(is_.parameters), at.aliases.Where(a => a.alias.path.Length > 1 && a.alias.path[0] == is_.shortGUID).Select(a => (a.alias.path.ToArray(), Copies(a.parameters))).ToList());
    }
}
foreach (var g in lines.Select(Words).Where(IsPiece).GroupBy(w => w[5])) {
    Bring(g.Key, g.ToList()); GC.Collect(); GC.WaitForPendingFinalizers(); GC.Collect();
    Say($"from {g.Key}: {g.Count()} ({GC.GetTotalMemory(false) >> 20} MB)");
}
ShortGuid Name(string s) => s.Length == 8 && uint.TryParse(s, NumberStyles.HexNumber, null, out var v) ? new ShortGuid(v) : ShortGuidUtils.Generate(s);
ParameterData Value(string s) {
    if (s == "true" || s == "false") return new cBool(s == "true");
    if (s.StartsWith("enum:")) { var p = s.Split(':'); return new cEnum(Name(p[1]), int.Parse(p[2])); }
    if (s.StartsWith("text:")) return new cString(s.Substring(5));
    if (s.StartsWith("of:")) { var v = s.Substring(3).Split(',').Select(float.Parse).ToArray(); return new cVector3(new Vector3(v[0], v[1], v[2])); }
    if (s.StartsWith("at:")) { var v = s.Substring(3).Split(',').Select(float.Parse).ToArray(); return new cTransform(new Vector3(v[0], v[1], v[2]), new Vector3(0, v.Length > 3 ? v[3] : 0, 0)); }
    return int.TryParse(s, out var i) ? new cInteger(i) : float.TryParse(s, out var f) ? new cFloat(f) : throw new Exception("not a value: " + s);
}
// As the game has it somewhere in that level, with what it sets there and what it changes inside it; where it is, and which part of the story it is in, are ours.
var where = new[] { "position", "map_keyframe", "205fbd37", "MissionNumber" }.Select(Name).ToHashSet();
// (Each has a number made of what it is and which of them: so what the game makes of the numbers, by which some things are known to our runtime (terminal.c), stays
// as it is from one making of the room to the next, whatever else is put in or taken out.)
var had = new Dictionary<string, int>();
ShortGuid Number(string name) { had[name] = had.GetValueOrDefault(name) + 1; return ShortGuidUtils.Generate($"dev room: {name} {had[name]}"); }
FunctionEntity Put(string level, string name, Vector3 at, Vector3 turn, int which, IEnumerable<string> sets) {
    var f = root.AddFunction(new FunctionEntity(Number(name), pieces[(level, name)]));
    if (which >= 0) {
        var (own, inside) = setups[(level, name, which)];
        foreach (var p in Copies(own)) if (!where.Contains(p.name)) f.AddParameter(p.name, p.content);
        foreach (var (whose, sets_) in inside) {
            var path = whose.ToArray(); path[0] = f.shortGUID; var b = root.AddAlias(path);
            foreach (var p in Copies(sets_)) b.AddParameter(p.name, p.content);
        }
    }
    f.AddParameter("position", new cTransform(at, turn));
    foreach (var s in sets) Set(f, s);
    return f;
}
void Set(FunctionEntity f, string s) { // <setting>=<value>, or of something inside it: <its id>[/<its id>...].<setting>=<value>
    var i = s.IndexOf('='); var what = s.Substring(0, i).Split('.'); Entity e = f;
    if (what.Length > 1) {
        var path = what[0].Split('/').Select(Name).Prepend(f.shortGUID).ToArray();
        e = root.aliases.FirstOrDefault(a => a.alias.path.Where(x => x != ShortGuid.Invalid).SequenceEqual(path)) ?? root.AddAlias(path);
    }
    e.AddParameter(Name(what[^1]), Value(s.Substring(i + 1)));
}
var named = new Dictionary<string, FunctionEntity>(); int put = 0; FunctionEntity zone = null;
for (int n = 0; n < lines.Length; n++) {
    var w = Words(lines[n]); if (w.Length == 0) continue;
    try {
        if (w[0] == "link") { named[w[1]].AddParameterLink(Name(w[2]), named[w[3]], Name(w[4])); continue; } // link <who> <when> <whom> <what>
        if (w[0] == "label" || w[0] == "tag") continue; // (the viewer's: make.py)
        if (w[0] == "zone") { zone = named[w[1]]; continue; } // zone <who>: the pieces from here on are in it
        if (w[0] == "node") { // node <name> <kind> [setting=value]...
            var e = named[w[1]] = root.AddFunction(new FunctionEntity(Number(w[1]), Enum.Parse<FunctionType>(w[2])));
            foreach (var s in w.Skip(3)) Set(e, s);
            continue;
        }
        // <name or -> <x> <y> <z> <turn> <level> <piece> [as:<which of those the level has>] [setting=value]...
        int which = Which(w); var rest = w.Skip(which < 0 ? 7 : 8).ToList();
        var many = w[1].Split('*'); // <first>*<how many>*<step>, along x or z
        var alongZ = w[3].Split('*'); int count = many.Length > 1 ? int.Parse(many[1]) : alongZ.Length > 1 ? int.Parse(alongZ[1]) : 1;
        for (int k = 0; k < count; k++) {
            var at = new Vector3(float.Parse(many[0]) + (many.Length > 1 ? k * float.Parse(many[2]) : 0), float.Parse(w[2]), float.Parse(alongZ[0]) + (alongZ.Length > 1 ? k * float.Parse(alongZ[2]) : 0));
            var turn = w[4].Split(','); // about y, or about x, y and z
            var f = Put(w[5], w[6], at, turn.Length == 1 ? new Vector3(0, float.Parse(turn[0]), 0) : new Vector3(float.Parse(turn[0]), float.Parse(turn[1]), float.Parse(turn[2])), which, rest); put++;
            zone?.AddParameterLink("composites", f, "reference");
            if (w[0] != "-") named[w[0]] = f;
        }
    } catch (Exception e) { throw new Exception($"{Path.GetFileName(args[1])}, line {n + 1}: {e.Message}", e); }
}
Say($"{put} pieces");
var made = room.SaveInstanced(new(), null, null, null, null, null);
foreach (var s in made.BakeWarnings) Say(s);
Say("saved");
