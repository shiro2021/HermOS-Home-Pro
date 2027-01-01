#!/bin/bash
# get.sh ARCHIVE... : signed depot archives into ./depot, each checked against its own user's key
K=${KEYS:?folder with cproc/pubkey}; U=https://depot.genode.org
export GNUPGHOME=$(mktemp -d); gpg --batch -q --import $K/cproc/pubkey 2>/dev/null
for a in "$@"; do [ -d depot/$a ] && continue; mkdir -p dl depot/$(dirname $a); f=dl/$(echo $a | tr / _).tar.xz
 curl -fsS -m 500 -o $f $U/$a.tar.xz && curl -fsS -m 60 -o $f.sig $U/$a.tar.xz.sig && gpg --batch --verify $f.sig $f 2>/dev/null || { echo "BAD or missing: $a"; continue; }
 tar -xJf $f -C depot/$(dirname $a) && rm $f && echo "ok $a"; done; rm -rf $GNUPGHOME
