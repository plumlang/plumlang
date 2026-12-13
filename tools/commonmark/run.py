#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
"""Run the markdown module against the CommonMark specification's examples.

    curl -o spec.json https://spec.commonmark.org/0.31.2/spec.json
    python3 tools/commonmark/run.py spec.json ./plum [--verbose]

Each example's Markdown goes through markdown.to_html(text, html: good)
(the specification's examples pass raw HTML through), and the result must
be the example's HTML exactly. Prints the examples that fail, the number
that pass in each section and in all. The file is not vendored here.
"""
import collections
import json
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    spec, plum = sys.argv[1], sys.argv[2]
    verbose = "--verbose" in sys.argv[3:]
    with open(spec, encoding="utf-8") as f:
        examples = json.load(f)
    passed = collections.Counter()
    total = collections.Counter()
    failed = []
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "example.md")
        for ex in examples:
            with open(path, "w", encoding="utf-8", newline="") as f:
                f.write(ex["markdown"])
            run = subprocess.run([plum, "run", os.path.join(HERE, "render.plum"), path],
                                 capture_output=True, timeout=60)
            got = run.stdout.decode("utf-8", errors="replace")
            total[ex["section"]] += 1
            if run.returncode == 0 and got == ex["html"]:
                passed[ex["section"]] += 1
            else:
                failed.append((ex, got, run.stderr.decode(errors="replace")))
    for ex, got, err in failed:
        print(f"FAIL example {ex['example']} ({ex['section']})")
        if verbose:
            print("  markdown:", json.dumps(ex["markdown"]))
            print("  want:    ", json.dumps(ex["html"]))
            print("  got:     ", json.dumps(got), err.strip()[:200])
    for section in total:
        print(f"{section}: {passed[section]}/{total[section]}")
    print(f"commonmark: {sum(passed.values())} of {sum(total.values())} examples pass")
    sys.exit(0)


if __name__ == "__main__":
    main()
