import io.github.jojitagamerhd.portable.BundledAssets;

import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.attribute.FileTime;
import java.util.Collections;
import java.util.Map;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

public final class BundledAssetsTest {
    private static void apk(Path path, int revision) throws Exception {
        try (ZipOutputStream zip = new ZipOutputStream(Files.newOutputStream(path))) {
            for (String name : new String[]{"fonts/menu", "music/theme"}) {
                zip.putNextEntry(new ZipEntry("assets/arcade/assets/" + name));
                zip.write(name.startsWith("music") ? revision : 1);
                zip.closeEntry();
            }
        }
    }

    private static void check(boolean expected, String message) {
        if (!expected) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        Path root = Files.createTempDirectory("arcade-asset-test");
        Path assets = root.resolve("assets"), source = root.resolve("package.zip");
        Path font = assets.resolve("fonts/menu"), music = assets.resolve("music/theme");
        apk(source, 1);
        Map<String, String> first = BundledAssets.install(source.toFile(), assets, Collections.emptyMap());
        check(first.size() == 2 && Files.readAllBytes(music)[0] == 1, "first install");

        // Set a known timestamp so a subsequent rewrite cannot go unnoticed.
        Files.setLastModifiedTime(font, FileTime.fromMillis(1000));
        String original = first.get("fonts/menu");
        first.put("fonts/menu", original.substring(0, original.lastIndexOf(':') + 1) + "1000");
        Map<String, String> again = BundledAssets.install(source.toFile(), assets, first);
        check(again.equals(first) && Files.getLastModifiedTime(font).toMillis() == 1000, "warm start");

        apk(source, 2);
        Map<String, String> updated = BundledAssets.install(source.toFile(), assets, again);
        check(Files.readAllBytes(music)[0] == 2 && Files.getLastModifiedTime(font).toMillis() == 1000,
                "upgrade changes only the modified asset");

        Files.delete(font);
        Files.write(music, new byte[0]);
        BundledAssets.install(source.toFile(), assets, updated);
        check(Files.readAllBytes(font)[0] == 1 && Files.readAllBytes(music)[0] == 2,
                "missing and truncated resources");
    }
}
