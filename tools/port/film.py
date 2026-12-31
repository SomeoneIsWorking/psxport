"""Films a hidden run of a port: every picture the player would see and the game's sound, exact at any host load.

    from film import Film
    with Film(executable, Path("scratch/film"), disc=image, settings={"aspect": "1", "fps60": "1"}) as film:
        film.wait(300)                              # pictures shown, not seconds
        print(film.send("warp 1/0"))
        film.send("state save " + str(film.out / "start.state"))
        film.take("run", 480, [(30, "press right"), (200, "tap x 20"), (400, "release right")])

A take is ``out/<name>.mov``: 60 fps, near-lossless H.264 with 16-bit sound, for re-harness ``tools/trailer_cut.py``. Its events
are control-channel commands (``help`` lists them: pad, key, mouse, touch, cvar, state) at a picture of the take; one
lands a picture or two after its number. The game waits while a picture is encoded, so a slow host changes nothing. The sound stands
still while a menu holds the game, so a take that opens one keeps its sound only up to there. ``settings`` are lines of the
settings file. Without a ``disc`` a collection opens on its game selector, the discs named in ``environment``. Two takes of one
moment with different settings: load the same ``state`` before each.

The run needs a display: headless gamescope on a machine without a session. Plan 0294.
"""

from __future__ import annotations

import atexit
import io
import os
import re
import select
import socket
import subprocess
import sys
import threading
import time
from collections.abc import Iterable, Mapping
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from dbgclient import LiveClient  # noqa: E402
from launch_environment import agent_environment  # noqa: E402

FPS = 60
STILL = 180  # seconds without a counted picture that end a take; the pictures of a movie are not counted


class Film:
    def __init__(self, executable: Path, out: Path, *, disc: str | None, settings: Mapping[str, str] | None = None,
                 size: tuple[int, int] = (1920, 1080), port: int = 5988, environment: Mapping[str, str] | None = None,
                 threads: int = 3) -> None:
        with socket.socket() as probe:
            if probe.connect_ex(("127.0.0.1", port)) == 0:
                raise RuntimeError(f"another game answers on control port {port}; choose another")
        self.out = out.resolve()
        self.out.mkdir(parents=True, exist_ok=True)
        self.threads = threads
        seed = self.out / "settings.ini"
        seed.write_text("".join(f"{name}={value}\n" for name, value in (settings or {}).items()))
        self.log = (self.out / "run.log").open("w")
        env = agent_environment(os.environ, seed, card=self.out / "card.mcr")
        env |= {"PSXPORT_PRESENT_SINK": "%dx%d" % size, "PSXPORT_DEBUG_SERVER": str(port), **(environment or {})}
        self.game = subprocess.Popen([str(executable), *([disc] if disc else [])], env=env, stdout=self.log, stderr=subprocess.STDOUT)
        atexit.register(self._end)  # a title's script may fail before it entered the `with`
        self.client = LiveClient(port)
        self._until_answers()

    def __enter__(self) -> Film:
        return self

    def __exit__(self, *_: object) -> None:
        if self.game.poll() is None:
            self.client.quit()
        self._end(20)

    def _end(self, patience: float = 0) -> None:
        if self.game.poll() is None:
            try:
                self.game.wait(patience)
            except subprocess.TimeoutExpired:
                self.game.kill()
                self.game.wait()
        self.log.close()

    def _until_answers(self) -> None:
        for _ in range(240):
            if self.game.poll() is not None:
                break
            try:
                self.client.frame()
                return
            except (OSError, RuntimeError):
                time.sleep(0.5)
        raise RuntimeError(f"the game does not answer; see {self.out / 'run.log'}")

    def send(self, line: str) -> str:
        return self.client.send(line).strip()

    def wait(self, pictures: int) -> None:
        shown = self.client.frames()["total"]
        end = shown + pictures
        limit = time.monotonic() + STILL
        while shown < end:
            now = self.client.frames()["total"]
            if now != shown:
                shown, limit = now, time.monotonic() + STILL
            elif time.monotonic() > limit:
                raise RuntimeError(f"no new pictures for {STILL} seconds: a menu that holds the game is open")
            time.sleep(0.02)

    def shot(self, name: str) -> Path:
        path = self.out / f"{name}.png"
        self.send(f"pshot {path}")
        return path

    @staticmethod
    def _picture(frames: io.RawIOBase, name: str, size: int) -> bytes:
        """The next picture, shorter at the end of the film; a minute without any of it is a game that hangs."""
        picture = bytearray()
        while len(picture) < size:
            if not select.select([frames], [], [], 60)[0]:
                raise RuntimeError(f"{name}: no picture for a minute")
            if not (part := frames.read(size - len(picture))):
                break
            picture += part
        return bytes(picture)

    def take(self, name: str, pictures: int, events: Iterable[tuple[int, str]] = ()) -> Path:
        pipe, sound, picture = (self.out / f"{name}.{kind}" for kind in ("pipe", "wav", "video.mkv"))
        pipe.unlink(missing_ok=True)
        os.mkfifo(pipe)
        script = sorted(events, key=lambda event: event[0])
        shown, moved = 0, threading.Condition()
        replies: list[str] = []

        def play() -> None:
            for at, line in script:
                with moved:
                    moved.wait_for(lambda at=at: shown >= at)
                if at <= pictures:
                    replies.append(f"{at} {line}: {self.send(line)}")
            with moved:
                moved.wait_for(lambda: shown >= pictures)
            replies.append(self.send("film"))

        self.send(f"wav {sound}")
        # The reading end is open before the game opens the other, so a game that refuses the command is heard and not waited for.
        with open(os.open(pipe, os.O_RDONLY | os.O_NONBLOCK), "rb", buffering=0) as frames:
            opened = self.send(f"film {pipe}")
            found = re.search(r"(\d+)x(\d+) (bgra|rgba)", opened)
            if not found:
                raise RuntimeError(f"{name}: the game does not film (a build from before the command?): {opened}")
            width, height, order = int(found[1]), int(found[2]), found[3]
            encoder = subprocess.Popen(
                ["ffmpeg", "-loglevel", "error", "-y", "-f", "rawvideo", "-pix_fmt", order, "-s", f"{width}x{height}", "-r", str(FPS),
                 "-i", "-", "-c:v", "libx264", "-preset", "veryfast", "-crf", "8", "-threads", str(self.threads),
                 "-pix_fmt", "yuv444p", str(picture)], stdin=subprocess.PIPE)
            assert encoder.stdin
            player = threading.Thread(target=play, daemon=True)
            player.start()
            while len(frame := self._picture(frames, name, width * height * 4)) == width * height * 4:
                if shown < pictures:
                    encoder.stdin.write(frame)
                with moved:
                    shown += 1
                    moved.notify_all()
            with moved:  # the game ended early: let the script run out
                ended = shown
                shown = max(shown, pictures, *(at for at, _ in script), 0)
                moved.notify_all()
            encoder.stdin.close()
            player.join()
        self.send(f"wav {self.out / 'rest.wav'}")
        pipe.unlink()
        if encoder.wait() or ended < pictures:
            raise RuntimeError(f"{name}: {ended} of {pictures} pictures, encoder {encoder.returncode}")
        film = self.out / f"{name}.mov"
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", str(picture), "-i", str(sound), "-c:v", "copy", "-af",
                        "aresample=48000,apad", "-shortest", "-c:a", "pcm_s16le", str(film)], check=True)
        for rest in (picture, sound):
            rest.unlink()
        for reply in replies:
            print(f"[film] {name}: {reply}", flush=True)
        return film
