#!/system/bin/sh
export PATH=/system/bin:/system/xbin
cd "${0%/*}" || exit 1
umask 077
state=/data/adb/quecbridge
radio=""
audio=""
bridge=""
previous=""
original=""
notify() {
    [ "$previous" != "$1" ] || return
    previous=$1
    echo "$1" >"$state/status"
    # All fields sent to shell are fixed labels or validated numbers.
    timeout 4 su 2000 -c "cmd notification post -t 'QuecBridge · EC200A' -S bigtext quecbridge '$1'" >/dev/null
}
guard() {
    [ -f /data/adb/service.d/kill_modem.sh ] && [ ! -d /sys/module/cpif_page ] || return 1
    states=$(getprop | grep '^\[init.svc\.')
    for name in cpboot-daemon ril-daemon init.shared_modem_platform vendor.modem_ml_svc_sit RFS-daemon DM-daemon BIP-Channel-Manager liboemservice_proxy_default; do
        case "$states" in
            *"[init.svc.$name]: [stopped]"*) ;;
            *) echo "Protection: $name"; setprop ctl.stop "$name"; return 1 ;;
        esac
    done
}
stopping() {
    [ -e "$state/stop" ] || [ -e disable ] || [ -e remove ] || [ ! -f module.prop ]
}
stop_child() {
    [ -n "$1" ] || return 0
    kill "$1" 2>/dev/null
    wait "$1" 2>/dev/null
}
disconnect() {
    stop_child "$audio"
    audio=""
    if [ -n "$radio" ]; then
        timeout 5 cmd connectivity airplane-mode enable
        sleep 2
        stop_child "$radio"
        radio=""
    fi
    stop_child "$bridge"
    bridge=""
    if [ -n "$ecm" ] && [ -d "$ecm/rmnet_usb0" ]; then
        ip link set rmnet_usb0 down
        ip -4 addr flush dev rmnet_usb0
        ip link set rmnet_usb0 name usb0
    fi
    ecm=""
}
cleanup() {
    trap - EXIT TERM INT HUP
    disconnect
    if [ "$original" = dsds ] && [ "$(getprop persist.radio.multisim.config)" = ssss ]; then
        setprop persist.radio.multisim.config dsds
    fi
    notify "${reason:-Остановлен}"
    rm -f "$state/pid" "$state/port"
}
find_modem() {
    for dev in /sys/bus/usb/devices/*; do
        [ -f "$dev/idVendor" ] || continue
        [ "$(cat "$dev/idVendor")" = 2c7c ] || continue
        [ "$(cat "$dev/idProduct")" = 6005 ] || continue
        iface="$dev:1.3"
        [ "$(cat "$iface/interface")" = "Mobile AT Interface" ] || continue
        [ "$(cat "$iface/ep_86/type")" = Bulk ] && [ "$(cat "$iface/ep_0f/type")" = Bulk ] || continue
        bus=$(printf '%03d/%03d' "$(cat "$dev/busnum")" "$(cat "$dev/devnum")")
        [ -c "/dev/bus/usb/$bus" ] && return 0
    done
    return 1
}
query() {
    printf '%s\r' "$1" >&3
    while IFS= read -r -t 3 line <&3; do
        line=${line%$'\r'}
        case "$line" in
            OK) return 0 ;;
            ERROR|+CME*) return 1 ;;
            *) echo "$line" ;;
        esac
    done
    return 1
}
prepare() {
    # Start with RF off: the vendor APN handler can crash during early registration.
    query 'AT+CFUN=4' >/dev/null || return 1
    query 'AT+CFUN?' | grep -q '^+CFUN: 4' || return 1
    last=$(query 'AT+CGSN' | sed -n 's/^[0-9]\{11\}\([0-9]\{4\}\)$/\1/p' | head -1)
}
detect_audio() {
    for card in /proc/asound/card*; do
        [ -f "$card/usbbus" ] || continue
        [ "$(cat "$card/usbbus")" = "$bus" ] || continue
        [ "$(cat "$card/usbid")" = 2c7c:6005 ] || continue
        QB_CARD=${card##*card}
        CLASSPATH="$PWD/route.jar" timeout 6 app_process /system/bin Route "$QB_CARD" || return 1
        sleep 1
        policy=$(timeout 4 dumpsys media.audio_policy | grep 'Port ID:')
        QB_EAR=$(echo "$policy" | awk '/AUDIO_DEVICE_OUT_EARPIECE,/ {print int($4); exit}')
        QB_SPEAKER=$(echo "$policy" | awk '/AUDIO_DEVICE_OUT_SPEAKER,/ {print int($4); exit}')
        QB_MIC=$(echo "$policy" | awk '/AUDIO_DEVICE_IN_BUILTIN_MIC,/ {print int($4); exit}')
        export QB_CARD QB_EAR QB_SPEAKER QB_MIC
        [ "${QB_EAR:-0}" -gt 0 ] && [ "${QB_MIC:-0}" -gt 0 ] && [ "${QB_SPEAKER:-0}" -gt 0 ] || return 1
        [ "$(grep -c 'Rates: 8000$' "$card/stream0")" = 2 ] || return 1
        echo "ALSA $QB_CARD, ear $QB_EAR, speaker $QB_SPEAKER, mic $QB_MIC"
        return 0
    done
    return 1
}
connect() {
    [ "$(settings get global airplane_mode_on)" = 1 ] || return 1
    for item in config.IRadioConfig/default sim.IRadioSim/slot1 modem.IRadioModem/slot1; do
        timeout 2 service check "android.hardware.radio.$item" | grep -q 'not found' || return 1
    done
    [ -n "$original" ] || original=$(getprop persist.radio.multisim.config)
    QB_SUPERVISED=1 ./quec-pty "/dev/bus/usb/$bus" >"$state/port" 9>&- &
    bridge=$!
    sleep 1
    QB_PORT=$(cat "$state/port")
    export QB_PORT
    kill -0 "$bridge" && [ -c "$QB_PORT" ] || return 1
    prepare 3<>"$QB_PORT" || return 1
    detect_audio || return 1
    # Android Ethernet would otherwise run a competing DHCP client on usb0.
    if [ -d "$dev:1.0/net/usb0" ] && [ ! -e /sys/class/net/rmnet_usb0 ]; then
        ecm="$dev:1.0/net"
        ip link set usb0 down && ip link set usb0 name rmnet_usb0 || echo "ECM unavailable"
    fi
    guard && ! stopping || return 1
    # Keep Telephony on slot1 across USB reconnects.
    if [ "$(getprop persist.radio.multisim.config)" = dsds ]; then
        setprop persist.radio.multisim.config ssss || return 1
    fi
    QB_SESSION=module LD_LIBRARY_PATH=.:/system/lib64:/vendor/lib64 ./radio 9>&- &
    radio=$!
    for i in $(seq 1 10); do
        sleep 1
        guard && ! stopping && kill -0 "$radio" && kill -0 "$bridge" || return 1
    done
    for item in modem.IRadioModem/slot1 sim.IRadioSim/slot1 voice.IRadioVoice/slot1; do
        timeout 2 service check "android.hardware.radio.$item" | grep -q ': found' || return 1
    done
    sh audio.sh "$radio" 9>&- &
    audio=$!
    timeout 5 cmd connectivity airplane-mode disable
}
report() {
    case "$(getprop gsm.sim.state)" in
        ABSENT*) sim="Нет SIM" ;;
        READY*|LOADED*) sim="SIM готова" ;;
        PIN_REQUIRED*) sim="Нужен PIN" ;;
        *) sim="Проверка SIM" ;;
    esac
    signal="Поиск сети"
    if [ "$(settings get global airplane_mode_on)" = 1 ]; then
        signal="Авиарежим"
    else
        rsrp=$(timeout 3 dumpsys telephony.registry | sed -n 's/.*mSignalStrength=.*CellSignalStrengthLte: [^,]* rsrp=\(-[0-9]*\) .*/\1/p' | head -1)
        [ -z "$rsrp" ] || signal="LTE $rsrp дБм"
        case "$(getprop gsm.operator.alpha)" in
            t2|T2|Tele2) signal="T2 · $signal" ;;
        esac
    fi
    notify "$sim · $signal · IMEI …${last:-????}"
}
run() {
    flock -n 9 || exit 1
    echo $$ >"$state/pid"
    trap cleanup EXIT
    trap 'exit 0' TERM INT HUP
    while ! stopping; do
        guard || { reason="Проверьте защиту Exynos"; exit 1; }
        if ! find_modem; then
            notify "Ожидание модема USB"
            sleep 2
            continue
        fi
        notify "Подключение модема"
        if ! connect; then
            stopping && exit 0
            reason="Ошибка запуска · проверьте журнал"
            exit 1
        fi
        tick=0
        while ! stopping; do
            guard || { reason="Защита Exynos · остановлено"; exit 1; }
            kill -0 "$bridge" 2>/dev/null || break
            if ! kill -0 "$radio" || ! kill -0 "$audio"; then
                reason="Ошибка HAL или аудио · остановлено"
                exit 1
            fi
            if [ "$tick" = 0 ]; then report; fi
            tick=$(((tick+1)%15))
            sleep 1
        done
        disconnect
    done
}
run 9>"$state/run.lock"
