package org.houji.xoscompat;

import android.content.BroadcastReceiver;
import android.content.ComponentName;
import android.content.Context;
import android.content.ContextWrapper;
import android.content.Intent;
import android.content.IntentFilter;
import android.net.wifi.WifiManager;
import android.os.IBinder;
import android.util.Log;
import android.widget.TextView;
import de.robv.android.xposed.IXposedHookLoadPackage;
import de.robv.android.xposed.XC_MethodHook;
import de.robv.android.xposed.XposedBridge;
import de.robv.android.xposed.callbacks.XC_LoadPackage;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.util.Collections;
import java.util.List;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;

public final class Hook implements IXposedHookLoadPackage {
    private static final String TAG = "OwlyXosCompat";
    private static final String MISHARE_PKG = "com.miui.mishare.connectivity";
    private static final String RESOLVER_PKG = "com.android.intentresolver";
    private static final Set<Class<?>> HOOKED_WIFI_RECEIVERS =
            Collections.newSetFromMap(new ConcurrentHashMap<Class<?>, Boolean>());

    private static boolean ownsRadio() {
        try {
            Object val = Class.forName("android.os.SystemProperties")
                    .getMethod("get", String.class)
                    .invoke(null, "sys.xos.exclusive");
            return "1".equals(val);
        } catch (Exception e) {
            return false;
        }
    }

    @Override
    public void handleLoadPackage(XC_LoadPackage.LoadPackageParam p) throws Throwable {
        if (RESOLVER_PKG.equals(p.packageName)) {
            hookIntentResolver(p.classLoader);
            return;
        }
        if (MISHARE_PKG.equals(p.packageName)) {
            hookMiShare(p.classLoader);
        }
    }

    private void hookIntentResolver(ClassLoader cl) {
        try {
            final Class<?> stub = Class.forName("com.android.intentresolver.ChooserActivityStubImpl", false, cl);
            final Class<?> target = Class.forName("com.android.intentresolver.chooser.TargetInfo", false, cl);
            XposedBridge.hookMethod(
                    stub.getDeclaredMethod("checkStartGalleryActivity", int.class, String.class, List.class),
                    new XC_MethodHook() {
                        @Override
                        protected void beforeHookedMethod(MethodHookParam param) throws Throwable {
                            if (!Integer.valueOf(0).equals(param.args[0]) || !MISHARE_PKG.equals(param.args[1])) {
                                return;
                            }
                            boolean fromGrid = false;
                            for (StackTraceElement frame : Thread.currentThread().getStackTrace()) {
                                if ("com.android.intentresolver.adapter.MiuiChooserGridAdapter".equals(frame.getClassName())
                                        && "startSelected".equals(frame.getMethodName())) {
                                    fromGrid = true;
                                    break;
                                }
                            }
                            if (!fromGrid) {
                                return;
                            }
                            Object selected = stub.getField("mTargetInfo").get(param.thisObject);
                            if (selected == null) {
                                return;
                            }
                            ComponentName component = (ComponentName) target
                                    .getMethod("getResolvedComponentName")
                                    .invoke(selected);
                            if (component != null
                                    && MISHARE_PKG.equals(component.getPackageName())
                                    && "com.xiaomi.sharop.AirDropShareTrampolineActivity".equals(component.getClassName())) {
                                param.args[0] = 2;
                                Log.i(TAG, "Gallery AirDrop target: dispatch via standard activity with URI grant preserved");
                            }
                        }
                    });
            Log.i(TAG, "Loaded: scoped gallery AirDrop dispatch compatibility");
        } catch (Throwable t) {
            Log.w(TAG, "Failed to hook MiIntentResolver ChooserActivityStubImpl", t);
        }
    }

    private static void hookWifiReceiverClass(Class<?> cls) {
        if (cls == null || !HOOKED_WIFI_RECEIVERS.add(cls)) {
            return;
        }
        Class<?> cur = cls;
        while (cur != null && cur != BroadcastReceiver.class && cur != Object.class) {
            try {
                final Method onReceive = cur.getDeclaredMethod("onReceive", Context.class, Intent.class);
                final String clsName = cls.getName();
                XposedBridge.hookMethod(onReceive, new XC_MethodHook() {
                    @Override
                    protected void beforeHookedMethod(MethodHookParam param) {
                        Intent intent = (Intent) param.args[1];
                        if (intent != null
                                && WifiManager.WIFI_STATE_CHANGED_ACTION.equals(intent.getAction())
                                && ownsRadio()) {
                            Log.i(TAG, "Ignore bridge-owned WIFI_STATE_CHANGED: " + clsName);
                            param.setResult(null);
                        }
                    }
                });
                Log.i(TAG, "Dynamically hooked WIFI_STATE_CHANGED receiver: " + clsName);
                return;
            } catch (NoSuchMethodException ignored) {
                cur = cur.getSuperclass();
            } catch (Throwable t) {
                Log.w(TAG, "Failed to hook WIFI_STATE_CHANGED receiver " + cls.getName(), t);
                return;
            }
        }
    }

