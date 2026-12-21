#!/bin/sh
# SPDX-License-Identifier: MIT
# Copies the player's game folder into the iOS app as Game/, leaving out what the game writes.
set -e
source="$1"
app="$2"
# Inside an Xcode build the bundle is wherever Xcode is building it, an archive's included.
if [ -n "$TARGET_BUILD_DIR" ] && [ -n "$WRAPPER_NAME" ]; then
	app="$TARGET_BUILD_DIR/$WRAPPER_NAME"
fi
mkdir -p "$app/Game"
rsync -a --copy-links \
	--exclude '.DS_Store' --exclude 'arguments.txt' --exclude 'Replays' --exclude 'SavesDir' \
	--exclude 'RMCache' --exclude '*.log' \
	"$source/" "$app/Game/"
