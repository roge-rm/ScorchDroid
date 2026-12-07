package com.rm.scorchdroid

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Lock
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp

enum class ServerSort(val label: String) { PLAYERS("Players"), PING("Ping"), NAME("Name") }

/** A listed server and its ping. Both null and [noAnswer] false means still being pinged. */
data class ServerEntry(
    val server: PublicServer,
    val pingMs: Int? = null,
    val noAnswer: Boolean = false,
)

/** Who is on the server: the directory's count unless it split humans and bots. */
fun PublicServer.playerCount(): Int =
    if (humans != null || bots != null) (humans ?: 0) + (bots ?: 0) else players

fun PublicServer.key(): String = "$host:$port"

/** Hides what the toggles say to hide, then sorts. Ties go by name. */
fun arrangeServers(
    entries: List<ServerEntry>,
    sort: ServerSort,
    hideFull: Boolean,
    hideEmpty: Boolean,
    hideLocked: Boolean = false,
): List<ServerEntry> {
    val shown = entries.filter { e ->
        val s = e.server
        !(hideFull && s.playerCount() >= s.slots) &&
            !(hideEmpty && (s.humans ?: s.players) == 0) &&
            !(hideLocked && s.locked)
    }
    val byName = compareBy<ServerEntry> { it.server.name.lowercase() }
    val order = when (sort) {
        ServerSort.PLAYERS -> compareByDescending<ServerEntry> { it.server.playerCount() }.then(byName)
        // Servers without a ping, answered or not, go last.
        ServerSort.PING -> compareBy<ServerEntry> { it.pingMs ?: Int.MAX_VALUE }.then(byName)
        ServerSort.NAME -> byName
    }
    return shown.sortedWith(order)
}

/** "2 + 3 bots/8", or "2/8" when there are no bots or no split. */
fun playersText(s: PublicServer): String {
    val h = s.humans
    val b = s.bots
    return if (h != null && b != null && b > 0) "$h + $b bots/${s.slots}" else {
        val n = if (h != null && b != null) h else s.players
        "$n/${s.slots}"
    }
}

/** "Playing 2/10", or just the state, or nothing. */
fun stateText(s: PublicServer): String? {
    val st = s.state
    val r = s.round
    val rs = s.rounds
    val progress = if (r != null && rs != null) "$r/$rs" else null
    return when {
        st != null && progress != null -> "$st $progress"
        st != null -> st
        else -> progress?.let { "Round $it" }
    }
}

/** "2 h 15 min", "40 min", "3 d 4 h". */
fun formatUptime(seconds: Long): String {
    val min = seconds / 60
    val h = min / 60
    val d = h / 24
    return when {
        d > 0 -> "$d d ${h % 24} h"
        h > 0 -> "$h h ${min % 60} min"
        else -> "$min min"
    }
}

/** The second line of a list row. */
fun rowDetail(e: ServerEntry, showPing: Boolean): String {
    val parts = ArrayList<String>()
    parts.add(e.server.map)
    stateText(e.server)?.let { parts.add(it) }
    parts.add(playersText(e.server))
    if (showPing) {
        parts.add(
            when {
                e.noAnswer -> "no answer"
                e.pingMs != null -> "${e.pingMs} ms"
                else -> "..."
            }
        )
    }
    return parts.joinToString(" · ")
}

/** Highest score first, ties by name. */
fun sortedTanks(tanks: List<PublicTank>): List<PublicTank> =
    tanks.sortedWith(compareByDescending<PublicTank> { it.score }.thenBy { it.name.lowercase() })

/** What the browser screen shows. Platforms fill it in as the list and the pings arrive. */
class ServerBrowserState {
    var loading by mutableStateOf(true)
    var failed by mutableStateOf(false)
    var entries by mutableStateOf<List<ServerEntry>>(emptyList())
    var sort by mutableStateOf(ServerSort.PLAYERS)
    var hideFull by mutableStateOf(false)
    var hideEmpty by mutableStateOf(false)
    var hideLocked by mutableStateOf(false)
    var selectedKey by mutableStateOf<String?>(null)

    fun start() {
        loading = true
        failed = false
        entries = emptyList()
    }

    fun setList(servers: List<PublicServer>) {
        entries = servers.map { ServerEntry(it) }
        loading = false
    }

    fun fail() {
        loading = false
        failed = true
    }

    fun setPing(server: PublicServer, ms: Int?) {
        entries = entries.map {
            if (it.server.key() == server.key()) ServerEntry(it.server, ms, ms == null) else it
        }
    }
}

