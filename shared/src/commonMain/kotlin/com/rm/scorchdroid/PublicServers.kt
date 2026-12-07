package com.rm.scorchdroid

/** Where the public server list is served from. */
const val PUBLIC_SERVERS_URL = "https://play.hunke.ws/scorchdroid/servers"

/** Upstream's ScorchedProtocolVersion; the list only shows servers on the same one. */
const val PUBLIC_PROTOCOL_VERSION = "ew"

private const val MAX_TEXT = 40
private const val MAX_ROWS = 64

/** One player on a server. [team] is 0 when teams aren't in use. */
data class PublicTank(
    val name: String,
    val bot: Boolean,
    val team: Int,
    val score: Int,
    val kills: Int,
    val wins: Int,
)

/**
 * One row of the public list. [web] is the port of the server's own browser
 * page. Everything after [slots] is optional and null when the directory
 * didn't send it or sent it badly.
 */
data class PublicServer(
    val host: String,
    val port: Int,
    val web: Int,
    val name: String,
    val map: String,
    val players: Int,
    val slots: Int,
    val state: String? = null,
    val round: Int? = null,
    val rounds: Int? = null,
    val turn: Int? = null,
    val turns: Int? = null,
    val mod: String? = null,
    val version: String? = null,
    val humans: Int? = null,
    val bots: Int? = null,
    val uptime: Long? = null,
    val locked: Boolean = false,
    val tanks: List<PublicTank> = emptyList(),
) {
    /** The server's own copy of the browser game. */
    fun webUrl(): String = "http://$host:$web/play/"
}

/**
 * The directory's reply, as the rows worth showing: entries with a missing or
 * wrong-typed field, another protocol version or text over 40 characters are
 * skipped, and at most 64 are kept. Throws if the reply isn't JSON at all.
 */
fun parsePublicServers(text: String): List<PublicServer> {
    val root = MiniJson(text).parseDocument() as? Map<*, *> ?: return emptyList()
    val list = root["servers"] as? List<*> ?: return emptyList()
    val out = ArrayList<PublicServer>()
    for (item in list) {
        if (out.size >= MAX_ROWS) break
        val server = (item as? Map<*, *>)?.let { toPublicServer(it) } ?: continue
        out.add(server)
    }
    return out
}

private fun isIpv4(host: String): Boolean {
    val parts = host.split('.')
    return parts.size == 4 && parts.all { p ->
        p.length in 1..3 && p.all { it in '0'..'9' } && p.toInt() <= 255
    }
}

private fun toPublicServer(m: Map<*, *>): PublicServer? {
    fun text(key: String): String? {
        val s = m[key] as? String ?: return null
        if (s.isEmpty() || s.length > MAX_TEXT || s.any { it < ' ' || it == '\u007f' }) return null
        return s
    }
    fun int(key: String, low: Long, high: Long): Int? {
        val n = m[key] as? Long ?: return null
        return if (n in low..high) n.toInt() else null
    }
    val host = text("host") ?: return null
    // It goes into a link, and the game sockets are IPv4 only.
    if (!isIpv4(host)) return null
    if (text("v") != PUBLIC_PROTOCOL_VERSION) return null
    val ws = m["ws"]
    if (ws != null && (ws !is String || ws.length > MAX_TEXT)) return null
    val players = int("players", 0, 64) ?: return null
    val slots = int("slots", 1, 64) ?: return null
    return PublicServer(
        state = optText(m, "state", 20),
        round = optInt(m, "round", 0, 10000),
        rounds = optInt(m, "rounds", 0, 10000),
        turn = optInt(m, "turn", 0, 10000),
        turns = optInt(m, "turns", 0, 10000),
        mod = optText(m, "mod", 24),
        version = optText(m, "version", 16),
        humans = optInt(m, "humans", 0, 64),
        bots = optInt(m, "bots", 0, 64),
        uptime = (m["uptime"] as? Long)?.takeIf { it >= 0 },
        locked = m["locked"] == true,
        tanks = optTanks(m["tanks"]),
        host = host,
        port = int("port", 1, 65535) ?: return null,
        web = int("web", 1, 65535) ?: return null,
        name = text("name") ?: return null,
        map = text("map") ?: return null,
        players = players,
        slots = slots,
    )
}

private fun optText(m: Map<*, *>, key: String, max: Int): String? {
    val s = m[key] as? String ?: return null
    if (s.isEmpty() || s.length > max || s.any { it < ' ' || it == '\u007f' }) return null
    return s
}

