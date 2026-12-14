#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
#
# Tests of packages (docs/orchard.md), offline: the packages in
# tests/orchard/packages are packed with `plum package` into an Orchard
# index in a temporary directory, which `plum add` and the rest read
# through PLUM_ORCHARD=file:///... . The cache goes to a temporary
# PLUM_HOME. If python3 is there, the same index is also served over HTTP
# on 127.0.0.1, to test the network path (PLUM_ORCHARD_NO_HTTP=1 skips it).
#
# Usage: sh tests/orchard.sh ./plum

PLUM=${1:-./plum}
case $PLUM in
    /* | [A-Za-z]:*) ;;
    *) PLUM=$(pwd)/$PLUM ;;
esac
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d)
server=
servers=
cleanup() {
    for pid in $server $servers; do kill "$pid" 2>/dev/null; done
    rm -rf "$tmp"
}
trap cleanup EXIT

# Paths as plum.exe sees them on Windows (MSYS2); as they are elsewhere.
native() {
    if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else printf '%s\n' "$1"; fi
}

NO_COLOR=1
export NO_COLOR
unset FORCE_COLOR
PLUM_HOME=$(native "$tmp/home")
export PLUM_HOME
registry="$tmp/registry"
PLUM_ORCHARD="file://$(native "$registry" | sed 's|^\([A-Za-z]:\)|/\1|')"
export PLUM_ORCHARD

pass=0
fail=0

# check NAME EXPECTED_EXIT PATTERN STREAM -- ARGS...: run plum in the
# current directory; PATTERN (for grep) must be in std$STREAM.
check() {
    name=$1 want=$2 pattern=$3 stream=$4
    shift 5
    "$PLUM" "$@" >"$tmp/out" 2>"$tmp/err" </dev/null
    got=$?
    tr -d '\r' <"$tmp/out" >"$tmp/out.txt"
    tr -d '\r' <"$tmp/err" >"$tmp/err.txt"
    if [ "$got" -ne "$want" ]; then
        echo "FAIL $name: exit $got, expected $want"
        sed 's/^/    /' "$tmp/out.txt" "$tmp/err.txt" | head -n 20
        fail=$((fail + 1))
        return
    fi
    if ! grep -q -- "$pattern" "$tmp/$stream.txt"; then
        echo "FAIL $name: std$stream does not contain '$pattern'"
        sed 's/^/    /' "$tmp/out.txt" "$tmp/err.txt" | head -n 20
        fail=$((fail + 1))
        return
    fi
    pass=$((pass + 1))
}

# same FILE1 FILE2: the same bytes (cksum: cmp isn't everywhere, MSYS2 among them).
same() {
    [ -f "$1" ] && [ -f "$2" ] && [ "$(cksum <"$1")" = "$(cksum <"$2")" ]
}

# expect NAME COMMAND...: a shell command that must succeed.
expect() {
    name=$1
    shift
    if "$@"; then
        pass=$((pass + 1))
    else
        echo "FAIL $name"
        fail=$((fail + 1))
    fi
}

# ---- An index, made as the registry's publish workflow makes it ----

mkdir -p "$registry/index" "$registry/packages" "$tmp/bundles" "$tmp/entries"
entries="$tmp/entries"

# publish DIR DEPENDENCIES_JSON [PLUM_RANGE]: package (a copy of) DIR and
# list it in the index of $registry (its entries in $entries). A package
# with dependencies installs them first, from the index.
publish() {
    rm -rf "$tmp/src"
    mkdir -p "$tmp/src"
    cp -R "$1" "$tmp/src/pkg"
    if ! (cd "$tmp/src/pkg" && "$PLUM" package --out "$(native "$tmp/bundles")") >"$tmp/pack" 2>&1; then
        echo "FAIL packaging $1"
        sed 's/^/    /' "$tmp/pack"
        fail=$((fail + 1))
        return
    fi
    file=$(tr -d '\r' <"$tmp/pack" | sed -n 's|^  .*/\([^/]*\.plumpkg\)$|\1|p')
    sha=$(tr -d '\r' <"$tmp/pack" | sed -n 's/^  sha256 //p')
    base=${file%.plumpkg}
    pname=${base%-*}
    version=${base##*-}
    mkdir -p "$registry/packages/$pname"
    cp "$tmp/bundles/$file" "$registry/packages/$pname/$version.plumpkg"
    printf '{"version": "%s", "sha256": "%s", "dependencies": %s, "plum": "%s", "published": "2026-11-15T00:00:00Z", "yanked": false}\n' \
        "$version" "$sha" "$2" "${3:->=0.0}" >>"$entries/$pname"
}

# index NAME: write index/NA/NAME.json from its entries.
index() {
    prefix=$(printf '%s' "$1" | cut -c1-2)
    mkdir -p "$registry/index/$prefix"
    {
        printf '{"name": "%s", "owners": ["plumlang"], "description": "", "repository": "", "keywords": [],\n "versions": [\n' "$1"
        sed '$!s/$/,/' "$entries/$1"
        printf ']}\n'
    } >"$registry/index/$prefix/$1.json"
}

