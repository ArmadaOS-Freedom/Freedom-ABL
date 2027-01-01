#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
: "${FABL_IMAGE:?Set FABL_IMAGE to a local toolchain image}"
command=${1:-test}
mounts=()
ro() {
    mounts+=(--mount "type=bind,src=$(realpath -e "$1"),dst=$2,readonly")
}
case "$command" in
    test)
        for dir in src device check deps; do ro "$dir" "/project/$dir"; done
        run=(bash /project/check/host.sh)
        ;;
    preview|build)
        : "${FABL_DEPS:?Set FABL_DEPS to the build input directory}"
        : "${FABL_OUT:?Set FABL_OUT to a new output directory}"
        ro menu /prior
        ro theme /star
        ro device /device
        ro "$FABL_DEPS/microui" /microui
        ro "$FABL_DEPS/WenKai.ttf" /fonts/WenKai.ttf
        ro "$FABL_DEPS/tiny" /tiny
        run=(bash /star/theme.sh preview)
        if [[ $command == build ]]; then
            for dir in src entry port check deps; do ro "$dir" "/$dir"; done
            ro deps/libfdt /kfdt
            for dir in oabl edk fsedk freedom bearssl e2tools; do
                ro "$FABL_DEPS/$dir" "/$dir"
            done
            for file in profile.json stock.efi boot.img trusted.pub root-superblock; do
                ro "$FABL_DEPS/$file" "/$file"
            done
            for file in boot-head.bin data-head.bin control.pub; do
                ro "$FABL_DEPS/$file" "/inputs/$file"
            done
            run=(env EDK_TREE=/edk bash /src/tests/pinned.sh bash /check/build.sh)
        fi
        mkdir "$FABL_OUT"
        mounts+=(--mount "type=bind,src=$(realpath "$FABL_OUT"),dst=/out")
        ;;
    *) echo "Usage: $0 [test|preview|build]" >&2; exit 2 ;;
esac
exec docker run --rm --pull never --network none --read-only \
    --user "$(id -u):$(id -g)" --tmpfs /tmp:exec,size=4800m \
    -e HOME=/tmp -e FABL_BLS -e FABL_NATIVE_MODE "${mounts[@]}" \
    --entrypoint /bin/bash "$FABL_IMAGE" -c 'export PATH=/opt/venv/bin:$PATH; exec "$@"' fabl "${run[@]}"
