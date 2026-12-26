#!/system/bin/sh
export PATH=/system/bin
[ "$interface" = rmnet_usb0 ] || exit 1
case "$1" in
    bound|renew) ;;
    *) exit 0 ;;
esac
set -f
set -- $dns
case "$ip$mask" in *[!0-9.]*) exit 1 ;; esac
ip -4 addr replace "$ip/$mask" dev rmnet_usb0 noprefixroute || exit 1
echo "QB $ip ${router%% *} $mask ${1:-0.0.0.0} ${2:-0.0.0.0} ${serverid:-0.0.0.0} ${lease:-0}"
