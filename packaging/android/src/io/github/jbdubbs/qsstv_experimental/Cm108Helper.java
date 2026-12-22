package io.github.jbdubbs.qsstv_experimental;

import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.hardware.usb.UsbConstants;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbDeviceConnection;
import android.hardware.usb.UsbInterface;
import android.hardware.usb.UsbManager;
import android.os.Build;
import android.util.Log;

import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/**
 * A USB sound-card interface with a CM108, CM119 or compatible chip, keyed through a GPIO pin (rig/cm108lines.cpp is the desktop
 * twin). A phone has no /dev/hidraw for an app: the pin is set with a HID SET_REPORT control transfer to the HID interface of the
 * device, the same 4 bytes that Linux writes to hidraw. The audio interfaces of the device are not touched, so the sound goes on
 * through the audio path of the program. Called from src/android/androidusb.cpp through QJniObject; a device is named
 * "hid:VVVV:PPPP:N", the vendor and product number and its place among the devices that have the same numbers.
 */
public final class Cm108Helper
{
    private static final String TAG = "qsstv-cm108";
    private static final String ACTION_PERMISSION = "io.github.jbdubbs.qsstv_experimental.USB_PERMISSION";

    private static final class Open
    {
        UsbDeviceConnection connection;
        UsbInterface iface;
    }

    private static final Map<String, Open> open = new HashMap<>();
    private static String lastError = "";

    private Cm108Helper() { }

    /** The ids of the chips that have the GPIO report: the same table as Hamlib and cm108Ptt::compatible() */
    static boolean compatible(int vendor, int product)
    {
        return (vendor == 0x0d8c && ((product >= 0x0008 && product <= 0x000f) || product == 0x0012 || product == 0x013a
                                     || product == 0x013c || product == 0x0013))
               || (vendor == 0x0c76 && (product == 0x1605 || product == 0x1607 || product == 0x160b));
    }

    private static UsbInterface hidInterface(UsbDevice d)
    {
        for (int i = 0; i < d.getInterfaceCount(); i++)
            if (d.getInterface(i).getInterfaceClass() == UsbConstants.USB_CLASS_HID) return d.getInterface(i);
        return null;
    }

    private static String keyOf(UsbDevice d, int n)
    {
        return String.format(Locale.US, "hid:%04x:%04x:%d", d.getVendorId(), d.getProductId(), n);
    }

    /** The CM108 devices that are attached, with their keys, in a fixed order */
    private static Map<String, UsbDevice> devices(UsbManager um)
    {
        List<UsbDevice> found = new ArrayList<>();
        for (UsbDevice d : um.getDeviceList().values())
            if (compatible(d.getVendorId(), d.getProductId()) && hidInterface(d) != null) found.add(d);
        Collections.sort(found, (a, b) -> a.getDeviceName().compareTo(b.getDeviceName()));
        Map<String, UsbDevice> result = new java.util.LinkedHashMap<>();
        Map<String, Integer> count = new HashMap<>();
        for (UsbDevice d : found)
        {
            String ids = String.format(Locale.US, "%04x:%04x", d.getVendorId(), d.getProductId());
            int n = count.containsKey(ids) ? count.get(ids) : 0;
            count.put(ids, n + 1);
            result.put(keyOf(d, n), d);
        }
        return result;
    }

    /** One line a device: key, description, 1 when the program may use it already */
    public static String[] list(Context context)
    {
        UsbManager um = (UsbManager) context.getSystemService(Context.USB_SERVICE);
        List<String> result = new ArrayList<>();
        for (Map.Entry<String, UsbDevice> e : devices(um).entrySet())
        {
            UsbDevice d = e.getValue();
            String name = d.getProductName();
            if (name == null || name.isEmpty()) name = "CM108";
            result.add(e.getKey() + "\t" + name + " (" + e.getKey().substring(4, 13) + ")\t" + (um.hasPermission(d) ? "1" : "0"));
        }
        return result.toArray(new String[0]);
    }

