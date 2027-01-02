using System.Text;
namespace DolphinDotNet.Compiler;

internal static class ValueCBackend
{
    public static string EmitProgram(IReadOnlyList<ValueIrMethod> methods,MethodKey entry,CompilationModel model,DependencyGraph graph,
        IReadOnlyDictionary<MethodKey, IReadOnlyDictionary<int, ManagedSourceLocation>>? sourceLocations = null, bool telemetry=true,
        RelModulePlan? modules=null, string? bundleDirectory=null)
    {
        var b=new StringBuilder();b.AppendLine("#include <stdint.h>\n#include <math.h>\n#include <string.h>\n#include \"dnd_numeric.h\"\n#include \"dnd_managed.h\"\n#include \"dnd_console.h\"\n#include \"dnd_performance.h\"\n#include \"dnd_input.h\"\n#include \"dnd_graphics.h\"\n#include \"dnd_draw.h\"\n#include \"dnd_gx_raw.h\"\n#include \"dnd_storage.h\"\n#include \"dnd_text.h\"\n#include \"dnd_aram.h\"\n#include \"dnd_audio.h\"\n#include \"dnd_platform_player.h\"\n#include \"dnd_model.h\"");
        b.AppendLine("static inline float dnd_read_float(const void *p) {float v;memcpy(&v,p,4);return v;}\nstatic inline double dnd_read_double(const void *p) {double v;memcpy(&v,p,8);return v;}\nstatic inline uint64_t dnd_float_bits(double v,bool single) {if(single){float f=(float)v;uint32_t bits;memcpy(&bits,&f,4);return bits;}uint64_t bits;memcpy(&bits,&v,8);return bits;}\nstatic inline double dnd_float_value(uint64_t bits,bool single) {if(single){uint32_t b=(uint32_t)bits;return dnd_read_float(&b);}return dnd_read_double(&bits);}");
        b.AppendLine("static inline intptr_t dnd_read_pointer(const void *p) {intptr_t v;memcpy(&v,p,sizeof(v));return v;}\nstatic inline uint16_t dnd_read_u16(const void *p) {uint16_t v;memcpy(&v,p,2);return v;}\nstatic inline int32_t dnd_read_i32(const void *p) { int32_t v; memcpy(&v,p,sizeof(v)); return v; }\nstatic inline int64_t dnd_read_i64(const void *p) { int64_t v; memcpy(&v,p,sizeof(v)); return v; }");
        b.AppendLine("#include \"dnd_system_firmware.h\"");
        b.AppendLine("#include \"dnd_network.h\"\n#include \"dnd_platform_entropy.h\"\n#include \"dnd_async.h\"\n#include \"dnd_timing.h\"\n#include \"dnd_dol.h\"\n#include \"dnd_launch.h\"");
        // Translation units share the managed state owned by the DOL. Only
        // declarations and inline helpers are copied into the module header.
        var declarations = modules == null ? null : new StringBuilder(b.ToString());
        var linkage = modules == null ? "static " : "";
        b.AppendLine($"{linkage}DndManagedHeap *dnd_value_heap;");
        if (modules != null) b.AppendLine("#include \"dnd_rel.h\"");
        declarations?.AppendLine("extern DndManagedHeap *dnd_value_heap;");

        void Declare(string signature)
        {
            b.AppendLine(signature + ";");
            declarations?.AppendLine(signature + ";");
        }

        var schedulerPump=methods.SingleOrDefault(m=>m.Key.TypeName=="Dolphin.Threading.Tasks.Scheduler"&&m.Key.Name=="PumpContext");
        var automaticAsync=schedulerPump is not null;
        if(automaticAsync)
        {
            declarations?.AppendLine("void dnd_application_poll(void);");
            b.AppendLine($$"""
                /* One application safepoint per eligible block, even with LTO. */
                #if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 9
                __attribute__((noipa,unused))
                #elif defined(__GNUC__)
                __attribute__((noinline,unused))
                #endif
                {{linkage}}void dnd_application_poll(void) {
                    dnd_gc_poll();
                    dnd_async_poll();
                }
                """);
        }
        var usesGraphics=methods.Any(m=>m.Key.TypeName.StartsWith("Dolphin.Graphics.",StringComparison.Ordinal));
        var usesInput=methods.SelectMany(m=>m.Blocks).SelectMany(block=>block.Instructions)
            .Any(i=>i is ValueIrReadButtonsDown || i is ValueIrNativeStorage n && n.Operation.StartsWith("Input",StringComparison.Ordinal));
        var stringLiterals=methods.SelectMany(m=>m.Blocks).SelectMany(block=>block.Instructions).OfType<ValueIrLoadString>().Select(x=>x.Value).Distinct(StringComparer.Ordinal).OrderBy(x=>x,StringComparer.Ordinal).ToArray();
        var stringIds=stringLiterals.Select((value,index)=>(value,index)).ToDictionary(x=>x.value,x=>x.index,StringComparer.Ordinal);
        foreach(var literal in stringLiterals)
        {
            var id=stringIds[literal];var units=literal.Select(ch=>$"0x{(int)ch:x4}u").Concat(new[]{"0u"});
            var declaration = $"const struct {{ DndObject object; uint32_t length; uint16_t chars[{literal.Length+1}]; }} dnd_string_literal_{id}";
            declarations?.AppendLine($"extern {declaration};");
            b.AppendLine($"{linkage}{declaration} = {{ {{ &DND_TYPE_STRING, 0 }}, {literal.Length}u, {{ {string.Join(", ",units)} }} }};");
        }
        var compiledKeys=methods.Select(m=>m.Key).ToHashSet();
        var virtualMethods=methods.Where(m=>model.Methods.TryGetValue(m.Key,out var mm)&&mm.IsVirtual).ToArray();
        var functionTargets=methods.SelectMany(m=>m.Blocks).SelectMany(b=>b.Instructions).OfType<ValueIrLoadFunction>().Select(x=>x.Target).ToHashSet();
        var wrapperMethods=methods.Where(m=>model.Methods.TryGetValue(m.Key,out var mm)&& (mm.IsVirtual||functionTargets.Contains(m.Key)||m.Key.TypeName=="Dolphin.IO.FrameworkDisposal")).ToArray();
        foreach (var method in wrapperMethods)
        {
            var signature = $"intptr_t {WrapperSymbol(method.Key)}(intptr_t *args);";
            b.AppendLine(linkage + signature);
            declarations?.AppendLine(signature);
        }
        var interfaceTypes=graph.Types.Where(t=>model.Types.TryGetValue(t,out var tm)&&tm.IsInterface).OrderBy(x=>x).ToArray();
        foreach(var iface in graph.Types.Where(model.Types.ContainsKey).OrderBy(x=>x))Declare($"extern const DndType dnd_type_{Id(iface)}");
        foreach(var tn in graph.Types.OrderBy(x=>x))
        {
            var slots=VirtualSlots(tn,model,compiledKeys);
            if(slots.Count>0)b.AppendLine($"static const DndManagedMethod dnd_vtable_{Id(tn)}[] = {{ {string.Join(", ",slots.Select(s=>compiledKeys.Contains(s.Key)?WrapperSymbol(s.Key):"NULL"))} }};");
        }
        foreach(var tn in graph.Types.OrderBy(x=>x))
        {
            if(!model.Types.TryGetValue(tn,out var t))continue;
            var refs=model.Fields.Values.Where(f=>f.DeclaringType==tn&&!f.IsStatic).SelectMany(f=>f.IsReference?new[]{f.Offset}:(f.ReferenceOffsets??Array.Empty<int>()).Select(o=>f.Offset+o)).OrderBy(o=>o).ToArray();
            if(refs.Length>0)b.AppendLine($"static const uint32_t dnd_refs_{Id(tn)}[] = {{ {string.Join(", ",refs.Select(r=>$"sizeof(DndObject)+{BasePayloadSize(tn,model)}u+{r}u"))} }};");
            var parent=t.BaseType!=null&&graph.Types.Contains(t.BaseType)&&model.Types.ContainsKey(t.BaseType)?$"&dnd_type_{Id(t.BaseType)}":"&DND_TYPE_OBJECT";
            var totalSize=TotalInstanceSize(tn,model);
            var slots=VirtualSlots(tn,model,compiledKeys);
            var interfaces=InterfaceClosure(tn,model).Where(i=>graph.Types.Contains(i)&&model.Types.ContainsKey(i)).ToArray();
            if(interfaces.Length>0)b.AppendLine($"static const DndType *const dnd_interfaces_{Id(tn)}[] = {{ {string.Join(", ",interfaces.Select(i=>$"&dnd_type_{Id(i)}"))} }};");
            var interfaceMaps=new List<string>();
            foreach(var iface in interfaces)
            {
                var implementations=InterfaceImplementations(tn,iface,model,compiledKeys);
                if(implementations.Count==0)continue;
                var methodsName=$"dnd_imethods_{Id(tn)}_{Id(iface)}";
                b.AppendLine($"static const DndManagedMethod {methodsName}[] = {{ {string.Join(", ",implementations.Select(m=>WrapperSymbol(m.Key)))} }};");
                interfaceMaps.Add($"{{ &dnd_type_{Id(iface)}, {implementations.Count}u, {methodsName} }}");
            }
            if(interfaceMaps.Count>0)b.AppendLine($"static const DndInterfaceEntry dnd_imap_{Id(tn)}[] = {{ {string.Join(", ",interfaceMaps)} }};");
            b.AppendLine($"const DndType dnd_type_{Id(tn)} = {{\"{tn}\", {parent}, sizeof(DndObject)+{totalSize}u, {interfaces.Length}u, {(interfaces.Length>0?$"dnd_interfaces_{Id(tn)}":"NULL")}, {refs.Length}u, {(refs.Length>0?$"dnd_refs_{Id(tn)}":"NULL")}, 0, {slots.Count}u, {(slots.Count>0?$"dnd_vtable_{Id(tn)}":"NULL")}, {interfaceMaps.Count}u, {(interfaceMaps.Count>0?$"dnd_imap_{Id(tn)}":"NULL")}}};");
        }
        var staticFields=model.Fields.Values.Where(f=>f.IsStatic&&graph.Types.Contains(f.DeclaringType)).OrderBy(f=>f.DeclaringType).ThenBy(f=>f.Name).ToArray();
        foreach(var field in staticFields)
        {
            var storageType=field.Representation?.TypeName switch
            {
                "System.Single"=>"float", "System.Double"=>"double",
                "System.Int64" or "System.UInt64"=>"int64_t", _=>"intptr_t"
            };
            var declaration = field.StorageSize > 0
                ? $"_Alignas(8) uint8_t {StaticSymbol(field)}[{field.StorageSize}]"
                : $"{storageType} {StaticSymbol(field)}";
            b.AppendLine($"{linkage}{declaration} __attribute__((unused));");
            declarations?.AppendLine($"extern {declaration};");
        }
        var initializedTypes=graph.Types.Where(t=>TypeInitializer(t,model) is not null).OrderBy(t=>t).ToArray();
        foreach (var type in initializedTypes)
        {
            b.AppendLine($"static uint8_t dnd_cctor_state_{Id(type)};");
            b.AppendLine($"{linkage}void {EnsureSymbol(type)}(void);");
            declarations?.AppendLine($"void {EnsureSymbol(type)}(void);");
        }
        foreach (var m in methods) Declare($"{ReturnCType(m,model)} {Symbol(m.Key)}({Parameters(m,model)})");
        var helpers = ComparisonBindings.EmitHelpers(methods,model,graph) + "\n" + StringBindings.EmitHelpers(methods,model,graph);
        b.AppendLine(helpers);
        declarations?.AppendLine(helpers);
        var boundedLeaves=BoundedLeafAnalysis.Analyze(methods,model);
        foreach (var m in methods)
        {
            var output = modules?.Body(m.Key) ?? b;
            output.AppendLine(Emit(m,model,Symbol(m.Key),false,stringIds,automaticAsync,
                sourceLocations is not null ? sourceLocations[m.Key] : null,boundedLeaves.Contains(m.Key),telemetry,
                modules?.Gate(m.Key)));
        }
        modules?.Write(bundleDirectory!, declarations!);
        foreach(var type in initializedTypes)
        {
            var cctor=TypeInitializer(type,model)!;
            if(automaticAsync)
                b.AppendLine($"{linkage}void {EnsureSymbol(type)}(void) {{ if(dnd_cctor_state_{Id(type)}==2) return; if(dnd_cctor_state_{Id(type)}==1) return; dnd_cctor_state_{Id(type)}=1; dnd_async_enter_critical(); DndEhFrame guard; dnd_eh_push(&guard); if(setjmp(guard.environment)==0) {{ (void){Symbol(cctor.Key)}(); dnd_cctor_state_{Id(type)}=2; }} dnd_eh_pop(&guard); dnd_async_leave_critical(); if(dnd_exception_pending()) dnd_exception_rethrow(); }}");
            else
                b.AppendLine($"{linkage}void {EnsureSymbol(type)}(void) {{ if(dnd_cctor_state_{Id(type)}==2) return; if(dnd_cctor_state_{Id(type)}==1) return; dnd_cctor_state_{Id(type)}=1; (void){Symbol(cctor.Key)}(); dnd_cctor_state_{Id(type)}=2; }}");
        }
        foreach(var m in wrapperMethods)
        {
            var n=m.ParameterCount+(m.HasThis?1:0);
            var abi=model.Methods[m.Key].Abi;
            var wideReturn=abi?.Return is CilStackKind.I8 or CilStackKind.Float;
            b.Append($"{linkage}intptr_t {WrapperSymbol(m.Key)}(intptr_t *args) {{ (void)args; ");
            b.Append(wideReturn?$"*({(abi?.Return==CilStackKind.Float?"double":"int64_t")}*)args[{n}] = ":m.ReturnsValue?"return ":"(void)");
            b.Append($"{Symbol(m.Key)}({string.Join(", ",Enumerable.Range(0,n).Select(i=>i==0&&m.HasThis&&model.Types[m.Key.TypeName].IsValueType?"(args[0]+sizeof(DndObject))":i>=(m.HasThis?1:0)&&abi?.Parameters[i-(m.HasThis?1:0)] is CilStackKind.I8 or CilStackKind.Float?$"*({(abi.Parameters[i-(m.HasThis?1:0)]==CilStackKind.Float?"double":"int64_t")}*)args[{i}]":$"args[{i}]").Concat(ReturnSize(m.Key,model)>0?new[]{$"args[{n}]"}:Array.Empty<string>()))});");
            if(!m.ReturnsValue||wideReturn)b.Append(" return 0;");
            b.AppendLine(" }");
        }
        foreach(var group in methods.Where(m => modules?.Body(m.Key) == null).GroupBy(m=>(m.Key.TypeName,m.Key.Name)).Where(g=>g.Count()==1)){var m=group.Single();var alias=LegacySymbol(m.Key);if(alias==Symbol(m.Key))continue;b.Append($"{ReturnCType(m,model)} {alias}({Parameters(m,model)}) {{ return {Symbol(m.Key)}(");b.Append(string.Join(", ",Enumerable.Range(0,m.ParameterCount+(m.HasThis?1:0)).Select(i=>$"a{i}").Concat(ReturnSize(m.Key,model)>0?new[]{"dnd_ret"}:Array.Empty<string>())));b.AppendLine("); }");}
        var timingPump=methods.SingleOrDefault(m=>m.Key.TypeName=="Dolphin.Timing.TimingRuntime"&&m.Key.Name=="Pump");
        var timingStop=methods.SingleOrDefault(m=>m.Key.TypeName=="Dolphin.Timing.TimingRuntime"&&m.Key.Name=="Stop");
        if(automaticAsync)
        {
            var pending=methods.Single(m=>m.Key.TypeName=="Dolphin.Threading.Tasks.Scheduler"&&m.Key.Name=="Pending");
            var networkPump=methods.SingleOrDefault(m=>m.Key.TypeName=="Dolphin.Network.NetworkRuntime"&&m.Key.Name=="Pump");
            b.AppendLine("static int dnd_generated_async_dispatch(int context) { (void)dnd_managed_fp_enter();");
            if(TypeInitializer("Dolphin.Threading.Tasks.Scheduler",model) is not null)b.AppendLine($"  {EnsureSymbol("Dolphin.Threading.Tasks.Scheduler")}();");
            var servicePending=new List<string>();
            if(networkPump is not null)
            {
                var networkPending=methods.Single(m=>m.Key.TypeName=="Dolphin.Network.NetworkRuntime"&&m.Key.Name=="get_PendingOperations");
                if(TypeInitializer("Dolphin.Network.NetworkRuntime",model) is not null)b.AppendLine($"  {EnsureSymbol("Dolphin.Network.NetworkRuntime")}();");
                b.AppendLine($"  if(context==1) (void){Symbol(networkPump.Key)}(16,1);");
                servicePending.Add($"(int){Symbol(networkPending.Key)}()");
            }
            if(timingPump is not null)
            {
                var timingPending=methods.Single(m=>m.Key.TypeName=="Dolphin.Timing.TimingRuntime"&&m.Key.Name=="get_Pending");
                if(TypeInitializer("Dolphin.Timing.TimingRuntime",model) is not null)b.AppendLine($"  {EnsureSymbol("Dolphin.Timing.TimingRuntime")}();");
                b.AppendLine($"  (void){Symbol(timingPump.Key)}(context);");
                servicePending.Add($"(int){Symbol(timingPending.Key)}()");
            }
            b.AppendLine($"  (void){Symbol(schedulerPump!.Key)}(context,16);");
            b.AppendLine($"  return (int){Symbol(pending.Key)}(context)"+(servicePending.Count>0?$"+(context==1?({string.Join("+",servicePending)}):0)":"")+";");
            b.AppendLine("}");
        }
        var em=methods.Single(m=>m.Key==entry);
        b.AppendLine("intptr_t dnd_aot_entry(DndManagedHeap *heap) {");b.AppendLine("  uint64_t dnd_fp_state=dnd_managed_fp_enter(); dnd_value_heap=heap;");
        var staticRefs=staticFields.SelectMany(f=>f.IsReference?new[]{$"(DndObject**)&{StaticSymbol(f)}"}:(f.ReferenceOffsets??Array.Empty<int>()).Select(o=>$"(DndObject**)({StaticSymbol(f)}+{o})")).ToArray();
        if(staticRefs.Length>0){b.AppendLine($"  DndObject **static_slots[{staticRefs.Length}] = {{ {string.Join(", ",staticRefs)} }};");b.AppendLine($"  DndGcFrame static_frame; dnd_gc_frame_push(&static_frame, static_slots, {staticRefs.Length});");}
        if(automaticAsync)
        {
            b.AppendLine("  bool async_started=dnd_async_start(dnd_generated_async_dispatch);");
            b.AppendLine("  if(!async_started) {");
            if(staticRefs.Length>0)b.AppendLine("    dnd_gc_frame_pop(&static_frame);");
            b.AppendLine("    dnd_managed_fp_leave(dnd_fp_state); dnd_exception_throw(DND_EXCEPTION_ARGUMENT, \"Async service thread could not start.\"); return 1; }");
        }
        b.AppendLine("  volatile intptr_t result=1; DndEhFrame entry_guard;dnd_eh_push(&entry_guard);if(setjmp(entry_guard.environment)==0) {");
        b.Append($"  result = {Symbol(entry)}(");b.Append(string.Join(", ",Enumerable.Range(0,em.ParameterCount+(em.HasThis?1:0)).Select(i=>$"a{i}")));b.AppendLine("); } dnd_eh_pop(&entry_guard);");
        if(automaticAsync)b.AppendLine("  if(async_started) dnd_async_stop();\n  if(dnd_exception_pending()) result=1;");
        if(timingStop is not null)b.AppendLine($"  (void){Symbol(timingStop.Key)}();");
        if(usesGraphics)b.AppendLine("  dnd_device_shutdown();");
        if(usesInput)b.AppendLine("  dnd_input_shutdown();");
        if(staticRefs.Length>0)b.AppendLine("  dnd_gc_frame_pop(&static_frame);");b.AppendLine("  dnd_managed_fp_leave(dnd_fp_state); return result;");b.AppendLine("}");
        b.AppendLine("intptr_t dnd_value_aot_entry(DndManagedHeap *heap) { return dnd_aot_entry(heap); }");return b.ToString();
    }

