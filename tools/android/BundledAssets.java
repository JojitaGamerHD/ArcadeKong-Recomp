package io.github.jojitagamerhd.portable;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.NoSuchFileException;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.nio.file.attribute.BasicFileAttributes;
import java.util.Enumeration;
import java.util.HashMap;
import java.util.Map;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/** Installs the bundled resources of the standalone APK into SDL's asset directory. */
public final class BundledAssets {
    private static final String PREFIX = "assets/arcade/assets/";

    private BundledAssets() { }

    public static Map<String, String> install(File apk, Path directory, Map<String, ?> previous)
            throws IOException {
        Map<String, String> installed = new HashMap<>();
        try (ZipFile zip = new ZipFile(apk)) {
            Enumeration<? extends ZipEntry> entries = zip.entries();
            while (entries.hasMoreElements()) {
                ZipEntry entry = entries.nextElement();
                if (entry.isDirectory() || !entry.getName().startsWith(PREFIX)) continue;
                String name = entry.getName().substring(PREFIX.length());
                Path target = directory.resolve(name).normalize();
                if (name.isEmpty() || !target.startsWith(directory) || target.equals(directory)) {
                    throw new IOException("Invalid asset path: " + entry.getName());
                }

                String key = entry.getCrc() + ":" + entry.getSize() + ":";
                Object last = previous.get(name);
                if (last instanceof String) {
                    try {
                        BasicFileAttributes actual = Files.readAttributes(target, BasicFileAttributes.class);
                        if (actual.isRegularFile() && actual.size() == entry.getSize()
                                && last.equals(key + actual.lastModifiedTime().toMillis())) {
                            installed.put(name, (String) last);
                            continue;
                        }
                    } catch (NoSuchFileException missing) {
                        // Re-extract just this asset.
                    }
                }

                Files.createDirectories(target.getParent());
                try (InputStream input = zip.getInputStream(entry)) {
                    replace(target, input);
                }
                installed.put(name, key + Files.getLastModifiedTime(target).toMillis());
            }
        }
        if (installed.isEmpty()) throw new IOException("No bundled arcade assets in APK");
        return installed;
    }

    public static void replace(Path target, InputStream input) throws IOException {
        Path temporary = Files.createTempFile(target.getParent(), ".arcade-", ".tmp");
        try {
            Files.copy(input, temporary, StandardCopyOption.REPLACE_EXISTING);
            Files.move(temporary, target, StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        } finally {
            Files.deleteIfExists(temporary);
        }
    }
}
