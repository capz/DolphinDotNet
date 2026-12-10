namespace DolphinDotNet.Compiler;

// Clear dead shadow-stack values after their final use. The initial pass is
// deliberately limited to scalar reference slots: EH, address-taken storage and
// interior/native pointers retain their existing whole-invocation roots until
// their alias and exceptional lifetimes can be represented explicitly.
internal static class ReferenceLiveness
{
    private sealed record Access(int[] Reads,int[] Writes);

    internal static IReadOnlyDictionary<ValueIrInstruction,IReadOnlyList<string>> Analyze(ValueIrMethod method)
    {
        var empty=new Dictionary<ValueIrInstruction,IReadOnlyList<string>>(ReferenceEqualityComparer.Instance);
        if(method.ExceptionRegions.Count!=0 || method.Locals.Any(l=>l.StorageSize>0 ||
            l.Kind==IrValueKind.ManagedPointer || (l.ReferenceOffsets?.Count??0)>0) ||
            method.Blocks.Any(b=>b.Terminator is not (ValueIrJump or ValueIrBranch or ValueIrSwitch or ValueIrReturn or ValueIrThrow)))return empty;

        var locals=method.Locals.Where(l=>l.Kind==IrValueKind.ObjectReference)
            .Select(l=>l.Index).ToHashSet();
        var accesses=new Dictionary<ValueIrInstruction,Access>(ReferenceEqualityComparer.Instance);
        foreach(var instruction in method.Blocks.SelectMany(b=>b.Instructions))
        {
            if(!TryAccess(instruction,locals,out var access))return empty;
            accesses[instruction]=access;
        }
        var liveIn=method.Blocks.ToDictionary(b=>b.Id,_=>new HashSet<int>());
        var liveOut=method.Blocks.ToDictionary(b=>b.Id,_=>new HashSet<int>());
        bool changed;
        do
        {
            changed=false;
            foreach(var block in method.Blocks.Reverse())
            {
                var live=new HashSet<int>();
                foreach(var successor in Successors(block.Terminator))
                {
                    if(!liveIn.TryGetValue(successor,out var next))return empty;
                    live.UnionWith(next);
                }
                if(!liveOut[block.Id].SetEquals(live)){liveOut[block.Id]=new(live);changed=true;}
                live.UnionWith(TerminatorReads(block.Terminator));
                foreach(var instruction in block.Instructions.AsEnumerable().Reverse())
                {
                    var access=accesses[instruction];
                    live.ExceptWith(access.Writes);
                    live.UnionWith(access.Reads);
                }
                if(!liveIn[block.Id].SetEquals(live)){liveIn[block.Id]=live;changed=true;}
            }
        }while(changed);

        var result=new Dictionary<ValueIrInstruction,IReadOnlyList<string>>(ReferenceEqualityComparer.Instance);
        foreach(var block in method.Blocks)
        {
            var live=new HashSet<int>(liveOut[block.Id]);
            live.UnionWith(TerminatorReads(block.Terminator));
            foreach(var instruction in block.Instructions.AsEnumerable().Reverse())
            {
                var access=accesses[instruction];
                var dead=access.Reads.Concat(access.Writes).Distinct().Where(id=>!live.Contains(id))
                    .OrderBy(id=>id).Select(id=>id>=0?$"v{id}":$"l{-id-1}").ToArray();
                if(dead.Length>0)result[instruction]=dead;
                live.ExceptWith(access.Writes);
                live.UnionWith(access.Reads);
            }
        }
        return result;
    }

    private static IEnumerable<int> Successors(ValueIrTerminator? terminator)=>terminator switch
    {
        ValueIrJump x=>new[]{x.TargetBlock},
        ValueIrBranch x=>new[]{x.TrueBlock,x.FalseBlock},
        ValueIrSwitch x=>x.Targets.Append(x.DefaultBlock),
        _=>Array.Empty<int>()
    };

    private static IEnumerable<int> TerminatorReads(ValueIrTerminator? terminator)
    {
        var operands=terminator switch
        {
            ValueIrBranch x=>x.Right is {} right?new[]{x.Left,right}:new[]{x.Left},
            ValueIrSwitch x=>new[]{x.Value},
            ValueIrReturn {Value:{} value}=>new[]{value},
            ValueIrThrow {Exception:{} value}=>new[]{value},
            _=>Array.Empty<IrValue>()
        };
        return operands.Where(v=>v.Kind==IrValueKind.ObjectReference).Select(v=>v.Id);
    }

