"""Update a title's finished package to a newer one, the way a player does: in the game's own menu.

    P=external/psxport/tools/port/update_check.py
    uv run --frozen python $P linux --product <product>
    uv run --frozen python $P windows --product <product>        # under Wine

Run from the root of a title that declares updates (``product_updates.py``), with its disc in ``.env``. It builds two
versions that take only a test key of its own, installs the older one and starts it four times:

  offline   no release service answers: the game runs and says nothing, and a check by hand says why
  refused   the newer release is signed with another key: nothing is replaced, and the menu says so
  update    the newer release is signed with the test key: the menu's row fetches, checks and starts it
  again     the newer version starts by itself and is up to date

The release comes from this computer (self-update's ``tools/local_release.py``). Pictures of the menu and the logs stay in
``build/update-check/<system>``. ``publish_release.py update-previous`` does the third and fourth with the public
release and the package of the one before it.
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
import time
import urllib.error
import urllib.request
import zipfile
from collections.abc import Callable, Iterator, Sequence
from contextlib import contextmanager
from dataclasses import dataclass
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from port import product_updates
from port.release_package import Mismatch, Refused, Title, package_name, resolve_title

PORT_TOOLS = Path(__file__).resolve().parent
OLD, NEW = "v1.0.0", "v1.1.0"
NOTES = """New since the version before:

- The game can now update itself, from its own menu.
- The version before is kept until the new one has started.
"""
PLATFORMS = {"linux": "linux-x86_64", "windows": "windows-x86_64"}
# Nothing listens there, and a refused connection is what a computer without a network gives.
NOWHERE = "http://127.0.0.1:9"
START_SECONDS = 120.0
UPDATE_SECONDS = 180.0
WINDOWS_USER = "player"
# Wine's offers to download .NET and a browser, and its own menu entries.
WINE_LEAVES_OUT = "winemenubuilder.exe=d;mscoree=d;mshtml=d"
COMPOSITOR = ["gamescope", "--backend", "headless", "-W", "1280", "-H", "720", "--"]


def say(message: str) -> None:
    print(f"[update-check] {message}", flush=True)


def run(command: Sequence[str], root: Path) -> None:
    say(" ".join(command))
    if subprocess.run(list(command), cwd=root, check=False).returncode != 0:
        raise Refused("the command above failed")


def tool(name: str, *arguments: str) -> list[str]:
    return ["uv", "run", "--frozen", "python", str(PORT_TOOLS / name), *arguments]


def local_release() -> object:
    """self-update's release server and test keys."""
    sys.path.insert(0, str(product_updates.MODULE / "tools"))
    import local_release as module
    return module


def disc_settings(root: Path) -> dict[str, str]:
    """The title's own .env keys, which name its disc."""
    values: dict[str, str] = {}
    env = root / ".env"
    for line in env.read_text(encoding="utf-8").splitlines() if env.is_file() else []:
        key, separator, value = line.partition("=")
        if separator and key.strip().endswith("DISC"):
            values[key.strip()] = value.strip().strip("'\"")
    if not values:
        raise Refused(f"{env} names no disc, so the game cannot start")
    return values


