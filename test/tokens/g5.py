import errno
import os
import sys

CAP = 32


def write_line(data: bytes) -> None:
    try:
        sys.stdout.buffer.write(data + b"\n")
        sys.stdout.buffer.flush()
    except OSError:
        pass


def main() -> int:
    fd = sys.stdin.fileno()
    buf = bytearray()
    dropping = False
    kept = 0
    end_code = 0
    while True:
        try:
            chunk = os.read(fd, 4096)
        except OSError as exc:
            end_code = 2 if exc.errno == errno.EBADF else 3
            break
        if not chunk:
            if not dropping and buf:
                kept += 1
                write_line(f"{kept}: ".encode("ascii") + bytes(buf))
            break
        for b in chunk:
            if dropping:
                if b == 0x0A:
                    dropping = False
            elif b == 0x0A:
                if buf:
                    kept += 1
                    write_line(f"{kept}: ".encode("ascii") + bytes(buf))
                    buf.clear()
            elif len(buf) == CAP:
                buf.clear()
                dropping = True
                write_line(b"skip: line over 32 bytes")
            else:
                buf.append(b)
    write_line(f"kept {kept}".encode("ascii"))
    return end_code


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except KeyboardInterrupt:
        raise SystemExit(130)
