import sys

CAP = 16


def say(data: bytes, code: int) -> int:
    try:
        sys.stdout.buffer.write(data)
        sys.stdout.buffer.flush()
    except OSError:
        return 1
    return code


def main() -> int:
    if len(sys.argv) < 2:
        return say(b"usage: g3 PATH\n", 2)
    path = sys.argv[1]
    if not path or "\x00" in path:
        return say(b"bad path\n", 2)
    try:
        with open(path, "rb") as f:
            data = f.read(CAP + 1)
    except OSError:
        return say(b"read failed\n", 1)
    if len(data) > CAP:
        return say(b"capOver: the file is larger than 16 bytes\n", 3)
    return say(data, 0)


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except KeyboardInterrupt:
        raise SystemExit(130)