@dataclass
class Trial:
    """One system's installed copy and everything a run of it writes."""

    title: Title
    system: str
    folder: Path
    port: int
    program: Path

    @property
    def data(self) -> Path:
        return self.folder / "data"

    @property
    def prefix(self) -> Path:
        return self.folder / "wine"

    def host_path(self, path: Path | str) -> str:
        return "Z:" + str(path).replace("/", "\\") if self.system == "windows" else str(path)

    def environment(self, api: str) -> dict[str, str]:
        home = self.folder / "home"
        home.mkdir(parents=True, exist_ok=True)
        self.data.mkdir(parents=True, exist_ok=True)
        # A Windows installation made with the real home would link its folders to the user's own.
        values = dict(os.environ) | {"HOME": str(home), "XDG_CONFIG_HOME": str(home / "config")}
        for name in ("DISPLAY", "WAYLAND_DISPLAY", "APPIMAGE", "APPDIR", "RECOMPLAUNCHER"):
            values.pop(name, None)
        if self.system == "windows":
            values |= {"WINEPREFIX": str(self.prefix), "USER": WINDOWS_USER, "LOGNAME": WINDOWS_USER,
                       "LC_ALL": "C.UTF-8", "WINEDEBUG": "-all", "WINEDLLOVERRIDES": WINE_LEAVES_OUT}
        values |= {key: self.host_path(disc) for key, disc in disc_settings(self.title.root).items()}
        values |= {"PSXPORT_NOAUDIO": "1", "PSXPORT_DEBUG_SERVER": str(self.port), "PSXPORT_UPDATE_CHECK": "1",
                   # Wine makes no surface for a hidden window; the compositor there has no screen.
                   "PSXPORT_SHOW_WINDOW": "1" if self.system == "windows" else "0",
                   "PSXPORT_SETTINGS": self.host_path(self.folder / "settings.ini"),
                   "PSXPORT_USER_DATA": self.host_path(self.data), "PSXPORT_PRESENT_SINK": "1280x720"}
        if api:
            values["PSXPORT_UPDATE_API"] = api
        return values

    def send(self, command: str) -> str:
        """The control channel's reply; empty while nothing answers, as between the two versions."""
        request = urllib.request.Request(f"http://127.0.0.1:{self.port}/command", command.encode())
        try:
            with urllib.request.urlopen(request, timeout=10) as answer:
                return answer.read().decode("utf-8", errors="replace").strip()
        except (urllib.error.URLError, OSError):
            return ""

    def row(self) -> str:
        """What the menu's update row says; the menu opens on it."""
        return self.send("menu row update").rpartition(' = "')[2].partition('"')[0]

    def choose(self) -> None:
        """The row's own action: check, update or restart."""
        self.send("menu choose update")

    def wait(self, what: str, ready: Callable[[], bool], seconds: float) -> None:
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            if ready():
                return
            time.sleep(0.2)
        raise Refused(f"{self.system}: {what} did not come within {seconds:.0f} s; the row says {self.row()!r}, "
                      f"the log is {self.folder}")

    def expect(self, wanted: str, seconds: float = 60.0) -> None:
        self.wait(f"\"{wanted}\"", lambda: self.row() == wanted, seconds)

    def picture(self, name: str) -> None:
        time.sleep(0.5)  # the row's own change is drawn
        self.send(f"pshot {self.host_path(self.folder / f'{name}.png')}")

    def frames(self) -> str:
        return self.send("frame")

    @contextmanager
    def running(self, name: str, api: str) -> Iterator[subprocess.Popen[bytes]]:
        """The installed copy, started as a player does and ended as one."""
        environment = self.environment(api)
        # The game needs a display even for a hidden window. The compositor stays until the last Windows program has
        # ended: the new version is not the old one's child.
        start = 'wine "$0"; wineserver -w' if self.system == "windows" else '"$0"; echo "ended with $?"'
        command = [*COMPOSITOR, "sh", "-c", start, str(self.program)]
        if self.frames():
            raise Refused(f"something else answers on port {self.port}")
        with (self.folder / f"{name}.log").open("wb") as log:
            game = subprocess.Popen(command, env=environment, cwd=self.program.parent, stdout=log,
                                    stderr=subprocess.STDOUT)
            try:
                self.wait("the game", lambda: bool(self.frames()) or game.poll() is not None, START_SECONDS)
                self.wait("the menu", lambda: self.row() != "", 60.0)
                yield game
                self.send("quit")
                game.wait(timeout=60)
                if self.system == "linux" and b"\nended with 0\n" not in Path(log.name).read_bytes():
                    raise Refused(f"the game did not end well; see {log.name}")
            finally:
                if game.poll() is None:
                    game.terminate()
                    try:
                        game.wait(timeout=20)
                    except subprocess.TimeoutExpired:
                        game.kill()
                if self.system == "windows":
                    subprocess.run(["wineserver", "-k"], env=environment, check=False)

    def forget_check(self) -> None:
        """The day of the last check, so that the next start asks again."""
        for state in self.data.glob("*/self-update.json"):
            state.unlink()

    def leftovers(self) -> list[Path]:
        return [path for path in self.program.parent.glob(".*.update/*") if path.name in ("record.json", "previous")]


