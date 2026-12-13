package org.linkdeck.app

import android.app.Application
import org.linkdeck.app.pairing.DownloadQueue

class LinkDeckApplication : Application() {
    internal val downloads by lazy { DownloadQueue(this) }
}
