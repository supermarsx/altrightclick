"""Validate a fresh OpenCppCoverage report using production source files only."""
from pathlib import Path, PureWindowsPath
import sys
import xml.etree.ElementTree as ET


def measure(report, repo):
    root = ET.parse(report)
    # Accept both repository-relative paths and tool output split into
    # a drive-only <source> and a drive-relative filename.
    sources = [x.text or "" for x in root.iter("source")] or [""]
    repo = Path(repo).resolve()
    production = {p.relative_to(repo).as_posix() for p in (repo/"src").rglob("*.cpp")}
    production.discard("src/icon_gen.cpp")  # resource generator, not in shipping process
    headers = {p.relative_to(repo).as_posix() for p in (repo/"include"/"arc").rglob("*.h")}
    names = {p.casefold():p for p in production | headers}
    base = PureWindowsPath(str(repo))
    data = {}
    for cls in root.iter("class"):
        path = PureWindowsPath(cls.attrib["filename"])
        possibilities = [path]
        for source in sources:
            pref = PureWindowsPath(source)
            if pref.drive and not pref.root:
                pref = PureWindowsPath(pref.drive + "/")
            possibilities.append(pref / path)
        for candidate in possibilities:
            if candidate.is_absolute():
                try:
                    candidate = candidate.relative_to(base)
                except ValueError:
                    continue
            key = names.get(candidate.as_posix().casefold())
            if key:
                break
        else:
            continue
        lines = data.setdefault(key, {})
        for item in cls.findall("./lines/line"):
            number, hits = int(item.attrib["number"]), int(item.attrib["hits"])
            if number <= 0 or hits < 0:
                raise ValueError(f"invalid line data: {key}")
            lines[number] = lines.get(number, False) or hits > 0
    missing = sorted(file for file in production if not data.get(file))
    if missing:
        raise ValueError("missing production translation units: " + ", ".join(missing))
    counts = {name:(sum(lines.values()), len(lines)) for name, lines in data.items()}
    for name in sorted(counts):
        print(f"{name}: {counts[name][0]}/{counts[name][1]}")
    hit = sum(pair[0] for pair in counts.values())
    total = sum(pair[1] for pair in counts.values())
    if not production or not total:
        raise ValueError("empty production coverage")
    return hit, total


if __name__ == "__main__":
    hit, total = measure(sys.argv[1], Path(__file__).resolve().parents[1])
    print(f"Production coverage: {hit}/{total} ({100 * hit / total:.2f}%)")
    sys.exit(0 if 100 * hit >= 90 * total else 1)
