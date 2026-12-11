#!/usr/bin/env bash
#
# fetch_vendor.sh - reproduce firmware/vendor from firmware/vendor.lock.
#
# NETWORK / CI ASSUMPTION
#   A full fetch requires network access to github.com and a git with partial
#   clone support (git >= 2.19). CI without network is expected to run:
#
#       tools/fetch_vendor.sh --check
#
#   --check verifies the committed vendor tree against each component's
#   SHA256SUMS and against vendor.lock. It makes no network calls and does not
#   need git.
#
# vendor.lock (TSV, one row per component):
#   id <TAB> upstream <TAB> ref <TAB> commit <TAB> license <TAB> path <TAB> sha256
#
#   sha256 is the SHA-256 of <path>/SHA256SUMS. Each SHA256SUMS lists every
#   vendored upstream file (relative path, sorted) and excludes the generated
#   UPSTREAM.md and SHA256SUMS itself. Thus the lock pins the exact bytes of
#   the whole component while UPSTREAM.md can be edited without invalidating
#   the lock.
#
# SPARSE SELECTIONS (recipe keyed by lock id)
#   stm32cube-f0|f3|f4  Superproject: Drivers/CMSIS/Include (cone mode also
#                       brings Drivers/CMSIS/LICENSE.txt and root LICENSE.md).
#                       Drivers/<family>_HAL_Driver and
#                       Drivers/CMSIS/Device/ST/<family> are gitlinks at the
#                       pinned commit; they are fetched from their submodule
#                       URLs at the exact commits recorded by that tree.
#   cmsis-rtx           CMSIS/RTOS/RTX, contents placed at component root.
#   cmsis-core          CMSIS/Core/Include, contents placed at component root.
#   easyflash           easyflash/src, easyflash/inc, easyflash/port.
#
# USAGE
#   tools/fetch_vendor.sh --check [--dest DIR]
#   tools/fetch_vendor.sh [--dest DIR] [--work DIR] [--force]
#
#   --dest DIR   vendor directory to verify/write (default: <repo>/vendor)
#   --work DIR   keep clones/staging under DIR (default: mktemp, removed)
#   --force      allow replacing existing component directories; UPSTREAM.md
#                in the destination is preserved
#
# The script never edits upstream sources. It copies the pinned files as-is.

set -euo pipefail
export LC_ALL=C

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root=$(CDPATH= cd -- "$script_dir/.." && pwd)
lock=$root/vendor.lock
dest=$root/vendor
mode=fetch
work=
force=0
auto_work=0

die() { printf 'fetch_vendor: %s\n' "$*" >&2; exit 1; }
log() { printf '%s\n' "$*"; }

usage() {
    sed -n '2,55p' "$0" | sed 's/^# \{0,1\}//'
}

cleanup() {
    if [[ $auto_work -eq 1 && -n ${work:-} ]]; then
        rm -rf -- "$work"
    fi
}
trap cleanup EXIT

while [[ $# -gt 0 ]]; do
    case $1 in
        --check) mode=check ;;
        --fetch) mode=fetch ;;
        --dest)
            [[ $# -ge 2 ]] || die "--dest needs an argument"
            dest=$2; shift ;;
        --work)
            [[ $# -ge 2 ]] || die "--work needs an argument"
            work=$2; shift ;;
        --force) force=1 ;;
        -h|--help) usage; exit 0 ;;
        *) die "unknown argument: $1 (try --help)" ;;
    esac
    shift
done

[[ -f $lock ]] || die "missing lock file: $lock"
[[ $(head -n 1 "$lock") == $'id\tupstream\tref\tcommit\tlicense\tpath\tsha256' ]] \
    || die "unexpected vendor.lock header"

is_sha1() { [[ $1 =~ ^[0-9a-f]{40}$ ]]; }
is_sha256() { [[ $1 =~ ^[0-9a-f]{64}$ ]]; }

