#!/usr/bin/env bash
set -euo pipefail

VERSION="2.7"
NAME="Tovek-V$VERSION-linux-x86_64"
SHA256="2875a6573e60abbf5bb248e54fb674f63dfe27f8529426a91e841e0a30753b5a"
URL="https://github.com/Kiet1308/Tovek/releases/download/v$VERSION/$NAME.tar.gz"

OUT="${1:?usage: fetch-tovek.sh <output directory>}"
STAMP="$OUT/.tovek-$SHA256"
[ -f "$STAMP" ] && [ -x "$OUT/decompiler-linux" ] && exit 0

mkdir -p "$OUT"
WORK="$(mktemp -d "$OUT/.fetch-tovek.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT

curl --fail --silent --show-error --location --proto '=https' --output "$WORK/tovek.tar.gz" "$URL"
echo "$SHA256  $WORK/tovek.tar.gz" | sha256sum --check --quiet
tar -xzf "$WORK/tovek.tar.gz" -C "$WORK" --strip-components=1 "$NAME/web-server" "$NAME/LICENSE.txt"

chmod 0755 "$WORK/web-server"
mv "$WORK/web-server" "$OUT/decompiler-linux"
mv "$WORK/LICENSE.txt" "$OUT/Tovek-LICENSE.txt"
rm -f "$OUT"/.tovek-[0-9a-f]*
touch "$STAMP"
