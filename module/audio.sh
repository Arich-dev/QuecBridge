#!/system/bin/sh
radio=$1
voice=""
current=""
stop_voice() {
    if [ -n "$voice" ]; then
        kill "$voice" 2>/dev/null
        wait "$voice" 2>/dev/null
        echo "Bridge exit $?"
        voice=""
    fi
}
trap stop_voice EXIT
trap 'exit 0' INT TERM HUP
attempts=0
while [ "$(readlink /proc/$radio/exe)" = "$PWD/radio" ]; do
    [ "$(cat /proc/asound/card$QB_CARD/usbid)" = 2c7c:6005 ] || break
    audio=$(timeout 2 dumpsys audio | awk '/mAudioModeOwner:|mic mute FromSwitch/ {print}
        /^- STREAM_/ {voice=($2=="STREAM_VOICE_CALL:")}
        voice && /Devices:/ {print; voice=0}')
    output=""
    case "$audio" in
        *'mMode=2,'*'FromSwitch=false FromRestrictions=false FromApi=false from system=false'*)
            case "$audio" in
                *'Devices: speaker(2)'*) output=$QB_SPEAKER ;;
                *'Devices: earpiece(1)'*) output=$QB_EAR ;;
            esac ;;
    esac
    if [ "$current" != "$output" ]; then
        stop_voice
        current=$output
        attempts=0
    fi
    if [ -n "$voice" ] && ! kill -0 "$voice" 2>/dev/null; then stop_voice; fi
    if [ -n "$output" ] && [ -z "$voice" ] && [ "$attempts" -lt 4 ]; then
        date
        QB_OUT=$output QB_CALL=1 ./voice &
        voice=$!
        attempts=$((attempts+1))
    fi
    sleep 0.6
done
