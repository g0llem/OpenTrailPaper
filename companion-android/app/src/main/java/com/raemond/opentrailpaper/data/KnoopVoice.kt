package com.raemond.opentrailpaper.data

import android.content.Context
import android.media.AudioAttributes
import android.media.AudioFocusRequest
import android.media.AudioFormat
import android.media.AudioManager
import android.media.AudioTrack
import android.os.Bundle
import android.speech.tts.TextToSpeech
import android.speech.tts.UtteranceProgressListener
import java.util.Locale
import kotlin.math.PI
import kotlin.math.exp
import kotlin.math.roundToInt
import kotlin.math.sin

/**
 * Fietsdisplay: the chime and the spoken knooppunt cue.
 *
 * The head unit has no speaker, so it pushes a KnoopCue over the link and the
 * phone does the sound: a two-tone chime, then (when nearing a knooppunt) the
 * instruction in Dutch through Android's text-to-speech. Played as navigation
 * guidance, so music ducks under it and it goes to whatever the phone plays
 * through (speaker, earbuds, a bike speaker).
 *
 * kind 0 = nearing (~150 m): chime + "Over 150 meter, bij knooppunt 54 linksaf, naar 77."
 * kind 1 = at the knooppunt: a short single chime.
 * kind 2 = test (tapped on the device or the button in the app): as kind 0.
 */
object KnoopVoice {
    private var tts: TextToSpeech? = null
    private var ttsReady = false
    private var pending: String? = null
    private lateinit var appCtx: Context

    private val attrs: AudioAttributes = AudioAttributes.Builder()
        .setUsage(AudioAttributes.USAGE_ASSISTANCE_NAVIGATION_GUIDANCE)
        .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
        .build()

    fun init(context: Context) {
        if (tts != null) return
        appCtx = context.applicationContext
        tts = TextToSpeech(appCtx) { status ->
            if (status == TextToSpeech.SUCCESS) {
                tts?.language = Locale("nl", "NL")
                tts?.setAudioAttributes(attrs)
                tts?.setOnUtteranceProgressListener(object : UtteranceProgressListener() {
                    override fun onStart(utteranceId: String?) {}
                    override fun onDone(utteranceId: String?) { releaseFocus() }
                    @Deprecated("old API") override fun onError(utteranceId: String?) { releaseFocus() }
                })
                ttsReady = true
                pending?.let { speak(it) }
                pending = null
            }
        }
    }

    /** From the device's KnoopCue, or the test button. */
    fun cue(context: Context, text: String, distM: Int, kind: Int) {
        init(context)
        if (kind == 1) {
            Thread { chime(single = true) }.start()
            return
        }
        val spoken = spokenText(text, distM)
        Thread {
            requestFocus()
            chime(single = false)
            speak(spoken)
        }.start()
    }

    /** "Knooppunt 54: linksaf naar 77" + 140 m -> "Over 150 meter, bij knooppunt 54 linksaf, naar 77." */
    fun spokenText(text: String, distM: Int): String {
        val m = Regex("""Knooppunt (\d+):\s*(.*?)(?:\s+naar\s+(\d+))?$""").find(text.trim())
        val core = if (m != null) {
            val (n, what, to) = m.destructured
            when {
                what.startsWith("start") -> "Knooppunt $n is het begin, volg daarna de pijlen naar $to."
                what.startsWith("einde") -> "Bij knooppunt $n is het einde van de route."
                to.isNotEmpty() -> "bij knooppunt $n $what, naar $to."
                else -> "bij knooppunt $n $what."
            }
        } else text
        if (m == null || core.first().isUpperCase()) return core
        val rounded = ((distM / 50.0).roundToInt() * 50).coerceAtLeast(50)
        return if (distM > 40) "Over $rounded meter, $core" else core.replaceFirstChar { it.uppercase() }
    }

    private fun speak(s: String) {
        val t = tts
        if (t == null || !ttsReady) { pending = s; return }
        val params = Bundle()
        params.putInt(TextToSpeech.Engine.KEY_PARAM_STREAM, AudioManager.STREAM_MUSIC)
        t.speak(s, TextToSpeech.QUEUE_FLUSH, params, "knoop")
    }

    // ---- audio focus: music ducks under the cue ----------------------------
    private var focus: AudioFocusRequest? = null

    private fun requestFocus() {
        val am = appCtx.getSystemService(Context.AUDIO_SERVICE) as AudioManager
        val r = AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT_MAY_DUCK)
            .setAudioAttributes(attrs).build()
        am.requestAudioFocus(r)
        focus = r
    }

    private fun releaseFocus() {
        val r = focus ?: return
        val am = appCtx.getSystemService(Context.AUDIO_SERVICE) as AudioManager
        am.abandonAudioFocusRequest(r)
        focus = null
    }

    /** A soft two-tone chime (or one tone), synthesised: no sound files needed. */
    private fun chime(single: Boolean) {
        val rate = 44100
        val notes = if (single) listOf(880.0 to 0.35) else listOf(784.0 to 0.32, 1047.0 to 0.55)
        val total = notes.sumOf { (it.second * rate).toInt() }
        val buf = ShortArray(total)
        var off = 0
        for ((f, dur) in notes) {
            val n = (dur * rate).toInt()
            for (i in 0 until n) {
                val t = i.toDouble() / rate
                val env = exp(-4.0 * t) * (if (i < 200) i / 200.0 else 1.0)
                val v = sin(2 * PI * f * t) * 0.6 + sin(4 * PI * f * t) * 0.15
                buf[off + i] = (v * env * 20000).toInt().toShort()
            }
            off += n
        }
        val track = AudioTrack.Builder()
            .setAudioAttributes(attrs)
            .setAudioFormat(
                AudioFormat.Builder().setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                    .setSampleRate(rate).setChannelMask(AudioFormat.CHANNEL_OUT_MONO).build(),
            )
            .setTransferMode(AudioTrack.MODE_STATIC)
            .setBufferSizeInBytes(buf.size * 2)
            .build()
        track.write(buf, 0, buf.size)
        track.play()
        Thread.sleep((total * 1000L / rate) + 50)
        track.release()
    }
}
