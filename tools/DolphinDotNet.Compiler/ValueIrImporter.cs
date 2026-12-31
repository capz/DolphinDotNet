namespace DolphinDotNet.Compiler;

internal static class ValueIrImporter
{
    public static ValueIrMethod Import(
        MethodModel method,
        IReadOnlyList<CilBasicBlock> blocks,
        CilStackAnalysis analysis,
        IReadOnlyList<LocalStorage> localStorage,
        Func<CilInstruction,MethodModel?> resolveCall,
        Func<CilInstruction,CilCallStackEffect?> resolveCallEffect,
        Func<CilInstruction,bool> ignoreCall,
        Func<CilInstruction,IntrinsicKind> intrinsic,
        Func<CilInstruction,int> nullableValueSize,
        Func<CilInstruction,IReadOnlyList<GenericRepresentation>> genericArguments,
        Func<CilInstruction,string?> resolveString,
        Func<CilInstruction,FieldModel?> resolveField,
        Func<CilInstruction,string?> resolveType,
        Func<CilInstruction,GenericRepresentation?> resolveGenericTypeParameter,
        Func<string,(int Size,IReadOnlyList<int>? References)> valueLayout,
        Func<CilInstruction,string,MethodModel?> constrainedMethod,
        Func<CilInstruction,MethodKey?> arrayEnumerator,
        Func<CilInstruction,byte[]> fieldData,
        IReadOnlyList<System.Reflection.Metadata.ExceptionRegion> exceptionRegions,
        Func<CilInstruction,ShapedArrayInfo?>? shapedArray=null)
    {
        var nextValue=0;
        IrValue New(CilStackKind kind)=>new(nextValue++,Map(kind));
        var output=new List<ValueIrBlock>();
        var entryValues=new Dictionary<int,List<IrValue>>();
        var exitValues=new Dictionary<int,List<IrValue>>();

        // Allocate stable identities for every block entry before translating any body.
        // This makes backward edges independent of block traversal order.
        foreach(var block in blocks)
            if(analysis.EntryStates.TryGetValue(block.Id,out var state))
                entryValues[block.Id]=state.Values.Select(New).ToList();

        foreach(var block in blocks)
        {
            if(!analysis.EntryStates.ContainsKey(block.Id))continue;
            var instructions=new List<ValueIrInstruction>();
            var stack=new List<IrValue>();
            if(entryValues.TryGetValue(block.Id,out var incoming))stack.AddRange(incoming);

            ValueIrTerminator? terminator=null;
            CilInstruction? constrained=null;
            foreach(var cil in block.Instructions)
            {
                var beforeCount=stack.Count;
                var beforeInstructions=instructions.Count;
                switch(cil.OpCode)
                {
                    case 0x00: break;
                    case 0xfe16: constrained=cil;break;
                    case >=0x16 and <=0x1e:
                    {
                        var v=New(CilStackKind.I4);instructions.Add(new ValueIrConstant(v,cil.OpCode-0x16));stack.Add(v);break;
                    }
                    case 0x1f or 0x20:
                    {
                        var value=(cil.Operand as CilInteger)?.Value??throw new InvalidDataException($"Missing integer operand at IL_{cil.Offset:x4}.");
                        var v=New(CilStackKind.I4);instructions.Add(new ValueIrConstant(v,value));stack.Add(v);break;
                    }
                    case 0x21:
                    {
                        var value=(cil.Operand as CilInteger)?.Value??throw new InvalidDataException($"Missing Int64 operand at IL_{cil.Offset:x4}.");
                        var v=New(CilStackKind.I8);instructions.Add(new ValueIrConstant(v,value));stack.Add(v);break;
                    }
                    case 0x22 or 0x23:{var v=New(CilStackKind.Float);instructions.Add(new ValueIrFloatConstant(v,((CilInteger)cil.Operand!).Value,cil.OpCode==0x22));stack.Add(v);break;}
                    case 0x14:
                    {
                        var v=New(CilStackKind.ObjectReference);instructions.Add(new ValueIrConstant(v,0));stack.Add(v);break;
                    }
                    case 0x15:
                    {
                        var v=New(CilStackKind.I4);instructions.Add(new ValueIrConstant(v,-1));stack.Add(v);break;
                    }
                    case 0x11 or 0xfe0c:
                    {
                        var index=(int)((cil.Operand as CilInteger)?.Value??throw new InvalidDataException($"Missing local index at IL_{cil.Offset:x4}."));var v=New(localStorage[index].Size>0?CilStackKind.ManagedPointer:localStorage[index].Kind);instructions.Add(localStorage[index].Size>0?new ValueIrAddressOfLocal(v,index):new ValueIrLoadLocal(v,index));stack.Add(v);break;
                    }
                    case 0x13 or 0xfe0e:
                    {
                        var index=(int)((cil.Operand as CilInteger)?.Value??throw new InvalidDataException($"Missing local index at IL_{cil.Offset:x4}."));var value=Pop(stack,cil);instructions.Add(localStorage[index].Size>0?new ValueIrStoreLocalStruct(index,value,localStorage[index].Size):new ValueIrStoreLocal(index,value));break;
                    }
                    case >=0x06 and <=0x09:
                    {
                        var index=cil.OpCode-0x06;var v=New(localStorage[index].Size>0?CilStackKind.ManagedPointer:localStorage[index].Kind);instructions.Add(localStorage[index].Size>0?new ValueIrAddressOfLocal(v,index):new ValueIrLoadLocal(v,index));stack.Add(v);break;
                    }
                    case >=0x0a and <=0x0d:
                    {
                        var index=cil.OpCode-0x0a;var value=Pop(stack,cil);instructions.Add(localStorage[index].Size>0?new ValueIrStoreLocalStruct(index,value,localStorage[index].Size):new ValueIrStoreLocal(index,value));break;
                    }
                    case >=0x02 and <=0x05:
                    {
                        var v=New(ArgumentKind(method,cil.OpCode-0x02,analysis,cil));instructions.Add(new ValueIrLoadArgument(v,cil.OpCode-0x02));stack.Add(v);break;
                    }
                    case 0x0e or 0xfe09:
                    {
                        var index=(int)((cil.Operand as CilInteger)?.Value??throw new InvalidDataException($"Missing argument index at IL_{cil.Offset:x4}."));var v=New(ArgumentKind(method,index,analysis,cil));instructions.Add(new ValueIrLoadArgument(v,index));stack.Add(v);break;
                    }
                    case 0x10 or 0xfe0b:
                    {
                        var index=(int)((cil.Operand as CilInteger)?.Value??throw new InvalidDataException($"Missing argument index at IL_{cil.Offset:x4}."));instructions.Add(new ValueIrStoreArgument(index,Pop(stack,cil)));break;
                    }
                    case 0x0f or 0xfe0a:
                    {
                        var index=(int)((cil.Operand as CilInteger)?.Value??throw new InvalidDataException($"Missing argument index at IL_{cil.Offset:x4}."));var result=New(CilStackKind.ManagedPointer);instructions.Add(new ValueIrAddressOfArgument(result,index));stack.Add(result);break;
                    }
                    case 0x12 or 0xfe0d:
                    {
                        var index=(int)((cil.Operand as CilInteger)?.Value??throw new InvalidDataException($"Missing local index at IL_{cil.Offset:x4}."));var result=New(CilStackKind.ManagedPointer);instructions.Add(new ValueIrAddressOfLocal(result,index));stack.Add(result);break;
                    }
                    case 0x8c:
                    {
                        var type=resolveType(cil);var generic=type is null?resolveGenericTypeParameter(cil):null;var input=Pop(stack,cil);var result=New(CilStackKind.ObjectReference);
                        if(generic is { IsReference:true })instructions.Add(new ValueIrConvert(result,input));
                        else if(generic is { } rep)instructions.Add(new ValueIrBox(result,input,rep.TypeName??(rep.Size==8?"System.Int64":"System.Int32")));
                        else if(type=="System.Nullable`1")instructions.Add(new ValueIrBoxNullable(result,input,nullableValueSize(cil)));
                        else if(type is not null)instructions.Add(new ValueIrBox(result,input,type));
                        else throw new NotSupportedException($"Unable to resolve boxed type at IL_{cil.Offset:x4}.");
                        stack.Add(result);break;
                    }
                    case 0xa5:
                    {
                        var type=resolveType(cil)??throw new NotSupportedException($"Unable to resolve unboxed type at IL_{cil.Offset:x4}.");
                        var input=Pop(stack,cil);var representation=resolveGenericTypeParameter(cil);
                        var result=New(representation?.IsAggregate==true||valueLayout(type).Size>0&&representation is null?CilStackKind.ManagedPointer:type is "System.Single" or "System.Double"?CilStackKind.Float:ElementSize(type)==8?CilStackKind.I8:CilStackKind.I4);
                        instructions.Add(new ValueIrUnboxAny(result,input,type));stack.Add(result);break;
                    }
                    case 0x8d:
                    {
                        var length=Pop(stack,cil);var type=resolveType(cil);var generic=type is null?resolveGenericTypeParameter(cil):null;
                        if(type is null&&generic is null)throw new NotSupportedException($"Unable to resolve array element type at IL_{cil.Offset:x4}.");
                        var reference=generic?.IsReference??(type is not null&&valueLayout(type).Size==0&&IsReferenceType(type));var result=New(CilStackKind.ObjectReference);
                        var elementType=type??generic?.TypeName??"$generic";var elementSize=generic is { } g?(uint)g.Size:valueLayout(type!).Size>0?(uint)valueLayout(type!).Size:ElementSize(type!);
                        instructions.Add(new ValueIrNewArray(result,length,elementType,reference,elementSize));stack.Add(result);break;
                    }
                    case 0x8e:
                    {
                        var array=Pop(stack,cil);var result=New(CilStackKind.NativeInt);instructions.Add(new ValueIrArrayLength(result,array));stack.Add(result);break;
                    }
                    case 0x8f:
                    {
                        var index=Pop(stack,cil);var array=Pop(stack,cil);var type=resolveType(cil)??throw new NotSupportedException($"Unable to resolve array address element type at IL_{cil.Offset:x4}.");var result=New(CilStackKind.ManagedPointer);instructions.Add(new ValueIrArrayElementAddress(result,array,index,type));stack.Add(result);break;
                    }
                    case >=0x90 and <=0x9a:
                    {
                        var index=Pop(stack,cil);var array=Pop(stack,cil);var reference=cil.OpCode==0x9a;
                        var size=cil.OpCode switch { 0x90 or 0x91=>1, 0x92 or 0x93=>2, 0x96 or 0x99=>8, _=>4 };
                        var signed=cil.OpCode is 0x90 or 0x92 or 0x94 or 0x96 or 0x97;
                        var kind=reference?CilStackKind.ObjectReference:cil.OpCode is 0x98 or 0x99?CilStackKind.Float:size==8?CilStackKind.I8:CilStackKind.I4;var result=New(kind);
                        instructions.Add(new ValueIrLoadElement(result,array,index,size,reference,signed));stack.Add(result);break;
                    }
                    case >=0x9b and <=0xa2:
                    {
                        var value=Pop(stack,cil);var index=Pop(stack,cil);var array=Pop(stack,cil);var reference=cil.OpCode==0xa2;
                        var size=cil.OpCode switch { 0x9c=>1, 0x9d=>2, 0x9f or 0xa1=>8, _=>4 };
                        instructions.Add(new ValueIrStoreElement(array,index,value,size,reference));break;
                    }
                    case 0xa3:
                    {
                        var optional=resolveGenericTypeParameter(cil);if(optional is null&&resolveType(cil) is {} named){var layout=valueLayout(named);if(layout.Item1>0)optional=new GenericRepresentation(GenericRepresentationKind.ValueType,layout.Item1,layout.Item2,named);}var rep=optional??throw new NotSupportedException($"Unable to resolve array load at IL_{cil.Offset:x4}.");var index=Pop(stack,cil);var array=Pop(stack,cil);
                        var result=New(rep.StackKind);
                        instructions.Add(rep.IsAggregate?new ValueIrAggregateElement(result,array,index,rep.Size):new ValueIrLoadElement(result,array,index,rep.Size,rep.IsReference,rep.TypeName is not ("System.Byte" or "System.Boolean" or "System.Char" or "System.UInt16" or "System.UInt32" or "System.UInt64")));stack.Add(result);break;
                    }
                    case 0xa4:
                    {
                        var optional=resolveGenericTypeParameter(cil);if(optional is null&&resolveType(cil) is {} named){var layout=valueLayout(named);if(layout.Item1>0)optional=new GenericRepresentation(GenericRepresentationKind.ValueType,layout.Item1,layout.Item2,named);}var rep=optional??throw new NotSupportedException($"Unable to resolve array store at IL_{cil.Offset:x4}.");var value=Pop(stack,cil);var index=Pop(stack,cil);var array=Pop(stack,cil);
                        instructions.Add(rep.IsAggregate?new ValueIrStoreAggregateElement(array,index,value,rep.Size):new ValueIrStoreElement(array,index,value,rep.Size,rep.IsReference));break;
                    }
                    case 0xfe15:
                    {
                        var type=resolveType(cil);var generic=type is null?resolveGenericTypeParameter(cil):null;
                        if(type is null&&generic is null)throw new NotSupportedException($"Unable to resolve initobj type at IL_{cil.Offset:x4}.");
                        var address=Pop(stack,cil);
                        if(generic is { } rep){var zero=New(rep.Size==8?CilStackKind.I8:CilStackKind.I4);instructions.Add(new ValueIrConstant(zero,0));instructions.Add(new ValueIrStoreIndirect(address,zero,rep.Size,rep.ContainsReferences));}
                        else instructions.Add(new ValueIrInitObject(address,type!));break;
                    }
                    case 0x71:
                    {
                        var address=Pop(stack,cil);var type=resolveType(cil);var rep=resolveGenericTypeParameter(cil);var layout=type is null?(rep?.Size??4,null):valueLayout(type);
                        if(rep?.IsAggregate==true||rep is null&&layout.Item1>0){var value=New(CilStackKind.ManagedPointer);instructions.Add(new ValueIrConvert(value,address));stack.Add(value);}
                        else {var value=New(rep?.StackKind??CilStackKind.I4);instructions.Add(new ValueIrLoadIndirect(value,address,rep?.Size??4,rep?.IsReference==true));stack.Add(value);}
                        break;
                    }
                    case 0x70 or 0x81:
                    {
                        var representation=resolveGenericTypeParameter(cil);
                        var source=Pop(stack,cil);var destination=Pop(stack,cil);
                        if(cil.OpCode==0x81&&representation is {} scalar&&!scalar.IsAggregate)
                            instructions.Add(new ValueIrStoreIndirect(destination,source,scalar.Size,scalar.IsReference));
                        else {
                            var type=representation?.TypeName??resolveType(cil)??throw new NotSupportedException($"Unable to resolve cpobj type at IL_{cil.Offset:x4}.");
                            instructions.Add(new ValueIrCopyObject(destination,source,type,representation?.Size??(type=="System.Nullable`1"?AlignNullable(nullableValueSize(cil)):0)));
                        }
                        break;
                    }
                    case >=0x46 and <=0x4c or 0x4e or 0x4f or 0x50:
                    {
                        var address=Pop(stack,cil);var reference=cil.OpCode==0x50;var size=cil.OpCode is 0x46 or 0x47?1:cil.OpCode is 0x48 or 0x49?2:cil.OpCode is 0x4c or 0x4f?8:4;var result=New(reference?CilStackKind.ObjectReference:cil.OpCode is 0x4e or 0x4f?CilStackKind.Float:cil.OpCode==0x4c?CilStackKind.I8:CilStackKind.I4);instructions.Add(new ValueIrLoadIndirect(result,address,size,reference,cil.OpCode is not (0x47 or 0x49 or 0x4b)));stack.Add(result);break;
                    }
                    case >=0x51 and <=0x57:
                    {
                        var value=Pop(stack,cil);var address=Pop(stack,cil);var size=cil.OpCode==0x52?1:cil.OpCode==0x53?2:cil.OpCode is 0x55 or 0x57?8:4;instructions.Add(new ValueIrStoreIndirect(address,value,size,value.Kind==IrValueKind.ObjectReference));break;
                    }
                    case >=0x67 and <=0x6e or 0x76 or 0xd1 or 0xd2 or 0xd3 or 0xe0:
                    {
                        var input=Pop(stack,cil);var result=New(ResultKind(analysis,cil));instructions.Add(new ValueIrConvert(result,input,cil.OpCode));stack.Add(result);break;
                    }
                    case 0x25:
                    {
                        var value=Pop(stack,cil);stack.Add(value);stack.Add(value);break;
                    }
                    case 0x26:
                        Pop(stack,cil);break;
                    case 0xfe01 or 0xfe02 or 0xfe03 or 0xfe04 or 0xfe05:
                    {
                        var right=Pop(stack,cil);var left=Pop(stack,cil);var result=New(CilStackKind.I4);var op=cil.OpCode switch{0xfe01=>"ceq",0xfe02=>"cgt",0xfe03=>"cgt.un",0xfe04=>"clt",_=>"clt.un"};
                        instructions.Add(new ValueIrBinary(result,op,left,right));stack.Add(result);break;
                    }
                    case >=0x58 and <=0x64:
                    {
                        var right=Pop(stack,cil);var left=Pop(stack,cil);var result=New(cil.OpCode is >=0x62 and <=0x64?Unmap(left.Kind):Merge(left.Kind,right.Kind));
                        instructions.Add(new ValueIrBinary(result,cil.OpCode switch{0x58=>"add",0x59=>"sub",0x5a=>"mul",0x5b=>"div",0x5c=>"div.un",0x5d=>"rem",0x5e=>"rem.un",0x5f=>"and",0x60=>"or",0x61=>"xor",0x62=>"shl",0x63=>"shr",_=>"shr.un"},left,right));stack.Add(result);break;
                    }
                    case 0x65 or 0x66:{var input=Pop(stack,cil);var unary=New(Unmap(input.Kind));instructions.Add(new ValueIrUnary(unary,cil.OpCode==0x65?"neg":"not",input));stack.Add(unary);break;}
                    case 0x74 or 0x75:
                    {
                        var shape=shapedArray?.Invoke(cil);var type=shape is not null?"System.Array":resolveType(cil)??throw new NotSupportedException($"Unable to resolve type test at IL_{cil.Offset:x4}.");var obj=Pop(stack,cil);var result=New(CilStackKind.ObjectReference);instructions.Add(new ValueIrTypeTest(result,obj,type,cil.OpCode==0x74,shape));stack.Add(result);break;
                    }
                    case 0xd0:{var data=New(CilStackKind.NativeInt);instructions.Add(new ValueIrDataToken(data,fieldData(cil)));stack.Add(data);break;}
                    case 0x72:
                    {
                        var text=resolveString(cil)??throw new InvalidDataException($"Missing user string at IL_{cil.Offset:x4}.");var value=New(CilStackKind.ObjectReference);instructions.Add(new ValueIrLoadString(value,text));stack.Add(value);break;
                    }
                    case 0xfe06 or 0xfe07:
                    {
                        var target=resolveCall(cil)??throw new NotSupportedException($"Unresolved function pointer at IL_{cil.Offset:x4}.");IrValue? obj=cil.OpCode==0xfe07?Pop(stack,cil):null;var value=New(CilStackKind.NativeInt);instructions.Add(new ValueIrLoadFunction(value,target.Key,cil.OpCode==0xfe07&&target.IsVirtual,obj));stack.Add(value);break;
                    }
                    case 0x28 or 0x6f:
                    {
                        var ik=intrinsic(cil);
                        var constraint=constrained; constrained=null;
                        if(ik is IntrinsicKind.ShapedArrayGet or IntrinsicKind.ShapedArraySet or IntrinsicKind.ShapedArrayAddress){
                            var shape=shapedArray!(cil)!;var rep=shape.Element;IrValue? stored=ik==IntrinsicKind.ShapedArraySet?Pop(stack,cil):null;
                            var indices=new IrValue[shape.Rank];for(int n=indices.Length-1;n>=0;n--)indices[n]=Pop(stack,cil);var array=Pop(stack,cil);var address=New(CilStackKind.ManagedPointer);
                            if(stored is {} referenceValue&&rep.IsReference){instructions.Add(new ValueIrShapedArrayStoreReference(array,indices,referenceValue));break;}
                            instructions.Add(new ValueIrShapedArrayAddress(address,array,indices,ik==IntrinsicKind.ShapedArrayAddress&&rep.IsReference?rep.TypeName??"System.Object":null));
                            if(stored is {} source){if(rep.IsAggregate)instructions.Add(new ValueIrCopyObject(address,source,rep.TypeName!,rep.Size));else instructions.Add(new ValueIrStoreIndirect(address,source,rep.Size,rep.IsReference));}
                            else if(ik==IntrinsicKind.ShapedArrayAddress||rep.IsAggregate)stack.Add(address);
                            else {var loaded=New(rep.StackKind);instructions.Add(new ValueIrLoadIndirect(loaded,address,rep.Size,rep.IsReference,rep.TypeName is not ("System.Byte" or "System.UInt16" or "System.Char" or "System.Boolean" or "System.UInt32" or "System.UInt64")));stack.Add(loaded);}
                            break;
                        }
                        if(ik==IntrinsicKind.InitializeArray){var data=Pop(stack,cil);var array=Pop(stack,cil);instructions.Add(new ValueIrInitializeArray(array,data));break;}
                        if(ik==IntrinsicKind.NativeComparison)
                        {
                            var comparisonTarget=resolveCall(cil)??throw new NotSupportedException("Comparison binding unresolved.");
                            var rep=genericArguments(cil).Single();var comparisonArgs=new IrValue[comparisonTarget.ParameterCount];
                            for(var n=comparisonArgs.Length-1;n>=0;n--)comparisonArgs[n]=Pop(stack,cil);
                            var comparisonResult=New(CilStackKind.I4);instructions.Add(new ValueIrDefaultComparison(comparisonResult,comparisonTarget.Key.Name,rep,comparisonArgs));stack.Add(comparisonResult);break;
                        }
                        if(ik==IntrinsicKind.NativeStorage)
                        {
                            var storageTarget=resolveCall(cil)??throw new NotSupportedException("Native storage binding is unresolved.");
                            var storageArgs=new List<IrValue>();for(var n=0;n<storageTarget.ParameterCount;n++)storageArgs.Add(Pop(stack,cil));storageArgs.Reverse();
                            IrValue? storageResult=storageTarget.ReturnsValue?New(storageTarget.Abi?.Return??CilStackKind.NativeInt):null;
                            instructions.Add(new ValueIrNativeStorage(storageResult,storageTarget.Key.Name,storageArgs));if(storageResult is {} value)stack.Add(value);break;
                        }
                        if(constraint is not null&&resolveType(constraint)=="System.ArraySegment`1+Enumerator"&&resolveCall(cil)?.Key.Name=="Dispose") { Pop(stack,cil);break; }
                        if(ik==IntrinsicKind.ObjectToString) {
                            var input=Pop(stack,cil);var value=New(CilStackKind.ObjectReference);var ct=constraint is null?null:resolveType(constraint);
                            if(ct=="System.Nullable`1"){
                                var element=genericArguments(constraint!).Single();
                                if(element.TypeName is "System.Single" or "System.Double"||element.IsAggregate)throw new NotSupportedException("Nullable.ToString currently requires an integer, Boolean or Char payload.");
                                instructions.Add(new ValueIrPrimitiveToString(value,input,element.TypeName??"System.Int32",Nullable:true));stack.Add(value);break;
                            }
                            if(input.Kind==IrValueKind.ManagedPointer&&ct is "System.Int32" or "System.UInt32" or "System.Int64" or "System.UInt64" or "System.Byte" or "System.SByte" or "System.Int16" or "System.UInt16" or "System.Single" or "System.Double" or "System.Boolean" or "System.Char")instructions.Add(new ValueIrPrimitiveToString(value,input,ct));
                            else {
                                if(input.Kind==IrValueKind.ManagedPointer&&constraint is not null){
                                    var rep=resolveGenericTypeParameter(constraint);var layout=ct is null?(Size:0,References:(IReadOnlyList<int>?)null):valueLayout(ct);
                                    if(rep?.IsReference==true||rep is null&&layout.Size==0){var obj=New(CilStackKind.ObjectReference);instructions.Add(new ValueIrLoadIndirect(obj,input,4,true));input=obj;}
                                    else {var obj=New(CilStackKind.ObjectReference);instructions.Add(new ValueIrBox(obj,input,rep?.TypeName??ct!));input=obj;}
                                }
                                instructions.Add(new ValueIrObjectText(value,input,cil.OpCode==0x28));
                            }
                            stack.Add(value);break;
                        }
                        if(ik is IntrinsicKind.ObjectGetHashCode or IntrinsicKind.ObjectEquals or IntrinsicKind.ObjectStaticEquals){
                            var other=ik!=IntrinsicKind.ObjectGetHashCode?Pop(stack,cil):(IrValue?)null;
                            var input=Pop(stack,cil);var value=New(CilStackKind.I4);var constrainedType=constraint is null?null:resolveType(constraint);
                            if(input.Kind==IrValueKind.ManagedPointer&&constrainedType=="System.Nullable`1"){
                                instructions.Add(other is {} o?new ValueIrNullableEquals(value,input,o,nullableValueSize(constraint!)):new ValueIrNullableHash(value,input,nullableValueSize(constraint!)));
                            }else if(input.Kind==IrValueKind.ManagedPointer&&constraint is not null){
                                var rep=resolveGenericTypeParameter(constraint);
                                if(rep is null&&constrainedType is {} ct){var layout=valueLayout(ct);rep=new GenericRepresentation(layout.Size>0?GenericRepresentationKind.ValueType:IsReferenceType(ct)?GenericRepresentationKind.PointerSized:GenericRepresentationKind.ValueType,layout.Size>0?layout.Size:(int)ElementSize(ct),IsReferenceType(ct)&&layout.Size==0?new[]{0}:layout.References,ct);}
                                if(rep is null)throw new NotSupportedException("Unresolved constrained object operation.");
                                if(other is null&&(!rep.Value.IsReference)){
                                    var data=input;if(!rep.Value.IsAggregate){data=New(rep.Value.StackKind);instructions.Add(new ValueIrLoadIndirect(data,input,rep.Value.Size,false));}
                                    instructions.Add(new ValueIrDefaultComparison(value,"Hash",rep.Value,new[]{data}));
                                }else{
                                    var boxed=New(CilStackKind.ObjectReference);
                                    if(rep.Value.IsReference)instructions.Add(new ValueIrLoadIndirect(boxed,input,rep.Value.Size,true));
                                    else {var data=input;if(!rep.Value.IsAggregate){data=New(rep.Value.StackKind);instructions.Add(new ValueIrLoadIndirect(data,input,rep.Value.Size,false));}instructions.Add(new ValueIrBox(boxed,data,rep.Value.TypeName??"System.Int32"));}
                                    instructions.Add(other is {} o?new ValueIrObjectEquals(value,boxed,o):new ValueIrObjectHash(value,boxed));
                                }
                            }else instructions.Add(other is {} o?new ValueIrObjectEquals(value,input,o,ik==IntrinsicKind.ObjectEquals,ik==IntrinsicKind.ObjectEquals&&cil.OpCode==0x28):new ValueIrObjectHash(value,input,cil.OpCode==0x28));
                            stack.Add(value);break;
                        }
                        if(ik == IntrinsicKind.ArrayClone)
                        {
                            var array=Pop(stack,cil);var value=New(CilStackKind.ObjectReference);
                            instructions.Add(new ValueIrArrayOperation(value,ik.ToString(),new[]{array}));stack.Add(value);break;
                        }
                        if(ik is IntrinsicKind.ArrayLength or IntrinsicKind.ArrayLongLength or IntrinsicKind.ArrayRank)
                        {
                            var array=Pop(stack,cil);var value=New(ik==IntrinsicKind.ArrayLongLength?CilStackKind.I8:CilStackKind.I4);
                            instructions.Add(new ValueIrArrayOperation(value,ik.ToString(),new[]{array}));stack.Add(value);break;
                        }
                        if(ik is IntrinsicKind.ArrayGetLength or IntrinsicKind.ArrayGetLowerBound or IntrinsicKind.ArrayGetUpperBound)
                        {
                            var dimension=Pop(stack,cil);var array=Pop(stack,cil);var value=New(CilStackKind.I4);
                            instructions.Add(new ValueIrArrayOperation(value,ik.ToString(),new[]{array,dimension}));stack.Add(value);break;
                        }
                        if(ik is IntrinsicKind.ArrayClear or IntrinsicKind.ArrayCopy)
                        {
                            var effect=resolveCallEffect(cil)??throw new InvalidDataException($"Missing array stack effect at IL_{cil.Offset:x4}.");var arrayArgs=new List<IrValue>();
                            for(var n=0;n<effect.PopCount;n++)arrayArgs.Add(Pop(stack,cil));arrayArgs.Reverse();
                            instructions.Add(new ValueIrArrayOperation(null,ik.ToString(),arrayArgs));break;
                        }
                        if(ik is IntrinsicKind.ArrayInterfaceCount or IntrinsicKind.ArrayInterfaceIsReadOnly)
                        {
                            var array=Pop(stack,cil);var value=New(CilStackKind.I4);
                            instructions.Add(new ValueIrArrayOperation(value,ik.ToString(),new[]{array},InterfaceTarget:resolveCall(cil)?.Key));stack.Add(value);break;
                        }
                        if(ik is IntrinsicKind.ArrayInterfaceItemGet or IntrinsicKind.ArrayInterfaceContains or IntrinsicKind.ArrayInterfaceIndexOf)
                        {
                            var arg=Pop(stack,cil);var array=Pop(stack,cil);var ga=genericArguments(cil);var rep=ga.Count>0?ga[0]:new GenericRepresentation(GenericRepresentationKind.PointerSized,4);
                            var value=New(ik==IntrinsicKind.ArrayInterfaceItemGet?(rep.ContainsReferences?CilStackKind.ObjectReference:rep.Size==8?CilStackKind.I8:CilStackKind.I4):CilStackKind.I4);
                            instructions.Add(new ValueIrArrayOperation(value,ik.ToString(),new[]{array,arg},rep.Size,rep.ContainsReferences,resolveCall(cil)?.Key));stack.Add(value);break;
                        }
                        if(ik==IntrinsicKind.ArrayInterfaceItemSet)
                        {
                            var valueArg=Pop(stack,cil);var index=Pop(stack,cil);var array=Pop(stack,cil);var ga=genericArguments(cil);var rep=ga.Count>0?ga[0]:new GenericRepresentation(GenericRepresentationKind.PointerSized,4);
                            instructions.Add(new ValueIrArrayOperation(null,ik.ToString(),new[]{array,index,valueArg},rep.Size,rep.ContainsReferences,resolveCall(cil)?.Key));break;
                        }
                        if(ik==IntrinsicKind.ArrayIndexOf)
                        {
                            var effect=resolveCallEffect(cil)??throw new InvalidDataException($"Missing Array.IndexOf stack effect at IL_{cil.Offset:x4}.");var arrayArgs=new List<IrValue>();
                            for(var n=0;n<effect.PopCount;n++)arrayArgs.Add(Pop(stack,cil));arrayArgs.Reverse();
                            var ga=genericArguments(cil);var rep=ga.Count>0?ga[0]:new GenericRepresentation(GenericRepresentationKind.PointerSized,4);
                            var value=New(CilStackKind.I4);instructions.Add(new ValueIrArrayOperation(value,"ArrayIndexOf",arrayArgs,rep.Size,rep.ContainsReferences));stack.Add(value);break;
                        }
                        if(ik==IntrinsicKind.StringLength){var str=Pop(stack,cil);var value=New(CilStackKind.I4);instructions.Add(new ValueIrStringLength(value,str));stack.Add(value);break;}
                        if(ik is IntrinsicKind.PrimitiveToString or IntrinsicKind.PrimitiveToStringProvider)
                        {
                            var arity=resolveCallEffect(cil)!.PopCount;var provider=ik==IntrinsicKind.PrimitiveToStringProvider?Pop(stack,cil):(IrValue?)null;if(provider!=null)arity--;var format=arity==2?Pop(stack,cil):(IrValue?)null;var input=Pop(stack,cil);var value=New(CilStackKind.ObjectReference);
                            var primitiveType=resolveType(cil)??resolveCall(cil)?.Key.TypeName??throw new InvalidDataException($"Cannot resolve primitive ToString receiver at IL_{cil.Offset:x4}.");
                            instructions.Add(new ValueIrPrimitiveToString(value,input,primitiveType,format,provider));stack.Add(value);break;
                        }
                        if(ik==IntrinsicKind.StringCharAt){var index=Pop(stack,cil);var str=Pop(stack,cil);var value=New(CilStackKind.I4);instructions.Add(new ValueIrStringOperation(value,"charAt",new[]{str,index}));stack.Add(value);break;}
                        if(ik is IntrinsicKind.StringInstanceEquals or IntrinsicKind.StringEquals or IntrinsicKind.StringNotEquals or IntrinsicKind.StringStartsWith or IntrinsicKind.StringEndsWith or IntrinsicKind.StringContains or IntrinsicKind.StringIndexOf or IntrinsicKind.StringConcat)
                        {
                            var right=Pop(stack,cil);var left=Pop(stack,cil);var kind=ik==IntrinsicKind.StringConcat?CilStackKind.ObjectReference:CilStackKind.I4;var value=New(kind);
                            instructions.Add(new ValueIrStringOperation(value,ik.ToString(),new[]{left,right}));stack.Add(value);break;
                        }
                        if(ik==IntrinsicKind.StringSubstring)
                        {
                            var effect=resolveCallEffect(cil)??throw new InvalidDataException($"Missing substring stack effect at IL_{cil.Offset:x4}.");var substringArgs=new List<IrValue>();
                            for(var n=0;n<effect.PopCount;n++)substringArgs.Add(Pop(stack,cil));substringArgs.Reverse();var value=New(CilStackKind.ObjectReference);
                            instructions.Add(new ValueIrStringOperation(value,substringArgs.Count==2?"substring1":"substring2",substringArgs));stack.Add(value);break;
                        }
                        if(ik==IntrinsicKind.ExceptionMessage){var exception=Pop(stack,cil);var value=New(CilStackKind.ObjectReference);instructions.Add(new ValueIrExceptionMessage(value,exception));stack.Add(value);break;}
                        if(ik==IntrinsicKind.NullableConstructor){var size=nullableValueSize(cil);var value=Pop(stack,cil);var address=Pop(stack,cil);instructions.Add(new ValueIrNullableInit(address,value,size));break;}
                        if(ik==IntrinsicKind.NullableHasValue){var address=Pop(stack,cil);var value=New(CilStackKind.I4);instructions.Add(new ValueIrNullableHasValue(value,address));stack.Add(value);break;}
                        if(ik is IntrinsicKind.NullableValue or IntrinsicKind.NullableGetValueOrDefault){var size=nullableValueSize(cil);var address=Pop(stack,cil);var value=New(size==8?CilStackKind.I8:CilStackKind.I4);instructions.Add(new ValueIrNullableGetValue(value,address,size,ik==IntrinsicKind.NullableValue));stack.Add(value);break;}
                        if(ik==IntrinsicKind.NullableGetValueOrDefaultValue){var size=nullableValueSize(cil);var fallback=Pop(stack,cil);var address=Pop(stack,cil);var value=New(size==8?CilStackKind.I8:CilStackKind.I4);instructions.Add(new ValueIrNullableGetValueOrDefault(value,address,fallback,size));stack.Add(value);break;}
                        if(ik==IntrinsicKind.NullableEquals){var size=nullableValueSize(cil);var other=Pop(stack,cil);var address=Pop(stack,cil);var value=New(CilStackKind.I4);instructions.Add(new ValueIrNullableEquals(value,address,other,size));stack.Add(value);break;}
                        if(ik==IntrinsicKind.NullableGetHashCode){var size=nullableValueSize(cil);var address=Pop(stack,cil);var value=New(CilStackKind.I4);instructions.Add(new ValueIrNullableHash(value,address,size));stack.Add(value);break;}
                        if(ik==IntrinsicKind.KeyValuePairConstructor){var a=genericArguments(cil);var second=Pop(stack,cil);var first=Pop(stack,cil);var address=Pop(stack,cil);var a0=a.Count>0?a[0]:new GenericRepresentation(GenericRepresentationKind.PointerSized,4);var a1=a.Count>1?a[1]:new GenericRepresentation(GenericRepresentationKind.PointerSized,4);var secondOffset=Align(a0.Size,Math.Min(Math.Max(a1.Size,1),8));instructions.Add(new ValueIrStructStore(address,0,first,a0.Size,a0.ContainsReferences));instructions.Add(new ValueIrStructStore(address,secondOffset,second,a1.Size,a1.ContainsReferences));break;}
                        if(ik is IntrinsicKind.KeyValuePairKey or IntrinsicKind.KeyValuePairValue){var a=genericArguments(cil);var index=ik==IntrinsicKind.KeyValuePairKey?0:1;var rep=a.Count>index?a[index]:new GenericRepresentation(GenericRepresentationKind.PointerSized,4);var offset=index==0?0:Align(a[0].Size,Math.Min(Math.Max(rep.Size,1),8));var address=Pop(stack,cil);var value=New(rep.ContainsReferences?CilStackKind.ObjectReference:rep.Size==8?CilStackKind.I8:CilStackKind.I4);instructions.Add(new ValueIrStructLoad(value,address,offset,rep.Size,rep.ContainsReferences));stack.Add(value);break;}
                        if(ik==IntrinsicKind.ArraySegmentConstructor){var segmentCount=Pop(stack,cil);var offset=Pop(stack,cil);var array=Pop(stack,cil);var address=Pop(stack,cil);instructions.Add(new ValueIrStructStore(address,0,array,8,true));instructions.Add(new ValueIrStructStore(address,8,offset,4,false));instructions.Add(new ValueIrStructStore(address,12,segmentCount,4,false));break;}
                        if(ik is IntrinsicKind.ArraySegmentArray or IntrinsicKind.ArraySegmentOffset or IntrinsicKind.ArraySegmentCount){var address=Pop(stack,cil);var isArray=ik==IntrinsicKind.ArraySegmentArray;var offset=ik==IntrinsicKind.ArraySegmentOffset?8:ik==IntrinsicKind.ArraySegmentCount?12:0;var value=New(isArray?CilStackKind.ObjectReference:CilStackKind.I4);instructions.Add(new ValueIrStructLoad(value,address,offset,4,isArray));stack.Add(value);break;}
                        if(ik==IntrinsicKind.ArraySegmentItem){var a=genericArguments(cil);var rep=a.Count>0?a[0]:new GenericRepresentation(GenericRepresentationKind.PointerSized,4);var index=Pop(stack,cil);var address=Pop(stack,cil);var value=New(rep.ContainsReferences?CilStackKind.ObjectReference:rep.Size==8?CilStackKind.I8:CilStackKind.I4);instructions.Add(new ValueIrArraySegmentItem(value,address,index,rep.Size,rep.ContainsReferences));stack.Add(value);break;}
                        if(ik==IntrinsicKind.ArraySegmentGetEnumerator){var segment=Pop(stack,cil);var value=New(CilStackKind.ManagedPointer);instructions.Add(new ValueIrArraySegmentGetEnumerator(value,segment));stack.Add(value);break;}
                        if(ik==IntrinsicKind.ArraySegmentEnumeratorMoveNext){var address=Pop(stack,cil);var value=New(CilStackKind.I4);instructions.Add(new ValueIrEnumeratorMoveNext(value,address));stack.Add(value);break;}
                        if(ik==IntrinsicKind.ArraySegmentEnumeratorCurrent){var a=genericArguments(cil);var rep=a.Count>0?a[0]:new GenericRepresentation(GenericRepresentationKind.PointerSized,4);var address=Pop(stack,cil);var value=New(rep.ContainsReferences?CilStackKind.ObjectReference:rep.Size==8?CilStackKind.I8:CilStackKind.I4);instructions.Add(new ValueIrEnumeratorCurrent(value,address,rep.Size,rep.ContainsReferences));stack.Add(value);break;}
                        if(ik==IntrinsicKind.ArraySegmentEnumeratorDispose){Pop(stack,cil);break;}
                        if(ik==IntrinsicKind.GameCubeWriteLine){instructions.Add(new ValueIrConsoleWriteLine(Pop(stack,cil)));break;}
                        if(ik==IntrinsicKind.GameCubeReadButtonsDown){var port=Pop(stack,cil);var value=New(CilStackKind.I4);instructions.Add(new ValueIrReadButtonsDown(value,port));stack.Add(value);break;}
                        if(ignoreCall(cil)){Pop(stack,cil);break;}
                        var target=constraint is not null?constrainedMethod(constraint,resolveCall(cil)?.Key.Name??"")??resolveCall(cil):resolveCall(cil);
                        if(target is null)
                        {
                            var effect=resolveCallEffect(cil)??throw new NotSupportedException($"Unresolved call at IL_{cil.Offset:x4}.");
                            for(var ai=effect.PopCount-1;ai>=0;ai--)Pop(stack,cil);
                            IrValue? externalResult=null;if(effect.PushKind is { } push){var value=new IrValue(nextValue++,Map(push));externalResult=value;stack.Add(value);}
                            instructions.Add(new ValueIrOpaqueStackEffect(effect.PopCount,externalResult is { } er?[er]:[],cil.OpCode));break;
                        }
                        var count=target.ParameterCount+(target.IsStatic?0:1);var args=new IrValue[count];
                        for(var ai=count-1;ai>=0;ai--)args[ai]=Pop(stack,cil);
                        // A constrained reference receiver is an address of an object
                        // reference, not a value-type receiver for a direct call.
                        var referenceConstraint=constraint is not null&&
                            (resolveGenericTypeParameter(constraint)?.IsReference??
                             (resolveType(constraint) is {} receiverType&&valueLayout(receiverType).Size==0&&IsReferenceType(receiverType)));
                        if(referenceConstraint&&!target.IsStatic)
                        {
                            var receiver=New(CilStackKind.ObjectReference);
                            instructions.Add(new ValueIrLoadIndirect(receiver,args[0],4,true));
                            args[0]=receiver;
                        }
                        IrValue? result=null;if(target.ReturnsValue){var value=New(ResultKind(analysis,cil));result=value;stack.Add(value);}
                        if(target.DeclaringTypeIsDelegate&&target.Key.Name=="Invoke"){instructions.Add(new ValueIrDelegateInvoke(result,args[0],args.Skip(1).ToArray()));break;}
                        var interfaceCall=cil.OpCode==0x6f&&target.DeclaringTypeIsInterface; instructions.Add(new ValueIrCall(result,target.Key,args,cil.OpCode==0x6f&&target.IsVirtual&&(constraint is null||referenceConstraint),interfaceCall&&(constraint is null||referenceConstraint),interfaceCall&&target.Key.TypeName=="System.Collections.Generic.IEnumerable`1"&&target.Key.Name=="GetEnumerator"?arrayEnumerator(cil):null));break;
                    }
                    case 0x73:
                    {
                        var ik=intrinsic(cil);
                        if(ik==IntrinsicKind.ShapedArrayConstructor){var shape=shapedArray!(cil)!;var shapeArgs=new IrValue[shape.Parameters];for(int n=shapeArgs.Length-1;n>=0;n--)shapeArgs[n]=Pop(stack,cil);var result=New(CilStackKind.ObjectReference);instructions.Add(new ValueIrNewShapedArray(result,shape,shapeArgs));stack.Add(result);break;}
                        if(ik==IntrinsicKind.StringFromChars)
                        {
                            var effect=resolveCallEffect(cil)!;
                            if(effect.PopCount==1){var chars=Pop(stack,cil);var fromArray=New(CilStackKind.ObjectReference);instructions.Add(new ValueIrNativeStorage(fromArray,"FromCharArray",new[]{chars}));stack.Add(fromArray);break;}
                            if(effect.PopCount==2){var count=Pop(stack,cil);var character=Pop(stack,cil);var repeated=New(CilStackKind.ObjectReference);instructions.Add(new ValueIrNativeStorage(repeated,"RepeatChar",new[]{character,count}));stack.Add(repeated);break;}
                            IrValue characters,offset,length;
                            if(effect.PopCount==3){length=Pop(stack,cil);offset=Pop(stack,cil);characters=Pop(stack,cil);}else{characters=Pop(stack,cil);offset=New(CilStackKind.I4);instructions.Add(new ValueIrConstant(offset,0));length=New(CilStackKind.I4);instructions.Add(new ValueIrArrayLength(length,characters));}
                            var text=New(CilStackKind.ObjectReference);instructions.Add(new ValueIrNativeStorage(text,"FromChars",new[]{characters,offset,length}));stack.Add(text);break;
                        }
                        if(ik==IntrinsicKind.NullableConstructor)
                        {
                            var size=nullableValueSize(cil);var input=Pop(stack,cil);var hasValue=New(CilStackKind.I4);
                            instructions.Add(new ValueIrConstant(hasValue,1));var nullableValue=New(CilStackKind.ManagedPointer);
                            instructions.Add(new ValueIrNewStruct(nullableValue,AlignNullable(size),new[]{(0,hasValue,1,false),(4,input,size,false)}));stack.Add(nullableValue);break;
                        }
                        if(ik==IntrinsicKind.ExceptionConstructor)
                        {
                            if(resolveType(cil)=="Dolphin.Network.SocketException"){
                                var nativeResult=Pop(stack,cil);var nativeError=Pop(stack,cil);var nativeException=New(CilStackKind.ObjectReference);
                                instructions.Add(new ValueIrNativeStorage(nativeException,"NetFailure",new[]{nativeError,nativeResult}));stack.Add(nativeException);break;
                            }
                            var effect=resolveCallEffect(cil)??throw new InvalidDataException($"Missing exception constructor signature at IL_{cil.Offset:x4}.");
                            IrValue? message=null;
                            for(var ai=effect.PopCount-1;ai>=0;ai--){var arg=Pop(stack,cil);if(ai==0&&arg.Kind==IrValueKind.ObjectReference)message=arg;}
                            var type=resolveType(cil)??"System.Exception";var exceptionValue=New(CilStackKind.ObjectReference);
                            instructions.Add(new ValueIrNewException(exceptionValue,type,message));stack.Add(exceptionValue);break;
                        }
                        if(ik==IntrinsicKind.KeyValuePairConstructor){var a=genericArguments(cil);var second=Pop(stack,cil);var first=Pop(stack,cil);var a0=a.Count>0?a[0]:new GenericRepresentation(GenericRepresentationKind.PointerSized,4);var a1=a.Count>1?a[1]:new GenericRepresentation(GenericRepresentationKind.PointerSized,4);var secondOffset=Align(a0.Size,Math.Min(Math.Max(a1.Size,1),8));var pairValue=New(CilStackKind.ManagedPointer);instructions.Add(new ValueIrNewStruct(pairValue,secondOffset+a1.Size,new[]{(0,first,a0.Size,a0.ContainsReferences),(secondOffset,second,a1.Size,a1.ContainsReferences)}));stack.Add(pairValue);break;}
                        if(ik==IntrinsicKind.ArraySegmentConstructor){var segmentCount=Pop(stack,cil);var offset=Pop(stack,cil);var array=Pop(stack,cil);var segmentValue=New(CilStackKind.ManagedPointer);instructions.Add(new ValueIrNewStruct(segmentValue,16,new[]{(0,array,8,true),(8,offset,4,false),(12,segmentCount,4,false)}));stack.Add(segmentValue);break;}
                        var target=resolveCall(cil)??throw new NotSupportedException($"Unresolved constructor at IL_{cil.Offset:x4}.");
                        var layout=valueLayout(target.Key.TypeName);var args=new IrValue[target.ParameterCount];for(var ai=args.Length-1;ai>=0;ai--)args[ai]=Pop(stack,cil);var value=New(layout.Size>0?CilStackKind.ManagedPointer:CilStackKind.ObjectReference);
                        if(target.DeclaringTypeIsDelegate&&args.Length==2)instructions.Add(new ValueIrNewDelegate(value,args[0],args[1]));
                        else instructions.Add(layout.Size>0?new ValueIrValueConstructor(value,target.Key.TypeName,target.Key,args,layout.Size,layout.References):new ValueIrNewObject(value,target.Key.TypeName,target.Key,args));
                        stack.Add(value);break;
                    }
                    case 0x7b or 0x7c:
                    {
                        var field=resolveField(cil)??throw new NotSupportedException($"Unresolved field in {method.Key} at IL_{cil.Offset:x4}.");var obj=Pop(stack,cil);var value=New(cil.OpCode==0x7c||field.StorageSize>0?CilStackKind.ManagedPointer:field.IsReference?CilStackKind.ObjectReference:field.Representation?.TypeName is "System.Single" or "System.Double"?CilStackKind.Float:field.Size==8?CilStackKind.I8:CilStackKind.I4);instructions.Add(new ValueIrLoadField(value,obj,field.DeclaringType,field.Name,cil.OpCode==0x7c));stack.Add(value);break;
                    }
                    case 0x7d:
                    {
                        var field=resolveField(cil)??throw new NotSupportedException($"Unresolved field in {method.Key} at IL_{cil.Offset:x4}.");var value=Pop(stack,cil);var obj=Pop(stack,cil);instructions.Add(new ValueIrStoreField(obj,value,field.DeclaringType,field.Name));break;
                    }
                    case 0x7f:{var field=resolveField(cil)??throw new NotSupportedException("Unresolved static field address.");var address=New(CilStackKind.ManagedPointer);instructions.Add(new ValueIrLoadStaticField(address,field.DeclaringType,field.Name,true));stack.Add(address);break;}
                    case 0x7e:
                    {
                        var field=resolveField(cil)??throw new NotSupportedException($"Unresolved static field at IL_{cil.Offset:x4}.");var value=New(field.StorageSize>0?CilStackKind.ManagedPointer:field.IsReference?CilStackKind.ObjectReference:field.Representation?.TypeName is "System.Single" or "System.Double"?CilStackKind.Float:field.Size==8?CilStackKind.I8:CilStackKind.I4);instructions.Add(new ValueIrLoadStaticField(value,field.DeclaringType,field.Name));stack.Add(value);break;
                    }
                    case 0x80:
                    {
                        var field=resolveField(cil)??throw new NotSupportedException($"Unresolved static field at IL_{cil.Offset:x4}.");instructions.Add(new ValueIrStoreStaticField(Pop(stack,cil),field.DeclaringType,field.Name));break;
                    }
                    case 0x2b or 0x38:
                        terminator=new ValueIrJump(Target(blocks,cil));break;
                    case 0xdc:
                    {
                        var region=exceptionRegions.FirstOrDefault(r=>r.Kind==System.Reflection.Metadata.ExceptionRegionKind.Finally && cil.Offset>=r.HandlerOffset && cil.Offset<r.HandlerOffset+r.HandlerLength);
                        if(region.Kind!=System.Reflection.Metadata.ExceptionRegionKind.Finally)throw new InvalidDataException($"endfinally outside finally at IL_{cil.Offset:x4}.");
                        terminator=new ValueIrEndFinally(region.HandlerOffset);break;
                    }
                    case 0xdd or 0xde:
                    {
                        stack.Clear();
                        var destination=((CilBranchTarget)cil.Operand!).Offset;
                        var handlers=exceptionRegions.Where(r=>r.Kind==System.Reflection.Metadata.ExceptionRegionKind.Finally && (cil.Offset>=r.TryOffset && cil.Offset<r.TryOffset+r.TryLength || exceptionRegions.Any(c=>c.Kind==System.Reflection.Metadata.ExceptionRegionKind.Catch && c.TryOffset==r.TryOffset && c.TryLength==r.TryLength && cil.Offset>=c.HandlerOffset && cil.Offset<c.HandlerOffset+c.HandlerLength)) && (destination<r.TryOffset || destination>=r.TryOffset+r.TryLength))
                            .OrderBy(r=>r.TryLength).Select(r=>r.HandlerOffset).ToArray();
                        terminator=new ValueIrLeave(Target(blocks,cil),handlers);break;
                    }
                    case 0x2c or 0x39:
                    {
                        var condition=Pop(stack,cil);var target=Target(blocks,cil);terminator=new ValueIrBranch(condition,null,ValueIrComparison.NonZero,false,Fallthrough(blocks,block,cil),target);break;
                    }
                    case 0x2d or 0x3a:
                    {
                        var condition=Pop(stack,cil);var target=Target(blocks,cil);terminator=new ValueIrBranch(condition,null,ValueIrComparison.NonZero,false,target,Fallthrough(blocks,block,cil));break;
                    }
                    case >=0x2e and <=0x37 or >=0x3b and <=0x44:
                    {
                        var right=Pop(stack,cil);var left=Pop(stack,cil);var target=Target(blocks,cil);var fall=Fallthrough(blocks,block,cil);
                        var shortForm=cil.OpCode<=0x37;var n=shortForm?cil.OpCode-0x2e:cil.OpCode-0x3b;
                        var cmp=n switch{0=>ValueIrComparison.Equal,1 or 6=>ValueIrComparison.GreaterOrEqual,2 or 7=>ValueIrComparison.GreaterThan,3 or 8=>ValueIrComparison.LessOrEqual,4 or 9=>ValueIrComparison.LessThan,5=>ValueIrComparison.NotEqual,_=>throw new InvalidDataException($"Invalid relational branch opcode 0x{cil.OpCode:x4}.")};
                        var unsigned=n>=5;
                        terminator=new ValueIrBranch(left,right,cmp,unsigned,target,fall);break;
                    }
                    case 0x45:
                    {
                        var value=Pop(stack,cil);var sw=cil.Operand as CilSwitchTargets??throw new InvalidDataException($"Missing switch targets at IL_{cil.Offset:x4}.");
                        var targets=sw.Offsets.Select(offset=>blocks.Single(x=>x.StartOffset==offset).Id).ToArray();var fallback=blocks.Single(x=>x.StartOffset==cil.EndOffset).Id;
                        terminator=new ValueIrSwitch(value,targets,fallback);break;
                    }
                    case 0x7a:
                        terminator=new ValueIrThrow(Pop(stack,cil));break;
                    case 0xfe1a:
                        terminator=new ValueIrThrow(null);break;
                    case 0x2a:
                        terminator=new ValueIrReturn(method.ReturnsValue?Pop(stack,cil):null);break;
                    default:
                    {
                        // Keep stack identities consistent for operations whose semantic lowering
                        // has not moved to Value IR yet. Stack analysis is the source of truth.
                        var expected=analysis.InstructionExitStates.TryGetValue(cil.Offset,out var validated)?validated.Values.Count:throw new InvalidDataException($"Missing analyzed stack state at IL_{cil.Offset:x4}.");
                        while(stack.Count>expected)Pop(stack,cil);
                        var results=new List<IrValue>();
                        while(stack.Count<expected){var v=New(ResultKind(analysis,cil,stack.Count));stack.Add(v);results.Add(v);}
                        instructions.Add(new ValueIrOpaqueStackEffect(Math.Max(0,beforeCount-expected),results,cil.OpCode));
                        break;
                    }
                }
                // A single CIL operation may lower into multiple Value IR
                // instructions. Preserve its exact IL offset on every result.
                // Phi nodes inserted below deliberately keep the -1 sentinel.
                for (var emitted = beforeInstructions; emitted < instructions.Count; emitted++)
                    instructions[emitted] = instructions[emitted] with { CilOffset = cil.Offset };
                if (terminator is { CilOffset: < 0 })
                    terminator = terminator with { CilOffset = cil.Offset };
            }
            if(terminator is null&&block.Successors.Count==1)terminator=new ValueIrJump(block.Successors[0]);
            exitValues[block.Id]=stack.ToList();
            output.Add(new ValueIrBlock(block.Id,block.StartOffset,instructions,terminator,
                new ValueIrIncomingStack(entryValues.TryGetValue(block.Id,out var ev)?ev.ToArray():Array.Empty<IrValue>()),
                new ValueIrIncomingStack(stack.ToArray())));
        }
        // Materialize stack joins as phi values. The entry value is the stable identity
        // used by instructions in the destination block; predecessor exit values feed it.
        foreach(var block in output)
        {
            if(block.EntryStack.Values.Count==0)continue;
            var predecessors=blocks[block.Id].Predecessors.Select(id=>blocks[id]).ToArray();
            if(predecessors.Length==0)continue;
            for(var slot=0;slot<block.EntryStack.Values.Count;slot++)
            {
                var inputs=new Dictionary<int,IrValue>();
                foreach(var pred in predecessors)
                    if(exitValues.TryGetValue(pred.Id,out var values)&&slot<values.Count)inputs[pred.Id]=values[slot];
                if(inputs.Count!=predecessors.Length)throw new InvalidDataException($"Incomplete Value IR edge state for block {block.Id}, stack slot {slot}.");
                // A single predecessor still needs an explicit edge assignment because entry
                // identities are deliberately preallocated and independent of traversal order.
                block.Instructions.Insert(slot,new ValueIrPhi(block.EntryStack.Values[slot],inputs));
            }
        }
        var locals=InferLocals(output,localStorage);
        return new ValueIrMethod(method.Key,output,locals,method.ParameterCount,!method.IsStatic,method.ReturnsValue);
    }

