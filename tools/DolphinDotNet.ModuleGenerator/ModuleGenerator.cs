using System;
using System.Collections.Generic;
using System.Collections.Immutable;
using System.Linq;
using System.Text;
using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.CSharp;
using Microsoft.CodeAnalysis.CSharp.Syntax;
using Microsoft.CodeAnalysis.Text;

namespace DolphinDotNet.ModuleGenerator;

[Generator(LanguageNames.CSharp)]
public sealed class ModuleGenerator : IIncrementalGenerator
{
    internal const string ModuleAttribute = "Dolphin.Modules.RelocatableModuleAttribute";
    internal const string ExportAttribute = "Dolphin.Modules.ModuleExportAttribute";

    private static readonly DiagnosticDescriptor InvalidModule = new(
        "DNDREL001", "Invalid module declaration", "{0}", "GameCube modules", DiagnosticSeverity.Error, true);
    private static readonly DiagnosticDescriptor InvalidExport = new(
        "DNDREL002", "Invalid module export", "{0}", "GameCube modules", DiagnosticSeverity.Error, true);

    public void Initialize(IncrementalGeneratorInitializationContext context)
    {
        var modules = context.SyntaxProvider.ForAttributeWithMetadataName(ModuleAttribute,
            static (node, _) => node is TypeDeclarationSyntax,
            static (input, _) => (INamedTypeSymbol)input.TargetSymbol);
        context.RegisterSourceOutput(modules.Collect(), static (output, types) => Generate(output, types));
    }

    internal static AttributeData? Attribute(ISymbol symbol, string name) =>
        symbol.GetAttributes().FirstOrDefault(a => a.AttributeClass?.ToDisplayString() == name);

    internal static string? Stem(INamedTypeSymbol type)
    {
        var declaration = Attribute(type, ModuleAttribute);
        return declaration?.ConstructorArguments.Length == 1 ? declaration.ConstructorArguments[0].Value as string : null;
    }

    private static bool ValidStem(string? name) =>
        !string.IsNullOrEmpty(name) && name!.All(c => c is >= 'a' and <= 'z' or >= '0' and <= '9' or '-' or '_');

    private static void Generate(SourceProductionContext output, ImmutableArray<INamedTypeSymbol> types)
    {
        var seen = new HashSet<string>(StringComparer.Ordinal);
        foreach (var type in types)
        {
            output.CancellationToken.ThrowIfCancellationRequested();
            string? name = Stem(type);
            string owner = type.Name + "Module";
            string? problem = null;
            if (!type.IsStatic || type.IsGenericType || type.ContainingType != null || type.IsFileLocal ||
                type.DeclaredAccessibility is not (Accessibility.Public or Accessibility.Internal))
                problem = "Declare a top-level public or internal static class without type parameters.";
            else if (!ValidStem(name))
                problem = "Use a nonempty module file stem with lowercase ASCII letters, digits, hyphens or underscores.";
            else if (!seen.Add(name!))
                problem = $"Duplicate module file name '{name}.rel'. Choose a unique stem.";
            else if (type.ContainingNamespace.GetMembers(owner).Any())
                problem = $"The generated owner name '{owner}' is already in use.";
            if (problem != null)
            {
                output.ReportDiagnostic(Diagnostic.Create(InvalidModule, type.Locations.FirstOrDefault(), problem));
                continue;
            }

            // Overloads are rejected, so ordinal name order also gives a stable signature order.
            var exports = type.GetMembers().OfType<IMethodSymbol>()
                .Where(m => Attribute(m, ExportAttribute) != null)
                .OrderBy(m => m.Name, StringComparer.Ordinal).ToArray();
            if (exports.Length == 0)
            {
                output.ReportDiagnostic(Diagnostic.Create(InvalidModule, type.Locations.FirstOrDefault(),
                    $"Mark at least one method of {type.Name} with [ModuleExport]."));
                continue;
            }
            bool valid = true;
            foreach (var method in exports)
            {
                string? error = ExportError(method, owner);
                if (error == null) continue;
                valid = false;
                output.ReportDiagnostic(Diagnostic.Create(InvalidExport, method.Locations.FirstOrDefault(), error));
            }
            if (valid)
                output.AddSource(name + ".Module.g.cs", SourceText.From(Owner(type, owner, name!, exports), Encoding.UTF8));
        }
    }

    private static string? ExportError(IMethodSymbol method, string owner)
    {
        if (method.MethodKind != MethodKind.Ordinary || !method.IsStatic || method.IsGenericMethod ||
            method.IsAsync || method.IsExtern || method.IsPartialDefinition || method.IsVararg ||
            method.DeclaredAccessibility is not (Accessibility.Public or Accessibility.Internal))
            return "Export a synchronous public or internal static method without type parameters.";
        if (method.Name is "Load" or "Dispose" or "Info" or "__module" || method.Name == owner)
            return $"{method.Name} is reserved by the generated {owner} owner.";
        if (method.ContainingType.GetMembers(method.Name).OfType<IMethodSymbol>().Count() > 1)
            return $"Module export {method.Name} cannot be overloaded. Give each method a distinct name.";
        if (method.ReturnsByRef || method.ReturnsByRefReadonly || (!method.ReturnsVoid && !Supported(method.ReturnType)))
            return $"Return a simple value or a resident sealed data object from {method.Name}.";
        foreach (var parameter in method.Parameters)
            if (parameter.RefKind != RefKind.None || parameter.IsOptional || parameter.IsParams || !Supported(parameter.Type))
                return $"Pass '{parameter.Name}' as a required simple value or a resident sealed data object.";
        return null;
    }

