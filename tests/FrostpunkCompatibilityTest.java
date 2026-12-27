package com.frostpunk.staticrecomp.launcher;

import android.content.Context;
import android.content.ContextWrapper;
import java.io.File;
import java.util.*;
import org.json.JSONObject;

/** Renderer rows of the launcher on a real device: the three native Vulkan modes stay listed, an unusable
 *  one carries one reason, an old system Vulkan does not block Turnip, earlier mode ids (also the removed
 *  DXVK ones) resolve to the native modes, and the port's own driver rules hold. The RADV row exists on a
 *  (synthetic) Samsung Xclipse only, and another build of Frostpunk.exe is named to the player.
 *  Runs with app_process against the installed APK, or with the assets and driver probe of the files named
 *  after the test folder (tools/test_launcher_compatibility.py). */
public final class FrostpunkCompatibilityTest {
    static void need(boolean ok, String why) { if (!ok) throw new AssertionError(why); }

    /** A driver report that satisfies the native Vulkan renderer. */
    static String nativeReport(String driver, String vendor, String driverId, String api) {
        StringBuilder text = new StringBuilder();
        for (String line : new String[]{"status=ok", "api=" + api, "vendor=" + vendor, "driverId=" + driverId, "bgra=1", "astc=1",
                "etc2=1", "bcFeature=1", "bc=111", "gpuType=1", "robustBufferAccess2=1", "missing="})
            text.append(driver).append('.').append(line).append('\n');
        for (String token : FrostpunkDevice.NATIVE_REQUIRES) text.append(driver).append('.').append(token).append("=1\n");
        return text.toString();
    }

