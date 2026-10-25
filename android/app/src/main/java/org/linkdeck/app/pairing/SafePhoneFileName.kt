package org.linkdeck.app.pairing

/** A distinct final name for a document provider that may resolve name conflicts itself. */
internal object SafePhoneFileName {
    fun forTransfer(fileName: String, transferId: String): String {
        require(fileName.isNotEmpty() && fileName != "." && fileName != ".."
            && !fileName.contains('/') && !fileName.contains('\\')
            && fileName.none { Character.isISOControl(it) }
            && fileName.toByteArray(Charsets.UTF_8).size <= 240)
        val extensionStart = fileName.lastIndexOf('.').takeIf { it > 0 } ?: fileName.length
        val suffix = " (${transferId.take(8)})"
        val candidateExtension = fileName.substring(extensionStart)
        val extension = candidateExtension.takeIf {
            it.toByteArray(Charsets.UTF_8).size <= 32
        } ?: ""
        var stem = if (extension.isEmpty()) fileName else fileName.substring(0, extensionStart)
        while ((stem + suffix + extension).toByteArray(Charsets.UTF_8).size > 240)
            stem = stem.dropLast(1)
        return stem + suffix + extension
    }
}
