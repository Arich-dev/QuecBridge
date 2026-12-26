#!/system/bin/sh
[ -n "$KSU_VER_CODE" ] || abort "KernelSU required"
for file in libril.so libreference-ril.so; do
    [ -s "$MODPATH/$file" ] || abort "Missing $file. Run pack.py first."
done
export MODULE_HOT_INSTALL_REQUEST=true
[ "$(getprop ro.product.device)" = akita ] || abort "Pixel 8a only"
[ "$(getprop ro.build.version.sdk)" = 37 ] || abort "Tested on SDK 37 only"
[ -f /data/adb/service.d/kill_modem.sh ] || abort "Missing Exynos protection"
if [ -f /data/adb/quecbridge/pid ]; then
    owner=$(cat /data/adb/quecbridge/pid)
    if [ "$(readlink "/proc/$owner/cwd")" = /data/adb/modules/quecbridge ]; then
        abort "Сначала остановите QuecBridge кнопкой Действие"
    fi
fi
set_perm_recursive "$MODPATH" 0 0 0755 0644
for file in radio voice quec-pty lease.sh; do
    set_perm "$MODPATH/$file" 0 0 0755
done
ui_print "QuecBridge: запуск и остановка кнопкой Действие"