    /** Samsung Xclipse as public driver reports describe it: driver id 21, Vulkan 1.3.279, no BC feature. */
    static void xclipse(Context context, Spec spec, Spec.Distribution game, Gpu gpu, File probe) throws Exception {
        Spec.Mode vulkan = spec.mode("vulkan"), radv = spec.mode("vulkan-radv");
        gpu.renderer = "ANGLE (Samsung Xclipse 920) on Vulkan 1.3.279"; gpu.vendor = "Samsung Electronics Co., Ltd."; gpu.probed = true;
        gpu.vulkan = (1 << 22) | (3 << 12);
        String stock = nativeReport("stock", "144d", "21", "1.3.279").replace("bcFeature=1", "bcFeature=0") + "stock.device=Samsung Xclipse 920\n";
        /* The mask of TextureFormats: BC1-7 are bits 0-15, ETC2/EAC and ASTC follow. */
        String converted = "stock.bc=000\nstock.formats=ffffffffff0000\n", partial = "stock.formats=ffffffffff00ff\n";
        Probe.write(probe, Probe.key(context) + "\n" + stock + converted);
        Map<String, String> report = Probe.report(context);
        need(FrostpunkRadv.xclipse(context, report) && FrostpunkRadv.xclipse(gpu.renderer) && !FrostpunkRadv.xclipse("Mali-G715"), "an Xclipse is recognised by vendor id or name");
        List<Renderers.Status> rows = Renderers.evaluate(context, spec, game, gpu, false);
        need(rows.size() == 4, "Xclipse has the RADV row");
        need(Renderers.status(rows, vulkan.id).verified, "the stock Samsung driver is accepted: " + Renderers.status(rows, vulkan.id).reason);
        need(!FrostpunkDevice.dxt(report, vulkan) && FrostpunkDevice.astc(report, vulkan) && FrostpunkDevice.etc2(report, vulkan), "a driver without BC formats takes the ASTC or ETC2 conversion");
        Renderers.Status none = Renderers.status(rows, radv.id);
        need(!none.available && none.reason.equals(FrostpunkDevice.text(context, "radv_import")), "RADV asks for a driver first");
        need(vulkan.id.equals(Renderers.effective(spec.defaultMode, rows, spec.defaultMode, false)) && Renderers.next(rows, vulkan.id) == null, "no renderer replaces the stock one without a driver");
        Probe.write(probe, Probe.key(context) + "\n" + stock + partial);
        need(FrostpunkDevice.dxt(Probe.report(context), vulkan), "BC1-3 without the family bit are read as they are, like in the renderer's format_sampled");
        Probe.write(probe, Probe.key(context) + "\n" + stock.replace("stock.bgra=1", "stock.bgra=0"));
        need(!Renderers.status(Renderers.evaluate(context, spec, game, gpu, false), vulkan.id).available, "the stock driver keeps the common requirements");
        /* Android 12's driver (Vulkan 1.1.179): the game's own start gate, which the check runs, decides. */
        String older = nativeReport("stock", "144d", "21", "1.1.179").replace("dynamicRendering=1", "dynamicRendering=0") + "stock.loader=1.1.0\n";
        Probe.write(probe, Probe.key(context) + "\n" + older + "stock.nativeCompat=1\nstock.startGate=ok\n");
        Renderers.Status compat = Renderers.status(Renderers.evaluate(context, spec, game, gpu, false), vulkan.id);
        need(compat.available && !compat.verified && compat.reason.equals(FrostpunkDevice.text(context, "vulkan_1_1")),
            "Vulkan 1.1 with the needs of the renderer's 1.1 profile is offered, but only by choice: " + compat.reason);
        Probe.write(probe, Probe.key(context) + "\n" + older + "stock.nativeCompat=0\nstock.startGate=features\nstock.startMissing=vulkanMemoryModel\n");
        Renderers.Status refused = Renderers.status(Renderers.evaluate(context, spec, game, gpu, false), vulkan.id);
        need(!refused.available && refused.reason.equals(FrostpunkDevice.text(context, "features", "vulkanMemoryModel")), "a driver the start gate refuses is not offered: " + refused.reason);

        /* The import: minApi, the library rule of the other slots, and the checked report. */
        int sdk = android.os.Build.VERSION.SDK_INT;
        need(FrostpunkRadv.minApi("{\"minApi\": 34}") == 34 && FrostpunkRadv.minApi("{\"minApi\":\"29\"}") == 29 && FrostpunkRadv.minApi("{}") == 0, "minApi is read from meta.json");
        File zip = new File(context.getFilesDir(), "radv.zip");
        driverZip(zip, sdk + 1, true);
        try { VulkanDriver.RADV.install(context, null, zip); need(false, "a package for a newer Android is refused"); }
        catch (FrostpunkRadv.TooNew tooNew) {
            String problem = FrostpunkRadv.importProblem(context, tooNew);
            need(tooNew.required == sdk + 1 && problem.contains("API " + (sdk + 1)) && problem.contains("API " + sdk), problem);
        }
        need(VulkanDriver.RADV.chosen(context) == null, "a refused package leaves no driver");
        need("Fake RADV".equals(VulkanDriver.TURNIP.unpack(zip, "radv.zip", folder(context, "turnip"))[1]), "minApi stays a rule of the RADV slot");
        driverZip(zip, sdk, false);
        try { VulkanDriver.RADV.install(context, null, zip); need(false, "a library of another machine is refused"); }
        catch (java.io.IOException wrong) { need(wrong.getMessage().contains("AArch64"), wrong.getMessage()); }
        String before = Probe.key(context);
        driverZip(zip, sdk, true);
        need("Fake RADV".equals(VulkanDriver.RADV.install(context, null, zip)), "the package's own name is the driver's title");
        File driver = VulkanDriver.RADV.chosen(context);
        need(driver != null && driver.getParentFile().getName().equals("radv") && VulkanDriver.TURNIP.chosen(context) == null && VulkanDriver.PANVK.chosen(context) == null, "RADV has its own slot");
        need(!Probe.key(context).equals(before) && Probe.external(context, radv).equals(driver), "an imported RADV asks for a new driver check");
        String key = Probe.key(context) + "\n" + stock + converted;
        Probe.write(probe, key + "radv.status=skipped\n");
        need(!Renderers.status(Renderers.evaluate(context, spec, game, gpu, false), radv.id).available, "an unchecked RADV is not started");
        for (String vendor : new String[]{"1002", "144d"}) {
            Probe.write(probe, key + nativeReport("radv", vendor, "3", "1.4.368"));
            rows = Renderers.evaluate(context, spec, game, gpu, false);
            Set<String> present = Renderers.libraries(context);
            if (present.containsAll(radv.libraries)) {
                need(Renderers.status(rows, radv.id).verified, "RADV with vendor " + vendor + " is accepted: " + Renderers.status(rows, radv.id).reason);
                need(Renderers.next(rows, vulkan.id).mode == radv && Renderers.next(rows, radv.id).mode == vulkan, "each renderer is offered after the other one failed");
                need("Vulkan 1.4.368 (RADV)".equals(RendererInfo.title(radv.kind, radv.title, "Vulkan (system driver)", 0, gpu.vulkan, Probe.report(context))), "the row names RADV's version");
            }
            need(Renderers.judge(context, radv, Probe.report(context)).verified, "RADV with vendor " + vendor + " meets the shared rules");
        }
        for (String[] wrong : new String[][]{{"144d", "21"}, {"13b5", "3"}, {"1002", "1"}, {"5143", "18"}}) {
            Probe.write(probe, key + nativeReport("radv", wrong[0], wrong[1], "1.4.368"));
            need(!Renderers.judge(context, radv, Probe.report(context)).available, "vendor " + wrong[0] + " driver " + wrong[1] + " is not RADV");
            need("driver_radv".equals(FrostpunkDevice.profileProblem(Probe.report(context), radv)), "the port's rule repeats the identity");
        }
        Probe.write(probe, key + nativeReport("radv", "1002", "3", "1.2.0"));
        need(!Renderers.judge(context, radv, Probe.report(context)).available, "RADV needs Vulkan 1.3");
        Probe.write(probe, key + "radv.status=crash\n");
        Renderers.Status crash = Renderers.judge(context, radv, Probe.report(context));
        need(!crash.available && crash.reason.equals(Texts.t(context, Texts.R_CRASH)), "a driver that crashed the check is not started");

        /* The same saved choice and driver on another GPU: no row, and the start uses the default. */
        gpu.renderer = "Mali-G715"; gpu.vendor = "ARM";
        Probe.write(probe, Probe.key(context) + "\n" + nativeReport("stock", "13b5", "9", "1.3.278"));
        State.put(context, State.CHOICES, Renderers.key(game), radv.id);
        rows = Renderers.evaluate(context, spec, game, gpu, false);
        need(rows.size() == 3 && Renderers.status(rows, radv.id) == null, "no RADV row off Xclipse");
        need(vulkan.id.equals(Renderers.effective(spec.defaultMode, rows, Renderers.chosen(context, spec, game, new FrostpunkHooks()), true)), "a RADV choice from another device falls back to the default");
        State.update(context, State.CHOICES, values -> values.remove(Renderers.key(game)));
        VulkanDriver.RADV.reset(context);
        need(Probe.key(context).equals(before) && VulkanDriver.RADV.unused(context).size() == 1, "a dropped driver waits for the cleanup");
        VulkanDriver.RADV.removeUnused(context);
        need(VulkanDriver.RADV.unused(context).isEmpty() && zip.delete() && probe.delete(), "clean up the synthetic driver");
        System.out.println("XCLIPSE: rows, import, identity and fallback PASS");
    }

