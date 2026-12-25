package org.standaloneisolation.app;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.Callable;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/**
 * A game that comes in the app itself (tools/setup): put into the app's own folder at its first start, as the game wants
 * files with names. assets/bundle/list.txt: "id X", then "file SIZE PATH" (it is assets/bundle/files/PATH) or "link PATH TARGET".
 */
final class Bundle {
    private static final String AT = "assets/bundle/";

    /** False: the app has none. Otherwise its files are in files/bundle, and its options in files/bundled.txt. */
    static boolean unpack(File apk, File files, File shared) throws Exception {
        final List<String[]> all = new ArrayList<>();
        final String options, id;
        try (ZipFile zip = new ZipFile(apk)) {
            final ZipEntry list = zip.getEntry(AT + "list.txt");
            if (list == null) return false;
            try (BufferedReader in = new BufferedReader(new InputStreamReader(zip.getInputStream(list), StandardCharsets.UTF_8))) {
                id = in.readLine();
                for (String line; (line = in.readLine()) != null;) all.add(line.split("\t"));
            }
            try (BufferedReader in = new BufferedReader(new InputStreamReader(zip.getInputStream(zip.getEntry(AT + "options.txt")), StandardCharsets.UTF_8))) {
                final StringBuilder text = new StringBuilder();
                for (String line; (line = in.readLine()) != null;) text.append(line.replace("{files}", files.getPath()).replace("{shared}", shared.getPath())).append('\n');
                options = text.toString();
            }
        }
        final File to = new File(files, "bundle"), done = new File(files, "bundle.id");
        if (done.exists() && new String(Files.readAllBytes(done.toPath()), StandardCharsets.UTF_8).equals(id)) return true;
        Files.deleteIfExists(done.toPath()); // (till all of it is there)
        long needed = 0;
        for (String[] one : all) if (one[0].equals("file") && new File(to, one[2]).length() != Long.parseLong(one[1])) needed += Long.parseLong(one[1]);
        files.mkdirs();
        if (needed > files.getUsableSpace()) throw new IOException("the game needs " + needed / 1000000 + " MB more, and " + files.getUsableSpace() / 1000000 + " are free");
        new File(files, "home").mkdirs();
        final AtomicInteger next = new AtomicInteger();
        final ExecutorService threads = Executors.newFixedThreadPool(4);
        final List<Future<Void>> parts = new ArrayList<>();
        for (int t = 0; t < 4; t++) parts.add(threads.submit((Callable<Void>) () -> {
            final byte[] some = new byte[1 << 20];
            try (ZipFile zip = new ZipFile(apk)) {
                for (int i; (i = next.getAndIncrement()) < all.size();) {
                    final String[] one = all.get(i);
                    final File file = new File(to, one[one[0].equals("file") ? 2 : 1]);
                    file.getParentFile().mkdirs();
                    if (one[0].equals("link")) {
                        Files.deleteIfExists(file.toPath());
                        Files.createSymbolicLink(file.toPath(), new File(to, one[2]).toPath());
                        continue;
                    }
                    try (InputStream in = zip.getInputStream(zip.getEntry(AT + "files/" + one[2])); FileOutputStream out = new FileOutputStream(file)) {
                        for (int n; (n = in.read(some)) > 0;) out.write(some, 0, n);
                    }
                    if (file.length() != Long.parseLong(one[1])) throw new IOException("not whole: " + one[2]);
                }
            }
            return null;
        }));
        threads.shutdown();
        for (Future<Void> part : parts) part.get();
        Files.write(new File(files, "bundled.txt").toPath(), options.getBytes(StandardCharsets.UTF_8));
        Files.write(done.toPath(), id.getBytes(StandardCharsets.UTF_8));
        return true;
    }

    private Bundle() {}
}
