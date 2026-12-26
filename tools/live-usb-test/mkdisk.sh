#!/bin/sh
# a sparse disk like the one of the N97 laptop: 477 GB with an ext2 partition HERMOS-DATA (number 8)
set -e
truncate -s 477G "$1"
sgdisk -n 1:2048:+8G -c 1:HERMOS -n 8:0:0 -c 8:HERMOS-DATA "$1" >/dev/null
mkfs.ext2 -q -F -b 4096 -I 128 -L HERMOS-DATA -E offset=$((16779264*512)) -O none,filetype,sparse_super "$1" 122945275