    public static boolean hasPermission(Context context, String key)
    {
        UsbManager um = (UsbManager) context.getSystemService(Context.USB_SERVICE);
        UsbDevice d = devices(um).get(key);
        return d != null && um.hasPermission(d);
    }

    /** The system asks the person (a box over the program); hasPermission() turns true when they have allowed it */
    public static void requestPermission(Context context, String key)
    {
        UsbManager um = (UsbManager) context.getSystemService(Context.USB_SERVICE);
        UsbDevice d = devices(um).get(key);
        if (d == null) return;
        Intent intent = new Intent(ACTION_PERMISSION).setPackage(context.getPackageName());
        int flags = Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0;   // the system fills the answer in
        um.requestPermission(d, PendingIntent.getBroadcast(context, 0, intent, flags));
    }

    /** Takes the HID interface of the device (a kernel driver that has it is detached), 0 or -1 with lastError() */
    public static synchronized int open(Context context, String key)
    {
        if (open.containsKey(key)) return 0;
        UsbManager um = (UsbManager) context.getSystemService(Context.USB_SERVICE);
        UsbDevice d = devices(um).get(key);
        if (d == null) return fail("no such CM108 device: " + key);
        if (!um.hasPermission(d)) return fail("no permission for " + key);
        UsbInterface iface = hidInterface(d);
        UsbDeviceConnection connection = um.openDevice(d);
        if (connection == null) return fail("the system would not open " + key);
        if (!connection.claimInterface(iface, true))
        {
            connection.close();
            return fail("another program has the HID interface of " + key);
        }
        Open o = new Open();
        o.connection = connection;
        o.iface = iface;
        open.put(key, o);
        return 0;
    }

    /** One HID SET_REPORT (output report 0) with the 4 bytes of the CM108 "write GPIO" report */
    public static synchronized boolean send(String key, int b0, int b1, int b2, int b3)
    {
        Open o = open.get(key);
        if (o == null) return false;
        byte[] data = {(byte) b0, (byte) b1, (byte) b2, (byte) b3};
        // bmRequestType 0x21 (class, interface, host to device), bRequest 0x09 SET_REPORT, wValue (output report) << 8 | report ID 0
        int r = o.connection.controlTransfer(0x21, 0x09, 0x0200, o.iface.getId(), data, data.length, 1000);
        if (r < 0)
        {
            lastError = "the device did not take the report (unplugged?)";
            Log.e(TAG, lastError);
            return false;
        }
        return true;
    }

    public static synchronized void close(String key)
    {
        Open o = open.remove(key);
        if (o == null) return;
        try { o.connection.releaseInterface(o.iface); } catch (RuntimeException ignored) { }
        try { o.connection.close(); } catch (RuntimeException ignored) { }
    }

    // ---- the volume controls of the card (#239) ----

    // The devices done. The system gives a device the same number when it is plugged into the same port again, so the entry is removed when the
    // system says the device was detached; the card is at its own volumes again after that.
    private static final java.util.Set<Integer> controlsSet = new java.util.HashSet<>();
    private static boolean detachWatched = false;

    private static synchronized void watchDetach(Context context)
    {
        if (detachWatched) return;
        detachWatched = true;
        android.content.BroadcastReceiver r = new android.content.BroadcastReceiver()
        {
            @Override public void onReceive(Context c, Intent intent)
            {
                UsbDevice gone = intent.getParcelableExtra(UsbManager.EXTRA_DEVICE);
                if (gone == null) { synchronized (Cm108Helper.class) { controlsSet.clear(); } return; }
                synchronized (Cm108Helper.class) { controlsSet.remove(gone.getDeviceId()); }
                Log.i(TAG, "USB device detached: the volumes of " + gone.getDeviceName() + " are to be set again");
            }
        };
        android.content.IntentFilter f = new android.content.IntentFilter(UsbManager.ACTION_USB_DEVICE_DETACHED);
        Context app = context.getApplicationContext();
        if (Build.VERSION.SDK_INT >= 33) app.registerReceiver(r, f, Context.RECEIVER_NOT_EXPORTED);
        else app.registerReceiver(r, f);
    }