def install(system: str, package: Path, title: Title, folder: Path) -> Path:
    """The program a player starts, in a folder whose name is not plain letters."""
    folder.mkdir(parents=True)
    if system == "windows":
        with zipfile.ZipFile(package) as archive:
            archive.extractall(folder)
        return folder / title.name / f"{title.name}.exe"
    program = folder / "Game of mine.AppImage"
    shutil.copyfile(package, program)
    program.chmod(0o750)
    return program


def content(system: str, title: Title, program: Path) -> dict[str, bytes]:
    if system == "linux":
        return {"": program.read_bytes()}
    folder = program.parents[1]
    return {str(path.relative_to(folder)): path.read_bytes() for path in sorted((folder / title.name).rglob("*"))
            if path.is_file()}


def packaged(system: str, package: Path) -> dict[str, bytes]:
    if system == "linux":
        return {"": package.read_bytes()}
    with zipfile.ZipFile(package) as archive:
        return {name: archive.read(name) for name in archive.namelist() if not name.endswith("/")}


def fresh(root: Path, system: str, kept: Sequence[str] = ()) -> Path:
    folder = root / "build" / "update-check" / system
    folder.mkdir(parents=True, exist_ok=True)
    for old in folder.iterdir():
        if old.name in kept:
            continue
        if old.is_dir():
            shutil.rmtree(old)
        else:
            old.unlink()
    (folder / "settings.ini").write_text("aspect=1\nires=1\n", encoding="utf-8")
    return folder


def build(title: Title, product: str, system: str, version: str, key: str, folder: Path) -> Path:
    """One version's package, by the release's own steps, taking only `key`."""
    root = title.root
    kept = folder / version / package_name(title, version, PLATFORMS[system])
    if kept.is_file():
        product_updates.audit(title, version, kept, (key,))
        return kept
    trial = ["--update-trial-key", key]
    if system == "linux":
        run(tool("appimage_container.py", "--product", product, "--version", version, "--allow-dirty", *trial), root)
    else:
        run(tool("consumer_build.py", "--platform", "windows", "--target", product, "--release-version", version,
                 *trial), root)
        run(tool("windows_package.py", "--binary", f"build/windows/bin/{product}.exe", "--version", version,
                 "--allow-dirty", "--output", "build/release"), root)
    made = root / "build" / "release" / kept.name
    product_updates.audit(title, version, made, (key,))
    kept.parent.mkdir()
    made.replace(kept)
    made.with_name(f"{made.name}.zsync").unlink(missing_ok=True)
    return kept


def update(trial: Trial, old: str, new: str, api: str) -> None:
    """From the older version's menu to the newer one, running in its place."""
    number = product_updates.number(new)
    settings = (trial.folder / "settings.ini").read_bytes()
    with trial.running("update", api):
        trial.expect(f"Update to {number}")
        trial.picture("update-1-offered")
        trial.choose()
        trial.expect("Restart to Update", UPDATE_SECONDS)
        trial.picture("update-2-ready")
        trial.choose()
        trial.expect("Up to Date", UPDATE_SECONDS)
        trial.picture("update-3-new-version")
        trial.wait("the removal of the version before", lambda: not trial.leftovers(), 60.0)
    if (trial.folder / "settings.ini").read_bytes() != settings:
        raise Refused("the player's settings changed")
    if trial.system == "linux" and trial.program.stat().st_mode & 0o777 != 0o750:
        raise Refused("the file's mode changed")
    with trial.running("again", api):
        trial.expect("Up to Date")
    say(f"{trial.system}: {old} replaced itself with {new}, started it, and {new} starts again")