private fun optInt(m: Map<*, *>, key: String, low: Long, high: Long): Int? {
    val n = m[key] as? Long ?: return null
    return if (n in low..high) n.toInt() else null
}

/** The player table: bad rows are skipped, and a bad list is no list. */
private fun optTanks(v: Any?): List<PublicTank> {
    val list = v as? List<*> ?: return emptyList()
    val out = ArrayList<PublicTank>()
    for (item in list) {
        if (out.size >= MAX_ROWS) break
        val m = item as? Map<*, *> ?: continue
        val name = optText(m, "name", 24) ?: continue
        val score = optInt(m, "score", Int.MIN_VALUE.toLong(), Int.MAX_VALUE.toLong()) ?: 0
        out.add(
            PublicTank(
                name = name,
                bot = m["bot"] == true,
                team = optInt(m, "team", 0, 4) ?: 0,
                score = score,
                kills = optInt(m, "kills", 0, Int.MAX_VALUE.toLong()) ?: 0,
                wins = optInt(m, "wins", 0, Int.MAX_VALUE.toLong()) ?: 0,
            )
        )
    }
    return out
}

/**
 * Just enough JSON for the list: objects, arrays, strings, integers (as Long),
 * other numbers (as Double), booleans and null. Nesting is capped.
 */
private class MiniJson(private val s: String) {
    private var i = 0

    fun parseDocument(): Any? {
        val v = value(0)
        ws()
        if (i != s.length) fail()
        return v
    }

    private fun fail(): Nothing = throw IllegalArgumentException("bad JSON at $i")

    private fun ws() {
        while (i < s.length && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) i++
    }

    private fun value(depth: Int): Any? {
        if (depth > 6) fail()
        ws()
        if (i >= s.length) fail()
        return when (val c = s[i]) {
            '{' -> obj(depth)
            '[' -> arr(depth)
            '"' -> str()
            't' -> word("true", true)
            'f' -> word("false", false)
            'n' -> word("null", null)
            else -> if (c == '-' || c in '0'..'9') num() else fail()
        }
    }

    private fun word(w: String, v: Any?): Any? {
        if (!s.startsWith(w, i)) fail()
        i += w.length
        return v
    }

    private fun obj(depth: Int): Map<String, Any?> {
        val m = HashMap<String, Any?>()
        i++
        ws()
        if (i < s.length && s[i] == '}') { i++; return m }
        while (true) {
            ws()
            if (i >= s.length || s[i] != '"') fail()
            val k = str()
            ws()
            if (i >= s.length || s[i] != ':') fail()
            i++
            m[k] = value(depth + 1)
            ws()
            if (i >= s.length) fail()
            if (s[i] == ',') { i++; continue }
            if (s[i] == '}') { i++; return m }
            fail()
        }
    }

    private fun arr(depth: Int): List<Any?> {
        val l = ArrayList<Any?>()
        i++
        ws()
        if (i < s.length && s[i] == ']') { i++; return l }
        while (true) {
            l.add(value(depth + 1))
            ws()
            if (i >= s.length) fail()
            if (s[i] == ',') { i++; continue }
            if (s[i] == ']') { i++; return l }
            fail()
        }
    }

    private fun str(): String {
        i++
        val b = StringBuilder()
        while (true) {
            if (i >= s.length) fail()
            val c = s[i++]
            when {
                c == '"' -> return b.toString()
                c == '\\' -> {
                    if (i >= s.length) fail()
                    when (val e = s[i++]) {
                        '"', '\\', '/' -> b.append(e)
                        'b' -> b.append('\b')
                        'n' -> b.append('\n')
                        'r' -> b.append('\r')
                        't' -> b.append('\t')
                        'f' -> b.append('\u000c')
                        'u' -> {
                            if (i + 4 > s.length) fail()
                            b.append(s.substring(i, i + 4).toIntOrNull(16)?.toChar() ?: fail())
                            i += 4
                        }
                        else -> fail()
                    }
                }
                else -> b.append(c)
            }
        }
    }

    private fun num(): Any {
        val start = i
        if (s[i] == '-') i++
        while (i < s.length && (s[i] in '0'..'9' || s[i] == '.' || s[i] == 'e' || s[i] == 'E' || s[i] == '+' || s[i] == '-')) i++
        val t = s.substring(start, i)
        return t.toLongOrNull() ?: t.toDoubleOrNull() ?: fail()
    }
}