    static File folder(Context context, String name) {
        File folder = new File(context.getFilesDir(), name);
        need(folder.isDirectory() || folder.mkdirs(), "create " + folder);
        return folder;
    }

    /** An AArch64 (or x86-64) ELF header in a driver package. */
    static void driverZip(File file, int minApi, boolean arm) throws Exception {
        byte[] elf = new byte[64];
        elf[0] = 0x7f; elf[1] = 'E'; elf[2] = 'L'; elf[3] = 'F'; elf[4] = 2; elf[5] = 1; elf[16] = 3; elf[18] = (byte) (arm ? 183 : 62);
        try (java.util.zip.ZipOutputStream out = new java.util.zip.ZipOutputStream(new java.io.FileOutputStream(file))) {
            out.putNextEntry(new java.util.zip.ZipEntry("meta.json"));
            out.write(("{\"schemaVersion\": 1, \"name\": \"Fake RADV\", \"minApi\": " + minApi + ", \"libraryName\": \"vulkan.radeon.so\"}").getBytes("UTF-8"));
            out.putNextEntry(new java.util.zip.ZipEntry("vulkan.radeon.so"));
            out.write(elf);
        }
    }

    /** A PE file of `size` bytes with one section; its contents are zero. */
    static File pe(File file, int size) throws Exception {
        java.nio.ByteBuffer head = java.nio.ByteBuffer.allocate(512).order(java.nio.ByteOrder.LITTLE_ENDIAN);
        head.putShort(0, (short) 0x5a4d).putInt(0x3c, 0x80).putInt(0x80, 0x4550).putShort(0x86, (short) 1).putInt(0x88, 0x667e9ae9).putShort(0x94, (short) 0xf0);
        head.putInt(0x80 + 24 + 56, 0x4539000);
        head.position(0x80 + 24 + 0xf0); head.put(".text".getBytes("US-ASCII"));
        head.putInt(0x80 + 24 + 0xf0 + 12, 0x1000);
        try (java.io.RandomAccessFile out = new java.io.RandomAccessFile(file, "rw")) { out.write(head.array()); out.setLength(size); }
        return file;
    }

