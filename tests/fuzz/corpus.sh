#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
#
# Build the seed corpora of the fuzz targets into DIR/NAME, from the
# repository's own tests and examples (nothing large is committed).
#
# Usage: sh tests/fuzz/corpus.sh DIR

dir=${1:?usage: corpus.sh DIR}
here=$(dirname "$0")
root="$here/../.."

rm -rf "$dir"
for t in lexer parser check run json format http inflate bigint regex decimal yaml xml markdown template websocket; do
    mkdir -p "$dir/$t"
done

# Programs: every .plum in the tests, the examples and the standard library.
n=0
for f in $(find "$root/tests" "$root/examples" "$root/src/stdlib/plum" -name '*.plum' | sort); do
    n=$((n + 1))
    for t in lexer parser check run; do
        cp "$f" "$dir/$t/$n.plum"
    done
done

# JSON: the documents the tests use, and a few made here.
i=0
for doc in '{}' '[]' 'null' 'true' '0' '-0.0e+1' '"aé😀\n"' \
    '{"a": [1, 2.5, "x", null, false], "b": {"c": {}}}' '[[[[[[[[1]]]]]]]]' \
    '{"a": 1, "a": 2}' '1e999' '123456789012345678901234567890' '"\ud800"'; do
    i=$((i + 1))
    printf '%s' "$doc" >"$dir/json/$i.json"
done
for f in $(find "$root/tests" "$root/examples" -name '*.json' | sort); do
    i=$((i + 1))
    cp "$f" "$dir/json/$i.json"
done

# YAML: the documents the tests use, and a few made here.
i=0
for doc in '' 'a: 1' '- a\n- b' '{a: [1, 2.5, "x", null, ~]}' 'k: |\n  line\n  two\n' \
    'k: >-\n  folded\n\n  text\n' 'a: &a [1]\nb: *a\nc:\n  <<: {x: 1}\n' \
    '--- 1\n--- 2\n...\n' '"esc \\x41 \\u00e9"' "'it''s'" '? k\n: v' '!!str 1' \
    '- - - x\n  - y\n- z: [a, {b: c}]'; do
    i=$((i + 1))
    printf '%b' "$doc" >"$dir/yaml/$i.yaml"
done
for f in $(find "$root/tests" "$root/examples" "$root/.github" -name '*.yml' -o -name '*.yaml' | sort); do
    i=$((i + 1))
    cp "$f" "$dir/yaml/$i.yaml"
done

# XML: the documents the tests use, and a few made here.
i=0
for doc in '<a/>' '<?xml version="1.0" encoding="UTF-8"?>\n<a x="1">t<b/>&amp;&#233;</a>' \
    '<x:a xmlns:x="urn:x" xmlns="urn:d"><b/><c xmlns=""/></x:a>' '<a><![CDATA[<raw>]]><!-- c --><?pi x?></a>' \
    '<!DOCTYPE a SYSTEM "a.dtd"><a>  <b> x </b>  </a>' '<!DOCTYPE a [<!ENTITY e "x">]><a>&e;</a>'; do
    i=$((i + 1))
    printf '%b' "$doc" >"$dir/xml/$i.xml"
done
for f in $(find "$root/tests" "$root/examples" -name '*.xml' -o -name '*.rss' -o -name '*.svg' | sort); do
    i=$((i + 1))
    cp "$f" "$dir/xml/$i.xml"
done

# Markdown: the documents in the repository, and a few made here.
i=0
for doc in '' '# h\n\n*a* **b** `c`' '- a\n  - b\n\n1. c' '> q\n> > r' '```x\ncode\n```' \
    '[a][b]\n\n[b]: /u "t"' '<div>\n*x*\n</div>' '<a href="javascript:x">y</a> [z](javascript:z)' \
    '![i](data:image/svg+xml,x) &copy; &#x1F351;' '***a*b**c*' '[[[[a]]]]' '\tcode\n    more' \
    'a  \nb\\\nc' 'H\n===\n\n---'; do
    i=$((i + 1))
    printf '%b' "$doc" >"$dir/markdown/$i.md"
done
for f in $(find "$root/docs" "$root/tests" "$root/examples" -name '*.md' | sort); do
    i=$((i + 1))
    cp "$f" "$dir/markdown/$i.md"
done

# Templates: the repository's own, and a few made here.
i=0
for doc in '' 'Hello {{ name }}!' '{% for i in items %}{{ loop.index }}{{ i }}{% else %}-{% end %}' \
    '{% if n > 2 and "a" in user.tags %}y{% elif not empty %}z{% else %}w{% end %}' \
    '{{ user | json | raw }} {{ items | join(", ") | upper }} {{ nope | default(1) }}' \
    '{% include "part" %}{% include "page" %}' '{# c #}\n  {%- if 1 -%}  x  {%- end %}' \
    '{{ user["name"] }}{{ items.0 }}{{ (n) }}' '{% for k, v in user %}{{ k }}={{ v }}{% end %}'; do
    i=$((i + 1))
    printf '%b' "$doc" >"$dir/template/$i.txt"
done
for f in $(find "$root/tests" "$root/examples" -path '*template*' -type f | sort); do
    i=$((i + 1))
    cp "$f" "$dir/template/$i.txt"