    private static String hex(int v, int digits) { return String.format(Locale.US, "%0" + digits + "x", v); }

    /** One GET request of a feature unit control: the value as 1 or 2 bytes, or Integer.MIN_VALUE when the device did not answer */
    private static int getControl(UsbDeviceConnection c, int request, int control, int channel, int unit, int ifaceLow, int length)
    {
        byte[] buf = new byte[2];
        int r = c.controlTransfer(0xA1, request, (control << 8) | channel, (unit << 8) | ifaceLow, buf, length, 300);
        if (r < length) return Integer.MIN_VALUE;
        return length == 1 ? buf[0] : (short) ((buf[1] << 8) | (buf[0] & 0xff));
    }

    /** One SET_CUR of a feature unit control (1 or 2 bytes, little endian) */
    private static boolean setControl(UsbDeviceConnection c, int control, int channel, int unit, int ifaceLow, int length, int value)
    {
        byte[] buf = {(byte) (value & 0xff), (byte) ((value >> 8) & 0xff)};
        return c.controlTransfer(0x21, 0x01, (control << 8) | channel, (unit << 8) | ifaceLow, buf, length, 300) >= length;
    }

    private static String db(int v) { return v == Integer.MIN_VALUE ? "n/a" : String.format(Locale.US, "%.2f dB", v / 256.0); }