    private static void hookRegisterReceiver(Class<?> targetCls) {
        XC_MethodHook callback = new XC_MethodHook() {
            @Override
            protected void beforeHookedMethod(MethodHookParam param) {
                if (param.args == null) {
                    return;
                }
                BroadcastReceiver receiver = null;
                IntentFilter filter = null;
                for (Object arg : param.args) {
                    if (receiver == null && arg instanceof BroadcastReceiver) {
                        receiver = (BroadcastReceiver) arg;
                    } else if (filter == null && arg instanceof IntentFilter) {
                        filter = (IntentFilter) arg;
                    }
                }
                if (receiver != null && filter != null
                        && filter.hasAction(WifiManager.WIFI_STATE_CHANGED_ACTION)) {
                    hookWifiReceiverClass(receiver.getClass());
                }
            }
        };
        for (Method m : targetCls.getDeclaredMethods()) {
            if ("registerReceiver".equals(m.getName()) && !Modifier.isAbstract(m.getModifiers())) {
                try {
                    XposedBridge.hookMethod(m, callback);
                } catch (Throwable t) {
                    Log.w(TAG, "Failed to hook " + targetCls.getName() + "." + m.getName(), t);
                }
            }
        }
    }

    private void hookMiShare(ClassLoader cl) throws Throwable {
        XposedBridge.hookMethod(
                WifiManager.class.getDeclaredMethod("getWifiState"),
                new XC_MethodHook() {
                    @Override
                    protected void beforeHookedMethod(MethodHookParam param) {
                        if (ownsRadio()) {
                            param.setResult(WifiManager.WIFI_STATE_ENABLED);
                        }
                    }
                });

        XposedBridge.hookMethod(
                WifiManager.class.getDeclaredMethod("isWifiEnabled"),
                new XC_MethodHook() {
                    @Override
                    protected void beforeHookedMethod(MethodHookParam param) {
                        if (ownsRadio()) {
                            param.setResult(true);
                        }
                    }
                });

        XposedBridge.hookMethod(
                WifiManager.class.getDeclaredMethod("setWifiEnabled", boolean.class),
                new XC_MethodHook() {
                    @Override
                    protected void beforeHookedMethod(MethodHookParam param) {
                        if (ownsRadio() && Boolean.TRUE.equals(param.args[0])) {
                            Log.i(TAG, "Suppress WifiManager.setWifiEnabled(true) while bridge owns radio");
                            param.setResult(true);
                        }
                    }
                });

        // Allow AirDrop availability check when our AIDL XosBridge is live
        // (replaces /proc/sys/net/wonder/wonder_enable check on stock MIShare 5.4.x).
        try {
            Method wonderCheck = Class.forName("com.miui.mishare.connectivity.c", false, cl).getDeclaredMethod("e");
            if (Modifier.isStatic(wonderCheck.getModifiers()) && wonderCheck.getReturnType() == boolean.class) {
                XposedBridge.hookMethod(wonderCheck, new XC_MethodHook() {
                    @Override
                    protected void beforeHookedMethod(MethodHookParam param) {
                        try {
                            IBinder bridge = (IBinder) Class.forName("android.os.ServiceManager")
                                    .getMethod("checkService", String.class)
                                    .invoke(null, "com.domestic.xoscomm.IDomesticXOsComm/default");
                            if (bridge != null && bridge.pingBinder()) {
                                param.setResult(true);
                            }
                        } catch (Exception e) {
                            Log.w(TAG, "Bridge availability check failed", e);
                        }
                    }
                });
            } else {
                Log.w(TAG, "Unexpected signature for com.miui.mishare.connectivity.c.e(); skipping");
            }
        } catch (Throwable t) {
            Log.w(TAG, "Failed to hook com.miui.mishare.connectivity.c.e()", t);
        }

        // Obfuscation-resilient interception: dynamically hook any BroadcastReceiver
        // registered for WIFI_STATE_CHANGED_ACTION in MIShare instead of hardcoding R8 names.
        try {
            hookRegisterReceiver(Class.forName("android.app.ContextImpl"));
        } catch (Throwable t) {
            Log.w(TAG, "Failed to hook ContextImpl.registerReceiver", t);
        }
        hookRegisterReceiver(ContextWrapper.class);

        XposedBridge.hookMethod(
                TextView.class.getDeclaredMethod("setText", CharSequence.class, TextView.BufferType.class),
                new XC_MethodHook() {
                    @Override
                    protected void beforeHookedMethod(MethodHookParam param) {
                        if (param.args[0] != null) {
                            String s = param.args[0].toString();
                            if (s.contains("在等待接收或向Apple设备发送文件时") && s.contains("5 GHz")) {
                                param.args[0] = "与Apple设备互传期间将暂时断开当前 WLAN，结束后自动重连。";
                            }
                        }
                    }
                });
        Log.i(TAG, "Loaded: scoped MiShare anti-obfuscation bridge-owned Wi-Fi compatibility");
    }
}
