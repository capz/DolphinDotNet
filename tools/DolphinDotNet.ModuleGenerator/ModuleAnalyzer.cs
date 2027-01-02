using System.Collections.Immutable;
using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.Diagnostics;
using Microsoft.CodeAnalysis.Operations;

namespace DolphinDotNet.ModuleGenerator;

[DiagnosticAnalyzer(LanguageNames.CSharp)]
public sealed class ModuleAnalyzer : DiagnosticAnalyzer
{
    private static readonly DiagnosticDescriptor DirectCall = new(
        "DNDREL003", "Call the generated owner", "{0}.{1} belongs to {2}.rel. Load {0}Module and call {1} on that owner.",
        "GameCube modules", DiagnosticSeverity.Error, true);
    private static readonly DiagnosticDescriptor OrphanExport = new(
        "DNDREL004", "Module declaration required", "Declare [RelocatableModule] on the class containing {0}",
        "GameCube modules", DiagnosticSeverity.Error, true);

    public override ImmutableArray<DiagnosticDescriptor> SupportedDiagnostics =>
        ImmutableArray.Create(DirectCall, OrphanExport);

    public override void Initialize(AnalysisContext context)
    {
        context.ConfigureGeneratedCodeAnalysis(GeneratedCodeAnalysisFlags.None);
        context.EnableConcurrentExecution();
        context.RegisterCompilationStartAction(start =>
        {
            if (start.Compilation.GetTypeByMetadataName(ModuleGenerator.ExportAttribute) == null) return;
            start.RegisterSymbolAction(symbol =>
            {
                var method = (IMethodSymbol)symbol.Symbol;
                if (ModuleGenerator.Attribute(method, ModuleGenerator.ExportAttribute) != null &&
                    ModuleGenerator.Attribute(method.ContainingType, ModuleGenerator.ModuleAttribute) == null)
                    symbol.ReportDiagnostic(Diagnostic.Create(OrphanExport, method.Locations[0], method.Name));
            }, SymbolKind.Method);
            start.RegisterOperationAction(operation =>
            {
                var method = operation.Operation is IInvocationOperation invocation
                    ? invocation.TargetMethod : ((IMethodReferenceOperation)operation.Operation).Method;
                if (ModuleGenerator.Attribute(method, ModuleGenerator.ExportAttribute) == null) return;
                operation.ReportDiagnostic(Diagnostic.Create(DirectCall, operation.Operation.Syntax.GetLocation(),
                    method.ContainingType.Name, method.Name, ModuleGenerator.Stem(method.ContainingType)));
            }, OperationKind.Invocation, OperationKind.MethodReference);
        });
    }
}