P="$here/orchard/packages"
publish "$P/hello-orchard-1.0.0" '{}'
publish "$P/hello-orchard-1.1.0" '{}'
publish "$P/colors-1.0.0" '{}'
publish "$P/colors-2.0.0" '{}'
index colors
publish "$P/paint-1.0.0" '{"colors": "^1.0"}'
publish "$P/brush-1.0.0" '{"colors": "^2.0"}'
# packaging installs the dependencies quietly: one line about the package (#276)
expect "package doesn't print the install line" sh -c "! grep -q 'installed; plum.lock written' '$tmp/pack'"
expect "package says 'files'" grep -q '^packaged brush 1.0.0: [0-9]* files, ' "$tmp/pack"
for n in hello-orchard colors paint brush; do index "$n"; done
cat >"$registry/search.json" <<'EOF'
{"packages": [
 {"name": "hello-orchard", "version": "1.1.0", "description": "A friendly greeting: the example package of Orchard", "keywords": ["example", "greeting"]},
 {"name": "colors", "version": "2.0.0", "description": "Colour names, a test fixture", "keywords": ["color", "test"]}
]}
EOF

# ---- The same source always gives the same bundle ----

h1=$(sed -n '1s/.*"sha256": "\([0-9a-f]*\)".*/\1/p' "$tmp/entries/hello-orchard")
mkdir -p "$tmp/again"
(cd "$P/hello-orchard-1.0.0" && "$PLUM" package --out "$(native "$tmp/again")") >"$tmp/again.txt" 2>&1
expect "packaging is reproducible" grep -q "sha256 $h1" "$tmp/again.txt"
expect "a bundle is JSON with sorted keys" grep -q '^{"files":{"LICENSE":' "$tmp/again/hello-orchard-1.0.0.plumpkg"
expect "a bundle ends with its name and version" grep -q '"format":1,"name":"hello-orchard","version":"1.0.0"}$' "$tmp/again/hello-orchard-1.0.0.plumpkg"

# ---- A project that uses packages ----

app="$tmp/app"
mkdir -p "$app"
cat >"$app/plum.toml" <<'EOF'
[package]
name = "app"
version = "0.1.0"
entry = "main.plum"
EOF
cat >"$app/main.plum" <<'EOF'
seed hello_orchard
seed hello_orchard.text.shout
drop(hello_orchard.greet("Ada"))
drop(shout.loud("quiet"))
EOF
cd "$app" || exit 1

check "an undeclared package"           1 "E0908.*run \`plum add hello-orchard\`" err -- run .
check "a stdlib name is no package"     1 "no standard module 'net.nothing'" err -- check "$(native "$here/orchard/stdlib-name.plum")"
check "install with no plum.lock"       0 "0 packages installed; plum.lock written" out -- install
rm plum.lock
check "add the newest version"          0 "added hello-orchard ^1.1.0 (1.1.0)" out -- add hello-orchard
expect "add writes the range"           grep -q '^hello-orchard = "^1.1.0"$' plum.toml
expect "add writes plum.lock"           grep -q '^\[packages.hello-orchard\]$' plum.lock
expect "the lock has the checksum"      grep -q "^sha256 = \"[0-9a-f]\{64\}\"$" plum.lock
check "run with the package"            0 "^Hi, Ada, from the orchard!$" out -- run .
check "seed a module of a package"      0 "^QUIET$" out -- run .
check "install from the lock"           0 "^1 package from plum.lock, 0 downloaded$" out -- install
rm -rf "$tmp/home"
check "install downloads again"         0 "installed hello-orchard 1.1.0" out -- install
check "and it runs"                     0 "^Hi, Ada" out -- run .

# Yanking 1.1.0: a lock that has it still installs it; nothing new picks it.
awk 'NR == 2 { sub(/"yanked": false/, "\"yanked\": true") } { print }' "$tmp/entries/hello-orchard" >"$tmp/y"
mv "$tmp/y" "$tmp/entries/hello-orchard"
index hello-orchard
rm -rf "$tmp/home"
check "a yanked version installs from a lock" 0 "installed hello-orchard 1.1.0" out -- install
check "remove"                          0 "removed hello-orchard" out -- remove hello-orchard
expect "remove takes it out of plum.toml" sh -c '! grep -q hello-orchard plum.toml'
expect "and out of plum.lock"           sh -c '! grep -q hello-orchard plum.lock'
check "a yanked version isn't resolved" 1 "E0922.*1.1.0 would, but it was yanked" err -- add hello-orchard@=1.1.0
check "add skips the yanked version"    0 "added hello-orchard ^1.0.0 (1.0.0)" out -- add hello-orchard
check "the older version runs"          0 "^Hello, Ada" out -- run .

# Checksums: a bundle that changed after it was published is refused.
rm -rf "$tmp/home"
cp "$registry/packages/hello-orchard/1.0.0.plumpkg" "$tmp/good.plumpkg"
sed 's/from the orchard/from elsewhere/' "$tmp/good.plumpkg" >"$registry/packages/hello-orchard/1.0.0.plumpkg"
check "a checksum mismatch is refused"  1 "E0920.*checksum mismatch for hello-orchard 1.0.0" err -- install
expect "nothing was unpacked"           sh -c "! test -e '$tmp/home/orchard/hello-orchard/1.0.0'"
cp "$tmp/good.plumpkg" "$registry/packages/hello-orchard/1.0.0.plumpkg"
check "the good bundle installs"        0 "installed hello-orchard 1.0.0" out -- install

# Path traversal: a bundle, with a correct checksum, that would write outside.
mkdir -p "$registry/packages/evil"
printf '{"files":{"../../escaped.plum":"drop(1)\\n","lib.plum":"","plum.toml":"[package]\\nname = \\"evil\\"\\nversion = \\"1.0.0\\"\\nentry = \\"lib.plum\\"\\n"},"format":1,"name":"evil","version":"1.0.0"}' \
    >"$registry/packages/evil/1.0.0.plumpkg"