    public static string Emit(ValueIrMethod method,CompilationModel model,string functionName="dnd_value_ir_test",bool includeHeader=true,IReadOnlyDictionary<string,int>? stringIds=null,bool automaticAsync=false,
        IReadOnlyDictionary<int, ManagedSourceLocation>? sourceLocations=null,bool? omitSafepoints=null,bool telemetry=true,
        RelModulePlan.Export? gate=null)
    {
        var b=new StringBuilder();
        var values=Collect(method).GroupBy(v=>v.Id).Select(g=>g.First()).OrderBy(v=>v.Id).ToArray();
        var boundedLeaf=sourceLocations is null&&(omitSafepoints??BoundedLeafAnalysis.CanOmitSafepoints(method,model));
        if(includeHeader)b.AppendLine("#include <stdint.h>\n#include <math.h>\n#include <string.h>");
        b.Append($"{ReturnCType(method,model)} {functionName}(");
        b.Append(Parameters(method,model,sourceLocations is not null));
        b.AppendLine(") {");
        // GCC may describe even volatile formal parameters using entry_value,
        // which requires historical register state. Debug targets use explicit
        // volatile local copies so their current DWARF locations are readable.
        if(sourceLocations is not null) {
            model.Methods.TryGetValue(method.Key,out var debugMethod);var abi=debugMethod?.Abi;
            for(var ai=0;ai<method.ParameterCount+(method.HasThis?1:0);ai++) {
                var pi=ai-(method.HasThis?1:0);
                var kind=pi>=0&&abi is not null&&pi<abi.Parameters.Count?abi.Parameters[pi]:CilStackKind.NativeInt;
                b.AppendLine($"  volatile {(pi>=0&&abi?.ParameterStorage is {} ps?ScalarCType(kind,ps[pi].ScalarSize,ps[pi].Unsigned):AbiCType(kind))} a{ai} = dnd_in_a{ai};");
            }
        }
        for(var ai=0;ai<method.ParameterCount+(method.HasThis?1:0);ai++)b.AppendLine($"  (void)a{ai};");
        // Struct arguments travel as addresses, but are private value copies in
        // the callee. ldarga must address the copy, never the ABI pointer slot.
        var argumentStorage=model.Methods.TryGetValue(method.Key,out var signatureMethod)
            ?signatureMethod.Abi?.ParameterStorage:null;
        string ArgumentName(int index) {
            int pi=index-(method.HasThis?1:0);
            return sourceLocations is null&&pi>=0&&pi<(argumentStorage?.Count??0)&&(argumentStorage![pi].Kind==CilStackKind.Float&&argumentStorage[pi].ScalarSize==4||argumentStorage[pi].Kind==CilStackKind.I4&&argumentStorage[pi].ScalarSize>0)?$"scalar_arg_{index}":$"a{index}";
        }
        for(var pi=0;pi<(argumentStorage?.Count??0);pi++)
        {
            var storage=argumentStorage![pi];
            if(sourceLocations is null&&(storage.Kind==CilStackKind.Float&&storage.ScalarSize==4||storage.Kind==CilStackKind.I4&&storage.ScalarSize>0)) {
                int index=pi+(method.HasThis?1:0);
                b.AppendLine($"  {(method.ExceptionRegions.Count>0?"volatile ":"")}{ScalarCType(storage.Kind,storage.ScalarSize,storage.Unsigned)} scalar_arg_{index}=({ScalarCType(storage.Kind,storage.ScalarSize,storage.Unsigned)})a{index}; (void)scalar_arg_{index};");
            }
            if(storage.Size==0)continue;
            var ai=pi+(method.HasThis?1:0);
            b.AppendLine($"  _Alignas(8) uint8_t arg_{ai}[{storage.Size}]; memcpy(arg_{ai}, (void*)a{ai}, {storage.Size}u); a{ai}=(intptr_t)arg_{ai};");
        }
        foreach(var region in method.ExceptionRegions.Where(r=>r.Kind==ValueIrExceptionRegionKind.Catch))
            b.AppendLine($"  volatile intptr_t dnd_caught_{region.HandlerOffset}=0;");
        // Pack only reference-valued SSA temporaries. Keep named debug locals,
        // struct interiors and incoming argument addresses in the indirect list.
        // Small frames cost less to register using the ordinary representation.
        var references=values.Where(v=>v.Kind==IrValueKind.ObjectReference).ToArray();
        bool compact=!boundedLeaf && sourceLocations is null && references.Length>=8;
        var qualifier=method.ExceptionRegions.Count>0?"volatile ":"";
        if(compact)
        {
            b.AppendLine($"  {qualifier}intptr_t gc_refs[{references.Length}] = {{0}};");
            // These are C lvalues, including for edge moves and last-use clears.
            for(int i=0;i<references.Length;i++)b.AppendLine($"#define v{references[i].Id} gc_refs[{i}]");
        }
        foreach(var v in values)
            if(!compact || v.Kind!=IrValueKind.ObjectReference)
                b.AppendLine($"  {qualifier}{ValueStorageCType(v.Kind)} v{v.Id} = 0; (void)v{v.Id};");
        foreach(var local in method.Locals){b.AppendLine(local.StorageSize>0?$"  _Alignas(8) uint8_t l{local.Index}[{local.StorageSize}] = {{0}};":$"  {(method.ExceptionRegions.Count>0 || sourceLocations is not null?"volatile ":"")}{(local.Kind is IrValueKind.R4 or IrValueKind.R8?ScalarCType(CilStackKind.Float,local.ScalarSize,local.Unsigned):local.Kind==IrValueKind.I4&&local.ScalarSize>0?ScalarCType(CilStackKind.I4,local.ScalarSize,local.Unsigned):CType(local.Kind))} l{local.Index} = 0;");b.AppendLine($"  (void)l{local.Index};");}
        var valueConstructors=method.Blocks.SelectMany(b=>b.Instructions).OfType<ValueIrValueConstructor>().ToArray();
        foreach(var v in valueConstructors)b.AppendLine($"  _Alignas(8) uint8_t value_{v.Result.Id}[{v.Size}] = {{0}};");
        var unboxedValues=method.Blocks.SelectMany(b=>b.Instructions).OfType<ValueIrUnboxAny>().Where(v=>v.Result.Kind==IrValueKind.ManagedPointer).ToArray();
        foreach(var v in unboxedValues)b.AppendLine($"  _Alignas(8) uint8_t unbox_{v.Result.Id}[{ValueTypeSize(v.TypeName,model)}] = {{0}};");
        var structCalls=method.Blocks.SelectMany(b=>b.Instructions).OfType<ValueIrCall>().Where(c=>c.Result is not null&&ReturnSize(c.Target,model)>0).ToArray();
        foreach(var c in structCalls)b.AppendLine($"  _Alignas(8) uint8_t ret_{c.Result!.Value.Id}[{ReturnSize(c.Target,model)}] = {{0}};");
        var leavePaths=method.Blocks.Where(x=>x.Terminator is ValueIrLeave)
            .Select((x,index)=>(Block:x,Leave:(ValueIrLeave)x.Terminator!,Id:index)).ToArray();
        if(leavePaths.Length>0 || method.Blocks.Any(x=>x.Terminator is ValueIrEndFinally))b.AppendLine("  volatile int32_t dnd_leave_id = -1; volatile int32_t dnd_leave_step = 0; (void)dnd_leave_id; (void)dnd_leave_step;");
        var roots=new List<string>();
        if(!compact)roots.AddRange(references.Select(v=>$"(DndObject**)&v{v.Id}"));
        roots.AddRange(method.Locals.Where(l=>l.Kind==IrValueKind.ObjectReference).Select(l=>$"(DndObject**)&l{l.Index}"));
        roots.AddRange(valueConstructors.SelectMany(v=>(v.References??Array.Empty<int>()).Select(o=>$"(DndObject**)(value_{v.Result.Id}+{o})")));
        roots.AddRange(unboxedValues.SelectMany(v=>model.Fields.Values.Where(f=>f.DeclaringType==v.TypeName&&!f.IsStatic).SelectMany(f=>f.IsReference?new[]{f.Offset}:(f.ReferenceOffsets??Array.Empty<int>()).Select(o=>f.Offset+o)).Select(o=>$"(DndObject**)(unbox_{v.Result.Id}+{o})")));
        roots.AddRange(structCalls.SelectMany(c=>(model.Methods[c.Target].Abi?.ReturnStorage?.ReferenceOffsets??Array.Empty<int>()).Select(o=>$"(DndObject**)(ret_{c.Result!.Value.Id}+{o})")));
        roots.AddRange(method.Locals.SelectMany(l=>(l.ReferenceOffsets??Array.Empty<int>()).Select(offset=>$"(DndObject**)(l{l.Index}+{offset})")));
        roots.AddRange(method.ExceptionRegions.Where(r=>r.Kind==ValueIrExceptionRegionKind.Catch).Select(r=>$"(DndObject**)&dnd_caught_{r.HandlerOffset}"));
        if(method.HasThis){
            if(model.Types.TryGetValue(method.Key.TypeName,out var receiverType)&&receiverType.IsValueType)
                roots.AddRange(model.Fields.Values.Where(f=>f.DeclaringType==method.Key.TypeName&&!f.IsStatic).SelectMany(f=>f.IsReference?new[]{f.Offset}:(f.ReferenceOffsets??Array.Empty<int>()).Select(o=>f.Offset+o)).Select(o=>$"(DndObject**)(a0+{o})"));
            else roots.Add("(DndObject**)&a0");
        }
        /* Incoming managed references must remain roots even before their first
           IL load. Callees can allocate while the argument is still live. */
        if(model.Methods.TryGetValue(method.Key,out var rootMethod) && rootMethod.Abi is { } rootAbi)
            for(var pi=0;pi<method.ParameterCount && pi<rootAbi.Parameters.Count;pi++)
                if(rootAbi.Parameters[pi]==CilStackKind.ObjectReference)
                    roots.Add($"(DndObject**)&a{pi+(method.HasThis?1:0)}");
        if(argumentStorage is not null)
            for(var pi=0;pi<argumentStorage.Count;pi++)
                foreach(var offset in argumentStorage[pi].ReferenceOffsets??Array.Empty<int>())
                    roots.Add($"(DndObject**)(arg_{pi+(method.HasThis?1:0)}+{offset})");
        if(boundedLeaf)roots.Clear();
        bool hasRoots=compact||roots.Count>0;
        if(roots.Count>0)
            b.AppendLine($"  DndObject **gc_slots[{roots.Count}] = {{ {string.Join(", ",roots)} }};");
        if(compact)
            b.AppendLine($"  DndGcFrame gc_frame; dnd_gc_frame_push_compact(&gc_frame, {(roots.Count>0?"gc_slots":"NULL")}, {roots.Count}, gc_refs, {references.Length});");
        else if(hasRoots)
            b.AppendLine($"  DndGcFrame gc_frame; dnd_gc_frame_push(&gc_frame, gc_slots, {roots.Count});");
        var deadReferences=hasRoots && sourceLocations is null
            ?ReferenceLiveness.Analyze(method):null;
        if(method.ExceptionRegions.Count>0)
        {
            b.AppendLine("  volatile int32_t dnd_eh_site = -1; volatile int32_t dnd_eh_unwind_finally_length = -1; volatile int dnd_eh_active = 1; DndEhFrame dnd_eh_frame; (void)dnd_eh_unwind_finally_length;");
            b.AppendLine("  dnd_eh_push(&dnd_eh_frame);");
            b.AppendLine("  if (setjmp(dnd_eh_frame.environment) != 0) {");
            foreach(var region in method.ExceptionRegions.OrderBy(r=>r.TryLength).ThenBy(r=>r.Kind==ValueIrExceptionRegionKind.Catch?0:1))
            {
                var handler=method.Blocks.FirstOrDefault(x=>x.CilOffset==region.HandlerOffset);
                if(handler is null)continue;
                if(region.Kind==ValueIrExceptionRegionKind.Finally)
                    b.AppendLine($"    if (dnd_eh_site >= {region.TryOffset} && dnd_eh_site < {region.TryOffset+region.TryLength} && dnd_eh_unwind_finally_length < {region.TryLength}) {{ dnd_eh_unwind_finally_length = {region.TryLength}; dnd_eh_push(&dnd_eh_frame); goto block_{handler.Id}; }}");
                else if(region.Kind==ValueIrExceptionRegionKind.Catch)
                {
                    var exceptionValue=handler.EntryStack.Values.FirstOrDefault();
                    var assign=handler.EntryStack.Values.Count>0?$"v{exceptionValue.Id} = (intptr_t)dnd_exception_object(); ":"";
                    var match=region.CatchType is null?"true":$"dnd_exception_matches({TypeExpr(region.CatchType)})";
                    b.AppendLine($"    if (dnd_eh_site >= {region.TryOffset} && dnd_eh_site < {region.TryOffset+region.TryLength} && {match}) {{ dnd_caught_{region.HandlerOffset}=(intptr_t)dnd_exception_object(); {assign}dnd_exception_begin_catch(); dnd_eh_site = {region.HandlerOffset}; dnd_eh_push(&dnd_eh_frame); goto block_{handler.Id}; }}");
                }
            }
            b.AppendLine("    if (dnd_eh_active) { dnd_eh_pop(&dnd_eh_frame); dnd_eh_active = 0; }");
            if(hasRoots)b.AppendLine("    dnd_gc_frame_pop(&gc_frame);");
            b.AppendLine("    dnd_exception_rethrow(); return 0;");
            b.AppendLine("  }");
        }
        if(method.Blocks.Count>0)b.AppendLine($"  goto block_{method.Blocks[0].Id};");
        foreach(var block in method.Blocks)
        {
            if (sourceLocations is not null) b.AppendLine("#line 1 \"generated_program.c\"");
            b.AppendLine($"block_{block.Id}:");
            // Keep every loop and potentially allocating/dispatching method
            // cooperative. Bounded primitive leaves cannot collect or yield.
            if(!boundedLeaf) {
                bool application=automaticAsync&&method.Key.AssemblyName!="DolphinDotNet.Core"&&method.Key.AssemblyName!="DolphinDotNet.GameCube";
                b.AppendLine(application?"  dnd_application_poll();":"  dnd_gc_poll();");
            }
            if(method.ExceptionRegions.Count>0)
            {
                var protectedHere=method.ExceptionRegions.Any(r=>block.CilOffset>=r.TryOffset&&block.CilOffset<r.TryOffset+r.TryLength);
                b.AppendLine(protectedHere?$"  if (!dnd_exception_pending()) dnd_eh_site = {block.CilOffset};":"  if (!dnd_exception_pending()) dnd_eh_site = -1;");
            }
            foreach(var i in block.Instructions)
            {
                if (sourceLocations is not null)
                    EmitLineDirective(b, sourceLocations, i.CilOffset);
                switch(i)
                {
                    case ValueIrConstant x:b.AppendLine($"  v{x.Result.Id} = {(x.Value==long.MinValue?"INT64_MIN":x.Result.Kind==IrValueKind.I8?$"INT64_C({x.Value})":x.Value.ToString(System.Globalization.CultureInfo.InvariantCulture))};");break;
                    case ValueIrLoadString x:b.AppendLine(stringIds is not null&&stringIds.TryGetValue(x.Value,out var sid)?$"  v{x.Result.Id} = (intptr_t)&dnd_string_literal_{sid};":$"  v{x.Result.Id} = (intptr_t)dnd_string_from_utf8(dnd_value_heap, \"{Escape(x.Value)}\");");break;
                    case ValueIrLoadArgument x:b.AppendLine($"  v{x.Result.Id} = {ArgumentName(x.Index)};");break;
                    case ValueIrLoadLocal x:b.AppendLine($"  v{x.Result.Id} = l{x.Index};");break;
                    case ValueIrStoreLocal x:b.AppendLine($"  l{x.Index} = v{x.Value.Id};");break;
                    case ValueIrStoreLocalStruct x:b.AppendLine($"  memcpy(l{x.Index}, (void*)v{x.SourceAddress.Id}, {x.Size}u);");break;
                    case ValueIrAddressOfLocal x:b.AppendLine($"  v{x.Result.Id} = (intptr_t)&l{x.Index};");break;
                    case ValueIrDataToken x:b.AppendLine($"  static const struct {{uint32_t size;uint8_t data[{x.Data.Length}];}} data_{x.Result.Id}={{ {x.Data.Length}u,{{ {string.Join(",",x.Data.Select(v=>v.ToString()))} }} }};v{x.Result.Id}=(intptr_t)&data_{x.Result.Id};");break;
                    case ValueIrInitializeArray x:b.AppendLine($"  {{ DndArray *a=(DndArray*)v{x.Array.Id};const uint32_t *size=(const uint32_t*)v{x.Data.Id};const uint8_t *data=(const uint8_t*)(size+1);if(dnd_require_object_fast((DndObject*)a)){{if(a->elements_are_references||a->element_size>8u||(size_t)a->element_size*a->length>*size)dnd_exception_throw(DND_EXCEPTION_ARGUMENT,\"Invalid array initializer.\");else for(uint32_t i=0;i<a->length;i++){{uint64_t scalar=0;for(uint32_t j=0;j<a->element_size;j++)scalar|=(uint64_t)data[(size_t)i*a->element_size+j]<<(8*j);(void)dnd_array_store_scalar(a,i,scalar,a->element_size);}} }} }}");break;
                    case ValueIrNativeStorage x:
                        // These internal notifications are emitted from ordinary Task and Timer
                        // methods. The scheduler itself does not consume them.
                        if(telemetry || x.Operation is not ("AsyncWaitSkipped" or "AsyncTimerLate"))
                            NativeStorageBindings.Emit(b,x);
                        break;
                    case ValueIrDefaultComparison x: b.AppendLine($"  v{x.Result.Id} = {ComparisonBindings.Expression(x,model)};");break;
                    case ValueIrNullableInit x:
                    {
                        var ct=x.ValueSize==8?"int64_t":"int32_t";
                        b.AppendLine($"  *(uint8_t*)v{x.Address.Id} = 1; {{ {ct} value=({ct})v{x.Value.Id}; memcpy((uint8_t*)v{x.Address.Id}+4,&value,sizeof(value)); }}");break;
                    }
                    case ValueIrNullableHasValue x:b.AppendLine($"  v{x.Result.Id} = *(uint8_t*)v{x.Address.Id} != 0;");break;
                    case ValueIrNullableGetValue x:
                    {
                        var ct=x.ValueSize==8?"int64_t":"int32_t";
                        if(x.ThrowIfEmpty)b.AppendLine($"  if(!*(uint8_t*)v{x.Address.Id}) dnd_exception_throw(DND_EXCEPTION_INVALID_OPERATION, \"Nullable object must have a value.\");");
                        b.AppendLine($"  v{x.Result.Id} = *(uint8_t*)v{x.Address.Id} ? {(x.ValueSize==8?"dnd_read_i64":"dnd_read_i32")}((uint8_t*)v{x.Address.Id}+4) : 0;");break;
                    }
                    case ValueIrAddressOfArgument x:
                    {
                        var pi=x.Index-(method.HasThis?1:0);
                        var aggregate=argumentStorage is not null&&pi>=0&&pi<argumentStorage.Count&&argumentStorage[pi].Size>0;
                        b.AppendLine(aggregate?$"  v{x.Result.Id} = {ArgumentName(x.Index)};":$"  v{x.Result.Id} = (intptr_t)&{ArgumentName(x.Index)};");break;
                    }
                    case ValueIrStoreArgument x:{
                        int pi=x.Index-(method.HasThis?1:0);
                        if(pi>=0&&pi<(argumentStorage?.Count??0)&&argumentStorage![pi].Size>0)
                            b.AppendLine($"  memmove(arg_{x.Index},(void*)v{x.Value.Id},{argumentStorage[pi].Size}u);a{x.Index}=(intptr_t)arg_{x.Index};");
                        else b.AppendLine($"  {ArgumentName(x.Index)} = v{x.Value.Id};");break;
                    }
                    case ValueIrLoadIndirect x:{var ct=x.Reference?"intptr_t":x.Result.Kind is IrValueKind.R4 or IrValueKind.R8?(x.Size==4?"float":"double"):x.Size==1?(x.Signed?"int8_t":"uint8_t"):x.Size==2?(x.Signed?"int16_t":"uint16_t"):x.Size==8?"int64_t":x.Signed?"int32_t":"uint32_t";b.AppendLine($"  {{ {ct} value; memcpy(&value,(void*)v{x.Address.Id},sizeof(value));v{x.Result.Id}=value; }}");break;}
                    case ValueIrStoreIndirect x:{var ct=x.Reference?"intptr_t":x.Value.Kind is IrValueKind.R4 or IrValueKind.R8?(x.Size==4?"float":"double"):x.Size==1?"int8_t":x.Size==2?"int16_t":x.Size==8?"int64_t":"int32_t";b.AppendLine($"  {{ {ct} value=({ct})v{x.Value.Id};memcpy((void*)v{x.Address.Id},&value,sizeof(value)); }}");break;}
                    case ValueIrInitObject x:b.AppendLine($"  memset((void*)v{x.Address.Id}, 0, {ValueTypeSize(x.TypeName,model)}u);");break;
                    case ValueIrCopyObject x:b.AppendLine($"  memcpy((void*)v{x.Destination.Id}, (void*)v{x.Source.Id}, {(x.Size>0?x.Size:ValueTypeSize(x.TypeName,model))}u);");break;
                    case ValueIrFloatConstant x:b.AppendLine(x.Single?$"  {{uint32_t bits=0x{unchecked((uint)x.Bits):x}u;float value;memcpy(&value,&bits,4);v{x.Result.Id}=value;}}":$"  {{uint64_t bits=UINT64_C(0x{unchecked((ulong)x.Bits):x});double value;memcpy(&value,&bits,8);v{x.Result.Id}=value;}}");break;
                    case ValueIrConvert x:var cast=x.Opcode switch {0x67=>"int8_t",0x68=>"int16_t",0x69=>"int32_t",0x6a=>"int64_t",0x6b=>"float",0x6c=>"double",0x6d=>"uint32_t",0x6e=>"uint64_t",0xd1=>"uint16_t",0xd2=>"uint8_t",_=>CType(x.Result.Kind)};b.AppendLine(x.Opcode==0x76?$"  v{x.Result.Id} = (double)({(x.Value.Kind==IrValueKind.I8?"uint64_t":"uint32_t")})v{x.Value.Id};":x.Value.Kind==IrValueKind.I4&&x.Opcode is 0x6a or 0x6e?$"  v{x.Result.Id} = ({cast})({(x.Opcode==0x6e?"uint32_t":"int32_t")})v{x.Value.Id};":$"  v{x.Result.Id} = ({cast})v{x.Value.Id};");break;
                    case ValueIrUnary x:b.AppendLine($"  v{x.Result.Id}={(x.Operation=="not"?"~":"-")}v{x.Value.Id};");break;
                    case ValueIrBinary x:
                    {
                        var unsigned = x.Operation.EndsWith(".un", StringComparison.Ordinal);
                        var op = Op(x.Operation);
                        if (x.Operation is "shl" or "shr" or "shr.un")
                        {
                            var wide=x.Left.Kind==IrValueKind.I8;
                            var native=x.Left.Kind==IrValueKind.NativeInt;
                            var utype=wide?"uint64_t":native?"uintptr_t":"uint32_t";
                            var stype=wide?"int64_t":native?"intptr_t":"int32_t";
                            var mask=wide?"63":native?"(sizeof(uintptr_t)*8-1)":"31";
                            var input=x.Operation=="shr"?stype:utype;
                            b.AppendLine($"  v{x.Result.Id} = ({stype})(({input})v{x.Left.Id} {op} ((uint32_t)v{x.Right.Id} & {mask}));");
                        }
                        else if(x.Result.Kind is IrValueKind.I4 or IrValueKind.I8&&x.Operation is "add" or "sub" or "mul")
                        {
                            var wide=x.Result.Kind==IrValueKind.I8;
                            var u=wide?"uint64_t":"uint32_t";var signedType=wide?"int64_t":"int32_t";
                            b.AppendLine($"  v{x.Result.Id} = ({signedType})(({u})v{x.Left.Id} {op} ({u})v{x.Right.Id});");
                        }
                        else if(x.Operation=="rem"&&(IsFloating(x.Left)||IsFloating(x.Right)))
                            b.AppendLine($"  v{x.Result.Id} = fmod(v{x.Left.Id},v{x.Right.Id});");
                        else if (unsigned && (op == "<" || op == ">") && (IsFloating(x.Left) || IsFloating(x.Right)))
                            b.AppendLine($"  v{x.Result.Id} = {FloatingComparison($"v{x.Left.Id}", $"v{x.Right.Id}", op, unsigned)};");
                        else
                        {
                            var unsignedType=x.Left.Kind==IrValueKind.I8?"uint64_t":x.Left.Kind==IrValueKind.I4?"uint32_t":"uintptr_t";
                            var left = unsigned ? $"({unsignedType})v{x.Left.Id}" : $"v{x.Left.Id}";
                            var right = unsigned ? $"({unsignedType})v{x.Right.Id}" : $"v{x.Right.Id}";
                            b.AppendLine($"  v{x.Result.Id} = {left} {op} {right};");
                        }
                        break;
                    }
                    case ValueIrObjectText x:b.AppendLine($"  v{x.Result.Id}=(intptr_t)dnd_generated_to_string((DndObject*)v{x.Object.Id},{(x.BaseCall?"true":"false")});");break;
                    case ValueIrObjectHash x:b.AppendLine($"  if(dnd_require_object_fast((DndObject*)v{x.Object.Id}))v{x.Result.Id}={(x.Identity?$"(int32_t)((uintptr_t)v{x.Object.Id}>>3)":$"dnd_comparison_object_hash((DndObject*)v{x.Object.Id})")};");break;
                    case ValueIrObjectEquals x:b.AppendLine($"  {(x.Instance?$"if(dnd_require_object_fast((DndObject*)v{x.Left.Id}))":"")}v{x.Result.Id}={(x.Identity?$"v{x.Left.Id}==v{x.Right.Id}":$"dnd_comparison_object_equal((DndObject*)v{x.Left.Id},(DndObject*)v{x.Right.Id},false)")};");break;
                    case ValueIrLoadFunction x:
                        if(x.Virtual&&x.Object is { } functionObject){var slot=VirtualSlot(x.Target,model);b.AppendLine($"  v{x.Result.Id} = (intptr_t)dnd_virtual_resolve((DndObject*)v{functionObject.Id}, {slot}u);");}
                        else b.AppendLine($"  v{x.Result.Id} = (intptr_t){WrapperSymbol(x.Target)};");
                        break;
                    case ValueIrNewDelegate x:b.AppendLine($"  v{x.Result.Id} = (intptr_t)dnd_managed_delegate_new(dnd_value_heap, (DndObject*)v{x.Target?.Id ?? -1}, (DndManagedMethod)v{x.Function.Id}, v{x.Target?.Id ?? -1} != 0);".Replace("v-1","0"));break;
                    case ValueIrDelegateInvoke x:
                    {
                        b.AppendLine("  {");
                        for(var ai=0;ai<x.Arguments.Count;ai++)if(x.Arguments[ai].Kind is IrValueKind.I8 or IrValueKind.R4 or IrValueKind.R8)b.AppendLine($"    {(x.Arguments[ai].Kind==IrValueKind.I8?"int64_t":"double")} delegate_wide_{ai}=v{x.Arguments[ai].Id};");
                        var wideDelegate=x.Result is {Kind:IrValueKind.I8 or IrValueKind.R4 or IrValueKind.R8};
                        if(wideDelegate)b.AppendLine($"    {(x.Result!.Value.Kind==IrValueKind.I8?"int64_t":"double")} delegate_result=0;");
                        var packed=x.Arguments.Select((a,i)=>a.Kind is IrValueKind.I8 or IrValueKind.R4 or IrValueKind.R8?$"(intptr_t)&delegate_wide_{i}":$"v{a.Id}").ToList();
                        if(wideDelegate)packed.Add("(intptr_t)&delegate_result");
                        b.AppendLine($"    intptr_t delegate_args[{Math.Max(1,packed.Count)}]={{ {string.Join(", ",packed)} }};");
                        var invoke=$"dnd_managed_delegate_invoke((DndDelegate*)v{x.Delegate.Id},delegate_args,{packed.Count}u)";
                        b.AppendLine(wideDelegate?$"    (void){invoke};v{x.Result!.Value.Id}=delegate_result; }}":x.Result is {} dr?$"    v{dr.Id}={invoke}; }}":$"    (void){invoke}; }}");
                        break;
                    }
                    case ValueIrCall x:
                    {
                        var returnSize=ReturnSize(x.Target,model);var args=string.Join(", ",x.Arguments.Select(a=>$"v{a.Id}").Concat(returnSize>0&&x.Result is {} sr?new[]{$"(intptr_t)ret_{sr.Id}"}:Array.Empty<string>()));
                        if(returnSize>0&&x.Result is {} rv)b.AppendLine($"  v{rv.Id}=(intptr_t)ret_{rv.Id};");
                        if(x.Interface||x.Virtual)
                        {
                            if(x.ArrayFallback is {} fallback)b.AppendLine($"  if(v{x.Arguments[0].Id}&&((DndObject*)v{x.Arguments[0].Id})->type==&DND_TYPE_ARRAY) {{ v{x.Result!.Value.Id}={Symbol(fallback)}(v{x.Arguments[0].Id}); }} else {{");
                            var resolution=x.Interface?$"dnd_interface_resolve((DndObject*)call_args[0], &dnd_type_{Id(x.Target.TypeName)}, {InterfaceSlot(x.Target,model)}u)":$"dnd_virtual_resolve((DndObject*)call_args[0], {VirtualSlot(x.Target,model)}u)";
                            EmitDispatch(b,x.Arguments,x.Result,resolution,returnSize>0&&x.Result is {} output?$"(intptr_t)ret_{output.Id}":null);
                            if(x.ArrayFallback is not null)b.AppendLine("  }");
                        }
                        else
                        {
                            var target = Symbol(x.Target);
                            if (gate != null && x.Target == gate.Method)
                            {
                                // The generated managed finally releases this exact gate
                                // on a normal return and on a managed exception alike.
                                var types = x.Arguments.Count == 0 ? "void" :
                                    string.Join(", ", Enumerable.Repeat("intptr_t", x.Arguments.Count));
                                target = $"((intptr_t (*)({types}))dnd_rel_active_export(\"{gate.Module}\", {gate.Ordinal}))";
                            }
                            b.AppendLine(x.Result is { } r?$"  v{r.Id} = {target}({args});":$"  (void){target}({args});");
                        }
                        break;
                    }
                    case ValueIrValueConstructor x:b.AppendLine($"  v{x.Result.Id}=(intptr_t)value_{x.Result.Id}; (void){Symbol(x.Constructor)}({string.Join(", ",new[]{$"v{x.Result.Id}"}.Concat(x.Arguments.Select(a=>$"v{a.Id}")))});");break;
                    case ValueIrAggregateElement x:b.AppendLine($"  v{x.Result.Id}=(intptr_t)dnd_array_element_address((DndArray*)v{x.Array.Id},(uint32_t)v{x.Index.Id});");break;
                    case ValueIrStoreAggregateElement x:b.AppendLine($"  {{ void *p=dnd_array_element_address((DndArray*)v{x.Array.Id},(uint32_t)v{x.Index.Id});if(p)memmove(p,(void*)v{x.Value.Id},{x.Size}u); }}");break;
                    case ValueIrNewObject x:{var args=string.Join(", ",new[]{$"(intptr_t)v{x.Result.Id}"}.Concat(x.Arguments.Select(a=>$"v{a.Id}")));if(HasTypeInitializer(x.TypeName,model))b.AppendLine($"  {EnsureSymbol(x.TypeName)}();");b.AppendLine($"  v{x.Result.Id} = (intptr_t)dnd_object_new(dnd_value_heap, &dnd_type_{Id(x.TypeName)});");b.AppendLine($"  (void){Symbol(x.Constructor)}({args});");break;}
                    case ValueIrNewException x:b.AppendLine($"  v{x.Result.Id} = (intptr_t)dnd_exception_new(dnd_value_heap, {TypeExpr(x.TypeName)}, {(x.Message is { } m?$"(DndString*)v{m.Id}":"NULL")});");break;
                    case ValueIrExceptionMessage x:b.AppendLine($"  v{x.Result.Id} = (intptr_t)dnd_exception_get_message((DndException*)v{x.Exception.Id});");break;
                    case ValueIrLoadField x:
                    {
                        var field=model.Fields[(x.TypeName,x.FieldName)];var ct=field.IsReference?"intptr_t":FieldCType(field);
                        var isValue=model.Types[x.TypeName].IsValueType;var address=$"((uint8_t*)v{x.Object.Id}+{(isValue?"0":"sizeof(DndObject)")}+{BasePayloadSize(x.TypeName,model)}+{field.Offset})";
                        var allowed=isValue?"true":$"dnd_require_object_fast((DndObject*)v{x.Object.Id})";
                        b.AppendLine(x.Address||field.StorageSize>0?$"  if({allowed})v{x.Result.Id}=(intptr_t){address};":$"  if({allowed}) {{ {ct} value;memcpy(&value,{address},sizeof(value));v{x.Result.Id}=value; }}");break;
                    }
                    case ValueIrStoreField x:
                    {
                        var field=model.Fields[(x.TypeName,x.FieldName)];var ct=field.IsReference?"intptr_t":FieldCType(field);
                        var isValue=model.Types[x.TypeName].IsValueType;var address=$"((uint8_t*)v{x.Object.Id}+{(isValue?"0":"sizeof(DndObject)")}+{BasePayloadSize(x.TypeName,model)}+{field.Offset})";
                        b.AppendLine(field.StorageSize>0?$"  if({(isValue?"true":$"dnd_require_object_fast((DndObject*)v{x.Object.Id})")}) memcpy({address},(void*)v{x.Value.Id},{field.StorageSize}u);":$"  if({(isValue?"true":$"dnd_require_object_fast((DndObject*)v{x.Object.Id})")}) {{ {ct} value=({ct})v{x.Value.Id};memcpy({address},&value,sizeof(value)); }}");break;
                    }
                    case ValueIrLoadStaticField x:{var field=model.Fields[(x.TypeName,x.FieldName)];if(HasTypeInitializer(x.TypeName,model))b.AppendLine($"  {EnsureSymbol(x.TypeName)}();");b.AppendLine($"  v{x.Result.Id} = {(x.Address||field.StorageSize>0?"(intptr_t)":"")}{(x.Address&&field.StorageSize==0?"&":"")}{StaticSymbol(field)};");break;}
                    case ValueIrStoreStaticField x:{var field=model.Fields[(x.TypeName,x.FieldName)];if(HasTypeInitializer(x.TypeName,model))b.AppendLine($"  {EnsureSymbol(x.TypeName)}();");b.AppendLine(field.StorageSize>0?$"  memcpy({StaticSymbol(field)},(void*)v{x.Value.Id},{field.StorageSize}u);":$"  {StaticSymbol(field)} = v{x.Value.Id};");break;}
                    case ValueIrTypeTest x:
                        if(x.ArrayShape is {} shape) {
                            var element=shape.Element;
                            if(element.TypeName is null)throw new NotSupportedException("Array cast requires an exact element type.");
                            b.AppendLine($"  v{x.Result.Id} = (intptr_t)dnd_array_type_test((DndObject*)v{x.Object.Id}, {shape.Rank}u, {(shape.Vector?"true":"false")}, {(element.IsReference?"sizeof(DndObject*)":$"{element.Size}u")}, {TypeExpr(element.TypeName)}, {(element.IsReference?"true":"false")}, {(x.ThrowOnFailure?"true":"false")});");
                        } else b.AppendLine($"  v{x.Result.Id} = (intptr_t){(x.ThrowOnFailure?"dnd_cast":"dnd_isinst")}((DndObject*)v{x.Object.Id}, {TypeExpr(x.TypeName)});");
                        break;
                    case ValueIrStringLength x:b.AppendLine($"  if(dnd_require_object_fast((DndObject*)v{x.String.Id})) v{x.Result.Id} = ((DndString*)v{x.String.Id})->length;");break;
                    case ValueIrPrimitiveToString x:
                    {
                        if(x.Provider is {} provider)b.AppendLine($"  if(!dnd_format_provider((DndObject*)v{provider.Id})) {{ dnd_exception_rethrow(); }}");
                        var raw=x.Nullable?$"(v{x.Value.Id}+4)":$"v{x.Value.Id}";
                        var pointer=x.Value.Kind==IrValueKind.ManagedPointer;
                        var unsigned=x.TypeName is "System.Byte" or "System.UInt16" or "System.UInt32" or "System.UInt64" or "System.Char" or "System.Boolean";
                        int width=x.TypeName is "System.Byte" or "System.SByte" or "System.Boolean"?8:x.TypeName is "System.Int16" or "System.UInt16" or "System.Char"?16:x.TypeName is "System.Int64" or "System.UInt64"?64:32;
                        var bits=x.Nullable&&width<32?$"dnd_read_i32((void*){raw})":pointer?width==8?$"*(uint8_t*){raw}":$"{(width==16?"dnd_read_u16":width==32?"dnd_read_i32":"dnd_read_i64")}((void*){raw})":raw;
                        var numeric=$"({(unsigned?"uint":"int")}{width}_t)({bits})";
                        var format=x.Format is {} f?$"(DndString*)v{f.Id}":"NULL";
                        var floating=pointer?$"{(x.TypeName=="System.Single"?"dnd_read_float":"dnd_read_double")}((void*){raw})":raw;
                        string expression=x.TypeName switch {
                            "System.Single" or "System.Double"=>$"dnd_format_float(dnd_value_heap,{floating},{(x.TypeName=="System.Single"?1:0)},{format})",
                            "System.Boolean"=>$"dnd_string_from_bool(dnd_value_heap,{numeric}!=0)",
                            "System.Char"=>$"dnd_string_from_char(dnd_value_heap,(uint16_t){numeric})",
                            _ when x.Format is not null=>$"dnd_format_integer(dnd_value_heap,(int64_t)({numeric}),{width*2+(unsigned?1:0)},{format})",
                            _ when unsigned=>$"dnd_string_from_u64(dnd_value_heap,(uint64_t)({numeric}))",
                            _=>$"dnd_string_from_i64(dnd_value_heap,(int64_t)({numeric}))"
                        };
                        if(x.Nullable)expression=$"(*(uint8_t*)v{x.Value.Id}?{expression}:dnd_string_from_utf8(dnd_value_heap,\"\"))";
                        b.AppendLine($"  v{x.Result.Id}=(intptr_t){expression};");break;
                    }
                    case ValueIrStringOperation x:
                    {
                        var a=x.Arguments;
                        var expression=x.Operation switch
                        {
                            "charAt"=>$"dnd_string_char_at((DndString*)v{a[0].Id}, (int32_t)v{a[1].Id})",
                            "StringNotEquals"=>$"!dnd_string_equals((DndString*)v{a[0].Id}, (DndString*)v{a[1].Id})",
                            "StringInstanceEquals"=>$"(dnd_require_object_fast((DndObject*)v{a[0].Id})&&dnd_string_equals((DndString*)v{a[0].Id},(DndString*)v{a[1].Id}))",
                            "StringEquals"=>$"dnd_string_equals((DndString*)v{a[0].Id}, (DndString*)v{a[1].Id})",
                            "StringStartsWith"=>$"dnd_string_starts_with((DndString*)v{a[0].Id}, (DndString*)v{a[1].Id})",
                            "StringEndsWith"=>$"dnd_string_ends_with((DndString*)v{a[0].Id}, (DndString*)v{a[1].Id})",
                            "StringContains"=>$"(dnd_string_index_of((DndString*)v{a[0].Id}, (DndString*)v{a[1].Id}) >= 0)",
                            "StringIndexOf"=>$"dnd_string_index_of((DndString*)v{a[0].Id}, (DndString*)v{a[1].Id})",
                            "StringConcat"=>$"(intptr_t)dnd_string_concat(dnd_value_heap, (DndString*)v{a[0].Id}, (DndString*)v{a[1].Id})",
                            "substring1"=>$"(intptr_t)dnd_string_substring_from(dnd_value_heap,(DndString*)v{a[0].Id},(int32_t)v{a[1].Id})",
                            "substring2"=>$"(intptr_t)dnd_string_substring(dnd_value_heap, (DndString*)v{a[0].Id}, (int32_t)v{a[1].Id}, (int32_t)v{a[2].Id})",
                            _=>throw new InvalidDataException($"Unsupported string operation {x.Operation}.")
                        };
                        b.AppendLine($"  v{x.Result.Id} = {expression};");break;
                    }
                    case ValueIrNullableGetValueOrDefault x:
                    {
                        var ct=x.ValueSize==8?"int64_t":"int32_t";
                        b.AppendLine($"  v{x.Result.Id} = *(uint8_t*)v{x.Address.Id} ? {(x.ValueSize==8?"dnd_read_i64":"dnd_read_i32")}((uint8_t*)v{x.Address.Id}+4) : ({ct})v{x.DefaultValue.Id};");break;
                    }
                    case ValueIrNullableEquals x:
                    {
                        var type=x.ValueSize==8?"&DND_TYPE_INT64":"&DND_TYPE_BOXED_INT32";var ct=x.ValueSize==8?"int64_t":"int32_t";
                        b.AppendLine($"  v{x.Result.Id} = !*(uint8_t*)v{x.Address.Id} ? (v{x.Other.Id}==0) : (v{x.Other.Id}!=0 && ((DndObject*)v{x.Other.Id})->type=={type} && {(x.ValueSize==8?"dnd_read_i64":"dnd_read_i32")}((uint8_t*)v{x.Address.Id}+4)==({ct})dnd_unbox_scalar((DndObject*)v{x.Other.Id},{type},{x.ValueSize}u));");break;
                    }
                    case ValueIrNullableHash x:
                    {
                        if(x.ValueSize==8)b.AppendLine($"  {{ uint64_t h=*(uint8_t*)v{x.Address.Id}?(uint64_t)dnd_read_i64((uint8_t*)v{x.Address.Id}+4):0; v{x.Result.Id}=(int32_t)(h^(h>>32)); }}");
                        else b.AppendLine($"  v{x.Result.Id} = *(uint8_t*)v{x.Address.Id} ? dnd_read_i32((uint8_t*)v{x.Address.Id}+4) : 0;");
                        break;
                    }
                    case ValueIrNewStruct x:{b.AppendLine($"  _Alignas(8) uint8_t struct_{x.Result.Id}[{x.Size}]={{0}}; v{x.Result.Id}=(intptr_t)struct_{x.Result.Id};");foreach(var f in x.Fields){var ct=f.Reference?"intptr_t":f.Size==8?"int64_t":f.Size==2?"int16_t":f.Size==1?"int8_t":"int32_t";b.AppendLine($"  {{ {ct} value=({ct})v{f.Value.Id}; memcpy(struct_{x.Result.Id}+{f.Offset},&value,sizeof(value)); }}");}break;}
                    case ValueIrStructStore x:{var ct=x.Reference?"intptr_t":x.Size==8?"int64_t":x.Size==2?"int16_t":x.Size==1?"int8_t":"int32_t";b.AppendLine($"  *({ct}*)((uint8_t*)v{x.Address.Id}+{x.Offset})=({ct})v{x.Value.Id};");break;}
                    case ValueIrStructLoad x:{var ct=x.Reference?"intptr_t":x.Size==8?"int64_t":x.Size==2?"int16_t":x.Size==1?"int8_t":"int32_t";b.AppendLine($"  v{x.Result.Id}=*({ct}*)((uint8_t*)v{x.Address.Id}+{x.Offset});");break;}
                    case ValueIrArraySegmentItem x:{var ct=x.Reference?"intptr_t":x.ElementSize==8?"int64_t":x.ElementSize==2?"int16_t":x.ElementSize==1?"int8_t":"int32_t";b.AppendLine($"  {{ DndArray *a=*(DndArray**)v{x.Address.Id}; int32_t base=*(int32_t*)((uint8_t*)v{x.Address.Id}+8); v{x.Result.Id}=*({ct}*)dnd_array_element_address(a,(uint32_t)(base+(int32_t)v{x.Index.Id})); }}");break;}
                    case ValueIrArraySegmentGetEnumerator x:b.AppendLine($"  _Alignas(8) uint8_t enum_{x.Result.Id}[24]={{0}}; DndArray *a=*(DndArray**)v{x.Segment.Id}; int32_t start=*(int32_t*)((uint8_t*)v{x.Segment.Id}+8); int32_t count=*(int32_t*)((uint8_t*)v{x.Segment.Id}+12); *(DndArray**)enum_{x.Result.Id}=a; *(int32_t*)(enum_{x.Result.Id}+8)=start; *(int32_t*)(enum_{x.Result.Id}+12)=start+count; *(int32_t*)(enum_{x.Result.Id}+16)=start-1; v{x.Result.Id}=(intptr_t)enum_{x.Result.Id};");break;
                    case ValueIrEnumeratorMoveNext x:b.AppendLine($"  {{ int32_t *cur=(int32_t*)((uint8_t*)v{x.Address.Id}+16); int32_t end=*(int32_t*)((uint8_t*)v{x.Address.Id}+12); if(*cur < end) (*cur)++; v{x.Result.Id}=*cur < end; }}");break;
                    case ValueIrEnumeratorCurrent x:{var ct=x.Reference?"intptr_t":x.ElementSize==8?"int64_t":x.ElementSize==2?"int16_t":x.ElementSize==1?"int8_t":"int32_t";b.AppendLine($"  {{ DndArray *a=*(DndArray**)v{x.Address.Id}; int32_t cur=*(int32_t*)((uint8_t*)v{x.Address.Id}+16); v{x.Result.Id}=*({ct}*)dnd_array_element_address(a,(uint32_t)cur); }}");break;}
                    case ValueIrBoxNullable x:
                    {
                        var type=x.ValueSize==8?"&DND_TYPE_INT64":"&DND_TYPE_BOXED_INT32";
                        b.AppendLine($"  v{x.Result.Id} = *(uint8_t*)v{x.Address.Id} ? (intptr_t)dnd_box_scalar(dnd_value_heap, {type}, (uint64_t){(x.ValueSize==8?"dnd_read_i64":"dnd_read_i32")}((uint8_t*)v{x.Address.Id}+4), {x.ValueSize}u) : 0;");
                        break;
                    }
                    case ValueIrBox x:
                        if(x.TypeName=="System.Int32")b.AppendLine($"  v{x.Result.Id} = (intptr_t)dnd_box_i32(dnd_value_heap, (int32_t)v{x.Value.Id});");
                        else if(x.TypeName is "System.Single" or "System.Double")b.AppendLine($"  v{x.Result.Id}=(intptr_t)dnd_box_scalar(dnd_value_heap,{TypeExpr(x.TypeName)},dnd_float_bits(v{x.Value.Id},{(x.TypeName=="System.Single"?"true":"false")}),{ValueTypeSize(x.TypeName,model)}u);");
                        else if(IsScalarBoxType(x.TypeName)||model.Types.TryGetValue(x.TypeName,out var enumType)&&enumType.BaseType=="System.Enum")b.AppendLine($"  v{x.Result.Id} = (intptr_t)dnd_box_scalar(dnd_value_heap, {TypeExpr(x.TypeName)}, (uint64_t)v{x.Value.Id}, {ValueTypeSize(x.TypeName,model)}u);");
                        else if(model.Types.TryGetValue(x.TypeName,out var bt)&&bt.IsValueType)b.AppendLine($"  v{x.Result.Id}=(intptr_t)dnd_object_new(dnd_value_heap,{TypeExpr(x.TypeName)});if(v{x.Result.Id})memcpy((uint8_t*)v{x.Result.Id}+sizeof(DndObject),(void*)v{x.Value.Id},{bt.InstanceSize}u);");
                        else throw new NotSupportedException($"Boxing {x.TypeName} is not implemented.");
                        break;
                    case ValueIrUnboxAny x:
                        if(x.TypeName=="System.Int32")b.AppendLine($"  v{x.Result.Id} = dnd_unbox_i32((DndObject*)v{x.Object.Id});");
                        else if(x.TypeName is "System.Single" or "System.Double")b.AppendLine($"  v{x.Result.Id}=dnd_float_value(dnd_unbox_scalar((DndObject*)v{x.Object.Id},{TypeExpr(x.TypeName)},{ValueTypeSize(x.TypeName,model)}u),{(x.TypeName=="System.Single"?"true":"false")});");
                        else if(IsScalarBoxType(x.TypeName)||model.Types.TryGetValue(x.TypeName,out var enumType)&&enumType.BaseType=="System.Enum")b.AppendLine($"  v{x.Result.Id} = ({(x.TypeName=="System.SByte"?"int8_t":x.TypeName=="System.Int16"?"int16_t":CType(x.Result.Kind))})dnd_unbox_scalar((DndObject*)v{x.Object.Id}, {TypeExpr(x.TypeName)}, {ValueTypeSize(x.TypeName,model)}u);");
                        else if(model.Types.TryGetValue(x.TypeName,out var unboxedType)&&unboxedType.IsValueType)b.AppendLine($"  (void)dnd_unbox_value((DndObject*)v{x.Object.Id},{TypeExpr(x.TypeName)},unbox_{x.Result.Id},{unboxedType.InstanceSize}u);v{x.Result.Id}=(intptr_t)unbox_{x.Result.Id};");
                        else throw new NotSupportedException($"Unboxing {x.TypeName} is not implemented.");
                        break;
                    case ValueIrNewShapedArray x:{var rep=x.Shape.Element;b.AppendLine($"  {{ int32_t dimensions[{x.Arguments.Count}]={{{string.Join(",",x.Arguments.Select(a=>$"(int32_t)v{a.Id}"))}}}; v{x.Result.Id}=(intptr_t)dnd_managed_array_new_shaped(dnd_value_heap,{x.Shape.Rank}u,dimensions,{(x.Arguments.Count==x.Shape.Rank?"false":"true")},{(rep.IsReference?"sizeof(DndObject*)":$"{rep.Size}u")},{(rep.TypeName is {} t?TypeExpr(t):rep.IsReference?"&DND_TYPE_OBJECT":"NULL")},{(rep.IsReference?"true":"false")}); }}");break;}
                    case ValueIrShapedArrayStoreReference x:b.AppendLine($"  {{ int32_t indices[{x.Indices.Count}]={{{string.Join(",",x.Indices.Select(a=>$"(int32_t)v{a.Id}"))}}}; (void)dnd_array_shaped_store_ref((DndArray*)v{x.Array.Id},{x.Indices.Count}u,indices,(DndObject*)v{x.Value.Id}); }}");break;
                    case ValueIrShapedArrayAddress x:b.AppendLine($"  {{ int32_t indices[{x.Indices.Count}]={{{string.Join(",",x.Indices.Select(a=>$"(int32_t)v{a.Id}"))}}}; v{x.Result.Id}=(intptr_t){(x.ExactElementType is null?"dnd_array_shaped_at":"dnd_array_shaped_reference_address")}((DndArray*)v{x.Array.Id},{x.Indices.Count}u,indices{(x.ExactElementType is {} elementType?","+TypeExpr(elementType):"")}); }}");break;
                    case ValueIrNewArray x:b.AppendLine($"  v{x.Result.Id} = (intptr_t)dnd_managed_array_new_typed(dnd_value_heap, (uint32_t)v{x.Length.Id}, {(x.ElementsAreReferences?"sizeof(DndObject*)":$"{x.ElementSize}u")}, {(x.ElementType=="$generic"?(x.ElementsAreReferences?"&DND_TYPE_OBJECT":"NULL"):TypeExpr(x.ElementType))}, {(x.ElementsAreReferences?"true":"false")});");break;
                    case ValueIrArrayElementAddress x:b.AppendLine($"  v{x.Result.Id} = (intptr_t)dnd_array_element_address((DndArray*)v{x.Array.Id}, (uint32_t)v{x.Index.Id});");break;
                    case ValueIrArrayLength x:b.AppendLine($"  v{x.Result.Id} = dnd_array_length_fast((DndArray*)v{x.Array.Id});");break;
                    case ValueIrArrayOperation x:
                    {
                        var a=x.Arguments;
                        if(x.InterfaceTarget is not null)
                            b.AppendLine($"  if(v{a[0].Id} && ((DndObject*)v{a[0].Id})->type==&DND_TYPE_ARRAY) {{");
                        switch(x.Operation)
                        {
                            case "ArrayClone": b.AppendLine($"  v{x.Result.Value.Id} = (intptr_t)dnd_array_clone(dnd_value_heap, (DndArray*)v{a[0].Id});"); break;
                            case "ArrayLength": b.AppendLine($"  v{x.Result.Value.Id} = dnd_array_length_fast((DndArray*)v{a[0].Id});"); break;
                            case "ArrayLongLength": b.AppendLine($"  v{x.Result.Value.Id} = dnd_array_long_length((DndArray*)v{a[0].Id});"); break;
                            case "ArrayRank": b.AppendLine($"  v{x.Result.Value.Id}=dnd_array_rank((DndArray*)v{a[0].Id});"); break;
                            case "ArrayGetLength": b.AppendLine($"  v{x.Result.Value.Id} = dnd_array_get_length((DndArray*)v{a[0].Id}, (int32_t)v{a[1].Id});"); break;
                            case "ArrayGetLowerBound": b.AppendLine($"  v{x.Result.Value.Id} = dnd_array_get_lower_bound((DndArray*)v{a[0].Id}, (int32_t)v{a[1].Id});"); break;
                            case "ArrayGetUpperBound": b.AppendLine($"  v{x.Result.Value.Id} = dnd_array_get_upper_bound((DndArray*)v{a[0].Id}, (int32_t)v{a[1].Id});"); break;
                            case "ArrayClear": b.AppendLine($"  (void)dnd_array_clear((DndArray*)v{a[0].Id}, (int32_t)v{a[1].Id}, (int32_t)v{a[2].Id});"); break;
                            case "ArrayCopy":
                                if(a.Count==3)b.AppendLine($"  (void)dnd_array_copy((DndArray*)v{a[0].Id}, 0, (DndArray*)v{a[1].Id}, 0, (int32_t)v{a[2].Id});");
                                else b.AppendLine($"  (void)dnd_array_copy((DndArray*)v{a[0].Id}, (int32_t)v{a[1].Id}, (DndArray*)v{a[2].Id}, (int32_t)v{a[3].Id}, (int32_t)v{a[4].Id});");
                                break;
                            case "ArrayInterfaceCount": b.AppendLine($"  v{x.Result.Value.Id} = dnd_array_length_fast((DndArray*)v{a[0].Id});"); break;
                            case "ArrayInterfaceIsReadOnly": b.AppendLine($"  v{x.Result.Value.Id} = 1;"); break;
                            case "ArrayInterfaceItemGet":
                                b.AppendLine(x.Reference?$"  v{x.Result.Value.Id} = (intptr_t)dnd_array_load_ref((DndArray*)v{a[0].Id}, (uint32_t)v{a[1].Id});":$"  v{x.Result.Value.Id} = ({CType(x.Result.Value.Kind)})dnd_array_load_scalar((DndArray*)v{a[0].Id}, (uint32_t)v{a[1].Id}, {x.ElementSize}u, false);"); break;
                            case "ArrayInterfaceItemSet":
                                b.AppendLine(x.Reference?$"  (void)dnd_array_store_ref((DndArray*)v{a[0].Id}, (uint32_t)v{a[1].Id}, (DndObject*)v{a[2].Id});":$"  (void)dnd_array_store_scalar((DndArray*)v{a[0].Id}, (uint32_t)v{a[1].Id}, (uint64_t)v{a[2].Id}, {x.ElementSize}u);"); break;
                            case "ArrayInterfaceContains":
                                b.AppendLine($"  v{x.Result.Value.Id} = dnd_array_index_of((DndArray*)v{a[0].Id}, (uint64_t)v{a[1].Id}, {x.ElementSize}u, {(x.Reference?"true":"false")}, 0, (int32_t)dnd_array_length_fast((DndArray*)v{a[0].Id})) >= 0;"); break;
                            case "ArrayInterfaceIndexOf":
                                b.AppendLine($"  v{x.Result.Value.Id} = dnd_array_index_of((DndArray*)v{a[0].Id}, (uint64_t)v{a[1].Id}, {x.ElementSize}u, {(x.Reference?"true":"false")}, 0, (int32_t)dnd_array_length_fast((DndArray*)v{a[0].Id}));"); break;
                            case "ArrayIndexOf":
                            {
                                var start=a.Count>2?$"(int32_t)v{a[2].Id}":"0";
                                var count=a.Count>3?$"(int32_t)v{a[3].Id}":$"(int32_t)dnd_array_length_fast((DndArray*)v{a[0].Id}) - ({start})";
                                b.AppendLine($"  v{x.Result.Value.Id} = dnd_array_index_of((DndArray*)v{a[0].Id}, (uint64_t)v{a[1].Id}, {x.ElementSize}u, {(x.Reference?"true":"false")}, {start}, {count});");
                                break;
                            }
                        }
                        if(x.InterfaceTarget is { } targetKey)
                        {
                            b.AppendLine("  } else {");
                            EmitDispatch(b,a,x.Result,$"dnd_interface_resolve((DndObject*)call_args[0], &dnd_type_{Id(targetKey.TypeName)}, {InterfaceSlot(targetKey,model)}u)");
                            b.AppendLine("  }");
                        }
                        break;
                    }

                    case ValueIrLoadElement x:b.AppendLine(ArrayLoad(x));break;
                    case ValueIrStoreElement x:b.AppendLine(ArrayStore(x));break;
                    case ValueIrConsoleWriteLine x:b.AppendLine($"  {{ DndString *s=(DndString*)v{x.String.Id}; char text[256]; size_t n=s?(s->length<255?s->length:255):0; for(size_t i=0;i<n;i++) text[i]=(char)(s->chars[i]&0x7f); text[n]=0; dnd_console_write_line(text); }}");break;
                    case ValueIrReadButtonsDown x:b.AppendLine($"  dnd_async_require_application_thread(); dnd_input_poll(); {{ const DndGamePad *pad=dnd_input_gamepad((unsigned)v{x.Port.Id}); v{x.Result.Id}=pad?(intptr_t)pad->down:0; }}");break;
                    case ValueIrPhi: break; // Assigned on predecessor edges.
                }
                if(deadReferences is not null && deadReferences.TryGetValue(i,out var dead))
                    foreach(var slot in dead)b.AppendLine($"  {slot} = 0; /* dead GC root */");
            }
            if (sourceLocations is not null)
                EmitLineDirective(b, sourceLocations, block.Terminator?.CilOffset ?? -1);
            EmitTerminator(b,method,block,model,leavePaths.Select(x=>(x.Block.Id,x.Leave,x.Id)).ToArray(),hasRoots);
        }
        if(compact)foreach(var v in references)b.AppendLine($"#undef v{v.Id}");
        if (sourceLocations is not null) b.AppendLine("#line 1 \"generated_program.c\"");
        b.AppendLine("}");
        return b.ToString();
    }

