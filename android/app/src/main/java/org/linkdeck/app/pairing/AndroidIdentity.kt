package org.linkdeck.app.pairing

import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import java.math.BigInteger
import java.security.KeyPairGenerator
import java.security.KeyStore
import java.security.SecureRandom
import java.security.spec.ECGenParameterSpec
import java.util.Date
import javax.net.ssl.KeyManager
import javax.net.ssl.KeyManagerFactory
import javax.security.auth.x500.X500Principal

/** The private client-authentication key remains in this app's Android Keystore. */
internal object AndroidIdentity {
    private const val ALIAS = "linkdeck-client-v2"

    fun keyManagers(): Array<KeyManager> {
        val store = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
        if (!store.containsAlias(ALIAS)) {
            // v1 omitted DIGEST_NONE and could not complete a TLS client handshake.
            if (store.containsAlias("linkdeck-client-v1"))
                store.deleteEntry("linkdeck-client-v1")
            val serial = ByteArray(16).also { SecureRandom().nextBytes(it) }
            val spec = KeyGenParameterSpec.Builder(
                ALIAS, KeyProperties.PURPOSE_SIGN or KeyProperties.PURPOSE_VERIFY,
            )
                .setAlgorithmParameterSpec(ECGenParameterSpec("secp256r1"))
                .setDigests(KeyProperties.DIGEST_NONE, KeyProperties.DIGEST_SHA256)
                .setCertificateSubject(X500Principal("CN=LinkDeck Android"))
                .setCertificateSerialNumber(BigInteger(1, serial))
                .setCertificateNotBefore(Date(System.currentTimeMillis() - 60_000))
                .setCertificateNotAfter(Date(System.currentTimeMillis() + 10L * 365 * 24 * 3600_000))
                .build()
            KeyPairGenerator.getInstance(KeyProperties.KEY_ALGORITHM_EC, "AndroidKeyStore")
                .apply { initialize(spec) }.generateKeyPair()
        }
        val factory = KeyManagerFactory.getInstance(KeyManagerFactory.getDefaultAlgorithm())
        factory.init(store, null)
        return factory.keyManagers
    }
}