printf 'seed hash\nseed fs\ndrop(hash.sha256(fs.read("%s")))\n' "$(native "$registry/packages/evil/1.0.0.plumpkg")" >"$tmp/sha.plum"
esha=$("$PLUM" run "$(native "$tmp/sha.plum")" | tr -d '\r')
printf '{"version": "1.0.0", "sha256": "%s", "dependencies": {}, "plum": "*", "published": "2026-11-15T00:00:00Z", "yanked": false}\n' "$esha" >"$tmp/entries/evil"
index evil
check "path traversal is refused"       1 "E0921.*unsafe path '../../escaped.plum'" err -- add evil
expect "nothing escaped"                sh -c "! test -e '$tmp/home/escaped.plum' && ! test -e '$tmp/home/orchard/escaped.plum' && ! test -e '$tmp/home/orchard/evil/1.0.0'"
expect "plum.toml is as it was"         sh -c '! grep -q evil plum.toml'

# Dependencies of dependencies, and conflicts that name both sides.
check "a dependency's dependency"       0 "added paint ^1.0.0 (1.0.0)" out -- add paint
expect "the lock has colors 1.0.0"      grep -q '^dependencies = \["colors"\]$' plum.lock
check "a version conflict"              1 "E0922.*version conflict for 'colors'" err -- add brush
expect "it names one side"              grep -q "^  app -> brush 1.0.0 requires colors ^2.0$" "$tmp/err.txt"
expect "and the other"                  grep -q "^  app -> paint 1.0.0 requires colors ^1.0$" "$tmp/err.txt"
check "no such package"                 1 "E0923.*no package 'nothing-here'" err -- add nothing-here
check "a bad name"                      1 "E0905" err -- add Bad_Name
check "a stdlib name"                   1 "E0905.*standard module" err -- add json
check "a bad range"                     1 "E0907" err -- add colors@^x

# Search, and publishing's link.
check "search by keyword"               0 "^hello-orchard 1.1.0  A friendly greeting" out -- search greeting
check "search finds nothing"            0 "no packages match" out -- search zebra
# A repository that holds one package at its top: the tag is vVERSION.
# Another that holds several: the link names the package's directory, and
# the tag is NAME-vVERSION.
cp -R "$P/hello-orchard-1.0.0" "$tmp/top"
mkdir -p "$tmp/top/.git"
mono="$tmp/mono"
mkdir -p "$mono/.git" "$mono/packages"
cp -R "$P/hello-orchard-1.0.0" "$mono/packages/hello-orchard"
cd "$tmp/top" || exit 1
check "publish prints the link"         0 "issues/new?template=publish.yml&title=Publish%20hello-orchard%201.0.0&package=hello-orchard&repository=https%3A%2F%2Fgithub.com%2Fplumlang%2Fregistry&tag=v1.0.0$" out -- publish
expect "no directory at the top"        sh -c "! grep -q 'directory=' '$tmp/out.txt'"
cd "$mono/packages/hello-orchard" || exit 1
check "publish from a subdirectory"     0 "&tag=hello-orchard-v1.0.0&directory=packages%2Fhello-orchard$" out -- publish
check "the tag to push"                 0 "git tag hello-orchard-v1.0.0 && git push origin hello-orchard-v1.0.0" out -- publish
check "--tag still overrides"           0 "&tag=v9.0.0&directory=packages%2Fhello-orchard$" out -- publish --tag v9.0.0
check "--directory overrides"           0 "&tag=hello-orchard-v1.0.0&directory=lib%2Fhello$" out -- publish --directory lib/hello/
check "a bad --directory"               2 "isn't a path from the top" err -- publish --directory ../hello
check "publish's options"               2 "takes only --tag TAG and --directory DIR" err -- publish --tags v1
cd "$app" || exit 1

# ---- Resolution: ranges, going back, plum versions, conflicts ----

# fixture NAME VERSION [DEPENDENCIES_TOML DEPENDENCIES_JSON [PLUM_RANGE]]:
# a package made here, published to $registry and indexed.
fixture() {
    d="$tmp/fx/$(basename "$registry")/$1-$2"
    mkdir -p "$d"
    printf '[package]\nname = "%s"\nversion = "%s"\nentry = "lib.plum"\nplum = "%s"\n%b' \
        "$1" "$2" "${5:->=0.0}" "${3:-}" >"$d/plum.toml"
    printf '## %s %s, a test fixture\nbranch which() -> str => "%s %s%s"\n' "$1" "$2" "$1" "$2" "$flavour" >"$d/lib.plum"
    deps_json=${4:-}
    [ -n "$deps_json" ] || deps_json='{}'
    publish "$d" "$deps_json" "${5:->=0.0}"
    index "$1"
}

# sha_of NAME VERSION: the sha256 the index lists.
sha_of() {
    sed -n "s/.*\"version\": \"$2\", \"sha256\": \"\([0-9a-f]*\)\".*/\1/p" "$entries/$1"
}

