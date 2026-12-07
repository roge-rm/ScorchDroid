package com.rm.scorchdroid

import java.net.HttpURLConnection
import java.net.InetSocketAddress
import java.net.Socket
import java.net.URL
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Semaphore
import kotlinx.coroutines.sync.withPermit
import kotlinx.coroutines.withContext

object PublicServerClient {
    private const val FETCH_TIMEOUT_MS = 5000
    private const val PING_TIMEOUT_MS = 1800
    private const val MAX_PINGS_AT_ONCE = 4
    private const val MAX_BYTES = 256 * 1024

    /**
     * Fetches the list and reports it through [onList], then pings each server and
     * reports every result through [onPing] (null for no answer) as it arrives.
     * Both callbacks run on the caller's dispatcher. Returns false if the list
     * couldn't be fetched.
     */
    suspend fun load(
        onList: (List<PublicServer>) -> Unit,
        onPing: (PublicServer, Int?) -> Unit,
    ): Boolean {
        val servers = withContext(Dispatchers.IO) {
            try {
                parsePublicServers(download())
            } catch (e: Exception) {
                null
            }
        } ?: return false
        onList(servers)
        val gate = Semaphore(MAX_PINGS_AT_ONCE)
        coroutineScope {
            for (s in servers) {
                launch {
                    val ms = gate.withPermit { withContext(Dispatchers.IO) { ping(s) } }
                    onPing(s, ms)
                }
            }
        }
        return true
    }

    private fun download(): String {
        val conn = URL(PUBLIC_SERVERS_URL).openConnection() as HttpURLConnection
        try {
            conn.connectTimeout = FETCH_TIMEOUT_MS
            conn.readTimeout = FETCH_TIMEOUT_MS
            if (conn.responseCode != 200) throw java.io.IOException("HTTP ${conn.responseCode}")
            val bytes = conn.inputStream.use { it.readNBytes(MAX_BYTES + 1) }
            if (bytes.size > MAX_BYTES) throw java.io.IOException("reply too long")
            return String(bytes, Charsets.UTF_8)
        } finally {
            conn.disconnect()
        }
    }

    private fun ping(s: PublicServer): Int? = try {
        val start = System.nanoTime()
        Socket().use { it.connect(InetSocketAddress(s.host, s.port), PING_TIMEOUT_MS) }
        ((System.nanoTime() - start) / 1_000_000).toInt()
    } catch (e: Exception) {
        null
    }
}
