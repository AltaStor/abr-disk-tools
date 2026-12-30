#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright © 2026 Norvitex OÜ (AltaStor.com)
#
# End-to-end test of abr-nbd-tool against a qemu-storage-daemon export with a dirty bitmap, the way Proxmox VE exports
# a disk to a backup provider. Each restore is compared with the export it was taken from.
#
#   test-nbd-tool.sh TOOL SCRATCH_DIR
#
# Checked: a full backup, an incremental from the bitmap, an incremental with no changes, an empty incremental from
# the 'empty' command, an encrypted full with the key on standard input, the S3 credentials on standard input, for the
# repository and for the source of a copy, restores of the chains with --source-names, with and without threads reading
# ahead, a copy of the chain, the JSON results, a backup stopped after its output reader went away, and the refusals of
# a missing bitmap, an incremental without --nbd, NBD options on a restore and wrong --read-threads and --read-ahead.
# Also 'info --recursive' and 'meta_load --recursive', with a blob that cannot be read among the others.
# Also the digest of the index: that every command reports it, and that verify, restore and copy refuse a backup whose
# index was changed together with its checksums; and 'verify --quick'.
# Also an index that claims more records than it holds, with the memory the tool takes for it.
# Also the line with the totals ahead of the progress of a backup.
#
set -euo pipefail

tool=$1
dir=$2
signer=$(realpath "$(dirname "$0")/../s3-signer.py")
forge=$(realpath "$(dirname "$0")/../forge-index.py")

rm -rf "$dir"
mkdir -p "$dir"
mkdir -m 750 "$dir/repo"
cd "$dir"

failures=0
fail() { echo "FAILED: $*"; failures=$((failures + 1)); }
step() { echo "== $*"; }

cleanup() {
    [ -s qsd.pid ] && kill "$(cat qsd.pid)" 2>/dev/null || true
    [ -n "${signer_pid:-}" ] && kill "$signer_pid" 2>/dev/null || true
}
trap cleanup EXIT

# Starts the S3 stand-in, whose port goes to $s3_port and the access keys of whose requests go to s3-keys.
start_s3() {
    : > s3-keys
    python3 "$signer" s3-port s3-keys &
    signer_pid=$!
    for _ in $(seq 100); do [ -s s3-port ] && break; sleep 0.1; done
    s3_port=$(cat s3-port)
}

# A field of a --json result. Progress lines come first, so the document starts at the first "{".
json() {
    python3 -c "import json, sys; t = open(sys.argv[1]).read(); d = json.loads(t[t.index('{'):]); print(eval(sys.argv[2]))" "$@"
}

# Whether a backup said first of all how much it reads, and reports the same in its result: FILE BYTES RANGES.
totals() {
    [ "$(head -n 1 "$1")" = "Data to read: $2 bytes in $3 range(s)" ] || fail "$1 starts with: $(head -n 1 "$1")"
    [ "$(json "$1" 'd["bytes_read"], d["ranges_read"]')" = "($2, $3)" ] || fail "$1: wrong totals in the result"
}

# A value computed from the lines of a --recursive --target file, which e holds by name.
entries() {
    python3 -c "import json, sys
e = {d['name']: d for d in map(json.loads, open(sys.argv[1]))}
print(eval(sys.argv[2]))" "$@"
}

# Stops the daemon, so that the image is consistent and qemu-io can change it, and starts it again.
stop() {
    local pid
    pid=$(cat qsd.pid)
    kill "$pid"
    while kill -0 "$pid" 2>/dev/null; do sleep 0.1; done
    rm -f qsd.pid disk.sock
}
start() {
    qemu-storage-daemon --daemonize --pidfile qsd.pid \
        --blockdev driver=file,node-name=file,filename=disk.qcow2 \
        --blockdev driver=qcow2,node-name=disk,file=file \
        --nbd-server addr.type=unix,addr.path=disk.sock \
        --export type=nbd,id=export,node-name=disk,name=drive-scsi0,writable=on,bitmaps.0=b0
}

# The export as a raw image, for comparing a restore with.
snapshot() { qemu-img convert -f qcow2 -O raw disk.qcow2 "$1"; }