    /** Another build of Frostpunk.exe is refused in an archive, in a folder and at the start, and described to the player. */
    static void executable(Context context, File root) throws Exception {
        FrostpunkExe.Supported supported = FrostpunkExe.supported(context);
        need(supported.size == 48845296L && supported.sha256.startsWith("45d6a087"), "the data contract pins the supported executable");
        File game = folder(context, "exe");
        FrostpunkExe.check(context, game); /* no executable: the missing-file message is not ours */
        File file = pe(new File(game, "frostpunk.EXE"), (int) FrostpunkExe.OTHER_STEAM_VARIANT);
        FrostpunkExe steam;
        try { new FrostpunkHooks().verifyInstallation(context, "frostpunk", "game", game); throw new AssertionError("the depot 323191 executable was accepted"); }
        catch (FrostpunkExe.Unsupported refused) { steam = refused.exe; }
        need(steam.size == FrostpunkExe.OTHER_STEAM_VARIANT && steam.sha256.length() == 64, "size and hash of the found file");
        String message = FrostpunkExe.message(context, steam), details = FrostpunkExe.details(steam, supported);
        need(message.contains("323191") && message.contains("323195") && message.contains("48 589 312") && message.contains(steam.sha256.substring(0, 16))
            && message.contains("48 845 296") && message.contains("45d6a087515fab5e") && message.startsWith(FrostpunkDevice.text(context, "exe_variant", "", "", "", "").substring(0, 40)), message);
        need(details.contains(steam.sha256) && details.contains(supported.sha256) && details.contains("PE time stamp: 0x667e9ae9, image size: 0x4539000")
            && details.contains("PE section: .text address 0x1000") && !details.contains(root.getPath()), details);
        try (java.io.RandomAccessFile out = new java.io.RandomAccessFile(file, "rw")) { out.setLength(supported.size); }
        try { FrostpunkExe.check(context, game); throw new AssertionError("a changed file of the right size was accepted"); }
        catch (FrostpunkExe.Unsupported refused) { message = FrostpunkExe.message(context, refused.exe); }
        need(message.startsWith(FrostpunkDevice.text(context, "exe_other", "", "", "", "").substring(0, 40)), "an unknown build has the general text: " + message);
        need(file.delete() && FrostpunkExe.layout(new byte[100]).equals("PE header: none") && FrostpunkExe.layout(new byte[3]).equals("PE header: damaged"), "a file without a PE header");

        /* The archive is read before any import dialog. */
        File archive = new File(root, "game.zip");
        try (java.util.zip.ZipOutputStream out = new java.util.zip.ZipOutputStream(new java.io.FileOutputStream(archive))) {
            for (String name : new String[]{"common.dat", "common.idx", "GfxConfig.ini", "Frostpunk.exe"}) {
                out.putNextEntry(new java.util.zip.ZipEntry("Frostpunk/" + name));
                out.write(new byte[100]);
            }
        }
        try (Zip zip = new Zip(new java.io.RandomAccessFile(archive, "r").getChannel())) {
            List<Install.ArchivePart> plan = Install.plan(zip, Spec.get(context));
            need(plan.size() == 1, "the archive holds the game");
            try { FrostpunkExe.check(context, zip, plan); throw new AssertionError("an archive with another executable was accepted"); }
            catch (FrostpunkExe.Unsupported refused) { need(refused.exe.size == 100, "the executable inside the archive is read"); }
        }
        need(archive.delete(), "clean up the archive");

        /* android/app/app.c verify_game_executable's line. */
        String start = "Unsupported Frostpunk.exe size=48589312 SHA-256 mismatch: " + steam.sha256 + "; supported SHA-256 " + supported.sha256 + " (Steam depot 323195).";
        need(FrostpunkExe.message(context, steam).equals(FrostpunkExe.startError(context, "\u0005" + start)), "the start error is told in the same words");
        need(FrostpunkExe.startError(context, "\u0005Missing game input: common.dat") == null, "other start errors keep their text");
        System.out.println("EXECUTABLE: folder, archive and start messages PASS");
    }