    private static bool TryAccess(ValueIrInstruction instruction,IReadOnlySet<int> referenceLocals,out Access access)
    {
        IrValue? result=null;
        IReadOnlyList<IrValue> operands=Array.Empty<IrValue>();
        int? readLocal=null,writeLocal=null;
        switch(instruction)
        {
            case ValueIrConstant x:result=x.Result;break;
            case ValueIrFloatConstant x:result=x.Result;break;
            case ValueIrLoadString x:result=x.Result;break;
            case ValueIrLoadArgument x:result=x.Result;break;
            case ValueIrLoadLocal x:result=x.Result;if(referenceLocals.Contains(x.Index))readLocal=x.Index;break;
            case ValueIrStoreLocal x:operands=new[]{x.Value};if(referenceLocals.Contains(x.Index))writeLocal=x.Index;break;
            case ValueIrStoreArgument x:operands=new[]{x.Value};break;
            case ValueIrConvert x:
                // Native pointers can outlive the managed owner used to derive them.
                if(x.Result.Kind==IrValueKind.NativeInt && x.Value.Kind==IrValueKind.ObjectReference){access=null!;return false;}
                result=x.Result;operands=new[]{x.Value};break;
            case ValueIrBinary x:result=x.Result;operands=new[]{x.Left,x.Right};break;
            case ValueIrUnary x:result=x.Result;operands=new[]{x.Value};break;
            case ValueIrObjectHash x:result=x.Result;operands=new[]{x.Object};break;
            case ValueIrObjectEquals x:result=x.Result;operands=new[]{x.Left,x.Right};break;
            case ValueIrObjectText x:result=x.Result;operands=new[]{x.Object};break;
            case ValueIrLoadFunction x:result=x.Result;operands=x.Object is {} target?new[]{target}:Array.Empty<IrValue>();break;
            case ValueIrNewDelegate x:result=x.Result;operands=x.Target is {} delegateTarget?new[]{delegateTarget,x.Function}:new[]{x.Function};break;
            case ValueIrDelegateInvoke x:result=x.Result;operands=new[]{x.Delegate}.Concat(x.Arguments).ToArray();break;
            case ValueIrCall x:
                if(x.Result is {Kind:IrValueKind.NativeInt}){access=null!;return false;}
                result=x.Result;operands=x.Arguments;break;
            case ValueIrNewObject x:result=x.Result;operands=x.Arguments;break;
            case ValueIrNewException x:result=x.Result;operands=x.Message is {} message?new[]{message}:Array.Empty<IrValue>();break;
            case ValueIrExceptionMessage x:result=x.Result;operands=new[]{x.Exception};break;
            case ValueIrLoadField x:result=x.Result;operands=new[]{x.Object};break;
            case ValueIrStoreField x:operands=new[]{x.Object,x.Value};break;
            case ValueIrLoadStaticField x:result=x.Result;break;
            case ValueIrStoreStaticField x:operands=new[]{x.Value};break;
            case ValueIrTypeTest x:result=x.Result;operands=new[]{x.Object};break;
            case ValueIrStringLength x:result=x.Result;operands=new[]{x.String};break;
            case ValueIrPrimitiveToString x:result=x.Result;operands=new[]{x.Value}.Concat(x.Format is {} format?new[]{format}:Array.Empty<IrValue>()).Concat(x.Provider is {} provider?new[]{provider}:Array.Empty<IrValue>()).ToArray();break;
            case ValueIrStringOperation x:result=x.Result;operands=x.Arguments;break;
            case ValueIrNewArray x:result=x.Result;operands=new[]{x.Length};break;
            case ValueIrBox x:result=x.Result;operands=new[]{x.Value};break;
            case ValueIrUnboxAny x:result=x.Result;operands=new[]{x.Object};break;
            case ValueIrArrayLength x:result=x.Result;operands=new[]{x.Array};break;
            case ValueIrArrayOperation x:result=x.Result;operands=x.Arguments;break;
            case ValueIrLoadElement x:result=x.Result;operands=new[]{x.Array,x.Index};break;
            case ValueIrStoreElement x:operands=new[]{x.Array,x.Index,x.Value};break;
            case ValueIrConsoleWriteLine x:operands=new[]{x.String};break;
            case ValueIrReadButtonsDown x:result=x.Result;operands=new[]{x.Port};break;
            case ValueIrPhi x:result=x.Result;operands=x.Inputs.Values.ToArray();break;
            case ValueIrDefaultComparison x:result=x.Result;operands=x.Arguments;break;
            case ValueIrDataToken x:result=x.Result;break;
            case ValueIrInitializeArray x:operands=new[]{x.Array,x.Data};break;
            case ValueIrNewShapedArray x:result=x.Result;operands=x.Arguments;break;
            case ValueIrShapedArrayStoreReference x:operands=new[]{x.Array,x.Value}.Concat(x.Indices).ToArray();break;
            default:access=null!;return false;
        }
        if(result is {Kind:IrValueKind.ManagedPointer} || operands.Any(v=>v.Kind==IrValueKind.ManagedPointer) ||
            instruction is ValueIrLoadField {Address:true} or ValueIrLoadStaticField {Address:true})
        {access=null!;return false;}
        var reads=operands.Where(v=>v.Kind==IrValueKind.ObjectReference).Select(v=>v.Id)
            .Concat(readLocal is {} local?new[]{-local-1}:Array.Empty<int>()).Distinct().ToArray();
        var writes=(result is {Kind:IrValueKind.ObjectReference} value?new[]{value.Id}:Array.Empty<int>())
            .Concat(writeLocal is {} stored?new[]{-stored-1}:Array.Empty<int>()).ToArray();
        access=new(reads,writes);return true;
    }
}
