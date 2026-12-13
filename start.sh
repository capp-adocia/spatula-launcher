#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail

usage() {
    printf '用法：%s [RelWithDebInfo|Debug|Release] [build] [run]\n' "$0"
    printf '  build  编译并在 build/ 下生成 DEB 包\n'
    printf '  run    编译并运行启动器\n'
}

build_type=
run_app=false
package_app=false

for argument in "$@"; do
    case "$argument" in
        RelWithDebInfo|Debug|Release)
            if [[ -n "$build_type" ]]; then
                usage >&2
                exit 2
            fi
            build_type="$argument"
            ;;
        run)
            run_app=true
            ;;
        build)
            package_app=true
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            printf '未知参数：%s\n' "$argument" >&2
            usage >&2
            exit 2
            ;;
    esac
done

build_type="${build_type:-RelWithDebInfo}"
project_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
build_dir="$project_dir/build/$build_type"

cmake -S "$project_dir" -B "$build_dir" -DCMAKE_BUILD_TYPE="$build_type"
cmake --build "$build_dir" --config "$build_type" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-$(nproc)}"

if [[ "$package_app" == true ]]; then
    cpack --config "$build_dir/CPackConfig.cmake" -C "$build_type" -G DEB -B "$project_dir/build"
fi

if [[ "$run_app" == true ]]; then
    executable="$build_dir/spatula-launcher"
    if [[ -x "$build_dir/$build_type/spatula-launcher" ]]; then
        executable="$build_dir/$build_type/spatula-launcher"
    fi
    exec "$executable"
fi
