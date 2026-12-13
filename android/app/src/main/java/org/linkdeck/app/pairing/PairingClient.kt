package org.linkdeck.app.pairing

import android.content.Context
import android.content.ContentValues
import android.net.Uri
import android.provider.OpenableColumns
import android.provider.MediaStore
import android.provider.DocumentsContract
import android.os.Environment
import android.webkit.MimeTypeMap
import org.json.JSONObject
import org.json.JSONArray
import org.linkdeck.app.protocol.EnvelopeCodec
import org.linkdeck.app.notifications.NotificationEvent
import org.linkdeck.app.notifications.PhoneNotification
import java.net.InetSocketAddress
import java.net.Socket
import java.io.File
import java.io.FileInputStream
import java.io.FileOutputStream
import java.io.IOException
import java.security.MessageDigest
import java.security.SecureRandom
import java.security.cert.X509Certificate
import java.util.Base64
import java.util.UUID
import java.time.Instant
import java.time.LocalDate
import java.time.ZoneId
import javax.net.ssl.SSLContext
import javax.net.ssl.SSLSocket
import javax.net.ssl.X509TrustManager

/** Blocking local-network TLS exchange; invoke only from a worker thread. */
class PairingClient {
    private val serverCapabilities = java.util.Collections.synchronizedMap(
        java.util.WeakHashMap<SSLSocket, Set<String>>())
    fun supportsPhoneControls(socket: SSLSocket): Boolean =
        serverCapabilities[socket]?.contains("phone.controls") == true

    data class DesktopShare(val id: String, val kind: String, val text: String)
    data class DesktopFile(val id: String, val fileName: String,
        val size: Long, val sha256: String)
    data class SelectedMediaRequest(val id: String, val assetId: String)

    private fun selectedMediaRequests(socket: SSLSocket,
        operation: String): List<SelectedMediaRequest> {
        val items = request(socket, operation, JSONObject())
            .body.getJSONArray("requests")
        require(items.length() <= 20)
        return (0 until items.length()).map { index ->
            val item = items.getJSONObject(index)
            SelectedMediaRequest(UUID.fromString(item.getString("id")).toString(),
                UUID.fromString(item.getString("assetId")).toString())
        }
    }

    fun selectedMediaImportRequests(socket: SSLSocket): List<SelectedMediaRequest> =
        selectedMediaRequests(socket, "media.import.list")

    fun selectedMediaPreviewRequests(socket: SSLSocket): List<SelectedMediaRequest> =
        selectedMediaRequests(socket, "media.preview.list")

    fun reportSelectedMediaUnavailable(desktop: TrustedDesktop,
        requestId: String, code: String) {
        require(code == "NOT_FOUND" || code == "PERMISSION_DENIED")
        openSession(desktop).use { socket ->
            request(socket, "media.import.fail", JSONObject()
                .put("id", UUID.fromString(requestId).toString())
                .put("code", code))
        }
    }

    fun reportSelectedMediaPreviewUnavailable(desktop: TrustedDesktop,
        requestId: String, code: String) {
        require(code == "NOT_FOUND" || code == "PERMISSION_DENIED"
            || code == "SIZE_LIMIT")
        openSession(desktop).use { socket ->
            request(socket, "media.preview.fail", JSONObject()
                .put("id", UUID.fromString(requestId).toString())
                .put("code", code))
        }
    }

    fun uploadSelectedMedia(desktop: TrustedDesktop,
        item: SelectedMediaCatalog.Item, thumbnailJpeg: ByteArray) {
        require(thumbnailJpeg.size <= 32768)
        openSession(desktop).use { socket ->
            uploadSelectedMedia(socket, item, thumbnailJpeg)
        }
    }

    fun uploadSelectedMedia(socket: SSLSocket,
        item: SelectedMediaCatalog.Item, thumbnailJpeg: ByteArray) {
        require(thumbnailJpeg.size <= 32768)
        request(socket, "media.catalog.upsert", JSONObject()
            .put("assetId", item.id)
            .put("fileName", item.fileName)
            .put("mime", item.mime)
            .put("size", item.size)
            .put("captureDate", item.captureDate)
            .put("thumbnailJpeg", Base64.getEncoder().encodeToString(thumbnailJpeg)))
    }