flavour=
for v in 1.0.0 1.1.0 1.2.0 1.2.5 1.3.0 2.0.0; do fixture gauge "$v"; done
fixture easel 1.0.0 '\n[dependencies]\ncolors = "^1.0"\n' '{"colors": "^1.0"}'
fixture easel 2.0.0 '\n[dependencies]\ncolors = "^2.0"\n' '{"colors": "^2.0"}'
fixture frame 1.0.0 '\n[dependencies]\neasel = "=2.0.0"\n' '{"easel": "=2.0.0"}'
fixture future 1.0.0
fixture future 2.0.0 '' '{}' '>=99.0'

res="$tmp/res"
mkdir -p "$res"
cd "$res" || exit 1
printf 'seed gauge\ndrop(gauge.which())\n' >main.plum

# pick RANGE VERSION: with gauge = RANGE in plum.toml, a fresh install locks VERSION.
pick() {
    printf '[package]\nname = "res"\nversion = "0.1.0"\nentry = "main.plum"\n\n[dependencies]\ngauge = "%s"\n' "$1" >plum.toml
    rm -f plum.lock
    check "range $1"                    0 "1 packages installed; plum.lock written" out -- install
    expect "range $1 picks $2"          grep -q "^version = \"$2\"$" plum.lock
}
pick "^1.2" 1.3.0
pick "1.1" 1.3.0
pick "~1.2" 1.2.5
pick "~1.2.0" 1.2.5
pick "=1.2" 1.2.5
pick "=1.2.0" 1.2.0
pick ">=1.1, <1.3" 1.2.5
pick "<1.2" 1.1.0
pick "<=1.2" 1.2.5
pick ">1.2" 2.0.0
pick ">1.2, <2" 1.3.0
pick "*" 2.0.0
pick "^1.2, <1.2.5" 1.2.0
check "it runs"                         0 "^gauge 1.2.0$" out -- run .
check "no version in the range"         1 "E0922.*no version of 'gauge' matches ^3.0" err -- add gauge@^3.0
expect "the hint lists the versions"    grep -q "hint: the versions are: 1.0.0, 1.1.0, 1.2.0, 1.2.5, 1.3.0, 2.0.0" "$tmp/err.txt"

# The lock's format: name order, one field a line, the same bytes every time.
cat >"$tmp/want.lock" <<EOF
# plum.lock: the exact packages this project uses, written by plum.
# Commit it with the project; don't edit it by hand.

[packages.gauge]
version = "1.2.0"
source = "orchard"
sha256 = "$(sha_of gauge 1.2.0)"
dependencies = []
EOF
expect "the lock is exactly so"         same plum.lock "$tmp/want.lock"

# The locked version stays while it fits; plum update moves it.
sed 's/^gauge = .*/gauge = "^1.0"/' plum.toml >"$tmp/t" && mv "$tmp/t" plum.toml
check "a lock that still fits"          0 "1 packages from plum.lock" out -- install
expect "keeps its version"              grep -q '^version = "1.2.0"$' plum.lock
check "install --locked"                0 "1 packages from plum.lock" out -- install --locked
check "update one package"              0 "^  gauge 1.2.0 -> 1.3.0$" out -- update gauge
expect "update reports the change"      grep -q "^1 changed; plum.lock written$" "$tmp/out.txt"
check "update when up to date"          0 "everything is up to date" out -- update
check "update an unknown package"       1 "E0908.*'nothing-here' isn't in plum.lock" err -- update nothing-here
check "update's options"                2 "takes package names only" err -- update --all
cp plum.lock "$tmp/before.lock"
sed 's/^gauge = .*/gauge = "^2.0"/' plum.toml >"$tmp/t" && mv "$tmp/t" plum.toml
check "--locked with a stale lock"      1 "E0929.*plum.lock doesn't match plum.toml: it has gauge 1.3.0, outside ^2.0" err -- install --locked
expect "--locked changed nothing"       same plum.lock "$tmp/before.lock"
check "install resolves again"          0 "^  gauge 1.3.0 -> 2.0.0$" out -- install
rm plum.lock
check "--locked without a lock"         1 "E0929.*no plum.lock" err -- install --locked
expect "and wrote none"                 sh -c '! test -e plum.lock'
check "install's options"               2 "takes only --locked" err -- install --frozen

# Going back: easel 2.0.0 needs colors ^2.0, paint needs ^1.0, so easel
# 1.0.0 is the one that fits with paint.
printf '[package]\nname = "res"\nversion = "0.1.0"\nentry = "main.plum"\n\n[dependencies]\neasel = "*"\npaint = "^1.0"\n' >plum.toml
check "the resolver goes back"          0 "3 packages installed" out -- install
expect "easel 1.0.0"                    sh -c "grep -A1 '^\[packages.easel\]' plum.lock | grep -q '\"1.0.0\"'"
expect "colors 1.0.0"                   sh -c "grep -A1 '^\[packages.colors\]' plum.lock | grep -q '\"1.0.0\"'"
cp plum.lock "$tmp/first.lock"
check "the same lock again"             0 "3 packages from plum.lock" out -- install
expect "byte for byte"                  same plum.lock "$tmp/first.lock"
rm -rf plum.lock "$tmp/home"
check "another machine"                 0 "3 packages installed" out -- install
expect "gets the same lock"             same plum.lock "$tmp/first.lock"