    private static string ArrayLoad(ValueIrLoadElement x)
    {
        var a=$"(DndArray*)v{x.Array.Id},(uint32_t)v{x.Index.Id}";
        if(x.Reference)return $"  v{x.Result.Id}=(intptr_t)dnd_array_load_ref_fast({a});";
        if(x.Result.Kind is IrValueKind.R4 or IrValueKind.R8)
            return $"  v{x.Result.Id}=dnd_array_load_r{(x.Size==4?4:8)}_fast({a});";
        if(x.Size is 1 or 2 or 4)
            return $"  v{x.Result.Id}=({CType(x.Result.Kind)}){(x.Signed?$"(int{x.Size*8}_t)":"")}dnd_array_load_u{x.Size}_fast({a});";
        return $"  v{x.Result.Id}=({CType(x.Result.Kind)})dnd_array_load_scalar({a},{x.Size}u,{(x.Signed?"true":"false")});";
    }
    private static string ArrayStore(ValueIrStoreElement x)
    {
        var a=$"(DndArray*)v{x.Array.Id},(uint32_t)v{x.Index.Id}";
        if(x.Reference)return $"  (void)dnd_array_store_ref({a},(DndObject*)v{x.Value.Id});";
        if(x.Value.Kind is IrValueKind.R4 or IrValueKind.R8)
            return $"  (void)dnd_array_store_r{(x.Size==4?4:8)}_fast({a},v{x.Value.Id});";
        if(x.Size is 1 or 2 or 4)return $"  (void)dnd_array_store_u{x.Size}_fast({a},(uint{x.Size*8}_t)v{x.Value.Id});";
        return $"  (void)dnd_array_store_scalar({a},(uint64_t)v{x.Value.Id},{x.Size}u);";
    }

