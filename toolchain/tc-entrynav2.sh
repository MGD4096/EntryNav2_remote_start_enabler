#!/bin/bash
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# Runs a command in the EntryNav2 build image (toolchain/Dockerfile, same image as GaugeApp / CdsScan) with this
# project on /work. Build the image once: docker build -t gauge-entrynav2-tc toolchain
#   bash toolchain/tc-entrynav2.sh make entrynav2-dist
project="$(cd "$(dirname "$0")/.." && pwd)"
exec docker run --rm -u "$(id -u):$(id -g)" -v "$project:/work" -w /work gauge-entrynav2-tc "$@"