# A conflict deep down names the whole chain: frame needs easel =2.0.0,
# which needs colors ^2.0, and paint needs colors ^1.0.
cp plum.toml "$tmp/before.toml"
printf '[package]\nname = "res"\nversion = "0.1.0"\nentry = "main.plum"\n\n[dependencies]\nframe = "*"\npaint = "^1.0"\n' >plum.toml
check "a conflict through a chain"      1 "E0922.*version conflict for 'colors'" err -- install
expect "the chain"                      grep -q "^  res -> frame 1.0.0 -> easel 2.0.0 requires colors ^2.0$" "$tmp/err.txt"
expect "the other side"                 grep -q "^  res -> paint 1.0.0 requires colors ^1.0$" "$tmp/err.txt"
expect "plum.lock is unchanged"         same plum.lock "$tmp/first.lock"
cp "$tmp/before.toml" plum.toml

# Each package's plum range: a version for a newer plum is never chosen.
check "add skips a newer plum's version" 0 "added future ^1.0.0 (1.0.0)" out -- add future
check "only a newer plum's version fits" 1 "E0927.*2.0.0 needs plum >=99.0" err -- add future@^2.0
cp plum.lock "$tmp/before.lock"
awk -v sha="$(sha_of future 2.0.0)" '/^\[packages.future\]/ { f = 1 } f && /^version/ { $0 = "version = \"2.0.0\"" } f && /^sha256/ { $0 = "sha256 = \"" sha "\""; f = 0 } { print }' \
    "$tmp/before.lock" >plum.lock
sed 's/^future = .*/future = "*"/' plum.toml >"$tmp/t" && mv "$tmp/t" plum.toml
check "a locked version for a newer plum" 1 "E0927.*future 2.0.0 needs plum >=99.0" err -- install
expect "the hint says what to do"       grep -q "plum update future" "$tmp/err.txt"
check "plum update picks one that works" 0 "^  future 2.0.0 -> 1.0.0$" out -- update future

# Checksums: a bad bundle fails, and nothing changes; not even the good
# bundles beside it are unpacked.
cp plum.toml "$tmp/before.toml"
cp plum.lock "$tmp/before.lock"
rm -rf "$tmp/home"
cp "$registry/packages/paint/1.0.0.plumpkg" "$tmp/paint.plumpkg"
sed 's/fixture/fixturf/' "$tmp/paint.plumpkg" >"$registry/packages/paint/1.0.0.plumpkg"
check "a bad bundle in the lock"        1 "E0920.*checksum mismatch for paint 1.0.0" err -- install
expect "nothing was unpacked"           sh -c "! test -e '$tmp/home/orchard/colors' && ! test -e '$tmp/home/orchard/easel'"
expect "the lock is as it was"          same plum.lock "$tmp/before.lock"
cp "$tmp/paint.plumpkg" "$registry/packages/paint/1.0.0.plumpkg"
cp "$registry/packages/gauge/2.0.0.plumpkg" "$tmp/gauge.plumpkg"
printf ' ' >>"$registry/packages/gauge/2.0.0.plumpkg"
check "a bad bundle when adding"        1 "E0920.*checksum mismatch for gauge 2.0.0" err -- add gauge
expect "plum.toml is as it was"         same plum.toml "$tmp/before.toml"
expect "plum.lock is as it was"         same plum.lock "$tmp/before.lock"
expect "and nothing is unpacked"        sh -c "! test -e '$tmp/home/orchard/colors' && ! test -e '$tmp/home/orchard/gauge'"
cp "$tmp/gauge.plumpkg" "$registry/packages/gauge/2.0.0.plumpkg"
sed "s/$(sha_of colors 1.0.0)/$(sha_of colors 2.0.0)/" "$tmp/before.lock" >plum.lock
check "a lock with another checksum"    1 "E0920.*checksum mismatch for colors 1.0.0: plum.lock expects $(sha_of colors 2.0.0)" err -- install
cp "$tmp/before.lock" plum.lock
check "the good lock installs"          0 "4 packages from plum.lock, 4 downloaded" out -- install

# A lock written before sources were recorded still installs, and the
# first install without --locked brings it up to date.
grep -v '^source = ' "$tmp/before.lock" >plum.lock
check "an older lock, --locked"         0 "4 packages from plum.lock" out -- install --locked
expect "--locked doesn't rewrite it"    sh -c '! grep -q "^source = " plum.lock'
check "an older lock"                   0 "plum.lock rewritten in the current format" out -- install
expect "now with sources"               same plum.lock "$tmp/before.lock"

# The cache holds one bundle per name and version: loading checks it is
# the one plum.lock names.
cp "$tmp/home/orchard/paint/1.0.0/.orchard-sha256" "$tmp/marker"
printf '%s\n' "$(sha_of colors 2.0.0)" >"$tmp/home/orchard/paint/1.0.0/.orchard-sha256"
printf 'seed paint\ndrop("ok")\n' >main.plum
check "a cached bundle that isn't the locked one" 1 "E0909.*'paint' 1.0.0 isn't the bundle plum.lock names" err -- run .
check "install puts it right"           0 "installed paint 1.0.0" out -- install
check "and it runs"                     0 "^ok$" out -- run .

# ---- Registries besides Orchard ----

# A private registry with "widgets", and a public "widgets" of the same
# version: a project that says where widgets comes from gets that one only.
private="$tmp/private"
mkdir -p "$private/index" "$private/packages" "$tmp/pentries"
PRIVATE_URL="file://$(native "$private" | sed 's|^\([A-Za-z]:\)|/\1|')"
fixture widgets 1.0.0  # the public one, a squatter
registry="$private" entries="$tmp/pentries" flavour=" private"
fixture widgets 1.0.0
fixture widgets 1.1.0 '\n[dependencies]\ncolors = "^1.0"\n' '{"colors": "^1.0"}'
wsha=$(sha_of widgets 1.0.0)
registry="$tmp/registry" entries="$tmp/entries" flavour=
expect "two bundles of widgets 1.0.0" test "$(cksum <"$private/packages/widgets/1.0.0.plumpkg")" != "$(cksum <"$registry/packages/widgets/1.0.0.plumpkg")"

