import os
import selectors
import subprocess
import sys
import time

CMD = ["/bin/echo", "hello from a child"]
TIMEOUT_SEC = 2.0
OUT_CAP = 64
ERR_CAP = 64


def say(data: bytes, code: int) -> int:
    try:
        sys.stdout.buffer.write(data)
        sys.stdout.buffer.flush()
    except OSError:
        return 1
    return code


def valid_cmd(cmd: list[str]) -> bool:
    return bool(cmd) and bool(cmd[0]) and all("\x00" not in a for a in cmd)


def kill_reap(proc: subprocess.Popen[bytes]) -> None:
    try:
        proc.kill()
    except OSError:
        pass
    try:
        proc.wait()
    except OSError:
        pass


def run_bounded(cmd: list[str]) -> tuple[str, int, bytes]:
    try:
        proc = subprocess.Popen(
            cmd,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
        )
    except OSError:
        return ("spawn", 0, b"")
    assert proc.stdout is not None and proc.stderr is not None
    out = bytearray()
    err = bytearray()
    deadline = time.monotonic() + TIMEOUT_SEC
    sel = selectors.DefaultSelector()
    sel.register(proc.stdout, selectors.EVENT_READ, ("out", OUT_CAP, out))
    sel.register(proc.stderr, selectors.EVENT_READ, ("err", ERR_CAP, err))
    try:
        while sel.get_map():
            rem = deadline - time.monotonic()
            if rem <= 0:
                kill_reap(proc)
                return ("timeout", 0, b"")
            events = sel.select(timeout=rem)
            if not events:
                kill_reap(proc)
                return ("timeout", 0, b"")
            for key, _ in events:
                _, cap, buf = key.data
                chunk = os.read(key.fd, cap + 1 - len(buf))
                if not chunk:
                    sel.unregister(key.fileobj)
                    key.fileobj.close()
                else:
                    buf.extend(chunk)
                    if len(buf) > cap:
                        kill_reap(proc)
                        return ("over", 0, b"")
        rem = max(0.0, deadline - time.monotonic())
        try:
            rc = proc.wait(timeout=rem)
        except subprocess.TimeoutExpired:
            kill_reap(proc)
            return ("timeout", 0, b"")
    finally:
        for key in list(sel.get_map().values()):
            sel.unregister(key.fileobj)
            key.fileobj.close()
        sel.close()
    if rc < 0:
        return ("signal", -rc, bytes(out))
    return ("exit", rc, bytes(out))


def main() -> int:
    if not valid_cmd(CMD):
        return say(b"bad command\n", 2)
    kind, code, out = run_bounded(CMD)
    if kind == "exit":
        return say(f"exit {code}: ".encode("ascii") + out, 0)
    if kind == "signal":
        return say(b"killed by a signal\n", 1)
    if kind == "spawn":
        return say(b"spawn failed\n", 1)
    if kind == "timeout":
        return say(b"timed out\n", 1)
    return say(b"output over the cap\n", 1)


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except KeyboardInterrupt:
        raise SystemExit(130)
