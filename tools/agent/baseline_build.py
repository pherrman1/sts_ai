#!/usr/bin/env python3
"""Build one or more targets from one Git archive without creating another worktree."""

from __future__ import annotations

import argparse
import json
import shutil
import subprocess
import sys
import tarfile
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
SUBMODULES = ("json", "pybind11")


class BaselineBuildError(RuntimeError):
    pass


def capture(*command: str, cwd: Path = ROOT) -> str:
    return subprocess.run(
        command, cwd=cwd, check=True, text=True, stdout=subprocess.PIPE
    ).stdout.rstrip()


def extract_archive(archive: Path, destination: Path) -> None:
    with tarfile.open(archive) as bundle:
        root = destination.resolve()
        for member in bundle.getmembers():
            target = (destination / member.name).resolve()
            if not target.is_relative_to(root):
                raise BaselineBuildError(f"archive member escapes destination: {member.name}")
            if member.issym() or member.islnk():
                link_base = target.parent if member.issym() else root
                link = (link_base / member.linkname).resolve()
                if not link.is_relative_to(root):
                    raise BaselineBuildError(
                        f"archive link escapes destination: {member.name}"
                    )
        bundle.extractall(destination)


def export_source(commit: str, destination: Path) -> None:
    superproject_archive = destination.parent / "superproject.tar"
    subprocess.run(
        ["git", "archive", "--format=tar", f"--output={superproject_archive}", commit],
        cwd=ROOT,
        check=True,
    )
    extract_archive(superproject_archive, destination)

    for name in SUBMODULES:
        record = capture("git", "ls-tree", commit, "--", name)
        fields = record.split()
        if len(fields) < 3 or fields[0] != "160000" or fields[1] != "commit":
            raise BaselineBuildError(f"{name} is not a gitlink at {commit}")
        revision = fields[2]
        module = ROOT / name
        try:
            capture("git", "cat-file", "-e", f"{revision}^{{commit}}", cwd=module)
        except subprocess.CalledProcessError as exc:
            raise BaselineBuildError(
                f"{name} lacks baseline object {revision}; repair or fetch dependencies first"
            ) from exc
        module_archive = destination.parent / f"{name}.tar"
        subprocess.run(
            [
                "git",
                "archive",
                "--format=tar",
                f"--output={module_archive}",
                revision,
            ],
            cwd=module,
            check=True,
        )
        module_destination = destination / name
        # Superproject archives may preserve the gitlink as an empty directory.
        module_destination.mkdir(exist_ok=True)
        extract_archive(module_archive, module_destination)


def preset_binary_dir(source: Path, build_preset: str) -> Path:
    presets = json.loads((source / "CMakePresets.json").read_text(encoding="utf-8"))
    builds = {item["name"]: item for item in presets.get("buildPresets", [])}
    configures = {item["name"]: item for item in presets.get("configurePresets", [])}
    try:
        configure_name = builds[build_preset]["configurePreset"]
        value = configures[configure_name]["binaryDir"]
    except KeyError as exc:
        raise BaselineBuildError(f"unknown or incomplete build preset: {build_preset}") from exc
    return Path(value.replace("${sourceDir}", str(source)))


def plan_outputs(args: argparse.Namespace, commit: str) -> list[tuple[str, str, Path]]:
    """Return (target, artifact name, output path) for every requested target."""
    targets = args.target or ["one_combat"]
    if len(set(targets)) != len(targets):
        raise BaselineBuildError(f"duplicate --target: {' '.join(targets)}")
    names = args.artifact_name or []
    if names and len(names) != len(targets):
        raise BaselineBuildError(
            "--artifact-name must be given once per --target, in the same order "
            f"({len(names)} names for {len(targets)} targets)"
        )
    names = names or targets
    if len(set(names)) != len(names):
        raise BaselineBuildError(f"duplicate artifact name: {' '.join(names)}")
    if args.output is not None and len(targets) != 1:
        raise BaselineBuildError("--output takes one target; use --output-dir")
    if args.output is not None and args.output_dir is not None:
        raise BaselineBuildError("--output and --output-dir are mutually exclusive")
    directory = args.output_dir or ROOT / "build" / "baselines" / commit[:12]
    plans = []
    for target, name in zip(targets, names):
        output = args.output if args.output is not None else directory / name
        plans.append((target, name, output.resolve()))
    return plans


def run(args: argparse.Namespace) -> int:
    commit = capture("git", "rev-parse", "--verify", f"{args.ref}^{{commit}}")
    plans = plan_outputs(args, commit)
    existing = [plan for plan in plans if plan[2].exists()]
    if existing and args.skip_existing:
        for target, _name, output in existing:
            print(
                f"baseline_exists ref={args.ref} commit={commit} "
                f"target={target} output={output}"
            )
        plans = [plan for plan in plans if not plan[2].exists()]
        if not plans:
            return 0
    elif existing:
        raise BaselineBuildError(
            "refusing to overwrite existing baseline artifact: "
            + ", ".join(str(plan[2]) for plan in existing)
        )

    with tempfile.TemporaryDirectory(prefix="sts-ai-baseline-") as temporary:
        source = Path(temporary) / "source"
        source.mkdir()
        export_source(commit, source)
        subprocess.run(
            ["cmake", "--preset", args.configure_preset], cwd=source, check=True
        )
        subprocess.run(
            [
                "cmake",
                "--build",
                "--preset",
                args.build_preset,
                *(["--parallel", str(args.jobs)] if args.jobs else []),
                "--target",
                *(target for target, _name, _output in plans),
            ],
            cwd=source,
            check=True,
        )
        binary_dir = preset_binary_dir(source, args.build_preset)
        artifacts = [binary_dir / name for _target, name, _output in plans]
        for artifact in artifacts:
            if not artifact.is_file():
                raise BaselineBuildError(f"built artifact not found: {artifact}")
        for artifact, (_target, _name, output) in zip(artifacts, plans):
            output.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(artifact, output)

    for target, _name, output in plans:
        print(
            f"baseline_built ref={args.ref} commit={commit} "
            f"target={target} output={output}"
        )
    return 0


def parser() -> argparse.ArgumentParser:
    result = argparse.ArgumentParser(description=__doc__)
    result.add_argument("ref", help="Git commit or ref to export")
    result.add_argument(
        "--target",
        action="append",
        help="CMake target to build; repeat to build several targets from one "
        "export and one configure (default: one_combat)",
    )
    result.add_argument(
        "--artifact-name",
        action="append",
        help="executable filename when it differs from the CMake target name; "
        "with several --target options, give it once per target in the same order",
    )
    result.add_argument("--configure-preset", default="linux-gcc-release")
    result.add_argument("--build-preset", default="linux-gcc-build")
    result.add_argument(
        "--jobs",
        type=int,
        help="parallel build jobs (overrides the build preset's jobs; the presets' "
        "0 means unbounded make -j)",
    )
    result.add_argument(
        "--output", type=Path, help="artifact path (single --target only)"
    )
    result.add_argument(
        "--output-dir",
        type=Path,
        help="directory for <artifact-name> files (default: build/baselines/<sha12>)",
    )
    result.add_argument(
        "--skip-existing",
        action="store_true",
        help="keep artifacts that already exist and build only the missing ones "
        "(default: refuse when any output exists)",
    )
    return result


def main(argv: list[str] | None = None) -> int:
    try:
        return run(parser().parse_args(argv))
    except (BaselineBuildError, OSError, subprocess.CalledProcessError) as exc:
        print(f"baseline-build: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