priv="$tmp/priv"
mkdir -p "$priv"
cd "$priv" || exit 1
printf 'seed widgets\ndrop(widgets.which())\n' >main.plum
cat >plum.toml <<EOF
[package]
name = "priv"
version = "0.1.0"
entry = "main.plum"

[dependencies]

[registries.acme]
url = "$PRIVATE_URL"
packages = ["widgets"]
EOF
check "add from a registry"             0 "added widgets ^1.1.0 (1.1.0, from acme)" out -- add widgets
expect "its source is locked"           sh -c "grep -A2 '^\[packages.widgets\]' plum.lock | grep -q '^source = \"acme\"$'"
expect "its dependency is Orchard's"    sh -c "grep -A2 '^\[packages.colors\]' plum.lock | grep -q '^source = \"orchard\"$'"
check "it runs the private one"         0 "^widgets 1.1.0 private$" out -- run .
check "add an older one"                0 "added widgets =1.0.0 (1.0.0, from acme)" out -- add widgets@=1.0.0
check "the private 1.0.0"               0 "^widgets 1.0.0 private$" out -- run .
expect "the lock has the private sha"   grep -q "^sha256 = \"$wsha\"$" plum.lock

# Another project, without the registry, gets Orchard's widgets 1.0.0. It
# shares the cache: each project's run checks the cached bundle is its own.
pub="$tmp/pub"
mkdir -p "$pub"
cp main.plum "$pub/main.plum"
printf '[package]\nname = "pub"\nversion = "0.1.0"\nentry = "main.plum"\n\n[dependencies]\nwidgets = "=1.0.0"\n' >"$pub/plum.toml"
cd "$pub" || exit 1
check "without the registry, Orchard's" 0 "installed widgets 1.0.0" out -- install
check "and runs Orchard's"              0 "^widgets 1.0.0$" out -- run .
expect "from orchard"                   sh -c "grep -A2 '^\[packages.widgets\]' plum.lock | grep -q '^source = \"orchard\"$'"
cd "$priv" || exit 1
check "the private project notices"     1 "E0909.*'widgets' 1.0.0 isn't the bundle plum.lock names" err -- run .
check "and installs its own again"      0 "installed widgets 1.0.0" out -- install
check "the private 1.0.0 again"         0 "^widgets 1.0.0 private$" out -- run .

# Moving a package to another registry: the lock no longer fits.
cp plum.toml "$tmp/priv.toml"
sed 's/^packages = .*/packages = []/' plum.toml >"$tmp/t" && mv "$tmp/t" plum.toml
check "--locked after a move"           1 "E0929.*it has widgets from acme, and plum.toml says orchard" err -- install --locked
cp "$tmp/priv.toml" plum.toml

# The URL from the environment, and what is never in a file.
sed '/^url = /d' "$tmp/priv.toml" >plum.toml
rm -rf "$tmp/home"
check "a registry without a URL"        1 "E0928.*the registry 'acme' has no URL" err -- install
expect "the hint names the variable"    grep -q "PLUM_REGISTRY_ACME_URL" "$tmp/err.txt"
PLUM_REGISTRY_ACME_URL=$PRIVATE_URL
export PLUM_REGISTRY_ACME_URL
check "the URL from the environment"    0 "installed widgets 1.0.0" out -- install
PLUM_REGISTRY_ACME_URL="http://registry.example/orchard"
PLUM_REGISTRY_ACME_TOKEN="s3cret-token"
export PLUM_REGISTRY_ACME_TOKEN
rm -rf "$tmp/home"
check "no token over plain http"        1 "E0928.*plain http (http://registry.example/orchard)" err -- install
expect "the token isn't printed"        sh -c "! grep -q s3cret '$tmp/err.txt'"
unset PLUM_REGISTRY_ACME_URL PLUM_REGISTRY_ACME_TOKEN
expect "no token in plum.toml or plum.lock" sh -c '! grep -q s3cret plum.toml plum.lock'
cp "$tmp/priv.toml" plum.toml
check "search another registry"         1 "E0923.*the registry 'acme' (file://.*) has no search.json" err -- search --registry acme widgets
check "publishing needs Orchard's packages" 1 "E0925.*uses \[registries\]" err -- publish

