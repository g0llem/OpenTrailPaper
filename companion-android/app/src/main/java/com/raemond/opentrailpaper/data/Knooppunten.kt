package com.raemond.opentrailpaper.data

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.withContext
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL
import java.util.Locale

/**
 * Fietsdisplay: a knooppunt route to send to the head unit.
 *
 * The device (knoop.cpp) takes a plain list of knooppunt numbers, optionally
 * with "@lat,lon" for where the route starts, and builds the route itself over
 * its own copy of the Dutch knooppunt network. So all the phone has to do is
 * find the numbers:
 *  - a Fietsnetwerk route shared from the app or the website (a link with
 *    `routeId=…`): the numbers and the start come from Fietsnetwerk's own route
 *    API, the same one their route page uses;
 *  - any other shared text, or typed by hand: every number in it, in order.
 */
object Knooppunten {

    data class Pending(
        val title: String,
        /** Editable list, e.g. "56 50 51 55". */
        val numbers: String,
        /** Where the route starts, if known (picks the right "56" of the many). */
        val start: Pair<Double, Double>? = null,
        /** Where the route ends (for a route that is not a loop, ridden the other way). */
        val end: Pair<Double, Double>? = null,
        /** Not a loop: ride it from the last knooppunt to the first. */
        val reversed: Boolean = false,
        val km: Double? = null,
        val loading: Boolean = false,
        val error: String? = null,
    ) {
        /** What goes over BLE to /knooppunten/route.txt. */
        fun payload(): String {
            val sb = StringBuilder()
            sb.append("# ").append(title.replace("\n", " ").take(60)).append("\n")
            val rev = reversed && !isLoop
            (if (rev) end else start)?.let { (la, lo) -> sb.append(String.format(Locale.US, "@%.6f,%.6f\n", la, lo)) }
            val nums = numberList(numbers).let { if (rev) it.reversed() else it }
            sb.append(nums.joinToString(" ")).append('\n')
            return sb.toString()
        }

        /** First and last number differ: the rider chooses which end to start at. */
        val isLoop: Boolean get() = numberList(numbers).let { it.size < 2 || it.first() == it.last() }
    }

    private val _pending = MutableStateFlow<Pending?>(null)
    val pending: StateFlow<Pending?> = _pending

    fun openManual() {
        _pending.value = Pending(title = "Eigen knooppuntroute", numbers = "")
    }

    fun update(p: Pending?) { _pending.value = p }
    fun dismiss() { _pending.value = null }

    /** Every number in the text, in order ("56 - 50 > 51,55" -> 56 50 51 55). */
    fun numberList(text: String): List<Int> =
        Regex("\\d{1,3}").findAll(text).map { it.value.toInt() }.filter { it in 1..999 }.toList()

    private val routeIdRe = Regex("(?:routeId=|/api/routes/)([0-9a-fA-F]{10,24})")

    /** Text shared to the app (ACTION_SEND text/plain), or a link opened with it. */
    suspend fun fromShared(text: String) {
        val id = routeIdRe.find(text)?.groupValues?.get(1)
        if (id == null) {
            _pending.value = Pending(title = "Gedeelde knooppunten", numbers = numberList(text).joinToString(" "))
            return
        }
        _pending.value = Pending(title = "Fietsnetwerk-route laden…", numbers = "", loading = true)
        _pending.value = try {
            fetchFietsnetwerk(id)
        } catch (e: Exception) {
            Pending(
                title = "Fietsnetwerk-route",
                numbers = "",
                error = "Kon de route niet ophalen (${e.message ?: e.javaClass.simpleName}). Typ de nummers zelf in.",
            )
        }
    }

    private suspend fun fetchFietsnetwerk(id: String): Pending = withContext(Dispatchers.IO) {
        val conn = URL("https://www.fietsnetwerk.nl/nl/api/routes/$id/").openConnection() as HttpURLConnection
        conn.connectTimeout = 15000
        conn.readTimeout = 15000
        conn.setRequestProperty("Accept", "application/json")
        try {
            val code = conn.responseCode
            if (code != 200) throw IllegalStateException("HTTP $code")
            val body = conn.inputStream.bufferedReader().readText()
            val route = JSONObject(body).getJSONObject("route")
            val wps = route.getJSONArray("waypoints")
            val nums = mutableListOf<String>()
            var start: Pair<Double, Double>? = null
            var end: Pair<Double, Double>? = null
            for (i in 0 until wps.length()) {
                val f = wps.getJSONObject(i)
                val props = f.optJSONObject("properties") ?: continue
                val ref = props.optString("rcn_ref", "")
                if (ref.isEmpty()) continue
                nums += ref.trimStart('0').ifEmpty { "0" }
                val c = f.optJSONObject("geometry")?.optJSONArray("coordinates")
                if (c != null && c.length() >= 2) {
                    val pt = c.getDouble(1) to c.getDouble(0)
                    if (start == null) start = pt
                    end = pt
                }
            }
            if (nums.size < 2) throw IllegalStateException("geen knooppunten in deze route")
            val dist = route.optDouble("distance", Double.NaN)
            Pending(
                title = route.optString("title", "Fietsnetwerk-route"),
                numbers = nums.joinToString(" "),
                start = start,
                end = end,
                km = if (dist.isNaN()) null else dist / 1000.0,
            )
        } finally {
            conn.disconnect()
        }
    }
}