backup() { "$tool" backup --json --folder repo --create-folder --nbd "$PWD/disk.sock" --export drive-scsi0 "$@"; }
restore() { "$tool" restore --json --folder repo "$@"; }

# A 256 MiB disk with data, a bitmap that starts empty, and a raw image of it as the full backup will see it.
qemu-img create -q -f qcow2 disk.qcow2 256M
qemu-io -f qcow2 -c 'write -q -P 0x11 0 4M' -c 'write -q -P 0x22 64M 1M' -c 'write -q -P 0x33 255M 1M' disk.qcow2
qemu-img bitmap --add --granularity 64k disk.qcow2 b0
snapshot full.raw
start

step "full backup"
if backup --name full -c 3 > full.json; then
    [ "$(json full.json 'd["kind"]')" = full ] || fail "full kind: $(json full.json 'd["kind"]')"
    [ "$(json full.json 'd["block_status"]')" = base:allocation ] || fail "full block status"
    [ "$(json full.json 'd["export"]')" = drive-scsi0 ] || fail "full export"
    [ "$(json full.json 'd["raw_data_size"]')" = $((6 * 1024 * 1024)) ] \
        || fail "full read $(json full.json 'd["raw_data_size"]') bytes, expected the 6 MiB written"
    totals full.json $((6 * 1024 * 1024)) 3
else
    fail "full backup: $(cat full.json)"
fi

# Changes after the full, recorded by the bitmap.
stop
qemu-io -f qcow2 -c 'write -q -P 0x44 1M 128k' -c 'write -q -P 0x55 128M 64k' disk.qcow2
snapshot inc1.raw
start

step "incremental backup"
if backup --name inc1 --type incremental --change-id b0 > inc1.json; then
    [ "$(json inc1.json 'd["kind"]')" = incremental ] || fail "incremental kind"
    [ "$(json inc1.json 'd["block_status"]')" = qemu:dirty-bitmap:b0 ] || fail "incremental block status"
    [ "$(json inc1.json 'd["raw_data_size"]')" = $((192 * 1024)) ] \
        || fail "incremental read $(json inc1.json 'd["raw_data_size"]') bytes, expected the 192 KiB changed"
    totals inc1.json $((192 * 1024)) 2
else
    fail "incremental backup: $(cat inc1.json)"
fi

# The bitmap is cleared, as PVE does after a successful run, so the next incremental has no changes.
stop
qemu-img bitmap --clear disk.qcow2 b0
start

step "incremental backup with no changes"
if backup --name inc2 --type incremental --change-id b0 > inc2.json; then
    [ "$(json inc2.json 'd["raw_data_size"]')" = 0 ] || fail "empty incremental read data"
    totals inc2.json 0 0
else
    fail "empty incremental: $(cat inc2.json)"
fi

# What abr-core writes for a stopped VM that has not run since its last backup, instead of reading it again.
step "empty incremental on top of the chain"
if "$tool" empty --json --folder repo --name inc3 --parent inc2 > inc3.json; then
    [ "$(json inc3.json 'd["kind"]')" = incremental ] || fail "empty kind"
    [ "$(json inc3.json 'd["raw_data_size"]')" = 0 ] || fail "empty incremental holds data"
    [ "$(json inc3.json 'd["sectors"]')" = "$(json inc2.json 'd["sectors"]')" ] || fail "empty incremental geometry"
else
    fail "empty incremental: $(cat inc3.json)"
fi

step "restores"
restore --name full --target r-full.raw > r-full.json || fail "restore of the full: $(cat r-full.json)"
cmp -s r-full.raw full.raw || fail "the restored full differs from the disk at the full"
restore --source-names full,inc1,inc2,inc3 --target r-chain.raw > r-chain.json \
    || fail "chain restore: $(cat r-chain.json)"
cmp -s r-chain.raw inc1.raw || fail "the restored chain differs from the disk"
restore --source-names full,inc1,inc2,inc3 --target r-nothreads.raw --read-threads 0 > r-nothreads.json \
    || fail "chain restore without threads: $(cat r-nothreads.json)"
cmp -s r-nothreads.raw inc1.raw || fail "the chain restored without threads differs from the disk"
restore --source-names full,inc1,inc2,inc3 --target r-ahead.raw --read-threads 8 --read-ahead 2 > r-ahead.json \
    || fail "chain restore with 8 threads: $(cat r-ahead.json)"