# plum.toml's [registries] is read strictly.
mkdir -p "$tmp/regs"
cd "$tmp/regs" || exit 1
reg() {
    printf '[package]\nname = "x1"\nversion = "1.0.0"\nentry = "lib.plum"\n%b' "$2" >plum.toml
    check "$1" 3 "$3" err -- run .
}
reg "a registry as a key"      '[registries]\nacme = "https://a.example"\n' "E0903.*\[registries.acme\]"
reg "a registry named orchard" '[registries.orchard]\nurl = "https://a.example"\n' "E0905.*the default registry"
reg "a registry's unknown key" '[registries.acme]\nurls = "https://a.example"\n' "E0903.*'urls'"
reg "a registry's bad URL"     '[registries.acme]\nurl = "ftp://a.example"\n' "E0904.*https://, http:// or file://"
reg "a password in the URL"    '[registries.acme]\nurl = "https://me:pw@a.example/x"\n' "E0904.*no user name or password"
reg "a package in two"         '[registries.a1]\npackages = ["widgets"]\n[registries.b1]\npackages = ["widgets"]\n' "E0902.*one registry"
reg "a bad package name"       '[registries.acme]\npackages = ["Widgets"]\n' "E0905.*'Widgets'"
printf 'drop("fine")\n' >lib.plum
printf '[package]\nname = "x1"\nversion = "1.0.0"\nentry = "lib.plum"\n[registries.acme]\nurl = "https://a.example/o"\npackages = ["widgets"]\n' >plum.toml
check "a good registry"                 0 "^fine$" out -- run .
cd "$app" || exit 1

# ---- plum package refuses what can't be published ----

bad="$tmp/bad"
mkdir -p "$bad"
cd "$bad" || exit 1
printf '[package]\nname = "bad-pkg"\nversion = "1.0.0"\nentry = "lib.plum"\n' >plum.toml
printf 'drop(1 +)\n' >lib.plum
check "package runs plum check"         1 "E0925.*1 error in the package's files" err -- package
printf 'drop(1)\n' >lib.plum
printf 'x\000y' >bin.plum
check "package refuses binary files"    1 "E0925.*'bin.plum' isn't UTF-8 text" err -- package
rm bin.plum
printf 'drop(2)\n' >"a b.plum"
check "package refuses odd paths"       1 "E0925.*'a b.plum' can't be in a package" err -- package
rm "a b.plum"
awk 'BEGIN { for (i = 0; i < 40000; i++) print "# padding padding padding" }' >big.plum
check "package refuses over 1 MB"       1 "E0925.*the limit is 1 MB" err -- package
rm big.plum
check "package writes the bundle"       0 "packaged bad-pkg 1.0.0: 2 files" out -- package
expect "the bundle is there"            test -f bad-pkg-1.0.0.plumpkg
check "publish needs a repository"      1 "E0925.*repository" err -- publish

# ---- plum.toml is read strictly ----

manifest() {
    printf '%b' "$2" >plum.toml
    check "$1" 3 "$3" err -- run .
}
# a '.' after the last number is no version (#354)
manifest "a version and a dot" '[package]\nname = "x1"\nversion = "1.0.0."\nentry = "lib.plum"\n' "plum.toml:3:11: error\[E0906\]"
manifest "a range and a dot"   '[package]\nname = "x1"\nversion = "1.0.0"\nentry = "lib.plum"\n[dependencies]\ncolors = "1.2.3."\n' "E0907"
manifest "a plum and a dot"    '[package]\nname = "x1"\nversion = "1.0.0"\nentry = "lib.plum"\nplum = ">=1.2.3."\n' "E0907"
manifest "a number"         '[package]\nname = "x1"\nversion = 1\n' "plum.toml:3:11: error\[E0901\]"
manifest "a key twice"      '[package]\nname = "x1"\nname = "x2"\n' "plum.toml:3:1: error\[E0902\]"
manifest "an unknown key"   '[package]\nnmae = "x1"\nname = "x1"\nversion = "1.0.0"\nentry = "lib.plum"\n' "E0903.*'nmae'"
manifest "a missing entry"  '[package]\nname = "x1"\nversion = "1.0.0"\n' "E0904.*no entry"
manifest "a bad name"       '[package]\nname = "X"\nversion = "1.0.0"\nentry = "lib.plum"\n' "E0905"
manifest "a bad version"    '[package]\nname = "x1"\nversion = "1.0"\nentry = "lib.plum"\n' "plum.toml:3:11: error\[E0906\]"
manifest "a bad range"      '[package]\nname = "x1"\nversion = "1.0.0"\nentry = "lib.plum"\n[dependencies]\ncolors = "<<2"\n' "E0907"
manifest "an unsafe entry"  '[package]\nname = "x1"\nversion = "1.0.0"\nentry = "../lib.plum"\n' "E0911"
cd "$app" || exit 1
printf 'garbage\n' >plum.lock
check "a broken plum.lock"              1 "E0910" err -- run .
rm plum.lock
check "no plum.lock"                    1 "E0909.*no plum.lock" err -- run .

# ---- plum new: a project that runs, tests, checks, formats and packages ----

before_new=$(pwd)
mkdir -p "$tmp/new"
cd "$tmp/new" || exit 1
check "new: a project"              0 "created my-app/ with 8 files" out -- new my-app
for f in plum.toml README.md .gitignore .gitattributes .github/workflows/ci.yml src/main.plum src/my_app.plum src/my_app_test.plum; do
    expect "new: $f exists" test -f "my-app/$f"
done
check "new: an existing name"       1 "E0926.*'my-app' already exists" err -- new my-app
check "new: an invalid name"        1 "E0926.*'My_App' can't be a project's name" err -- new My_App
check "new: a standard module name" 1 "E0926.*'json' can't be a project's name" err -- new json
check "new: no name"                2 "takes the project's name" err -- new
cd "$tmp/new/my-app" || exit 1
check "new: runs"                   0 "^Hello, world!$" out -- run .
check "new: its test passes"        0 "1 passed, 0 failed" out -- test
expect "new: checks"                "$PLUM" check .
expect "new: is formatted"          "$PLUM" fmt --check .
check "new: packages"               0 "packaged my-app 0.1.0" out -- package --out "$(native "$tmp/new")"
cd "$before_new" || exit 1

