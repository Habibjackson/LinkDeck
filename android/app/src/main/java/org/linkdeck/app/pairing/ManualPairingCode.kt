package org.linkdeck.app.pairing

internal class ManualPairingCode private constructor(
    val fingerprintPrefix: String,
    val token: ByteArray,
) {
    companion object {
        private const val ALPHABET = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"

        fun parse(text: String): ManualPairingCode {
            require(text.length <= 64)
            val symbols = text.filterNot { it == '-' || it.isWhitespace() }
            require(symbols.length == 24)
            val bytes = ByteArray(15)
            for (block in 0 until 3) {
                var packed = 0L
                for (index in block * 8 until (block + 1) * 8) {
                    val digit = when (val symbol = symbols[index].uppercaseChar()) {
                        'O' -> 0
                        'I', 'L' -> 1
                        else -> ALPHABET.indexOf(symbol)
                    }
                    require(digit >= 0)
                    packed = (packed shl 5) or digit.toLong()
                }
                for (index in 0 until 5)
                    bytes[block * 5 + index] = (packed shr ((4 - index) * 8)).toByte()
            }
            return ManualPairingCode(bytes.take(10).joinToString("") { "%02x".format(it) },
                bytes.copyOfRange(10, bytes.size))
        }
    }
}