    /**
     * A USB sound card keeps the volumes of its own mixer until it is unplugged: the card is at what it starts with, and a PC sets
     * them, a phone never does. A CM108 starts with the output 10 dB down and the automatic gain of the microphone on, which pumps
     * the noise of an open squelch up to full scale and leaves a transmission weak and hissy. This sets the volume of every output
     * channel to its highest, the automatic gain of the input off and its volume to 0 dB. The device only takes the requests when the
     * audio control interface has been taken from the system's audio driver, which then frees its sound card; it builds a new one
     * when the interfaces are given back (all of them taken, the streaming ones given back first, the control interface last), so
     * the caller opens no sound stream before this is done and waits a moment after it. Once for each plugging in (a second call
     * does nothing). The result is lines of text for the log; "card controls set" is in them when it worked.
     */
    public static synchronized String setCardControls(Context context, String key)
    {
        watchDetach(context);
        UsbManager um = (UsbManager) context.getSystemService(Context.USB_SERVICE);
        UsbDevice d = devices(um).get(key);
        if (d == null) return "no such device: " + key;
        if (controlsSet.contains(d.getDeviceId())) return "card controls already set";
        if (!um.hasPermission(d)) return "no permission for " + key;
        int acIface = -1;
        for (int i = 0; i < d.getInterfaceCount(); i++)
        {
            UsbInterface f = d.getInterface(i);
            if (f.getInterfaceClass() == UsbConstants.USB_CLASS_AUDIO && f.getInterfaceSubclass() == 1) acIface = f.getId();
        }
        if (acIface < 0) return "no audio control interface";
        UsbDeviceConnection c = um.openDevice(d);
        if (c == null) return "the system would not open " + key;
        StringBuilder out = new StringBuilder();
        List<UsbInterface> claimed = new ArrayList<>();
        UsbInterface ac = null;
        try
        {
            byte[] raw = c.getRawDescriptors();
            if (raw == null) return "no descriptors";
            // the feature units of the audio control interface: id, number of channels with a control byte, the control bytes
            boolean inAc = false;
            int adc = 0;
            List<int[]> units = new ArrayList<>();
            List<byte[]> controls = new ArrayList<>();
            for (int p = 0; p + 2 <= raw.length; )
            {
                int len = raw[p] & 0xff, type = raw[p + 1] & 0xff;
                if (len < 2 || p + len > raw.length) break;
                if (type == 4) inAc = (raw[p + 5] & 0xff) == 1 && (raw[p + 6] & 0xff) == 1;
                if (inAc && type == 0x24 && len >= 5)
                {
                    int sub = raw[p + 2] & 0xff;
                    if (sub == 1) adc = (raw[p + 3] & 0xff) | ((raw[p + 4] & 0xff) << 8);
                    if (sub == 6 && len >= 7 && adc < 0x0200)
                    {
                        int size = raw[p + 5] & 0xff;
                        int channels = size > 0 ? (len - 7) / size : 0;   // the master and the channels
                        byte[] ctl = new byte[channels];
                        for (int ch = 0; ch < channels; ch++) ctl[ch] = raw[p + 6 + ch * size];
                        units.add(new int[] {raw[p + 3] & 0xff, channels});
                        controls.add(ctl);
                    }
                }
                p += len;
            }
            if (adc >= 0x0200) return "audio class " + hex(adc, 4) + ": not changed";
            for (int i = 0; i < d.getInterfaceCount(); i++)
            {
                UsbInterface f = d.getInterface(i);
                if (f.getId() == acIface) ac = f;
                else if (f.getInterfaceClass() == UsbConstants.USB_CLASS_AUDIO && f.getAlternateSetting() == 0 && c.claimInterface(f, true)) claimed.add(f);
            }
            if (ac == null || !c.claimInterface(ac, true)) { out.append("the audio control interface could not be taken\n"); ac = null; return out.toString(); }
            for (int u = 0; u < units.size(); u++)
            {
                int id = units.get(u)[0], channels = units.get(u)[1];
                byte[] ctl = controls.get(u);
                boolean masterVolume = channels > 0 && (ctl[0] & 0x02) != 0;
                for (int ch = 0; ch < channels; ch++)
                {
                    boolean vol = (ctl[ch] & 0x02) != 0, agc = (ctl[ch] & 0x40) != 0;
                    if (ch > 0 && vol && !masterVolume)
                    {
                        // an output unit: a volume for each channel
                        int hi = getControl(c, 0x83, 2, ch, id, acIface, 2);
                        boolean ok = hi != Integer.MIN_VALUE && setControl(c, 2, ch, id, acIface, 2, hi & 0xffff);
                        out.append("unit ").append(id).append(" channel ").append(ch).append(" volume ").append(db(getControl(c, 0x81, 2, ch, id, acIface, 2)))
                           .append(ok ? "" : " (not set)").append("\n");
                    }
                    if (ch == 0 && agc)
                    {
                        // the input unit: the automatic gain off, the volume at 0 dB
                        boolean ok = setControl(c, 7, 0, id, acIface, 1, 0);
                        out.append("unit ").append(id).append(" automatic gain ").append(getControl(c, 0x81, 7, 0, id, acIface, 1) == 0 ? "off" : "on").append(ok ? "" : " (not set)").append("\n");
                        if (vol)
                        {
                            int lo = getControl(c, 0x82, 2, 0, id, acIface, 2), hi = getControl(c, 0x83, 2, 0, id, acIface, 2);
                            if (lo != Integer.MIN_VALUE && hi != Integer.MIN_VALUE) setControl(c, 2, 0, id, acIface, 2, Math.max(lo, Math.min(hi, 0)) & 0xffff);
                            out.append("unit ").append(id).append(" input volume ").append(db(getControl(c, 0x81, 2, 0, id, acIface, 2))).append("\n");
                        }
                    }
                }
            }
            out.append("card controls set\n");
            controlsSet.add(d.getDeviceId());
        }
        catch (RuntimeException e)
        {
            out.append("failed: ").append(e).append("\n");
        }
        finally
        {
            // the streaming interfaces first: the system's driver takes only the control interface and picks the others up itself
            for (UsbInterface f : claimed) { try { c.releaseInterface(f); } catch (RuntimeException ignored) { } }
            if (ac != null) { try { c.releaseInterface(ac); } catch (RuntimeException ignored) { } }
            c.close();
        }
        return out.toString();
    }

    private static int fail(String why)
    {
        lastError = why;
        Log.e(TAG, why);
        return -1;
    }

    public static synchronized String lastError()
    {
        return lastError;
    }
}
