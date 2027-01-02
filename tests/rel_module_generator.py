"""Compile a fresh source or packaged SDK consumer, including invalid module declarations."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile
from xml.sax.saxutils import escape

ROOT = Path(__file__).resolve().parents[1]
FIXTURES = ROOT / 'tests/fixtures/RelModuleGenerator'


def run(project, valid):
    result = subprocess.run(['dotnet', 'build', str(project), '-c', 'Release', '-p:DndBuildNative=false',
                             '-p:EmitCompilerGeneratedFiles=true', '-p:NuGetAudit=false'],
                            cwd=project, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if (result.returncode == 0) != valid:
        raise RuntimeError(result.stdout)
    return result.stdout


def check_publish(project):
    # Synthetic build-driver outputs exercise --no-build publish and Clean
    # without using native toolchains or touching user content.
    target = project / 'bin/Release/net8.0'
    modules = target / 'modules'
    modules.mkdir()
    for name in ('first', 'second', 'unrelated'):
        (modules / (name + '.rel')).write_text(name)
    listing = target / 'Consumer.dnd-rel-files'
    listing.write_text('first\nsecond\n')
    (target / 'Consumer.dol').write_text('fixture')
    publish = ['dotnet', 'publish', '-c', 'Release', '--no-build']
    subprocess.run(publish, cwd=project, check=True)
    published = target / 'publish'
    assert (published / 'Consumer.dol').read_text() == 'fixture'
    assert sorted(p.name for p in (published / 'modules').iterdir()) == ['first.rel', 'second.rel']
    listing.write_text('second\n')
    subprocess.run(publish, cwd=project, check=True)
    assert not (published / 'modules/first.rel').exists()
    listing.write_text('../unrelated\n')
    clean = ['dotnet', 'clean', '-c', 'Release', '-v:q', '-p:BuildProjectReferences=false']
    rejected = subprocess.run(clean, cwd=project, capture_output=True, text=True)
    assert rejected.returncode and 'Invalid generated module file list' in rejected.stdout
    listing.write_text('first\nsecond\n')
    subprocess.run(clean, cwd=project, check=True)
    assert not listing.exists() and [f.name for f in modules.iterdir()] == ['unrelated.rel']


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--feed', type=Path, help='Use a feed from eng/pack.py instead of source SDK imports')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='DND module consumer ') as tmp:
        project = Path(tmp) / "game"
        project.mkdir()
        if args.feed:
            os.environ["NUGET_PACKAGES"] = str(Path(tmp) / "packages")
            feed = args.feed.resolve()
            package, = feed.glob('DolphinDotNet.Sdk.*.nupkg')
            version = package.name[len('DolphinDotNet.Sdk.'):-len('.nupkg')]
            (project / 'NuGet.Config').write_text(
                f'<configuration><packageSources><clear/><add key="local" value="{escape(str(feed))}"/>'
                '</packageSources></configuration>')
            csproj = (f'<Project Sdk="DolphinDotNet.Sdk/{version}"><ItemGroup>'
                      f'<PackageReference Include="DolphinDotNet.GameCube" Version="{version}"/>'
                      '</ItemGroup></Project>')
        else:
            root = escape(ROOT.as_posix())
            sdk = root + '/sdk/DolphinDotNet.Sdk/Sdk'
            csproj = (f'<Project><Import Project="{sdk}/Sdk.props"/><ItemGroup>'
                      f'<ProjectReference Include="{root}/src/DolphinDotNet.GameCube/DolphinDotNet.GameCube.csproj"/>'
                      f'</ItemGroup><Import Project="{sdk}/Sdk.targets"/></Project>')
        (project / 'Consumer.csproj').write_text(csproj)
        source = project / 'Program.cs'
        source.write_text((FIXTURES / 'Valid.cs').read_text())
        run(project, True)
        generated, = project.rglob('title-screen_1.Module.g.cs')
        text = generated.read_text()
        for ordinal, name in enumerate(('Check', 'Close', 'Name', 'Run')):
            assert f'ModuleGate("title-screen_1", {ordinal})' in text
            assert f'this.__module.Enter({ordinal});' in text
            assert f'global::Game.Title.{name}(' in text
        assert text.count('finally { this.__module.Leave(); }') == 4
        assert not list(project.rglob('*.dol'))
        check_publish(project)
        source.write_text((FIXTURES / 'Invalid.cs').read_text())
        errors = run(project, False)
        for expected in ('DNDREL001', 'DNDREL002', 'DNDREL003', 'DNDREL004', 'Duplicate module',
                         'NameModule', 'reserved by', 'cannot be overloaded', "Pass 'callbacks'",
                         "Pass 'value'", 'from Wide', 'without type parameters'):
            assert expected in errors, errors
        assert len({line.split('):')[0] for line in errors.splitlines() if 'DNDREL003' in line}) == 3, errors
        if not args.feed:
            modules = root + '/src/DolphinDotNet.Core/Dolphin/Modules'
            (project / 'Consumer.csproj').write_text(
                f'<Project><Import Project="{sdk}/Sdk.props"/><ItemGroup>'
                f'<Compile Include="{modules}/*.cs" Exclude="{modules}/NativeModule.cs"/>'
                f'</ItemGroup><Import Project="{sdk}/Sdk.targets"/></Project>')
            source.write_text((FIXTURES / 'Runtime.cs').read_text())
            run(project, True)
            subprocess.run(['dotnet', str(project / 'bin/Release/net8.0/Consumer.dll')], check=True)
        print('REL generator: typed owners, ordered gates, publish, clean and diagnostics passed')


if __name__ == '__main__':
    main()