def check_offline(trial: Trial) -> None:
    with trial.running("offline", NOWHERE):
        first = trial.frames()
        trial.expect("Check Now")
        trial.picture("offline-1-quiet")
        trial.wait("play going on", lambda: trial.frames() not in ("", first), 30.0)
        trial.choose()
        trial.expect("Try Again")
        trial.picture("offline-2-asked")
    say(f"{trial.system}: offline, the game runs and says nothing until it is asked")


def check_refused(trial: Trial, new: str, api: str) -> None:
    before = content(trial.system, trial.title, trial.program)
    with trial.running("refused", api):
        trial.expect(f"Update to {product_updates.number(new)}")
        trial.choose()
        trial.expect("Try Again", UPDATE_SECONDS)
        trial.picture("refused")
    if content(trial.system, trial.title, trial.program) != before:
        raise Refused("a wrongly signed release changed the installed files")
    trial.forget_check()
    say(f"{trial.system}: a wrongly signed release is refused and nothing is replaced")


def prepare(title: Title, system: str, folder: Path, package: Path, port: int) -> Trial:
    for program in ("gamescope", "wine") if system == "windows" else ("gamescope",):
        if shutil.which(program) is None:
            raise Refused(f"{program} is not installed; the {system} package cannot be started here")
    trial = Trial(title, system, folder, port, install(system, package, title, folder / "Spiele ż"))
    if system == "windows":
        subprocess.run(["wineboot", "--init"], env=trial.environment(""), check=True, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL)
        # That session has no display; the game's own must not join it.
        subprocess.run(["wineserver", "-k", "-w"], env=trial.environment(""), check=False)
    return trial


def check_live(root: Path, title: Title, product: str, system: str, package: Path, old: str, new: str,
               port: int = 48950) -> None:
    """The package of the release before, updated from the public page."""
    trial = prepare(title, system, fresh(root, system), package, port)
    update(trial, old, new, "")


def check(title: Title, product: str, system: str, port: int, again: bool) -> None:
    folder = fresh(title.root, system, ("keys", OLD, NEW) if again else ())
    module = local_release()
    key = module.Key(folder / "keys", "working")
    stranger = module.Key(folder / "keys", "stranger")
    old = build(title, product, system, OLD, key.public, folder)
    new = build(title, product, system, NEW, key.public, folder)
    server = module.Server(product_updates.origin_repository(title.root), NOTES)
    packages = {PLATFORMS[system]: (new.name, new.read_bytes())}
    trial = prepare(title, system, folder, old, port)
    check_offline(trial)
    server.publish(stranger, title.name, product_updates.number(NEW), packages)
    check_refused(trial, NEW, server.address)
    server.publish(key, title.name, product_updates.number(NEW), packages)
    update(trial, OLD, NEW, server.address)
    installed = content(system, title, trial.program)
    if any(installed.get(name) != data for name, data in packaged(system, new).items()):
        raise Refused(f"{trial.program} is not the newer package's")


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("system", choices=tuple(PLATFORMS))
    parser.add_argument("--product", required=True, help="the title's port target, e.g. tekken3_port")
    parser.add_argument("--port", type=int, default=48950, help="the control channel's port")
    parser.add_argument("--kept-packages", action="store_true", help="try the packages of the last run again")
    args = parser.parse_args(argv)
    try:
        title = resolve_title(Path.cwd().resolve())
        if not title.updates:
            raise Refused(f"{title.name} does not declare updates; see product_updates.py")
        check(title, args.product, args.system, args.port, args.kept_packages)
    except (Refused, Mismatch) as error:
        print(f"REFUSED: {error}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
