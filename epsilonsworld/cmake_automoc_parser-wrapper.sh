#!/bin/bash
# Wrapper: Qt 6.2.4 parser needs --timestamp-file-path, which the Qt 6.2.0 build system doesn't pass
out=""; prev=""
for a in "$@"; do [ "$prev" = "--output-file-path" ] && out="$a"; prev="$a"; done
extra=()
case " $* " in *" --timestamp-file-path "*) ;; *) [ -n "$out" ] && extra=(--timestamp-file-path "$out.timestamp");; esac
export LD_LIBRARY_PATH=/opt/qthost/usr/lib/x86_64-linux-gnu
exec "$(dirname "$0")/cmake_automoc_parser.real" "$@" "${extra[@]}"
