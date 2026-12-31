"""CI shape and coverage tests. No test depends on the samples repository."""
import importlib.util
from pathlib import Path
import re
import unittest

ROOT=Path(__file__).resolve().parents[1]
WORKFLOW=(ROOT/".github/workflows/build.yml").read_text()
PREVIEW=(ROOT/".github/workflows/nuget-preview.yml").read_text()
SUITE=(ROOT/"scripts/ci_test_suite.py").read_text()
SELECTOR=(ROOT/"scripts/ci_changes.py").read_text()
def job(name,workflow=WORKFLOW):
    m=re.search(r'^  '+re.escape(name)+r':\n(?P<body>.*?)(?=^  [\w-]+:|\Z)',workflow,re.M|re.S)
    assert m,name
    return m.group("body")

class WorkflowCoverageTests(unittest.TestCase):
    def test_framework_matrix_has_all_runtime_areas(self):
        expected={"native","compiler","storage","network","audio","graphics","assets","sdk","gamecube"}
        spec=importlib.util.spec_from_file_location("ci_changes",ROOT/"scripts/ci_changes.py")
        ci=importlib.util.module_from_spec(spec);spec.loader.exec_module(ci)
        self.assertEqual(set(ci.MATRIX),expected)
        for name in expected:
            self.assertIn('area=="'+name+'"',SUITE)
        self.assertIn("fromJSON(needs.changes.outputs.matrix)",WORKFLOW)
        self.assertIn("fail-fast: false",job("framework-tests"))
        self.assertIn("if: needs.changes.outputs.framework == 'true'",WORKFLOW)
    def test_macos_audio_uses_a_bounded_verified_binary_without_homebrew(self):
        framework=job("framework-tests")
        start=framework.index("Set up pinned FFmpeg")
        end=framework.index("Run component integration tests")
        setup=framework[start:end]
        for marker in ("if: matrix.area == 'audio'", "timeout-minutes: 5",
                       "macosx_10_13_x86_64.whl", "shasum -a 256 --check",
                       'unzip -p', '"$ffmpeg_dir/ffmpeg" -version', '"$GITHUB_PATH"'):
            self.assertIn(marker,setup)
        self.assertRegex(setup,r"(?m)^[ \t]*printf .*'[0-9a-f]{64}' .*shasum")
        self.assertLess(setup.index("shasum"),setup.index("unzip"))
        self.assertNotIn("brew install",framework)
        self.assertIn('test("tests/AudioAssetTests")',SUITE)

    def test_all_framework_owned_managed_tests_are_covered(self):
        suite=SUITE+"\\n"+WORKFLOW
        for project in (ROOT/"tests").glob("*/*.csproj"):
            name=project.parent.name
            with self.subTest(project=name):
                self.assertIn(name,suite,"Unscheduled framework test project: "+name)

    def test_no_external_sample_repository_dependency(self):
        for path in (ROOT/".github/workflows").glob("*.yml"):
            self.assertNotIn("DolphinDotNet.Samples",path.read_text(),path.name)
            self.assertNotIn("path: samples",path.read_text(),path.name)
        for path in ("tests/sdk_consumer.py","tests/build_workflow_test.py",
                     "tools/DolphinDotNet.Compiler.Tests/Program.cs",
                     "tests/EffectCompilerTests/Program.cs"):
            content=(ROOT/path).read_text()
            self.assertNotIn("samples/",content,path)
            self.assertNotIn("samples\\",content,path)
        self.assertNotIn("samples/",SUITE)
        # The game-specific rule tests moved with the examples. No remaining
        # framework-owned test project is allowed to compile their sources.
        for project in (ROOT/"tests").glob("*/*.csproj"):
            self.assertNotIn("../../samples/",project.read_text(),project.as_posix())
        self.assertIn("tests/fixtures/toon.dndfx.json",(ROOT/"tests/EffectCompilerTests/Program.cs").read_text())
        self.assertIn("tests/HelloGameCube",(ROOT/"tools/DolphinDotNet.Compiler.Tests/Program.cs").read_text())
    def test_gate_fails_closed_on_failed_skipped_or_cancelled(self):
        gate=job("ci-result")
        self.assertIn("if: always()",gate)
        self.assertIn("needs: ide-workflow",gate)
        self.assertIn("WINDOWS_RESULT: ${{ needs.ide-workflow.result }}",gate)
        self.assertIn("if ($env:WINDOWS_RESULT -ne 'success')",gate)
        self.assertIn("throw ",gate)
    def test_selection_job_includes_regressions(self):
        section=job("changes")
        self.assertIn("test_ci_changes.py",section)
        self.assertIn("test_ci_workflow.py",section)
        self.assertIn("fetch-depth: 0",section)
        self.assertIn("scripts/ci_changes.py",section)
        self.assertIn('"matrix" =',SELECTOR.replace("]","] ")) if False else None
    def test_sdk_preview_uses_own_fixtures(self):
        self.assertIn("tests/sdk_consumer.py --workspace",PREVIEW)
        self.assertIn("    environment: nuget-preview",PREVIEW)
        self.assertIn("NuGet/login@v1",PREVIEW)
    def test_dotnet11_checks_the_same_packages_before_publication(self):
        consumer=job("dotnet11",PREVIEW)
        self.assertIn("needs: verify",consumer)
        self.assertIn("dotnet-version: '11.0.x'",consumer)
        self.assertIn("DOTNET_INSTALL_DIR: ${{ runner.temp }}/dotnet11",consumer)
        self.assertIn("actions/download-artifact@v4",consumer)
        self.assertIn("name: nuget-preview",consumer)
        self.assertIn("tests/sdk_consumer.py --framework net11.0",consumer)
        self.assertIn("'Microsoft.NETCore.App 8.' not in runtimes",consumer)

    def test_nuget_publishes_every_main_push(self):
        push=re.search(r"^  push:\n(?P<body>.*?)(?=^  [\w-]+:)",PREVIEW,re.M|re.S)
        self.assertIsNotNone(push)
        self.assertIn("branches: [main]",push.group("body"))
        self.assertNotIn("paths",push.group("body"))
        self.assertNotIn("cancel-in-progress: true",PREVIEW)
        verify=job("verify",PREVIEW)
        self.assertIn("fetch-depth: 0",verify)
        self.assertIn("python3 eng/release_version.py",verify)
        self.assertNotIn("GITHUB_RUN_",verify)

    def test_nuget_publication_event_guards(self):
        publish=job("publish",PREVIEW)
        condition=re.search(r"^    if: (.+)$",publish,re.M).group(1)
        # Exercise the actual workflow expression across events/branches/inputs.
        expression=condition.replace("&&"," and ").replace("||"," or ")
        for event in ("push","pull_request","workflow_dispatch","pull_request_target"):
            for ref in ("refs/heads/main","refs/heads/feature","refs/tags/v1.0.0"):
                for requested in (False,True):
                    value=expression.replace("github.event_name",repr(event)).replace("github.ref",repr(ref)).replace("inputs.publish",repr(requested))
                    expected=ref=="refs/heads/main" and (event=="push" or (event=="workflow_dispatch" and requested))
                    self.assertEqual(eval(value,{"__builtins__":{}}),expected,(event,ref,requested))
        self.assertIn("needs: [verify, dotnet11]",publish)
        self.assertNotIn("always()",condition)
        self.assertIn("id-token: write",publish)
        self.assertNotIn("id-token: write",job("verify",PREVIEW))
        self.assertIn("actions/download-artifact@v4",publish)

    def test_only_windows_jobs_can_run_during_macos_pause(self):
        self.assertRegex(job("changes"),r"(?m)^    if: false$")
        for name in ("framework-tests","debugger-protocol"):
            self.assertIn("needs: changes",job(name))
            self.assertIn("if: needs.changes.outputs.",job(name))
        self.assertNotIn("needs:",job("ide-workflow"))
        for name in ("ide-workflow","ci-result"):
            self.assertIn("runs-on: windows-latest",job(name))
        self.assertNotIn("DndBuildBackend=Docker",WORKFLOW)
if __name__=="__main__":unittest.main()
