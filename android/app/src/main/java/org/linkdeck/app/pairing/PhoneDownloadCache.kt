package org.linkdeck.app.pairing

import java.io.File
import java.io.IOException
import java.util.concurrent.locks.ReentrantReadWriteLock
import kotlin.concurrent.read
import kotlin.concurrent.write

/** Keeps user-initiated cleanup from deleting a partial file being downloaded. */
internal object PhoneDownloadCache {
    data class Cleared(val files: Int, val bytes: Long)

    private val lock = ReentrantReadWriteLock()
    private val partialName = Regex(
        "[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}\\.part",
    )

    fun <T> duringDownload(block: () -> T): T = lock.read(block)

    fun clearIncomplete(directory: File): Cleared = lock.write {
        if (!directory.exists()) return@write Cleared(0, 0)
        require(directory.isDirectory) { "Phone download cache is not a directory" }
        val entries = directory.listFiles() ?: throw IOException("Cannot list phone download cache")
        var files = 0
        var bytes = 0L
        for (entry in entries) {
            if (!partialName.matches(entry.name) || !entry.isFile) continue
            val size = entry.length()
            if (!entry.delete()) throw IOException("Cannot remove an incomplete download")
            files++
            bytes += size
        }
        Cleared(files, bytes)
    }
}