    fun clearSelectedMedia(desktop: TrustedDesktop) {
        openSession(desktop).use(::clearSelectedMedia)
    }

    fun clearSelectedMedia(socket: SSLSocket) {
        request(socket, "media.catalog.clear", JSONObject())
    }

    fun beginMediaSnapshot(socket: SSLSocket): String =
        request(socket, "media.catalog.begin", JSONObject()).body.getString("snapshotId")

    fun endMediaSnapshot(socket: SSLSocket, snapshotId: String) {
        request(socket, "media.catalog.end", JSONObject().put("snapshotId", snapshotId))
    }

    fun syncContacts(socket: SSLSocket, contacts: List<PhonePeople.Contact>,
        stillAllowed: () -> Boolean) {
        val snapshotId = request(socket, "people.contacts.begin", JSONObject())
            .body.getString("snapshotId")
        var entries = JSONArray()
        var batchBytes = 0
        fun flush() {
            if (entries.length() == 0) return
            check(stillAllowed()) { "Contact access ended during sync" }
            request(socket, "people.contacts.batch", JSONObject()
                .put("snapshotId", snapshotId).put("items", entries))
            entries = JSONArray()
            batchBytes = 0
        }
        for (contact in contacts) {
            val item = JSONObject().put("id", contact.id).put("name", contact.name)
                .put("numbers", JSONArray(contact.numbers))
                .put("photoPng", Base64.getEncoder().encodeToString(contact.photoPng))
            val bytes = item.toString().toByteArray(Charsets.UTF_8).size
            // Control frames are capped at 64 KiB, including envelope overhead.
            if (entries.length() >= 10 || batchBytes + bytes > 50000) flush()
            entries.put(item)
            batchBytes += bytes + 1
        }
        flush()
        check(stillAllowed()) { "Contact access ended during sync" }
        request(socket, "people.contacts.end", JSONObject().put("snapshotId", snapshotId))
    }

    fun clearContacts(socket: SSLSocket) {
        request(socket, "people.contacts.clear", JSONObject())
    }

    fun syncRecentCalls(socket: SSLSocket, calls: List<PhonePeople.RecentCall>) {
        val entries = JSONArray()
        for (call in calls.take(50)) entries.put(JSONObject()
            .put("id", call.id).put("name", call.name)
            .put("number", call.number).put("type", call.type)
            .put("atMs", call.atMs))
        request(socket, "people.calls.replace", JSONObject().put("items", entries))
    }

    fun supportsDesktopFiles(socket: SSLSocket): Boolean =
        serverCapabilities[socket]?.contains("transfer.receive") == true

    fun fetchDesktopFiles(desktop: TrustedDesktop): List<DesktopFile> =
        openSession(desktop).use { fetchDesktopFiles(it) }

    fun fetchDesktopFiles(socket: SSLSocket): List<DesktopFile> {
        val items = request(socket, "transfer.outgoing.list", JSONObject())
            .body.getJSONArray("items")
        require(items.length() <= 20)
        return (0 until items.length()).map { index ->
            val item = items.getJSONObject(index)
            val id = UUID.fromString(item.getString("id")).toString()
            val name = item.getString("fileName")
            val size = item.getLong("size")
            val sha256 = item.getString("sha256")
            require(name.isNotEmpty() && name != "." && name != ".."
                && name.toByteArray(Charsets.UTF_8).size <= 240
                && !name.contains('/') && !name.contains('\\')
                && name.none { Character.isISOControl(it) })
            require(size in 0..100_000_000_000L
                && sha256.matches(Regex("[0-9a-f]{64}")))
            DesktopFile(id, name, size, sha256)
        }
    }

    private fun digestFile(file: File, digest: MessageDigest) {
        FileInputStream(file).use { source ->
            val buffer = ByteArray(1024 * 1024)
            while (true) {
                val count = source.read(buffer)
                if (count < 0) break
                if (count > 0) digest.update(buffer, 0, count)
            }
        }
    }

    private fun hex(digest: MessageDigest): String =
        digest.digest().joinToString("") { "%02x".format(it) }