cmp -s r-ahead.raw inc1.raw || fail "the chain restored with 8 threads differs from the disk"
"$tool" copy --json --folder repo --source-names full,inc1,inc2,inc3 --name merged --read-threads 2 \
    > merged.json || fail "copy of the chain: $(cat merged.json)"
restore --name merged --target r-merged.raw > r-merged.json || fail "restore of the copy: $(cat r-merged.json)"
cmp -s r-merged.raw inc1.raw || fail "the copy of the chain differs from the disk"

step "encrypted full with the key on standard input"
if printf 'key=test-key-0123456789\n\n' | backup --name enc --stdin-keys > enc.json; then
    [ "$(json enc.json 'd["encryption"]')" = AES-256-GCM ] || fail "encrypted backup: $(json enc.json 'd["encryption"]')"
    printf 'key=test-key-0123456789\n\n' | restore --name enc --target r-enc.raw --stdin-keys > r-enc.json \
        || fail "encrypted restore: $(cat r-enc.json)"
    cmp -s r-enc.raw inc1.raw || fail "the restored encrypted full differs from the disk"
else
    fail "encrypted backup: $(cat enc.json)"
fi

step "S3 credentials on standard input"
start_s3
s3=(--mode s3 --endpoint "http://127.0.0.1:$s3_port" --region us-east-1 --path-style)
if printf 'access-key=STDINACCESS\nsecret-key=secret\n\n' \
    | "$tool" info --folder bucket "${s3[@]}" --stdin-keys > s3.txt 2>&1; then
    fail "info of a bucket that denies access succeeded"
fi
[ "$(sort -u s3-keys)" = STDINACCESS ] || fail "requests signed with '$(sort -u s3-keys)': $(cat s3.txt)"

: > s3-keys
if printf 'source-access-key=SOURCEACCESS\nsource-secret-key=secret\n\n' \
    | "$tool" copy --folder repo --name s3copy --source-names full --source-folder bucket \
        "${s3[@]/#--/--source-}" --stdin-keys > s3copy.txt 2>&1; then
    fail "a copy from a bucket that denies access succeeded"
fi
[ "$(sort -u s3-keys)" = SOURCEACCESS ] || fail "copy signed with '$(sort -u s3-keys)': $(cat s3copy.txt)"

if printf 'access-key=STDINACCESS\n\n' \
    | "$tool" info --folder bucket "${s3[@]}" --access-key ACCESS --stdin-keys > s3twice.txt 2>&1; then
    fail "an access key given twice was taken"
fi
grep -q -- "--access-key given both on the command line and on standard input" s3twice.txt \
    || fail "access key given twice message: $(cat s3twice.txt)"

# A stopped backup task ends the process that reads the tool's output along with the tool. The tool must not die of
# the closed pipe before it has discarded what it wrote.
step "a backup stopped after its output reader went away"
mkfifo output
"$tool" backup --json --folder repo --nbd "$PWD/disk.sock" --export drive-scsi0 --name gone --bwlimit 1 \
    > output 2>&1 &
pid=$!
head -c 1 output > /dev/null
sleep 1
kill -TERM "$pid" 2>/dev/null || true
status=0
wait "$pid" || status=$?
[ "$status" -eq 1 ] || fail "the stopped tool exited with $status instead of 1"
"$tool" list --json --folder repo > list-gone.json
grep -q '"gone"' list-gone.json && fail "the stopped backup left something in the repository"

step "refusals"
if backup --name bad1 --type incremental --change-id nosuch > bad1.json 2> bad1.err; then
    fail "an incremental of a missing bitmap succeeded"
fi
grep -q "offers no dirty bitmap 'nosuch'" bad1.err || fail "missing bitmap message: $(cat bad1.err)"
"$tool" list --json --folder repo > list.json
grep -q '"bad1"' list.json && fail "a refused backup left something in the repository"
if "$tool" backup --folder repo --name bad2 --source full.raw --type incremental --change-id b0 2> bad2.err; then
    fail "an incremental of a plain file succeeded"
