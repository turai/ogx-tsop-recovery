#!/usr/bin/env bash
# Fetches OXOS and Modxo (submodules, at pinned revisions) and puts our changes into them: patches/oxos.patch and patches/modxo.patch.
#   ./setup.sh          safe to repeat; a folder that is changed already is left as it is. build.sh runs it too
#   ./setup.sh export   after editing in oxos/ or modxo/: rewrites the patches from what is in the folders. No commits are needed there
# To move to a newer upstream: export, git -C DIR stash -u, check out the new revision there, ./setup.sh, solve what does not fit, export, git add DIR.
set -euo pipefail
cd "$(dirname "$0")"
MODULES="oxos modxo"

changes() { # DIR: everything that differs from the pinned revision, new files too, without touching the folder's index
    local index; index=$(mktemp)
    cp "$(git -C "$1" rev-parse --absolute-git-dir)/index" "$index"
    GIT_INDEX_FILE=$index git -C "$1" add -A -- .
    GIT_INDEX_FILE=$index git -C "$1" diff --cached --binary --full-index HEAD -- . ':!.vscode' ':!external'
    rm -f "$index"
}

if [ "${1:-}" = export ]; then
    for m in $MODULES; do
        about=$(sed '/^diff --git /,$d' "patches/$m.patch") # the text at the top stays
        diff=$(changes "$m"; echo x)
        printf '%s\n\n%s' "$about" "${diff%x}" > "patches/$m.patch"
        echo "patches/$m.patch: $(grep -c '^diff --git ' "patches/$m.patch") files"
    done
    exit
fi

for m in $MODULES; do
    [ -e "$m/.git" ] || git submodule update --init --depth 1 "$m"
done
[ -e modxo/external/pico-sdk/.git ] || git -C modxo submodule update --init --depth 1 external/pico-sdk
[ -e modxo/external/pico-sdk/lib/tinyusb/.git ] || git -C modxo/external/pico-sdk submodule update --init --depth 1 lib/tinyusb # the only one of the SDK's that we use
for m in $MODULES; do
    ours=$(changes "$m" | git patch-id --stable | cut -d' ' -f1)
    patch=$(git patch-id --stable < "patches/$m.patch" | cut -d' ' -f1)
    if [ -z "$ours" ]; then
        git -C "$m" apply --whitespace=nowarn "$PWD/patches/$m.patch"
        echo "$m: patched"
    elif [ "$ours" != "$patch" ]; then
        echo "$m: has other changes than patches/$m.patch, left as it is (./setup.sh export writes them into the patch)"
    fi
done
