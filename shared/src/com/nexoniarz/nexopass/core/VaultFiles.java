package com.nexoniarz.nexopass.core;

import java.io.File;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.channels.FileChannel;
import java.nio.channels.FileLock;
import java.nio.file.Files;
import java.nio.file.Path;

import static java.nio.file.StandardCopyOption.ATOMIC_MOVE;
import static java.nio.file.StandardCopyOption.REPLACE_EXISTING;
import static java.nio.file.StandardOpenOption.CREATE;
import static java.nio.file.StandardOpenOption.READ;
import static java.nio.file.StandardOpenOption.WRITE;

/** Filesystem operations shared by the Android and desktop vaults. */
public final class VaultFiles {
    private VaultFiles() {}

    public enum Migration { NONE, MOVED, BLOCKED }

    public interface Change<T> {
        T run() throws IOException;
    }

    /**
     * Runs a read-change-write cycle while no other NexoPass window does the same.
     * The lock file stays: deleting it would let two processes lock different files.
     */
    public static synchronized <T> T locked(File file, Change<T> change) throws IOException {
        Path target = file.toPath().toAbsolutePath();
        Files.createDirectories(target.getParent());
        try (FileChannel channel = FileChannel.open(target.resolveSibling(file.getName() + ".lock"), CREATE, READ, WRITE);
             FileLock lock = channel.lock()) {
            return change.run();
        }
    }

    /** Puts the bytes on the disk itself, so a power cut can't leave an empty file behind the rename. */
    private static void writeDurably(Path path, byte[] bytes) throws IOException {
        try (FileChannel channel = FileChannel.open(path, WRITE)) {
            ByteBuffer data = ByteBuffer.wrap(bytes);
            while (data.hasRemaining()) channel.write(data);
            channel.force(true);
        }
    }

    public static Migration migrate(File old, File accounts) {
        if (!old.isFile()) return Migration.NONE;
        Path main = accounts.toPath().resolve("main");
        Path target = main.resolve(old.getName());
        if (Files.isRegularFile(target)) return Migration.NONE;
        try {
            // Retry even if a previous attempt left an empty directory.
            Files.createDirectories(main);
            Files.move(old.toPath(), target);
        } catch (IOException e) {
            return Migration.BLOCKED;
        }
        Path backup = old.toPath().resolveSibling(old.getName() + ".bak");
        if (Files.isRegularFile(backup)) {
            try {
                Files.move(backup, main.resolve(backup.getFileName()));
            } catch (IOException ignored) {
                // Leave the original backup in place if its destination is occupied.
            }
        }
        return Migration.MOVED;
    }

    /** Publish only complete files. A new account must never replace another vault. */
    public static void write(File file, byte[] bytes, boolean createOnly) throws IOException {
        Path target = file.toPath().toAbsolutePath();
        Path dir = Files.createDirectories(target.getParent());
        Path tmp = Files.createTempFile(dir, "vault-", ".tmp");
        try {
            writeDurably(tmp, bytes);
            if (createOnly) {
                Files.move(tmp, target);
                return;
            }
            if (Files.isRegularFile(target)) {
                Path backup = Files.createTempFile(dir, "backup-", ".tmp");
                try {
                    Files.copy(target, backup, REPLACE_EXISTING);
                    Files.move(backup, target.resolveSibling(file.getName() + ".bak"), ATOMIC_MOVE, REPLACE_EXISTING);
                } finally {
                    Files.deleteIfExists(backup);
                }
            }
            Files.move(tmp, target, ATOMIC_MOVE, REPLACE_EXISTING);
        } finally {
            Files.deleteIfExists(tmp);
        }
    }
}