    private static int AlignNullable(int valueSize)=>4+((valueSize+3)&~3);
    private static int Align(int value,int alignment)=>(value+alignment-1)&~(alignment-1);

    private static CilStackKind ArgumentKind(MethodModel method,int index,CilStackAnalysis analysis,CilInstruction instruction)
    {
        if(method.Abi is not { } abi)return ResultKind(analysis,instruction);
        // The analyzed receiver is a managed pointer for every value type,
        // including empty structs whose payload size can be zero in metadata.
        if(!method.IsStatic){if(index==0)return ResultKind(analysis,instruction);index--;}
        return index>=0&&index<abi.Parameters.Count?abi.Parameters[index]:ResultKind(analysis,instruction);
    }

    private static IReadOnlyList<ValueIrLocal> InferLocals(IReadOnlyList<ValueIrBlock> blocks,IReadOnlyList<LocalStorage> declaredStorage)
    {
        var count=declaredStorage.Count;var kinds=declaredStorage.Select(x=>Map(x.Kind)).ToArray();
        foreach(var instruction in blocks.SelectMany(b=>b.Instructions))
        {
            if(instruction is ValueIrStoreLocal store&&store.Index<count)kinds[store.Index]=MergeLocal(kinds[store.Index],store.Value.Kind);
            else if(instruction is ValueIrLoadLocal load&&load.Index<count)kinds[load.Index]=MergeLocal(kinds[load.Index],load.Result.Kind);
        }
        var storage=declaredStorage.Select(x=>x.Size).ToArray();var addresses=new Dictionary<int,int>();
        foreach(var instruction in blocks.SelectMany(b=>b.Instructions))
        {
            if(instruction is ValueIrAddressOfLocal address)addresses[address.Result.Id]=address.Index;
            else if(instruction is ValueIrInitObject init&&addresses.TryGetValue(init.Address.Id,out var ii)&&init.TypeName=="System.Nullable`1")storage[ii]=Math.Max(storage[ii],8);
            else if(instruction is ValueIrNullableInit nullable&&addresses.TryGetValue(nullable.Address.Id,out var li))storage[li]=Math.Max(storage[li],AlignNullable(nullable.ValueSize));
            else if(instruction is ValueIrNullableGetValue get&&addresses.TryGetValue(get.Address.Id,out var gi))storage[gi]=Math.Max(storage[gi],AlignNullable(get.ValueSize));
            else if(instruction is ValueIrNullableHasValue has&&addresses.TryGetValue(has.Address.Id,out var hi))storage[hi]=Math.Max(storage[hi],8);
        }
        return kinds.Select((kind,index)=>new ValueIrLocal(index,kind,storage[index],declaredStorage[index].ReferenceOffsets,declaredStorage[index].ScalarSize,declaredStorage[index].Unsigned)).ToArray();
    }
    // Namespace does not determine representation: Action, Task and other
    // System classes are references too. Aggregate layouts are checked by callers.
    private static bool IsReferenceType(string type)=>type is not (
        "System.Boolean" or "System.Byte" or "System.SByte" or "System.Char" or
        "System.Int16" or "System.UInt16" or "System.Int32" or "System.UInt32" or
        "System.Int64" or "System.UInt64" or "System.Single" or "System.Double" or
        "System.IntPtr" or "System.UIntPtr" or "System.Void");
    private static uint ElementSize(string type)=>type switch{"System.Boolean" or "System.Byte" or "System.SByte"=>1u,"System.Char" or "System.Int16" or "System.UInt16"=>2u,"System.Int64" or "System.UInt64" or "System.Double"=>8u,_=>4u};