    // #line directives preserve managed source filenames and statement lines
    // in GCC's DWARF line table. They intentionally do not invent PowerPC
    // addresses; A3 will extract and validate that table from the linked ELF.
    private static void EmitLineDirective(StringBuilder output,
        IReadOnlyDictionary<int, ManagedSourceLocation> sourceLocations, int ilOffset)
    {
        if (ilOffset >= 0 && sourceLocations.TryGetValue(ilOffset, out var source))
        {
            var path = source.Document.Replace("\\", "\\\\", StringComparison.Ordinal)
                .Replace("\"", "\\\"", StringComparison.Ordinal)
                .Replace("\r", "\\r", StringComparison.Ordinal)
                .Replace("\n", "\\n", StringComparison.Ordinal);
            output.AppendLine($"#line {source.StartLine} \"{path}\"");
            // A visible IL instruction can disappear entirely under -Og, leaving
            // only zero-length DWARF views shared with the following statement
            // or hidden cleanup. Give debug builds a real instruction to stop
            // on, even for a folded assignment or return. Normal builds never
            // call this emitter. The memory clobber prevents movement of memory
            // effects across the source rendezvous; it is not a runtime hook.
            output.AppendLine("  __asm__ volatile (\"nop\" ::: \"memory\"); /* DND_SOURCE_ANCHOR */");
            output.AppendLine($"#line {source.StartLine} \"{path}\"");
        }
        else
        {
            // An unmapped / hidden instruction must not inherit an unrelated
            // C# line from a previous sequence point.
            output.AppendLine("#line 1 \"generated_program.c\"");
        }
    }

