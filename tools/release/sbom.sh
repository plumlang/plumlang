#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0
#
# Write the SPDX 2.3 software bill of materials for the plum binary:
#
#   sh tools/release/sbom.sh <outfile>     (plum-X.Y.Z.spdx.json)
#
# It lists Plumlang itself and the third-party code built into plum: the
# vendored Mbed TLS and TF-PSA-Crypto (versions and checksum read from
# vendor/mbedtls/README.md), SQLite (version and checksums read from
# vendor/sqlite/README.md) and, once the html module is in the tree, the
# WHATWG's table of HTML character references (CC BY 4.0). The same
# commit always gives the same file. A new vendored component needs an
# entry here as well as in LICENSES/notices/notice-board.
set -eu
[ $# -eq 1 ] || { echo "usage: sbom.sh <outfile>" >&2; exit 2; }
root="$(cd "$(dirname "$0")/../.." && pwd)"
out=$1
version="$(sh "$root/tools/release/version.sh")"
commit="$(git -C "$root" rev-parse HEAD)"
created="$(TZ=UTC git -C "$root" log -1 --format=%cd --date=format-local:%Y-%m-%dT%H:%M:%SZ)"
fail() { echo "sbom.sh: $*" >&2; exit 1; }

readme="$root/vendor/mbedtls/README.md"
mbedtls="$(sed -n 's/.*\*\*Mbed TLS \([0-9][0-9.]*\)\*\*.*/\1/p' "$readme")"
tfpsa="$(sed -n 's/.*\*\*TF-PSA-Crypto \([0-9][0-9.]*\)\*\*.*/\1/p' "$readme")"
mbedtls_sha="$(grep -o '[0-9a-f]\{64\}' "$readme" | head -n 1)"
[ -n "$mbedtls" ] && [ -n "$tfpsa" ] && [ -n "$mbedtls_sha" ] ||
    fail "can't read the Mbed TLS version and checksum from $readme"

sqlite_readme="$root/vendor/sqlite/README.md"
sqlite="$(sed -n 's/.*\*\*SQLite \([0-9][0-9.]*\)\*\*.*/\1/p' "$sqlite_readme")"
sqlite_sha3="$(sed -n 's/.*SHA3-256 `\([0-9a-f]\{64\}\)`.*/\1/p' "$sqlite_readme")"
sqlite_sha256="$(grep -A 1 'SHA-256' "$sqlite_readme" | grep -o '[0-9a-f]\{64\}' | head -n 1)"
[ -n "$sqlite" ] && [ -n "$sqlite_sha3" ] && [ -n "$sqlite_sha256" ] ||
    fail "can't read the SQLite version and checksums from $sqlite_readme"
# The amalgamation's name: 3.55.0 is 3550000, 3.45.10 is 3451000.
sqlite_code="$(echo "$sqlite" | awk -F. '{ printf "%d%02d%02d00", $1, $2, $3 }')"
sqlite_year="$(sed -n 's|.*sqlite.org/\([0-9]\{4\}\)/sqlite-amalgamation-.*|\1|p' "$sqlite_readme" | head -n 1)"
[ -n "$sqlite_year" ] || fail "can't read the SQLite download's year from $sqlite_readme"

# A JSON string from a file or from stdin.
json() {
    awk 'BEGIN { ORS = "" ; print "\"" }
         { gsub(/\\/, "\\\\"); gsub(/"/, "\\\""); gsub(/\t/, "\\t"); gsub(/\r/, "")
           if (NR > 1) print "\\n"; print }
         END { print "\"" }' "$@"
}

commercial="$(json "$root/LICENSES/preferred/LicenseRef-Plumlang-Commercial-1.0")"
tag="v$version"
github=https://github.com/plumlang/plumlang

{
    cat << EOF
{
  "spdxVersion": "SPDX-2.3",
  "dataLicense": "CC0-1.0",
  "SPDXID": "SPDXRef-DOCUMENT",
  "name": "plum-$version",
  "documentNamespace": "https://plum.elixpo.com/spdx/plum-$version-$commit",
  "creationInfo": {
    "created": "$created",
    "creators": ["Organization: Elixpo (hello@elixpo.com)", "Tool: plumlang-release-sbom-$version"],
    "comment": "The plum binary in every archive and package of Plumlang $version ($github/releases/tag/$tag)."
  },
  "documentDescribes": ["SPDXRef-Package-plum"],
  "packages": [
    {
      "SPDXID": "SPDXRef-Package-plum",
      "name": "plum",
      "versionInfo": "$version",
      "supplier": "Organization: Elixpo (hello@elixpo.com)",
      "originator": "Organization: Elixpo (hello@elixpo.com)",
      "downloadLocation": "git+$github.git@$tag",
      "homepage": "https://plum.elixpo.com",
      "sourceInfo": "Built from commit $commit by $github/blob/$tag/.github/workflows/release.yml",
      "filesAnalyzed": false,
      "primaryPackagePurpose": "APPLICATION",
      "licenseConcluded": "Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0",
      "licenseDeclared": "Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0",
      "copyrightText": "Copyright Elixpo and the Plumlang contributors",
      "description": "The Plumlang compiler, virtual machine, standard library and command-line tool, one statically linked binary.",
      "externalRefs": [
        {"referenceCategory": "PACKAGE-MANAGER", "referenceType": "purl", "referenceLocator": "pkg:github/plumlang/plumlang@$tag"}
      ]
    },
    {
      "SPDXID": "SPDXRef-Package-mbedtls",
      "name": "Mbed TLS",
      "versionInfo": "$mbedtls",
      "supplier": "Organization: Mbed TLS Contributors (https://github.com/Mbed-TLS)",
      "downloadLocation": "https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-$mbedtls/mbedtls-$mbedtls.tar.bz2",
      "homepage": "https://www.trustedfirmware.org/projects/mbed-tls/",
      "sourceInfo": "Vendored in vendor/mbedtls (TLS and X.509 sources only, unchanged), built into plum.",
      "filesAnalyzed": false,
      "primaryPackagePurpose": "LIBRARY",
      "checksums": [{"algorithm": "SHA256", "checksumValue": "$mbedtls_sha"}],
      "licenseConcluded": "Apache-2.0",
      "licenseDeclared": "Apache-2.0 OR GPL-2.0-or-later",
      "licenseComments": "Upstream offers Apache-2.0 OR GPL-2.0-or-later; Plumlang takes it under Apache-2.0.",
      "copyrightText": "Copyright The Mbed TLS Contributors",
      "externalRefs": [
        {"referenceCategory": "SECURITY", "referenceType": "cpe23Type", "referenceLocator": "cpe:2.3:a:arm:mbed_tls:$mbedtls:*:*:*:*:*:*:*"},
        {"referenceCategory": "PACKAGE-MANAGER", "referenceType": "purl", "referenceLocator": "pkg:github/Mbed-TLS/mbedtls@mbedtls-$mbedtls"}
      ]
    },
    {
      "SPDXID": "SPDXRef-Package-tf-psa-crypto",
      "name": "TF-PSA-Crypto",
      "versionInfo": "$tfpsa",
      "supplier": "Organization: Mbed TLS Contributors (https://github.com/Mbed-TLS)",
      "downloadLocation": "https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-$mbedtls/mbedtls-$mbedtls.tar.bz2",
      "homepage": "https://github.com/Mbed-TLS/TF-PSA-Crypto",
      "sourceInfo": "Shipped inside the Mbed TLS $mbedtls release; vendored in vendor/mbedtls/tf-psa-crypto, built into plum.",
      "filesAnalyzed": false,
      "primaryPackagePurpose": "LIBRARY",
      "licenseConcluded": "Apache-2.0",
      "licenseDeclared": "Apache-2.0 OR GPL-2.0-or-later",
      "licenseComments": "Upstream offers Apache-2.0 OR GPL-2.0-or-later; Plumlang takes it under Apache-2.0.",
      "copyrightText": "Copyright The Mbed TLS Contributors",
      "externalRefs": [
        {"referenceCategory": "PACKAGE-MANAGER", "referenceType": "purl", "referenceLocator": "pkg:github/Mbed-TLS/TF-PSA-Crypto@tf-psa-crypto-$tfpsa"}
      ]
    },
    {
      "SPDXID": "SPDXRef-Package-sqlite",
      "name": "SQLite",
      "versionInfo": "$sqlite",
      "supplier": "Organization: SQLite (https://sqlite.org)",
      "downloadLocation": "https://sqlite.org/$sqlite_year/sqlite-amalgamation-$sqlite_code.zip",
      "homepage": "https://sqlite.org",
      "sourceInfo": "The amalgamation (sqlite3.c, sqlite3.h), unchanged, vendored in vendor/sqlite; built into plum (not into the WebAssembly build).",
      "filesAnalyzed": false,
      "primaryPackagePurpose": "LIBRARY",
      "checksums": [
        {"algorithm": "SHA3-256", "checksumValue": "$sqlite_sha3"},
        {"algorithm": "SHA256", "checksumValue": "$sqlite_sha256"}
      ],
      "licenseConcluded": "blessing",
      "licenseDeclared": "blessing",
      "licenseComments": "Public domain: the authors disclaim copyright (https://sqlite.org/copyright.html).",
      "copyrightText": "NONE",
      "externalRefs": [
        {"referenceCategory": "SECURITY", "referenceType": "cpe23Type", "referenceLocator": "cpe:2.3:a:sqlite:sqlite:$sqlite:*:*:*:*:*:*:*"},
        {"referenceCategory": "PACKAGE-MANAGER", "referenceType": "purl", "referenceLocator": "pkg:generic/sqlite@$sqlite"}
      ]
    }
EOF
    if [ -f "$root/src/stdlib/html_entities.c" ]; then
        cat << EOF
    ,{
      "SPDXID": "SPDXRef-Package-whatwg-entities",
      "name": "WHATWG HTML named character references",
      "versionInfo": "NOASSERTION",
      "supplier": "Organization: WHATWG (https://whatwg.org)",
      "downloadLocation": "https://html.spec.whatwg.org/entities.json",
      "homepage": "https://html.spec.whatwg.org/multipage/named-characters.html",
      "sourceInfo": "Data from the HTML Living Standard, converted to a C table in src/stdlib/html_entities.c by tools/html-entities.sh; built into plum.",
      "filesAnalyzed": false,
      "primaryPackagePurpose": "OTHER",
      "licenseConcluded": "CC-BY-4.0",
      "licenseDeclared": "CC-BY-4.0",
      "copyrightText": "Copyright (c) WHATWG (Apple, Google, Mozilla, Microsoft)"
    }
EOF
    fi
    cat << EOF
  ],
  "relationships": [
    {"spdxElementId": "SPDXRef-DOCUMENT", "relationshipType": "DESCRIBES", "relatedSpdxElement": "SPDXRef-Package-plum"},
    {"spdxElementId": "SPDXRef-Package-plum", "relationshipType": "CONTAINS", "relatedSpdxElement": "SPDXRef-Package-mbedtls"},
    {"spdxElementId": "SPDXRef-Package-plum", "relationshipType": "CONTAINS", "relatedSpdxElement": "SPDXRef-Package-tf-psa-crypto"},
    {"spdxElementId": "SPDXRef-Package-plum", "relationshipType": "CONTAINS", "relatedSpdxElement": "SPDXRef-Package-sqlite"}
EOF
    if [ -f "$root/src/stdlib/html_entities.c" ]; then
        echo '    ,{"spdxElementId": "SPDXRef-Package-plum", "relationshipType": "CONTAINS", "relatedSpdxElement": "SPDXRef-Package-whatwg-entities"}'
    fi
    cat << EOF
  ],
  "hasExtractedLicensingInfos": [
    {
      "licenseId": "LicenseRef-Plumlang-Commercial-1.0",
      "name": "Plumlang Commercial License 1.0",
      "extractedText": $commercial,
      "seeAlsos": ["$github/blob/$tag/LICENSES/preferred/LicenseRef-Plumlang-Commercial-1.0"]
    }
  ]
}
EOF
} > "$out"
