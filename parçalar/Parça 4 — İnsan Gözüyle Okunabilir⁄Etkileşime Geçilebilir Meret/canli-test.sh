#!/usr/bin/env bash
# Birleşik kök ./baslat.sh motor başlatıcısına yönlendirir (tek gövde, sıfır kopya)
exec "$(cd "$(dirname "$0")/../.." && pwd)/baslat.sh" "$@"
