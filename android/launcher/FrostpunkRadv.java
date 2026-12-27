package com.frostpunk.staticrecomp.launcher;

import android.content.Context;
import android.os.Build;
import java.io.File;
import java.io.IOException;
import java.util.Locale;
import java.util.Map;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Mesa RADV on Samsung Xclipse, the "Vulkan (RADV)" row. This build carries no RADV driver: the row and its
 *  driver slot appear only on an Xclipse GPU and work with the package the player imports, which passes the
 *  same checks as an imported Turnip or PanVK (tools/android_launcher.py applies these rules to the shared
 *  classes; android/gpu/driver.c repeats the identity check at the start). */
final class FrostpunkRadv {
    static final String KIND = "radv";
    static final int SAMSUNG = 0x144d, AMD = 0x1002;
    private static final Pattern MIN_API = Pattern.compile("\"minApi\"\\s*:\\s*\"?(\\d{1,4})");

    private FrostpunkRadv() { }

    /** A package made for a newer Android than this device has. */
    static final class TooNew extends IOException {
        final int required;
        TooNew(int required) {
            super("the driver package needs Android API " + required);
            this.required = required;
        }
    }

    /** meta.json's minApi; 0 when the package names none. */
    static int minApi(String meta) {
        Matcher found = MIN_API.matcher(meta);
        return found.find() ? Integer.parseInt(found.group(1)) : 0;
    }

    /** VulkanDriver.unpack, before the library leaves the archive. */
    static void checkPackage(String meta, int sdk) throws TooNew {
        int required = minApi(meta);
        if (required > sdk) throw new TooNew(required);
    }

    static Spec.Mode mode(Spec spec) {
        for (Spec.Mode mode : spec.modes) if (KIND.equals(mode.kind)) return mode;
        return null;
    }

    /** Whether the system driver (its report, else the GLES renderer) names a Samsung Xclipse GPU. Unknown is no. */
    static boolean xclipse(Context context, Map<String, String> report) {
        int vendor = report == null ? 0 : Probe.vendor(report, "stock");
        return vendor != 0 ? vendor == SAMSUNG : xclipse(Gpu.get(context).renderer);
    }

    static boolean xclipse(String renderer) { return renderer.toLowerCase(Locale.ROOT).contains("xclipse"); }

    /** VK_DRIVER_ID_MESA_RADV = 3 with AMD's vendor id, or Samsung's from a patched build. */
    static boolean identity(Map<String, String> report) {
        int vendor = Probe.vendor(report, KIND);
        return (vendor == AMD || vendor == SAMSUNG) && "3".equals(report.get(KIND + ".driverId"));
    }

    /** Why the row cannot be used before its driver check; null goes on to the shared rules. */
    static Renderers.Status unavailable(Context context, Spec.Mode mode) {
        File own = VulkanDriver.RADV.chosen(context);
        return own != null ? null : new Renderers.Status(mode, false, false, FrostpunkDevice.text(context, "radv_import"));
    }

    static String importProblem(Context context, Throwable problem) {
        String reason = problem instanceof TooNew
            ? FrostpunkDevice.text(context, "radv_min_api", String.valueOf(((TooNew)problem).required), String.valueOf(Build.VERSION.SDK_INT))
            : String.valueOf(problem.getMessage());
        return String.format(FrostpunkDevice.tr(context, "Could not import the %1$s driver: %2$s", "Не удалось импортировать драйвер %1$s: %2$s"), "RADV", reason);
    }

    static String title(Context context, String driver) {
        return String.format(FrostpunkDevice.tr(context, "%1$s driver: %2$s", "Драйвер %1$s: %2$s"), "RADV",
            driver.isEmpty() ? FrostpunkDevice.text(context, "radv_none") : driver);
    }
}