fi
grep -q "requires --nbd" bad2.err || fail "incremental without --nbd message: $(cat bad2.err)"
if restore --name full --target bad3.raw --nbd "$PWD/disk.sock" > /dev/null 2> bad3.err; then
    fail "a restore with --nbd succeeded"
fi
grep -q "are for backups" bad3.err || fail "restore with --nbd message: $(cat bad3.err)"
if "$tool" backup --folder repo --name bad4 --source full.raw --discard 2> bad4.err; then
    fail "--discard without --nbd succeeded"
fi
grep -q "go with --nbd" bad4.err || fail "--discard without --nbd message: $(cat bad4.err)"
if restore --name full --target bad5.raw --read-threads 65 > /dev/null 2> bad5.err; then
    fail "a restore with 65 threads succeeded"
fi
grep -q -- "--read-threads must be a whole number from 0 to 64" bad5.err \
    || fail "--read-threads 65 message: $(cat bad5.err)"
if restore --name full --target bad6.raw --read-ahead 8x > /dev/null 2> bad6.err; then
    fail "a restore with --read-ahead 8x succeeded"
fi
grep -q -- "--read-ahead must be a whole number from 0 to 256" bad6.err || fail "--read-ahead 8x message: $(cat bad6.err)"

step "the info of every backup in one run"
"$tool" info --json --recursive --folder repo --target info.jsonl > info.json || fail "info: $(cat info.json)"
names=$(entries info.jsonl 'sorted(e)')
[ "$names" = "['enc', 'full', 'inc1', 'inc2', 'inc3', 'merged']" ] || fail "info names: $names"
[ "$(json info.json 'd["read"]')" = 6 ] || fail "info read: $(cat info.json)"
[ "$(entries info.jsonl 'e["full"]["sectors"]')" = "$(json full.json 'd["sectors"]')" ] || fail "info sectors"
[ "$(entries info.jsonl 'e["inc1"]["kind"]')" = incremental ] || fail "info kind of inc1"
[ "$(entries info.jsonl 'e["enc"]["encryption"]')" = AES-256-GCM ] || fail "info of the encrypted backup"
"$tool" info --recursive --folder repo --name inc1 > info-one.jsonl || fail "info of the backups called inc1"
[ "$(entries info-one.jsonl 'sorted(e)')" = "['inc1']" ] || fail "info --name: $(cat info-one.jsonl)"

step "the metadata of every folder in one run"
for session in s1 s2; do
    printf '{"session": "%s"}' "$session" \
        | "$tool" meta_save --folder repo --path "job/vm/$session" --name manifest > /dev/null
done
printf 'other' | "$tool" meta_save --folder repo --path job/vm/s1 --name notes > /dev/null
"$tool" meta_load --json --recursive --folder repo --name manifest --target manifests.jsonl > manifests.json \
    || fail "meta_load: $(cat manifests.json)"
[ "$(json manifests.json 'd["read"]')" = 2 ] || fail "meta_load read: $(cat manifests.json)"
names=$(entries manifests.jsonl 'sorted(e)')
[ "$names" = "['job/vm/s1/manifest', 'job/vm/s2/manifest']" ] || fail "meta_load names: $names"
[ "$(entries manifests.jsonl 'e["job/vm/s2/manifest"]["metadata"]')" = '{"session": "s2"}' ] || fail "meta_load blob"
"$tool" meta_load --recursive --folder repo --path job --name manifest --read-threads 0 > below.jsonl \
    || fail "meta_load below a path"
[ "$(entries below.jsonl 'sorted(e)')" = "['vm/s1/manifest', 'vm/s2/manifest']" ] || fail "names below a path"
if "$tool" meta_load --json --recursive --folder repo --name manifest > refused.json 2> refused.err; then
    fail "meta_load --recursive --json without --target succeeded"
fi
grep -q "requires --target" refused.err || fail "missing --target message: $(cat refused.err)"

