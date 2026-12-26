#!/system/bin/sh
export PATH=/system/bin:/system/xbin
cd "${0%/*}" || exit 1
umask 077
state=/data/adb/quecbridge
mkdir -p "$state" || exit 1
running() {
    pid=$(cat "$state/pid" 2>/dev/null) || return 1
    case "$pid" in ""|*[!0-9]*) return 1 ;; esac
    [ "$(readlink "/proc/$pid/cwd")" = "$PWD" ] && grep -aq supervisor.sh "/proc/$pid/cmdline"
}
{
    flock -n 8 || exit 1
    command=$1
    if [ "$command" = toggle ]; then
        if running; then command=stop; else command=start; fi
    fi
    case "$command" in
        start)
            if running; then echo "QuecBridge уже запущен"; exit 0; fi
            [ ! -e disable ] && [ ! -e remove ] || exit 1
            rm -f "$state/stop"
            nohup setsid /system/bin/sh "$PWD/supervisor.sh" 8>&- </dev/null >"$state/session.log" 2>&1 &
            sleep 2
            if ! running; then tail -8 "$state/session.log"; exit 1; fi
            cat "$state/status" ;;
        stop)
            if running; then
                touch "$state/stop"
                for i in $(seq 1 25); do running || break; sleep 1; done
                if running; then echo "Остановка ещё не завершена"; exit 1; fi
            fi
            echo "QuecBridge остановлен" ;;
        status)
            if running; then cat "$state/status"; else echo "QuecBridge остановлен"; fi ;;
        *) exit 2 ;;
    esac
} 8>"$state/control.lock"
