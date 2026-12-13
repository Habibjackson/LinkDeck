package org.linkdeck.app.pairing

import android.content.Context
import android.os.Handler
import android.os.Looper
import org.linkdeck.app.pairing.DownloadJob.Phase
import org.linkdeck.app.LinkDeckApplication
import java.io.File
import java.io.IOException
import java.util.concurrent.Executors

/** One process-wide lane for both the Receive screen and the reconnect service. */
internal class DownloadQueue(private val context: Context) {
    private val jobs = context.getSharedPreferences("approved-downloads", Context.MODE_PRIVATE)
    private val legacy = context.getSharedPreferences("saved_desktop_files", Context.MODE_PRIVATE)
    private val store = TrustedDesktopStore(context)
    private val destination = PhoneSaveDestination(context)
    private val worker = Executors.newSingleThreadExecutor()
    private val main = Handler(Looper.getMainLooper())
    private val active = mutableSetOf<String>()
    private val paused = mutableSetOf<String>()
    private val listeners = mutableSetOf<(String, Status) -> Unit>()
    private val states = mutableMapOf<String, Status>()

    data class Status(val phase: Phase?, val busy: Boolean = false, val received: Long = 0,
        val savedName: String? = null)

    fun observe(listener: (String, Status) -> Unit) { listeners.add(listener) }
    fun remove(listener: (String, Status) -> Unit) { listeners.remove(listener) }

    private fun report(id: String, status: Status) {
        main.post {
            if (status.phase == null) states.remove(id) else states[id] = status
            listeners.forEach { it(id, status) }
        }
    }

    private fun read(id: String): DownloadJob? = jobs.getString(id, null)?.let(DownloadJob::decode)

    @Synchronized private fun persist(job: DownloadJob) {
        check(store.current()?.let(job::belongsTo) == true)
        check(jobs.edit().putString(job.file.id, job.encode()).commit())
    }

    fun pending(desktop: TrustedDesktop): List<DownloadJob> =
        jobs.all.values.mapNotNull { value ->
            (value as? String)?.let { runCatching { DownloadJob.decode(it) }.getOrNull() }
        }.filter { it.belongsTo(desktop) }

    private fun alreadySaved(id: String) = id in legacy.getStringSet("ids", emptySet()).orEmpty()

    fun status(desktop: TrustedDesktop, file: PairingClient.DesktopFile): Status {
        val job = read(file.id)?.takeIf { it.belongsTo(desktop) && it.file == file }
        if (job != null) return states[file.id]?.takeIf { it.busy || it.phase == job.phase }
            ?: Status(job.phase, received = partialBytes(file))
        return Status(if (alreadySaved(file.id)) Phase.CONFIRM else null)
    }

    private fun partialBytes(file: PairingClient.DesktopFile): Long {
        val root = context.getExternalFilesDir(null) ?: context.filesDir
        return File(root, "incoming/${file.id}.part").length().coerceIn(0L, file.size)
    }

    @Synchronized fun pause(id: String) {
        val job = read(id) ?: return
        if (job.phase != Phase.DOWNLOAD) return
        persist(job.copy(phase = Phase.PAUSED))
        if (id in active) paused.add(id) else report(id, Status(Phase.PAUSED, received = partialBytes(job.file)))
    }

    @Synchronized fun forgetDesktop() {
        paused.addAll(active)
        jobs.edit().clear().apply()
        legacy.edit().clear().apply()
        states.clear()
    }

    /** Only a tap can create an approval or restart a paused job. */
    @Synchronized fun approve(desktop: TrustedDesktop, file: PairingClient.DesktopFile,
        confirmOnly: Boolean = false) {
        if (file.id in active || store.current() != desktop) return
        val previous = read(file.id)?.takeIf { it.belongsTo(desktop) && it.file == file }
        val confirm = previous?.phase == Phase.CONFIRM || alreadySaved(file.id) ||
            (confirmOnly && previous?.phase == Phase.PUBLISHING)
        val job = DownloadJob(desktop.deviceId, desktop.certificateSha256, file,
            if (confirm) "" else destination.selectedTree()?.toString().orEmpty(),
            if (confirm) Phase.CONFIRM else Phase.DOWNLOAD)
        persist(job)
        schedule(desktop, job)
    }

