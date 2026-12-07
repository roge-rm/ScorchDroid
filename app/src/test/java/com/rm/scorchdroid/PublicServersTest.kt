package com.rm.scorchdroid

import org.junit.Assert.assertEquals
import org.junit.Assert.assertThrows
import org.junit.Test

class PublicServersTest {
    private fun entry(
        host: String = "\"1.2.3.4\"", name: String = "\"Test\"", v: String = "\"ew\"",
        port: String = "27270", extra: String = "",
    ) = """{"host":$host,"port":$port,"web":8080,"ws":"/ws","name":$name,"map":"Hills","players":2,"slots":8,"v":$v$extra}"""

    private fun parse(vararg entries: String) =
        parsePublicServers("""{"servers":[${entries.joinToString(",")}]}""")

    @Test fun readsAGoodEntry() {
        val s = parse(entry()).single()
        assertEquals(PublicServer("1.2.3.4", 27270, 8080, "Test", "Hills", 2, 8), s)
        assertEquals("http://1.2.3.4:8080/play/", s.webUrl())
        assertEquals(null, s.state)
        assertEquals(emptyList<PublicTank>(), s.tanks)
        assertEquals("Hills · 2/8 · 31 ms", rowDetail(ServerEntry(s, 31), true))
    }

    @Test fun skipsIpv6AndOddHosts() {
        assertEquals(0, parse(entry(host = "\"2001:db8::1\""), entry(host = "\"1.2.3\""),
            entry(host = "\"1.2.3.256\""), entry(host = "\"::ffff:1.2.3.4\"")).size)
    }

    @Test fun skipsBadEntries() {
        val good = entry()
        val rows = parse(
            entry(v = "\"zz\""),
            entry(port = "\"27270\""),
            entry(port = "0"),
            entry(name = "\"${"x".repeat(41)}\""),
            entry(name = "null"),
            entry(host = "\"evil.com/x\""),
            entry(extra = ",\"ws\":5").replace("\"ws\":\"/ws\",", ""),
            "5", "null",
            good,
        )
        assertEquals(1, rows.size)
    }

    @Test fun capsAt64() {
        assertEquals(64, parse(*Array(100) { entry() }).size)
    }

    @Test fun oddRepliesGiveNothingOrThrow() {
        assertEquals(0, parsePublicServers("""{"servers":5}""").size)
        assertEquals(0, parsePublicServers("[]").size)
        assertThrows(IllegalArgumentException::class.java) { parsePublicServers("<html>") }
        assertThrows(IllegalArgumentException::class.java) { parsePublicServers("""{"servers":[""") }
    }

    private val full = ""","state":"Playing","round":2,"rounds":10,"turn":3,"turns":5,"mod":"ScorchDroid","version":"1.2","humans":2,"bots":3,"uptime":8100,"locked":true,
        |"tanks":[{"name":"Ann","bot":false,"team":1,"score":50,"kills":2,"wins":1},{"name":"Rex","bot":true,"team":2,"score":90,"kills":4,"wins":0}]""".trimMargin().replace("\n", "")

    @Test fun readsTheOptionalFields() {
        val s = parse(entry(extra = full)).single()
        assertEquals("Playing", s.state)
        assertEquals(2, s.round); assertEquals(10, s.rounds)
        assertEquals(3, s.turn); assertEquals(5, s.turns)
        assertEquals("ScorchDroid", s.mod); assertEquals("1.2", s.version)
        assertEquals(2, s.humans); assertEquals(3, s.bots)
        assertEquals(8100L, s.uptime)
        assertEquals(true, s.locked)
        assertEquals(2, s.tanks.size)
        assertEquals(PublicTank("Rex", true, 2, 90, 4, 0), s.tanks[1])
        assertEquals("Hills · Playing 2/10 · 2 + 3 bots/8 · 12 ms", rowDetail(ServerEntry(s, 12), true))
        assertEquals("Rex", sortedTanks(s.tanks).first().name)
    }

    @Test fun badOptionalFieldsAreDroppedNotTheEntry() {
        val s = parse(entry(extra = ""","state":"${"x".repeat(21)}","round":-1,"rounds":"5","mod":"${"m".repeat(25)}",
            |"version":7,"humans":65,"bots":null,"uptime":-5,"locked":"yes","tanks":5""".trimMargin().replace("\n", ""))).single()
        assertEquals(PublicServer("1.2.3.4", 27270, 8080, "Test", "Hills", 2, 8), s)
    }

    @Test fun badTanksAreSkippedOneByOne() {
        val s = parse(entry(extra = ""","tanks":[5,{"name":""},{"name":"Ok","score":"x","team":9},{"name":"Fine","score":3}]""")).single()
        assertEquals(listOf(PublicTank("Ok", false, 0, 0, 0, 0), PublicTank("Fine", false, 0, 3, 0, 0)), s.tanks)
    }

    @Test fun capsTanksAt64() {
        val tanks = (1..70).joinToString(",") { """{"name":"p$it"}""" }
        assertEquals(64, parse(entry(extra = ""","tanks":[$tanks]""")).single().tanks.size)
    }

    private fun srv(name: String, players: Int, slots: Int = 8, locked: Boolean = false, humans: Int? = null) =
        PublicServer("1.1.1.1", 27270 + name.hashCode() % 1000, 8080, name, "m", players, slots,
            locked = locked, humans = humans)

    private val list = listOf(
        ServerEntry(srv("beta", 3), 80),
        ServerEntry(srv("Alpha", 8)),
        ServerEntry(srv("gamma", 0), 20),
        ServerEntry(srv("delta", 5, locked = true), noAnswer = true),
    )

    private fun names(sort: ServerSort, full: Boolean = false, empty: Boolean = false, locked: Boolean = false) =
        arrangeServers(list, sort, full, empty, locked).map { it.server.name }

    @Test fun sortsByPlayersPingAndName() {
        assertEquals(listOf("Alpha", "delta", "beta", "gamma"), names(ServerSort.PLAYERS))
        assertEquals(listOf("gamma", "beta", "Alpha", "delta"), names(ServerSort.PING))
        assertEquals(listOf("Alpha", "beta", "delta", "gamma"), names(ServerSort.NAME))
    }

    @Test fun hidesFullEmptyAndLocked() {
        assertEquals(listOf("delta", "beta", "gamma"), names(ServerSort.PLAYERS, full = true))
        assertEquals(listOf("Alpha", "delta", "beta"), names(ServerSort.PLAYERS, empty = true))
        assertEquals(listOf("Alpha", "beta", "gamma"), names(ServerSort.PLAYERS, locked = true))
    }

    @Test fun formatsUptimeAndNoAnswer() {
        assertEquals("40 min", formatUptime(2400))
        assertEquals("2 h 15 min", formatUptime(8100))
        assertEquals("3 d 4 h", formatUptime(3 * 86400L + 4 * 3600))
        assertEquals("m · 3/8 · no answer", rowDetail(ServerEntry(srv("x", 3), noAnswer = true), true))
        assertEquals("m · 3/8", rowDetail(ServerEntry(srv("x", 3)), false))
    }
}