    private static IrValueKind MergeLocal(IrValueKind current,IrValueKind next)=>current==IrValueKind.Unknown?next:next==IrValueKind.Unknown||current==next?current:IrValueKind.Unknown;

    private static CilStackKind ResultKind(CilStackAnalysis analysis,CilInstruction instruction,int index=-1)
    {
        if(!analysis.InstructionExitStates.TryGetValue(instruction.Offset,out var state)||state.Values.Count==0)return CilStackKind.Unknown;
        var i=index>=0?index:state.Values.Count-1;
        return i>=0&&i<state.Values.Count?state.Values[i]:CilStackKind.Unknown;
    }

    private static IrValue Pop(List<IrValue>s,CilInstruction i){if(s.Count==0)throw new InvalidDataException($"Value IR stack underflow at IL_{i.Offset:x4}.");var v=s[^1];s.RemoveAt(s.Count-1);return v;}
    private static int Target(IReadOnlyList<CilBasicBlock>b,CilInstruction i){var offset=(i.Operand as CilBranchTarget)?.Offset??throw new InvalidDataException($"Missing branch target for opcode 0x{i.OpCode:x4} at IL_{i.Offset:x4}.");return b.Single(x=>x.StartOffset==offset).Id;}
    private static int Fallthrough(IReadOnlyList<CilBasicBlock>b,CilBasicBlock current,CilInstruction i)=>b.Single(x=>x.StartOffset==i.EndOffset).Id;
    private static CilStackKind Merge(IrValueKind a,IrValueKind b)=>a==b?Unmap(a):CilStackKind.Unknown;
    private static IrValueKind Map(CilStackKind k)=>k switch{CilStackKind.I4=>IrValueKind.I4,CilStackKind.I8=>IrValueKind.I8,CilStackKind.NativeInt=>IrValueKind.NativeInt,CilStackKind.Float=>IrValueKind.R8,CilStackKind.ObjectReference=>IrValueKind.ObjectReference,CilStackKind.ManagedPointer=>IrValueKind.ManagedPointer,_=>IrValueKind.Unknown};
    private static CilStackKind Unmap(IrValueKind k)=>k switch{IrValueKind.I4=>CilStackKind.I4,IrValueKind.I8=>CilStackKind.I8,IrValueKind.NativeInt=>CilStackKind.NativeInt,IrValueKind.R4 or IrValueKind.R8=>CilStackKind.Float,IrValueKind.ObjectReference=>CilStackKind.ObjectReference,IrValueKind.ManagedPointer=>CilStackKind.ManagedPointer,_=>CilStackKind.Unknown};
}
