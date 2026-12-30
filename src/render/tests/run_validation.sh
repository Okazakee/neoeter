#!/usr/bin/env bash
# Runs a test with the Khronos validation layer enabled and fails on any
# validation message. The layer is optional: when it is not installed the check
# is skipped (exit 77, ctest SKIP_RETURN_CODE) so the suite still runs on
# minimal machines without reporting a silent pass.
#
# Synchronization validation is requested through both the legacy
# VK_LAYER_ENABLES feature list and the layer-settings variable; a layer that
# does not know one of them ignores it. Message delivery uses the
# VK_EXT_debug_utils messenger the Vulkan backend installs.
set -uo pipefail

binary="${1:?usage: run_validation.sh <test_binary> [args...]}"
shift

layer_dir="/usr/share/vulkan/explicit_layer.d"
if ! ls "$layer_dir"/*validation*.json >/dev/null 2>&1; then
    echo "SKIP: VK_LAYER_KHRONOS_validation is not installed"
    exit 77
fi

log="$(mktemp)"
trap 'rm -f "$log"' EXIT

VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation \
VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT \
VK_KHRONOS_VALIDATION_VALIDATE_SYNC=true \
VK_LOADER_DEBUG=layer \
    "$binary" "$@" >"$log" 2>&1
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

if grep -qiE "VUID-|SYNC-|Validation Error|Validation Warning" "$log"; then
    echo "validation messages found:"
    grep -iE "VUID-|SYNC-|Validation Error|Validation Warning" "$log" | head -20
    exit 1
fi

if ! grep -q 'Insert instance layer "VK_LAYER_KHRONOS_validation"' "$log"; then
    # The messenger alone does not prove the layer loaded: require the loader's
    # activation line for the Khronos validation layer.
    echo "SKIP: VK_LAYER_KHRONOS_validation was not activated by the loader"
    exit 77
fi
if ! grep -q "debug utils messenger installed" "$log"; then
    # Without the messenger the layer has nowhere to report; do not claim clean.
    echo "SKIP: the test did not install a validation messenger"
    exit 77
fi
echo "validation clean (VK_LAYER_KHRONOS_validation activated)"
