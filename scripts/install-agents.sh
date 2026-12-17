#!/bin/sh
base=$(/usr/bin/dirname "$0")
exec "$base/../build/langc" run "$base/install.lang" agents "$base/.." "$@"