    // Dispatch slots are pointer-sized on GameCube. Wide values travel by
    // address, and a hidden result slot preserves all 64 bits on a 32-bit ABI.
    private static void EmitDispatch(StringBuilder b,IReadOnlyList<IrValue> arguments,IrValue? result,string resolution,string? returnStorage=null)
    {
        b.AppendLine("  {");
        for(var i=0;i<arguments.Count;i++)
            if(arguments[i].Kind is IrValueKind.I8 or IrValueKind.R4 or IrValueKind.R8)b.AppendLine($"    {(arguments[i].Kind==IrValueKind.I8?"int64_t":"double")} wide_arg_{i}=v{arguments[i].Id};");
        var wide=result is { Kind:IrValueKind.I8 or IrValueKind.R4 or IrValueKind.R8 };
        if(wide)b.AppendLine($"    {(result!.Value.Kind==IrValueKind.I8?"int64_t":"double")} wide_result=0;");
        var args=arguments.Select((v,i)=>v.Kind is IrValueKind.I8 or IrValueKind.R4 or IrValueKind.R8?$"(intptr_t)&wide_arg_{i}":$"v{v.Id}").ToList();
        if(wide)args.Add("(intptr_t)&wide_result");
        if(returnStorage is not null)args.Add(returnStorage);
        b.AppendLine($"    intptr_t call_args[{Math.Max(1,args.Count)}]={{ {string.Join(", ",args)} }}; DndManagedMethod target={resolution};");
        if(wide){b.AppendLine("    if(target) (void)target(call_args);");b.AppendLine($"    v{result!.Value.Id}=wide_result;");}
        else b.AppendLine(result is { } value?$"    v{value.Id}=target?target(call_args):0;":"    if(target) (void)target(call_args);");
        b.AppendLine("  }");
    }

