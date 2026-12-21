package com.raemond.opentrailpaper.ui

import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import com.raemond.opentrailpaper.ble.BleManager
import com.raemond.opentrailpaper.data.Knooppunten
import java.util.Locale

/**
 * Fietsdisplay: the knooppunt route on its way to the head unit — opened by a
 * Fietsnetwerk link shared to the app, or by the knooppunt button on the
 * Route tab. The numbers stay editable: the rider can fix or shorten a route
 * before sending it.
 */
@Composable
fun KnoopDialog(ble: BleManager) {
    val p by Knooppunten.pending.collectAsState()
    val pending = p ?: return
    LaunchedEffect(pending.title) { ble.knoopStatus = null }
    // Close by itself once the device has the route, with a short note.
    val context = androidx.compose.ui.platform.LocalContext.current
    val sentAtOpen = androidx.compose.runtime.remember(pending.title) { ble.knoopSent }
    LaunchedEffect(ble.knoopSent) {
        if (ble.knoopSent > sentAtOpen) {
            android.widget.Toast.makeText(context, "Route staat op het fietsdisplay", android.widget.Toast.LENGTH_SHORT).show()
            Knooppunten.dismiss()
        }
    }
    val count = Knooppunten.numberList(pending.numbers).size
    val connected = ble.state == BleManager.ConnState.CONNECTED

    AlertDialog(
        onDismissRequest = { Knooppunten.dismiss() },
        title = { Text(pending.title, fontWeight = FontWeight.Bold) },
        text = {
            Column {
                if (pending.loading) {
                    CircularProgressIndicator()
                    return@Column
                }
                pending.error?.let { Text(it); Spacer(Modifier.height(8.dp)) }
                val info = buildString {
                    append("$count knooppunten")
                    pending.km?.let { append(String.format(Locale("nl", "NL"), " · %.1f km", it)) }
                    if (pending.start != null) append(" · startpunt bekend")
                }
                Text(info)
                Spacer(Modifier.height(8.dp))
                // The name it gets in the list on the T5.
                OutlinedTextField(
                    value = pending.title,
                    onValueChange = { Knooppunten.update(pending.copy(title = it.take(45))) },
                    label = { Text("Naam op het fietsdisplay") },
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth(),
                )
                Spacer(Modifier.height(8.dp))
                OutlinedTextField(
                    value = pending.numbers,
                    onValueChange = { Knooppunten.update(pending.copy(numbers = it)) },
                    label = { Text("Knooppunten, in volgorde") },
                    placeholder = { Text("56 50 51 55 21") },
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
                    modifier = Modifier.fillMaxWidth(),
                    minLines = 2,
                )
                // Not a loop: start at either end.
                val nums = Knooppunten.numberList(pending.numbers)
                if (!pending.isLoop && nums.size >= 2) {
                    Spacer(Modifier.height(8.dp))
                    Text("Geen rondje. Waar begin je?", fontWeight = FontWeight.Bold)
                    androidx.compose.foundation.layout.Row {
                        androidx.compose.material3.FilterChip(
                            selected = !pending.reversed,
                            onClick = { Knooppunten.update(pending.copy(reversed = false)) },
                            label = { Text("Bij ${nums.first()}") },
                        )
                        Spacer(Modifier.width(8.dp))
                        androidx.compose.material3.FilterChip(
                            selected = pending.reversed,
                            onClick = { Knooppunten.update(pending.copy(reversed = true)) },
                            label = { Text("Bij ${nums.last()} (andersom)") },
                        )
                    }
                }
                if (pending.start == null && count > 0) {
                    Spacer(Modifier.height(6.dp))
                    Text("Het display kiest het knooppunt ${Knooppunten.numberList(pending.numbers).first()} dat het dichtst bij je is.")
                }
                ble.knoopStatus?.let { Spacer(Modifier.height(8.dp)); Text(it, fontWeight = FontWeight.Bold) }
                if (!connected) {
                    Spacer(Modifier.height(8.dp))
                    Text("Niet verbonden met het fietsdisplay.")
                }
            }
        },
        confirmButton = {
            TextButton(
                enabled = connected && !pending.loading && count >= 2,
                onClick = { ble.uploadKnooppunten(pending.payload()) },
            ) { Text("Naar fietsdisplay") }
        },
        dismissButton = {
            androidx.compose.foundation.layout.Row {
                TextButton(onClick = {
                    com.raemond.opentrailpaper.data.KnoopVoice.cue(
                        context, "Knooppunt 54: linksaf naar 77", 150, 2)
                }) { Text("Test geluid") }
                TextButton(onClick = { Knooppunten.dismiss() }) { Text("Sluiten") }
            }
        },
    )
}