done

# Formats: a value kind byte, eight bytes of number, the format, a zero
# byte and a string (fuzz_format.c).
i=0
for kind in 0 1 2 5; do
    for fmt in '' '.2' '5' '<10' '>10' '^9' '*^9' 'x' 'X' 'o' 'b' 'e' '.3f' '08.2' 'd' '.0'; do
        i=$((i + 1))
        printf "\\$kind\\001\\002\\003\\004\\005\\006\\007\\010%s\\000h\\303\\251llo" "$fmt" \
            >"$dir/format/$i"
    done
done

# HTTP: requests and responses.
i=0
for msg in 'GET /a/7?x=1&y=%20 HTTP/1.1\r\nhost: x\r\n\r\n' \
    'POST /j HTTP/1.1\r\ncontent-length: 7\r\n\r\n{"a":1}' \
    'POST /j HTTP/1.1\r\ntransfer-encoding: chunked\r\n\r\n3\r\n[1]\r\n0\r\n\r\n' \
    'GET /a/1 HTTP/1.1\r\n\r\nGET /a/2 HTTP/1.0\r\nconnection: close\r\n\r\n' \
    'HTTP/1.1 200 OK\r\ncontent-length: 5\r\n\r\nhello' \
    'HTTP/1.1 200 OK\r\ntransfer-encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\n\r\n' \
    'HTTP/1.1 404 Not Found\r\n\r\nrest of the body' \
    'http://example.com:8080/path?q=1'; do
    i=$((i + 1))
    printf '%b' "$msg" >"$dir/http/$i"
done

# Compressed data: a format byte (0 raw, 1 zlib, 2 gzip), then the data;
# a few made by hand and, where there is a gzip, files it compressed.
unhex() {
    h=$1
    while [ -n "$h" ]; do
        pair=${h%"${h#??}"}
        h=${h#??}
        printf "\\$(printf '%03o' "0x$pair")"
    done
}
i=0
for hex in 00030000 01789c030000000001 00010600f9ff73746f726564 00cb48cdc9c957c8402701 \
    01789ccb48cdc9c90700062c0215 0005c1310100000803a02a56639a60fd0f416a9dd448ad937a \
    021f8b08000000000002ffcbcf4b5500004961ac23040000001f8b08000000000002ff2b29cf0700668aca1103000000; do
    i=$((i + 1))
    unhex "$hex" >"$dir/inflate/$i"
done
if command -v gzip >/dev/null 2>&1; then
    for f in "$root/README.md" "$root/src/vm/vm.c" "$root/docs/spec.md"; do
        for level in 1 6 9; do
            i=$((i + 1))
            { printf '\002'; head -c 20000 "$f" | gzip -n -$level; } >"$dir/inflate/$i"
        done
    done
fi

# Integers, for bigint.parse in bases 2 to 36.
i=0
for num in '0' '-0' '+7' '1_000_000' '18446744073709551616' '-9223372036854775809' \
    'ffffffffffffffffffffffffffffffff' 'zz_zz' '1010101' '12x' '_1' '1__2' '' '-'; do
    i=$((i + 1))
    printf '%s' "$num" >"$dir/bigint/$i"
done

# Regex: a pattern, a newline, and a text.
i=0
for case in 'a(b|c)*d\nxabcbd' '(?i)ПРИВЕТ\nпривет' '^(\\w+)@(?<host>\\w+)$\nbob@home' \
    '(a*)*b\naaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa' '[^\\d\\s]+?x{2,3}\nab xxx' \
    '(?m)^.$\na\nb\n' '\\bfoo\\B\nfoobar foo' 'x*\nabxd' '[\\x{1F600}-\\x{1F64F}]\n😀' \
    '(|a)+?(?s:.)\naa' '(?P<n>a)|b{0,2}?\nbbba'; do
    i=$((i + 1))
    printf '%b' "$case" >"$dir/regex/$i"
done

# Decimal numbers, for Decimal(text).
i=0
for num in '0' '-0.00' '12.30' '+.5' '5.' '1_000.000_1' '1e3' '-1.5E-7' '0.1' '2.675' \
    '99999999999999999999.999999999' '1e10001' '1.2.3' '12,30' 'inf' ''; do
    i=$((i + 1))
    printf '%s' "$num" >"$dir/decimal/$i"
done

# WebSocket: frames as a client sends them (masked) and as a server does.
i=0
for frames in '818537fa213d7f9f4d5158880203e8' '810548656c6c6f880203e8' \
    '0183000000004142438980000000008083000000004344458800' \
    '827e0100' '827f0000000000010000' '8a00' '890548656c6c6f' '8802000a' \
    '88820000000003ed' '8102c328' '83817a7a7a7a00' 'c10161'; do
    i=$((i + 1))
    # each pair of hex digits as an octal escape, which every printf reads
    printf '%b' "$(echo "$frames" | awk '{
        for (k = 1; k < length($0); k += 2) {
            hi = index("0123456789abcdef", substr($0, k, 1)) - 1
            lo = index("0123456789abcdef", substr($0, k + 1, 1)) - 1
            printf "\\0%o", hi * 16 + lo
        }
    }')" >"$dir/websocket/$i"
done
