package io.github.jbdubbs.qsstv_experimental;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.media.AudioAttributes;
import android.media.AudioDeviceInfo;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.net.Uri;
import android.os.Build;
import android.provider.Settings;
import android.util.Log;

import java.util.ArrayList;
import java.util.List;

/**
 * What the Android audio manager knows and Qt does not tell: the devices with their product names, the media volume, audio
 * focus while transmitting, and the two permission screens. Called from src/android/androidaudio.cpp through QJniObject.
 */
public class AudioHelper
{
    private static final String TAG = "qsstv-audio";
    private static AudioFocusRequest focusRequest;

    private static String typeName(int type)
    {
        switch (type)
        {
        case AudioDeviceInfo.TYPE_BUILTIN_EARPIECE: return "Phone earpiece";
        case AudioDeviceInfo.TYPE_BUILTIN_SPEAKER: return "Phone speaker";
        case AudioDeviceInfo.TYPE_BUILTIN_MIC: return "Phone microphone";
        case AudioDeviceInfo.TYPE_WIRED_HEADSET: return "Wired headset";
        case AudioDeviceInfo.TYPE_WIRED_HEADPHONES: return "Wired headphones";
        case AudioDeviceInfo.TYPE_LINE_ANALOG:
        case AudioDeviceInfo.TYPE_LINE_DIGITAL: return "Line";
        case AudioDeviceInfo.TYPE_USB_DEVICE: return "USB audio";
        case AudioDeviceInfo.TYPE_USB_HEADSET: return "USB headset";
        case AudioDeviceInfo.TYPE_USB_ACCESSORY: return "USB accessory";
        case AudioDeviceInfo.TYPE_BLUETOOTH_SCO: return "Bluetooth calls (narrowband)";
        case AudioDeviceInfo.TYPE_BLUETOOTH_A2DP: return "Bluetooth";
        case AudioDeviceInfo.TYPE_HDMI: return "HDMI";
        case AudioDeviceInfo.TYPE_DOCK: return "Dock";
        case AudioDeviceInfo.TYPE_REMOTE_SUBMIX: return "Remote submix";
        case AudioDeviceInfo.TYPE_TELEPHONY: return "Telephony";
        default: return "Audio device " + type;
        }
    }

    /**
     * The audio inputs or outputs now present, one string per device: id, type, name shown to the user, a flag that is 1 for a
     * device that is part of the phone itself, tab separated. The name is the kind of device, plus the product name where
     * that tells devices of the same kind apart (USB and Bluetooth): "USB audio: Digirig Mobile". Two of the same name get a
     * number, so a saved choice finds the same device again after it is plugged in anew (its id changes). A fifth field says
     * what the device offers (channel counts, sample rates, encodings; empty lists mean any), for the log of a problem with
     * a USB device (#239).
     */
    public static String[] listDevices(Context context, boolean inputs)
    {
        AudioManager am = (AudioManager) context.getSystemService(Context.AUDIO_SERVICE);
        AudioDeviceInfo[] devices = am.getDevices(inputs ? AudioManager.GET_DEVICES_INPUTS : AudioManager.GET_DEVICES_OUTPUTS);
        List<String> result = new ArrayList<>();
        List<String> names = new ArrayList<>();
        for (AudioDeviceInfo d : devices)
        {
            int type = d.getType();
            boolean builtIn = type == AudioDeviceInfo.TYPE_BUILTIN_EARPIECE || type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER
                    || type == AudioDeviceInfo.TYPE_BUILTIN_MIC || (Build.VERSION.SDK_INT >= 30 && type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER_SAFE);
            String name = typeName(type);
            CharSequence product = d.getProductName();
            if (!builtIn && product != null && product.length() > 0) name += ": " + product;
            String unique = name;
            for (int n = 2; names.contains(unique); n++) unique = name + " (" + n + ")";
            names.add(unique);
            String offers = "channels " + join(d.getChannelCounts()) + ", rates " + join(d.getSampleRates()) + ", encodings " + join(d.getEncodings());
            result.add(d.getId() + "\t" + type + "\t" + unique + "\t" + (builtIn ? "1" : "0") + "\t" + offers);
        }
        return result.toArray(new String[0]);
    }

    private static String join(int[] values)
    {
        StringBuilder sb = new StringBuilder("[");
        for (int i = 0; i < values.length; i++) sb.append(i > 0 ? "," : "").append(values[i]);
        return sb.append("]").toString();
    }