@Composable
fun ServerBrowserScreen(
    state: ServerBrowserState,
    showPing: Boolean,
    actionLabel: String,
    onAction: (PublicServer) -> Unit,
    onRefresh: () -> Unit,
    onBack: () -> Unit,
) {
    val shown = arrangeServers(state.entries, state.sort, state.hideFull, state.hideEmpty, state.hideLocked)
    val selected = state.entries.firstOrNull { it.server.key() == state.selectedKey }
    Box(
        Modifier
            .fillMaxSize()
            .background(Brush.verticalGradient(listOf(MenuTop, MenuBottom)))
            .padding(horizontal = 16.dp, vertical = 10.dp)
    ) {
        BoxWithConstraints(Modifier.fillMaxSize()) {
            val wide = maxWidth > 640.dp && maxWidth > maxHeight
            val detailsOnly = !wide && selected != null
            Column(Modifier.fillMaxSize()) {
                if (detailsOnly) {
                    TextButton(onClick = { state.selectedKey = null }) { Text("Back to list", color = MenuAccent) }
                    Details(selected!!, showPing, actionLabel, onAction, Modifier.weight(1f))
                } else {
                    Header(state, shown.size, showPing, onRefresh)
                    Row(Modifier.weight(1f).fillMaxWidth()) {
                        Box(Modifier.weight(1f).fillMaxSize()) {
                            ListBody(state, shown, showPing, onRefresh)
                        }
                        if (wide) {
                            Spacer(Modifier.width(16.dp))
                            Box(Modifier.weight(1f).fillMaxSize()) {
                                if (selected != null) {
                                    Details(selected, showPing, actionLabel, onAction, Modifier.fillMaxSize())
                                }
                            }
                        }
                    }
                    TextButton(onClick = onBack) { Text("Back", color = MenuAccent) }
                }
            }
        }
    }
}

@Composable
private fun Header(state: ServerBrowserState, count: Int, showPing: Boolean, onRefresh: () -> Unit) {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Text(
            "Browse Servers",
            color = Color.White,
            style = MaterialTheme.typography.titleLarge,
            fontWeight = FontWeight.Bold,
            modifier = Modifier.weight(1f),
        )
        if (!state.loading && !state.failed) {
            Text(
                if (count == 1) "1 server" else "$count servers",
                color = Color.White.copy(alpha = 0.7f),
                style = MaterialTheme.typography.bodyMedium,
            )
        }
        TextButton(onClick = onRefresh, enabled = !state.loading) { Text("Refresh", color = MenuAccent) }
    }
    Row(
        Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        Text("Sort", color = Color.White.copy(alpha = 0.6f), style = MaterialTheme.typography.bodySmall)
        ServerSort.entries.filter { showPing || it != ServerSort.PING }.forEach { s ->
            Chip(s.label, state.sort == s) { state.sort = s }
        }
        Spacer(Modifier.width(6.dp))
        Chip("Hide full", state.hideFull) { state.hideFull = !state.hideFull }
        Chip("Hide empty", state.hideEmpty) { state.hideEmpty = !state.hideEmpty }
        Chip("Hide locked", state.hideLocked) { state.hideLocked = !state.hideLocked }
    }
    Spacer(Modifier.height(6.dp))
}

@Composable
private fun Chip(label: String, on: Boolean, onClick: () -> Unit) {
    val shape = RoundedCornerShape(16.dp)
    Text(
        label,
        color = if (on) Color.White else Color.White.copy(alpha = 0.7f),
        style = MaterialTheme.typography.labelLarge,
        modifier = Modifier
            .clip(shape)
            .background(if (on) MenuAccent.copy(alpha = 0.35f) else Color.White.copy(alpha = 0.06f))
            .clickable(onClick = onClick)
            .padding(horizontal = 12.dp, vertical = 7.dp),
    )
}

@Composable
private fun ListBody(
    state: ServerBrowserState,
    shown: List<ServerEntry>,
    showPing: Boolean,
    onRefresh: () -> Unit,
) {
    when {
        state.loading && state.entries.isEmpty() -> Centered {
            CircularProgressIndicator(color = MenuAccent)
            Spacer(Modifier.height(12.dp))
            Text("Looking for servers...", color = Color.White.copy(alpha = 0.75f))
        }
        state.failed -> Centered {
            Text("Couldn't reach the server list", color = Color.White.copy(alpha = 0.75f))
            TextButton(onClick = onRefresh) { Text("Refresh", color = MenuAccent) }
        }
        shown.isEmpty() -> Centered {
            Text(
                if (state.entries.isEmpty()) "No servers" else "No servers match",
                color = Color.White.copy(alpha = 0.75f),
            )
        }
        else -> LazyColumn(Modifier.fillMaxSize()) {
            items(shown, key = { it.server.key() }) { e -> ServerRow(e, showPing, e.server.key() == state.selectedKey) {
                state.selectedKey = e.server.key()
            } }
        }
    }
}

@Composable
private fun Centered(content: @Composable () -> Unit) {
    Column(
        Modifier.fillMaxSize(),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.Center,
    ) { content() }
}

