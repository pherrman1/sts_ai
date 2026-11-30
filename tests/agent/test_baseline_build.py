import importlib.util
import json
import tempfile
import unittest
from pathlib import Path
from unittest import mock


ROOT = Path(__file__).resolve().parents[2]
SCRIPT = ROOT / "tools/agent/baseline_build.py"


def load_module():
    spec = importlib.util.spec_from_file_location("baseline_build", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class BaselineBuildTests(unittest.TestCase):
    def test_export_accepts_empty_gitlink_directories_from_superproject_archive(self):
        module = load_module()
        revision = "1" * 40
        with tempfile.TemporaryDirectory() as temporary:
            destination = Path(temporary) / "source"
            destination.mkdir()
            (destination / "json").mkdir()
            (destination / "pybind11").mkdir()
            with mock.patch.object(module.subprocess, "run"), \
                 mock.patch.object(module, "extract_archive"), \
                 mock.patch.object(module, "capture", side_effect=[
                     f"160000 commit {revision}\tjson", "",
                     f"160000 commit {revision}\tpybind11", "",
                 ]):
                module.export_source("HEAD", destination)

    def test_defaults_build_one_combat_from_release_preset(self):
        module = load_module()
        args = module.parser().parse_args(["main"])
        self.assertEqual(args.ref, "main")
        self.assertEqual(
            [plan[:2] for plan in module.plan_outputs(args, "0" * 40)],
            [("one_combat", "one_combat")],
        )
        self.assertEqual(args.configure_preset, "linux-gcc-release")
        self.assertEqual(args.build_preset, "linux-gcc-build")
        self.assertIsNone(args.artifact_name)

    def test_artifact_name_can_differ_from_cmake_target(self):
        module = load_module()
        args = module.parser().parse_args([
            "main", "--target", "unit-test", "--artifact-name", "test"
        ])
        self.assertEqual(
            [plan[:2] for plan in module.plan_outputs(args, "0" * 40)],
            [("unit-test", "test")],
        )

    def test_preset_binary_dir_resolves_exported_source(self):
        module = load_module()
        with tempfile.TemporaryDirectory() as temporary:
            source = Path(temporary)
            (source / "CMakePresets.json").write_text(json.dumps({
                "configurePresets": [{
                    "name": "release", "binaryDir": "${sourceDir}/build/release"
                }],
                "buildPresets": [{
                    "name": "release-build", "configurePreset": "release"
                }],
            }), encoding="utf-8")
            self.assertEqual(
                module.preset_binary_dir(source, "release-build"),
                source / "build/release",
            )

    def test_unknown_build_preset_is_actionable(self):
        module = load_module()
        with tempfile.TemporaryDirectory() as temporary:
            source = Path(temporary)
            (source / "CMakePresets.json").write_text(
                '{"configurePresets": [], "buildPresets": []}', encoding="utf-8"
            )
            with self.assertRaisesRegex(module.BaselineBuildError, "unknown.*missing"):
                module.preset_binary_dir(source, "missing")


class RunTests(unittest.TestCase):
    """Drive run() with git, export and cmake replaced by fakes."""

    COMMIT = "ab" * 20

    def setUp(self):
        self.module = load_module()

    def invoke(self, argv, out_dir, built=None):
        module = self.module
        commands = []
        binary_dir = Path(out_dir) / "binary"

        def fake_run(command, cwd=None, check=None):
            commands.append(list(command))
            if command[:2] == ["cmake", "--build"]:
                binary_dir.mkdir(parents=True, exist_ok=True)
                names = built if built is not None else command[command.index("--target") + 1:]
                for name in names:
                    (binary_dir / name).write_text(name, encoding="utf-8")

        args = module.parser().parse_args(argv)
        with mock.patch.object(module, "ROOT", Path(out_dir)), \
             mock.patch.object(module, "capture", return_value=self.COMMIT), \
             mock.patch.object(module, "export_source"), \
             mock.patch.object(module, "preset_binary_dir", return_value=binary_dir), \
             mock.patch.object(module.subprocess, "run", side_effect=fake_run):
            status = module.run(args)
        return module, status, commands

    def baseline(self, root, name):
        return Path(root) / "build/baselines" / self.COMMIT[:12] / name

    def test_single_target_keeps_command_and_artifact_path(self):
        with tempfile.TemporaryDirectory() as temporary:
            _, status, commands = self.invoke(["main"], temporary)
            self.assertEqual(status, 0)
            self.assertEqual(commands, [
                ["cmake", "--preset", "linux-gcc-release"],
                ["cmake", "--build", "--preset", "linux-gcc-build",
                 "--target", "one_combat"],
            ])
            self.assertTrue(self.baseline(temporary, "one_combat").is_file())

    def test_single_target_refuses_existing_artifact_before_export(self):
        with tempfile.TemporaryDirectory() as temporary:
            existing = self.baseline(temporary, "one_combat")
            existing.parent.mkdir(parents=True)
            existing.write_text("old", encoding="utf-8")
            with self.assertRaisesRegex(self.module.BaselineBuildError, "refusing to overwrite"):
                self.invoke(["main"], temporary)
            self.assertEqual(existing.read_text(encoding="utf-8"), "old")

    def test_several_targets_share_one_configure_and_one_build(self):
        with tempfile.TemporaryDirectory() as temporary:
            _, status, commands = self.invoke([
                "main", "--target", "az-eval-cache-test", "--target", "one_combat",
            ], temporary)
            self.assertEqual(status, 0)
            self.assertEqual(commands, [
                ["cmake", "--preset", "linux-gcc-release"],
                ["cmake", "--build", "--preset", "linux-gcc-build",
                 "--target", "az-eval-cache-test", "one_combat"],
            ])
            for name in ("az-eval-cache-test", "one_combat"):
                self.assertEqual(
                    self.baseline(temporary, name).read_text(encoding="utf-8"), name
                )

    def test_jobs_bound_the_build_before_the_targets(self):
        with tempfile.TemporaryDirectory() as temporary:
            _, status, commands = self.invoke([
                "main", "--target", "az-eval-cache-test", "--target", "one_combat", "--jobs", "2",
            ], temporary)
            self.assertEqual(status, 0)
            self.assertEqual(commands[1], [
                "cmake", "--build", "--preset", "linux-gcc-build", "--parallel", "2",
                "--target", "az-eval-cache-test", "one_combat",
            ])

    def test_artifact_names_pair_with_targets_in_order(self):
        with tempfile.TemporaryDirectory() as temporary:
            out = Path(temporary) / "out"
            self.invoke([
                "main", "--target", "az_bench_native", "--artifact-name", "mod.so",
                "--target", "one_combat", "--artifact-name", "one_combat",
                "--output-dir", str(out),
            ], temporary, built=["mod.so", "one_combat"])
            self.assertTrue((out / "mod.so").is_file())
            self.assertTrue((out / "one_combat").is_file())

    def test_any_existing_artifact_refuses_whole_multi_target_build(self):
        with tempfile.TemporaryDirectory() as temporary:
            existing = self.baseline(temporary, "one_combat")
            existing.parent.mkdir(parents=True)
            existing.write_text("old", encoding="utf-8")
            with self.assertRaisesRegex(self.module.BaselineBuildError, "refusing to overwrite"):
                self.invoke(["main", "--target", "az-identity", "--target", "one_combat"],
                            temporary)
            self.assertFalse(self.baseline(temporary, "az-identity").exists())

    def test_skip_existing_builds_only_missing_targets(self):
        with tempfile.TemporaryDirectory() as temporary:
            existing = self.baseline(temporary, "one_combat")
            existing.parent.mkdir(parents=True)
            existing.write_text("old", encoding="utf-8")
            _, _, commands = self.invoke([
                "main", "--target", "az-identity", "--target", "one_combat",
                "--skip-existing",
            ], temporary)
            self.assertEqual(commands[-1][-2:], ["--target", "az-identity"])
            self.assertEqual(existing.read_text(encoding="utf-8"), "old")

    def test_skip_existing_with_everything_cached_does_not_export(self):
        with tempfile.TemporaryDirectory() as temporary:
            existing = self.baseline(temporary, "one_combat")
            existing.parent.mkdir(parents=True)
            existing.write_text("old", encoding="utf-8")
            _, status, commands = self.invoke(["main", "--skip-existing"], temporary)
            self.assertEqual((status, commands), (0, []))

    def test_missing_artifact_copies_nothing(self):
        with tempfile.TemporaryDirectory() as temporary:
            with self.assertRaisesRegex(self.module.BaselineBuildError, "not found"):
                self.invoke(["main", "--target", "a", "--target", "b"],
                            temporary, built=["a"])
            self.assertFalse(self.baseline(temporary, "a").exists())

    def test_invalid_multi_target_arguments_are_rejected(self):
        module = self.module
        cases = [
            (["main", "--target", "a", "--target", "a"], "duplicate --target"),
            (["main", "--target", "a", "--target", "b", "--artifact-name", "x"],
             "once per --target"),
            (["main", "--target", "a", "--target", "b", "--output", "x"],
             "--output-dir"),
            (["main", "--output", "x", "--output-dir", "y"], "mutually exclusive"),
        ]
        for argv, message in cases:
            with self.subTest(argv=argv):
                args = module.parser().parse_args(argv)
                with self.assertRaisesRegex(module.BaselineBuildError, message):
                    module.plan_outputs(args, self.COMMIT)


if __name__ == "__main__":
    unittest.main()
