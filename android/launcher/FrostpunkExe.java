package com.frostpunk.staticrecomp.launcher;

import android.content.Context;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.security.MessageDigest;
import java.util.List;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import org.json.JSONException;
import org.json.JSONObject;

/** The player's Frostpunk.exe against the one build this port was made from: the port maps that file and runs
 *  native code generated from it, so another build cannot be accepted. Asked before an import, at Play, and
 *  after the start check in android/app/app.c. Steam gives build 20303936 out in two Windows variants with
 *  different executables: depot 323195 has the supported one, depot 323191 another. */
public final class FrostpunkExe {
    static final String NAME = "Frostpunk.exe";
    /** State key of the last refused file's details, which "Copy diagnostic report" adds to its report. */
    static final String DETAILS = "exe.details";
    /** The size of the executable of Steam depot 323191, as reported by a player. */
    static final long OTHER_STEAM_VARIANT = 48589312L;
    /** app.c verify_game_executable. */
    private static final Pattern START = Pattern.compile("Unsupported Frostpunk\\.exe size=(\\d+) SHA-256 mismatch: ([0-9a-f]{64});");
    private static final int HEADER = 4096;

    final long size;
    final String sha256, layout;

    FrostpunkExe(long size, String sha256, String layout) {
        this.size = size;
        this.sha256 = sha256;
        this.layout = layout;
    }

    static final class Unsupported extends IOException {
        final transient FrostpunkExe exe;
        Unsupported(FrostpunkExe exe) {
            super("Unsupported Frostpunk.exe: " + exe.size + " bytes, SHA-256 " + exe.sha256);
            this.exe = exe;
        }
    }

    /** The supported file: {size, SHA-256} of the packaged data contract. */
    static final class Supported {
        final long size;
        final String sha256;
        Supported(long size, String sha256) { this.size = size; this.sha256 = sha256; }
    }

    static Supported supported(Context context) throws IOException {
        try {
            JSONObject pin = new JSONObject(Spec.asset(context, "game-data-contract.json")).getJSONObject("files").getJSONObject(NAME);
            return new Supported(pin.getLong("bytes"), pin.getString("sha256"));
        } catch (JSONException broken) { throw new IOException("Invalid game data contract", broken); }
    }

    static FrostpunkExe read(InputStream in) throws IOException {
        try {
            MessageDigest digest = MessageDigest.getInstance("SHA-256");
            ByteArrayOutputStream head = new ByteArrayOutputStream(HEADER);
            byte[] buffer = new byte[1 << 16];
            long size = 0;
            for (int n; (n = in.read(buffer)) > 0; size += n) {
                digest.update(buffer, 0, n);
                if (head.size() < HEADER) head.write(buffer, 0, Math.min(n, HEADER - head.size()));
            }
            return new FrostpunkExe(size, FrostpunkFiles.hex(digest.digest()), layout(head.toByteArray()));
        } catch (java.security.NoSuchAlgorithmException impossible) { throw new AssertionError(impossible); }
    }

    /** Build time stamp and section table of the PE header, which tell builds apart without any file contents. */
    static String layout(byte[] head) {
        ByteBuffer data = ByteBuffer.wrap(head).order(ByteOrder.LITTLE_ENDIAN);
        try {
            int pe = data.getInt(0x3c);
            if (data.getShort(0) != 0x5a4d || data.getInt(pe) != 0x4550) return "PE header: none";
            int sections = data.getShort(pe + 6) & 0xffff, table = pe + 24 + (data.getShort(pe + 20) & 0xffff);
            StringBuilder out = new StringBuilder(String.format(Locale.ROOT, "PE time stamp: 0x%08x, image size: 0x%x",
                data.getInt(pe + 8), data.getInt(pe + 24 + 56)));
            for (int i = 0; i < sections; ++i) {
                int at = table + 40 * i;
                StringBuilder name = new StringBuilder();
                for (int k = 0; k < 8 && head[at + k] != 0; ++k) name.append(head[at + k] > 32 && head[at + k] < 127 ? (char)head[at + k] : '?');
                out.append(String.format(Locale.ROOT, "\nPE section: %s address 0x%x size 0x%x file 0x%x+0x%x",
                    name, data.getInt(at + 12), data.getInt(at + 8), data.getInt(at + 20), data.getInt(at + 16)));
            }
            return out.toString();
        } catch (IndexOutOfBoundsException broken) { return "PE header: damaged"; }
    }

    private static void require(Context context, FrostpunkExe found) throws IOException {
        Supported supported = supported(context);
        if (found.size != supported.size || !found.sha256.equals(supported.sha256)) throw new Unsupported(found);
    }

    /** Before an import: the executable inside the picked archive. */
    static void check(Context context, Zip zip, List<Install.ArchivePart> plan) throws IOException {
        for (Install.ArchivePart part : plan) {
            for (int i = 0; i < part.entries.size(); ++i) {
                if (!NAME.equalsIgnoreCase(part.paths.get(i))) continue;
                try (InputStream in = zip.open(part.entries.get(i))) { require(context, read(in)); }
            }
        }
    }

    /** Before an unpacked game folder is taken. */
    static void check(Context context, File folder) throws IOException {
        File[] files = folder.listFiles((dir, name) -> NAME.equalsIgnoreCase(name));
        if (files == null || files.length == 0) return;
        try (InputStream in = new FileInputStream(files[0])) { require(context, read(in)); }
    }

    /** At Play: only another size is read here; app.c verifies the full hash of the right one before each start. */
    static void checkPlay(Context context, File game) throws IOException {
        if (!FrostpunkFiles.isFile(game, NAME) || FrostpunkFiles.length(game, NAME) == supported(context).size) return;
        try (InputStream in = FrostpunkFiles.reader(game, NAME)) { require(context, read(in)); }
    }

    private static String number(long value) { return String.format(Locale.ROOT, "%,d", value).replace(',', ' '); }
    private static String start(String sha256) { return sha256.substring(0, 16) + "…"; }

    /** The refusal in the player's language: what was found, what is needed, and why Steam gives out both. */
    static String message(Context context, long size, String sha256, Supported supported) {
        String[] values = {number(size), start(sha256), number(supported.size), start(supported.sha256)};
        return size == OTHER_STEAM_VARIANT ? FrostpunkDevice.text(context, "exe_variant", (Object[])values)
            : FrostpunkDevice.text(context, "exe_other", (Object[])values);
    }

    static String message(Context context, FrostpunkExe exe) throws IOException {
        return message(context, exe.size, exe.sha256, supported(context));
    }

    /** What a player can send us: no file contents, no paths. */
    static String details(FrostpunkExe exe, Supported supported) {
        return "Frostpunk.exe: " + exe.size + " bytes, SHA-256 " + exe.sha256
            + "\nSupported: " + supported.size + " bytes, SHA-256 " + supported.sha256 + " (Steam depot 323195)\n" + exe.layout;
    }

    /** The start check's line for the player; null when the text is about something else. */
    public static String startError(Context context, String text) {
        Matcher found = START.matcher(text);
        if (!found.find()) return null;
        try { return message(context, Long.parseLong(found.group(1)), found.group(2), supported(context)); }
        catch (IOException | NumberFormatException unavailable) { return null; }
    }
}
