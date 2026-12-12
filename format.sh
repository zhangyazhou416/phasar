#!/usr/bin/env bash

if command -v clang-format &>/dev/null; then

    # Ensure we are in the project root directory
    PROJECT_ROOT="$(git rev-parse --show-toplevel)"
    cd "$PROJECT_ROOT" || { echo "Failed to change to project root directory."; exit 1; }

    CLANG_FORMAT_FLAGS=("-i")

    # Format given files
    clang_format() {
        clang-format "${CLANG_FORMAT_FLAGS[@]}" --style=file:$PROJECT_ROOT/.clang-format "$@"
    }

    # Format all C/C++/CUDA files
    clang_format_all() {
        find . -type f \( -name '*.c' -o -name '*.cu' -o -name '*.cpp' -o -name '*.h' -o -name '*.hpp' \) \
            -not -path "./3rdparty/*" \
            -not -path "./third_party/*" \
            -not -path "./build/*" \
            -exec clang-format -i --style=file:$PROJECT_ROOT/.clang-format {} +
    }

    if [[ "$1" == '--files' ]]; then
        clang_format "${@:2}"
    elif [[ "$1" == '--all' ]]; then
        clang_format_all
    fi
else
    echo "clang-format not found. Skipping C/C++ formatting."
fi