    /** The media volume, 0 to 100 */
    public static int musicVolumePercent(Context context)
    {
        AudioManager am = (AudioManager) context.getSystemService(Context.AUDIO_SERVICE);
        int max = am.getStreamMaxVolume(AudioManager.STREAM_MUSIC);
        return max > 0 ? Math.round(100f * am.getStreamVolume(AudioManager.STREAM_MUSIC) / max) : 0;
    }

    /**
     * The id of the output the volume keys change: where Android sends music (the keys, getStreamVolume and setStreamVolume all act on the
     * device the system picks for media, not on the one a program asks its own stream to use), 0 when that cannot be told. The protected
     * loudspeaker is the loudspeaker for the user. Before Android 13 there is no call for it, and the order the system prefers is used:
     * wired headset and headphones, Bluetooth, USB, the loudspeaker.
     */
    public static int volumeKeysDeviceId(Context context)
    {
        AudioManager am = (AudioManager) context.getSystemService(Context.AUDIO_SERVICE);
        AudioDeviceInfo[] all = am.getDevices(AudioManager.GET_DEVICES_OUTPUTS);
        AudioDeviceInfo found = null;
        if (Build.VERSION.SDK_INT >= 33)
        {
            try
            {
                AudioAttributes attributes = new AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_MEDIA)
                        .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                        .build();
                List<AudioDeviceInfo> devices = am.getAudioDevicesForAttributes(attributes);
                if (devices != null && !devices.isEmpty()) found = devices.get(0);
            }
            catch (RuntimeException | LinkageError e)
            {
                Log.w(TAG, "devices for media: " + e);
            }
        }
        if (found == null)
        {
            int best = 0;
            for (AudioDeviceInfo d : all)
            {
                int rank = outputRank(d.getType());
                if (rank > best) {best = rank; found = d;}
            }
        }
        if (found == null) return 0;
        if (Build.VERSION.SDK_INT >= 30 && found.getType() == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER_SAFE)
            for (AudioDeviceInfo d : all)
                if (d.getType() == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER) return d.getId();
        return found.getId();
    }

    /** How much the system prefers an output for music: 0 for one that is never chosen on its own (the earpiece) */
    private static int outputRank(int type)
    {
        switch (type)
        {
        case AudioDeviceInfo.TYPE_WIRED_HEADSET:
        case AudioDeviceInfo.TYPE_WIRED_HEADPHONES:
        case AudioDeviceInfo.TYPE_USB_HEADSET:
        case AudioDeviceInfo.TYPE_LINE_ANALOG:
        case AudioDeviceInfo.TYPE_LINE_DIGITAL: return 5;
        case AudioDeviceInfo.TYPE_BLUETOOTH_A2DP:
        case 26:   // TYPE_BLE_HEADSET
        case 27: return 4;   // TYPE_BLE_SPEAKER
        case AudioDeviceInfo.TYPE_USB_DEVICE:
        case AudioDeviceInfo.TYPE_USB_ACCESSORY: return 3;
        case AudioDeviceInfo.TYPE_BUILTIN_SPEAKER: return 1;
        default: return 0;
        }
    }

    /**
     * Name the media volume as the one the volume keys change while this window is in front. Without it the keys change the
     * stream that is playing, and when nothing is playing the ringer: the speaker is only open during a transmission, so before
     * a picture starts (and between two) the keys moved the ringer, the screen showed a volume bar all the same, and the picture
     * then sounded at the media volume that nobody had touched.
     */
    public static void volumeKeysChangeMedia(Context context)
    {
        if (!(context instanceof Activity)) return;
        final Activity activity = (Activity) context;
        activity.runOnUiThread(() -> activity.setVolumeControlStream(AudioManager.STREAM_MUSIC));
    }

    /** The screen stays on (true) or may go off again (false): while a picture is sent the phone must not sleep next to the radio */
    public static void keepScreenOn(Context context, final boolean on)
    {
        if (!(context instanceof Activity)) return;
        final Activity activity = (Activity) context;
        activity.runOnUiThread(() -> {
            if (on) activity.getWindow().addFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            else activity.getWindow().clearFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        });
    }

    /** The icons of the status bar and the navigation bar: dark ones (true) for a light screen, light ones (false) for a dark one, as a picture on black needs */
    @SuppressWarnings("deprecation")
    public static void darkSystemBarIcons(Context context, final boolean dark)
    {
        if (!(context instanceof Activity)) return;
        final Activity activity = (Activity) context;
        activity.runOnUiThread(() -> {
            if (Build.VERSION.SDK_INT >= 30)
            {
                android.view.WindowInsetsController c = activity.getWindow().getInsetsController();
                if (c == null) return;
                int mask = android.view.WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS | android.view.WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
                c.setSystemBarsAppearance(dark ? mask : 0, mask);
            }
            else
            {
                android.view.View decor = activity.getWindow().getDecorView();
                int f = decor.getSystemUiVisibility();
                int light = android.view.View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR | android.view.View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR;
                decor.setSystemUiVisibility(dark ? (f | light) : (f & ~light));
            }
        });
    }

    /** The system's "Remove animations" (Settings > Accessibility): the animator duration scale is 0 */
    public static boolean animationsRemoved(Context context)
    {
        try
        {
            return Settings.Global.getFloat(context.getContentResolver(), Settings.Global.ANIMATOR_DURATION_SCALE, 1f) == 0f;
        }
        catch (Exception e)
        {
            return false;
        }
    }

    /** A short vibration of the screen's own kind: 0 a tick (a choice was made), 1 a confirmation (it started, it was saved), 2 a refusal */
    public static void haptic(Context context, final int kind)
    {
        if (!(context instanceof Activity)) return;
        final Activity activity = (Activity) context;
        activity.runOnUiThread(() -> {
            int what = android.view.HapticFeedbackConstants.CLOCK_TICK;
            if (android.os.Build.VERSION.SDK_INT >= 30)
            {
                if (kind == 1) what = android.view.HapticFeedbackConstants.CONFIRM;
                else if (kind == 2) what = android.view.HapticFeedbackConstants.REJECT;
            }
            else if (kind != 0) what = android.view.HapticFeedbackConstants.LONG_PRESS;
            activity.getWindow().getDecorView().performHapticFeedback(what);
        });
    }

    /** For the log: the volumes as the system holds them, "media 7/15, ring 4/7" */
    public static String volumeSummary(Context context)
    {
        AudioManager am = (AudioManager) context.getSystemService(Context.AUDIO_SERVICE);
        return "media " + am.getStreamVolume(AudioManager.STREAM_MUSIC) + "/" + am.getStreamMaxVolume(AudioManager.STREAM_MUSIC)
                + ", ring " + am.getStreamVolume(AudioManager.STREAM_RING) + "/" + am.getStreamMaxVolume(AudioManager.STREAM_RING);
    }

    public static void setMusicVolumePercent(Context context, int percent)
    {
        AudioManager am = (AudioManager) context.getSystemService(Context.AUDIO_SERVICE);
        int max = am.getStreamMaxVolume(AudioManager.STREAM_MUSIC);
        am.setStreamVolume(AudioManager.STREAM_MUSIC, Math.round(max * Math.max(0, Math.min(100, percent)) / 100f), 0);
    }

    /**
     * Ask the other apps to stop playing while a transmission is on the speaker: music pauses, and a notification does not
     * sound over the picture. Nothing is asked for while receiving.
     */
    public static synchronized void requestTransmitFocus(Context context)
    {
        AudioManager am = (AudioManager) context.getSystemService(Context.AUDIO_SERVICE);
        if (focusRequest == null)
        {
            AudioAttributes attributes = new AudioAttributes.Builder()
                    .setUsage(AudioAttributes.USAGE_MEDIA)
                    .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                    .build();
            focusRequest = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT_EXCLUSIVE)
                    .setAudioAttributes(attributes)
                    .setWillPauseWhenDucked(false)
                    .setOnAudioFocusChangeListener(change -> Log.i(TAG, "audio focus change " + change))
                    .build();
        }
        int r = am.requestAudioFocus(focusRequest);
        Log.i(TAG, "transmit audio focus " + (r == AudioManager.AUDIOFOCUS_REQUEST_GRANTED ? "granted" : "refused (" + r + ")"));
    }

    public static synchronized void abandonTransmitFocus(Context context)
    {
        if (focusRequest == null) return;
        AudioManager am = (AudioManager) context.getSystemService(Context.AUDIO_SERVICE);
        am.abandonAudioFocusRequest(focusRequest);
    }

    /** Android 13 and later: without this the foreground service runs, but its notification is not shown */
    public static void requestNotificationPermission(Context context)
    {
        if (Build.VERSION.SDK_INT < 33 || !(context instanceof Activity)) return;
        Activity activity = (Activity) context;
        if (activity.checkSelfPermission("android.permission.POST_NOTIFICATIONS") == android.content.pm.PackageManager.PERMISSION_GRANTED) return;
        activity.requestPermissions(new String[]{"android.permission.POST_NOTIFICATIONS"}, 4711);
    }

    /** The system's screen for this app, where a permission that was refused can be given again */
    public static void openAppSettings(Context context)
    {
        Intent intent = new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", context.getPackageName(), null));
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        context.startActivity(intent);
    }
}
