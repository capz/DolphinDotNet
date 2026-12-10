using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
namespace DolphinDotNet.Compiler;
internal static class MetadataResolver
{
 internal static bool TryIgnoreObjectCtor(MetadataReader md,EntityHandle h)=>IntrinsicRegistry.Classify(md,h)==IntrinsicKind.ObjectConstructor;
 internal static MethodModel ResolveMethod(MetadataReader md,CompilationModel model,EntityHandle h,MethodModel? context=null)
 {
  if(h.Kind==HandleKind.MethodSpecification){var sh=(MethodSpecificationHandle)h;var spec=md.GetMethodSpecification(sh);var definition=ResolveMethod(md,model,spec.Method,context);return Specialize(md,model,definition,definition.TypeArguments??Array.Empty<GenericRepresentation>(),GenericSharing.ReadMethodArguments(md,sh,model,context));}
  if(h.Kind==HandleKind.MethodDefinition){var d=md.GetMethodDefinition((MethodDefinitionHandle)h);var type=MetadataLoader.ResolveTypeName(md,d.GetDeclaringType())!;var definition=Find(model,type,md.GetString(d.Name),Convert.ToHexString(md.GetBlobBytes(d.Signature)));return context?.TypeArguments is { Count:>0 } args&&model.Types[context.Key.TypeName].GenericDefinition==type?Specialize(md,model,definition,args,Array.Empty<GenericRepresentation>()):definition;}
  if(h.Kind==HandleKind.MemberReference){
   var member=md.GetMemberReference((MemberReferenceHandle)h);
   var signature=member.DecodeMethodSignature(new SignatureAbi(model),new SignatureAbi.Context(Array.Empty<GenericRepresentation>(),Array.Empty<GenericRepresentation>()));
   // The framework's public Dispose methods are final forwarding methods.
   // Roslyn uses `call` for ?.Dispose after its null check, so mapping that
   // instruction to our overridable, empty base Dispose would skip cleanup.
   // Inspect the unmapped framework token: genuine Dolphin base.Dispose calls
   // must retain their direct-base semantics. A static adapter also preserves
   // forwarding for callvirt and closed-instance disposal delegates.
   if(md.GetString(member.Name)=="Dispose"&&signature.Header.IsInstance&&signature.ParameterTypes.Length==0&&
      signature.ReturnType.Kind is null&&member.Parent.Kind==HandleKind.TypeReference)
   {
    var parent=md.GetTypeReference((TypeReferenceHandle)member.Parent);
    var adapter=md.GetString(parent.Namespace)=="System.IO"?md.GetString(parent.Name) switch
    {
     "Stream"=>"DisposeStream", "TextReader"=>"DisposeReader", "TextWriter"=>"DisposeWriter", _=>null
    }:null;
    if(adapter is not null)return model.Methods.Values.Single(m=>m.Key.TypeName=="Dolphin.IO.FrameworkDisposal"&&m.Key.Name==adapter);
   }
   var definition=Find(model,MetadataLoader.ResolveMemberParentTypeName(md,member.Parent)??throw new NotSupportedException("Method parent."),md.GetString(member.Name),Convert.ToHexString(md.GetBlobBytes(member.Signature)),signature);
   return member.Parent.Kind==HandleKind.TypeSpecification?Specialize(md,model,definition,GenericSharing.ReadTypeArguments(md,(TypeSpecificationHandle)member.Parent,model,context),Array.Empty<GenericRepresentation>()):definition;
  }
  throw new NotSupportedException($"Method token {h.Kind}.");
 }
 internal static MethodModel Specialize(MetadataReader md,CompilationModel model,MethodModel definition,IReadOnlyList<GenericRepresentation> typeArgs,IReadOnlyList<GenericRepresentation> methodArgs){if(definition.Handle.IsNil&&definition.DeclaringTypeIsDelegate){
 var delegateKey=definition.Key with { Signature=definition.Key.Signature+GenericSharing.SpecializationSuffix(typeArgs,methodArgs) };if(model.Methods.TryGetValue(delegateKey,out var prior))return prior;
 var rep=typeArgs.FirstOrDefault();var kinds=definition.Key.Name==".ctor"?new[]{CilStackKind.ObjectReference,CilStackKind.NativeInt}:Enumerable.Repeat(rep.StackKind,definition.ParameterCount).ToArray();
 CilStackKind? result=definition.ReturnsValue?((definition.Key.TypeName.StartsWith("System.Func",StringComparison.Ordinal)||definition.Key.TypeName=="System.Converter`2")?typeArgs.Last().StackKind:CilStackKind.I4):null;
 var closed=definition with { Key=delegateKey,Abi=new GenericAbi(kinds,result),TypeArguments=typeArgs };model.Methods[delegateKey]=closed;return closed;}
if(definition.Handle.IsNil&&definition.DeclaringTypeIsInterface){var rep=typeArgs.Count>0?typeArgs[0]:new GenericRepresentation(GenericRepresentationKind.PointerSized,4);var valueKind=rep.StackKind;var valueReturn=definition.Key.Name is "get_Current" or "get_Item";CilStackKind? contractReturn=valueReturn?valueKind:definition.Key.Name is "get_Count" or "get_IsReadOnly" or "Contains" or "Remove" or "IndexOf" or "MoveNext" or "Equals" or "Compare" or "CompareTo" or "GetHashCode"?CilStackKind.I4:definition.ReturnsValue?CilStackKind.ObjectReference:null;var parameterKinds=definition.Key.Name switch{"Equals"=>definition.Key.TypeName=="System.Collections.Generic.IEqualityComparer`1"?new[]{valueKind,valueKind}:new[]{valueKind},"Compare"=>new[]{valueKind,valueKind},"CompareTo" or "GetHashCode"=>new[]{valueKind},"Add" or "Contains" or "Remove"=>new[]{valueKind},"set_Item"=>new[]{CilStackKind.I4,valueKind},"IndexOf"=>new[]{valueKind},"Insert"=>new[]{CilStackKind.I4,valueKind},"RemoveAt"=>new[]{CilStackKind.I4},"get_Item"=>new[]{CilStackKind.I4},"CopyTo"=>new[]{CilStackKind.ObjectReference,CilStackKind.I4},_=>Array.Empty<CilStackKind>()};var contractSuffix="|contract:"+rep.Key;var contractKey=definition.Key with { Signature=definition.Key.Signature+contractSuffix };if(model.Methods.TryGetValue(contractKey,out var contract))return contract;var contractMethod=definition with { Key=contractKey,ParameterCount=parameterKinds.Length,Abi=new GenericAbi(parameterKinds,contractReturn,ReturnStorage:valueReturn&&rep.IsAggregate?new LocalStorage(rep.Size,CilStackKind.ManagedPointer,rep.ReferenceOffsets):null) };model.Methods[contractKey]=contractMethod;return contractMethod;}var suffix=GenericSharing.SpecializationSuffix(typeArgs,methodArgs);if(suffix.Length==0)return definition;
 var typeName=definition.Key.TypeName;
 if(typeArgs.Count>0&&!definition.DeclaringTypeIsInterface)
 {
  var original=model.Types[typeName].GenericDefinition??typeName;
  typeName=original+GenericSharing.SpecializationSuffix(typeArgs,Array.Empty<GenericRepresentation>());
  if(!model.Types.ContainsKey(typeName)) {
   var type=model.Types[original];model.Types[typeName]=type with { FullName=typeName,GenericDefinition=original,TypeArguments=typeArgs };
   MetadataLoader.SpecializeFields(model,definition,typeName,typeArgs);
  }
 }
 var key=definition.Key with { TypeName=typeName,Signature=definition.Key.Signature.Split("|g:")[0]+suffix };
 if(model.Methods.TryGetValue(key,out var existing))return existing;
 var definitionMd=model.Assemblies[definition.AssemblyName].Metadata;
 var specialized=definition with { Key=key,Abi=GenericSharing.BuildAbi(definitionMd,definition,typeArgs,methodArgs,model),TypeArguments=typeArgs,MethodArguments=methodArgs };
 model.Methods[key]=specialized;return specialized;}
 private static MethodModel Find(CompilationModel m,string t,string n,string signature,MethodSignature<SignatureAbi.Type>? incoming=null){if(t=="Dolphin.Text.StringBuilder"&&n is "get_Chars" or "set_Chars")n=n=="get_Chars"?"get_Item":"set_Item";if(t=="System.String"&&incoming is {} sig&&n!=".ctor"&&n!="get_Length"&&n!="get_Chars"&&n!="op_Equality"&&n!="op_Inequality") {
 var instance=sig.Header.IsInstance;
 var parameters=instance?sig.ParameterTypes.Insert(0,new SignatureAbi.Type(CilStackKind.ObjectReference,Name:"System.String",ScalarSize:8)):sig.ParameterTypes;
 var adjusted=new MethodSignature<SignatureAbi.Type>(sig.Header,sig.ReturnType,sig.RequiredParameterCount+(instance?1:0),sig.GenericParameterCount,parameters);
 var name=instance&&n=="Equals"?"InstanceEquals":instance&&n=="ToString"?"Identity":n;
 var matches=m.Methods.Values.Where(x=>x.Key.TypeName=="Dolphin.Text.StringOps"&&x.Key.Name==name&&!x.Key.Signature.Contains("|g:",StringComparison.Ordinal)&&m.Assemblies[x.AssemblyName].Metadata.GetMethodDefinition(x.Handle).GetGenericParameters().Count==sig.GenericParameterCount&&x.ParameterCount==parameters.Length&&IoParametersMatch(m,x,adjusted)).ToArray();
 if(matches.Length==1)return matches[0];
 throw new NotSupportedException($"Unsupported String overload {n}.");
 }if(t=="Dolphin.Threading.Tasks.Task"&&n=="Delay")return Find(m,"Dolphin.Timing.Time","DelayAsync",signature,incoming);var facade=t switch { "System.Array" when incoming?.GenericParameterCount>0=>"Dolphin.Collections.ArrayOps", "System.Byte" or "System.SByte" or "System.Int16" or "System.UInt16" or "System.Boolean" or "System.Int32" or "System.UInt32" or "System.Int64" or "System.UInt64" or "System.Single" or "System.Double" when n is "Parse" or "TryParse" or "IsNaN" or "IsInfinity" or "IsPositiveInfinity" or "IsNegativeInfinity" or "IsFinite"=>"Dolphin.Numerics."+t.Substring(7), "System.Collections.Generic.EqualityComparer`1"=>"Dolphin.Collections.EqualityComparer`1", "System.Collections.Generic.Comparer`1"=>"Dolphin.Collections.Comparer`1", "System.Nullable"=>"Dolphin.Collections.Nullable", "System.IO.File"=>"Dolphin.IO.File", "System.IO.Directory"=>"Dolphin.IO.Directory", "System.IO.Path"=>"Dolphin.IO.Path", "System.IO.Stream"=>"Dolphin.IO.Stream", "System.IO.MemoryStream"=>"Dolphin.IO.MemoryStream", "System.IO.FileStream"=>"Dolphin.IO.FileStream", "System.IO.DirectoryInfo"=>"Dolphin.IO.DirectoryInfo", _=>null };if(facade is not null&&m.Types.ContainsKey(facade)){var bytes=Convert.FromHexString(signature);var at=1;if((bytes[0]&0x10)!=0)at++;var count=bytes[at];var matches=m.Methods.Values.Where(x=>x.Key.TypeName==facade&&x.Key.Name==n&&!x.Key.Signature.Contains("|g:",StringComparison.Ordinal)&&x.ParameterCount==count&&(incoming is null||IoParametersMatch(m,x,incoming.Value))).ToArray();if(matches.Length==1)return matches[0];throw new NotSupportedException($"Unsupported System.IO overload {t}::{n} ({count} parameters).");}var exact=m.Methods.Values.Where(x=>x.Key.TypeName==t&&x.Key.Name==n&&x.Key.Signature==signature).ToArray();if(exact.Length==1)return exact[0];if(m.Types.TryGetValue(t,out var tm)&&tm.BaseType is {} parent&&m.Types.ContainsKey(parent)&&n!=".ctor"&&!m.Methods.Values.Any(x=>x.Key.TypeName==t&&x.Key.Name==n))return Find(m,parent,n,signature,incoming);var candidates=m.Methods.Values.Where(x=>x.Key.TypeName==t&&x.Key.Name==n&&!x.Key.Signature.Contains("|g:",StringComparison.Ordinal)&&!x.Key.Signature.Contains("|contract:",StringComparison.Ordinal)&&(incoming is null || (x.ParameterCount==incoming.Value.ParameterTypes.Length&&IoParametersMatch(m,x,incoming.Value)))).ToArray();return candidates.Length==1?candidates[0]:throw new NotSupportedException($"DND1003: Unsupported, missing, or ambiguous API {t}::{n} [{signature}]. Closed-world AOT requires a managed implementation or Dolphin intrinsic. Remove reflection, dynamic loading, host-only APIs and unregistered P/Invoke; see docs/system-api.md.");}
 private static bool IoParametersMatch(CompilationModel model,MethodModel method,MethodSignature<SignatureAbi.Type> incoming) {
  if(method.Handle.IsNil)return method.ParameterCount==incoming.ParameterTypes.Length;
  var md=model.Assemblies[method.AssemblyName].Metadata;
  var target=md.GetMethodDefinition(method.Handle).DecodeSignature(new SignatureAbi(model),new SignatureAbi.Context(Array.Empty<GenericRepresentation>(),Array.Empty<GenericRepresentation>()));
  if(method.Key.Name is "op_Implicit" or "op_Explicit" && (incoming.ReturnType.Kind!=target.ReturnType.Kind||incoming.ReturnType.Name!=target.ReturnType.Name||incoming.ReturnType.ScalarSize!=target.ReturnType.ScalarSize))return false;
  return incoming.ParameterTypes.Zip(target.ParameterTypes).All(pair=>pair.First.Kind==pair.Second.Kind&&pair.First.Name==pair.Second.Name&&pair.First.ScalarSize==pair.Second.ScalarSize);
 }
 internal static FieldModel ResolveField(MetadataReader md,CompilationModel m,EntityHandle h){string t,n;if(h.Kind==HandleKind.FieldDefinition){var f=md.GetFieldDefinition((FieldDefinitionHandle)h);var td=md.GetTypeDefinition(f.GetDeclaringType());t=MetadataLoader.ResolveTypeName(md,f.GetDeclaringType())!;n=md.GetString(f.Name);}else if(h.Kind==HandleKind.MemberReference){var f=md.GetMemberReference((MemberReferenceHandle)h);t=MetadataLoader.ResolveMemberParentTypeName(md,f.Parent)??throw new NotSupportedException("Field parent.");n=md.GetString(f.Name);}else throw new NotSupportedException($"Field token {h.Kind}.");if(t=="System.String"&&n=="Empty")t="Dolphin.Text.StringOps";return m.Fields.TryGetValue((t,n),out var x)?x:throw new NotSupportedException($"Unknown field {t}.{n}.");}
 private static string Full(string ns,string n)=>string.IsNullOrEmpty(ns)?n:ns+"."+n;
}
