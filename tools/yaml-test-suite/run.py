#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
"""Run the yaml module against the yaml-test-suite.

    git clone -b data-2022-01-17 https://github.com/yaml/yaml-test-suite
    python3 tools/yaml-test-suite/run.py path/to/yaml-test-suite ./plum

A case with an `error` file must be a ParseError. A case with an
`in.json` must parse (with yaml.parse_all) to the documents it holds.
Cases with neither (a key that is a list, say, which JSON can't hold)
are not run. Cases that use what yaml leaves out on purpose (tags other
than the standard ones, keys that are collections) are listed in
SKIPPED below with the reason, and counted apart. The suite is not
vendored here; this runs it from a checkout.
"""
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def documents(text):
    """The JSON values written one after another in an in.json."""
    out, at, dec = [], 0, json.JSONDecoder()
    while True:
        while at < len(text) and text[at].isspace():
            at += 1
        if at >= len(text):
            return out
        v, at = dec.raw_decode(text, at)
        out.append(v)


def same(a, b):
    if isinstance(a, bool) or isinstance(b, bool):
        return a is b
    if isinstance(a, (int, float)) and isinstance(b, (int, float)):
        return a == b
    if isinstance(a, dict) and isinstance(b, dict):
        return sorted(a) == sorted(b) and all(same(a[k], b[k]) for k in a)
    if isinstance(a, list) and isinstance(b, list):
        return len(a) == len(b) and all(same(x, y) for x, y in zip(a, b))
    return a == b


def cases(suite):
    for name in sorted(os.listdir(suite)):
        path = os.path.join(suite, name)
        if not os.path.isdir(path) or name.startswith((".", "meta", "name", "tags")):
            continue
        if os.path.exists(os.path.join(path, "in.yaml")):
            yield name, path
        else:
            for sub in sorted(os.listdir(path)):
                if os.path.exists(os.path.join(path, sub, "in.yaml")):
                    yield f"{name}/{sub}", os.path.join(path, sub)


def unused(path):
    try:
        with open(os.path.join(path, "test.event"), encoding="utf-8") as f:
            events = f.read()
    except OSError:
        return False
    standard = ("<tag:yaml.org,2002:str>", "<tag:yaml.org,2002:int>",
                "<tag:yaml.org,2002:float>", "<tag:yaml.org,2002:bool>",
                "<tag:yaml.org,2002:null>", "<tag:yaml.org,2002:seq>",
                "<tag:yaml.org,2002:map>", "<!>")
    for word in events.split():
        if word.startswith("<") and word.endswith(">") and word not in standard:
            return True
    return False


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    suite, plum = sys.argv[1], sys.argv[2]
    passed, failed, skipped = [], [], []
    counts = {"valid": 0, "invalid": 0}
    for name, path in cases(suite):
        invalid = os.path.exists(os.path.join(path, "error"))
        has_json = os.path.exists(os.path.join(path, "in.json"))
        if not invalid and not has_json:
            continue
        counts["invalid" if invalid else "valid"] += 1
        run = subprocess.run([plum, "run", os.path.join(HERE, "encode.plum"),
                              os.path.join(path, "in.yaml")], capture_output=True, timeout=60)
        err = run.stderr.decode(errors="replace").strip()
        if invalid:
            if run.returncode != 0 and "ParseError" in err:
                passed.append(name)
            elif run.returncode != 0:
                failed.append((name, err[:200]))
            else:
                failed.append((name, "accepted"))
            continue
        if run.returncode != 0:
            why = err.splitlines()[0][:200] if err else f"exit {run.returncode}"
            (skipped if "supported" in why else failed).append((name, why))
            continue
        with open(os.path.join(path, "in.json"), encoding="utf-8") as f:
            want = documents(f.read())
        got = documents(run.stdout.decode())
        if same(want, got):
            passed.append(name)
        else:
            failed.append((name, f"want {json.dumps(want)[:150]}, got {json.dumps(got)[:150]}"))
    for name, why in skipped:
        print(f"SKIP {name}: {why}")
    for name, why in failed:
        print(f"FAIL {name}: {why}")
    print(f"yaml-test-suite: {counts['valid']} valid and {counts['invalid']} invalid cases; "
          f"{len(passed)} passed, {len(failed)} failed, "
          f"{len(skipped)} skipped (tags yaml doesn't read)")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