    /** Called only with an authenticated list. Never infer consent from a queued file. */
    @Synchronized fun reconcile(desktop: TrustedDesktop, files: List<PairingClient.DesktopFile>) {
        if (store.current() != desktop) return
        for (job in pending(desktop)) {
            val id = job.file.id
            if (id in active) continue
            val offer = files.find { it.id == id }
            if (offer == null || offer != job.file) {
                if (offer == null && files.size == 20) continue // possibly outside the page
                jobs.edit().remove(id).apply()
                PairingClient().clearVerifiedDownload(context, id)
                report(id, Status(null))
                continue
            }
            val folder = if (job.phase == Phase.CONFIRM) "" else
                runCatching { destination.selectedTree()?.toString().orEmpty() }.getOrNull()
            if (folder != null && job.canResume(desktop, offer, folder)) {
                schedule(desktop, job)
            } else if (job.phase == Phase.DOWNLOAD) {
                persist(job.copy(phase = Phase.PAUSED))
                report(id, Status(Phase.PAUSED, received = partialBytes(job.file)))
            }
        }
    }

    private fun schedule(desktop: TrustedDesktop, job: DownloadJob) {
        val id = job.file.id
        if (!active.add(id)) return
        report(id, Status(job.phase, busy = true))
        worker.execute {
            try {
                runJob(desktop, job)
            } finally {
                synchronized(this) {
                    active.remove(id)
                    paused.remove(id)
                }
            }
        }
    }

    @Synchronized private fun checkActive(job: DownloadJob) {
        check(job.file.id !in paused && store.current()?.let(job::belongsTo) == true)
    }

    private fun runJob(desktop: TrustedDesktop, initial: DownloadJob) {
        val file = initial.file
        val client = PairingClient()
        var job = initial
        var name = file.fileName
        try {
            checkActive(job)
            if (job.phase == Phase.DOWNLOAD) {
                var percent = -1L
                val ready = client.downloadDesktopFile(context, desktop, file) { received, total ->
                    checkActive(job)
                    val value = if (total == 0L) 100 else received * 100 / total
                    if (value != percent) {
                        percent = value
                        report(file.id, Status(Phase.DOWNLOAD, true, received))
                    }
                }
                val tree = destination.selectedTree()
                check(job.folder == tree?.toString().orEmpty())
                synchronized(this) {
                    checkActive(job)
                    job = job.copy(phase = Phase.PUBLISHING)
                    persist(job)
                }
                report(file.id, Status(Phase.PUBLISHING, true, file.size))
                // A process death here leaves PUBLISHING. Ask the user to check the
                // destination before retrying, since a provider may already have saved it.
                name = try {
                    client.publishDesktopFile(context, file, ready, tree)
                } catch (failure: Exception) {
                    job = job.copy(phase = Phase.PAUSED)
                    persist(job)
                    throw failure
                }
                persist(job.copy(phase = Phase.CONFIRM))
                job = job.copy(phase = Phase.CONFIRM)
            }
            report(file.id, Status(Phase.CONFIRM, true))
            checkActive(job)
            client.acknowledgeDesktopFile(desktop, file.id)
            jobs.edit().remove(file.id).apply()
            if (alreadySaved(file.id)) legacy.edit().putStringSet("ids",
                legacy.getStringSet("ids", emptySet()).orEmpty() - file.id).apply()
            client.clearVerifiedDownload(context, file.id)
            report(file.id, Status(null, savedName = name))
        } catch (failure: Exception) {
            if (store.current()?.let(job::belongsTo) != true) return
            if (job.phase == Phase.DOWNLOAD) {
                if (synchronized(this) { file.id in paused }) {
                    job = job.copy(phase = Phase.PAUSED)
                } else if (failure !is IOException) {
                    job = job.copy(phase = Phase.PAUSED)
                    persist(job)
                }
            }
            report(file.id, Status(job.phase, received = partialBytes(file)))
        }
    }

    companion object {
        fun get(context: Context): DownloadQueue =
            (context.applicationContext as LinkDeckApplication).downloads
    }
}