    private static bool Supported(ITypeSymbol type)
    {
        if (type.SpecialType is SpecialType.System_Boolean or SpecialType.System_Int32 or
            SpecialType.System_UInt32 or SpecialType.System_String) return true;
        if (type is not INamedTypeSymbol named) return false;
        if (named.TypeKind == TypeKind.Enum)
            return named.EnumUnderlyingType?.SpecialType is SpecialType.System_Int32 or SpecialType.System_UInt32;
        return named.TypeKind == TypeKind.Class && named.IsSealed &&
            SafeFields(named, new HashSet<ITypeSymbol>(SymbolEqualityComparer.Default));
    }

    // Only the managed reference crosses the ABI. Its fields keep their ordinary
    // managed layout, including nullable values, arrays and 64-bit identifiers.
    private static bool SafeFields(ITypeSymbol type, HashSet<ITypeSymbol> seen)
    {
        if (!seen.Add(type)) return true;
        if (type.SpecialType is >= SpecialType.System_Boolean and <= SpecialType.System_UInt64 or
            SpecialType.System_Single or SpecialType.System_Double or SpecialType.System_String) return true;
        if (type is IArrayTypeSymbol array) return array.IsSZArray && SafeFields(array.ElementType, seen);
        if (type is not INamedTypeSymbol named || named.IsRefLikeType) return false;
        if (named.TypeKind == TypeKind.Enum) return true;
        if (named.OriginalDefinition.SpecialType == SpecialType.System_Nullable_T)
            return SafeFields(named.TypeArguments[0], seen);
        if (named.IsGenericType || named.TypeKind is not (TypeKind.Class or TypeKind.Struct) ||
            (named.TypeKind == TypeKind.Class && (!named.IsSealed || named.BaseType?.SpecialType != SpecialType.System_Object)) ||
            named.ContainingNamespace.ToDisplayString() == "Dolphin.Modules" ||
            named.ContainingNamespace.ToDisplayString() == "System.Threading.Tasks") return false;
        return named.GetMembers().OfType<IFieldSymbol>()
            .All(field => field.IsStatic || SafeFields(field.Type, seen));
    }

    private static string Visibility(ISymbol symbol) =>
        symbol.DeclaredAccessibility == Accessibility.Public ? "public" : "internal";
    private static readonly SymbolDisplayFormat Qualified = SymbolDisplayFormat.FullyQualifiedFormat
        .WithMiscellaneousOptions(SymbolDisplayFormat.FullyQualifiedFormat.MiscellaneousOptions |
            SymbolDisplayMiscellaneousOptions.IncludeNullableReferenceTypeModifier);
    private static string Escape(string name) =>
        SyntaxFacts.GetKeywordKind(name) == SyntaxKind.None ? name : "@" + name;

    private static string Owner(INamedTypeSymbol type, string owner, string name, IMethodSymbol[] exports)
    {
        var source = new StringBuilder("// <auto-generated/>\n#nullable enable\n");
        if (!type.ContainingNamespace.IsGlobalNamespace)
            source.AppendLine($"namespace {type.ContainingNamespace.ToDisplayString()};");
        source.AppendLine($"{Visibility(type)} sealed class {owner} : global::System.IDisposable");
        source.AppendLine("{");
        source.AppendLine("    private readonly global::Dolphin.Modules.ModuleHandle __module;");
        source.AppendLine($"    private {owner}() {{ __module = global::Dolphin.Modules.ModuleHandle.Load(\"{name}\"); }}");
        source.AppendLine($"    public static {owner} Load() => new {owner}();");
        source.AppendLine("    public global::Dolphin.Modules.ModuleInfo Info => __module.Info;");
        source.AppendLine("    public void Dispose() => __module.Dispose();");
        for (int ordinal = 0; ordinal < exports.Length; ordinal++)
        {
            var method = exports[ordinal];
            string args = string.Join(", ", method.Parameters.Select(p => Escape(p.Name)));
            string signature = string.Join(", ", method.Parameters.Select(p => p.Type.ToDisplayString(Qualified) + " " + Escape(p.Name)));
            string call = type.ToDisplayString(Qualified) + "." + Escape(method.Name) + "(" + args + ");";
            source.AppendLine($"    [global::Dolphin.Modules.ModuleGate(\"{name}\", {ordinal})]");
            source.AppendLine($"    {Visibility(method)} {method.ReturnType.ToDisplayString(Qualified)} {Escape(method.Name)}({signature})");
            source.AppendLine("    {");
            source.AppendLine($"        this.__module.Enter({ordinal});");
            source.AppendLine("        try { " + (method.ReturnsVoid ? "" : "return ") + call + " }");
            source.AppendLine("        finally { this.__module.Leave(); }");
            source.AppendLine("    }");
        }
        source.AppendLine("}");
        return source.ToString();
    }
}
