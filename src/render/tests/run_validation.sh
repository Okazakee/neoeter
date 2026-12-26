#!/usr/bin/env bash
# Runs a test with the Khronos validation layer enabled and fails on any
# validation message. The layer is optional: when it is not installed the check
# is skipped (exit 77, ctest SKIP_RETURN_CODE) so the suite still runs on
# minimal machines without reporting a silent pass.
set -uo pipefail

binary="${1:?usage: run_validation.sh <test_render_golden>}"

layer_dir="/usr/share/vulkan/explicit_layer.d"
if ! ls "$layer_dir"/*validation*.json >/dev/null 2>&1; then
    echo "SKIP: VK_LAYER_KHRONOS_validation is not installed"
    exit 77
fi

log="$(mktemp)"
trap 'rm -f "$log"' EXIT

VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation "$binary" >"$log" 2>&1
status=$?
if [ "$status" -eq 77 ]; then
    echo "SKIP: the test could not create a surface"
    exit 77
fi
if [ "$status" -ne 0 ]; then
    echo "golden test failed (exit $status)"
    tail -20 "$log"
    exit 1
fi

if grep -qiE "VUID-|Validation Error|Validation Warning" "$log"; then
    echo "validation messages found:"
    grep -iE "VUID-|Validation Error|Validation Warning" "$log" | head -20
    exit 1
fi

echo "validation clean"