    fun downloadDesktopFile(context: Context, desktop: TrustedDesktop,
        file: DesktopFile, onProgress: (Long, Long) -> Unit): File =
        PhoneDownloadCache.duringDownload {
        val directory = File(context.getExternalFilesDir(null) ?: context.filesDir,
            "incoming")
        require(directory.isDirectory || directory.mkdirs()) { "Cannot prepare private inbox" }
        val id = UUID.fromString(file.id).toString()
        val partial = File(directory, "$id.part")
        val ready = File(directory, "$id.ready")
        if (ready.isFile && ready.length() == file.size) {
            val digest = MessageDigest.getInstance("SHA-256")
            digestFile(ready, digest)
            if (hex(digest) == file.sha256) return@duringDownload ready
            ready.delete()
        }
        if (partial.length() > file.size) partial.delete()
        val offset = partial.length()
        require(directory.usableSpace >= file.size - offset + 1024 * 1024) {
            "Not enough phone storage for the private download"
        }
        val digest = MessageDigest.getInstance("SHA-256")
        if (offset > 0) digestFile(partial, digest)
        openSession(desktop).use { socket ->
            socket.soTimeout = 30_000
            val accepted = request(socket, "transfer.outgoing.get", JSONObject()
                .put("fileId", id).put("offset", offset)).body
            require(accepted.getString("fileId") == id
                && accepted.getLong("offset") == offset
                && accepted.getLong("size") == file.size
                && accepted.getString("sha256") == file.sha256) {
                "Desktop file changed before download"
            }
            FileOutputStream(partial, true).use { target ->
                val buffer = ByteArray(1024 * 1024)
                var received = offset
                onProgress(received, file.size)
                while (received < file.size) {
                    val count = socket.inputStream.read(buffer, 0,
                        minOf(buffer.size.toLong(), file.size - received).toInt())
                    if (count <= 0) throw IOException("Desktop connection ended during download")
                    target.write(buffer, 0, count)
                    digest.update(buffer, 0, count)
                    received += count
                    onProgress(received, file.size)
                }
                target.fd.sync()
            }
        }
        if (hex(digest) != file.sha256) {
            partial.delete()
            error("Downloaded file failed SHA-256 verification")
        }
        require(partial.renameTo(ready)) { "Cannot finalize private download" }
        ready
    }

    internal fun clearIncompleteDownloads(context: Context): PhoneDownloadCache.Cleared {
        val directory = File(context.getExternalFilesDir(null) ?: context.filesDir,
            "incoming")
        return PhoneDownloadCache.clearIncomplete(directory)
    }