    public static void main(String[] args) throws Exception {
        need((args.length == 1 || args.length == 3) && args[0].startsWith("/data/local/tmp/frostpunk-compatibility-"), "isolated test folder");
        final File root = new File(args[0]); need(root.mkdir(), "fresh test folder");
        android.os.Looper.prepareMainLooper();
        Class<?> thread = Class.forName("android.app.ActivityThread");
        Object runtime = thread.getMethod("systemMain").invoke(null);
        Context system = (Context) thread.getMethod("getSystemContext").invoke(runtime);
        Context app = system.createPackageContext("com.frostpunk.staticrecomp", Context.CONTEXT_IGNORE_SECURITY);
        final android.content.res.AssetManager assets = args.length == 3 ? android.content.res.AssetManager.class.getDeclaredConstructor().newInstance() : app.getAssets();
        if (args.length == 3) need((Integer) android.content.res.AssetManager.class.getMethod("addAssetPath", String.class).invoke(assets, args[1]) != 0, "open the assets under test");
        Context context = new ContextWrapper(app) {
            @Override public File getFilesDir() { return root; }
            @Override public Context getApplicationContext() { return this; }
            @Override public android.content.res.AssetManager getAssets() { return assets; }
        };
        need(FrostpunkDevice.mesaGrallocLinear(context, "KINGKONG_X_PRO"), "CUBOT uses linear gralloc by default");
        need(!FrostpunkDevice.mesaGrallocLinear(context, "TB373FU"), "Lenovo uses the driver default");
        String gralloc = FrostpunkDevice.MESA_GRALLOC_LINEAR_OPTION;
        need(State.put(context, State.CHOICES, gralloc, "0"), "save the explicit off setting");
        need(!FrostpunkDevice.mesaGrallocLinear(context, "KINGKONG_X_PRO"), "explicit off overrides CUBOT's default");
        need(State.update(context, State.CHOICES, values -> values.remove(gralloc)), "restore the default gralloc setting");
        JSONObject translations = new JSONObject(Spec.asset(context, "launcher/compatibility.json"));
        Spec spec = Spec.get(context);
        Spec.Distribution game = spec.distributions.get(0);
        Spec.Mode vulkan = spec.mode("vulkan"), turnip = spec.mode("vulkan-turnip"), panvk = spec.mode("vulkan-panvk"), radv = spec.mode("vulkan-radv");
        need(vulkan != null && turnip != null && panvk != null && radv != null && spec.modes.size() == 4 && game.renderers.size() == 4,
            "vulkan, vulkan-turnip, vulkan-panvk and vulkan-radv are the only modes");
        need(radv.id.equals(FrostpunkHooks.NATIVE_RADV_RENDERER) && !radv.libraries.contains(radv.driver), "no RADV driver is expected in the APK");
        need(vulkan.id.equals(FrostpunkHooks.NATIVE_RENDERER) && turnip.id.equals(FrostpunkHooks.NATIVE_TURNIP_RENDERER)
            && panvk.id.equals(FrostpunkHooks.NATIVE_PANVK_RENDERER), "the hooks use the common ids");
        for (String[] alias : new String[][]{{"native_vulkan", "vulkan"}, {"dxvk", "vulkan"}, {"native_vulkan_turnip", "vulkan-turnip"},
                {"turnip", "vulkan-turnip"}, {"native_vulkan_panvk", "vulkan-panvk"}, {"dxvk_panvk", "vulkan-panvk"}})
            need(spec.mode(alias[0]) == spec.mode(alias[1]), "the earlier id " + alias[0] + " is " + alias[1]);
        need(spec.performanceHud && "0".equals(spec.option("fps_counter").value), "the FPS overlay is off on a fresh install");
        need(HudField.read(context, "0") == 0, "the first enable shows the FPS number only");
        for (Spec.Mode mode : spec.modes) {
            need(FrostpunkDevice.nativeMode(mode) && mode.readsCache() && !mode.needsBC, mode.id + " is a native mode that reads the cache");
            need(FrostpunkTextures.rendererReads(mode.id, TextureBackend.ETC2) && FrostpunkTextures.rendererReads(mode.id, TextureBackend.ASTC),
                mode.id + " reads ETC2 and ASTC");
            for (String library : mode.libraries) need(!library.contains("dxvk"), mode.id + " needs no DXVK library");
        }
        need(!spec.etc2Formats.isEmpty() && !spec.astcFormats.isEmpty() && spec.textureFormats.contains("DXT5"), "DXT originals, ETC2 and ASTC are declared");

        /* A saved choice of a removed mode starts the matching native mode. */
        State.put(context, State.CHOICES, Renderers.key(game), "turnip");
        need("vulkan-turnip".equals(Renderers.explicitChoice(context, spec, game, new FrostpunkHooks())), "a saved DXVK (Turnip) choice is Vulkan (Turnip)");
        State.put(context, State.CHOICES, Renderers.key(game), "dxvk_panvk");
        need("vulkan-panvk".equals(Renderers.explicitChoice(context, spec, game, new FrostpunkHooks())), "a saved DXVK (PanVK) choice is Vulkan (PanVK)");
        State.update(context, State.CHOICES, values -> values.remove(Renderers.key(game)));

        /* Every row stays listed; a row that cannot run here says why in one reason. */
        Gpu gpu = Gpu.get(context);
        File probe = new File(State.folder(context), Probe.REPORT);
        List<Renderers.Status> visible = Renderers.evaluate(context, spec, game, gpu, false);
        need(visible.size() == 3 && visible.get(0).mode == vulkan && spec.defaultMode.equals("vulkan"), "the RADV row is absent here, no other row is filtered; system Vulkan is the default");
        need(!Probe.key(context).contains("|radv:"), "the driver check's key names no RADV driver before one is imported");
        for (Renderers.Status status : visible)
            need(status.available || (status.reason != null && !status.reason.trim().isEmpty() && !status.reason.contains("\n")),
                status.mode.id + " names one reason");
        if (gpu.qualcomm()) need(!Renderers.status(visible, panvk.id).available, "the PanVK row is disabled on Adreno");
        else if (gpu.probed) need(!Renderers.status(visible, turnip.id).available, "the Turnip row is disabled off Adreno");

        /* The driver family of each mode, the formats and the native requirements. */
        Map<String, String> panvkReport = Probe.parse(nativeReport("panvk", "13b5", "9", "1.3.300"));
        need(!Renderers.judge(context, panvk, panvkReport).available, "a system driver cannot impersonate PanVK");
        panvkReport.put("panvk.driverId", "20");
        need(Renderers.judge(context, panvk, panvkReport).verified && FrostpunkDevice.dxt(panvkReport, panvk), "Mesa PanVK is accepted and reads BC originals");
        panvkReport.put("panvk.formats", "4");
        need(!FrostpunkDevice.dxt(panvkReport, panvk), "the per-format mask overrides the aggregate BC flag");
        need(Renderers.judge(context, panvk, panvkReport).verified, "ASTC or ETC2 covers a driver without DXT");
        panvkReport.put("panvk.astc", "0"); panvkReport.put("panvk.etc2", "0");
        Renderers.Status noFormat = Renderers.judge(context, panvk, panvkReport);
        need(!noFormat.available && noFormat.reason.equals(FrostpunkDevice.text(context, "no_texture_format")), "no readable texture format disables the row");
        panvkReport.remove("panvk.formats"); panvkReport.put("panvk.astc", "1");
        panvkReport.put("panvk.dynamicRendering", "0");
        Renderers.Status noFeature = Renderers.judge(context, panvk, panvkReport);
        need(!noFeature.available && noFeature.reason.contains("dynamicRendering"), "a missing native requirement is named");

        /* An old system Vulkan never blocks Turnip: the selected driver's own version decides. */
        java.lang.reflect.Constructor<Gpu> gpuConstructor = Gpu.class.getDeclaredConstructor();
        gpuConstructor.setAccessible(true);
        Gpu legacyAdreno = gpuConstructor.newInstance();
        legacyAdreno.adreno = 650; legacyAdreno.renderer = "Adreno (TM) 650"; legacyAdreno.vendor = "Qualcomm"; legacyAdreno.probed = true;
        legacyAdreno.vulkan = (1 << 22) | (1 << 12);
        String legacyStock = Probe.key(context) + "\nstock.status=missing\nstock.vendor=5143\nstock.device=Adreno (TM) 650\n"
            + "stock.api=1.1.128\nstock.missing=vulkan13\nstock.bgra=1\nstock.astc=1\n";
        Probe.write(probe, legacyStock + nativeReport("turnip", "5143", "18", "1.3.335"));
        List<Renderers.Status> legacy = Renderers.evaluate(context, spec, game, legacyAdreno, false);
        Renderers.Status overOld = Renderers.status(legacy, turnip.id), old = Renderers.status(legacy, vulkan.id);
        need(overOld.available && overOld.verified, "Turnip is accepted over system Vulkan 1.1");
        need(!old.available && old.reason.contains("nativeCompat"), "a system Vulkan 1.1 without the renderer's 1.1 profile is refused: " + old.reason);
        need(turnip.id.equals(Renderers.effective(spec.defaultMode, legacy, spec.defaultMode, false)), "the start uses Vulkan (Turnip) on Adreno");
        need("Vulkan 1.3.335 (Turnip)".equals(RendererInfo.title(turnip.kind, turnip.title, "Vulkan (system driver)", 0, legacyAdreno.vulkan, Probe.report(context))),
            "the row title carries the selected driver's measured version");
        Probe.write(probe, legacyStock + nativeReport("turnip", "5143", "18", "1.1.128"));
        Renderers.Status oldTurnip = Renderers.status(Renderers.evaluate(context, spec, game, legacyAdreno, false), turnip.id);
        need(!oldTurnip.available && oldTurnip.reason.contains("1.1.128"), "the Turnip row checks the Turnip API");
        need(probe.delete(), "remove the synthetic driver report");

        xclipse(context, spec, game, gpuConstructor.newInstance(), probe);
        executable(context, root);

        /* The real drivers of this device. */
        String libraries = app.getApplicationInfo().nativeLibraryDir;
        System.load(new File(libraries, "libc++_shared.so").getAbsolutePath());
        System.load(args.length == 3 ? args[2] : new File(libraries, Probe.FILE).getAbsolutePath());
        java.lang.reflect.Method nativeProbe = Probe.class.getDeclaredMethod("nativeProbe", String.class, String.class, int.class);
        nativeProbe.setAccessible(true);
        String live = (String) nativeProbe.invoke(null, libraries, null, 0);
        if (gpu.qualcomm()) live += (String) nativeProbe.invoke(null, libraries, turnip.driver, 0);
        File bundledPanvk = new File(libraries, panvk.driver);
        long pageSize = android.system.Os.sysconf(android.system.OsConstants._SC_PAGESIZE);
        if (Probe.mali(context, Probe.parse(live)) && bundledPanvk.isFile()) {
            String result = (String) nativeProbe.invoke(null, libraries, panvk.driver, 1);
            live += result;
            Map<String, String> checked = Probe.parse(result);
            String status = checked.get("panvk.status");
            need(Arrays.asList("ok", "missing", "error").contains(status), "the probe reports the PanVK result");
            if (pageSize != 4096)
                need("error".equals(status) && checked.get("panvk.error").contains("4 KiB"), "bundled PanVK requires 4 KiB pages");
            if ("ok".equals(status)) need("20".equals(checked.get("panvk.driverId")), "a passing probe uses Mesa PanVK");
        }
        if (gpu.qualcomm()) {
            /* Another Mesa driver in the RADV slot is refused, whatever it can do. */
            String wrong = (String) nativeProbe.invoke(null, libraries, new File(libraries, turnip.driver).getAbsolutePath(), 2);
            Map<String, String> refused = Probe.parse(wrong);
            need("error".equals(refused.get("radv.status")) && "RADV driver not active".equals(refused.get("radv.error")), "Turnip cannot pass as RADV: " + wrong);
            need("18".equals(refused.get("radv.driverId")), "the refused driver is named by its id");
        }
        Map<String, String> real = Probe.parse(live);
        for (String token : FrostpunkDevice.NATIVE_REQUIRES) need(real.containsKey("stock." + token), "the driver check reports " + token);
        for (String token : new String[]{"astc", "etc2", "bgra", "formats", "nullDescriptor", "api", "device", "nativeCompat", "startGate"})
            need(real.containsKey("stock." + token), "the driver check reports " + token);
        Probe.write(probe, Probe.key(context) + "\n" + live);
        List<Renderers.Status> actualStatuses = Renderers.evaluate(context, spec, game, gpu, false);
        String effective = Renderers.effective(spec.defaultMode, actualStatuses, spec.defaultMode, false);
        String gate = real.get("stock.startGate");
        need(gate != null && ("ok".equals(gate) || (!Renderers.status(actualStatuses, vulkan.id).available && !vulkan.id.equals(effective))),
            "the default is no driver the start gate refuses: " + gate + " " + real.get("stock.startMissing"));
        System.out.println("DEVICE: " + gpu.renderer + "; system Vulkan " + Gpu.version(gpu.vulkan) + "; start uses " + effective);
        List<String> formats = new ArrayList<>(spec.textureFormats);
        formats.addAll(spec.etc2Formats); formats.addAll(spec.astcFormats);
        for (Renderers.Status status : actualStatuses) {
            need(status.available || (status.reason != null && !status.reason.trim().isEmpty()), status.mode.id + " has a reason on the real report");
            System.out.println("ROW: " + RendererInfo.title(status.mode.kind, status.mode.title, "Vulkan (system driver)", gpu.gles, gpu.vulkan, Probe.report(context))
                + " | " + (status.available ? status.verified ? "available" : "available, not confirmed" : "disabled: " + status.reason)
                + (status.available ? " | " + RendererInfo.textures(context, TextureFormats.vulkan(Probe.report(context), status.mode.driverKey()), formats, spec.textureFormats).replace('\n', ' ') : ""));
            for (FrostpunkDevice.Workaround item : FrostpunkDevice.workarounds(context, status.mode, Probe.report(context)))
                if (status.available) System.out.println("  WORKAROUND: " + item.key + (item.toggle ? " (switch, " + (item.on ? "on" : "off") + ")" : " (always)"));
        }
        System.out.println(live);

        /* Fifteen languages of the port's own reasons and of the shared rows. */
        JSONObject words15 = new JSONObject(Spec.asset(context, "launcher/translations.json"));
        Set<String> rowTexts = new HashSet<>();
        for (Iterator<String> languages = translations.keys(); languages.hasNext();) {
            String language = languages.next(); Locale.setDefault(Locale.forLanguageTag(language));
            State.put(context, State.CHOICES, "language", language); Texts.reset();
            need(Texts.language(context).equals(language), "the launcher speaks " + language);
            JSONObject words = translations.getJSONObject(language);
            for (Iterator<String> keys = words.keys(); keys.hasNext();) {
                String key = keys.next(), value = words.getString(key);
                int placeholders = value.split("%s", -1).length - 1;
                Object[] values = new Object[placeholders]; Arrays.fill(values, "TEST");
                need(FrostpunkDevice.text(context, key, values).equals(String.format(value, values)), language + ": " + key);
            }
            for (int id = 0; id <= Texts.LAST; ++id) need(!Texts.t(context, id).isEmpty() || Texts.english(id).isEmpty(), language + ": text " + id);
            for (HudField field : HudField.values()) need(!Texts.pick(context, field.title).isEmpty(), language + ": " + field);
            String sample = Texts.t(context, Texts.TEX_COMPARE) + Texts.pick(context, HudField.GRAPH.title) + Texts.t(context, Texts.HYPEROS_NEVER)
                + Texts.translated(context, HyperOs.advice(HyperOs.XIAOMI, Texts.column(context)));
            need(rowTexts.add(sample), language + " has its own texts for the texture note, the FPS dialog and the game-mode tip");
            if (!Arrays.asList("en", "ru", "de", "pl").contains(language))
                need(words15.getJSONObject(language).has(Texts.english(Texts.TEX_COMPARE)), language + ": translations.json covers the shared base");
        }
        State.update(context, State.CHOICES, values -> values.remove("language")); Texts.reset();
        Locale.setDefault(Locale.ENGLISH);

        Map<String, String> report = new HashMap<>(Probe.parse(nativeReport("turnip", "5143", "9", "1.3.335")));
        need(!Renderers.judge(context, turnip, report).available, "a driver that is not Turnip is rejected");
        report.put("turnip.driverId", "18");
        need(Renderers.judge(context, turnip, report).verified, "verified Turnip accepted");
        /* The Qualcomm system driver is judged like any other (owner's decision of 24 November 2026). */
        report.putAll(Probe.parse(nativeReport("stock", "5143", "8", "1.3.128")));
        Renderers.Status qualcomm = Renderers.judge(context, vulkan, report);
        need(qualcomm.available && qualcomm.verified && FrostpunkDevice.dxt(report, vulkan), "a Qualcomm system driver with Vulkan 1.3 and BC runs the originals");
        report.put("stock.driverVersion", "802fa028");
        String qcom = "fix_qualcomm_shader_interface";
        need(FrostpunkDevice.workarounds(context, vulkan, report).stream().noneMatch(item -> item.key.equals(qcom)),
            "an untested Qualcomm driver version has no shader interface switch");
        report.put("stock.driverVersion", "802fa029");
        need(FrostpunkDevice.workarounds(context, vulkan, report).stream().anyMatch(item -> item.key.equals(qcom) && item.toggle && item.on),
            "the affected driver version enables the shader interface workaround");
        need(FrostpunkDevice.workarounds(context, turnip, report).stream().noneMatch(item -> item.key.equals(qcom)),
            "the system driver workaround is absent from the Turnip row");
        need(State.put(context, State.CHOICES, "option." + qcom, "0"), "save the explicit shader interface workaround setting");
        need(FrostpunkDevice.workarounds(context, vulkan, report).stream().anyMatch(item -> item.key.equals(qcom) && !item.on),
            "the launcher can turn off the shader interface workaround");
        State.update(context, State.CHOICES, values -> values.remove("option." + qcom));
        need(spec.option(qcom) != null && "1".equals(spec.option(qcom).value), "the workaround is exported enabled by default");
        report.put("stock.bcFeature", "0"); report.put("stock.bc", "000"); report.put("stock.formats", "0");
        qualcomm = Renderers.judge(context, vulkan, report);
        need(qualcomm.available && !FrostpunkDevice.dxt(report, vulkan) && FrostpunkDevice.astc(report, vulkan), "a Qualcomm system driver without BC reads the converted cache");
        report.put("stock.synchronization2", "0");
        qualcomm = Renderers.judge(context, vulkan, report);
        need(!qualcomm.available && qualcomm.reason.contains("synchronization2") && !qualcomm.reason.contains("\n"), "a Qualcomm system driver without a native requirement names it");
        report.put("stock.synchronization2", "1"); report.put("stock.bcFeature", "1"); report.put("stock.bc", "111"); report.remove("stock.formats");
        report.put("turnip.bcFeature", "0"); report.put("turnip.bc", "000"); report.put("turnip.formats", "0");
        need(Renderers.judge(context, turnip, report).available, "Turnip without BC reads the converted cache");
        report.put("stock.vendor", "13b5"); report.put("stock.driverId", "9"); report.put("stock.nullDescriptor", "0");
        need(Renderers.judge(context, vulkan, report).verified, "native Vulkan runs on the Mali system driver");
        boolean maliFix = false, standIn = false;
        for (FrostpunkDevice.Workaround item : FrostpunkDevice.workarounds(context, vulkan, report)) {
            maliFix |= item.key.equals("fix_mali_dynamic_state") && item.toggle && item.on;
            standIn |= item.key.equals("null_descriptor") && !item.toggle;
        }
        need(maliFix && standIn, "the Mali workarounds are listed for the native renderer");
        need(spec.option("fix_mali_dynamic_state") != null && spec.option("fix_powervr_compiler") != null, "the switches reach the game as PORT_OPTION_*");
        report.put("stock.status", "crash"); need(!Renderers.judge(context, vulkan, report).available, "a probe crash blocks startup");
        State.put(context, State.CHOICES, "language", "ru"); Locale.setDefault(Locale.JAPANESE);
        need(FrostpunkDevice.language(context).equals("ru"), "explicit launcher language wins");
        State.put(context, State.CHOICES, "option.native_vulkan", "1");
        FrostpunkHooks hooks = new FrostpunkHooks();
        hooks.migrate(context);
        need("vulkan".equals(Renderers.chosen(context, spec, game, hooks)), "the earlier toggle migrates to the renderer list");
        System.out.println("PASS: common mode ids with aliases, renderer rows with reasons, Turnip over old system Vulkan, workarounds and all "
            + translations.length() + " languages");
    }
}
