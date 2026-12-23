"""A title's updates (plan 0273): whether its release packages hold the updater, what they check a release by, and the
audit that a finished package holds exactly that.

A title turns them on with ``X-Psxport-Updates=true`` in its ``packaging/linux/<app-id>.desktop``. Its packages then
keep one name in every release, because the version before looks for that name (``release_package.package_name``).
"""

from __future__ import annotations

import re
import subprocess
import tempfile
import zipfile
from pathlib import Path

from port.release_package import PACKAGE_ENDINGS, Refused, Title, git_value, package_name, resolve_title

FRAMEWORK = Path(__file__).resolve().parents[2]
MODULE = FRAMEWORK / "vendor" / "self-update"
SIGNING = MODULE / "tools" / "release_signing.py"
# The working key and the spare one, whose private halves tools/release_signing.py uses.
KEYS = ("RWS9IahuJdQqEJiAVfZfeBJ288p/2Kl+WLvYAkmyciH7UmO0+1jgGh+k",
        "RWRUMmTkVqeU/RO1kexGEzp9Y6kOMaMnF3NPM4CuSrw4d+wXVCQYAXEk")
VARIABLES = ("VERSION", "PRODUCT", "REPOSITORY", "ASSET", "KEYS")
# The platform a build of consumer_build.py --platform makes a package for; macOS has no updater yet.
PLATFORMS = {"host": "linux-x86_64", "windows": "windows-x86_64"}
RELEASE_VERSION = re.compile(r"v(\d+\.\d+\.\d+)")
GITHUB_REMOTE = re.compile(r"github\.com[:/]([^/]+/[^/]+?)(?:\.git)?/?$")
MARKER = b"psxport-update|"
PUBLIC_KEY = re.compile(rb"RW[Q-T][A-Za-z0-9+/]{53}")


def origin_repository(root: Path) -> str:
    """OWNER/REPO of the title's GitHub origin."""
    found = GITHUB_REMOTE.search(git_value(root, ["remote", "get-url", "origin"]))
    if found is None:
        raise Refused("the title has no GitHub origin to publish updates from")
    return found.group(1)


def number(tag: str) -> str:
    found = RELEASE_VERSION.fullmatch(tag)
    if found is None:
        raise Refused(f"{tag!r} is not a release version vX.Y.Z, which a package with updates needs")
    return found.group(1)


def identity(title: Title, tag: str, platform: str, keys: tuple[str, ...]) -> dict[str, str]:
    return {"VERSION": number(tag), "PRODUCT": title.name, "REPOSITORY": origin_repository(title.root),
            "ASSET": package_name(title, tag, platform), "KEYS": " ".join(keys)}


def definitions(root: Path, build_platform: str, tag: str | None, trial_key: str | None) -> list[str]:
    """The configure arguments of one build. A kept build tree remembers an earlier build's values, so each is either
    set or removed from its cache every time."""
    values: dict[str, str] = {}
    if tag is not None and build_platform in PLATFORMS:
        title = resolve_title(root)
        if title.updates:
            values = identity(title, tag, PLATFORMS[build_platform], (trial_key,) if trial_key else KEYS)
    return [f"-DPSXPORT_UPDATE_{name}={values[name]}" if values else f"-UPSXPORT_UPDATE_{name}" for name in VARIABLES]


def program_in(package: Path, title: Title, folder: Path) -> bytes:
    """The program inside a finished package."""
    if package.suffix == ".zip":
        with zipfile.ZipFile(package) as archive:
            return archive.read(f"{title.name}/{title.name}.exe")
    completed = subprocess.run([str(package.resolve()), "--appimage-extract", "usr/bin/*"], cwd=folder, text=True,
                               capture_output=True, check=False)
    programs = sorted((folder / "squashfs-root" / "usr" / "bin").glob("*"))
    if completed.returncode != 0 or len(programs) != 1:
        raise Refused(f"cannot read the program in {package.name}: {completed.stderr.strip()}")
    return programs[0].read_bytes()


def audit(title: Title, tag: str, package: Path, keys: tuple[str, ...] = KEYS) -> None:
    """Refuses a package that would look for updates by anything else than this release's own identity and keys."""
    platform = next(name for name, ending in PACKAGE_ENDINGS.items() if package.name.endswith(ending))
    with tempfile.TemporaryDirectory(dir=package.parent) as folder:
        program = program_in(package, title, Path(folder))
    values = identity(title, tag, platform, keys)
    wanted = MARKER + "|".join(values[name] for name in VARIABLES).encode() + b"|\0"
    if program.count(MARKER) != 1 or wanted not in program:
        raise Refused(f"{package.name} does not hold the updater of {title.name} {tag}")
    if found := set(PUBLIC_KEY.findall(program)) - {key.encode() for key in keys}:
        raise Refused(f"{package.name} holds a public key that is not the project's: {found}")
    print(f"[updates] {package.name}: version {values['VERSION']}, {len(keys)} public key(s) as expected", flush=True)