verify_tree() {
    local id=$1 path=$2 want=$3 compdir got
    compdir=$dest/${path#vendor/}
    [[ -d $compdir ]] || die "$id: missing directory $compdir"
    [[ -f $compdir/SHA256SUMS ]] || die "$id: missing $compdir/SHA256SUMS"
    ( cd "$compdir" && sha256sum -c --quiet SHA256SUMS ) \
        || die "$id: SHA256SUMS verification failed in $compdir"
    got=$(sha256sum "$compdir/SHA256SUMS" | awk '{print $1}')
    [[ $got == "$want" ]] \
        || die "$id: manifest mismatch: lock=$want actual=$got"
    log "OK $id $got"
}

if [[ $mode == check ]]; then
    while IFS=$'\t' read -r id upstream ref commit license path sha; do
        [[ $id == id ]] && continue
        [[ -z ${id:-} ]] && continue
        [[ $id =~ ^[A-Za-z0-9._-]+$ ]] || die "bad id in lock: $id"
        [[ -n ${upstream:-} && -n ${ref:-} && -n ${license:-} ]] \
            || die "$id: incomplete lock row"
        [[ $path == vendor/* ]] || die "$id: path must start with vendor/: $path"
        is_sha1 "$commit" || die "$id: bad commit: $commit"
        is_sha256 "$sha" || die "$id: bad sha256: $sha"
        verify_tree "$id" "$path" "$sha"
    done < "$lock"
    log "vendor tree matches vendor.lock"
    exit 0
fi

# ---------------------------------------------------------------- fetch mode

command -v git >/dev/null 2>&1 || die "git is required for fetching"
command -v sha256sum >/dev/null 2>&1 || die "sha256sum is required"
command -v xargs >/dev/null 2>&1 || die "xargs is required"

if [[ -z $work ]]; then
    work=$(mktemp -d "${TMPDIR:-/tmp}/fetch-vendor.XXXXXX")
    auto_work=1
fi
mkdir -p "$work/clones" "$work/stage"
work=$(CDPATH= cd -- "$work" && pwd)
log "work directory: $work"

clone_sparse() {
    local url=$1 dir=$2
    shift 2
    [[ ! -e $dir ]] || die "clone directory already exists: $dir"
    GIT_TERMINAL_PROMPT=0 git clone --filter=blob:none --sparse \
        "$url" "$dir" >/dev/null 2>&1 \
        || die "git clone failed: $url"
    git -C "$dir" sparse-checkout set "$@" >/dev/null 2>&1 \
        || die "sparse-checkout failed for $url ($*)"
}

checkout_pinned() {
    local dir=$1 commit=$2
    if ! git -C "$dir" cat-file -e "$commit^{commit}" 2>/dev/null; then
        GIT_TERMINAL_PROMPT=0 git -C "$dir" fetch --filter=blob:none \
            origin "$commit" >/dev/null 2>&1 \
            || die "cannot fetch commit $commit in $dir"
    fi
    git -C "$dir" checkout --detach "$commit" >/dev/null 2>&1 \
        || die "cannot check out $commit in $dir"
}

submodule_field() {
    local dir=$1 commit=$2 field=$3 path=$4
    git -C "$dir" ls-tree "$commit" -- "$path" \
        | awk -v f="$field" '$1=="160000" && $2=="commit" {print $f}'
}

submodule_url() {
    local dir=$1 path=$2
    git -C "$dir" config -f .gitmodules --get "submodule.$path.url" \
        || die "no submodule URL for $path"
}

gen_manifest() {
    local dir=$1
    ( cd "$dir" && \
      find . -type f ! -name SHA256SUMS ! -name UPSTREAM.md -printf '%P\0' \
        | LC_ALL=C sort -z | xargs -0 sha256sum -- > SHA256SUMS )
}

install_tree() {
    local id=$1 stage=$2 rel=$3
    local target=$dest/${rel#vendor/} saved_up=
    if [[ -e $target ]]; then
        [[ $force -eq 1 ]] \
            || die "$id: $target exists (use --force or --dest DIR)"
        if [[ -f $target/UPSTREAM.md ]]; then
            saved_up=$work/upstream-$id.md
            cp -p -- "$target/UPSTREAM.md" "$saved_up"
        fi
        rm -rf -- "$target"
    fi
    mkdir -p -- "$(dirname -- "$target")"
    cp -a -- "$stage" "$target"
    if [[ -n $saved_up ]]; then
        cp -p -- "$saved_up" "$target/UPSTREAM.md"
    elif [[ -f $root/vendor/${rel#vendor/}/UPSTREAM.md ]]; then
        cp -p -- "$root/vendor/${rel#vendor/}/UPSTREAM.md" "$target/UPSTREAM.md"
    fi
}

fetch_cube() {
    local id=$1 family=$2 url=$3 commit=$4 rel=$5
    local c=$work/clones/$id stage=$work/stage/$rel
    local hal_path="Drivers/${family}_HAL_Driver"
    local dev_path="Drivers/CMSIS/Device/ST/$family"
    local hal_sha hal_url dev_sha dev_url

    clone_sparse "$url" "$c" Drivers/CMSIS/Include
    checkout_pinned "$c" "$commit"

    hal_sha=$(submodule_field "$c" "$commit" 3 "$hal_path")
    dev_sha=$(submodule_field "$c" "$commit" 3 "$dev_path")
    is_sha1 "$hal_sha" || die "$id: $hal_path is not a pinned gitlink"
    is_sha1 "$dev_sha" || die "$id: $dev_path is not a pinned gitlink"
    hal_url=$(submodule_url "$c" "$hal_path")
    dev_url=$(submodule_url "$c" "$dev_path")

    mkdir -p -- "$stage/Drivers/CMSIS/Device/ST"
    cp -p -- "$c/LICENSE.md" "$stage/LICENSE.md"
    cp -p -- "$c/Drivers/CMSIS/LICENSE.txt" "$stage/Drivers/CMSIS/LICENSE.txt"
    cp -a -- "$c/Drivers/CMSIS/Include" "$stage/Drivers/CMSIS/Include"

    clone_sparse "$hal_url" "$work/clones/$id-hal" Inc Src
    checkout_pinned "$work/clones/$id-hal" "$hal_sha"
    mkdir -p -- "$stage/$hal_path"
    cp -a -- "$work/clones/$id-hal/Inc" "$work/clones/$id-hal/Src" \
        "$stage/$hal_path/"
    cp -p -- "$work/clones/$id-hal/LICENSE.md" "$stage/$hal_path/LICENSE.md"

    clone_sparse "$dev_url" "$work/clones/$id-dev" Include Source
    checkout_pinned "$work/clones/$id-dev" "$dev_sha"
    mkdir -p -- "$stage/$dev_path"
    cp -a -- "$work/clones/$id-dev/Include" \
        "$work/clones/$id-dev/Source" "$stage/$dev_path/"
    cp -p -- "$work/clones/$id-dev/LICENSE.md" "$stage/$dev_path/LICENSE.md"

    log "staged $id (HAL $hal_sha, device $dev_sha)"
}

fetch_cmsis() {
    local id=$1 url=$2 commit=$3 subpath=$4 stage=$work/stage/$5
    local c=$work/clones/$id
    clone_sparse "$url" "$c" "$subpath"
    checkout_pinned "$c" "$commit"
    mkdir -p -- "$stage"
    cp -a -- "$c/$subpath/." "$stage/"
    cp -p -- "$c/LICENSE.txt" "$stage/LICENSE.txt"
    log "staged $id"
}

fetch_easyflash() {
    local id=$1 url=$2 commit=$3 stage=$work/stage/$4
    local c=$work/clones/$id
    clone_sparse "$url" "$c" easyflash/src easyflash/inc easyflash/port
    checkout_pinned "$c" "$commit"
    mkdir -p -- "$stage"
    cp -a -- "$c/easyflash/src" "$c/easyflash/inc" "$c/easyflash/port" "$stage/"
    cp -p -- "$c/LICENSE" "$stage/LICENSE"
    log "staged $id"
}

staged=
while IFS=$'\t' read -r id upstream ref commit license path sha; do
    [[ $id == id ]] && continue
    [[ -z ${id:-} ]] && continue
    [[ $path == vendor/* ]] || die "$id: path must start with vendor/: $path"
    is_sha1 "$commit" || die "$id: bad commit: $commit"
    is_sha256 "$sha" || die "$id: bad sha256: $sha"
    rel=${path#vendor/}
    stage=$work/stage/$rel

    case $id in
        stm32cube-f0) fetch_cube "$id" STM32F0xx "$upstream" "$commit" "$rel" ;;
        stm32cube-f3) fetch_cube "$id" STM32F3xx "$upstream" "$commit" "$rel" ;;
        stm32cube-f4) fetch_cube "$id" STM32F4xx "$upstream" "$commit" "$rel" ;;
        cmsis-rtx)    fetch_cmsis "$id" "$upstream" "$commit" CMSIS/RTOS/RTX "$rel" ;;
        cmsis-core)   fetch_cmsis "$id" "$upstream" "$commit" CMSIS/Core/Include "$rel" ;;
        easyflash)    fetch_easyflash "$id" "$upstream" "$commit" "$rel" ;;
        *) die "no fetch recipe for id: $id" ;;
    esac

    gen_manifest "$stage"
    got=$(sha256sum "$stage/SHA256SUMS" | awk '{print $1}')
    [[ $got == "$sha" ]] \
        || die "$id: reproduced manifest mismatch: lock=$sha actual=$got"
    install_tree "$id" "$stage" "$rel"
    log "installed $id -> ${path} ($got)"
    staged="$staged $id"
done < "$lock"

log "done:$staged"
