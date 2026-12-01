#!/usr/bin/env bash
# Tek satırlık canlı Parça 3 sınama başlatıcısı (gerçek Göz/Sinaps/El akışı, sıfır bypass)
set -euo pipefail

DIZIN="$(cd "$(dirname "$0")" && pwd)"
GOZ="${DIZIN}/../../../goz/goz"
SINAPS="${DIZIN}/../../../sinaps/sinaps"
EL="${DIZIN}/../../../el/el"
ECHO_P3="${DIZIN}/echo-parca3"

if [ ! -x "$ECHO_P3" ]; then
	make -C "$DIZIN" all
fi

if [ ! -x "$GOZ" ]; then
	echo "Hata: Gerçek goz ikili dosyası bulunamadı ($GOZ)" >&2
	exit 1
fi

EKRAN="1920x1200"
if command -v xdpyinfo >/dev/null 2>&1; then
	ALGILANAN="$(xdpyinfo 2>/dev/null | awk '/dimensions:/ {if (!d) d=$2} END {print d}' || true)"
	if [ -n "$ALGILANAN" ]; then
		EKRAN="$ALGILANAN"
	fi
fi

OTOMATIK_EL=0
EK_BAYRAKLAR=()
for arg in "$@"; do
	if [ "$arg" = "--otomatik-el" ]; then
		OTOMATIK_EL=1
	else
		EK_BAYRAKLAR+=("$arg")
	fi
done

if [ "$OTOMATIK_EL" -eq 1 ]; then
	GECICI="$(mktemp -d)"
	mkfifo "$GECICI/goz.fifo" "$GECICI/el.fifo"
	temizle() {
		kill "$AKIS_PID" 2>/dev/null || true
		rm -rf "$GECICI"
	}
	trap temizle EXIT INT TERM

	( "$GOZ" -s 1 -i -f 10 \
		| tee "$GECICI/goz.fifo" \
		| "$SINAPS" -e "$EKRAN" --sadece-fare -r 2.5 \
		| tee "$GECICI/el.fifo" \
		| "$EL" -e "$EKRAN" -w 250 ) &
	AKIS_PID=$!

	"$ECHO_P3" --test-karar --ekran "$EKRAN" \
		--goz-kanal "$GECICI/goz.fifo" \
		--el-kanal "$GECICI/el.fifo" \
		"${EK_BAYRAKLAR[@]}"
else
	"$GOZ" -s 1 -i -f 10 | "$ECHO_P3" --test-karar --ekran "$EKRAN" "${EK_BAYRAKLAR[@]}"
fi
