#!/usr/bin/env bash
# Downloads the libraries the build needs into DIRECTORY, for machines without
# an OpenROAD Bazel build (for example CI). Use it with:
#   make GP_DEPENDENCY_CACHE=DIRECTORY
# The versions are those of the OpenROAD submodule. The folders are named like
# Bazel's, because src/libs/CMakeLists.txt looks for those names.
set -euo pipefail

if [ $# -ne 1 ]; then
  echo "Usage: $0 DIRECTORY" >&2
  exit 1
fi
if [ -e "$1" ]; then
  echo "$1 already exists" >&2
  exit 1
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir "$work/libraries"

# fetch NAME URL SHA256: unpacks the archive into $work/NAME
fetch() {
  curl -fsSL --retry 3 -o "$work/archive" "$2"
  echo "$3  $work/archive" | sha256sum --check --quiet
  mkdir "$work/$1"
  tar -xf "$work/archive" -C "$work/$1" --strip-components=1
}

fetch abseil-cpp \
  https://github.com/abseil/abseil-cpp/releases/download/20260107.1/abseil-cpp-20260107.1.tar.gz \
  4314e2a7cbac89cac25a2f2322870f343d81579756ceff7f431803c2c9090195
fetch fmt \
  https://github.com/fmtlib/fmt/archive/refs/tags/12.1.0.tar.gz \
  ea7de4299689e12b6dddd392f9896f08fb0777ac7168897a244a6d6085043fea
fetch spdlog \
  https://github.com/gabime/spdlog/archive/refs/tags/v1.17.0.tar.gz \
  d8862955c6d74e5846b3f580b1605d2428b11d97a410d86e2fb13e857cd3a744
fetch eigen \
  https://gitlab.com/libeigen/eigen/-/archive/3.4.0/eigen-3.4.0.tar.gz \
  8586084f71f9bde545ee7fa6d00288b264a2b7ac3607b974e54d13e7162c1c72
fetch boost \
  https://github.com/boostorg/boost/releases/download/boost-1.89.0/boost-1.89.0-cmake.tar.xz \
  67acec02d0d118b5de9eb441f5fb707b3a1cdd884be00ca24b9a73c995511f74

for name in abseil-cpp fmt spdlog eigen; do
  mv "$work/$name" "$work/libraries/$name+"
done
# Boost: one folder per module, e.g. boost.json+ and boost.numeric_conversion+
for include in "$work"/boost/libs/*/include "$work"/boost/libs/numeric/*/include; do
  module=${include%/include}
  name=${module#"$work/boost/libs/"}
  target="$work/libraries/boost.${name//\//_}+"
  mkdir "$target"
  mv "$include" "$target/"
  if [ "$name" = json ]; then
    mv "$module/src" "$target/"
  fi
done

mkdir -p "$(dirname "$1")"
mv "$work/libraries" "$1"
echo "Libraries are in $1"