@Composable
private fun ServerRow(e: ServerEntry, showPing: Boolean, selected: Boolean, onClick: () -> Unit) {
    val fade = if (e.noAnswer) 0.4f else 1f
    Row(
        Modifier
            .fillMaxWidth()
            .padding(vertical = 3.dp)
            .clip(RoundedCornerShape(10.dp))
            .background(MenuAccent.copy(alpha = if (selected) 0.32f else 0.14f))
            .clickable(onClick = onClick)
            .padding(horizontal = 14.dp, vertical = 10.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(Modifier.weight(1f)) {
            Text(
                e.server.name,
                color = Color.White.copy(alpha = fade),
                style = MaterialTheme.typography.titleMedium,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
            Text(
                rowDetail(e, showPing),
                color = Color.White.copy(alpha = 0.65f * fade),
                style = MaterialTheme.typography.bodySmall,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
        }
        if (e.server.locked) {
            Icon(
                Icons.Filled.Lock,
                contentDescription = "Needs a password",
                tint = Color.White.copy(alpha = 0.6f * fade),
                modifier = Modifier.padding(start = 8.dp).size(16.dp),
            )
        }
    }
}

@Composable
private fun Details(
    e: ServerEntry,
    showPing: Boolean,
    actionLabel: String,
    onAction: (PublicServer) -> Unit,
    modifier: Modifier,
) {
    val s = e.server
    Column(modifier.verticalScroll(rememberScrollState())) {
        Text(s.name, color = Color.White, style = MaterialTheme.typography.titleLarge, fontWeight = FontWeight.Bold)
        Spacer(Modifier.height(6.dp))
        Fact("Map", s.map)
        stateText(s)?.let { Fact("State", it) }
        if (s.turn != null && s.turns != null) Fact("Turn", "${s.turn}/${s.turns}")
        Fact("Players", playersText(s))
        s.mod?.let { Fact("Mod", it) }
        s.version?.let { Fact("Version", it) }
        s.uptime?.let { Fact("Up for", formatUptime(it)) }
        if (showPing) {
            Fact("Ping", if (e.noAnswer) "no answer" else e.pingMs?.let { "$it ms" } ?: "...")
        }
        Fact("Address", "${s.host}:${s.port}")
        if (s.locked) Fact("Password", "needed")
        Spacer(Modifier.height(10.dp))
        Button(
            onClick = { onAction(s) },
            enabled = !e.noAnswer,
            colors = ButtonDefaults.buttonColors(
                containerColor = MenuAccent.copy(alpha = 0.35f),
                contentColor = Color.White,
                disabledContainerColor = Color.White.copy(alpha = 0.06f),
                disabledContentColor = Color.White.copy(alpha = 0.35f),
            ),
        ) { Text(actionLabel) }
        if (s.tanks.isNotEmpty()) {
            Spacer(Modifier.height(14.dp))
            PlayerTable(s.tanks)
        }
    }
}

@Composable
private fun Fact(label: String, value: String) {
    Row(Modifier.fillMaxWidth().padding(vertical = 1.dp)) {
        Text(
            label,
            color = Color.White.copy(alpha = 0.55f),
            style = MaterialTheme.typography.bodyMedium,
            modifier = Modifier.width(84.dp),
        )
        Text(value, color = Color.White, style = MaterialTheme.typography.bodyMedium)
    }
}

@Composable
private fun PlayerTable(tanks: List<PublicTank>) {
    val teams = tanks.any { it.team > 0 }
    @Composable
    fun line(name: String, team: String, score: String, kills: String, wins: String, head: Boolean) {
        val colour = if (head) Color.White.copy(alpha = 0.55f) else Color.White
        val style = MaterialTheme.typography.bodySmall
        Row(Modifier.fillMaxWidth().padding(vertical = 2.dp)) {
            Text(name, color = colour, style = style, maxLines = 1, overflow = TextOverflow.Ellipsis, modifier = Modifier.weight(3f))
            if (teams) Text(team, color = colour, style = style, textAlign = TextAlign.End, modifier = Modifier.weight(1f))
            Text(score, color = colour, style = style, textAlign = TextAlign.End, modifier = Modifier.weight(1.4f))
            Text(kills, color = colour, style = style, textAlign = TextAlign.End, modifier = Modifier.weight(1f))
            Text(wins, color = colour, style = style, textAlign = TextAlign.End, modifier = Modifier.weight(1f))
        }
    }
    line("Player", "Team", "Score", "Kills", "Wins", true)
    sortedTanks(tanks).forEach {
        line(
            if (it.bot) "${it.name} (bot)" else it.name,
            if (it.team > 0) "${it.team}" else "-",
            "${it.score}", "${it.kills}", "${it.wins}", false,
        )
    }
}
