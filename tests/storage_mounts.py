#!/usr/bin/env python3
"""Execute native registry fixtures and the managed API through the real AOT bridge."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile
ROOT=Path(__file__).resolve().parents[1]
def run(*args,env=None):
    print('+',' '.join(map(str,args)),flush=True)
    subprocess.run(list(map(str,args)),cwd=ROOT,check=True,env=env)
def main():
    runtime=['source/storage.c','source/contiguous_write.c','source/file_optimize.c','source/file_extents.c','source/verified_copy.c',
             'source/timing.c','source/managed_runtime.c','source/async_runtime.c','source/stw.c','source/gc_stw.c','source/text.c','source/numeric.c','source/bcl.c']
    dead_strip='-Wl,-dead_strip' if sys.platform=='darwin' else '-Wl,--gc-sections'
    flags=['cc','-std=c11','-D_DEFAULT_SOURCE','-D_DARWIN_C_SOURCE','-Wall','-Wextra','-ffunction-sections','-fdata-sections','-Iinclude','-pthread']
    with tempfile.TemporaryDirectory(prefix='dnd-mounts-') as temp:
        work=Path(temp)
        run(*flags,"tests/mount_disc_gate_test.c","-o",work/"gate")
        run(work/"gate")
        run(*flags,"tests/storage_ode_test.c","-o",work/"ode")
        run(work/"ode")
        common=[]
        for index,source in enumerate(runtime[1:]):
            obj=work/('runtime-'+str(index)+'.o')
            run(*flags,'-c',source,'-o',obj);common.append(obj)
        for optimize in ([],['-O3','-flto','-fno-strict-aliasing']):
            for platform in ([],['-DDND_GAMECUBE_STORAGE','-Itests/storage_registry_sdk']):
                binary=work/'registry'
                run(*flags,*optimize,*platform,'tests/mount_registry_test.c',runtime[0],*common,dead_strip,'-lm','-o',binary)
                run(binary)
        run('dotnet','build','tools/DolphinDotNet.Compiler','-c','Release','-v','quiet')
        run('dotnet','build','tests/MountRegistrySmoke','-c','Release','-v','quiet')
        generated=work/'mounts.c'
        run('dotnet','tools/DolphinDotNet.Compiler/bin/Release/net8.0/DolphinDotNet.Compiler.dll',
            '--aot','tests/MountRegistrySmoke/bin/Release/net8.0/MountRegistrySmoke.dll',generated)
        run(*flags,generated,'tests/mount_registry_host.c',runtime[0],*common,dead_strip,'-lm','-o',work/'managed')
        run(work/'managed');run(work/'managed','--gc-stress')
        # Regression coverage for existing file/card-facing Storage APIs.
        run('dotnet','build','tests/StorageSmoke','-c','Release','-v','quiet')
        legacy=work/'storage.c'
        run('dotnet','tools/DolphinDotNet.Compiler/bin/Release/net8.0/DolphinDotNet.Compiler.dll',
            '--aot','tests/StorageSmoke/bin/Release/net8.0/StorageSmoke.dll',legacy)
        run(*flags,legacy,'tests/storage_host.c',runtime[0],*common,dead_strip,'-lm','-o',work/'legacy')
        run(work/'legacy');run(work/'legacy','--gc-stress')
        # Serial value types and every card serial intrinsic must survive AOT,
        # including truthful unsupported results on the desktop file backend.
        run('dotnet','build','tests/MemoryCardSerialSmoke','-c','Release','-v','quiet')
        serials=work/'card-serials.c'
        run('dotnet','tools/DolphinDotNet.Compiler/bin/Release/net8.0/DolphinDotNet.Compiler.dll',
            '--aot','tests/MemoryCardSerialSmoke/bin/Release/net8.0/MemoryCardSerialSmoke.dll',serials)
        run(*flags,serials,'tests/storage_host.c',runtime[0],*common,'source/card_manager.c',
            dead_strip,'-lm','-o',work/'card-serials')
        run(work/'card-serials');run(work/'card-serials','--gc-stress')
        # A separate synthetic bridge exercises successful serial snapshots
        # without inventing identities in the production desktop backend.
        run('dotnet','build','tests/MemoryCardSerialNativeSmoke','-c','Release','-v','quiet')
        serial_success=work/'card-serials-native.c'
        run('dotnet','tools/DolphinDotNet.Compiler/bin/Release/net8.0/DolphinDotNet.Compiler.dll',
            '--aot','tests/MemoryCardSerialNativeSmoke/bin/Release/net8.0/MemoryCardSerialNativeSmoke.dll',serial_success)
        run(*flags,serial_success,'tests/memory_card_serials_host.c',*common,
            dead_strip,'-lm','-o',work/'card-serials-native')
        run(work/'card-serials-native');run(work/'card-serials-native','--gc-stress')
        # AssetStream needs the production native graphics buffer bridge as
        # well as real mounted storage; the CLR boundary doubles cannot detect
        # missing native bindings or incorrect FileStream disposal dispatch.
        run('dotnet','build','tests/AssetStreamSmoke','-c','Release','-v','quiet')
        asset=work/'asset-stream.c'
        run('dotnet','tools/DolphinDotNet.Compiler/bin/Release/net8.0/DolphinDotNet.Compiler.dll',
            '--aot','tests/AssetStreamSmoke/bin/Release/net8.0/AssetStreamSmoke.dll',asset)
        graphics=['source/draw_resources.c','source/graphics_device.c','source/graphics_gx.c','source/performance.c']
        run(*flags,asset,'tests/asset_stream_host.c',runtime[0],*common,*graphics,dead_strip,'-lm','-o',work/'asset-stream')
        manual={**os.environ,'DND_ASYNC_MANUAL':'1'}
        run(work/'asset-stream',env=manual);run(work/'asset-stream','--gc-stress',env=manual)
        if sys.platform!='darwin': # Existing fault fixture uses GNU ld --wrap.
            run(*flags,'tests/storage_faults.c',runtime[0],*common,dead_strip,
                '-Wl,--wrap=read','-Wl,--wrap=write','-Wl,--wrap=close','-lm','-o',work/'faults')
            run(work/'faults')

if __name__=='__main__':main()
