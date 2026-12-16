package com.nexoniarz.nexopass;

import com.nexoniarz.nexopass.core.VaultFiles;
import com.nexoniarz.nexopass.core.VaultFiles.Migration;

import java.io.IOException;
import java.nio.file.FileAlreadyExistsException;
import java.nio.file.Files;
import java.nio.file.Path;

public final class VaultFilesChecks {
    private static void check(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }

    public static void run(Path root, String name) throws IOException {
        var old = root.resolve(name);
        var accounts = root.resolve("accounts");
        var main = accounts.resolve("main");
        var target = main.resolve(name);
        var backup = main.resolve(name + ".bak");
        Files.writeString(old, "old vault");
        Files.writeString(root.resolve(name + ".bak"), "old backup");
        Files.createDirectories(accounts);
        Files.createFile(main);
        check(VaultFiles.migrate(old.toFile(), accounts.toFile()) == Migration.BLOCKED, "blocked migration");
        check(Files.readString(old).equals("old vault"), "original lost");
        Files.delete(main);
        Files.createDirectory(main);
        check(VaultFiles.migrate(old.toFile(), accounts.toFile()) == Migration.MOVED, "retry migration");
        check(Files.readString(backup).equals("old backup"), "missing backup");
        check(VaultFiles.migrate(old.toFile(), accounts.toFile()) == Migration.NONE, "repeat migration");
        try {
            VaultFiles.write(target.toFile(), new byte[0], true);
            throw new AssertionError("duplicate account accepted");
        } catch (FileAlreadyExistsException expected) {
            check(Files.readString(target).equals("old vault"), "duplicate account replaced vault");
        }
        VaultFiles.write(target.toFile(), "next".getBytes(), false);
        check(Files.readString(target).equals("next"), "replacement failed");
        check(Files.readString(backup).equals("old vault"), "previous contents lost");
        Files.delete(backup);
        Files.createDirectory(backup);
        Files.createFile(backup.resolve("occupied"));
        try {
            VaultFiles.write(target.toFile(), new byte[0], false);
            throw new AssertionError("replaced a nonempty directory");
        } catch (IOException expected) {
            check(Files.readString(target).equals("next"), "failed save changed the vault");
        }
        try (var paths = Files.list(main)) {
            check(paths.noneMatch(p -> p.toString().endsWith(".tmp")), "temporary file left behind");
        }
    }
}
