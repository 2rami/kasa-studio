#!/bin/sh
set -eu
NATIVE_DIR=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
RUN_DIR=$(mktemp -d "$NATIVE_DIR/../artifacts/native/verify.XXXXXX")
APP="$NATIVE_DIR/build/Kasa Studio Native.app/Contents/MacOS/Kasa Studio Native"
ctest --test-dir "$NATIVE_DIR/build" --output-on-failure
KASA_STUDIO_NATIVE_DATA="$RUN_DIR/data" KASA_STUDIO_AGENT_PORT=0 "$APP" --headless --frames 90 --snapshot "$RUN_DIR/studio.png" --pet-shot "$RUN_DIR/pet.png" --report "$RUN_DIR/report.json" > "$RUN_DIR/run.log" 2>&1
python3 "$NATIVE_DIR/tests/report_verify.py" "$RUN_DIR/report.json"
python3 "$NATIVE_DIR/tests/ui_verify.py" "$APP" "$RUN_DIR"