    fun publishDesktopFile(context: Context, file: DesktopFile, ready: File, selectedTree: Uri?): String {
        require(ready.isFile && ready.length() == file.size)
        if (selectedTree != null)
            return publishDesktopFileToFolder(context, selectedTree, file, ready)
        val resolver = context.contentResolver
        val extension = file.fileName.substringAfterLast('.', "").lowercase()
        val mime = MimeTypeMap.getSingleton().getMimeTypeFromExtension(extension)
            ?: "application/octet-stream"
        val values = ContentValues().apply {
            put(MediaStore.MediaColumns.DISPLAY_NAME, file.fileName)
            put(MediaStore.MediaColumns.MIME_TYPE, mime)
            put(MediaStore.MediaColumns.RELATIVE_PATH,
                Environment.DIRECTORY_DOWNLOADS + "/LinkDeck")
            put(MediaStore.MediaColumns.IS_PENDING, 1)
        }
        val uri = resolver.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, values)
            ?: error("Cannot create a pending Downloads entry")
        var publishedSuccessfully = false
        try {
            copyAndVerify(context, uri, ready, file.sha256)
            val published = ContentValues().apply {
                put(MediaStore.MediaColumns.IS_PENDING, 0)
            }
            require(resolver.update(uri, published, null, null) == 1) {
                "Cannot publish verified file"
            }
            publishedSuccessfully = true
            val actualName = runCatching {
                resolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME),
                    null, null, null)?.use {
                    if (it.moveToFirst()) it.getString(0) else null
                }
            }.getOrNull()
            return actualName ?: file.fileName
        } catch (failure: Exception) {
            if (!publishedSuccessfully) runCatching { resolver.delete(uri, null, null) }
            throw failure
        }
    }

    private fun copyAndVerify(context: Context, uri: Uri, ready: File,
        expectedHash: String) {
        val resolver = context.contentResolver
        val digest = MessageDigest.getInstance("SHA-256")
        resolver.openOutputStream(uri, "w")?.use { target ->
            FileInputStream(ready).use { source ->
                val buffer = ByteArray(1024 * 1024)
                while (true) {
                    val count = source.read(buffer)
                    if (count < 0) break
                    if (count == 0) continue
                    target.write(buffer, 0, count)
                    digest.update(buffer, 0, count)
                }
            }
            target.flush()
        } ?: error("Cannot write the phone destination")
        require(hex(digest) == expectedHash) { "Source changed while saving" }
        verifySavedDocument(context, uri, expectedHash)
    }

    private fun verifySavedDocument(context: Context, uri: Uri, expectedHash: String) {
        val resolver = context.contentResolver
        val storedDigest = MessageDigest.getInstance("SHA-256")
        resolver.openInputStream(uri)?.use { source ->
            val buffer = ByteArray(1024 * 1024)
            while (true) {
                val count = source.read(buffer)
                if (count < 0) break
                if (count > 0) storedDigest.update(buffer, 0, count)
            }
        } ?: error("Cannot verify the phone destination")
        require(hex(storedDigest) == expectedHash) {
            "Saved file failed SHA-256 verification"
        }
    }

    private fun publishDesktopFileToFolder(context: Context, tree: Uri,
        file: DesktopFile, ready: File): String {
        val resolver = context.contentResolver
        val parent = DocumentsContract.buildDocumentUriUsingTree(tree,
            DocumentsContract.getTreeDocumentId(tree))
        val extension = file.fileName.substringAfterLast('.', "").lowercase()
        val mime = MimeTypeMap.getSingleton().getMimeTypeFromExtension(extension)
            ?: "application/octet-stream"
        val temporary = DocumentsContract.createDocument(resolver, parent, mime,
            ".linkdeck-${file.id}.partial")
            ?: error("The selected folder cannot create a temporary file")
        var current = temporary
        try {
            copyAndVerify(context, temporary, ready, file.sha256)
            val finalName = SafePhoneFileName.forTransfer(file.fileName, file.id)
            val published = DocumentsContract.renameDocument(resolver, temporary,
                finalName) ?: error("The selected folder cannot safely finish the file")
            current = published
            verifySavedDocument(context, published, file.sha256)
            return runCatching {
                resolver.query(published, arrayOf(OpenableColumns.DISPLAY_NAME),
                    null, null, null)?.use {
                    if (it.moveToFirst()) it.getString(0) else null
                }
            }.getOrNull() ?: finalName
        } catch (failure: Exception) {
            runCatching { DocumentsContract.deleteDocument(resolver, current) }
            throw failure
        }
    }

    fun acknowledgeDesktopFile(desktop: TrustedDesktop, fileId: String) {
        openSession(desktop).use { socket ->
            request(socket, "transfer.outgoing.ack",
                JSONObject().put("fileId", UUID.fromString(fileId).toString()))
        }
    }

    fun clearVerifiedDownload(context: Context, fileId: String) {
        val id = UUID.fromString(fileId).toString()
        File(File(context.getExternalFilesDir(null) ?: context.filesDir, "incoming"),
            "$id.ready").delete()
    }


    fun exchangeClipboard(socket: SSLSocket, text: String?): String {
        require(serverCapabilities[socket]?.contains("clipboard.exchange") == true)
        val body = JSONObject()
        if (text != null) {
            require(text.isNotBlank() && text.toByteArray().size <= 16384)
            body.put("text", text)
        }
        val received = request(socket, "clipboard.exchange", body).body.getString("text")
        require(received.toByteArray().size <= 16384)
        return received
    }

    fun fetchDesktopShares(desktop: TrustedDesktop): List<DesktopShare> {
        return openSession(desktop).use { socket ->
            val items = request(socket, "share.outgoing.list", JSONObject())
                .body.getJSONArray("items")
            require(items.length() <= 2)
            (0 until items.length()).map { index ->
                val item = items.getJSONObject(index)
                val id = UUID.fromString(item.getString("id")).toString()
                val kind = item.getString("kind")
                val text = item.getString("text")
                require(kind == "text" || kind == "url")
                require(text.isNotEmpty() && text.toByteArray(Charsets.UTF_8).size <= 16384)
                DesktopShare(id, kind, text)
            }
        }
    }

    fun acknowledgeDesktopShare(desktop: TrustedDesktop, itemId: String) {
        openSession(desktop).use { socket ->
            request(socket, "share.outgoing.ack",
                JSONObject().put("itemId", UUID.fromString(itemId).toString()))
        }
    }

    data class PreparedDocument(
        val id: String,
        val uri: Uri,
        val fileName: String,
        val size: Long,
        val sha256: String,
        val purpose: String = "file",
        val captureDate: String = "",
        val assetId: String = "",
    )

    class PreviewTooLargeException : Exception("Preview exceeds 64 MiB")

    /** The desktop answered with a certificate other than the pinned one. */
    class DesktopIdentityMismatchException : java.security.cert.CertificateException(
        "Desktop certificate differs from the pairing invitation")

    companion object {
        const val IDENTITY_CHANGED_MESSAGE = "Desktop identity changed. Pair again."

        private fun fingerprintOf(certificate: X509Certificate): String =
            MessageDigest.getInstance("SHA-256").digest(certificate.encoded)
                .joinToString("") { "%02x".format(it) }

        /** TLS wraps trust failures, so the pin mismatch is found in the cause chain. */
        fun isIdentityMismatch(failure: Throwable): Boolean =
            generateSequence(failure) { it.cause }.take(8)
                .any { it is DesktopIdentityMismatchException }
    }

    fun prepareDocument(context: Context, uri: Uri, purpose: String = "file"): PreparedDocument {
        require(purpose == "file" || purpose == "photo" || purpose == "preview")
        val resolver = context.contentResolver
        var fileName = "shared-file"
        resolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use {
            if (it.moveToFirst())
                fileName = it.getString(0) ?: fileName
        }
        fileName = fileName.replace(Regex("[\\\\/\\p{Cntrl}]"), "_")
            .trim().ifEmpty { "shared-file" }
        while (fileName.toByteArray(Charsets.UTF_8).size > 240)
            fileName = fileName.dropLast(1)
        require(fileName != "." && fileName != "..")
        val digest = MessageDigest.getInstance("SHA-256")
        var size = 0L
        resolver.openInputStream(uri)?.use { source ->
            val buffer = ByteArray(1024 * 1024)
            while (true) {
                val count = source.read(buffer)
                if (count < 0) break
                if (count == 0) continue
                size += count
                if (purpose == "preview" && size > 64L * 1024 * 1024)
                    throw PreviewTooLargeException()
                require(size <= 100_000_000_000L) { "File exceeds the transfer limit" }
                digest.update(buffer, 0, count)
            }
        } ?: error("Cannot read the selected document")
        val hash = digest.digest().joinToString("") { "%02x".format(it) }
        val captureDate = if (purpose == "photo") {
            val dateTaken = try {
                resolver.query(uri, arrayOf(MediaStore.MediaColumns.DATE_TAKEN),
                    null, null, null)?.use { cursor ->
                    if (cursor.moveToFirst() && !cursor.isNull(0)) cursor.getLong(0) else null
                }
            } catch (_: IllegalArgumentException) {
                null
            } catch (_: SecurityException) {
                null
            }
            val today = LocalDate.now()
            val observed = dateTaken?.takeIf { it > 0 }?.let {
                Instant.ofEpochMilli(it).atZone(ZoneId.systemDefault()).toLocalDate()
            }
            (observed?.takeIf { it.year >= 2000 && !it.isAfter(today.plusDays(1)) }
                ?: today).toString()
        } else ""
        return PreparedDocument(UUID.randomUUID().toString(), uri, fileName, size, hash,
            purpose, captureDate)
    }

    fun sendDocument(context: Context, desktop: TrustedDesktop,
        document: PreparedDocument, onProgress: (Long, Long) -> Unit): String {
        return openSession(desktop).use { socket ->
            socket.soTimeout = 130_000 // Time for explicit desktop approval.
            val accepted = request(socket, "transfer.offer", JSONObject()
                .put("transferId", document.id)
                .put("fileName", document.fileName)
                .put("size", document.size)
                .put("sha256", document.sha256)
                .put("purpose", document.purpose)
                .put("captureDate", document.captureDate)
                .put("assetId", document.assetId))
            val offset = accepted.body.getLong("offset")
            require(offset in 0..document.size) { "Invalid desktop resume offset" }
            context.contentResolver.openInputStream(document.uri)?.use { source ->
                val buffer = ByteArray(1024 * 1024)
                var position = 0L
                while (position < offset) {
                    val count = source.read(buffer, 0, minOf(buffer.size.toLong(),
                        offset - position).toInt())
                    require(count > 0) { "Selected document changed before resume" }
                    position += count
                }
                onProgress(position, document.size)
                while (position < document.size) {
                    val count = source.read(buffer, 0, minOf(buffer.size.toLong(),
                        document.size - position).toInt())
                    require(count > 0) { "Selected document changed during transfer" }
                    socket.outputStream.write(buffer, 0, count)
                    position += count
                    onProgress(position, document.size)
                }
                require(source.read() < 0) { "Selected document size changed" }
                socket.outputStream.flush()
            } ?: error("Cannot reopen the selected document")
            socket.soTimeout = 30_000
            request(socket, "transfer.finish", JSONObject().put("transferId", document.id))
                .body.getString("savedName")
        }
    }
    fun enroll(code: PairingCode, phoneName: String,
        alternateAddresses: () -> List<PairingCode> = { emptyList() },
        onWaitingApproval: () -> Unit): TrustedDesktop {
        val (endpoint, connection) = connectForEnrollment(code, alternateAddresses)
        return connection.use { socket ->
            check(Instant.now().isBefore(code.expiresAt)) {
                "Pairing invitation expired. Create a new one on the desktop."
            }
            approveEnrollment(socket, endpoint.host, endpoint.port, phoneName, "token", code.token,
                onWaitingApproval)
        }
    }

    internal fun enrollManual(code: ManualPairingCode, phoneName: String,
        addresses: List<Pair<String, Int>>, onWaitingApproval: () -> Unit): TrustedDesktop {
        for ((host, port) in addresses.distinct().take(8)) {
            val socket = try {
                connectPinned(host, port, code.fingerprintPrefix)
            } catch (failure: Exception) {
                if (failure !is IOException && !isIdentityMismatch(failure)) throw failure
                continue
            }
            return socket.use {
                approveEnrollment(it, host, port, phoneName, "manualToken", code.token,
                    onWaitingApproval)
            }
        }
        throw IOException("No PC matched this code. Check that both devices are on the same network, or use the QR code.")
    }

    private fun approveEnrollment(socket: SSLSocket, host: String, port: Int, phoneName: String,
        tokenField: String, token: ByteArray, onWaitingApproval: () -> Unit): TrustedDesktop {
        val name = phoneName.take(80).ifBlank { "Android phone" }
        socket.soTimeout = 130_000
        val id = UUID.randomUUID().toString()
        send(socket, EnvelopeCodec.Envelope(
            kind = "request", id = id, operation = "pair.begin",
            body = JSONObject()
                .put(tokenField, Base64.getUrlEncoder().withoutPadding().encodeToString(token))
                .put("name", name)
                .put("platform", "android"),
        ))
        onWaitingApproval()
        val reply = read(socket)
        require(reply.requestId == id) { "Pairing response did not match the request" }
        if (reply.kind == "error")
            throw IllegalStateException(reply.body.optString("message", "Pairing declined"))
        require(reply.kind == "response") { "Unexpected pairing response" }
        val deviceId = UUID.fromString(reply.body.getString("deviceId")).toString()
        val certificate = socket.session.peerCertificates.first() as X509Certificate
        val trusted = TrustedDesktop(deviceId, host, port, fingerprintOf(certificate))
        socket.soTimeout = 10_000
        sendHello(socket, deviceId)
        return trusted
    }

    private fun connectForEnrollment(code: PairingCode, alternateAddresses: () -> List<PairingCode>):
        Pair<PairingCode, SSLSocket> {
        val firstFailure = try {
            return code to connect(code.host, code.port, code.certificateSha256)
        } catch (failure: Exception) {
            if (failure !is IOException && !isIdentityMismatch(failure)) throw failure
            failure
        }
        // Only retry TLS establishment. Once pair.begin is sent, the desktop owns the request.
        for (candidate in alternateAddresses().take(8)) {
            if (candidate.host == code.host && candidate.port == code.port) continue
            check(Instant.now().isBefore(code.expiresAt)) {
                "Pairing invitation expired. Create a new one on the desktop."
            }
            try {
                return candidate to connect(candidate.host, candidate.port, code.certificateSha256)
            } catch (failure: Exception) {
                if (failure !is IOException && !isIdentityMismatch(failure)) throw failure
            }
        }
        throw firstFailure
    }

    fun checkConnection(desktop: TrustedDesktop) {
        openSession(desktop).use { ping(it) }
    }

    fun openSession(desktop: TrustedDesktop, controls: Boolean = false): SSLSocket {
        val socket = connect(desktop.host, desktop.port, desktop.certificateSha256)
        try {
            socket.soTimeout = 10_000
            sendHello(socket, desktop.deviceId, controls)
            return socket
        } catch (failure: Exception) {
            socket.close()
            throw failure
        }
    }

    fun phoneStatus(socket: SSLSocket, status: JSONObject): JSONArray =
        request(socket, "phone.status", status).body.getJSONArray("commands")

    fun phoneControlResult(socket: SSLSocket, id: String, error: String) {
        request(socket, "phone.control.result", JSONObject().put("id", id).put("error", error))
    }

    fun ping(socket: SSLSocket) {
        val id = UUID.randomUUID().toString()
        send(socket, EnvelopeCodec.Envelope(kind = "request", id = id,
            operation = "session.ping"))
        val reply = read(socket)
        require(reply.kind == "response" && reply.requestId == id) {
            "Desktop did not acknowledge the connection"
        }
    }

    fun shareText(desktop: TrustedDesktop, value: String, kind: String) {
        require(kind == "text" || kind == "url")
        require(value.isNotEmpty() && value.toByteArray(Charsets.UTF_8).size <= 16384)
        openSession(desktop).use { socket ->
            val id = UUID.randomUUID().toString()
            send(socket, EnvelopeCodec.Envelope(kind = "request", id = id,
                operation = "share.text",
                body = JSONObject().put("contentType", kind).put("text", value)))
            val reply = read(socket)
            if (reply.kind == "error")
                throw IllegalStateException(reply.body.optString("message", "Share was declined"))
            require(reply.kind == "response" && reply.requestId == id
                && reply.body.getString("itemId") == id) {
                "Desktop did not acknowledge the shared content"
            }
        }
    }

    fun sendNotificationSnapshot(socket: SSLSocket, notifications: List<PhoneNotification>) {
        require(notifications.size <= 512)
        val snapshotId = request(socket, "notification.snapshot.begin", JSONObject())
            .body.getString("snapshotId")
        for (notification in notifications)
            sendNotificationUpsert(socket, notification)
        request(socket, "notification.snapshot.end",
            JSONObject().put("snapshotId", snapshotId))
    }

    fun sendNotificationEvent(socket: SSLSocket, event: NotificationEvent) {
        when (event) {
            is NotificationEvent.Upsert -> sendNotificationUpsert(socket, event.notification,
                event.id)
            is NotificationEvent.Remove -> request(socket, "notification.remove",
                JSONObject().put("sourceKey", event.sourceKey), event.id)
            NotificationEvent.Clear -> sendNotificationSnapshot(socket, emptyList())
            NotificationEvent.Resync -> Unit
        }
    }

    private fun sendNotificationUpsert(socket: SSLSocket, notification: PhoneNotification,
        id: String = UUID.randomUUID().toString()) {
        request(socket, "notification.upsert", JSONObject()
            .put("sourceKey", notification.sourceKey)
            .put("packageName", notification.packageName)
            .put("app", notification.app)
            .put("title", notification.title)
            .put("body", notification.body)
            .put("appIconPng", notification.appIconPng)
            .put("actions", notification.actions)
            .put("postedAtMs", notification.postedAtMs), id)
    }

    internal class OfferRejected(message: String) : IllegalStateException(message)

    private fun request(socket: SSLSocket, operation: String, body: JSONObject,
        id: String = UUID.randomUUID().toString()): EnvelopeCodec.Envelope {
        send(socket, EnvelopeCodec.Envelope(kind = "request", id = id,
            operation = operation, body = body))
        val reply = read(socket)
        if (reply.kind == "error") {
            val message = reply.body.optString("message", "Desktop rejected request")
            if (reply.requestId == id && operation == "transfer.offer" &&
                reply.body.optString("code") in setOf("CONFLICT", "PERMISSION_DENIED", "INVALID_REQUEST"))
                throw OfferRejected(message)
            throw IllegalStateException(message)
        }
        require(reply.kind == "response" && reply.requestId == id) {
            "Desktop did not acknowledge $operation"
        }
        return reply
    }

    private fun sendHello(socket: SSLSocket, deviceId: String, controls: Boolean = false) {
        send(socket, EnvelopeCodec.Envelope(
            kind = "hello", id = UUID.randomUUID().toString(),
            body = JSONObject().put("deviceId", deviceId)
                .put("capabilities", JSONArray().put("share.text").put("clipboard.exchange")
                    .put("notifications.forward").put("transfer.send")
                    .put("share.receive").put("transfer.receive")
                    .put("media.selected").put("media.preview")
                    .put("people.contacts").put("people.calls").apply { if (controls) { put("phone.controls"); put("phone.sync"); put("notifications.actions") } }),
        ))
        val reply = read(socket)
        require(reply.kind == "hello" && reply.body.getString("deviceId") == deviceId) {
            "Desktop did not confirm the paired identity"
        }
        val capabilities = reply.body.optJSONArray("capabilities") ?: JSONArray()
        serverCapabilities[socket] = (0 until capabilities.length()).map { capabilities.optString(it) }.toSet()
    }

    private fun connect(host: String, port: Int, fingerprint: String): SSLSocket {
        require(fingerprint.matches(Regex("[0-9a-f]{64}")))
        return connectPinned(host, port, fingerprint)
    }

    private fun connectPinned(host: String, port: Int, fingerprint: String): SSLSocket {
        val context = SSLContext.getInstance("TLSv1.3")
        val trust = PinnedTrustManager(fingerprint)
        context.init(AndroidIdentity.keyManagers(), arrayOf(trust), SecureRandom())
        val plain = Socket()
        try {
            plain.connect(InetSocketAddress(host, port), 5_000)
            // Bounds the handshake only; the session timeout is set below.
            plain.soTimeout = 5_000
            plain.tcpNoDelay = true
            val socket = context.socketFactory.createSocket(plain, host, port, true) as SSLSocket
            socket.enabledProtocols = arrayOf("TLSv1.3")
            socket.startHandshake()
            socket.soTimeout = 10_000
            return socket
        } catch (failure: Exception) {
            plain.close()
            // Closing a rejected handshake can end in a timeout that hides the
            // rejection, so the trust manager's own verdict decides.
            if (trust.mismatched && !isIdentityMismatch(failure))
                throw DesktopIdentityMismatchException().apply { initCause(failure) }
            throw failure
        }
    }

    private fun send(socket: SSLSocket, envelope: EnvelopeCodec.Envelope) {
        socket.outputStream.write(EnvelopeCodec.encode(envelope))
        socket.outputStream.flush()
    }

    private fun read(socket: SSLSocket): EnvelopeCodec.Envelope {
        return EnvelopeCodec.readFrame(socket.inputStream)
    }

    private class PinnedTrustManager(private val expected: String) : X509TrustManager {
        @Volatile var mismatched = false
            private set

        override fun checkClientTrusted(chain: Array<out X509Certificate>, authType: String) =
            throw UnsupportedOperationException("Client verification is not used here")

        override fun checkServerTrusted(chain: Array<out X509Certificate>, authType: String) {
            require(chain.size == 1) { "Unexpected desktop certificate chain" }
            chain[0].checkValidity()
            val actual = fingerprintOf(chain[0]).take(expected.length)
            val matched = MessageDigest.isEqual(actual.toByteArray(), expected.toByteArray())
            if (!matched) {
                mismatched = true
                throw DesktopIdentityMismatchException()
            }
        }

        override fun getAcceptedIssuers(): Array<X509Certificate> = emptyArray()
    }
}
