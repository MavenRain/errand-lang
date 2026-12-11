import json
import sys

INPUT = '{"name": " errand ", "count": 41}'


def report(obj: object) -> str:
    if not isinstance(obj, dict):
        return "no name"
    name = obj.get("name")
    if not isinstance(name, str):
        return "no name"
    count = obj.get("count")
    if not isinstance(count, int) or isinstance(count, bool):
        return "no count"
    return f"{name.strip().upper()} {count + 1}"


def main() -> int:
    try:
        parsed = json.loads(INPUT)
    except ValueError:
        line = "bad json\n"
    else:
        line = f"{report(parsed)}\n"
    try:
        sys.stdout.write(line)
        sys.stdout.flush()
    except OSError:
        return 1
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except KeyboardInterrupt:
        raise SystemExit(130)
