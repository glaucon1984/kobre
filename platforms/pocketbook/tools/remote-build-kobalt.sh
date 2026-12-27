#!/bin/sh
# Sync this repository's working tree (tracked and untracked files, nothing ignored) to the docker
# VM, build and package Kobalt for PocketBook there in the pbqt-build container (static Qt in
# ~/build/pbqt/qt-pb12, prebuilt dependencies in ~/build/pbqt/kobalt-deps; see doc/building.md),
# and copy the package back to build/pocketbook/kobalt-pb.tar.gz.
# Usage: platforms/pocketbook/tools/remote-build-kobalt.sh [ssh-host] [configure|build|package|all]
set -eu
root=$(CDPATH= cd "$(dirname "$0")/../../.." && pwd)
host=${1:-docker}
what=${2:-all}
cd "$root"
commit=$(git rev-parse --short HEAD 2>/dev/null || echo "")
modified=OFF
[ -n "$commit" ] && [ -n "$(git status --porcelain --untracked-files=no 2>/dev/null)" ] && modified=ON
# The tree on the VM is replaced whole; tar keeps the file times, so the build stays incremental.
{ git ls-files -z; git ls-files -z -o --exclude-standard; } | tar --null -czf - -T - |
  ssh "$host" "rm -rf build/pbqt/kobalt && mkdir -p build/pbqt/kobalt && cd build/pbqt/kobalt && tar xzf -"
# The tree on the VM has no Git data, so the build reads the upstream version, the full commit
# and the build number (the first-parent commit count) from source-info.json. The upstream
# version is the release tag of the upstream commit merged last (also while that merge is still
# uncommitted) or, for a commit between releases, v<target version>-develop.<upstream build number>:
# upstream's own name for such a build (cmake/release-version.cmake) with "develop" for "nightly",
# because this is not one of upstream's nightly packages.
full=$(git rev-parse HEAD)
upstream=$(git rev-parse -q --verify MERGE_HEAD 2>/dev/null || git merge-base HEAD refs/remotes/origin/develop)
version=$(git describe --tags --exact-match --match 'v[0-9]*' "$upstream" 2>/dev/null) || {
  target=$(sed -n 's/.*"targetVersion": *"\([0-9.]*\)".*/\1/p' assets/manifest.json)
  version="v$target-develop.$(git rev-list --first-parent --count "$upstream")"
}
number=$(git rev-list --first-parent --count HEAD)
ssh "$host" "printf '{\"commit\":\"$full\",\"version\":\"$version\",\"buildNumber\":$number}\n' > build/pbqt/kobalt/source-info.json"
# Upstream's build files ask every local tree for an ignored .env (doc/building.md, "OTA URLs").
# Its two settings are for upstream's Kobo and Android update services, which this port does not use.
ssh "$host" "printf 'KOBALT_UPDATE_API_URL=NULL\nKOBALT_ANDROID_UPDATE_API_URL=NULL\n' > build/pbqt/kobalt/.env"
# The engine includes a table of the bundled fonts that a native tool writes, as upstream's device
# builds do (prepare_font_metadata in cmake/build-container.sh). The tool is built in upstream's
# pinned Linux SDK image, in a folder that outlives the tree, and its table is copied to where the
# cross build looks for it (build/font-metadata).
ssh "$host" 'set -e; cd ~/build/pbqt; mkdir -p font-metadata native-dependency-cache kobalt/build/font-metadata
  image=$(sh kobalt/cmake/sdk-image.sh linux)
  id=$(docker image inspect "$image" --format "{{.Id}}") || { echo "Pull $image first (docker pull)"; exit 1; }
  docker run --rm --pull=never --init -u "$(id -u):$(id -g)" -e HOME=/tmp \
    -v "$HOME/build/pbqt/kobalt:/work" -v "$HOME/build/pbqt/font-metadata:/work/build/font-metadata" \
    -v "$HOME/build/pbqt/native-dependency-cache:/dependency-cache" -w /work "$image" bash -euc "
      cmake --preset linux -B build/font-metadata -DBUILD_TESTING=OFF -DKOBALT_FONT_TOOL_ONLY=ON \
        -DKOBALT_DEPENDENCY_CACHE=/dependency-cache -DKOBALT_DEPENDENCY_JOBS=6 -DKOBALT_SDK_ID=$id \
        > build/font-metadata/configure.log 2>&1 || { tail -30 build/font-metadata/configure.log; exit 1; }
      cmake --build build/font-metadata --target kobalt-font-metadata --parallel 6 \
        > build/font-metadata/build.log 2>&1 || { tail -30 build/font-metadata/build.log; exit 1; }"
  cp font-metadata/bundled_font_data.inc kobalt/build/font-metadata/
  echo "font table ok"'
ssh "$host" "cd ~/build/pbqt && docker run --rm -u \"\$(id -u):\$(id -g)\" -e HOME=/tmp \
  -e KOBALT_COMMIT=$commit -e KOBALT_COMMIT_MODIFIED=$modified \
  -v \"\$HOME/build/pbqt:/work\" -w /work pbqt-build bash /work/kobalt/platforms/pocketbook/tools/build-kobalt-pb.sh $what"
[ "$what" = configure ] && exit 0
mkdir -p build/pocketbook
scp -q "$host:build/pbqt/kobalt-pb-build/kobalt-pb.tar.gz" build/pocketbook/kobalt-pb.tar.gz
# The same files as a ZIP, for the updater inside the reader (a release carries both).
scp -q "$host:build/pbqt/kobalt-pb-build/kobalt-pb.zip" build/pocketbook/kobalt-pb.zip
ls -la build/pocketbook/kobalt-pb.tar.gz build/pocketbook/kobalt-pb.zip
