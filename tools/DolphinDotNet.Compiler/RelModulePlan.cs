using System.Reflection.Metadata;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace DolphinDotNet.Compiler;

/// <summary>Partition one closed program. Only the bodies owned exclusively by
/// one REL can leave the host. Metadata and address-taken methods never move.</summary>
internal sealed class RelModulePlan
{
    internal sealed record Export(string Module, int Ordinal, MethodKey Method);
    private readonly Dictionary<MethodKey, Export> exports = new();
    private readonly Dictionary<MethodKey, Export> gates = new();
    private readonly Dictionary<MethodKey, string> owners = new();
    private readonly Dictionary<MethodKey, string> retained = new();
    private readonly SortedDictionary<string, StringBuilder> sources = new(StringComparer.Ordinal);

    internal IEnumerable<MethodKey> Roots => exports.Keys;
    internal bool Enabled => exports.Count != 0;
    internal StringBuilder? Body(MethodKey key) => owners.TryGetValue(key, out var owner) ? sources[owner] : null;
    internal Export? Gate(MethodKey key) => gates.GetValueOrDefault(key);

    private static BlobReader? Attribute(MetadataReader md, CustomAttributeHandleCollection attributes, string name)
    {
        foreach (var handle in attributes)
        {
            var a = md.GetCustomAttribute(handle);
            EntityHandle type = a.Constructor.Kind switch
            {
                HandleKind.MemberReference => md.GetMemberReference((MemberReferenceHandle)a.Constructor).Parent,
                HandleKind.MethodDefinition => md.GetMethodDefinition((MethodDefinitionHandle)a.Constructor).GetDeclaringType(),
                _ => default
            };
            if (MetadataLoader.ResolveTypeName(md, type) != "Dolphin.Modules." + name + "Attribute") continue;
            var blob = md.GetBlobReader(a.Value);
            if (blob.ReadUInt16() != 1) throw new InvalidDataException($"Malformed {name} attribute.");
            return blob;
        }
        return null;
    }

    internal static RelModulePlan Discover(CompilationModel model)
    {
        var result = new RelModulePlan();
        if (!model.Types.ContainsKey("Dolphin.Modules.RelocatableModuleAttribute")) return result;
        var methods = model.Methods.Values.Where(m => !m.Handle.IsNil && !m.Key.Signature.Contains("|g:"))
            .ToLookup(m => (m.AssemblyName, m.Handle));
        var pending = new List<(MethodKey Key, string Name, int Ordinal)>();
        foreach (var assembly in model.Assemblies.Values)
        {
            var md = assembly.Metadata;
            foreach (var typeHandle in md.TypeDefinitions)
            {
                var type = md.GetTypeDefinition(typeHandle);
                var declaration = Attribute(md, type.GetCustomAttributes(), "RelocatableModule");
                var name = declaration?.ReadSerializedString();
                if (declaration != null && (string.IsNullOrEmpty(name) ||
                    !Regex.IsMatch(name, @"\A[a-z0-9_-]+\z") || !result.sources.TryAdd(name, new StringBuilder())))
                    throw new InvalidDataException($"Duplicate or invalid module name '{name}'.");
                var exports = new List<MethodKey>();
                foreach (var h in type.GetMethods())
                {
                    var attrs = md.GetMethodDefinition(h).GetCustomAttributes();
                    if (Attribute(md, attrs, "ModuleGate") is { } gate)
                        pending.Add((methods[(assembly.Name,h)].Single().Key, gate.ReadSerializedString()!, gate.ReadInt32()));
                    if (Attribute(md, attrs, "ModuleExport") == null) continue;
                    var m = methods[(assembly.Name,h)].Single();
                    if (name == null || !m.IsStatic || m.IsVirtual || m.Abi == null || m.Abi.ReturnStorage is { Size: > 0 } ||
                        m.Abi.Parameters.Any(k => k is not (CilStackKind.I4 or CilStackKind.ObjectReference)) ||
                        m.Abi.Return is not (null or CilStackKind.I4 or CilStackKind.ObjectReference))
                        throw new NotSupportedException($"Invalid REL export signature: {m.Key}.");
                    exports.Add(m.Key);
                }
                if (name == null) continue;
                if (exports.Count == 0 || exports.DistinctBy(k => k.Name).Count() != exports.Count)
                    throw new InvalidDataException($"Module {name} needs uniquely named exports.");
                int ordinal = 0;
                foreach (var key in exports.OrderBy(k => k.Name, StringComparer.Ordinal))
                    result.exports.Add(key, new Export(name, ordinal++, key));
            }
        }
        var entries = result.exports.Values.ToDictionary(x => (x.Module, x.Ordinal));
        var seen = new HashSet<MethodKey>();
        foreach (var (key, name, ordinal) in pending)
        {
            if (!entries.TryGetValue((name, ordinal), out var export) || !seen.Add(export.Method) ||
                key.AssemblyName != export.Method.AssemblyName || key.TypeName != export.Method.TypeName + "Module" ||
                key.Name != export.Method.Name)
                throw new InvalidDataException($"Mismatched REL gate {key}. Rebuild the managed project with the matching SDK.");
            result.gates.Add(key, export);
        }
        if (result.exports.Keys.FirstOrDefault(k => !seen.Contains(k)) is { } missing)
            throw new InvalidDataException($"Missing generated gate for {missing}. Enable the DolphinDotNet module generator.");
        return result;
    }

