package com.pedalbox

import android.Manifest
import android.app.Activity
import android.content.Intent
import android.graphics.Color
import java.io.File
import android.content.pm.PackageManager
import android.os.Bundle
import android.widget.*

class MainActivity : Activity() {
    external fun startAudio(): Boolean
    external fun stopAudio()
    external fun setFx(i: Int, on: Boolean, v: Float, v2: Float)
    external fun loadNam(path: String): Boolean

    private val names = listOf("Noise Gate", "Compressor", "Overdrive", "Distortion",
        "Amp + Caixa", "Chorus", "Delay", "Reverb",
        "Tape Delay", "Multi Delay", "Cloud Reverb", "NAM")
    private lateinit var power: ToggleButton

    override fun onCreate(state: Bundle?) {
        super.onCreate(state)
        System.loadLibrary("pedalbox")
        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(40, 80, 40, 80)
        }
        power = ToggleButton(this).apply {
            textOn = "LIGADO"; textOff = "DESLIGADO"; isChecked = false
            setOnClickListener { if (isChecked) turnOn() else stopAudio() }
        }
        root.addView(power)
        val presetRow = LinearLayout(this)
        root.addView(presetRow)
        val colors = listOf("#555B66", "#B3262E", "#2E8B57", "#E07B1A", "#6B4F3A", "#3A8FD1",
            "#C2447E", "#5B4BB7", "#2F6F6A", "#1F4E79", "#7A8FA6", "#222222")
        val pedals = names.mapIndexed { i, n ->
            val second = if (i == 6 || i == 8 || i == 9) "TEMPO" else if (i == 10) "CAUDA" else
                if (i == 2 || i == 3 || i == 11) "VOLUME" else null
            PedalView(this, n, Color.parseColor(colors[i]), second) { e, a, b -> setFx(i, e, a, b) }
        }
        root.addView(Button(this).apply {
            text = "Carregar arquivo .nam"
            setOnClickListener {
                startActivityForResult(Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
                    addCategory(Intent.CATEGORY_OPENABLE); type = "*/*" }, 2)
            }
        })
        pedals.chunked(2).forEach { pair ->
            val row = LinearLayout(this)
            pair.forEach { row.addView(it, LinearLayout.LayoutParams(0, -2, 1f).apply { setMargins(8, 8, 8, 8) }) }
            root.addView(row)
        }
        mapOf("Clean" to setOf(1, 4, 5, 7), "Blues" to setOf(0, 2, 4, 7),
            "Rock" to setOf(0, 3, 4, 6)).forEach { (label, active) ->
            presetRow.addView(Button(this).apply {
                text = label
                setOnClickListener { pedals.forEachIndexed { i, p -> p.active = i in active } }
            }, LinearLayout.LayoutParams(0, -2, 1f))
        }
        setContentView(ScrollView(this).apply { addView(root) })
    }

    @Deprecated("Deprecated in Java")
    override fun onActivityResult(code: Int, result: Int, data: Intent?) {
        val uri = data?.data ?: return
        if (code != 2 || result != RESULT_OK) return
        val ok = try {
            val f = File(filesDir, "model.nam")
            contentResolver.openInputStream(uri)!!.use { i -> f.outputStream().use { i.copyTo(it) } }
            loadNam(f.absolutePath)
        } catch (e: Exception) { false }
        Toast.makeText(this, if (ok) "Modelo carregado. Ligue o pedal NAM" else "Arquivo .nam não suportado", Toast.LENGTH_LONG).show()
    }

    private fun turnOn() {
        if (checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
            power.isChecked = false
            requestPermissions(arrayOf(Manifest.permission.RECORD_AUDIO), 1)
        } else if (!startAudio()) {
            power.isChecked = false
            Toast.makeText(this, "Falha ao abrir o áudio", Toast.LENGTH_LONG).show()
        }
    }

    override fun onStop() { super.onStop(); stopAudio(); power.isChecked = false }
}
