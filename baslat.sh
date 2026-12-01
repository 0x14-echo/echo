#!/usr/bin/env bash
# echo — Birleşik Biyolojik Motor Başlatıcısı (Parça 1 + 2 + 3 + 4)
# Gerçek bağlı akış:
#   Göz -> tee -> Sinaps (gerçek BTSP dürtüleri -> sinaps.fifo, /dev/null YOK)
#             \-> echo (--goz-kanal -> Parça 1 -> Parça 2 -> Parça 3)
#   echo (--tepki-kanal) -> tee -> El (gerçek /dev/uinput) & El->Sinaps->Parça 2 (--el-kanal)
set -euo pipefail

KOK="$(cd "$(dirname "$0")" && pwd)"
ECHO_BIN="${KOK}/echo"
GOZ="${KOK}/../goz/goz"
SINAPS="${KOK}/../sinaps/sinaps"
EL="${KOK}/../el/el"

if [ ! -x "$ECHO_BIN" ]; then
	make -C "$KOK" echo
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

SALT_GOZLEM=0
EK_BAYRAKLAR=()
KAYIT_DIZIN="${KOK}/kayitlar"
KAYIT_VERILDI=0

while [ "$#" -gt 0 ]; do
	case "$1" in
	--salt-gozlem)
		SALT_GOZLEM=1
		EK_BAYRAKLAR+=("--salt-gozlem")
		shift
		;;
	--kayit-dizin)
		KAYIT_DIZIN="$2"
		KAYIT_VERILDI=1
		shift 2
		;;
	-h|--yardim|--surum)
		exec "$ECHO_BIN" "$1"
		;;
	*)
		EK_BAYRAKLAR+=("$1")
		shift
		;;
	esac
done

GECICI="$(mktemp -d)"
mkfifo "$GECICI/goz.fifo" "$GECICI/sinaps.fifo" "$GECICI/tepki.fifo" "$GECICI/el.fifo"

exec 3<>"$GECICI/goz.fifo"
exec 4<>"$GECICI/sinaps.fifo"
exec 5<>"$GECICI/tepki.fifo"
exec 6<>"$GECICI/el.fifo"

GOZ_PID=""
EL_PID=""
ECHO_PID=""

temizle() {
	for pid in "$ECHO_PID" "$EL_PID" "$GOZ_PID"; do
		if [ -n "$pid" ]; then
			pkill -TERM -P "$pid" 2>/dev/null || true
			kill -TERM "$pid" 2>/dev/null || true
		fi
	done
	for pid in "$ECHO_PID" "$EL_PID" "$GOZ_PID"; do
		if [ -n "$pid" ]; then
			wait "$pid" 2>/dev/null || true
		fi
	done
	exec 3>&- 4>&- 5>&- 6>&- 2>/dev/null || true
	rm -rf "$GECICI"
}
trap temizle EXIT
trap 'exit 0' INT TERM

# 1. Gerçek Göz -> tee -> Sinaps (gerçek BTSP çıkışı sinaps.fifo'ya; /dev/null YOK)
if [ -x "$SINAPS" ]; then
	( "$GOZ" -s 1 -i -f 8 \
		| tee "$GECICI/goz.fifo" \
		| "$SINAPS" -e "$EKRAN" -r 1 > "$GECICI/sinaps.fifo" ) &
	GOZ_PID=$!
	SINAPS_BAYRAK=("--sinaps-kanal" "$GECICI/sinaps.fifo")
else
	"$GOZ" -s 1 -i -f 8 > "$GECICI/goz.fifo" &
	GOZ_PID=$!
	SINAPS_BAYRAK=()
fi

# 2. Gerçek El hattı: Parça 3 tepkileri -> tee -> El (/dev/uinput) & El->Sinaps->Parça 2
if [ "$SALT_GOZLEM" -eq 0 ] && [ -x "$EL" ] && [ -w /dev/uinput ]; then
	( tee "$GECICI/el.fifo" < "$GECICI/tepki.fifo" \
		| "$EL" -e "$EKRAN" -w 200 ) &
	EL_PID=$!
	EL_BAYRAK=("--tepki-kanal" "$GECICI/tepki.fifo" "--el-kanal" "$GECICI/el.fifo")
else
	EL_BAYRAK=("--el-kanal" "$GECICI/el.fifo" "--salt-gozlem")
fi

# 3. Birleşik native ./echo motoru (ayna koruması açık — masaüstü/görev çubuğu güvende)
"$ECHO_BIN" --ekran "$EKRAN" \
	--kayit-dizin "$KAYIT_DIZIN" \
	--goz-kanal "$GECICI/goz.fifo" \
	"${SINAPS_BAYRAK[@]}" \
	"${EL_BAYRAK[@]}" \
	--ayna-koruma \
	"${EK_BAYRAKLAR[@]}" &
ECHO_PID=$!
wait "$ECHO_PID"