# One blob that cannot be read has its own line and fails none of the others. Root reads every file.
if [ "$(id -u)" -ne 0 ]; then
    chmod 000 repo/job/vm/s2/manifest.abrm
    "$tool" meta_load --json --recursive --folder repo --name manifest --target denied.jsonl > denied.json \
        2> denied.err || fail "meta_load with an unreadable blob: $(cat denied.json)"
    [ "$(json denied.json '(d["read"], d["failed"])')" = "(1, 1)" ] || fail "counts: $(cat denied.json)"
    [ "$(entries denied.jsonl 'e["job/vm/s2/manifest"]["status"]')" = error ] || fail "unreadable status"
    entries denied.jsonl 'e["job/vm/s2/manifest"]["error"]' | grep -q "Permission denied" \
        || fail "unreadable reason: $(cat denied.jsonl)"
    chmod 600 repo/job/vm/s2/manifest.abrm
fi

step "the digest of the index"
digest() { sha256sum "repo/$1.abri" | cut -d ' ' -f 1; }
for name in full inc1 inc3 merged enc; do
    [ "$(json $name.json 'd["index_digest"]')" = "$(digest $name)" ] || fail "digest reported for $name"
    "$tool" info --json --folder repo --name $name > digest.json || fail "info of $name: $(cat digest.json)"
    [ "$(json digest.json 'd["index_digest"]')" = "$(digest $name)" ] || fail "digest info gives for $name"
done
"$tool" info --folder repo --name full | grep -q "^Index digest:  *$(digest full)$" || fail "digest in the text of info"
chain=full,inc1,inc2,inc3
digests=$(digest full),$(digest inc1),-,$(digest inc3)
restore --source-names $chain --index-digest "$digests" --target r-digest.raw > r-digest.json \
    || fail "restore with the digests: $(cat r-digest.json)"
cmp -s r-digest.raw inc1.raw || fail "the chain restored with the digests differs from the disk"
"$tool" copy --json --folder repo --source-names $chain --index-digest "$digests" --name merged2 > merged2.json \
    || fail "copy with the digests: $(cat merged2.json)"
"$tool" verify --json --folder repo --name full --index-digest "$(digest full)" > v-full.json \
    || fail "verify with the digest: $(cat v-full.json)"
[ "$(json v-full.json '(d["intact"], d["index_matches"], d["index_digest"])')" = "(True, True, '$(digest full)')" ] \
    || fail "verify with the digest: $(cat v-full.json)"

# Each change of the index comes with checksums that match it. Without the digest the first two pass for a good backup.
for change in drop swap no-length; do
    step "an index changed by '$change'"
    recorded=$(digest full)
    rm -rf forged && mkdir -m 750 forged && cp repo/full.abri repo/full.abrd repo/inc1.abri repo/inc1.abrd forged
    python3 "$forge" $change forged/full.abri

    if "$tool" verify --json --folder forged --name full > v-plain.json 2>&1; then
        [ $change != no-length ] || fail "a block without a length passed verify"
    else
        [ $change = no-length ] || fail "verify without the digest: $(cat v-plain.json)"
        json v-plain.json 'd["error"]' | grep -q "index record 0 in file full.abri has no length" \
            || fail "message for a block without a length: $(cat v-plain.json)"
        continue
    fi

    if "$tool" verify --json --folder forged --name full --index-digest "$recorded" > v-forged.json 2> v-forged.err
    then
        fail "verify passed the changed index"
    fi
    [ "$(json v-forged.json '(d["status"], d["intact"], d["index_matches"])')" = "('error', False, False)" ] \
        || fail "verify of the changed index: $(cat v-forged.json)"
    json v-forged.json 'd["error"]' | grep -q "backup 'full' is not the one that was recorded" \
        || fail "message of verify: $(cat v-forged.json)"
    if "$tool" restore --json --folder forged --source-names full,inc1 --index-digest "$recorded,-" \
        --target forged.raw > forged.json 2> /dev/null; then
        fail "restore took the changed index"
    fi
    json forged.json 'd["error"]' | grep -q "backup 'full' is not the one that was recorded" \
        || fail "message of restore: $(cat forged.json)"
    [ -e forged.raw ] && fail "restore opened its target before it refused the changed index"
    if "$tool" copy --json --folder forged --source-names full --index-digest "$recorded" --name copied \
        > copied.json 2> /dev/null; then
        fail "copy took the changed index"
    fi
    [ -e forged/copied.abri ] && fail "copy wrote a backup from the changed index"
