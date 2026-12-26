import java.lang.reflect.Method;

// Tell AudioService that only the modem's endpoints are unavailable for normal routing.
// The ALSA interfaces stay attached for the direct call bridge.
public final class Route {
    public static void main(String[] args) throws Exception {
        int card = Integer.parseInt(args[0]);
        String address = "card=" + card + ";device=0";
        Class<?> binder = Class.forName("android.os.IBinder");
        Object audio = Class.forName("android.os.ServiceManager")
                .getMethod("getService", String.class).invoke(null, "audio");
        Object service = Class.forName("android.media.IAudioService$Stub")
                .getMethod("asInterface", binder).invoke(null, audio);
        Class<?> attributes = Class.forName("android.media.AudioDeviceAttributes");
        Method connect = Class.forName("android.media.IAudioService")
                .getMethod("setWiredDeviceConnectionState", attributes, int.class, String.class);
        for (int type : new int[]{0x4000, 0x80001000}) {
            Object endpoint = attributes.getConstructor(int.class, String.class, String.class)
                    .newInstance(type, address, "USB-Audio - Android");
            connect.invoke(service, endpoint, 0, "QuecBridge");
        }
    }
}