# ---- Over HTTP, when python3 can serve the index ----

if command -v python3 >/dev/null 2>&1 && [ -z "$PLUM_ORCHARD_NO_HTTP" ]; then
    python3 -u -m http.server 0 --bind 127.0.0.1 --directory "$registry" >"$tmp/server" 2>&1 &
    server=$!
    port=
    tries=0
    while [ -z "$port" ] && [ "$tries" -lt 40 ]; do
        sleep 1
        port=$(sed -n 's/.* port \([0-9][0-9]*\).*/\1/p' "$tmp/server" | head -n 1)
        tries=$((tries + 1))
    done
    if [ -n "$port" ]; then
        PLUM_ORCHARD="http://127.0.0.1:$port"
        rm -rf "$tmp/home"
        check "search over HTTP"        0 "^colors 2.0.0" out -- search color
        check "install over HTTP"       0 "installed colors 1.0.0" out -- install
        check "a missing package over HTTP" 1 "E0923.*no package 'nothing-here'" err -- add nothing-here

        # Registries that log whether a token came: Orchard's packages, and
        # the private ones, which need the token s3cret. Its /moved/ paths
        # redirect to the first, on another port.
        serve() {
            : >"$tmp/$1.log"
            : >"$tmp/$1.port"
            python3 -u "$(native "$here/orchard/serve.py")" "$(native "$2")" "$3" "$(native "$tmp/$1.log")" "$4" >"$tmp/$1.port" 2>&1 &
            servers="$servers $!"
            got_port=
            tries=0
            while [ -z "$got_port" ] && [ "$tries" -lt 40 ]; do
                got_port=$(tr -d '\r' <"$tmp/$1.port" | sed -n 's/^port \([0-9][0-9]*\)$/\1/p')
                [ -n "$got_port" ] || sleep 1
                tries=$((tries + 1))
            done
        }
        serve pub "$registry" - -
        pport=$got_port
        serve auth "$private" s3cret "http://127.0.0.1:$pport"
        aport=$got_port
        if [ -n "$pport" ] && [ -n "$aport" ]; then
            cd "$priv" || exit 1
            PLUM_REGISTRY_ACME_URL="http://127.0.0.1:$aport"
            export PLUM_REGISTRY_ACME_URL
            rm -rf "$tmp/home"
            check "a registry that needs a token" 1 "E0928.*the registry 'acme' refused http://127.0.0.1:$aport/packages/widgets/1.0.0.plumpkg (401)" err -- install
            expect "the hint names the variable" grep -q "hint: it needs a token: set PLUM_REGISTRY_ACME_TOKEN" "$tmp/err.txt"
            expect "nothing was installed"   sh -c "! test -e '$tmp/home/orchard/widgets'"
            PLUM_REGISTRY_ACME_TOKEN=not-the-token
            export PLUM_REGISTRY_ACME_TOKEN
            check "a wrong token"            1 "E0928.*refused .*(401)" err -- install
            expect "the hint says it was refused" grep -q "it was sent and refused" "$tmp/err.txt"
            expect "the token isn't printed" sh -c "! grep -q not-the-token '$tmp/err.txt' '$tmp/out.txt'"
            PLUM_REGISTRY_ACME_TOKEN=s3cret
            check "the right token"          0 "installed widgets 1.0.0" out -- install
            expect "it was sent"             grep -q "^/packages/widgets/1.0.0.plumpkg AUTH$" "$tmp/auth.log"
            check "add with the token"       0 "added widgets ^1.1.0 (1.1.0, from acme)" out -- add widgets@^1.1.0
            check "Orchard's packages beside it" 0 "2 packages from plum.lock" out -- install --locked
            expect "no token in plum.toml or plum.lock" sh -c '! grep -q s3cret plum.toml plum.lock'
            unset PLUM_REGISTRY_ACME_URL PLUM_REGISTRY_ACME_TOKEN

            mkdir -p "$tmp/mv"
            cd "$tmp/mv" || exit 1
            printf 'seed gauge\ndrop(gauge.which())\n' >main.plum
            cat >plum.toml <<EOF
[package]
name = "mv"
version = "0.1.0"
entry = "main.plum"

[dependencies]
gauge = "=1.2.0"

[registries.moved]
url = "http://127.0.0.1:$aport/moved"
packages = ["gauge"]
EOF
            PLUM_REGISTRY_MOVED_TOKEN=s3cret
            export PLUM_REGISTRY_MOVED_TOKEN
            rm -rf "$tmp/home"
            check "a registry that redirects" 0 "1 packages installed" out -- install
            check "and its package runs"     0 "^gauge 1.2.0$" out -- run .
            expect "the token went to the registry" grep -q "^/moved/index/ga/gauge.json AUTH$" "$tmp/auth.log"
            expect "not where it redirected" grep -q "^/index/ga/gauge.json NOAUTH$" "$tmp/pub.log"
            expect "nothing there got it"    sh -c "! grep -q ' AUTH$' '$tmp/pub.log'"
            unset PLUM_REGISTRY_MOVED_TOKEN
            cd "$app" || exit 1
        else
            echo "orchard: the token test servers didn't start; those tests skipped"
        fi
    else
        echo "orchard: the HTTP server didn't start; HTTP tests skipped"
    fi
fi

echo "orchard: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
