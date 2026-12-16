// Pegasus Frontend
// Copyright (C) 2017-2021  Mátyás Mustoha
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program. If not, see <http://www.gnu.org/licenses/>.


package org.ponia.PoniaEmu;

import android.app.ActivityManager;
import android.content.Context;
import android.app.Activity;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.UriPermission;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.content.res.Resources;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.Drawable;
import android.net.Uri;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Environment;
import android.os.storage.StorageManager;
import android.os.storage.StorageVolume;
import android.provider.Settings;
import androidx.core.content.FileProvider;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.LinkedList;
import java.util.List;


public class MainActivity extends org.qtproject.qt.android.bindings.QtActivity {
    private static Activity m_self;
    private static PackageManager m_pm;
    private static int m_icon_density;


    private static boolean m_sdl_ready = false;
    private static Context m_app_context;
    private org.libsdl.app.HIDDeviceManager m_hid_manager;

    // The app sometimes drops back to the Android home screen on its own, and Android does not record who ended the
    // Activity: the exit info only says the process was killed after the task was already empty. Every finish() leaves
    // its caller behind as a stack trace, so the next occurrence in logcat says what did it.
    @Override
    public void finish() {
        if (!isFinishing())
            android.util.Log.w("PoniaEmu", "MainActivity.finish()", new Throwable());
        super.finish();
    }