    private static void EmitTerminator(StringBuilder b,ValueIrMethod method,ValueIrBlock block,CompilationModel model,IReadOnlyList<(int BlockId,ValueIrLeave Leave,int Id)> leavePaths,bool hasRoots)
    {
        switch(block.Terminator)
        {
            case ValueIrJump j: Edge(b,method,block.Id,j.TargetBlock);b.AppendLine($"  goto block_{j.TargetBlock};");break;
            case ValueIrBranch x:
            {
                var floating = IsFloating(x.Left) || (x.Right is { } operand && IsFloating(operand));
                var unsignedInteger = x.Unsigned && !floating;
                var unsignedType=x.Left.Kind==IrValueKind.I8?"uint64_t":x.Left.Kind==IrValueKind.I4?"uint32_t":"uintptr_t";
                var left = unsignedInteger ? $"({unsignedType})v{x.Left.Id}" : $"v{x.Left.Id}";
                var right = x.Right is { } rv ? (unsignedInteger ? $"({unsignedType})v{rv.Id}" : $"v{rv.Id}") : "0";
                var op=x.Comparison switch{ValueIrComparison.NonZero=>"!=",ValueIrComparison.Equal=>"==",ValueIrComparison.NotEqual=>"!=",ValueIrComparison.GreaterThan=>">",ValueIrComparison.GreaterOrEqual=>">=",ValueIrComparison.LessThan=>"<",ValueIrComparison.LessOrEqual=>"<=",_=>throw new InvalidDataException()};
                var condition = floating ? FloatingComparison(left, right, op, x.Unsigned) : $"{left} {op} {right}";
                b.AppendLine($"  if ({condition}) {{");
                Edge(b, method, block.Id, x.TrueBlock, "    ");
                b.AppendLine($"    goto block_{x.TrueBlock};");
                b.AppendLine("  } else {");
                Edge(b, method, block.Id, x.FalseBlock, "    ");
                b.AppendLine($"    goto block_{x.FalseBlock};");
                b.AppendLine("  }");
                break;
            }
            case ValueIrSwitch x:
                b.AppendLine($"  switch ((int32_t)v{x.Value.Id}) {{");for(var i=0;i<x.Targets.Count;i++){b.AppendLine($"    case {i}:");Edge(b,method,block.Id,x.Targets[i],"      ");b.AppendLine($"      goto block_{x.Targets[i]};");}b.AppendLine("    default:");Edge(b,method,block.Id,x.DefaultBlock,"      ");b.AppendLine($"      goto block_{x.DefaultBlock};");b.AppendLine("  }");break;
            case ValueIrReturn r:
                if(r.Value is { } v){if(ReturnSize(method.Key,model)>0)b.AppendLine($"  memcpy((void*)dnd_ret,(void*)v{v.Id},{ReturnSize(method.Key,model)}u);");b.AppendLine($"  {{ {ReturnCType(method,model)} return_value = {(ReturnSize(method.Key,model)>0?"dnd_ret":model.Methods[method.Key].Abi?.ReturnStorage is {Kind:CilStackKind.Float,ScalarSize:4}?$"(float)v{v.Id}":$"v{v.Id}")};");if(method.ExceptionRegions.Count>0)b.AppendLine("    if (dnd_eh_active) dnd_eh_pop(&dnd_eh_frame);");if(hasRoots)b.AppendLine("    dnd_gc_frame_pop(&gc_frame);");b.AppendLine("    return return_value; }");}
                else {if(method.ExceptionRegions.Count>0)b.AppendLine("  if (dnd_eh_active) dnd_eh_pop(&dnd_eh_frame);");if(hasRoots)b.AppendLine("  dnd_gc_frame_pop(&gc_frame);");b.AppendLine("  return 0;");}
                break;
            case ValueIrLeave leave:
            {
                var id=leavePaths.Single(x=>x.BlockId==block.Id).Id;
                if(leave.FinallyHandlers.Count==0){Edge(b,method,block.Id,leave.TargetBlock);b.AppendLine($"  goto block_{leave.TargetBlock};");}
                else
                {
                    var handler=method.Blocks.Single(x=>x.CilOffset==leave.FinallyHandlers[0]);
                    b.AppendLine($"  dnd_leave_id = {id}; dnd_leave_step = 0; goto block_{handler.Id};");
                }
                break;
            }
            case ValueIrEndFinally ef:
                b.AppendLine("  if (dnd_exception_pending()) { dnd_leave_id = -1; dnd_exception_rethrow(); return 0; }");
                b.AppendLine("  switch (dnd_leave_id) {");
                foreach(var path in leavePaths.Where(x=>x.Leave.FinallyHandlers.Contains(ef.HandlerOffset)))
                {
                    var step=path.Leave.FinallyHandlers.ToList().IndexOf(ef.HandlerOffset);
                    b.AppendLine($"    case {path.Id}:");
                    b.AppendLine($"      if (dnd_leave_step != {step}) break;");
                    if(step+1<path.Leave.FinallyHandlers.Count)
                    {
                        var next=method.Blocks.Single(x=>x.CilOffset==path.Leave.FinallyHandlers[step+1]);
                        b.AppendLine($"      dnd_leave_step++; goto block_{next.Id};");
                    }
                    else
                    {
                        b.AppendLine("      dnd_leave_id = -1;");
                        Edge(b,method,block.Id,path.Leave.TargetBlock,"      ");
                        b.AppendLine($"      goto block_{path.Leave.TargetBlock};");
                    }
                }
                b.AppendLine("    default: break;");
                b.AppendLine("  }");
                b.AppendLine("  dnd_exception_rethrow(); return 0;");
                break;
            case ValueIrThrow t:
                if(t.Exception is { } ex)b.AppendLine($"  dnd_exception_throw_object((DndObject*)v{ex.Id});");
                else
                {
                    var caught=method.ExceptionRegions.Where(r=>r.Kind==ValueIrExceptionRegionKind.Catch&&block.CilOffset>=r.HandlerOffset&&block.CilOffset<r.HandlerOffset+r.HandlerLength).OrderBy(r=>r.HandlerLength).FirstOrDefault();
                    b.AppendLine(caught is not null?$"  dnd_exception_throw_object((DndObject*)dnd_caught_{caught.HandlerOffset});":"  dnd_exception_rethrow_current();");
                }
                b.AppendLine("  return 0;");
                break;
            case null:b.AppendLine("  return 0;");break;
        }
    }
    private static void Edge(StringBuilder b,ValueIrMethod method,int from,int to,string indent="  ")
    {
        var target=method.Blocks.Single(x=>x.Id==to);
        foreach(var phi in target.Instructions.OfType<ValueIrPhi>())
            if(phi.Inputs.TryGetValue(from,out var input))b.AppendLine($"{indent}v{phi.Result.Id} = v{input.Id};");
    }
    internal static string Symbol(MethodKey k)=>"dnd_value_"+Id(k.AssemblyName)+"_"+Id(k.TypeName)+"_"+Id(k.Name)+"_"+StableId(k.Signature);
    private static int ValueTypeSize(string type,CompilationModel model)=>type switch{"System.Boolean" or "System.Byte" or "System.SByte"=>1,"System.Char" or "System.Int16" or "System.UInt16"=>2,"System.Int64" or "System.UInt64" or "System.Double"=>8,"System.Single" or "System.Int32" or "System.UInt32" or "System.IntPtr" or "System.UIntPtr"=>4,_ when model.Types.ContainsKey(type)=>Math.Max(1,TotalInstanceSize(type,model)),_=>4};
    internal static int BasePayloadSize(string type,CompilationModel model){if(!model.Types.TryGetValue(type,out var t)||t.BaseType is not { } p||!model.Types.ContainsKey(p))return 0;return TotalInstanceSize(p,model);}
    internal static int TotalInstanceSize(string type,CompilationModel model){if(!model.Types.TryGetValue(type,out var t))return 0;var parent=t.BaseType is { } p&&model.Types.ContainsKey(p)?TotalInstanceSize(p,model):0;return parent+t.InstanceSize;}
    private static MethodModel? TypeInitializer(string type,CompilationModel model)=>model.Methods.Values.FirstOrDefault(m=>m.Key.TypeName==type&&m.Key.Name==".cctor");
    private static bool HasTypeInitializer(string type,CompilationModel model)=>TypeInitializer(type,model) is not null;
    private static string EnsureSymbol(string type)=>"dnd_ensure_"+Id(type);
    internal static IReadOnlyList<MethodModel> VirtualSlots(string type,CompilationModel model,HashSet<MethodKey> compiled)
    {
        var result=new List<MethodModel>();
        if(model.Types.TryGetValue(type,out var tm)&&tm.BaseType is { } parent&&model.Types.ContainsKey(parent))result.AddRange(VirtualSlots(parent,model,compiled));
        foreach(var method in model.Methods.Values.Where(m=>m.Key.TypeName==type&&m.IsVirtual).OrderBy(m=>m.Handle.GetHashCode()))
        {
            var slot=result.FindIndex(x=>MethodSignatureIdentity.Matches(x,method,model));
            if(slot>=0&&!method.IsNewSlot)result[slot]=method;else result.Add(method);
        }
        return result;
    }
    internal static IReadOnlyList<string> InterfaceClosure(string type,CompilationModel model)
    {
        var result=new List<string>();var seen=new HashSet<string>();
        void Add(string current){if(!model.Types.TryGetValue(current,out var tm))return;foreach(var iface in tm.Interfaces??Array.Empty<string>())if(seen.Add(iface)){result.Add(iface);Add(iface);}if(tm.BaseType is { } parent)Add(parent);}
        Add(type);return result;
    }
    internal static IReadOnlyList<MethodModel> InterfaceImplementations(string type,string iface,CompilationModel model,HashSet<MethodKey> compiled)
    {
        var methods=model.Methods.Values.Where(m=>m.Key.TypeName==iface&&m.IsVirtual&&!m.Key.Signature.Contains("|contract:",StringComparison.Ordinal)).OrderBy(m=>m.Handle.GetHashCode()).ToArray();
        var result=new List<MethodModel>();
        var frameworkStream=false;var ancestor=type;
        while(model.Types.TryGetValue(ancestor,out var ancestorType))
        {frameworkStream|=ancestorType.FrameworkStreamBase;ancestor=ancestorType.BaseType??"";}
        foreach(var contract in methods)
        {
            MethodModel? implementation=null;var current=type;
            while(model.Types.ContainsKey(current))
            {
                var candidates=model.Methods.Values.Where(m=>m.Key.TypeName==current&&!m.IsAbstract&&compiled.Contains(m.Key)&&m.ParameterCount==contract.ParameterCount)
                    .OrderByDescending(m=>MethodSignatureIdentity.Matches(contract,m,model,false)).ThenByDescending(m=>m.IsVirtual);
                implementation=candidates.FirstOrDefault(m=>m.ExplicitContracts?.Any(c=>c.Interface==iface&&c.Method==contract.Key.Name)==true)
                    ??candidates.FirstOrDefault(m=>m.Key.Name==iface+"."+contract.Key.Name)
                    ??candidates.FirstOrDefault(m=>m.Key.Name==contract.Key.Name);
                if(implementation is not null)break;
                current=model.Types[current].BaseType??"";
            }
            if(implementation is null)return Array.Empty<MethodModel>();
            // System.IO.Stream's final IDisposable implementation forwards to
            // virtual Close. Preserve that when a user subclass only overrides
            // Close, without changing direct/base Dolphin facade semantics.
            if(frameworkStream&&iface=="System.IDisposable"&&contract.Key.Name=="Dispose"&&
                implementation.Key.TypeName is "Dolphin.IO.Stream" or "Dolphin.IO.MemoryStream" or "Dolphin.IO.FileStream"&&implementation.Key.Name=="Dispose")
                implementation=model.Methods.Values.Single(m=>m.Key.TypeName=="Dolphin.IO.FrameworkDisposal"&&m.Key.Name=="DisposeStream");
            result.Add(implementation);
        }
        return result;
    }
    private static int InterfaceSlot(MethodKey target,CompilationModel model)
    {
        var methods=model.Methods.Values.Where(m=>m.Key.TypeName==target.TypeName&&m.IsVirtual&&!m.Key.Signature.Contains("|contract:",StringComparison.Ordinal)).OrderBy(m=>m.Handle.GetHashCode()).ToList();
        var parameterCount=model.Methods.TryGetValue(target,out var contract)?contract.ParameterCount:0;
        var slot=methods.FindIndex(m=>m.Key.Name==target.Name&&m.ParameterCount==parameterCount);
        if(slot<0&&target.Signature.Contains("|contract:",StringComparison.Ordinal))slot=methods.FindIndex(m=>m.Key.Name==target.Name);
        if(slot<0)throw new NotSupportedException($"No interface slot for {target}.");return slot;
    }
    private static int VirtualSlot(MethodKey target,CompilationModel model)
    {
        var compiled=model.Methods.Keys.ToHashSet();var slots=VirtualSlots(target.TypeName,model,compiled);
        var slot=slots.ToList().FindIndex(x=>x.Key.Name==target.Name&&x.Key.Signature==target.Signature);
        if(slot<0)throw new NotSupportedException($"No virtual slot for {target}.");return slot;
    }
    private static string WrapperSymbol(MethodKey k)=>"dnd_wrap_"+Id(k.AssemblyName)+"_"+Id(k.TypeName)+"_"+Id(k.Name)+"_"+StableId(k.Signature);
    private static string FieldCType(FieldModel f)=>f.Representation?.TypeName is "System.Byte" or "System.Boolean"?"uint8_t":f.Representation?.TypeName is "System.Char" or "System.UInt16"?"uint16_t":f.Representation?.TypeName is "System.UInt32"?"uint32_t":f.Representation?.TypeName is "System.UInt64"?"uint64_t":f.Representation?.TypeName is "System.Single"?"float":f.Representation?.TypeName is "System.Double"?"double":f.Size switch{1=>"int8_t",2=>"int16_t",8=>"int64_t",_=>"int32_t"};
    private static string StaticSymbol(FieldModel f)=>"dnd_static_"+Id(f.DeclaringType)+"_"+Id(f.Name);
    private static bool IsScalarBoxType(string type)=>type is "System.Boolean" or "System.Byte" or "System.SByte" or "System.Char" or "System.Int16" or "System.UInt16" or "System.UInt32" or "System.Int64" or "System.UInt64" or "System.Single" or "System.Double";
    internal static string TypeExpr(string type)=>type switch{"System.Collections.Generic.KeyNotFoundException"=>"&DND_TYPE_KEY_NOT_FOUND_EXCEPTION","Dolphin.Network.ExternalException"=>"&DND_TYPE_EXTERNAL_EXCEPTION","Dolphin.Network.SocketException"=>"&DND_TYPE_SOCKET_EXCEPTION","System.ArithmeticException"=>"&DND_TYPE_ARITHMETIC_EXCEPTION","System.DivideByZeroException"=>"&DND_TYPE_DIVIDE_BY_ZERO_EXCEPTION","System.FormatException"=>"&DND_TYPE_FORMAT_EXCEPTION","System.TimeoutException"=>"&DND_TYPE_TIMEOUT_EXCEPTION","System.OverflowException"=>"&DND_TYPE_OVERFLOW_EXCEPTION","System.PlatformNotSupportedException"=>"&DND_TYPE_PLATFORM_NOT_SUPPORTED_EXCEPTION","System.String"=>"&DND_TYPE_STRING","System.Object"=>"&DND_TYPE_OBJECT","System.Array"=>"&DND_TYPE_ARRAY","System.Int32"=>"&DND_TYPE_BOXED_INT32","System.Int64"=>"&DND_TYPE_INT64","System.UInt64"=>"&DND_TYPE_UINT64","System.Single"=>"&DND_TYPE_SINGLE","System.Double"=>"&DND_TYPE_DOUBLE","System.Boolean"=>"&DND_TYPE_BOOLEAN","System.Byte"=>"&DND_TYPE_BYTE","System.SByte"=>"&DND_TYPE_SBYTE","System.Char"=>"&DND_TYPE_CHAR","System.Int16"=>"&DND_TYPE_INT16","System.UInt16"=>"&DND_TYPE_UINT16","System.UInt32"=>"&DND_TYPE_UINT32","System.OperationCanceledException"=>"&DND_TYPE_OPERATION_CANCELED_EXCEPTION","System.Text.EncoderFallbackException"=>"&DND_TYPE_ENCODER_FALLBACK_EXCEPTION","System.Text.DecoderFallbackException"=>"&DND_TYPE_DECODER_FALLBACK_EXCEPTION","System.Exception"=>"&DND_TYPE_EXCEPTION","System.IO.IOException"=>"&DND_TYPE_IO_EXCEPTION","System.IO.InvalidDataException"=>"&DND_TYPE_INVALID_DATA_EXCEPTION","System.IO.EndOfStreamException"=>"&DND_TYPE_END_OF_STREAM_EXCEPTION","System.IO.FileNotFoundException"=>"&DND_TYPE_FILE_NOT_FOUND_EXCEPTION","System.IO.DirectoryNotFoundException"=>"&DND_TYPE_DIRECTORY_NOT_FOUND_EXCEPTION","System.UnauthorizedAccessException"=>"&DND_TYPE_UNAUTHORIZED_EXCEPTION","System.IO.DriveNotFoundException"=>"&DND_TYPE_DRIVE_NOT_FOUND_EXCEPTION","System.IO.PathTooLongException"=>"&DND_TYPE_PATH_TOO_LONG_EXCEPTION","System.ObjectDisposedException"=>"&DND_TYPE_OBJECT_DISPOSED_EXCEPTION","System.SystemException"=>"&DND_TYPE_SYSTEM_EXCEPTION","System.InvalidOperationException"=>"&DND_TYPE_INVALID_OPERATION_EXCEPTION","System.ArgumentException"=>"&DND_TYPE_ARGUMENT_EXCEPTION","System.ArgumentNullException"=>"&DND_TYPE_ARGUMENT_NULL_EXCEPTION","System.ArgumentOutOfRangeException"=>"&DND_TYPE_ARGUMENT_OUT_OF_RANGE_EXCEPTION","System.IndexOutOfRangeException"=>"&DND_TYPE_INDEX_OUT_OF_RANGE_EXCEPTION","System.NullReferenceException"=>"&DND_TYPE_NULL_REFERENCE_EXCEPTION","System.InvalidCastException"=>"&DND_TYPE_INVALID_CAST_EXCEPTION","System.NotSupportedException"=>"&DND_TYPE_NOT_SUPPORTED_EXCEPTION","System.OutOfMemoryException"=>"&DND_TYPE_OUT_OF_MEMORY_EXCEPTION",_ when type.StartsWith("System.",StringComparison.Ordinal)=>"NULL",_=>$"&dnd_type_{Id(type)}"};
    private static string LegacySymbol(MethodKey k)=>"dnd_value_"+Id(k.TypeName)+"_"+Id(k.Name);
    private static string StableId(string s){uint h=2166136261;foreach(var ch in s){h^=ch;h*=16777619;}return h.ToString("x8");}
    private static string Parameters(ValueIrMethod m,CompilationModel model,bool debug=false)
    {
        var n=m.ParameterCount+(m.HasThis?1:0);if(n==0)return ReturnSize(m.Key,model)>0?"intptr_t dnd_ret":"void";
        model.Methods.TryGetValue(m.Key,out var mm);var abi=mm?.Abi;
        return string.Join(", ",Enumerable.Range(0,n).Select(i=>{
            var name=debug?$"dnd_in_a{i}":$"a{i}";
            if(m.HasThis&&i==0)return $"{(m.ExceptionRegions.Count>0?"volatile ":"")}intptr_t {name}";
            var pi=i-(m.HasThis?1:0);var kind=abi is not null&&pi<abi.Parameters.Count?abi.Parameters[pi]:CilStackKind.NativeInt;
            return $"{(m.ExceptionRegions.Count>0?"volatile ":"")}{AbiCType(kind)} {name}";
        }))+(ReturnSize(m.Key,model)>0?", intptr_t dnd_ret":"");
    }
    private static int ReturnSize(MethodKey key,CompilationModel model)=>model.Methods.TryGetValue(key,out var mm)?mm.Abi?.ReturnStorage?.Size??0:0;
    private static string ReturnCType(ValueIrMethod m,CompilationModel model)
        =>model.Methods.TryGetValue(m.Key,out var mm)&&mm.Abi?.Return is { } kind?AbiCType(kind):"intptr_t";
    private static string ScalarCType(CilStackKind kind,int size,bool unsigned)=>kind==CilStackKind.Float&&size==4?"float":kind==CilStackKind.I4&&size is 1 or 2 or 4?$"{(unsigned&&size<4?"u":"")}int{size*8}_t":AbiCType(kind);
    private static string AbiCType(CilStackKind kind)=>kind switch{CilStackKind.I8=>"int64_t",CilStackKind.Float=>"double",_=>"intptr_t"};
    private static string Id(string s)=>new(s.Select(ch=>char.IsLetterOrDigit(ch)?ch:'_').ToArray());
    private static string Escape(string s)=>s.Replace("\\","\\\\").Replace("\"","\\\"").Replace("\n","\\n").Replace("\r","\\r").Replace("\t","\\t");
    private static string ValueStorageCType(IrValueKind kind)=>kind is IrValueKind.R4 or IrValueKind.R8?"double":kind==IrValueKind.I8?"int64_t":"intptr_t";
    private static bool IsFloating(IrValue value) => value.Kind is IrValueKind.R4 or IrValueKind.R8;