    internal void Partition(IReadOnlyList<ValueIrMethod> methods, MethodKey entry, CompilationModel model)
    {
        if (!Enabled) return;
        var edges = new Dictionary<MethodKey, HashSet<MethodKey>>();
        var pinned = new Dictionary<MethodKey, string> { [entry] = "game entry point" };
        var moduleAssemblies = exports.Keys.Select(k => k.AssemblyName).ToHashSet();
        foreach (var method in methods)
        {
            var key = method.Key;
            var children = edges[key] = new();
            if (!moduleAssemblies.Contains(key.AssemblyName)) pinned[key] = "resident assembly";
            else if (gates.ContainsKey(key)) pinned[key] = "module gate";
            else if (model.Methods[key].IsVirtual) pinned[key] = "virtual dispatch";
            else if (key.Signature.Contains("|g:")) pinned[key] = "generic specialization";
            else if (key.Name is ".cctor" or "Equals" or "GetHashCode" or "CompareTo" or "ToString" or "MoveNext")
                pinned[key] = "runtime entry point";
            foreach (var op in method.Blocks.SelectMany(b => b.Instructions))
            {
                switch (op)
                {
                    case ValueIrLoadFunction fn:
                        if (exports.ContainsKey(fn.Target)) throw new InvalidDataException($"Cannot capture REL export {fn.Target}.");
                        if (IsHandleGate(fn.Target)) throw new InvalidDataException($"Cannot capture the SDK gate {fn.Target}.");
                        pinned[fn.Target] = "address taken";
                        break;
                    case ValueIrCall call:
                        if (IsHandleGate(call.Target) && !gates.ContainsKey(key))
                            throw new InvalidDataException($"{key} calls an SDK gate directly. Use the generated module owner.");
                        if (exports.TryGetValue(call.Target, out var export))
                        {
                            if (Gate(key) != export)
                                throw new InvalidDataException($"{key} calls {call.Target} directly. Use the generated module owner.");
                            break;
                        }
                        children.Add(call.Target);
                        if (call.ArrayFallback is { } fallback) children.Add(fallback);
                        break;
                    case ValueIrValueConstructor c: children.Add(c.Constructor); break;
                    case ValueIrNewObject o: children.Add(o.Constructor); break;
                }
            }
        }

        // First find module candidates, then root everything else (including
        // implicit runtime entry points) in the DOL and propagate residency.
        foreach (var name in sources.Keys)
        {
            var roots = exports.Values.Where(e => e.Module == name).Select(e => e.Method);
            foreach (var key in Closure(roots))
            {
                if (!owners.TryAdd(key, name)) pinned.TryAdd(key, "shared by multiple modules");
            }
        }
        foreach (var key in edges.Keys)
            if (!owners.ContainsKey(key)) pinned.TryAdd(key, "resident method");
        foreach (var key in Closure(pinned.Keys))
        {
            if (exports.ContainsKey(key)) throw new InvalidDataException($"Export {key} also requires resident execution.");
            if (owners.Remove(key)) retained[key] = pinned.GetValueOrDefault(key, "called by resident code");
        }
        foreach (var key in exports.Keys)
            if (!owners.ContainsKey(key)) throw new InvalidDataException($"Missing REL body for {key}.");

        static bool IsHandleGate(MethodKey method) =>
            method.TypeName == "Dolphin.Modules.ModuleHandle" && method.Name is "Enter" or "Leave";

        HashSet<MethodKey> Closure(IEnumerable<MethodKey> roots)
        {
            var found = new HashSet<MethodKey>();
            var work = new Stack<MethodKey>(roots);
            while (work.TryPop(out var k))
            {
                if (!edges.TryGetValue(k, out var children) || !found.Add(k)) continue;
                foreach (var child in children) work.Push(child);
            }
            return found;
        }
    }

    internal void Write(string directory, StringBuilder declarations)
    {
        var folder = Path.Combine(directory, "rel");
        Directory.CreateDirectory(folder);
        File.WriteAllText(Path.Combine(folder, "program.h"), declarations.ToString());
        var manifest = sources.Keys.Select((name, index) => new
        {
            name, id = index + 1,
            exports = exports.Values.Where(e => e.Module == name).OrderBy(e => e.Ordinal)
                .Select(e => ValueCBackend.Symbol(e.Method)).ToArray()
        }).ToArray();
        foreach (var (name, body) in sources)
            File.WriteAllText(Path.Combine(folder, name + ".c"),
                "#include \"program.h\"\nint _prolog(void) { return 1; }\nvoid _epilog(void) {}\n" + body);
        File.WriteAllText(Path.Combine(folder, "modules.json"), JsonSerializer.Serialize(manifest));
    }

    internal void Report(StringBuilder report)
    {
        foreach (var name in sources.Keys)
        {
            report.AppendLine($"REL modules/{name}.rel");
            foreach (var (key, owner) in owners.OrderBy(p => p.Key.ToString(), StringComparer.Ordinal))
                if (owner == name) report.AppendLine($"  {key}");
        }
        foreach (var (key, why) in retained.OrderBy(p => p.Key.ToString(), StringComparer.Ordinal))
            report.AppendLine($"DOL retains {key} ({why})");
    }
}