    // C++ "quit": QCoreApplication::quit() only ends the Qt event loop, the window stays in the foreground.
    // Here the Activity is finished (and removed from the recent tasks), so Android goes back to the home screen; the process ends together with the Activity.
    public static void quitApp() {
        final Activity a = m_self;
        if (a == null)
            return;
        android.util.Log.i("PoniaEmu", "quitApp(): closing on request");
        a.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                a.finishAndRemoveTask();
                // Qt does not end the process by itself after quit(); a stale process would show an empty
                // window the next time the app starts, so end it shortly after the activity is gone.
                new android.os.Handler(android.os.Looper.getMainLooper()).postDelayed(new Runnable() {
                    @Override
                    public void run() {
                        android.os.Process.killProcess(android.os.Process.myPid());
                    }
                }, 400);
            }
        });
    }

    // Qt puts plain white frames on the screen for about a second after its window is up, before any of the QML exists,
    // and that is the white flash at every start (the system splash screen in front of it is dark, so the screen went
    // white, then black, then into the frontend). The platform API that keeps the system splash screen on screen longer
    // is not available to apps, so the Qt surface is kept invisible instead, behind a plain dark view, until the
    // frontend reports its first frame (frontendReady).
    private static final long COVER_MAX_MS = 10000;
    private static volatile android.view.SurfaceView m_surface;
    private static volatile android.view.View m_cover;

    // Called from the frontend (FrontendLayer) once its first frame has been swapped in
    public static void frontendReady() {
        final android.view.SurfaceView surface = m_surface;
        final android.view.View cover = m_cover;
        if (surface == null && cover == null)
            return;

        new android.os.Handler(android.os.Looper.getMainLooper()).post(new Runnable() {
            @Override
            public void run() {
                if (surface != null)
                    surface.setAlpha(1f);
                if (cover != null && cover.getParent() instanceof android.view.ViewGroup)
                    ((android.view.ViewGroup) cover.getParent()).removeView(cover);
                m_cover = null;
            }
        });
    }

    private static android.view.SurfaceView findSurfaceView(android.view.View view) {
        if (view instanceof android.view.SurfaceView)
            return (android.view.SurfaceView) view;
        if (view instanceof android.view.ViewGroup) {
            final android.view.ViewGroup group = (android.view.ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); i++) {
                final android.view.SurfaceView found = findSurfaceView(group.getChildAt(i));
                if (found != null)
                    return found;
            }
        }
        return null;
    }

    private void hideFrontendUntilReady() {
        final android.view.View decor = getWindow().getDecorView();
        decor.post(new Runnable() {
            @Override
            public void run() {
                try {
                    m_surface = findSurfaceView(decor);
                    if (m_surface != null)
                        m_surface.setAlpha(0f);

                    if (decor instanceof android.view.ViewGroup) {
                        final android.view.View cover = new android.view.View(MainActivity.this);
                        cover.setBackgroundColor(0xFF1C1B20);
                        cover.setFocusable(false);
                        cover.setClickable(false);
                        ((android.view.ViewGroup) decor).addView(cover, new android.view.ViewGroup.LayoutParams(
                                android.view.ViewGroup.LayoutParams.MATCH_PARENT,
                                android.view.ViewGroup.LayoutParams.MATCH_PARENT));
                        m_cover = cover;

                        // Should the frontend never report a frame, the cover still goes away
                        cover.postDelayed(new Runnable() {
                            @Override
                            public void run() {
                                frontendReady();
                            }
                        }, COVER_MAX_MS);
                    }
                } catch (Throwable t) {
                    android.util.Log.w("PoniaEmu", "startup cover failed: " + t);
                }
            }
        });
    }

    @Override
    public void onCreate(android.os.Bundle savedInstanceState) {
        m_app_context = getApplicationContext();
        // The Java side of SDL must be ready before Qt's native threads start (gamepads rely on SDL)
        try {
            System.loadLibrary("SDL2");
            org.libsdl.app.SDL.setupJNI();
            org.libsdl.app.SDL.initialize();
            // SDL's HIDAPI layer needs its callback registered first, otherwise SDL_hid_init crashes with a null pointer
            m_hid_manager = org.libsdl.app.HIDDeviceManager.acquire(this);
            m_sdl_ready = true;
        } catch (Throwable t) {
            android.util.Log.w("PoniaEmu", "SDL init failed: " + t);
        }
        super.onCreate(savedInstanceState);
        hideFrontendUntilReady();
        if (m_sdl_ready)
            org.libsdl.app.SDL.setContext(this);
    }

    @Override
    protected void onDestroy() {
        final boolean closing = isFinishing();
        if (m_hid_manager != null) {
            org.libsdl.app.HIDDeviceManager.release(m_hid_manager);
            m_hid_manager = null;
        }
        super.onDestroy();
        // The user chose "Exit": end the process too, so that the next start is clean
        if (closing)
            android.os.Process.killProcess(android.os.Process.myPid());
    }

    // Only real gamepads/joysticks are handed to SDL; SDL also treats a remote control (which only has a D-pad source) as a joystick,
    // and if SDL swallows its keys, Qt never receives them and the interface cannot be operated
    private static boolean isRealGamepad(int deviceId) {
        android.view.InputDevice dev = android.view.InputDevice.getDevice(deviceId);
        if (dev == null)
            return false;
        final int src = dev.getSources();
        return (src & android.view.InputDevice.SOURCE_GAMEPAD) == android.view.InputDevice.SOURCE_GAMEPAD
            || (src & android.view.InputDevice.SOURCE_JOYSTICK) == android.view.InputDevice.SOURCE_JOYSTICK;
    }

    @Override
    public boolean dispatchKeyEvent(android.view.KeyEvent event) {
        if (m_sdl_ready) {
            final int id = event.getDeviceId();
            final boolean is_joy = isRealGamepad(id) && org.libsdl.app.SDLControllerManager.isDeviceSDLJoystick(id);
            if (is_joy) {
                final int code = event.getKeyCode();
                int r = -99;
                if (event.getAction() == android.view.KeyEvent.ACTION_DOWN)
                    r = org.libsdl.app.SDLControllerManager.onNativePadDown(id, code);
                else if (event.getAction() == android.view.KeyEvent.ACTION_UP)
                    r = org.libsdl.app.SDLControllerManager.onNativePadUp(id, code);
                if (r == 0)
                    return true;
            }
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    public boolean dispatchGenericMotionEvent(android.view.MotionEvent event) {
        if (m_sdl_ready
            && isRealGamepad(event.getDeviceId())
            && (event.getSource() & android.view.InputDevice.SOURCE_JOYSTICK) != 0
            && event.getAction() == android.view.MotionEvent.ACTION_MOVE
            && org.libsdl.app.SDLControllerManager.handleJoystickMotionEvent(event))
            return true;
        return super.dispatchGenericMotionEvent(event);
    }

    @Override
    protected void onStart() {
        super.onStart();
        m_self = this;
        m_pm = getPackageManager();

        ActivityManager am = (ActivityManager) getSystemService(Context.ACTIVITY_SERVICE);
        m_icon_density = am.getLauncherLargeIconDensity();
    }


    // Qt 6.4 on Android: destroying a QML item that holds a QMediaPlayer (for example the video/music of a Grid theme) hangs forever in ~QAndroidMediaPlayer,
    // so the UI is not destroyed when the theme is switched; the whole app is restarted instead.
    //   Android 9 and older: an alarm opens the app again 0.3 s after this process ended.
    //   Android 10 and newer: an app in the background may not open an activity, so the alarm is not reliable (Android 12+
    //   even refuses to create it without a mutability flag). RestartActivity, in its own process, is opened while this app
    //   is still in front; it waits for this process to end and opens MainActivity again. The alarm is its fallback.
    public static void restartApp() {
        final Context c = m_app_context;
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            try {
                final Intent r = new Intent(c, RestartActivity.class);
                r.putExtra(RestartActivity.EXTRA_PID, android.os.Process.myPid());
                r.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                c.startActivity(r);
                android.os.Process.killProcess(android.os.Process.myPid());
                return;
            } catch (Exception e) {
                android.util.Log.w("PoniaEmu", "restartApp: RestartActivity failed: " + e);
            }
        }
        try {
            final Intent i = c.getPackageManager().getLaunchIntentForPackage(c.getPackageName());
            i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
            final int flags = android.app.PendingIntent.FLAG_CANCEL_CURRENT
                | (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M ? android.app.PendingIntent.FLAG_IMMUTABLE : 0);
            final android.app.PendingIntent pi = android.app.PendingIntent.getActivity(c, 0, i, flags);
            final android.app.AlarmManager am = (android.app.AlarmManager) c.getSystemService(Context.ALARM_SERVICE);
            am.set(android.app.AlarmManager.RTC, System.currentTimeMillis() + 300, pi);
        } catch (Exception e) {
            android.util.Log.w("PoniaEmu", "restartApp: alarm failed: " + e);
        }
        android.os.Process.killProcess(android.os.Process.myPid());
    }

    // Unpack assets/themes/<name>/ of the APK to destThemesDir/<name>/ (skipped when the marker content equals version)
    public static void installBundledThemes(String destThemesDir, String versionIn) {
        String version = versionIn;
        try {
            android.content.res.AssetManager am = m_app_context.getAssets();
            String[] names = am.list("themes");
            if (names == null)
                return;
            // The marker also contains the update time of the APK: reinstalling the same git version (with changed theme content) unpacks again
            try {
                version = version + "-" + m_app_context.getPackageManager()
                    .getPackageInfo(m_app_context.getPackageName(), 0).lastUpdateTime;
            } catch (Exception ignored) {
            }
            for (String name : names) {
                File dest = new File(destThemesDir, name);
                File marker = new File(dest, ".ponia_bundled");
                if (marker.exists() && version.equals(new String(java.nio.file.Files.readAllBytes(marker.toPath()), "UTF-8").trim()))
                    continue;
                deleteRecursive(dest);
                copyAssetDir(am, "themes/" + name, dest);
                java.io.FileOutputStream out = new java.io.FileOutputStream(marker);
                out.write(version.getBytes("UTF-8"));
                out.close();
            }
        } catch (Exception e) {
            android.util.Log.w("PoniaEmu", "installBundledThemes failed: " + e);
        }
    }

    private static void deleteRecursive(File f) {
        File[] children = f.listFiles();
        if (children != null)
            for (File c : children)
                deleteRecursive(c);
        f.delete();
    }

    private static void copyAssetDir(android.content.res.AssetManager am, String assetPath, File dest) throws java.io.IOException {
        String[] children = am.list(assetPath);
        if (children != null && children.length > 0) {
            dest.mkdirs();
            for (String c : children)
                copyAssetDir(am, assetPath + "/" + c, new File(dest, c));
            return;
        }
        dest.getParentFile().mkdirs();
        java.io.InputStream in = am.open(assetPath);
        java.io.FileOutputStream out = new java.io.FileOutputStream(dest);
        byte[] buf = new byte[65536];
        int n;
        while ((n = in.read(buf)) > 0)
            out.write(buf, 0, n);
        out.close();
        in.close();
    }

    public static App[] appList() {
        Intent intent = new Intent(Intent.ACTION_MAIN, null);
        intent.addCategory(Intent.CATEGORY_LAUNCHER);
        List<ResolveInfo> activities = m_pm.queryIntentActivities(intent, 0);

        App[] entries = new App[activities.size()];
        for (int i = 0; i < activities.size(); i++)
            entries[i] = new App(m_pm, activities.get(i));

        return entries;
    }


    public static byte[] appIcon(String packageName) {
        Drawable drawable = null;
        try {
            // NOTE: while there is m_pm.getApplicationInfo(), unfortunately
            //       that returns low density images for most apps
            ApplicationInfo appinfo = m_pm.getApplicationInfo(packageName, 0);
            Resources resources = m_pm.getResourcesForApplication(appinfo);
            Intent launch_intent = m_pm.getLaunchIntentForPackage(packageName);
            ResolveInfo resolveinfo = m_pm.resolveActivity(launch_intent, 0);
            // NOTE: getDrawableForDensity() has changed in API 21-22
            drawable = resources.getDrawableForDensity(resolveinfo.activityInfo.getIconResource(), m_icon_density);
        }
        catch (Exception ex) { }
        if (drawable == null)
            drawable = m_pm.getDefaultActivityIcon();

        Bitmap bitmap = drawableToBitmap(drawable);
        ByteArrayOutputStream stream = new ByteArrayOutputStream();
        bitmap.compress(Bitmap.CompressFormat.PNG, 100, stream);
        return stream.toByteArray();
    }


    private static Bitmap drawableToBitmap(Drawable drawable) {
        if (drawable instanceof BitmapDrawable) {
            // TODO: handle null
            return ((BitmapDrawable) drawable).getBitmap();
        }

        int w = Math.max(1, drawable.getIntrinsicWidth());
        int h = Math.max(1, drawable.getIntrinsicHeight());
        Bitmap bitmap = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);

        Canvas canvas = new Canvas(bitmap);
        drawable.setBounds(0, 0, canvas.getWidth(), canvas.getHeight());
        drawable.draw(canvas);
        return bitmap;
    }


    public static String primaryStoragePath() {
        final File storage = Environment.getExternalStorageDirectory();
        return storage.getAbsolutePath();
    }


    public static String[] sdcardPaths() {
        // Functions with high API level dependencies:
        // - https://developer.android.com/reference/android/os/storage/StorageManager#getStorageVolumes()
        // - https://developer.android.com/reference/android/os/storage/StorageVolume#getDirectory()

        final StorageManager storage_man = (StorageManager) m_self.getSystemService(Context.STORAGE_SERVICE);

        List<StorageVolume> storage_vols = null;
        if (Build.VERSION.SDK_INT >= 24) {
            storage_vols = storage_man.getStorageVolumes();
        }
        else {
            try {
                final Method volumelist_getter = StorageManager.class.getMethod("getVolumeList");
                final StorageVolume[] storage_vols_arr = (StorageVolume[]) volumelist_getter.invoke(storage_man);
                storage_vols = Arrays.asList(storage_vols_arr);
            } catch (IllegalAccessException e) {
                e.printStackTrace();
            } catch (InvocationTargetException e) {
                e.printStackTrace();
            } catch (NoSuchMethodException e) {
                e.printStackTrace();
            }
        }

        List<File> mount_points = new ArrayList<File>();
        if (Build.VERSION.SDK_INT >= 30) {
            for (StorageVolume sv : storage_vols)
                mount_points.add(sv.getDirectory());
        }
        else {
            try {
                final Method dir_getter = StorageVolume.class.getMethod("getPathFile");
                for (StorageVolume sv : storage_vols) {
                    final File mount_point = (File) dir_getter.invoke(sv);
                    mount_points.add(mount_point);
                }
            } catch (IllegalAccessException e) {
                e.printStackTrace();
            } catch (InvocationTargetException e) {
                e.printStackTrace();
            } catch (NoSuchMethodException e) {
                e.printStackTrace();
            }
        }

        List<String> paths = new ArrayList<String>();
        for (File mp : mount_points) {
            if (mp != null)
                paths.add(mp.getAbsolutePath());
        }
        paths.add("/"); // Always add the root
        return paths.toArray(new String[paths.size()]);
    }


    public static String[] grantedPaths() {
        List<String> paths = new ArrayList();
        for (UriPermission uriperm : m_self.getContentResolver().getPersistedUriPermissions()) {
            final Uri uri = uriperm.getUri();
            paths.add(uri.getPath());
        }
        return paths.toArray(new String[paths.size()]);
    }


    public static void rememberGrantedPath(Uri uri) {
        m_self
            .getContentResolver()
            .takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
    }


    public static boolean getAllStorageAccess() {
        if (Build.VERSION.SDK_INT < 30)
            return true;

        if (Environment.isExternalStorageManager())
            return true;

        Intent intent = new Intent();
        intent.setAction(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION);
        intent.setData(Uri.parse("package:" + m_self.getPackageName()));
        m_self.startActivity(intent);
        return false;
    }

    public static BatteryInfo queryBattery() {
        final IntentFilter ifilter = new IntentFilter(Intent.ACTION_BATTERY_CHANGED);
        final Intent batIntent = m_self.registerReceiver(null, ifilter);

        final int batStatus = batIntent.getIntExtra(BatteryManager.EXTRA_STATUS, -1);
        if (batStatus == BatteryManager.BATTERY_STATUS_UNKNOWN)
            return null;

        final boolean hasBattery = batIntent.getBooleanExtra(BatteryManager.EXTRA_PRESENT, true);
        final boolean batPlugged = batIntent.getIntExtra(BatteryManager.EXTRA_PLUGGED, -1) > 0;
        final boolean batCharged = batStatus == BatteryManager.BATTERY_STATUS_FULL;

        final int batLevel = batIntent.getIntExtra(BatteryManager.EXTRA_LEVEL, -1);
        final int batScale = batIntent.getIntExtra(BatteryManager.EXTRA_SCALE, -1);
        final float batPercent = (batLevel >= 0 && batScale > 0)
            ? batLevel / (float) batScale
            : Float.NaN;

        return new BatteryInfo(hasBattery, batPlugged, batCharged, batPercent);
    }

    public static String launchAmCommand(String[] args_arr) {
        final LinkedList<String> args = new LinkedList(Arrays.asList(args_arr));
        if (args.isEmpty())
            return "No arguments provided to 'am'";

        final String am_command = args.pop().toLowerCase();
        if (!am_command.equals("start"))
            return "For 'am', only the 'start' command is supported at the moment, '" + am_command + "' is not";

        try {
            Intent intent = IntentHelper.parseIntentCommand(args);
            intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            m_self.startActivity(intent);
        }
        catch (Exception e) {
            return e.toString() + ": " + e.getMessage();
        }

        return null;
    }

    // Built-in Libretro player: open PlayerActivity (separate process) with poniaplay-style arguments.
    public static String launchPlayer(String[] args) {
        try {
            Intent intent = new Intent(m_self, PlayerActivity.class);
            intent.putExtra("args", args);
            intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            m_self.startActivity(intent);
        }
        catch (Exception e) {
            return e.toString() + ": " + e.getMessage();
        }
        return null;
    }

    // ---- File download over the system TLS stack (Qt 6.4 on Android has no usable TLS backend without bundled OpenSSL) ----
    // One download at a time per Downloader; the cores and the app update each have their own, so they never mix.
    private static final class Downloader {
        private volatile String state = "idle";   // idle | running | done | error
        private volatile long done = 0, total = 0;
        private volatile String error = "";

        void start(final String url_str, final String dest_path) {
            state = "running"; done = 0; total = 0; error = "";
            new Thread(new Runnable() {
                @Override
                public void run() {
                    java.net.HttpURLConnection conn = null;
                    try {
                        conn = (java.net.HttpURLConnection) new java.net.URL(url_str).openConnection();
                        conn.setConnectTimeout(20000);
                        conn.setReadTimeout(30000);
                        conn.setInstanceFollowRedirects(true);
                        final int code = conn.getResponseCode();
                        if (code != 200)
                            throw new java.io.IOException("HTTP " + code);
                        total = conn.getContentLengthLong();
                        try (java.io.InputStream in = conn.getInputStream();
                             java.io.FileOutputStream out = new java.io.FileOutputStream(dest_path)) {
                            byte[] buf = new byte[65536];
                            int n;
                            while ((n = in.read(buf)) > 0) {
                                out.write(buf, 0, n);
                                done += n;
                            }
                        }
                        state = "done";
                    }
                    catch (Exception e) {
                        error = e.toString();
                        state = "error";
                    }
                    finally {
                        if (conn != null) conn.disconnect();
                    }
                }
            }).start();
        }

        // "state|done|total|error"
        String poll() {
            return state + "|" + done + "|" + total + "|" + error;
        }
    }
    private static final Downloader m_core_dl = new Downloader();
    private static final Downloader m_update_dl = new Downloader();

    public static void startDownload(final String url_str, final String dest_path) {
        m_core_dl.start(url_str, dest_path);
    }

    public static String pollDownload() {
        return m_core_dl.poll();
    }

    public static void startUpdateDownload(final String url_str, final String dest_path) {
        m_update_dl.start(url_str, dest_path);
    }

    public static String pollUpdateDownload() {
        return m_update_dl.poll();
    }

    // Hand a downloaded APK to the system installer. Returns an empty string when the installer was opened, otherwise the error.
    // On Android 8+ the system asks the user to allow installs from this app the first time (REQUEST_INSTALL_PACKAGES).
    public static String installApk(String path) {
        try {
            final Context c = m_app_context;
            final Uri uri = FileProvider.getUriForFile(c, "org.ponia.PoniaEmu.files", new File(path));
            final Intent i = new Intent(Intent.ACTION_VIEW);
            i.setDataAndType(uri, "application/vnd.android.package-archive");
            i.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_ACTIVITY_NEW_TASK);
            c.startActivity(i);
            return "";
        } catch (Exception e) {
            return e.toString();
        }
    }

    public static String toContentUri(String path) {
        final Uri uri = FileProvider.getUriForFile(
            m_self,
            "org.ponia.PoniaEmu.files",
            new File(path));
        return uri.toString();
    }

    // One frame of a video file, written as a JPEG of the given width to outPath. Used for the still that the game page
    // puts on the screen before the preview video itself runs. `exact` asks for the frame at that very moment instead of
    // the nearest key frame, which is what looking for the first picture of a clip needs (a clip can be black for a while
    // and its key frames are up to two seconds apart). Returns an empty string on success, otherwise the error.
    public static String grabVideoStill(String path, String outPath, int width, long timeUs, boolean exact) {
        android.media.MediaMetadataRetriever retriever = new android.media.MediaMetadataRetriever();
        Bitmap bmp = null;
        Bitmap scaled = null;
        try {
            retriever.setDataSource(path);
            bmp = retriever.getFrameAtTime(timeUs, exact
                ? android.media.MediaMetadataRetriever.OPTION_CLOSEST
                : android.media.MediaMetadataRetriever.OPTION_CLOSEST_SYNC);
            if (bmp == null)
                return "no frame";
            final int w = (width > 0 && bmp.getWidth() > width) ? width : bmp.getWidth();
            final int h = Math.max(1, bmp.getHeight() * w / Math.max(1, bmp.getWidth()));
            scaled = Bitmap.createScaledBitmap(bmp, w, h, true);
            try (java.io.FileOutputStream out = new java.io.FileOutputStream(outPath)) {
                scaled.compress(Bitmap.CompressFormat.JPEG, 82, out);
            }
            return "";
        }
        catch (Throwable t) {
            return String.valueOf(t);
        }
        finally {
            if (scaled != null && scaled != bmp)
                scaled.recycle();
            if (bmp != null)
                bmp.recycle();
            try {
                retriever.release();
            }
            catch (Throwable ignored) {
            }
        }
    }
}