    private static string FloatingComparison(string left, string right, string op, bool unordered)
    {
        // In floating-point CIL, .un means unordered (NaN), not an unsigned integer cast.
        // Negating the complementary ordered comparison includes unordered operands.
        if (unordered)
        {
            var complement = op switch { "<" => ">=", "<=" => ">", ">" => "<=", ">=" => "<", _ => null };
            if (complement != null) return $"!({left} {complement} {right})";
        }
        return $"{left} {op} {right}";
    }
    private static string CType(IrValueKind kind)=>kind switch
    {
        IrValueKind.R4=>"float",
        IrValueKind.R8=>"double",
        IrValueKind.I8=>"int64_t",
        IrValueKind.ObjectReference or IrValueKind.ManagedPointer or IrValueKind.NativeInt=>"intptr_t",
        _=>"int32_t"
    };
    private static string Op(string op)=>op switch{"add"=>"+","sub"=>"-","mul"=>"*","and"=>"&","or"=>"|","xor"=>"^","div" or "div.un"=>"/","rem" or "rem.un"=>"%","shl"=>"<<","shr" or "shr.un"=>">>","ceq"=>"==","cgt" or "cgt.un"=>">","clt" or "clt.un"=>"<",_=>throw new InvalidDataException($"Unsupported Value IR binary operation {op}.")};
    private static IEnumerable<IrValue> Collect(ValueIrMethod m)
    {
        foreach(var b in m.Blocks)foreach(var i in b.Instructions)switch(i)
        {
            case ValueIrNewShapedArray x:yield return x.Result;foreach(var a in x.Arguments)yield return a;break;case ValueIrShapedArrayStoreReference x:yield return x.Array;yield return x.Value;foreach(var a in x.Indices)yield return a;break;case ValueIrShapedArrayAddress x:yield return x.Result;yield return x.Array;foreach(var a in x.Indices)yield return a;break;
            case ValueIrLoadFunction x:yield return x.Result;if(x.Object is { } fo)yield return fo;break;case ValueIrNewDelegate x:yield return x.Result;if(x.Target is { } dt)yield return dt;yield return x.Function;break;case ValueIrDelegateInvoke x:if(x.Result is { } di)yield return di;yield return x.Delegate;foreach(var a in x.Arguments)yield return a;break;case ValueIrDefaultComparison x:yield return x.Result;foreach(var a in x.Arguments)yield return a;break;case ValueIrDataToken x:yield return x.Result;break;case ValueIrInitializeArray x:yield return x.Array;yield return x.Data;break;case ValueIrNativeStorage x:if(x.Result is {} ns)yield return ns;foreach(var a in x.Arguments)yield return a;break;case ValueIrCall x:if(x.Result is { } cr)yield return cr;foreach(var a in x.Arguments)yield return a;break;case ValueIrValueConstructor x:yield return x.Result;foreach(var a in x.Arguments)yield return a;break;case ValueIrAggregateElement x:yield return x.Result;yield return x.Array;yield return x.Index;break;case ValueIrStoreAggregateElement x:yield return x.Array;yield return x.Index;yield return x.Value;break;case ValueIrNewObject x:yield return x.Result;foreach(var a in x.Arguments)yield return a;break;case ValueIrNewException x:yield return x.Result;if(x.Message is { } em)yield return em;break;case ValueIrExceptionMessage x:yield return x.Result;yield return x.Exception;break;case ValueIrLoadField x:yield return x.Result;yield return x.Object;break;case ValueIrStoreField x:yield return x.Object;yield return x.Value;break;case ValueIrLoadStaticField x:yield return x.Result;break;case ValueIrStoreStaticField x:yield return x.Value;break;case ValueIrLoadString x:yield return x.Result;break;case ValueIrTypeTest x:yield return x.Result;yield return x.Object;break;case ValueIrStringLength x:yield return x.Result;yield return x.String;break;case ValueIrPrimitiveToString x:yield return x.Result;yield return x.Value;if(x.Format is {} fmt)yield return fmt;if(x.Provider is {} provider)yield return provider;break;case ValueIrStringOperation x:yield return x.Result;foreach(var a in x.Arguments)yield return a;break;case ValueIrBox x:yield return x.Result;yield return x.Value;break;case ValueIrUnboxAny x:yield return x.Result;yield return x.Object;break;case ValueIrNewArray x:yield return x.Result;yield return x.Length;break;case ValueIrArrayElementAddress x:yield return x.Result;yield return x.Array;yield return x.Index;break;case ValueIrArrayLength x:yield return x.Result;yield return x.Array;break;case ValueIrArrayOperation x:if(x.Result is { } ao)yield return ao;foreach(var a in x.Arguments)yield return a;break;case ValueIrLoadElement x:yield return x.Result;yield return x.Array;yield return x.Index;break;case ValueIrStoreElement x:yield return x.Array;yield return x.Index;yield return x.Value;break;case ValueIrConsoleWriteLine x:yield return x.String;break;case ValueIrReadButtonsDown x:yield return x.Result;yield return x.Port;break;case ValueIrObjectText x:yield return x.Result;yield return x.Object;break;case ValueIrObjectHash x:yield return x.Result;yield return x.Object;break;case ValueIrObjectEquals x:yield return x.Result;yield return x.Left;yield return x.Right;break;case ValueIrFloatConstant x:yield return x.Result;break;case ValueIrConstant x:yield return x.Result;break;case ValueIrLoadArgument x:yield return x.Result;break;case ValueIrLoadLocal x:yield return x.Result;break;case ValueIrStoreLocal x:yield return x.Value;break;case ValueIrStoreLocalStruct x:yield return x.SourceAddress;break;case ValueIrNullableInit x:yield return x.Address;yield return x.Value;break;case ValueIrNullableHasValue x:yield return x.Result;yield return x.Address;break;case ValueIrNullableGetValue x:yield return x.Result;yield return x.Address;break;case ValueIrNullableGetValueOrDefault x:yield return x.Result;yield return x.Address;yield return x.DefaultValue;break;case ValueIrNullableEquals x:yield return x.Result;yield return x.Address;yield return x.Other;break;case ValueIrNullableHash x:yield return x.Result;yield return x.Address;break;case ValueIrNewStruct x:yield return x.Result;foreach(var f in x.Fields)yield return f.Value;break;case ValueIrStructStore x:yield return x.Address;yield return x.Value;break;case ValueIrStructLoad x:yield return x.Result;yield return x.Address;break;case ValueIrArraySegmentItem x:yield return x.Result;yield return x.Address;yield return x.Index;break;case ValueIrArraySegmentGetEnumerator x:yield return x.Result;yield return x.Segment;break;case ValueIrEnumeratorMoveNext x:yield return x.Result;yield return x.Address;break;case ValueIrEnumeratorCurrent x:yield return x.Result;yield return x.Address;break;case ValueIrBoxNullable x:yield return x.Result;yield return x.Address;break;case ValueIrAddressOfLocal x:yield return x.Result;break;case ValueIrAddressOfArgument x:yield return x.Result;break;case ValueIrStoreArgument x:yield return x.Value;break;case ValueIrLoadIndirect x:yield return x.Result;yield return x.Address;break;case ValueIrStoreIndirect x:yield return x.Address;yield return x.Value;break;case ValueIrInitObject x:yield return x.Address;break;case ValueIrCopyObject x:yield return x.Destination;yield return x.Source;break;case ValueIrConvert x:yield return x.Result;yield return x.Value;break;case ValueIrUnary x:yield return x.Result;yield return x.Value;break;case ValueIrBinary x:yield return x.Result;break;case ValueIrPhi x:yield return x.Result;foreach(var v in x.Inputs.Values)yield return v;break;case ValueIrOpaqueStackEffect x:foreach(var v in x.Results)yield return v;break;
        }
        foreach(var b in m.Blocks){foreach(var v in b.EntryStack.Values)yield return v;foreach(var v in b.ExitStack.Values)yield return v;if(b.Terminator is ValueIrBranch br){yield return br.Left;if(br.Right is { } r)yield return r;}else if(b.Terminator is ValueIrSwitch sw)yield return sw.Value;else if(b.Terminator is ValueIrReturn ret&&ret.Value is { } rv)yield return rv;else if(b.Terminator is ValueIrThrow thr&&thr.Exception is { } ex)yield return ex;}
    }
}