done

step "digest of an index that is refused"
"$tool" info --json --folder forged --name full > info-refused.json 2> /dev/null \
    && fail "info opened a backup with a record that has no length"
[ "$(json info-refused.json 'd["index_digest"]')" = "$(sha256sum forged/full.abri | cut -d ' ' -f 1)" ] \
    || fail "digest of a refused index: $(cat info-refused.json)"
json info-refused.json 'd["error"]' | grep -q "has no length" || fail "message of info: $(cat info-refused.json)"
"$tool" info --json --folder forged --name none > info-none.json 2> /dev/null && fail "info of no backup succeeded"
[ "$(json info-none.json '"index_digest" in d')" = "False" ] || fail "a digest of no index: $(cat info-none.json)"

step "an index that claims more records than it holds"
cp repo/full.abri forged/full.abri
python3 "$forge" claim forged/full.abri
# Runs the tool and writes the most memory it took, in MiB, to claim.peak
measured() {
    python3 -c "import resource, subprocess, sys
code = subprocess.run(sys.argv[1:]).returncode
print(resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss // 1024, file=open('claim.peak', 'w'))
sys.exit(code)" "$tool" "$@"
}
refuses_claim() { # MESSAGE
    measured verify --json --folder forged --name full > claim.json 2> claim.err && fail "verify passed the index"
    grep -q "$1" claim.err || fail "message of verify: $(cat claim.err)"
    [ "$(cat claim.peak)" -lt 256 ] || fail "verify took $(cat claim.peak) MiB"
    measured restore --json --folder forged --source-names full,inc1 --target claim.raw > claim.json 2> claim.err \
        && fail "restore took the index"
    grep -q "$1" claim.err || fail "message of restore: $(cat claim.err)"
    [ "$(cat claim.peak)" -lt 256 ] || fail "restore took $(cat claim.peak) MiB"
    [ -e claim.raw ] && fail "restore opened its target before it refused the index"
    return 0
}
refuses_claim "the last of 134217727 index records in file full.abri cannot be read"
# The same as a sparse file, which has the length of 4 GiB and holds no more records than before
stored=$((($(stat -c %s repo/full.abri) - 4096) / 32))
truncate -s $((4096 + 134217727 * 32)) forged/full.abri
refuses_claim "index record $stored in file full.abri has no length"

step "digests that cannot be used"
if restore --source-names full,inc1 --index-digest "$(digest full)" --target bad7.raw > /dev/null 2> bad7.err; then
    fail "a restore with one digest for two backups succeeded"
fi
grep -q "1 index digest(s) given for 2 backup(s)" bad7.err || fail "digest count message: $(cat bad7.err)"
if "$tool" verify --folder repo --name full --index-digest 1234 > /dev/null 2> bad8.err; then
    fail "verify with a short digest succeeded"
fi
grep -q -- "--index-digest: '1234' is not the digest of an index" bad8.err || fail "digest message: $(cat bad8.err)"

step "quick verify"
# A folder keeps no checksum of a file, so only its size can be compared.
"$tool" verify --json --quick --folder repo --name full --index-digest "$(digest full)" > quick.json \
    || fail "quick verify: $(cat quick.json)"
[ "$(json quick.json '(d["quick"], d["data_file"], d["index_matches"])')" = "(True, 'not_checked', True)" ] \
    || fail "quick verify: $(cat quick.json)"
"$tool" verify --quick --folder repo --name full | grep -q "Its data was not checked: the storage has no checksum" \
    || fail "text of quick verify"
rm -rf cut && mkdir -m 750 cut && cp repo/full.abri repo/full.abrd cut
truncate -s -1 cut/full.abrd
if "$tool" verify --json --quick --folder cut --name full > quick-cut.json 2> /dev/null; then
    fail "quick verify passed a data file that lacks a byte"
fi
[ "$(json quick-cut.json '(d["status"], d["data_file"])')" = "('error', 'differs')" ] \
    || fail "quick verify of a cut data file: $(cat quick-cut.json)"

if [ "$failures" -ne 0 ]; then
    echo "$failures check(s) failed"
    exit 1
fi
cd /
rm -rf "$dir"
echo "All abr-nbd-tool checks passed"
